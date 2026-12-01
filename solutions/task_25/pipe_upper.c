#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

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

static int parent_input(int fd, int argc, char **argv)
{
    char buffer[4096];
    int i;

    if (argc > 1) {
        for (i = 1; i < argc; ++i) {
            if (i != 1 && write_all(fd, " ", 1) == -1)
                return -1;
            if (write_all(fd, argv[i], strlen(argv[i])) == -1)
                return -1;
        }
        return write_all(fd, "\n", 1);
    }
    for (;;) {
        ssize_t count = read(STDIN_FILENO, buffer, sizeof(buffer));
        if (count == 0)
            return 0;
        if (count == -1) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (write_all(fd, buffer, (size_t)count) == -1)
            return -1;
    }
}

static int child_output(int fd)
{
    char buffer[4096];
    ssize_t count;
    size_t i;

    for (;;) {
        count = read(fd, buffer, sizeof(buffer));
        if (count == 0)
            return 0;
        if (count == -1) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        for (i = 0; i < (size_t)count; ++i)
            buffer[i] = (char)toupper((unsigned char)buffer[i]);
        if (write_all(STDOUT_FILENO, buffer, (size_t)count) == -1)
            return -1;
    }
}

int main(int argc, char **argv)
{
    int pipe_fds[2];
    pid_t pid;
    pid_t waited;
    int status;

    if (pipe(pipe_fds) == -1) {
        perror("pipe");
        return EXIT_FAILURE;
    }
    pid = fork();
    if (pid == -1) {
        perror("fork");
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        return EXIT_FAILURE;
    }
    if (pid == 0) {
        int result;
        close(pipe_fds[1]);
        result = child_output(pipe_fds[0]);
        close(pipe_fds[0]);
        _exit(result == 0 ? EXIT_SUCCESS : EXIT_FAILURE);
    }
    close(pipe_fds[0]);
    if (parent_input(pipe_fds[1], argc, argv) == -1)
        perror("pipe write");
    close(pipe_fds[1]);
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
    if (waited == -1)
        return EXIT_FAILURE;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
