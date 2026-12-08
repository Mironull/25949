#define __EXTENSIONS__
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char help_text[] =
    "beeper - beep on every SIGINT and report the count on exit\n"
    "\n"
    "Usage:\n"
    "  ./beeper                run the beeper\n"
    "  ./beeper -h | --help    show this help and exit\n"
    "\n"
    "Description:\n"
    "  * SIGINT (Ctrl+C, or kill -INT): the bell character Ctrl-G is written to\n"
    "    the terminal and the counter grows by one. The program keeps running.\n"
    "  * Ctrl+D on an empty terminal input line, or SIGQUIT (Ctrl+\\ or\n"
    "    kill -QUIT): the program prints the beep count and exits.\n"
    "\n"
    "Example:\n"
    "  $ ./beeper\n"
    "  Beeper started!\n"
    "  Press Ctrl+C to beep\n"
    "  Press Ctrl+D on an empty line to quit with a beep count\n"
    "  Waiting for input or signals...\n"
    "  ^C^C^C\n"
    "  [Ctrl+D]\n"
    "  Total beeps: 3\n"
    "  Terminated by EOF\n"
    "\n"
    "Exit status:\n"
    "  0   terminated by terminal EOF or SIGQUIT, or the help was printed\n"
    "  1   unknown argument or system call failed\n"
    "\n"
    "Notes:\n"
    "  * The handlers use only write() and _exit(), which are async-signal-safe.\n"
    "  * \"^C\" and \"^\\\" on the screen are echoed by the terminal driver (ECHOCTL);\n"
    "    the program itself prints nothing on SIGINT.\n"
    "  * With redirected stdin, use SIGQUIT to exit.\n";

static volatile sig_atomic_t beep_count;

static void write_all(int fd, const char *buffer, size_t length)
{
    while (length != 0) {
        ssize_t written = write(fd, buffer, length);

        if (written == -1) {
            if (errno == EINTR)
                continue;
            return;
        }
        buffer += written;
        length -= (size_t)written;
    }
}

static size_t append_text(char *out, size_t pos, const char *text)
{
    while (*text != '\0')
        out[pos++] = *text++;
    return pos;
}

static size_t append_number(char *out, size_t pos, int value)
{
    char digits[12];
    size_t count = 0;

    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value != 0);
    while (count != 0)
        out[pos++] = digits[--count];
    return pos;
}

static void on_sigint(int signo)
{
    (void)signo;
    write_all(STDOUT_FILENO, "\a", 1);
    ++beep_count;
}

static void finish(const char *reason)
{
    char message[64];
    size_t pos = 0;

    pos = append_text(message, pos, "\nTotal beeps: ");
    pos = append_number(message, pos, (int)beep_count);
    pos = append_text(message, pos, reason);
    write_all(STDOUT_FILENO, message, pos);
    _exit(EXIT_SUCCESS);
}

static void on_sigquit(int signo)
{
    (void)signo;
    finish("\nTerminated by SIGQUIT\n");
}

static int install_handler(int number, void (*handler)(int), int flags,
                          int blocked)
{
    struct sigaction action;

    memset(&action, 0, sizeof(action));
    action.sa_handler = handler;
    sigemptyset(&action.sa_mask);
    sigaddset(&action.sa_mask, blocked);
    action.sa_flags = flags;
    return sigaction(number, &action, NULL);
}

int main(int argc, char **argv)
{
    char input[256];
    ssize_t bytes_read;
    sigset_t blocked;
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            fputs(help_text, stdout);
            return EXIT_SUCCESS;
        }
        fprintf(stderr, "beeper: unknown argument '%s'\n", argv[i]);
        fprintf(stderr, "Usage: beeper [-h | --help]\n");
        return EXIT_FAILURE;
    }
    if (install_handler(SIGINT, on_sigint, SA_RESTART, SIGQUIT) == -1 ||
        install_handler(SIGQUIT, on_sigquit, 0, SIGINT) == -1) {
        perror("beeper: sigaction");
        return EXIT_FAILURE;
    }
    printf("Beeper started!\n");
    printf("Press Ctrl+C to beep\n");
    printf("Press Ctrl+D on an empty line to quit with a beep count\n");
    printf("Waiting for input or signals...\n");
    fflush(stdout);

    if (!isatty(STDIN_FILENO)) {
        for (;;)
            (void)pause();
    }

    do {
        bytes_read = read(STDIN_FILENO, input, sizeof(input));
    } while (bytes_read > 0 || (bytes_read == -1 && errno == EINTR));
    if (bytes_read == -1) {
        perror("beeper: read");
        return EXIT_FAILURE;
    }

    sigemptyset(&blocked);
    sigaddset(&blocked, SIGINT);
    sigaddset(&blocked, SIGQUIT);
    if (sigprocmask(SIG_BLOCK, &blocked, NULL) == -1) {
        perror("beeper: sigprocmask");
        return EXIT_FAILURE;
    }
    finish("\nTerminated by EOF\n");
}
