#define __EXTENSIONS__
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>

static const char help_text[] =
    "beeper - beep on every SIGINT and report the count on exit\n"
    "\n"
    "Usage:\n"
    "  ./beeper                run the beeper\n"
    "  ./beeper -h | --help    show this help and exit\n"
    "\n"
    "Description:\n"
    "  * SIGINT (Ctrl+C, or kill -INT): print Beep, ring the terminal bell\n"
    "    when a controlling terminal is available, and increment the count.\n"
    "  * Ctrl+D on an empty terminal input line, or SIGQUIT (Ctrl+\\ or\n"
    "    kill -QUIT): the program prints the beep count and exits.\n"
    "\n"
    "Example:\n"
    "  $ ./beeper\n"
    "  Beeper started!\n"
    "  Press Ctrl+C to beep\n"
    "  Press Ctrl+D on an empty line to quit with a beep count\n"
    "  Waiting for input or signals...\n"
    "  Beep\n"
    "  Beep\n"
    "  Beep\n"
    "  [Ctrl+D]\n"
    "  Total beeps: 3\n"
    "  Terminated by EOF\n"
    "\n"
    "Exit status:\n"
    "  0   terminated by terminal EOF or SIGQUIT, or the help was printed\n"
    "  1   unknown argument or system call failed\n"
    "\n"
    "Notes:\n"
    "  * Keyboard input is hidden while the program runs in the foreground.\n"
    "  * With redirected stdin, use SIGQUIT to exit.\n";

static volatile sig_atomic_t beep_count;
static int bell_fd = -1;
static struct termios original_input;
static volatile sig_atomic_t restore_echo;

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
    int saved_errno = errno;

    (void)signo;
    if (bell_fd != -1)
        write_all(bell_fd, "\a", 1);
    write_all(STDOUT_FILENO, "Beep\n", sizeof("Beep\n") - 1);
    ++beep_count;
    errno = saved_errno;
}

static void restore_terminal(void)
{
    if (restore_echo)
        (void)tcsetattr(STDIN_FILENO, TCSANOW, &original_input);
}

static void on_terminate(int signo)
{
    restore_terminal();
    (void)signal(signo, SIG_DFL);
    (void)kill(getpid(), signo);
}

static void finish(const char *reason)
{
    char message[64];
    size_t pos = 0;

    pos = append_text(message, pos, "\nTotal beeps: ");
    pos = append_number(message, pos, (int)beep_count);
    pos = append_text(message, pos, reason);
    restore_terminal();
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
    struct termios quiet_input;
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
    bell_fd = isatty(STDERR_FILENO) ? STDERR_FILENO
                                    : open("/dev/tty", O_WRONLY | O_NOCTTY);
    if (install_handler(SIGINT, on_sigint, SA_RESTART, SIGQUIT) == -1 ||
        install_handler(SIGQUIT, on_sigquit, 0, SIGINT) == -1 ||
        install_handler(SIGHUP, on_terminate, 0, SIGQUIT) == -1 ||
        install_handler(SIGTERM, on_terminate, 0, SIGQUIT) == -1) {
        perror("beeper: sigaction");
        return EXIT_FAILURE;
    }
    if (tcgetpgrp(STDIN_FILENO) == getpgrp() &&
        tcgetattr(STDIN_FILENO, &original_input) == 0) {
        quiet_input = original_input;
        quiet_input.c_lflag &= ~ECHO;
        restore_echo = 1;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &quiet_input) == -1) {
            perror("beeper: tcsetattr");
            return EXIT_FAILURE;
        }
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
        restore_terminal();
        return EXIT_FAILURE;
    }

    sigemptyset(&blocked);
    sigaddset(&blocked, SIGINT);
    sigaddset(&blocked, SIGQUIT);
    if (sigprocmask(SIG_BLOCK, &blocked, NULL) == -1) {
        perror("beeper: sigprocmask");
        restore_terminal();
        return EXIT_FAILURE;
    }
    finish("\nTerminated by EOF\n");
}
