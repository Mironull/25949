CC = cc
CFLAGS = -O2
TARGET = my_ls

all: $(TARGET)

$(TARGET): my_ls.c
	$(CC) $(CFLAGS) -o $@ my_ls.c

clean:
	rm -f $(TARGET)

.PHONY: all clean
