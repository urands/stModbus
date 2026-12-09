# stModbus host-side regression test
# Usage: make [CC=gcc] test   (or simply: make test)

ROOT    := $(CURDIR)/../..
CC      ?= gcc
CXX     ?= g++
CFLAGS  ?= -Wall -Wextra -Werror -g
CFLAGS  += -I$(ROOT)/include -DSTMODBUS_COUNT_FUNC=2 -DSTMODBUS_COUNT_CONTEXT=2
CFLAGS  += -DSTMODBUS_USE_CRITICAL_SECTIONS=1
CFLAGS  += -DstmbEnterCriticalSection=cs_enter -DstmbLeaveCriticalSection=cs_leave
CFLAGS  += -include $(ROOT)/tests/host/cstest.h

LIB_SRC := $(ROOT)/src/modbus.c $(ROOT)/src/rtu/mbutils.c

TEST    := mbtest

.PHONY: test test-san c++link clean

# ASan/UBSan: only where the sanitizer runtime is available (not MSYS2/MinGW)
ifneq ($(OS),Windows_NT)
test: test-san c++link

$(TEST)-san: mbtest.c $(LIB_SRC)
	$(CC) $(CFLAGS) -g -fsanitize=address,undefined -fno-sanitize-recover=all $< $(LIB_SRC) -o $@

test-san: $(TEST)-san
	./$(TEST)-san
else
test: $(TEST) c++link
	./$(TEST)
endif

$(TEST): mbtest.c $(LIB_SRC)
	$(CC) $(CFLAGS) $< $(LIB_SRC) -o $@

# C++ compatibility: the headers must be includable from C++ and the
# library must link with a C++ translation unit (extern "C" linkage).
# Built with plain flags (no critical sections) so no cs_* symbols are needed.
c++link: $(ROOT)/tests/host/cxxlink.cpp $(LIB_SRC)
	$(CC) -Wall -Wextra -Werror -I$(ROOT)/include -c $(ROOT)/src/modbus.c -o mb_c.o
	$(CC) -Wall -Wextra -Werror -I$(ROOT)/include -c $(ROOT)/src/rtu/mbutils.c -o mbu_c.o
	$(CXX) -Wall -Wextra -Werror -I$(ROOT)/include $< mb_c.o mbu_c.o -o $@

clean:
	rm -f $(TEST) $(TEST)-san c++link mb_c.o mbu_c.o
