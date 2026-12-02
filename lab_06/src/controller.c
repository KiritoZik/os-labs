#include "tree.h"
#include "utils.h"
#include "protocol.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_PENDING 1024
#define DELIMITERS " \t\r\n"
#define REQUEST_TIMEOUT_MS 5000
#define LARGE_REQUEST_TIMEOUT_MS 30000
#define LARGE_REQUEST_SIZE 1000000

typedef struct {
    unsigned long long request_id;
    int id;
    long long deadline;
} Pending;

typedef struct {
    int ids[MAX_ROUTE];
    size_t length;
} Route;

typedef struct {
    Route from;
    Route to;
    const char* old_endpoint;
    const char* new_endpoint;
} Move;

static Pending pending[MAX_PENDING];
static size_t pending_count = 0;
static unsigned long long next_request = 1;
static int broken = 0;

static void pending_remove(size_t index) {
    pending[index] = pending[pending_count - 1];
    pending_count--;
}

static void expire(void) {
    long long now = monotonic_ms();
    if (now == -1) { return; }

    for (size_t i = 0; i < pending_count;) {
        if (now >= pending[i].deadline) {
            printf("Error:%d: Node is unavailable\n", pending[i].id);
            pending_remove(i);
        } else {
            i++;
        }
    }
}

static void handle_result(const Message* reply) {
    expire();

    for (size_t i = 0; i < pending_count; i++) {
        if (pending[i].request_id != reply->request_id ||
            pending[i].id != reply->id) {
            continue;
        }

        pending_remove(i);

        if (reply->status == STATUS_OK) {
            printf("Ok:%d: %lld\n", reply->id, reply->result);
        } else {
            printf("Error:%d: Node is unavailable\n", reply->id);
        }

        break;
    }
}

static int recv_reply(void* socket, Message* reply) {
    zmq_msg_t packet;

    if (recv_packet(socket, 1, reply, &packet) == -1) {
        fprintf(stderr, "Receive error: %s\n", zmq_strerror(zmq_errno()));
        return -1;
    }

    return close_packet(&packet);
}

static int wait_reply(void* socket, const Message* expected, Message* reply) {
    long long start = monotonic_ms();
    if (start == -1) { return 0; }

    zmq_pollitem_t item = {socket, 0, ZMQ_POLLIN, 0};

    while (1) {
        expire();

        long long now = monotonic_ms();
        if (now == -1 || now - start >= SOCKET_TIMEOUT_MS) { return 0; }

        if (zmq_poll(&item, 1, 100) == -1) {
            if (errno == EINTR) { continue; }
            fprintf(stderr, "Poll error: %s\n", zmq_strerror(zmq_errno()));
            return 0;
        }

        if (!(item.revents & ZMQ_POLLIN) ||
            recv_reply(socket, reply) == -1) {
            continue;
        }

        if (reply->type == MSG_RESULT) {
            handle_result(reply);
            continue;
        }

        if (reply->type != expected->type || reply->id != expected->id) {
            continue;
        }

        if (expected->type == MSG_READY) {
            if (reply->pid == expected->pid) { return 1; }
        } else if (reply->request_id == expected->request_id) {
            return 1;
        }
    }
}

static Route route_to(Node* root, int id) {
    Route route = {0};
    route.length = tree_route(root, id, route.ids, MAX_ROUTE);
    return route;
}

static int control(void* socket, Route route, MessageType type, const char* endpoint) {
    if (!route.length) { return 0; }

    Message message = {0};
    message.type = type;
    message.id = route.ids[route.length - 1];
    message.request_id = next_request;
    message.route_length = route.length;
    next_request++;

    memcpy(message.route, route.ids, route.length * sizeof(int));

    if (endpoint) {
        int length = snprintf(message.endpoint, sizeof(message.endpoint), "%s", endpoint);
        if (length < 0 || length >= (int)sizeof(message.endpoint)) { return 0; }
    }

    if (send_header(socket, &message.route[0], &message) == -1) { return 0; }
    if (type == MSG_STOP) { return 1; }

    message.type = reply_type(type);

    Message reply;
    return wait_reply(socket, &message, &reply) && reply.status == STATUS_OK;
}

static int ping(Node* root, void* socket, int id) {
    return control(socket, route_to(root, id), MSG_PING, NULL);
}

