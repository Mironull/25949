#define __EXTENSIONS__
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#define BUFFER_SIZE 4096

static const char help_text[] =
    "pipe_upper - send text from the parent to a child through a pipe;\n"
    "             the child converts it to upper case and prints it\n"
    "\n"
    "Usage:\n"
    "  ./pipe_upper                  read lines from the keyboard\n"
    "  ./pipe_upper text ...         send \"text ...\" as one line, then exit\n"
    "  ./pipe_upper -h | --help      show this help and exit\n"
    "\n"
    "Description:\n"
    "  The parent creates a pipe and forks a child. The parent reads a line,\n"
    "  writes it into the pipe and waits for an acknowledgment. The child reads\n"
    "  the line from the pipe, converts every byte to upper case with toupper()\n"
    "  and prints it to the terminal. An empty line or Ctrl+D ends the input:\n"
    "  the parent closes the pipe, waits for the child and exits.\n"
    "\n"
    "  A second pipe carries the acknowledgments. It guarantees that the line\n"
    "  printed by the child appears before the next prompt of the parent.\n"
    "\n"
    "Example:\n"
    "  $ ./pipe_upper\n"
    "  [CHILD] Started. Waiting for data from the parent...\n"
    "  [PARENT] Pipe established!\n"
    "  [PARENT] Enter text (empty line or Ctrl+D to exit):\n"
    "  > Hello World\n"
    "  [CHILD] Received and converted: HELLO WORLD\n"
    "  > abcDEF123!@#\n"
    "  [CHILD] Received and converted: ABCDEF123!@#\n"
    "  >\n"
    "  [PARENT] Empty line - finishing input.\n"
    "  [PARENT] Child finished. Parent exits too.\n"
    "\n"
    "Exit status:\n"
    "  0   the child converted the text and exited normally, or the help was\n"
    "      printed\n"
    "  1   pipe, fork, read or write error, or the child exited abnormally\n"
    "\n"
    "Notes:\n"
    "  * Only printable ASCII bytes (0x20-0x7E) are printed from the input.\n"
    "    Newlines in stdin end a line. Newlines in arguments are discarded.\n"
    "  * In a terminal, arrow keys are ignored and Backspace edits the line.\n"
    "  * The unused ends of both pipes are closed in each process, so the child\n"
    "    gets EOF as soon as the parent closes its write end.\n";

static const char child_started[] =
    "[CHILD] Started. Waiting for data from the parent...\n";
static const char child_prefix[] = "[CHILD] Received and converted: ";

static struct termios saved_terminal;
static struct termios input_terminal;
static volatile sig_atomic_t terminal_changed;

static void restore_terminal(void)
{
    if (terminal_changed)
        (void)tcsetattr(STDIN_FILENO, TCSANOW, &saved_terminal);
}

static void on_terminal_signal(int signo)
{
    int saved_errno = errno;

    restore_terminal();
    if (signo == SIGTSTP) {
        (void)kill(getpid(), SIGSTOP);
        if (terminal_changed)
            (void)tcsetattr(STDIN_FILENO, TCSANOW, &input_terminal);
    } else {
        (void)signal(signo, SIG_DFL);
        (void)kill(getpid(), signo);
    }
    errno = saved_errno;
}

static int configure_terminal(void)
{
    struct sigaction action = {0};

    if (tcgetattr(STDIN_FILENO, &saved_terminal) == -1)
        return -1;
    input_terminal = saved_terminal;
    input_terminal.c_lflag &= ~(tcflag_t)(ECHO | ECHONL | ICANON | IEXTEN);
    input_terminal.c_cc[VMIN] = 1;
    input_terminal.c_cc[VTIME] = 0;

    action.sa_handler = on_terminal_signal;
    sigfillset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    if (sigaction(SIGINT, &action, NULL) == -1
        || sigaction(SIGQUIT, &action, NULL) == -1
        || sigaction(SIGTERM, &action, NULL) == -1
        || sigaction(SIGHUP, &action, NULL) == -1
        || sigaction(SIGTSTP, &action, NULL) == -1)
        return -1;

    terminal_changed = 1;
    return tcsetattr(STDIN_FILENO, TCSANOW, &input_terminal);
}

