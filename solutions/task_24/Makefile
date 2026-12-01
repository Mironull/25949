CC = cc
CFLAGS = -O2
TARGET = mini_shell

all: $(TARGET)

$(TARGET): shell.c
	$(CC) $(CFLAGS) -o $@ shell.c

clean:
	rm -f $(TARGET)

.PHONY: all clean
