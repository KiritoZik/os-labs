CC = gcc
CFLAGS = -std=c17 -O2 -Wall -Wextra -D_POSIX_C_SOURCE=200809L
CPPFLAGS = -Iinclude

BIN_DIR ?= $(HOME)
BIN_DIR := $(abspath $(BIN_DIR))
COMMON = src/ipc.c
HEADERS = $(wildcard include/*.h)

.PHONY: all run clean

all: $(BIN_DIR)/server $(BIN_DIR)/client

$(BIN_DIR)/server: src/server.c src/history.c $(COMMON) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o $@

$(BIN_DIR)/client: src/client.c $(COMMON) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(filter %.c,$^) -o $@

run: all
	cd "$(BIN_DIR)" && ./server

clean:
	rm -f "$(BIN_DIR)/server" "$(BIN_DIR)/client"