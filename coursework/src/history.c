#include "history.h"
#include "ipc.h"
#include "protocol.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int save_message(const char *sender, const char *receiver, const char *text) {
    time_t now = time(NULL);
    struct tm tm;
    char date[32];
    if (now == (time_t)-1 || localtime_r(&now, &tm) == NULL) return -1;
    if (strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", &tm) == 0) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(HISTORY_FILE, "a");
    if (file == NULL) return -1;

    int failed = 0;
    if (fprintf(file, "%s\t%s\t%s\t%s\n", date, sender, receiver, text) < 0) {
        perror("write history");
        failed = 1;
    }
    if (fclose(file) == EOF) {
        perror("close history");
        failed = 1;
    }
    return failed ? -1 : 0;
}

static int send_result(int fd, ReplyType type, const char *text) {
    Reply reply = {0};
    reply.type = type;
    int len = snprintf(reply.text, sizeof(reply.text), "%s", text);
    if (len < 0) { return -1; }
    if ((size_t)len >= sizeof(reply.text)) {
        errno = EOVERFLOW;
        return -1;
    }
    return write_packet(fd, &reply, sizeof(reply));
}

int show_history(int fd, const char *login, const char *receiver, const char *query) {
    FILE *file = fopen(HISTORY_FILE, "r");
    if (file == NULL) {
        if (errno == ENOENT) return send_result(fd, END, "Found: 0 messages");
        perror("open history");
        return send_result(fd, ERROR, "Cannot open history");
    }

    char line[REPLY_SIZE + 2];
    size_t found = 0;
    int failed = 0;

    while (!stopped && fgets(line, sizeof(line), file) != NULL) {
        char *newline = strchr(line, '\n');
        if (newline == NULL) continue;
        *newline = '\0';
        char *date = line;
        char *sender = strchr(date, '\t');
        if (sender == NULL) continue;
        *sender++ = '\0';
        char *target = strchr(sender, '\t');
        if (target == NULL) continue;
        *target++ = '\0';
        char *text = strchr(target, '\t');
        if (text == NULL) continue;
        *text++ = '\0';

        int direct = strcmp(sender, login) == 0 && strcmp(target, receiver) == 0;
        int reverse = strcmp(target, login) == 0 && strcmp(sender, receiver) == 0;
        if ((!direct && !reverse) || strstr(text, query) == NULL) continue;

        Reply reply = {0};
        reply.type = RECORD;
        int len = snprintf(reply.text, sizeof(reply.text), "%s %s -> %s: %s", date, sender, target, text);
        if (len < 0 || (size_t)len >= sizeof(reply.text)) continue;
        if (write_packet(fd, &reply, sizeof(reply)) == -1) {
            failed = 1;
            break;
        }
        found++;
    }
    int file_error = ferror(file);
    if (fclose(file) == EOF) {
        perror("close history");
        file_error = 1;
    }
    if (failed || stopped) return -1;
    if (file_error) return send_result(fd, ERROR, "Cannot read history");

    char result[64];
    int len = snprintf(result, sizeof(result), "Found: %zu messages", found);
    if (len < 0 || (size_t)len >= sizeof(result)) {
        return send_result(fd, ERROR, "Cannot format search result");
    }
    return send_result(fd, END, result);
}