static int write_all(int fd, const char *buffer, size_t length)
{
    while (length != 0) {
        ssize_t written = write(fd, buffer, length);

        if (written == -1) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        buffer += written;
        length -= (size_t)written;
    }
    return 0;
}

static ssize_t read_bytes(int fd, void *buffer, size_t size)
{
    ssize_t count;

    do {
        count = read(fd, buffer, size);
    } while (count == -1 && errno == EINTR);
    return count;
}

static int wait_ack(int fd)
{
    char byte;

    return read_bytes(fd, &byte, 1) == 1 ? 0 : -1;
}

static int send_ack(int fd)
{
    return write_all(fd, "a", 1);
}

static int child_loop(int data_fd, int ack_fd)
{
    char buffer[BUFFER_SIZE];
    size_t prefix_length = sizeof(child_prefix) - 1;
    int in_line = 0;

    if (write_all(STDOUT_FILENO, child_started, sizeof(child_started) - 1) == -1
        || send_ack(ack_fd) == -1)
        return -1;
    for (;;) {
        ssize_t count = read_bytes(data_fd, buffer, sizeof(buffer));
        size_t pos = 0;

        if (count == -1)
            return -1;
        while (pos < (size_t)count) {
            size_t end = pos;
            size_t output_end = pos;

            if (!in_line) {
                if (write_all(STDOUT_FILENO, child_prefix, prefix_length) == -1)
                    return -1;
                in_line = 1;
            }
            while (end < (size_t)count && buffer[end] != '\n') {
                unsigned char byte = (unsigned char)buffer[end++];

                if (byte >= 0x20 && byte <= 0x7e)
                    buffer[output_end++] = (char)toupper(byte);
            }
            if (write_all(STDOUT_FILENO, buffer + pos, output_end - pos) == -1)
                return -1;
            pos = end;
            if (pos < (size_t)count) {
                if (write_all(STDOUT_FILENO, "\n", 1) == -1
                    || send_ack(ack_fd) == -1)
                    return -1;
                in_line = 0;
                ++pos;
            }
        }
        if (count == 0) {
            if (in_line && write_all(STDOUT_FILENO, "\n", 1) == -1)
                return -1;
            return 0;
        }
    }
}

static int send_line(int data_fd, int ack_fd, const char *text, size_t length)
{
    if (write_all(data_fd, text, length) == -1)
        return -1;
    if (length == 0 || text[length - 1] != '\n') {
        if (write_all(data_fd, "\n", 1) == -1)
            return -1;
    }
    return wait_ack(ack_fd);
}

static int send_arguments(int data_fd, int ack_fd, int argc, char **argv)
{
    int i;

    for (i = 1; i < argc; ++i) {
        const char *text = argv[i];

        if (i != 1 && write_all(data_fd, " ", 1) == -1)
            return -1;
        while (*text != '\0') {
            size_t length = strcspn(text, "\n");

            if (write_all(data_fd, text, length) == -1)
                return -1;
            text += length;
            text += strspn(text, "\n");
        }
    }
    if (write_all(data_fd, "\n", 1) == -1)
        return -1;
    return wait_ack(ack_fd);
}

static size_t read_terminal_input(char *line, size_t capacity, FILE *echo)
{
    enum { TEXT, ESCAPE, CONTROL_SEQUENCE } state = TEXT;
    size_t length = 0;

    while (length < capacity) {
        int byte = getchar();

        if (byte == EOF || (saved_terminal.c_cc[VEOF] != _POSIX_VDISABLE
                           && byte == saved_terminal.c_cc[VEOF])) {
            fputc('\n', echo);
            break;
        }
        if (byte == '\n' || byte == '\r') {
            line[length++] = '\n';
            fputc('\n', echo);
            break;
        }
        if (byte == 0x1b) {
            state = ESCAPE;
            continue;
        }
        if (state == ESCAPE) {
            state = TEXT;
            if (byte == '[' || byte == 'O') {
                state = CONTROL_SEQUENCE;
                continue;
            }
        } else if (state == CONTROL_SEQUENCE) {
            if (byte >= 0x40 && byte <= 0x7e)
                state = TEXT;
            continue;
        }
        if (byte == saved_terminal.c_cc[VERASE] || byte == 0x7f || byte == '\b') {
            if (length != 0) {
                --length;
                fputs("\b \b", echo);
            }
        } else if (byte == saved_terminal.c_cc[VKILL]) {
            while (length != 0) {
                --length;
                fputs("\b \b", echo);
            }
        } else if (byte >= 0x20 && byte <= 0x7e) {
            line[length++] = (char)byte;
            fputc(byte, echo);
        }
    }
    return length;
}

