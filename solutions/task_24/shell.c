#define __EXTENSIONS__
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

#define MAX_LINE 1024
#define MAX_ARGS 64

enum job_state { JOB_NONE, JOB_RUNNING, JOB_STOPPED };

static pid_t shell_pgid;
static struct termios shell_modes;
static pid_t job_pgid;
static enum job_state job_state;

static void ignore_job_control_signals(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_IGN;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGQUIT, &action, NULL);
    (void)sigaction(SIGTSTP, &action, NULL);
    (void)sigaction(SIGTTIN, &action, NULL);
    (void)sigaction(SIGTTOU, &action, NULL);
}

static void restore_default_signals(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof(action));
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGQUIT, &action, NULL);
    (void)sigaction(SIGTSTP, &action, NULL);
    (void)sigaction(SIGTTIN, &action, NULL);
    (void)sigaction(SIGTTOU, &action, NULL);
}

static void initialize_shell(void)
{
    pid_t foreground;

    shell_pgid = getpgrp();
    while ((foreground = tcgetpgrp(STDIN_FILENO)) != shell_pgid)
        (void)kill(-shell_pgid, SIGTTIN);
    ignore_job_control_signals();
    shell_pgid = getpid();
    if (setpgid(shell_pgid, shell_pgid) == -1 && errno != EACCES && errno != EPERM)
        perror("setpgid");
    if (tcsetpgrp(STDIN_FILENO, shell_pgid) == -1)
        perror("tcsetpgrp");
    if (tcgetattr(STDIN_FILENO, &shell_modes) == -1)
        perror("tcgetattr");
}

static void restore_shell_terminal(void)
{
    (void)tcsetpgrp(STDIN_FILENO, shell_pgid);
    (void)tcsetattr(STDIN_FILENO, TCSADRAIN, &shell_modes);
}

static void clear_job(void)
{
    job_pgid = 0;
    job_state = JOB_NONE;
}

static void reap_background_job(void)
{
    int status;
    pid_t result;

    if (job_state == JOB_NONE || job_state == JOB_STOPPED)
        return;
    result = waitpid(-job_pgid, &status, WNOHANG | WUNTRACED);
    if (result == job_pgid && (WIFEXITED(status) || WIFSIGNALED(status))) {
        fprintf(stderr, "[%ld] done\n", (long)job_pgid);
        clear_job();
    } else if (result == job_pgid && WIFSTOPPED(status)) {
        job_state = JOB_STOPPED;
        fprintf(stderr, "[%ld] stopped\n", (long)job_pgid);
    }
}

static void wait_for_foreground_job(void)
{
    int status;
    pid_t result;

    for (;;) {
        result = waitpid(-job_pgid, &status, WUNTRACED);
        if (result != -1)
            break;
        if (errno != EINTR) {
            perror("waitpid");
            break;
        }
    }
    restore_shell_terminal();
    if (result == -1)
        clear_job();
    else if (WIFSTOPPED(status)) {
        job_state = JOB_STOPPED;
        fprintf(stderr, "[%ld] stopped\n", (long)job_pgid);
    } else {
        clear_job();
    }
}

static int split_line(char *line, char **argv, int *background)
{
    int argc = 0;
    char *token;

    *background = 0;
    token = strtok(line, " \t\r\n");
    while (token != NULL && argc < MAX_ARGS - 1) {
        argv[argc++] = token;
        token = strtok(NULL, " \t\r\n");
    }
    argv[argc] = NULL;
    if (argc != 0 && strcmp(argv[argc - 1], "&") == 0) {
        argv[--argc] = NULL;
        *background = 1;
    }
    return argc;
}

static void launch_job(char **argv, int background)
{
    pid_t pid = fork();

    if (pid == -1) {
        perror("fork");
        return;
    }
    if (pid == 0) {
        restore_default_signals();
        if (setpgid(0, 0) == -1)
            _exit(127);
        if (!background && tcsetpgrp(STDIN_FILENO, getpid()) == -1)
            _exit(127);
        execvp(argv[0], argv);
        perror(argv[0]);
        _exit(127);
    }
    job_pgid = pid;
    job_state = JOB_RUNNING;
    if (setpgid(pid, pid) == -1 && errno != EACCES)
        perror("setpgid");
    if (background) {
        fprintf(stderr, "[%ld] running in background\n", (long)job_pgid);
    } else {
        (void)tcsetpgrp(STDIN_FILENO, job_pgid);
        wait_for_foreground_job();
    }
}

static void continue_job(int foreground)
{
    if (job_state == JOB_NONE) {
        fprintf(stderr, "%s: no current job\n", foreground ? "fg" : "bg");
        return;
    }
    if (kill(-job_pgid, SIGCONT) == -1 && errno != ESRCH)
        perror("kill(SIGCONT)");
    job_state = JOB_RUNNING;
    if (foreground) {
        (void)tcsetpgrp(STDIN_FILENO, job_pgid);
        wait_for_foreground_job();
    } else {
        fprintf(stderr, "[%ld] continued in background\n", (long)job_pgid);
    }
}

int main(void)
{
    char line[MAX_LINE];
    char *argv[MAX_ARGS];

    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fprintf(stderr, "shell requires a terminal\n");
        return EXIT_FAILURE;
    }
    initialize_shell();
    for (;;) {
        int background;
        int argc;

        reap_background_job();
        fputs("mini-shell$ ", stdout);
        fflush(stdout);
        if (fgets(line, sizeof(line), stdin) == NULL) {
            putchar('\n');
            break;
        }
        argc = split_line(line, argv, &background);
        if (argc == 0)
            continue;
        if (strcmp(argv[0], "exit") == 0)
            break;
        if (strcmp(argv[0], "fg") == 0) {
            continue_job(1);
        } else if (strcmp(argv[0], "bg") == 0) {
            continue_job(0);
        } else if (job_state != JOB_NONE) {
            fprintf(stderr, "only one job is supported at a time\n");
        } else {
            launch_job(argv, background);
        }
    }
    restore_shell_terminal();
    return EXIT_SUCCESS;
}
