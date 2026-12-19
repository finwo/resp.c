CC = gcc

include lib/.dep/config.mk

CFLAGS += -Wall -Wextra -pthread

SRC += ../../src/resp.c

BIN = test_sched

all: $(BIN)

$(BIN): test.c $(SRC)
	$(CC) $(CFLAGS) -o $@ $< $(SRC)

run: $(BIN)
	./$(BIN)

clean:
	rm -f $(BIN)

.PHONY: all run clean
