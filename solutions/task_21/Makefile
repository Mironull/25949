CC = cc
CFLAGS = -O2
TARGET = beeper

all: $(TARGET)

$(TARGET): beeper.c
	$(CC) $(CFLAGS) -o $@ beeper.c

clean:
	rm -f $(TARGET)

.PHONY: all clean
