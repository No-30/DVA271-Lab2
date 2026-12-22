CC = gcc
CFLAGS = -Wall -Wextra -std=c11
LIBS = -li2c

TARGET = test

SRC = test.c ltr303.c

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET) $(LIBS)

clean:
	rm -f $(TARGET)

run: $(TARGET)
	./$(TARGET)