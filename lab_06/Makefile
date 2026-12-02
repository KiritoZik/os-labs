CC = gcc
CFLAGS = -std=c17 -O2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L
CPPFLAGS = -Iinclude $(shell pkg-config --cflags libzmq)
LDLIBS = $(shell pkg-config --libs libzmq)

BIN_DIR ?= $(HOME)
BIN_DIR := $(abspath $(BIN_DIR))
COMMON = src/utils.c src/protocol.c
HEADERS = $(wildcard include/*.h)

.PHONY: all run clean

all: $(BIN_DIR)/controller $(BIN_DIR)/worker

$(BIN_DIR)/controller: src/controller.c src/tree.c $(COMMON) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o $@ $(LDLIBS)

$(BIN_DIR)/worker: src/worker.c $(COMMON) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o $@ $(LDLIBS)

run: all
	cd "$(BIN_DIR)" && ./controller

clean:
	rm -f "$(BIN_DIR)/controller" "$(BIN_DIR)/worker"