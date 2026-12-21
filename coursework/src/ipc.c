#include "ipc.h"
#include "protocol.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

volatile sig_atomic_t stopped = 0;

_Static_assert(sizeof(Request) <= PIPE_BUF, "Request exceeds PIPE_BUF");
_Static_assert(sizeof(Reply) <= PIPE_BUF, "Reply exceeds PIPE_BUF");

static void stop_handler(int sig) {
    (void)sig;
    stopped = 1;
}

int setup_signals(void) {
    struct sigaction action = {0};
    action.sa_handler = stop_handler;
    if (sigemptyset(&action.sa_mask) == -1) return -1;
    if (sigaction(SIGINT, &action, NULL) == -1) return -1;
    if (sigaction(SIGTERM, &action, NULL) == -1) return -1;
    action.sa_handler = SIG_IGN;
    return sigaction(SIGPIPE, &action, NULL);
}

int valid_login(const char *login) {
    size_t len = strlen(login);
    if (len == 0 || len >= LOGIN_SIZE) return 0;
    return strspn(login, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == len;
}

int client_path(char *path, pid_t pid) {
    int len = snprintf(path, PATH_SIZE, "client_%ld.fifo", (long)pid);
    if (len < 0) { return -1; }
    if (len >= PATH_SIZE) {
        errno = ENAMETOOLONG;
        return -1;
    }
    return 0;
}

int open_writer(const char *path) {
    int fd = open(path, O_WRONLY | O_NONBLOCK | O_NOFOLLOW);
    if (fd == -1) return -1;

    struct stat st;
    if (fstat(fd, &st) == -1) {
        int saved = errno;
        close_fd(fd);
        errno = saved;
        return -1;
    }
    if (!S_ISFIFO(st.st_mode)) {
        close_fd(fd);
        errno = EINVAL;
        return -1;
    }
    return fd;
}

int write_packet(int fd, const void *packet, size_t size) {
    while (!stopped) {
        ssize_t written = write(fd, packet, size);
        if (written == (ssize_t)size) return 0;
        if (written >= 0) { errno = EIO; return -1; }
        if (errno == EINTR) continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK) return -1;

        struct pollfd pfd = {fd, POLLOUT, 0};
        int status = poll(&pfd, 1, 1000);
        if (status == -1) return -1;
        if (status == 0) { errno = ETIMEDOUT; return -1; }
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            errno = EPIPE;
            return -1;
        }
    }
    errno = EINTR;
    return -1;
}

// 1 - packet, 0 - EOF, -1 - error. Only one reader per FIFO.
int read_packet(int fd, void *packet, size_t size) {
    size_t total = 0;
    while (total < size) {
        ssize_t count = read(fd, (char *)packet + total, size - total);
        if (count > 0) {
            total += (size_t)count;
        } else if (count == 0) {
            if (total == 0) return 0;
            errno = EIO;
            return -1;
        } else if (errno == EINTR && !stopped) {
            continue;
        } else {
            if (total != 0) errno = EIO;
            return -1;
        }
    }
    return 1;
}

void close_fd(int fd) {
    if (fd >= 0 && close(fd) == -1) perror("close");
}

void remove_fifo(const char *path) {
    if (unlink(path) == -1 && errno != ENOENT) perror("unlink");
}
