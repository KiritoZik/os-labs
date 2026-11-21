#include "functions.h"
#include "input.h"

int main(void) {
    Command cmd;
    int status;
    int failed = 0;

    while ((status = read_command(&cmd)) != 0) {
        if (status < 0) {
            if (status == -2) {
                perror("stdin");
                failed = 1;
                break;
            }

            fprintf(stderr, "Invalid input\n");
            continue;
        }

        float result;

        if (cmd.type == 1) {
            result = E(cmd.x);
        } else if (cmd.type == 2) {
            result = Square(cmd.A, cmd.B);
        } else {
            fprintf(stderr, "Unknown command\n");
            continue;
        }

        if (!isfinite(result)) {
            fprintf(stderr, "Invalid result\n");
            continue;
        }

        if (printf("%.6f\n", result) < 0) {
            perror("stdout");
            failed = 1;
            break;
        }
    }

    if (fflush(stdout) == EOF) {
        perror("stdout");
        failed = 1;
    }

    return failed;
}
