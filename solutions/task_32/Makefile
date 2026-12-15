CC = gcc
CFLAGS = -O2 -std=c11 -D_POSIX_C_SOURCE=200112L -Wall
LDFLAGS = -lrt -lsocket -lnsl

all: server client

server: server.c
	$(CC) $(CFLAGS) -o server server.c $(LDFLAGS)

client: client.c
	$(CC) $(CFLAGS) -o client client.c $(LDFLAGS)

clean:
	rm -f server client
