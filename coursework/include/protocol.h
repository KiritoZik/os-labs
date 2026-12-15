#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <sys/types.h>

#define SERVER_FIFO "server.fifo"
#define HISTORY_FILE "history.txt"
#define MAX_CLIENTS 32
#define LOGIN_SIZE 32
#define TEXT_SIZE 512
#define PATH_SIZE 64
#define REPLY_SIZE 640

typedef enum {
    CONNECT, SEND, HISTORY, SEARCH, USERS, DISCONNECT
} CommandType;

typedef enum {
    OK, ERROR, MESSAGE, RECORD, END, INFO
} ReplyType;

typedef struct {
    CommandType type;
    pid_t pid;
    char login[LOGIN_SIZE];
    char receiver[LOGIN_SIZE];
    char text[TEXT_SIZE];
} Request;

typedef struct {
    ReplyType type;
    char text[REPLY_SIZE];
} Reply;

#endif
