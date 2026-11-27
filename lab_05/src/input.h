#ifndef INPUT_H
#define INPUT_H

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int type;
    int x;
    float A, B;
} Command;

static int parse_int(const char **p, int *result) {
    char *end;
    errno = 0;
    long value = strtol(*p, &end, 10);

    if (end == *p || errno == ERANGE ||
        value < INT_MIN || value > INT_MAX ||
        (*end != '\0' && !isspace((unsigned char)*end)))
        return 0;

    *result = (int)value;
    *p = end;
    return 1;
}

static int parse_float(const char **p, float *result) {
    char *end;
    errno = 0;
    float value = strtof(*p, &end);

    if (end == *p || errno == ERANGE ||
        !isfinite(value) ||
        (*end != '\0' && !isspace((unsigned char)*end)))
        return 0;

    *result = value;
    *p = end;
    return 1;
}

static int at_end(const char *p) {
    while (isspace((unsigned char)*p))
        p++;

    return *p == '\0';
}

/*
 *  1 = корректная команда
 *  0 = конец ввода
 * -1 = неправильная команда
 * -2 = ошибка чтения
 */
static int read_command(Command *cmd) {
    char line[256];

    while (fgets(line, sizeof(line), stdin)) {
        size_t len = strlen(line);

        if (len == sizeof(line) - 1 && line[len - 1] != '\n') {
            int c = getchar();

            if (c != '\n' && c != EOF) {
                while ((c = getchar()) != '\n' && c != EOF) {}
                return ferror(stdin) ? -2 : -1;
            }

            if (ferror(stdin))
                return -2;
        }

        const char *p = line;

        if (at_end(p))
            continue;

        if (!parse_int(&p, &cmd->type))
            return -1;

        if (cmd->type == 1) {
            if (!parse_int(&p, &cmd->x) || cmd->x <= 0)
                return -1;

        } else if (cmd->type == 2) {
            if (!parse_float(&p, &cmd->A) ||
                !parse_float(&p, &cmd->B) ||
                cmd->A <= 0 || cmd->B <= 0)
                return -1;
        }

        return at_end(p) ? 1 : -1;
    }

    return ferror(stdin) ? -2 : 0;
}

#endif
