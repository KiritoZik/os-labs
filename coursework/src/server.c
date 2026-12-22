#include "history.h"
#include "ipc.h"
#include "protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    int fd;
    pid_t pid;
    char login[LOGIN_SIZE];
} Client;

static Client clients[MAX_CLIENTS];

static int find_client(const char *login) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd >= 0 && strcmp(clients[i].login, login) == 0) return i;
    }
    return -1;
}

static void disconnect_client(int index) {
    printf("[DISCONNECT] %s PID=%ld\n", clients[index].login, (long)clients[index].pid);
    close_fd(clients[index].fd);
    clients[index].fd = -1;
}

static int send_reply(int fd, ReplyType type, const char *text) {
    Reply reply = {0};
    reply.type = type;
    int len = snprintf(reply.text, sizeof(reply.text), "%s", text);
    if (len < 0 || (size_t)len >= sizeof(reply.text)) {
        fprintf(stderr, "Cannot format reply\n");
        return -1;
    }
    if (write_packet(fd, &reply, sizeof(reply)) == -1) {
        if (!stopped) perror("write reply");
        return -1;
    }
    return 0;
}

static void reply_to(int index, ReplyType type, const char *text) {
    if (clients[index].fd >= 0 && send_reply(clients[index].fd, type, text) == -1) {
        disconnect_client(index);
    }
}

static void connect_client(const Request *request) {
    char path[PATH_SIZE];
    if (client_path(path, request->pid) == -1) {
        perror("client path");
        return;
    }
    int fd = open_writer(path);
    if (fd == -1) {
        perror("open client FIFO");
        return;
    }
    remove_fifo(path);

    int index = -1;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd == -1) { index = i; break; }
    }
    if (find_client(request->login) != -1) {
        send_reply(fd, ERROR, "Login already in use");
    } else if (index == -1) {
        send_reply(fd, ERROR, "Server is full");
    } else if (send_reply(fd, OK, "Connected") == 0) {
        clients[index].fd = fd;
        clients[index].pid = request->pid;
        memcpy(clients[index].login, request->login, sizeof(clients[index].login));
        printf("[CONNECT] %s PID=%ld\n", request->login, (long)request->pid);
        return;
    }
    close_fd(fd);
}

static void send_message(int index, const Request *request) {
    int target = find_client(request->receiver);
    if (target == -1) {
        reply_to(index, ERROR, "User is offline");
        return;
    }
    if (request->text[0] == '\0' || strchr(request->text, '\n') != NULL || strchr(request->text, '\r') != NULL) {
        reply_to(index, ERROR, "Invalid message");
        return;
    }
    if (save_message(clients[index].login, request->receiver, request->text) == -1) {
        perror("save message");
        reply_to(index, ERROR, "Cannot save message");
        return;
    }
    char text[REPLY_SIZE];
    int len = snprintf(text, sizeof(text), "%s: %s", clients[index].login, request->text);
    if (len < 0 || (size_t)len >= sizeof(text)) {
        reply_to(index, ERROR, "Saved, but delivery failed");
        return;
    }
    printf("[MESSAGE] %s -> %s\n", clients[index].login, request->receiver);
    if (send_reply(clients[target].fd, MESSAGE, text) == -1) {
        disconnect_client(target);
        if (target != index) reply_to(index, ERROR, "Saved, but delivery failed");
        return;
    }
    reply_to(index, OK, "Message sent");
}

static void handle_request(const Request *request) {
    if (request->pid <= 0 || memchr(request->login, '\0', LOGIN_SIZE) == NULL ||
        memchr(request->receiver, '\0', LOGIN_SIZE) == NULL ||
        memchr(request->text, '\0', TEXT_SIZE) == NULL || !valid_login(request->login)) return;

    if (request->type == CONNECT) {
        connect_client(request);
        return;
    }

    int index = find_client(request->login);
    if (index == -1 || clients[index].pid != request->pid) return;

    switch (request->type) {
        case SEND:
            send_message(index, request);
            break;
        case HISTORY:
        case SEARCH:
            if (!valid_login(request->receiver)) {
                reply_to(index, ERROR, "Invalid login");
                break;
            }
            if (request->type == SEARCH && request->text[0] == '\0') {
                reply_to(index, ERROR, "Empty search query");
                break;
            }
            printf("[%s] %s -> %s\n", request->type == HISTORY ? "HISTORY" : "SEARCH",
                   request->login, request->receiver);
            if (show_history(clients[index].fd, request->login, request->receiver,
                             request->type == SEARCH ? request->text : "") == -1) {
                if (!stopped) perror("show history");
                disconnect_client(index);
            }
            break;
        case USERS:
            for (int i = 0; i < MAX_CLIENTS && clients[index].fd >= 0; i++) {
                if (clients[i].fd >= 0) reply_to(index, INFO, clients[i].login);
            }
            reply_to(index, END, "End of user list");
            break;
        case DISCONNECT:
            disconnect_client(index);
            break;
        default:
            reply_to(index, ERROR, "Unknown command");
    }
}

int main(void) {
    for (int i = 0; i < MAX_CLIENTS; i++) clients[i].fd = -1;
    if (setup_signals() == -1) { perror("sigaction"); return 1; }
    if (mkfifo(SERVER_FIFO, 0600) == -1) {
        perror("mkfifo server");
        return 1;
    }
    int fd = open(SERVER_FIFO, O_RDONLY | O_NONBLOCK);
    if (fd == -1) {
        perror("open server FIFO");
        remove_fifo(SERVER_FIFO);
        return 1;
    }

    int keep_fd = open_writer(SERVER_FIFO);
    if (keep_fd == -1) {
        perror("open server write end");
        close_fd(fd);
        remove_fifo(SERVER_FIFO);
        return 1;
    }

    if (printf("SERVER PID=%ld\n", (long)getpid()) < 0 ||
        fflush(stdout) == EOF) {
        perror("stdout");
    }
    int failed = 0;
    while (!stopped) {
        struct pollfd fds[MAX_CLIENTS + 1];
        fds[0] = (struct pollfd){fd, POLLIN, 0};
        for (int i = 0; i < MAX_CLIENTS; i++) {
            fds[i + 1] = (struct pollfd){clients[i].fd, 0, 0};
        }
        if (poll(fds, MAX_CLIENTS + 1, 500) == -1) {
            if (errno == EINTR) continue;
            perror("poll server");
            failed = 1;
            break;
        }
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (fds[i + 1].revents & (POLLERR | POLLHUP | POLLNVAL)) disconnect_client(i);
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            fprintf(stderr, "Server FIFO closed\n");
            failed = 1;
            break;
        }
        if (fds[0].revents & POLLIN) {
            Request request;
            int status = read_packet(fd, &request, sizeof(request));
            if (status == 1) handle_request(&request);
            else if (status == -1 && errno != EAGAIN && errno != EINTR) {
                perror("read request");
                failed = 1;
                break;
            } else if (status == 0) {
                fprintf(stderr, "Unexpected EOF\n");
                failed = 1;
                break;
            }
        }
        if (fflush(stdout) == EOF) { perror("stdout"); }
    }

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd >= 0) disconnect_client(i);
    }
    close_fd(keep_fd);
    close_fd(fd);
    remove_fifo(SERVER_FIFO);
    printf("Server stopped\n");
    return failed;
}
