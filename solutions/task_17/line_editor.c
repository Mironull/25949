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
    "line_editor — строчный редактор: редактирование строки без эха и\n"
    "канонической обработки терминала\n"
    "\n"
    "Использование:\n"
    "  ./line_editor                запустить редактор\n"
    "  ./line_editor -h | --help    показать эту справку и выйти\n"
    "\n"
    "Описание:\n"
    "  Программа отключает у терминала эхо и каноническую обработку (флаги\n"
    "  ECHO, ICANON, IEXTEN), поэтому символ забоя больше не обрабатывается\n"
    "  драйвером. Ввод с клавиатуры читается по одному символу и выводится на\n"
    "  терминал по следующим правилам:\n"
    "  1. Каждый введённый символ немедленно появляется на экране.\n"
    "  2. Символ ERASE стирает последний символ текущей строки.\n"
    "  3. Символ KILL стирает все символы текущей строки.\n"
    "  4. Ctrl-W стирает последнее слово вместе со всеми пробелами вокруг него.\n"
    "  5. Ctrl-D при пустой строке завершает программу.\n"
    "  6. Все прочие непечатаемые символы подают звуковой сигнал: на терминал\n"
    "     выводится символ Ctrl-G.\n"
    "  7. Длина строки ограничена 40 символами. Слово, которое пересекает\n"
    "     40-й столбец, целиком переносится в начало следующей строки. Слово\n"
    "     длиннее 40 символов разрывается на границе 40-го столбца.\n"
    "\n"
    "Клавиши:\n"
    "  печатаемые символы    добавить символ в строку (всего до 4096 символов)\n"
    "  ERASE (Backspace)     стереть последний символ; символ берётся из настроек\n"
    "                        терминала, дополнительно распознаётся Delete (127)\n"
    "  KILL (обычно Ctrl-U)  стереть все символы строки; берётся из настроек\n"
    "  Ctrl-W                стереть последнее слово вместе с пробелами вокруг него\n"
    "  Enter                 завершить строку и начать новую с приглашением \"> \"\n"
    "  Ctrl-D                пустая строка: завершить программу; иначе игнорируется\n"
    "  прочие непечатаемые   звуковой сигнал (Ctrl-G), включая Ctrl-C\n"
    "\n"
    "Пример:\n"
    "  $ ./line_editor\n"
    "  > Hello World\n"
    "  > Hello          (Ctrl-W: стёрты \"World\" и пробел перед ним)\n"
    "  >                (Ctrl-U: строка очищена)\n"
    "  Exiting...       (Ctrl-D на пустой строке)\n"
    "\n"
    "Коды возврата:\n"
    "  0   нормальное завершение или вывод справки\n"
    "  1   ошибка: неизвестный аргумент, stdin/stdout не терминал,\n"
    "      сбой tcgetattr, tcsetattr или read\n"
    "\n"
    "Замечания:\n"
    "  * Приглашение \"> \" не входит в лимит из 40 символов; ширина терминала\n"
    "    должна быть не меньше 42 столбцов.\n"
    "  * Исходные настройки терминала восстанавливаются при любом выходе.\n"
    "  * Обрабатываются только печатаемые символы ASCII (коды 32-126); любой\n"
    "    другой байт даёт звуковой сигнал.\n";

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
        fprintf(stderr, "line_editor: неизвестный аргумент '%s'\n", argv[i]);
        fprintf(stderr, "Использование: line_editor [-h | --help]\n");
        return EXIT_FAILURE;
    }

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "line_editor: stdin и stdout должны быть терминалом\n");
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
