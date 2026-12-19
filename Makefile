CC       ?= cc
CFLAGS   ?= -Wall -Wextra -O2 -D_GNU_SOURCE -std=c11
DBGFLAGS ?= -g3 -Wall -Wextra -Wshadow -Wconversion -Wpedantic -O0 -DDEBUG -fsanitize=address,leak,undefined -D_GNU_SOURCE -std=c11
TARGET    = ct
DBG       = $(TARGET)-debug
SRCS     := $(wildcard src/*.c)
HDRS     := $(wildcard src/*.h)

.PHONY: all run run-debug clean debug

all: $(TARGET)

$(TARGET): $(SRCS) $(HDRS)
	$(CC) $(CFLAGS) -o $@ $(SRCS)

debug: $(DBG)

$(DBG): $(SRCS) $(HDRS)
	$(CC) $(DBGFLAGS) -o $@ $(SRCS)

run: $(TARGET)
	./$(TARGET)

run-debug: $(DBG)
	./$(DBG)

clean:
	rm -f $(TARGET) $(DBG) src/*.o
