#ifndef IPC_H
#define IPC_H

#include <signal.h>
#include <stddef.h>
#include <sys/types.h>

extern volatile sig_atomic_t stopped;

int setup_signals(void);
int valid_login(const char *login);
void client_path(char *path, pid_t pid);
int open_writer(const char *path);
int write_packet(int fd, const void *packet, size_t size);
int read_packet(int fd, void *packet, size_t size);
void close_fd(int fd);
void remove_fifo(const char *path);

#endif
