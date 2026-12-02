#ifndef UTILS_H
#define UTILS_H

#include <stddef.h>

#define SOCKET_TIMEOUT_MS 3000

int parse_id(const char* text, int* id);
void* create_socket(void* context, int type);
void* connect_parent(void* context, int id, const char* endpoint);
int bind_socket(void* socket, char* endpoint, size_t size);
int cleanup(void* context, void* first, void* second, int status);
long long monotonic_ms(void);

#endif