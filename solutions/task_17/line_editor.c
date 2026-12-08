#define __EXTENSIONS__
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

#define BUFFER_SIZE 4096
#define MAX_LINE 40
#define PROMPT "> "

#define CTRL_KEY(c) ((unsigned char)((c) & 0x1f))

static const char help_text[] =
    "line_editor - line editor: edit a line with terminal echo and canonical\n"
    "processing turned off\n"
    "\n"
    "Usage:\n"
    "  ./line_editor                start the editor\n"
    "  ./line_editor -h | --help    show this help and exit\n"
    "\n"
    "Description:\n"
    "  The program turns off echo and canonical processing of the terminal\n"
    "  (flags ECHO, ICANON, IEXTEN), so the erase character is no longer handled\n"
    "  by the driver. Keyboard input is read one character at a time and is\n"
    "  shown on the terminal by these rules:\n"
    "  1. Every typed character appears on the screen immediately.\n"
    "  2. ERASE deletes the last character of the current line.\n"
    "  3. KILL deletes all characters of the current line.\n"
    "  4. Ctrl-W deletes the last word together with the spaces around it.\n"
    "  5. Ctrl-D on an empty line terminates the program.\n"
    "  6. All other non-printable characters ring the bell: Ctrl-G is written\n"
    "     to the terminal.\n"
    "  7. The line length is limited to 40 characters. A word that crosses the\n"
    "     40th column is moved to the start of the next line as a whole. A word\n"
    "     longer than 40 characters is cut at the 40th column.\n"
    "\n"
    "Keys:\n"
    "  printable characters  add a character to the line (up to 4096 characters)\n"
    "  ERASE (Backspace)     delete the last character; taken from the terminal\n"
    "                        settings, Delete (127) is also recognised\n"
    "  KILL (usually Ctrl-U) delete the whole line; taken from the terminal settings\n"
    "  Ctrl-W                delete the last word together with the spaces around it\n"
    "  Enter                 finish the line and start a new one with the \"> \" prompt\n"
    "  Ctrl-D                empty line: terminate the program; otherwise ignored\n"
    "  other non-printable   ring the bell (Ctrl-G), including Ctrl-C\n"
    "\n"
    "Example:\n"
    "  $ ./line_editor\n"
    "  > Hello World\n"
    "  > Hello          (Ctrl-W: \"World\" and the space before it are gone)\n"
    "  >                (Ctrl-U: the line is cleared)\n"
    "  Exiting...       (Ctrl-D on an empty line)\n"
    "\n"
    "Exit status:\n"
    "  0   normal termination or the help was printed\n"
    "  1   error: unknown argument, stdin/stdout is not a terminal, or a failure\n"
    "      of tcgetattr, tcsetattr or read\n"
    "\n"
    "Notes:\n"
    "  * The \"> \" prompt is not counted in the 40 character limit; the terminal\n"
    "    must be at least 42 columns wide.\n"
    "  * The original terminal settings are restored on any exit.\n"
    "  * Only printable ASCII characters (codes 32-126) are accepted; any other\n"
    "    byte rings the bell.\n";

static struct termios saved_termios;
static int terminal_changed;
static volatile sig_atomic_t interrupted;
static char line[BUFFER_SIZE];
static size_t length;
static size_t rendered_rows = 1;
static unsigned char erase_character;
static unsigned char kill_character;

static void restore_terminal(void)
{
    if (terminal_changed)
        (void)tcsetattr(STDIN_FILENO, TCSAFLUSH, &saved_termios);
}

static void handle_signal(int signo)
{
    (void)signo;
    interrupted = 1;
}

static void install_signal_handlers(void)
{
    struct sigaction action;

    memset(&action, 0, sizeof(action));
    action.sa_handler = handle_signal;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGTERM, &action, NULL);
    (void)sigaction(SIGHUP, &action, NULL);
}

