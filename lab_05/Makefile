CC = gcc
CFLAGS = -std=c17 -O2 -Wall -Wextra
LIBFLAGS = -fPIC -shared

LIB1 = $(HOME)/libfirst.so
LIB2 = $(HOME)/libsecond.so
TARGET1 = $(HOME)/program1
TARGET2 = $(HOME)/program2

.PHONY: all run run1 run2 clean

all: $(LIB1) $(LIB2) $(TARGET1) $(TARGET2)

$(LIB1): src/first.c src/functions.h
	$(CC) $(CFLAGS) $(LIBFLAGS) src/first.c -o $(LIB1) -lm

$(LIB2): src/second.c src/functions.h
	$(CC) $(CFLAGS) $(LIBFLAGS) src/second.c -o $(LIB2)

$(TARGET1): src/program1.c src/functions.h src/input.h $(LIB1)
	$(CC) $(CFLAGS) src/program1.c -o $(TARGET1) -L$(HOME) -lfirst

$(TARGET2): src/program2.c src/input.h $(LIB1) $(LIB2)
	$(CC) $(CFLAGS) src/program2.c -o $(TARGET2) -ldl

run: run2

run1: all
	LD_LIBRARY_PATH="$(HOME)" $(TARGET1)

run2: all
	cd $(HOME) && ./program2

clean:
	rm -f $(LIB1) $(LIB2) $(TARGET1) $(TARGET2)