static int stop_pid(pid_t pid, int graceful) {
    if (pid <= 0) { return 0; }

    const struct timespec delay = {0, 50000000};

    for (int i = 0; graceful && i < 20; i++) {
        pid_t result = waitpid(pid, NULL, WNOHANG);
        if (result == pid) { return 0; }

        if (result == -1 && errno != EINTR) {
            perror("waitpid");
            return -1;
        }

        if (nanosleep(&delay, NULL) == -1 && errno != EINTR) {
            perror("nanosleep");
            break;
        }
    }

    if (kill(pid, SIGKILL) == -1 && errno != ESRCH) {
        perror("kill");
        return -1;
    }

    while (waitpid(pid, NULL, 0) == -1) {
        if (errno == EINTR) { continue; }
        perror("waitpid");
        return -1;
    }

    return 0;
}

static int stop_node(Node* root, void* socket, Node* node) {
    if (!node->pid) { return 0; }

    int sent = !broken && control(socket, route_to(root, node->id), MSG_STOP, NULL);
    if (stop_pid(node->pid, sent) == -1) { return -1; }

    node->pid = 0;
    return 0;
}

static int stop_tree(Node* root, Node* node, void* socket) {
    if (!node) { return 0; }

    int left = stop_tree(root, node->left, socket);
    int right = stop_tree(root, node->right, socket);
    int current = stop_node(root, socket, node);

    return left == -1 || right == -1 || current == -1 ? -1 : 0;
}

static void reap_tree(Node* node) {
    if (!node) { return; }

    if (node->pid > 0) {
        pid_t result = waitpid(node->pid, NULL, WNOHANG);

        if (result == node->pid) {
            node->pid = 0;
        } else if (result == -1 && errno != EINTR) {
            if (errno == ECHILD) { node->pid = 0; }
            perror("waitpid");
        }
    }

    reap_tree(node->left);
    reap_tree(node->right);
}

static void create_node(Node** root, void* socket, const char* endpoint, int id) {
    if (tree_find(*root, id)) {
        puts("Error: Already exists");
        return;
    }

    Node* parent;
    Node** slot = tree_next_slot(root, &parent);

    if (parent && !ping(*root, socket, parent->id)) {
        puts("Error: Parent is unavailable");
        return;
    }

    Node* node = calloc(1, sizeof(Node));
    if (!node) {
        perror("calloc");
        puts("Error: Cannot allocate node");
        return;
    }

    node->id = id;
    char text[32];

    int length = snprintf(text, sizeof(text), "%d", id);
    if (length < 0 || length >= (int)sizeof(text)) {
        free(node);
        puts("Error: Invalid id");
        return;
    }

    const char* parent_endpoint = parent ? parent->endpoint : endpoint;
    pid_t pid = fork();

    if (pid == -1) {
        perror("fork");
        free(node);
        puts("Error: Cannot create process");
        return;
    }

    if (pid == 0) {
        execl("./worker", "./worker", text, parent_endpoint, (char*)NULL);

        const char error[] = "Exec failed\n";
        if (write(STDERR_FILENO, error, sizeof(error) - 1) == -1) { _exit(2); }
        _exit(1);
    }

    node->pid = pid;

    Message expected = {.type = MSG_READY, .id = id, .pid = pid};
    Message reply;

    if (!wait_reply(socket, &expected, &reply) ||
        !memchr(reply.endpoint, '\0', sizeof(reply.endpoint))) {

        if (stop_pid(pid, 0) == -1) {
            *slot = node;
            broken = 1;
        } else {
            free(node);
        }

        if (parent && !ping(*root, socket, parent->id)) {
            puts("Error: Parent is unavailable");
        } else {
            puts("Error: Node initialization failed");
        }

        return;
    }

    memcpy(node->endpoint, reply.endpoint, sizeof(node->endpoint));
    *slot = node;

    printf("Ok: %ld\n", (long)pid);
}

