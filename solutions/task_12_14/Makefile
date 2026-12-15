CC = gcc
CFLAGS = -O2 -std=c11 -D_POSIX_C_SOURCE=200112L -DDEBUG
LDFLAGS =
TARGET = myshell
SRCS = shell.c promptline.c parseline.c
OBJS = $(SRCS:.c=.o)

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $(TARGET) $(OBJS) $(LDFLAGS)

%.o: %.c shell.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(TARGET) $(OBJS)

.PHONY: all clean
