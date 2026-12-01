#define __EXTENSIONS__
#include <ctype.h>
#include <errno.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define MAX_LINE 40

static struct termios saved_termios;
static int terminal_changed;
static unsigned char line[MAX_LINE + 1];
static size_t length;
static size_t rendered_rows = 1;
static unsigned char erase_character;
static unsigned char kill_character;

static void restore_terminal(void)
{
    if (terminal_changed)
        (void)tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_termios);
}

static void redraw(void)
{
    size_t i;
    size_t start;
    size_t column;
    size_t rows;

    if (rendered_rows > 1)
        printf("\033[%zuA\r", rendered_rows - 1);
    for (i = 0; i < rendered_rows; ++i) {
        fputs("\033[K", stdout);
        if (i + 1 < rendered_rows)
            putchar('\n');
    }
    if (rendered_rows > 1)
        printf("\033[%zuA\r", rendered_rows - 1);
    column = 0;
    rows = 1;
    start = 0;
    i = 0;
    while (i < length) {
        size_t word_end;
        size_t word_length;

        while (i < length && line[i] == ' ') {
            putchar(' ');
            ++column;
            ++i;
        }
        start = i;
        while (i < length && line[i] != ' ')
            ++i;
        word_end = i;
        word_length = word_end - start;
        if (word_length != 0) {
            if (column != 0 && column + word_length > MAX_LINE) {
                putchar('\n');
                column = 0;
                ++rows;
            }
            fwrite(line + start, 1, word_length, stdout);
            column += word_length;
        }
    }
    fputs("\033[K", stdout);
    rendered_rows = rows;
    fflush(stdout);
}

static void erase_last_character(void)
{
    if (length != 0)
        --length;
}

static void erase_last_word(void)
{
    while (length != 0 && line[length - 1] == ' ')
        --length;
    while (length != 0 && line[length - 1] != ' ')
        --length;
}

int main(void)
{
    unsigned char c;

    (void)setlocale(LC_CTYPE, "");
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "line_editor requires a terminal\n");
        return EXIT_FAILURE;
    }
    if (tcgetattr(STDIN_FILENO, &saved_termios) == -1) {
        perror("tcgetattr");
        return EXIT_FAILURE;
    }
    erase_character = (unsigned char)saved_termios.c_cc[VERASE];
    kill_character = (unsigned char)saved_termios.c_cc[VKILL];
    {
        struct termios raw = saved_termios;
        raw.c_lflag &= (tcflag_t) ~(ECHO | ICANON | IEXTEN);
        raw.c_iflag &= (tcflag_t) ~(IXON | ICRNL);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) {
            perror("tcsetattr");
            return EXIT_FAILURE;
        }
    }
    terminal_changed = 1;
    atexit(restore_terminal);

    for (;;) {
        ssize_t count = read(STDIN_FILENO, &c, 1);
        if (count == -1) {
            if (errno == EINTR)
                continue;
            perror("read");
            return EXIT_FAILURE;
        }
        if (count == 0)
            break;
        if (c == 4) {
            if (length == 0)
                break;
            putchar('\a');
        } else if (c == erase_character || c == 127) {
            erase_last_character();
        } else if (c == kill_character) {
            length = 0;
        } else if (c == 23) {
            erase_last_word();
        } else if (c == '\n' || c == '\r') {
            putchar('\n');
            length = 0;
            rendered_rows = 1;
        } else if (isprint((unsigned char)c) && length < MAX_LINE) {
            line[length++] = c;
        } else if (!isprint((unsigned char)c)) {
            putchar('\a');
        } else {
            putchar('\a');
        }
        redraw();
    }
    putchar('\n');
    return EXIT_SUCCESS;
}
