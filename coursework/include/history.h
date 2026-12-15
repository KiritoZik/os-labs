#ifndef HISTORY_H
#define HISTORY_H

int save_message(const char *sender, const char *receiver, const char *text);
int show_history(int fd, const char *login, const char *receiver, const char *query);

#endif
