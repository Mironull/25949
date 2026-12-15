CC = gcc
CFLAGS = -O2 -std=c11 -D_POSIX_C_SOURCE=200112L -Wall
LDFLAGS = -lrt

all: server client

server: server.c
	$(CC) $(CFLAGS) -o server server.c $(LDFLAGS)

client: client.c
	$(CC) $(CFLAGS) -o client client.c $(LDFLAGS)

clean:
	rm -f server client

.PHONY: demo
demo: all
	./server & server_pid=$$!; \
	sleep 1; \
	./client -p Alice & client1=$$!; \
	./client -p Bob & client2=$$!; \
	wait $$client1 $$client2; \
	kill -TERM $$server_pid 2>/dev/null || true; \
	wait $$server_pid 2>/dev/null || true
