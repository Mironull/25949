#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <errno.h>
#include "shell.h"

char *infile, *outfile, *appfile;
struct command cmds[MAXCMDS];
char bkgrnd;

int main(int argc, char **argv) {
    char line[1024], prompt[50];
    snprintf(prompt, sizeof prompt, "[%.*s] ", (int)sizeof(prompt)-4,
             argc > 0 ? argv[0] : "myshell");
    while (promptline(prompt, line, sizeof line) > 0) {
        int ncmds = parseline(line);
        if (ncmds <= 0) continue;
        for (int i = 0; i < ncmds; ++i) {
            pid_t pid = fork();
            if (pid < 0) { perror("fork"); continue; }
            if (pid == 0) {
                execvp(cmds[i].cmdargs[0], cmds[i].cmdargs);
                perror(cmds[i].cmdargs[0]);
                _exit(127);
            }
            if (bkgrnd) {
                printf("[%ld]\n", (long)pid);
                fflush(stdout);
            } else {
                int status;
                pid_t waited;
                do {
                    waited = waitpid(pid, &status, 0);
                } while (waited < 0 && errno == EINTR);
                if (waited < 0) {
                    perror("waitpid");
                    continue;
                }
                if (WIFEXITED(status) && WEXITSTATUS(status) != 0)
                    fprintf(stderr, "Command exited with status %d\n", WEXITSTATUS(status));
                else if (WIFSIGNALED(status))
                    fprintf(stderr, "Command terminated by signal %d\n", WTERMSIG(status));
            }
        }
    }
    return 0;
}
