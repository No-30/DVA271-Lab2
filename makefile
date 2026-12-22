CC = aarch64-linux-gnu-gcc
CFLAGS = -O2 -Wall -Wextra

TARGET = test

all: $(TARGET)

$(TARGET): test.o ltr303.o
	$(CC) test.o ltr303.o -o $(TARGET)

test.o: test.c ltr303.h
	$(CC) $(CFLAGS) -c test.c

ltr303.o: ltr303.c ltr303.h
	$(CC) $(CFLAGS) -c ltr303.c

clean:
	rm -f *.o $(TARGET)

.PHONY: all clean