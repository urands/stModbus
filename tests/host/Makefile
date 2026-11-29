# stModbus host-side regression test
# Usage: make [CC=gcc] test   (or simply: make test)

ROOT    := $(CURDIR)/../..
CC      ?= gcc
CFLAGS  ?= -Wall -Wextra -Werror -g
CFLAGS  += -I$(ROOT)/include

LIB_SRC := $(ROOT)/src/modbus.c $(ROOT)/src/rtu/mbutils.c

TEST    := mbtest

.PHONY: test clean

test: $(TEST)
	./$(TEST)

$(TEST): mbtest.c $(LIB_SRC)
	$(CC) $(CFLAGS) $< $(LIB_SRC) -o $@

clean:
	rm -f $(TEST)
