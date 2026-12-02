# stModbus host-side regression test
# Usage: make [CC=gcc] test   (or simply: make test)

ROOT    := $(CURDIR)/../..
CC      ?= gcc
CFLAGS  ?= -Wall -Wextra -Werror -g
CFLAGS  += -I$(ROOT)/include

LIB_SRC := $(ROOT)/src/modbus.c $(ROOT)/src/rtu/mbutils.c

TEST    := mbtest

.PHONY: test test-san clean

# ASan/UBSan: only where the sanitizer runtime is available (not MSYS2/MinGW)
ifneq ($(OS),Windows_NT)
test: test-san

$(TEST)-san: mbtest.c $(LIB_SRC)
	$(CC) $(CFLAGS) -g -fsanitize=address,undefined -fno-sanitize-recover=all $< $(LIB_SRC) -o $@

test-san: $(TEST)-san
	./$(TEST)-san
else
test: $(TEST)
	./$(TEST)
endif

$(TEST): mbtest.c $(LIB_SRC)
	$(CC) $(CFLAGS) $< $(LIB_SRC) -o $@

clean:
	rm -f $(TEST) $(TEST)-san