static size_t read_input(char *line, size_t capacity)
{
    size_t length = 0;

    while (length < capacity) {
        int byte = getchar();

        if (byte == EOF)
            break;
        line[length++] = (char)byte;
        if (byte == '\n')
            break;
    }
    return length;
}

static int parent_loop(int data_fd, int ack_fd, int argc, char **argv)
{
    char line[BUFFER_SIZE];
    int result = 0;

    (void)setvbuf(stdout, NULL, _IONBF, 0);
    (void)signal(SIGPIPE, SIG_IGN);
    if (wait_ack(ack_fd) == -1) {
        fprintf(stderr, "pipe_upper: the child is not ready\n");
        return -1;
    }
    printf("[PARENT] Pipe established!\n");
    if (argc > 1) {
        result = send_arguments(data_fd, ack_fd, argc, argv);
    } else {
        int interactive = isatty(STDIN_FILENO);
        FILE *echo = isatty(STDOUT_FILENO) ? stdout : stderr;

        if (interactive && configure_terminal() == -1) {
            perror("pipe_upper: terminal");
            return -1;
        }
        printf("[PARENT] Enter text (empty line or Ctrl+D to exit):\n");
        for (;;) {
            size_t length;

            printf("> ");
            if (interactive)
                length = read_terminal_input(line, sizeof(line) - 1, echo);
            else
                length = read_input(line, sizeof(line) - 1);
            if (ferror(stdin)) {
                perror("pipe_upper: stdin");
                return -1;
            }
            if (length == 0) {
                printf("[PARENT] EOF - finishing input.\n");
                break;
            }
            if (length == 1 && line[0] == '\n') {
                printf("[PARENT] Empty line - finishing input.\n");
                break;
            }
            if (send_line(data_fd, ack_fd, line, length) == -1) {
                result = -1;
                break;
            }
        }
    }
    if (result == -1)
        fprintf(stderr, "pipe_upper: pipe communication failed\n");
    return result;
}

int main(int argc, char **argv)
{
    int data_pipe[2];
    int ack_pipe[2];
    pid_t pid;
    pid_t waited;
    int status;
    int result;
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            fputs(help_text, stdout);
            return EXIT_SUCCESS;
        }
    }
    if (pipe(data_pipe) == -1 || pipe(ack_pipe) == -1) {
        perror("pipe_upper: pipe");
        return EXIT_FAILURE;
    }
    pid = fork();
    if (pid == -1) {
        perror("pipe_upper: fork");
        return EXIT_FAILURE;
    }
    if (pid == 0) {
        close(data_pipe[1]);
        close(ack_pipe[0]);
        result = child_loop(data_pipe[0], ack_pipe[1]);
        close(data_pipe[0]);
        close(ack_pipe[1]);
        _exit(result == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
    }
    close(data_pipe[0]);
    close(ack_pipe[1]);
    result = parent_loop(data_pipe[1], ack_pipe[0], argc, argv);
    restore_terminal();
    terminal_changed = 0;
    close(data_pipe[1]);
    close(ack_pipe[0]);
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1) {
        perror("pipe_upper: waitpid");
        return EXIT_FAILURE;
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return EXIT_FAILURE;
    if (result == -1)
        return EXIT_FAILURE;
    printf("[PARENT] Child finished. Parent exits too.\n");
    return EXIT_SUCCESS;
}
