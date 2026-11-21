#include "input.h"
#include <dlfcn.h>

typedef struct {
    void* handle;
    float (*E)(int);
    float (*Square)(float, float);
} Library;

static int load_library(const char* path, Library* lib) {
    void* handle = dlopen(path, RTLD_NOW);

    if (handle == NULL) {
        fprintf(stderr, "dlopen: %s\n", dlerror());
        return 0;
    }

    float (*e)(int) = dlsym(handle, "E");
    float (*square)(float, float) = dlsym(handle, "Square");

    if (e == NULL || square == NULL) {
        fprintf(stderr, "Cannot find library functions\n");

        if (dlclose(handle) != 0)
            fprintf(stderr, "dlclose: %s\n", dlerror());

        return 0;
    }

    lib->handle = handle;
    lib->E = e;
    lib->Square = square;

    return 1;
}

int main(void) {
    const char* libraries[] = {
        "./libfirst.so",
        "./libsecond.so"
    };

    int current = 0;
    int failed = 0;
    Library lib;

    if (!load_library(libraries[current], &lib)) {
        fprintf(stderr, "Failed to load initial library\n");
        return 1;
    }

    Command cmd;
    int status;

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

        if (cmd.type == 0) {
            int next = 1 - current;
            Library new_lib;

            if (!load_library(libraries[next], &new_lib)) {
                fprintf(stderr, "Failed to switch library. Current library: %s\n", libraries[current]);
                continue;
            }

            if (dlclose(lib.handle) != 0) {
                fprintf(stderr, "dlclose: %s\n", dlerror());

                if (dlclose(new_lib.handle) != 0)
                    fprintf(stderr, "dlclose: %s\n", dlerror());

                return 1;
            }

            lib = new_lib;
            current = next;

            if (printf("Switched to %s\n", libraries[current]) < 0) {
                perror("stdout");
                failed = 1;
                break;
            }

            continue;
        }

        float result;

        if (cmd.type == 1) {
            result = lib.E(cmd.x);
        } else if (cmd.type == 2) {
            result = lib.Square(cmd.A, cmd.B);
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

    if (dlclose(lib.handle) != 0) {
        fprintf(stderr, "dlclose: %s\n", dlerror());
        failed = 1;
    }

    return failed;
}
