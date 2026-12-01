CC = cc
CFLAGS = -O2
TARGET = line_editor

all: $(TARGET)

$(TARGET): line_editor.c
	$(CC) $(CFLAGS) -o $@ line_editor.c

clean:
	rm -f $(TARGET)

.PHONY: all clean
