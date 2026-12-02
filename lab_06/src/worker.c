#include "utils.h"
#include "protocol.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static int reparent_worker(void* context, void** parent, Message* message) {
    message->status = STATUS_UNAVAILABLE;

    if (!memchr(message->endpoint, '\0', sizeof(message->endpoint))) {
        message->status = STATUS_INVALID;
        return send_header(*parent, NULL, message);
    }

    void* next = connect_parent(context, message->id, message->endpoint);

    if (!next) { return send_header(*parent, NULL, message); }

    message->status = STATUS_OK;

    if (send_header(next, NULL, message) == -1) {
        cleanup(NULL, next, NULL, 0);
        message->status = STATUS_UNAVAILABLE;
        return send_header(*parent, NULL, message);
    }

    void* old = *parent;
    *parent = next;

    return cleanup(NULL, old, NULL, 0) ? -1 : 0;
}

static int handle_parent(void* context, void** parent, void* children, int id) {
    Message message;
    zmq_msg_t packet;

    if (recv_packet(*parent, 0, &message, &packet) == -1) { return -1; }

    if ((message.type != MSG_EXEC && message.type != MSG_PING &&
         message.type != MSG_REPARENT && message.type != MSG_STOP) ||
        !message.route_length || message.route_length > MAX_ROUTE ||
        message.route_pos >= message.route_length ||
        message.route[message.route_pos] != id ||
        message.route[message.route_length - 1] != message.id) {

        close_packet(&packet);
        errno = EPROTO;
        return -1;
    }

    MessageType type = message.type;

    if (message.route_pos + 1 < message.route_length) {
        message.route_pos++;
        memcpy(zmq_msg_data(&packet), &message, sizeof(Message));

        if (send_packet(children, &message.route[message.route_pos], &packet) == 0) {
            return close_packet(&packet);
        }

        message.status = STATUS_UNAVAILABLE;
    } else {
        message.status = STATUS_OK;

        if (type == MSG_EXEC) {
            unsigned char* data = zmq_msg_data(&packet);
            data += sizeof(Message);

            message.result = 0;

            for (int i = 0; i < message.count; i++) {
                int number;
                memcpy(&number, data + (size_t)i * sizeof(int), sizeof(int));
                message.result += number;
            }
        }
    }

    if (close_packet(&packet) == -1) { return -1; }
    if (type == MSG_STOP) { return message.status == STATUS_OK ? 1 : 0; }

    message.type = reply_type(type);
    message.count = 0;

    if (type == MSG_REPARENT && message.status == STATUS_OK) {
        return reparent_worker(context, parent, &message);
    }

    return send_header(*parent, NULL, &message);
}

static int handle_children(void* parent, void* children) {
    Message message;
    zmq_msg_t packet;

    if (recv_packet(children, 1, &message, &packet) == -1) { return -1; }
    if (close_packet(&packet) == -1) { return -1; }

    if (message.type != MSG_READY && message.type != MSG_RESULT &&
        message.type != MSG_PONG && message.type != MSG_REPARENT_ACK) {

        errno = EPROTO;
        return -1;
    }

    return send_header(parent, NULL, &message);
}

int main(int argc, char** argv) {
    Message ready = {0};

    if (argc != 3 || !parse_id(argv[1], &ready.id)) {
        fprintf(stderr, "Invalid worker arguments\n");
        return 1;
    }

    void* context = zmq_ctx_new();

    if (!context) {
        fprintf(stderr, "Context error: %s\n", zmq_strerror(zmq_errno()));
        return cleanup(NULL, NULL, NULL, 1);
    }

    void* children = create_socket(context, ZMQ_ROUTER);

    if (!children || bind_socket(children, ready.endpoint, sizeof(ready.endpoint)) == -1) {
        return cleanup(context, NULL, children, 1);
    }

    void* parent = connect_parent(context, ready.id, argv[2]);

    if (!parent) { return cleanup(context, NULL, children, 1); }

    ready.type = MSG_READY;
    ready.pid = getpid();

    if (send_header(parent, NULL, &ready) == -1) {
        fprintf(stderr, "Ready error: %s\n", zmq_strerror(zmq_errno()));
        return cleanup(context, parent, children, 1);
    }

    zmq_pollitem_t items[] = {
        {parent, 0, ZMQ_POLLIN, 0},
        {children, 0, ZMQ_POLLIN, 0}
    };

    int status = 0;

    while (1) {
        if (zmq_poll(items, 2, -1) == -1) {
            if (errno == EINTR) { continue; }

            fprintf(stderr, "Poll error: %s\n", zmq_strerror(zmq_errno()));
            status = 1;
            break;
        }

        if (items[0].revents & ZMQ_POLLIN) {
            int result = handle_parent(context, &parent, children, ready.id);

            if (result == 1) { break; }

            if (result == -1) {
                fprintf(stderr, "Request error: %s\n", zmq_strerror(zmq_errno()));
            }

            items[0].socket = parent;
        }

        if (items[1].revents & ZMQ_POLLIN) {
            if (handle_children(parent, children) == -1) {
                fprintf(stderr, "Forward error: %s\n", zmq_strerror(zmq_errno()));
            }
        }
    }

    return cleanup(context, parent, children, status);
}