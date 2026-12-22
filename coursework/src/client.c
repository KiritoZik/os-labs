#include "ipc.h"
#include "protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void print_help(void) {
    printf("/send LOGIN MESSAGE\n/history LOGIN\n/search LOGIN TEXT\n/users\n/help\n/exit\n");
}

// 1 - send request, 0 - local or invalid command.
static int parse_command(char *line, Request *request) {
    char *rest = NULL;
    char *command = strtok_r(line, " \t", &rest);
    if (command == NULL) return 0;
    if (strcmp(command, "/help") == 0) {
        print_help();
        return 0;
    }
    if (strcmp(command, "/exit") == 0) { request->type = DISCONNECT; return 1; }
    if (strcmp(command, "/users") == 0) { request->type = USERS; return 1; }
    if (strcmp(command, "/send") == 0) request->type = SEND;
    else if (strcmp(command, "/history") == 0) request->type = HISTORY;
    else if (strcmp(command, "/search") == 0) request->type = SEARCH;
    else { fprintf(stderr, "Unknown command. Use /help\n"); return 0; }

    char *receiver = strtok_r(NULL, " \t", &rest);
    if (receiver == NULL || !valid_login(receiver)) {
        fprintf(stderr, "Invalid receiver\n");
        return 0;
    }
    memcpy(request->receiver, receiver, strlen(receiver) + 1);
    char *text = strtok_r(NULL, "", &rest);
    if (text != NULL) {
        text += strspn(text, " \t");
    }
    if (request->type != HISTORY) {
        size_t len = text == NULL ? 0 : strnlen(text, sizeof(request->text));
        if (len == 0 || len >= sizeof(request->text)) {
            fprintf(stderr, "Text must contain 1-511 bytes\n");
            return 0;
        }
        memcpy(request->text, text, len + 1);
    } else if (text != NULL && text[0] != '\0') {
        fprintf(stderr, "Usage: /history LOGIN\n");
        return 0;
    }
    return 1;
}

static int read_reply(int fd, Reply *reply) {
    int status = read_packet(fd, reply, sizeof(*reply));
    if (status == 1 && memchr(reply->text, '\0', sizeof(reply->text)) == NULL) {
        errno = EPROTO;
        return -1;
    }
    return status;
}

static void print_reply(const Reply *reply) {
    const char *prefix = "";

    if (reply->type == MESSAGE) prefix = "[MESSAGE] ";
    else if (reply->type == ERROR) prefix = "[ERROR] ";
    else if (reply->type == OK) prefix = "[OK] ";

    if (printf("%s%s\n", prefix, reply->text) < 0 ||
        fflush(stdout) == EOF) {
        perror("stdout");
    }
}

static int connect_server(int server_fd, int fd, Request *request) {
    request->type = CONNECT;
    if (write_packet(server_fd, request, sizeof(*request)) == -1) {
        perror("send connect");
        return -1;
    }
    struct pollfd pfd = {fd, POLLIN, 0};
    int status = poll(&pfd, 1, 3000);
    if (status == -1) { perror("poll connect"); return -1; }
    if (status == 0) { fprintf(stderr, "Connection timeout\n"); return -1; }
    Reply reply;
    if (read_reply(fd, &reply) != 1) {
        fprintf(stderr, "Cannot read server reply\n");
        return -1;
    }
    print_reply(&reply);
    return reply.type == OK ? 0 : -1;
}

int main(int argc, char **argv) {
    if (argc != 2 || !valid_login(argv[1])) {
        fprintf(stderr, "Usage: %s LOGIN (1-31 letters, digits, _ or -)\n", argv[0]);
        return 1;
    }
    if (setup_signals() == -1) { perror("sigaction"); return 1; }
    if (setvbuf(stdin, NULL, _IONBF, 0) != 0) {
        fprintf(stderr, "Cannot configure stdin\n");
        return 1;
    }

    char path[PATH_SIZE];
    if (client_path(path, getpid()) == -1) {
        perror("client path");
        return 1;
    }
    int server_fd = open_writer(SERVER_FIFO);
    if (server_fd == -1) { perror("open server FIFO"); return 1; }
    if (mkfifo(path, 0600) == -1) {
        perror("mkfifo client");
        close_fd(server_fd);
        return 1;
    }
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd == -1) {
        perror("open client FIFO");
        remove_fifo(path);
        close_fd(server_fd);
        return 1;
    }

    Request request = {0};
    request.pid = getpid();
    memcpy(request.login, argv[1], strlen(argv[1]) + 1);
    printf("CLIENT PID=%ld, login=%s\n", (long)request.pid, request.login);
    if (connect_server(server_fd, fd, &request) == -1) {
        close_fd(fd);
        close_fd(server_fd);
        remove_fifo(path);
        return 1;
    }
    print_help();
    if (fflush(stdout) == EOF) { perror("stdout"); }

    char *line = NULL;
    size_t capacity = 0;
    int failed = 0;
    int connected = 1;
    while (!stopped && connected) {
        struct pollfd fds[2] = {{STDIN_FILENO, POLLIN, 0}, {fd, POLLIN, 0}};
        if (poll(fds, 2, 500) == -1) {
            if (errno == EINTR) continue;
            perror("poll client");
            failed = 1;
            break;
        }
        if (fds[1].revents & POLLIN) {
            Reply reply;
            int status = read_reply(fd, &reply);
            if (status == 1) print_reply(&reply);
            else if (status == -1 && errno != EAGAIN && errno != EINTR) {
                perror("read reply");
                failed = 1;
                break;
            }
        }
        if ((fds[1].revents & (POLLHUP | POLLERR | POLLNVAL)) && !(fds[1].revents & POLLIN)) {
            printf("Server disconnected\n");
            connected = 0;
            break;
        }
        if (fds[0].revents & (POLLIN | POLLHUP)) {
            ssize_t len = getline(&line, &capacity, stdin);
            if (len == -1) {
                if (ferror(stdin) && !stopped) { perror("getline"); failed = 1; }
                break;
            }
            while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
            request.receiver[0] = '\0';
            request.text[0] = '\0';
            if (!parse_command(line, &request)) continue;
            if (request.type == DISCONNECT) break;
            if (write_packet(server_fd, &request, sizeof(request)) == -1) {
                perror("write request");
                failed = 1;
                break;
            }
        }
        if (fds[0].revents & (POLLERR | POLLNVAL)) {
            fprintf(stderr, "Input closed\n");
            failed = 1;
            break;
        }
    }
    if (connected && !stopped) {
        request.type = DISCONNECT;
        if (write_packet(server_fd, &request, sizeof(request)) == -1 && errno != EPIPE) {
            perror("send disconnect");
        }
    }
    free(line);
    close_fd(fd);
    close_fd(server_fd);
    remove_fifo(path);
    printf("Client stopped\n");
    return failed;
}