static void redraw(void)
{
    size_t i;
    size_t column;
    size_t rows;

    if (rendered_rows > 1)
        printf("\033[%zuA", rendered_rows - 1);
    putchar('\r');
    for (i = 0; i < rendered_rows; ++i) {
        fputs("\033[K", stdout);
        if (i + 1 < rendered_rows)
            putchar('\n');
    }
    if (rendered_rows > 1)
        printf("\033[%zuA\r", rendered_rows - 1);
    fputs(PROMPT, stdout);
    column = 0;
    rows = 1;
    i = 0;
    while (i < length) {
        size_t start;
        size_t word_length;

        while (i < length && line[i] == ' ') {
            if (column < MAX_LINE) {
                putchar(' ');
                ++column;
            }
            ++i;
        }
        start = i;
        while (i < length && line[i] != ' ')
            ++i;
        word_length = i - start;
        if (word_length == 0)
            continue;
        if (column != 0 && column + word_length > MAX_LINE) {
            putchar('\n');
            column = 0;
            ++rows;
        }
        while (word_length > MAX_LINE - column) {
            size_t chunk = MAX_LINE - column;

            fwrite(line + start, 1, chunk, stdout);
            start += chunk;
            word_length -= chunk;
            putchar('\n');
            column = 0;
            ++rows;
        }
        fwrite(line + start, 1, word_length, stdout);
        column += word_length;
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
    while (length != 0 && line[length - 1] == ' ')
        --length;
}

static int is_printable(unsigned char c)
{
    return c >= ' ' && c < 0x7f;
}

static int is_erase(unsigned char c)
{
    return c == 127 || c == erase_character;
}

static int is_kill(unsigned char c)
{
    return c == kill_character;
}

int main(int argc, char **argv)
{
    unsigned char c;
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            fputs(help_text, stdout);
            return EXIT_SUCCESS;
        }
        fprintf(stderr, "line_editor: unknown argument '%s'\n", argv[i]);
        fprintf(stderr, "Usage: line_editor [-h | --help]\n");
        return EXIT_FAILURE;
    }

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "line_editor: stdin and stdout must be a terminal\n");
        return EXIT_FAILURE;
    }
    if (tcgetattr(STDIN_FILENO, &saved_termios) == -1) {
        perror("line_editor: tcgetattr");
        return EXIT_FAILURE;
    }
    erase_character = (unsigned char)saved_termios.c_cc[VERASE];
    kill_character = (unsigned char)saved_termios.c_cc[VKILL];
    {
        struct termios raw = saved_termios;

        raw.c_lflag &= ~(tcflag_t)(ECHO | ICANON | IEXTEN | ISIG);
        raw.c_iflag &= ~(tcflag_t)(IXON | ICRNL);
        raw.c_cc[VMIN] = 1;
        raw.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) {
            perror("line_editor: tcsetattr");
            return EXIT_FAILURE;
        }
    }
    terminal_changed = 1;
    atexit(restore_terminal);
    install_signal_handlers();

    putchar('\n');
    redraw();
    for (;;) {
        ssize_t count;

        if (interrupted)
            break;
        count = read(STDIN_FILENO, &c, 1);
        if (count == -1) {
            if (errno == EINTR) {
                if (interrupted)
                    break;
                continue;
            }
            perror("line_editor: read");
            return EXIT_FAILURE;
        }
        if (count == 0)
            break;
        if (c == CTRL_KEY('D')) {
            if (length == 0)
                break;
        } else if (is_erase(c)) {
            erase_last_character();
        } else if (is_kill(c)) {
            length = 0;
        } else if (c == CTRL_KEY('W')) {
            erase_last_word();
        } else if (c == '\n' || c == '\r') {
            putchar('\n');
            length = 0;
            rendered_rows = 1;
        } else if (!is_printable(c)) {
            putchar('\a');
        } else if (length < BUFFER_SIZE) {
            line[length++] = (char)c;
        } else {
            putchar('\a');
        }
        redraw();
    }
    printf("\nExiting...\n");
    fflush(stdout);
    return EXIT_SUCCESS;
}
