#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <stdlib.h>
#include <signal.h>
#include <termios.h>
#include "shell.h"

static int plain_promptline(char *prompt, char *line, int sizline)
{
    int n = 0;
    int too_long = 0;
    char previous = '\0';

    if (write(STDOUT_FILENO, prompt, strlen(prompt)) < 0) {
        perror("write");
        return -1;
    }

    char ch;
    ssize_t count;
    while ((count = read(STDIN_FILENO, &ch, 1)) != 0) {
        if (count < 0) {
            if (errno == EINTR) {
                continue;
            }
            perror("read");
            return -1;
        }
        if (ch == '\n' && previous == '\\') {
            if (!too_long) {
                line[n - 1] = ' ';
            }
            previous = ' ';
            continue;
        }
        if (n < sizline - 1) {
            line[n++] = ch;
        } else if (ch != '\n') {
            too_long = 1;
        }
        if (ch == '\n') {
            break;
        }
        previous = ch;
    }

    line[n] = '\0';
    if (too_long) {
        fputs("line too long\n", stderr);
        line[0] = '\0';
    }
    return n;
}

/* History is kept for the current shell session, before parseline modifies it. */
#define HISTORY_SIZE 100
static char *history[HISTORY_SIZE];
static int history_count;

static int read_byte(unsigned char *ch)
{
    ssize_t result;
    do {
        result = read(STDIN_FILENO, ch, 1);
    } while (result < 0 && errno == EINTR);
    return (int)result;
}

static void remember(const char *line)
{
    if (!*line || (history_count &&
                  strcmp(history[history_count - 1], line) == 0)) return;
    char *copy = malloc(strlen(line) + 1);
    if (!copy) return;
    strcpy(copy, line);
    if (history_count == HISTORY_SIZE) {
        free(history[0]);
        memmove(history, history + 1,
                (HISTORY_SIZE - 1) * sizeof(history[0]));
        --history_count;
    }
    history[history_count++] = copy;
}

int promptline(char *prompt, char *line, int sizline)
{
    struct termios saved, mode;
    if (!isatty(STDIN_FILENO))
        return plain_promptline(prompt, line, sizline);
    if (sizline < 2) return -1;
    if (tcgetattr(STDIN_FILENO, &saved) < 0) {
        perror("tcgetattr");
        return -1;
    }
    char *draft = malloc((size_t)sizline);
    if (!draft) return -1;
    mode = saved;
    mode.c_lflag &= ~(ICANON | ECHO | ISIG | IEXTEN);
    mode.c_cc[VMIN] = 1;
    mode.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &mode) < 0) {
        perror("tcsetattr");
        free(draft);
        return -1;
    }
    int n = 0, position = history_count, result = -1, interrupt = 0;
    line[0] = draft[0] = '\0';
    fputs(prompt, stdout);
    fflush(stdout);
    for (;;) {
        unsigned char ch;
        int count = read_byte(&ch);
        if (count <= 0) { result = count < 0 ? -1 : n; break; }
        if (ch == 3) { interrupt = 1; break; } /* Ctrl+C */
        if (ch == 4) { /* Ctrl+D: EOF on an empty line. */
            if (n == 0) { result = 0; break; }
            continue;
        }
        if (ch == '\n' || ch == '\r') {
            if (n && line[n - 1] == '\\') {
                line[n - 1] = ' ';
                fputc('\n', stdout);
                fflush(stdout);
                continue;
            }
            remember(line);
            line[n++] = '\n';
            line[n] = '\0';
            fputc('\n', stdout);
            result = n;
            break;
        }
        if (ch == 27) {
            unsigned char prefix, key;
            if (read_byte(&prefix) <= 0) break;
            if (prefix != '[' && prefix != 'O') continue;
            if (read_byte(&key) <= 0) break;
            if (key != 'A' && key != 'B') continue;
            if (key == 'A' && position > 0) {
                if (position == history_count) strcpy(draft, line);
                --position;
            } else if (key == 'B' && position < history_count) {
                ++position;
            } else continue;
            const char *text = position == history_count ? draft : history[position];
            snprintf(line, (size_t)sizline - 1, "%s", text);
            n = (int)strlen(line);
            fprintf(stdout, "\r\033[2K%s%s", prompt, line);
        } else if (ch == 127 || ch == 8 || ch == saved.c_cc[VERASE]) {
            if (n) {
                /* Erase a complete UTF-8 character, if present. */
                do { --n; } while (n && ((unsigned char)line[n] & 0xc0) == 0x80);
                line[n] = '\0';
                fputs("\b \b", stdout);
            }
        } else if ((ch >= 32 || ch == '\t') && n < sizline - 2) {
            line[n++] = (char)ch;
            line[n] = '\0';
            fputc(ch, stdout);
        }
        fflush(stdout);
    }
    fflush(stdout);
    int restored = tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    free(draft);
    if (interrupt) raise(SIGINT);
    return restored < 0 ? -1 : result;
}
