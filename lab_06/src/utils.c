
#include "utils.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <zmq.h>

int parse_id(const char* text, int* id) {
    if (!text) { return 0; }

    char* end;
    errno = 0;

    long value = strtol(text, &end, 10);

    if (errno == ERANGE || end == text || *end != '\0' ||
        value < INT_MIN || value > INT_MAX) {
        return 0;
    }

    *id = (int)value;

    return 1;
}

int cleanup(void* context, void* first, void* second, int status) {
    if (first && zmq_close(first) == -1) {
        fprintf(stderr, "Close error: %s\n", zmq_strerror(zmq_errno()));
        status = 1;
    }

    if (second && zmq_close(second) == -1) {
        fprintf(stderr, "Close error: %s\n", zmq_strerror(zmq_errno()));
        status = 1;
    }

    if (context) {
        while (zmq_ctx_term(context) == -1) {
            if (errno == EINTR) { continue; }

            fprintf(stderr, "Context error: %s\n", zmq_strerror(zmq_errno()));
            status = 1;
            break;
        }
    }

    return status;
}

void* create_socket(void* context, int type) {
    void* socket = zmq_socket(context, type);

    if (!socket) {
        fprintf(stderr, "Socket error: %s\n", zmq_strerror(zmq_errno()));
        return NULL;
    }

    int timeout = SOCKET_TIMEOUT_MS;
    int linger = 0;
    int enabled = 1;

    if (zmq_setsockopt(socket, ZMQ_RCVTIMEO, &timeout, sizeof(timeout)) == -1 ||
        zmq_setsockopt(socket, ZMQ_SNDTIMEO, &timeout, sizeof(timeout)) == -1 ||
        zmq_setsockopt(socket, ZMQ_LINGER, &linger, sizeof(linger)) == -1 ||
        (type == ZMQ_ROUTER &&
         (zmq_setsockopt(socket, ZMQ_ROUTER_MANDATORY, &enabled, sizeof(enabled)) == -1 ||
          zmq_setsockopt(socket, ZMQ_ROUTER_HANDOVER, &enabled, sizeof(enabled)) == -1)) ||
        (type == ZMQ_DEALER &&
         zmq_setsockopt(socket, ZMQ_IMMEDIATE, &enabled, sizeof(enabled)) == -1)) {

        fprintf(stderr, "Socket option error: %s\n", zmq_strerror(zmq_errno()));
        cleanup(NULL, socket, NULL, 1);

        return NULL;
    }

    return socket;
}

void* connect_parent(void* context, int id, const char* endpoint) {
    char identity[32];
    int length = snprintf(identity, sizeof(identity), "%d", id);

    if (length < 0 || length >= (int)sizeof(identity)) { return NULL; }

    void* socket = create_socket(context, ZMQ_DEALER);

    if (!socket) { return NULL; }

    if (zmq_setsockopt(socket, ZMQ_ROUTING_ID, identity, (size_t)length) == -1 ||
        zmq_connect(socket, endpoint) == -1) {

        fprintf(stderr, "Connect error: %s\n", zmq_strerror(zmq_errno()));
        cleanup(NULL, socket, NULL, 1);

        return NULL;
    }

    return socket;
}

int bind_socket(void* socket, char* endpoint, size_t size) {
    if (zmq_bind(socket, "tcp://127.0.0.1:*") == -1 ||
        zmq_getsockopt(socket, ZMQ_LAST_ENDPOINT, endpoint, &size) == -1) {

        fprintf(stderr, "Bind error: %s\n", zmq_strerror(zmq_errno()));

        return -1;
    }

    return 0;
}

long long monotonic_ms(void) {
    struct timespec time;

    if (clock_gettime(CLOCK_MONOTONIC, &time) == -1) {
        perror("clock_gettime");
        return -1;
    }

    return (long long)time.tv_sec * 1000 + time.tv_nsec / 1000000;
}