static void execute(Node* root, void* socket, int id) {
    Node* node = tree_find(root, id);

    if (!node) {
        printf("Error:%d: Not found\n", id);
        return;
    }

    if (!node->pid) {
        printf("Error:%d: Node is unavailable\n", id);
        return;
    }

    if (pending_count == MAX_PENDING) {
        printf("Error:%d: Too many requests\n", id);
        return;
    }

    Message message = {0};
    message.type = MSG_EXEC;
    message.id = id;
    message.request_id = next_request;
    message.route_length = tree_route(root, id, message.route, MAX_ROUTE);
    next_request++;

    char* count = strtok(NULL, DELIMITERS);

    if (!message.route_length || !parse_id(count, &message.count) ||
        message.count < 1 || message.count > MAX_NUMBERS) {
        printf("Error:%d: Invalid request\n", id);
        return;
    }

    zmq_msg_t packet;
    if (create_packet(&packet, &message) == -1) {
        printf("Error:%d: Cannot allocate message\n", id);
        return;
    }

    unsigned char* data = zmq_msg_data(&packet);
    data += sizeof(Message);

    for (int i = 0; i < message.count; i++) {
        int number;

        if (!parse_id(strtok(NULL, DELIMITERS), &number)) {
            printf("Error:%d: Invalid numbers\n", id);
            close_packet(&packet);
            return;
        }

        memcpy(data + (size_t)i * sizeof(int), &number, sizeof(int));
    }

    long long now = monotonic_ms();

    if (strtok(NULL, DELIMITERS) || now == -1) {
        printf("Error:%d: Invalid request\n", id);
    } else if (send_packet(socket, &message.route[0], &packet) == -1) {
        printf("Error:%d: Node is unavailable\n", id);
    } else {
        int timeout = message.count > LARGE_REQUEST_SIZE ? LARGE_REQUEST_TIMEOUT_MS : REQUEST_TIMEOUT_MS;

        pending[pending_count] = (Pending){message.request_id, id, now + timeout};
        pending_count++;
    }

    close_packet(&packet);
}

static void ping_tree(Node* root, Node* node, void* socket, int alive, int* ids, size_t* count) {
    if (!node) { return; }

    alive = alive && node->pid > 0 && ping(root, socket, node->id);

    if (!alive) {
        ids[*count] = node->id;
        (*count)++;
    }

    ping_tree(root, node->left, socket, alive, ids, count);
    ping_tree(root, node->right, socket, alive, ids, count);
}

static void ping_all(Node* root, void* socket) {
    if (!root) {
        puts("Ok: -1");
        return;
    }

    int* ids = malloc(tree_size(root) * sizeof(int));
    if (!ids) {
        perror("malloc");
        puts("Error: Cannot allocate memory");
        return;
    }

    size_t count = 0;
    ping_tree(root, root, socket, 1, ids, &count);

    printf("Ok: ");

    if (!count) { printf("-1"); }

    for (size_t i = 0; i < count; i++) {
        printf("%s%d", i ? ";" : "", ids[i]);
    }

    putchar('\n');
    free(ids);
}

static const char* parent_address(Node* root, Route route, const char* endpoint) {
    if (route.length == 1) { return endpoint; }
    if (route.length < 2) { return NULL; }

    Node* parent = tree_find(root, route.ids[route.length - 2]);
    return parent ? parent->endpoint : NULL;
}

static int move_worker(void* socket, Move move, int reverse) {
    if (strcmp(move.old_endpoint, move.new_endpoint) == 0) { return 1; }

    Route from = reverse ? move.to : move.from;
    Route to = reverse ? move.from : move.to;
    const char* endpoint = reverse ? move.old_endpoint : move.new_endpoint;

    if (reverse && control(socket, to, MSG_PING, NULL)) { return 1; }

    control(socket, from, MSG_REPARENT, endpoint);
    return control(socket, to, MSG_PING, NULL);
}

static void remove_node(Node** root, void* socket, const char* endpoint, int id) {
    Node** slot = tree_find_slot(root, id);

    if (!slot) {
        puts("Error: Not found");
        return;
    }

    if (pending_count) {
        puts("Error: Pending requests");
        return;
    }

    Node* target = *slot;
    if (!ping(*root, socket, id)) {
        puts("Error: Node is unavailable");
        return;
    }

    Node** last = tree_last_slot(root);
    Node* replacement = *last;
    Move moves[3];

    size_t count = 0;
    size_t attempted = 0;
    int moved = 1;

    if (target != replacement) {
        Route route = route_to(*root, id);
        route.ids[route.length - 1] = replacement->id;

        Route old = route_to(*root, replacement->id);

        moves[count] = (Move){old, route, parent_address(*root, old, endpoint), parent_address(*root, route, endpoint)};
        count++;

        Node* children[] = {target->left, target->right};

        for (size_t i = 0; i < 2; i++) {
            if (!children[i] || children[i] == replacement) { continue; }

            if (route.length == MAX_ROUTE) {
                puts("Error: Route too long");
                return;
            }

            Route to = route;
            to.ids[to.length] = children[i]->id;
            to.length++;

            moves[count] = (Move){route_to(*root, children[i]->id), to, target->endpoint, replacement->endpoint};
            count++;
        }

        for (size_t i = 0; i < count; i++) {
            if (!moves[i].old_endpoint || !moves[i].new_endpoint ||
                !control(socket, moves[i].from, MSG_PING, NULL)) {
                puts("Error: Node is unavailable");
                return;
            }
        }

        while (attempted < count) {
            int result = move_worker(socket, moves[attempted], 0);
            attempted++;

            if (!result) {
                moved = 0;
                break;
            }
        }
    }

    if (moved && stop_node(*root, socket, target) == 0) {
        *last = NULL;

        if (target != replacement) {
            replacement->left = target->left;
            replacement->right = target->right;
            *slot = replacement;
        }

        free(target);
        puts("Ok");
        return;
    }

    while (attempted > 0) {
        attempted--;
        if (!move_worker(socket, moves[attempted], 1)) { broken = 1; }
    }

    puts(broken ? "Error: Topology uncertain; restart required" : "Error: Remove failed");
}

