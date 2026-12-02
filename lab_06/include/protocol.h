#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <sys/types.h>
#include <stddef.h>
#include <zmq.h>

#define MAX_ROUTE 64
#define MAX_NUMBERS 100000000

typedef enum {
    MSG_READY,
    MSG_EXEC,
    MSG_RESULT,
    MSG_PING,
    MSG_PONG,
    MSG_REPARENT,
    MSG_REPARENT_ACK,
    MSG_STOP
} MessageType;

typedef enum {
    STATUS_OK,
    STATUS_UNAVAILABLE,
    STATUS_INVALID
} MessageStatus;

typedef struct {
    MessageType type;
    MessageStatus status;
    unsigned long long request_id;
    int id;
    pid_t pid;
    char endpoint[128];
    int route[MAX_ROUTE];
    size_t route_length;
    size_t route_pos;
    int count;
    long long result;
} Message;

int create_packet(zmq_msg_t* packet, const Message* message);
int send_packet(void* socket, const int* receiver, zmq_msg_t* packet);
int send_header(void* socket, const int* receiver, const Message* message);
int recv_packet(void* socket, int router, Message* message, zmq_msg_t* packet);
int close_packet(zmq_msg_t* packet);
MessageType reply_type(MessageType type);

#endif