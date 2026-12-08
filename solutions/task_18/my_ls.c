#define __EXTENSIONS__
#include <grp.h>
#include <libgen.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define SIX_MONTHS ((long long)180 * 24 * 60 * 60)

static const char help_text[] =
    "my_ls - list metadata of files, like ls -ld\n"
    "\n"
    "Usage:\n"
    "  ./my_ls file [file ...]     print one line per argument\n"
    "  ./my_ls -h | --help         show this help and exit\n"
    "\n"
    "Columns (fixed width, one line per argument):\n"
    "  type          d  directory\n"
    "                -  regular file\n"
    "                ?  any other type (symlink, device, fifo, socket)\n"
    "  permissions   three rwx groups: owner, group, others; - if a right is absent\n"
    "  links         number of hard links\n"
    "  owner, group  names resolved by getpwuid and getgrgid, \"?\" if unknown\n"
    "  size          size in bytes for a regular file; empty for other types\n"
    "  date          modification time (mtime): \"Mon DD HH:MM\" if the file was\n"
    "                modified within the last 6 months, otherwise \"Mon DD  YYYY\"\n"
    "  name          file name only; the directory part of the path is removed\n"
    "\n"
    "Example:\n"
    "  $ ./my_ls /etc/passwd /usr/bin/cc /tmp /dev/null\n"
    "  -rw-r--r--    1 root     root         2345 Oct 20 10:00 passwd\n"
    "  -rwxr-xr-x    1 root     root       123456 Oct 15 14:30 cc\n"
    "  drwxrwxrwt   15 root     root             Oct 20 12:00 tmp\n"
    "  ?rw-rw-rw-    1 root     root             Oct 20 09:00 null\n"
    "\n"
    "Exit status:\n"
    "  0   all arguments were processed, or the help was printed\n"
    "  1   no arguments or an unknown option\n"
    "\n"
    "Notes:\n"
    "  * Metadata is read with lstat, so a symlink is listed as \"?\" and is not\n"
    "    followed.\n"
    "  * A path that cannot be stat'ed is reported with perror and the program\n"
    "    continues with the next argument.\n";

static void mode_string(mode_t mode, char result[11])
{
    result[0] = S_ISDIR(mode) ? 'd' : S_ISREG(mode) ? '-' : '?';
    result[1] = (mode & S_IRUSR) ? 'r' : '-';
    result[2] = (mode & S_IWUSR) ? 'w' : '-';
    result[3] = (mode & S_IXUSR) ? 'x' : '-';
    result[4] = (mode & S_IRGRP) ? 'r' : '-';
    result[5] = (mode & S_IWGRP) ? 'w' : '-';
    result[6] = (mode & S_IXGRP) ? 'x' : '-';
    result[7] = (mode & S_IROTH) ? 'r' : '-';
    result[8] = (mode & S_IWOTH) ? 'w' : '-';
    result[9] = (mode & S_IXOTH) ? 'x' : '-';
    result[10] = '\0';
}

static char *copy_string(const char *s)
{
    size_t size = strlen(s) + 1;
    char *copy = malloc(size);

    if (copy != NULL)
        memcpy(copy, s, size);
    return copy;
}

static void print_file(const char *path)
{
    struct stat st;
    struct passwd *owner;
    struct group *group;
    struct tm *local_time;
    char mode[11];
    char date[32];
    char size[32];
    char *path_copy;
    const char *name;
    const char *owner_name;
    const char *group_name;
    time_t now;
    long long age;

    if (lstat(path, &st) == -1) {
        perror(path);
        return;
    }
    mode_string(st.st_mode, mode);
    owner = getpwuid(st.st_uid);
    group = getgrgid(st.st_gid);
    owner_name = owner == NULL ? "?" : owner->pw_name;
    group_name = group == NULL ? "?" : group->gr_name;
    now = time(NULL);
    local_time = localtime(&st.st_mtime);
    age = now == (time_t)-1 ? 0 : (long long)now - (long long)st.st_mtime;
    if (age < 0)
        age = -age;
    if (local_time == NULL || strftime(date, sizeof(date),
        age > SIX_MONTHS ? "%b %e  %Y" : "%b %e %H:%M", local_time) == 0)
        strcpy(date, "?");
    if (S_ISREG(st.st_mode))
        (void)snprintf(size, sizeof(size), "%lld", (long long)st.st_size);
    else
        size[0] = '\0';
    path_copy = copy_string(path);
    name = path_copy == NULL ? path : basename(path_copy);
    printf("%-10s %4lu %-8s %-8s %10s %s %s\n", mode,
           (unsigned long)st.st_nlink, owner_name, group_name, size, date,
           name);
    free(path_copy);
}

int main(int argc, char **argv)
{
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            fputs(help_text, stdout);
            return EXIT_SUCCESS;
        }
    }
    for (i = 1; i < argc; ++i) {
        if (argv[i][0] == '-' && argv[i][1] != '\0') {
            fprintf(stderr, "%s: unknown option '%s'\n", argv[0], argv[i]);
            fprintf(stderr, "Try '%s --help' for more information.\n", argv[0]);
            return EXIT_FAILURE;
        }
    }
    if (argc < 2) {
        fprintf(stderr, "Usage: %s file [file ...]\n", argv[0]);
        fprintf(stderr, "Try '%s --help' for more information.\n", argv[0]);
        return EXIT_FAILURE;
    }
    for (i = 1; i < argc; ++i)
        print_file(argv[i]);
    return EXIT_SUCCESS;
}
