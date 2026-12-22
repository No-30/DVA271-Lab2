.testCC := gcc
CFLAGS := -Wall -Wextra -std=c11
CPPFLAGS :=
LDLIBS := -pthread -li2c

TARGET := test
SRC := test.c ltr303.c thread.c
HEADERS := ltr303.h thread.h

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(SRC) $(HEADERS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SRC) -o $@ $(LDLIBS)

clean:
	rm -f $(TARGET)

run: $(TARGET)
	./$(TARGET)