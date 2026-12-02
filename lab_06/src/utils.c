#include "protocol.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

MessageType reply_type(MessageType type) {
    if (type == MSG_EXEC) { return MSG_RESULT; }
    if (type == MSG_PING) { return MSG_PONG; }
    return MSG_REPARENT_ACK;
}

static size_t packet_size(const Message* message) {
    if (message->type < MSG_READY || message->type > MSG_STOP) { return 0; }
    if (message->type != MSG_EXEC) { return sizeof(Message); }
    if (message->count < 1 || message->count > MAX_NUMBERS) { return 0; }

    return sizeof(Message) + (size_t)message->count * sizeof(int);
}

int close_packet(zmq_msg_t* packet) {
    if (zmq_msg_close(packet) == -1) {
        fprintf(stderr, "Message close error: %s\n", zmq_strerror(zmq_errno()));
        return -1;
    }

    return 0;
}

int create_packet(zmq_msg_t* packet, const Message* message) {
    size_t size = packet_size(message);

    if (!size) {
        errno = EINVAL;
        return -1;
    }

    if (zmq_msg_init_size(packet, size) == -1) { return -1; }

    memcpy(zmq_msg_data(packet), message, sizeof(Message));

    return 0;
}

int send_packet(void* socket, const int* receiver, zmq_msg_t* packet) {
    int flags = receiver ? ZMQ_DONTWAIT : 0;

    if (receiver) {
        char identity[32];
        int length = snprintf(identity, sizeof(identity), "%d", *receiver);

        if (length < 0 || length >= (int)sizeof(identity)) {
            errno = EINVAL;
            return -1;
        }

        if (zmq_send(socket, identity, (size_t)length, flags | ZMQ_SNDMORE) == -1) { return -1; }
    }

    return zmq_msg_send(packet, socket, flags) == -1 ? -1 : 0;
}

int send_header(void* socket, const int* receiver, const Message* message) {
    if (message->type == MSG_EXEC) {
        errno = EINVAL;
        return -1;
    }

    zmq_msg_t packet;

    if (create_packet(&packet, message) == -1) { return -1; }

    int result = send_packet(socket, receiver, &packet);
    int saved = errno;

    if (close_packet(&packet) == -1) { return -1; }

    errno = saved;

    return result;
}

static int reject_packet(void* socket) {
    int more;
    size_t size = sizeof(more);

    while (1) {
        if (zmq_getsockopt(socket, ZMQ_RCVMORE, &more, &size) == -1) { return -1; }
        if (!more) { break; }

        char byte;

        if (zmq_recv(socket, &byte, sizeof(byte), 0) == -1) { return -1; }
    }

    errno = EPROTO;

    return -1;
}

int recv_packet(void* socket, int router, Message* message, zmq_msg_t* packet) {
    if (router) {
        unsigned char identity[255];
        int more;
        size_t size = sizeof(more);

        if (zmq_recv(socket, identity, sizeof(identity), 0) == -1 ||
            zmq_getsockopt(socket, ZMQ_RCVMORE, &more, &size) == -1) {
            return -1;
        }

        if (!more) { return reject_packet(socket); }
    }

    if (zmq_msg_init(packet) == -1) { return -1; }

    int size = zmq_msg_recv(packet, socket, 0);

    if (size == -1) {
        int saved = errno;

        if (close_packet(packet) == -1) { return -1; }

        errno = saved;

        return -1;
    }

    if ((size_t)size >= sizeof(Message) && !zmq_msg_more(packet)) {
        memcpy(message, zmq_msg_data(packet), sizeof(Message));

        if (packet_size(message) == (size_t)size) { return 0; }
    }

    if (close_packet(packet) == -1) { return -1; }

    return reject_packet(socket);
}