static int command(Node** root, void* socket, const char* endpoint, char* line) {
    char* name = strtok(line, DELIMITERS);

    if (!name) { return 1; }
    if (strcmp(name, "exit") == 0) { return 0; }

    if (broken) {
        puts("Error: Topology uncertain; restart required");
        return 1;
    }

    if (strcmp(name, "pingall") == 0) {
        ping_all(*root, socket);
        return 1;
    }

    if (strcmp(name, "create") != 0 &&
        strcmp(name, "exec") != 0 &&
        strcmp(name, "remove") != 0) {
        puts("Error: Unknown command");
        return 1;
    }

    int id;
    if (!parse_id(strtok(NULL, DELIMITERS), &id) || id == -1) {
        puts("Error: Invalid id");
        return 1;
    }

    if (strcmp(name, "create") == 0) {
        create_node(root, socket, endpoint, id);
    } else if (strcmp(name, "exec") == 0) {
        execute(*root, socket, id);
    } else {
        remove_node(root, socket, endpoint, id);
    }

    return 1;
}

int main(void) {
    void* context = zmq_ctx_new();

    if (!context) {
        fprintf(stderr, "Context error: %s\n", zmq_strerror(zmq_errno()));
        return 1;
    }

    void* socket = create_socket(context, ZMQ_ROUTER);
    char endpoint[128];
    struct stat input;

    if (!socket || bind_socket(socket, endpoint, sizeof(endpoint)) == -1 ||
        fstat(STDIN_FILENO, &input) == -1 ||
        (!S_ISREG(input.st_mode) && setvbuf(stdin, NULL, _IONBF, 0) != 0) ||
        setvbuf(stdout, NULL, _IOLBF, 0) != 0) {
        fprintf(stderr, "Controller initialization failed\n");
        return cleanup(context, socket, NULL, 1);
    }

    Node* root = NULL;
    char* line = NULL;
    size_t capacity = 0;
    int status = 0;
    int eof = 0;

    zmq_pollitem_t items[] = {
        {socket, 0, ZMQ_POLLIN, 0},
        {NULL, STDIN_FILENO, ZMQ_POLLIN, 0}
    };

    printf("Controller PID=%ld\n", (long)getpid());

    while (!eof || pending_count) {
        reap_tree(root);
        expire();

        if (eof && !pending_count) { break; }

        if (zmq_poll(items, 2, 100) == -1) {
            if (errno == EINTR) { continue; }
            fprintf(stderr, "Poll error: %s\n", zmq_strerror(zmq_errno()));
            status = 1;
            break;
        }

        if (items[0].revents & ZMQ_POLLIN) {
            Message reply;

            if (recv_reply(socket, &reply) == 0 && reply.type == MSG_RESULT) {
                handle_result(&reply);
            }
        }

        if (!eof && (items[1].revents & (ZMQ_POLLIN | ZMQ_POLLERR))) {
            if (getline(&line, &capacity, stdin) == -1) {
                if (ferror(stdin)) {
                    perror("getline");
                    status = 1;
                    break;
                }

                eof = 1;
                items[1].fd = -1;
                items[1].events = 0;
            } else if (!command(&root, socket, endpoint, line)) {
                break;
            }
        }
    }

    free(line);
    if (stop_tree(root, root, socket) == -1) { status = 1; }
    tree_destroy(root);

    return cleanup(context, socket, NULL, status);
}