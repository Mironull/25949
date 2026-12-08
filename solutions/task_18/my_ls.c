#define __EXTENSIONS__
#include <dirent.h>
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
    "my_ls - list files and directories, like ls -ld\n"
    "\n"
    "Usage:\n"
    "  ./my_ls                  list the entries in the current directory\n"
    "  ./my_ls path ...         list each path; a directory is listed with\n"
    "                           its entries, one level deep\n"
    "  ./my_ls -d path ...      list directories themselves, without entries\n"
    "  ./my_ls -h | --help      show this help and exit\n"
    "\n"
    "Options:\n"
    "  -d    print the directory itself only, as ls -ld does\n"
    "\n"
    "Columns (fixed width, one line per file):\n"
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
    "Directory listing:\n"
    "  * For an explicit directory path, print the directory before its entries.\n"
    "  * Entries are sorted by name; names starting with a dot are hidden.\n"
    "  * Subdirectories inside the listing are not expanded.\n"
    "  * Symlinks are never followed: a symlink to a directory is listed as \"?\".\n"
    "\n"
    "Example:\n"
    "  $ ./my_ls -d /etc/passwd /usr/bin/cc /tmp /dev/null\n"
    "  -rw-r--r--    1 root     root         2345 Oct 20 10:00 passwd\n"
    "  -rwxr-xr-x    1 root     root       123456 Oct 15 14:30 cc\n"
    "  drwxrwxrwt   15 root     root             Oct 20 12:00 tmp\n"
    "  ?rw-rw-rw-    1 root     root             Oct 20 09:00 null\n"
    "\n"
    "  $ ./my_ls src\n"
    "  drwxr-xr-x    3 user     staff          96 Dec  8 12:00 src\n"
    "  -rw-r--r--    1 user     staff        1234 Dec  8 12:00 main.c\n"
    "  drwxr-xr-x    2 user     staff          64 Dec  8 12:00 util\n"
    "\n"
    "Exit status:\n"
    "  0   all arguments were processed, or the help was printed\n"
    "  1   unknown option or failure to list the current directory\n"
    "\n"
    "Notes:\n"
    "  * Metadata is read with lstat.\n"
    "  * A path that cannot be read is reported with perror and the program\n"
    "    continues with the next entry or argument.\n";

static int directories_only;

static void print_path(const char *path, int expand);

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

static char *join_path(const char *directory, const char *name)
{
    size_t length = strlen(directory);
    int need_slash = length == 0 || directory[length - 1] != '/';
    char *path = malloc(length + (need_slash ? 1 : 0) + strlen(name) + 1);

    if (path == NULL)
        return NULL;
    memcpy(path, directory, length);
    if (need_slash)
        path[length++] = '/';
    strcpy(path + length, name);
    return path;
}

static int compare_names(const void *first, const void *second)
{
    return strcmp(*(char *const *)first, *(char *const *)second);
}

static void print_line(const struct stat *st, const char *path)
{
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

    mode_string(st->st_mode, mode);
    owner = getpwuid(st->st_uid);
    group = getgrgid(st->st_gid);
    owner_name = owner == NULL ? "?" : owner->pw_name;
    group_name = group == NULL ? "?" : group->gr_name;
    now = time(NULL);
    local_time = localtime(&st->st_mtime);
    age = now == (time_t)-1 ? 0 : (long long)now - (long long)st->st_mtime;
    if (age < 0)
        age = -age;
    if (local_time == NULL || strftime(date, sizeof(date),
        age > SIX_MONTHS ? "%b %e  %Y" : "%b %e %H:%M", local_time) == 0)
        strcpy(date, "?");
    if (S_ISREG(st->st_mode))
        (void)snprintf(size, sizeof(size), "%lld", (long long)st->st_size);
    else
        size[0] = '\0';
    path_copy = copy_string(path);
    name = path_copy == NULL ? path : basename(path_copy);
    printf("%-10s %4lu %-8s %-8s %10s %s %s\n", mode,
           (unsigned long)st->st_nlink, owner_name, group_name, size, date,
           name);
    free(path_copy);
}

static int list_directory(const char *path)
{
    DIR *dir;
    struct dirent *entry;
    char **names = NULL;
    size_t count = 0;
    size_t capacity = 0;
    size_t i;
    int result = 0;

    dir = opendir(path);
    if (dir == NULL) {
        perror(path);
        return -1;
    }
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.')
            continue;
        if (count == capacity) {
            size_t grown_capacity = capacity == 0 ? 32 : capacity * 2;
            char **grown = realloc(names, grown_capacity * sizeof(*grown));

            if (grown == NULL) {
                perror("my_ls: realloc");
                result = -1;
                break;
            }
            names = grown;
            capacity = grown_capacity;
        }
        names[count] = copy_string(entry->d_name);
        if (names[count] == NULL) {
            perror("my_ls: malloc");
            result = -1;
            break;
        }
        ++count;
    }
    closedir(dir);
    if (count != 0)
        qsort(names, count, sizeof(*names), compare_names);
    for (i = 0; i < count; ++i) {
        char *full_path = join_path(path, names[i]);

        if (full_path == NULL) {
            perror("my_ls: malloc");
            result = -1;
            break;
        }
        print_path(full_path, 0);
        free(full_path);
    }
    for (i = 0; i < count; ++i)
        free(names[i]);
    free(names);
    return result;
}

static void print_path(const char *path, int expand)
{
    struct stat st;

    if (lstat(path, &st) == -1) {
        perror(path);
        return;
    }
    print_line(&st, path);
    if (expand && S_ISDIR(st.st_mode))
        (void)list_directory(path);
}

static int is_option(const char *argument)
{
    return argument[0] == '-' && argument[1] != '\0';
}

int main(int argc, char **argv)
{
    int i;
    int listed = 0;

    if (argc == 1)
        return list_directory(".") == 0 ? EXIT_SUCCESS : EXIT_FAILURE;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            fputs(help_text, stdout);
            return EXIT_SUCCESS;
        }
    }
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-d") == 0) {
            directories_only = 1;
        } else if (is_option(argv[i])) {
            fprintf(stderr, "%s: unknown option '%s'\n", argv[0], argv[i]);
            fprintf(stderr, "Try '%s --help' for more information.\n", argv[0]);
            return EXIT_FAILURE;
        }
    }
    for (i = 1; i < argc; ++i) {
        if (!is_option(argv[i])) {
            print_path(argv[i], !directories_only);
            listed = 1;
        }
    }
    if (!listed)
        print_path(".", !directories_only);
    return EXIT_SUCCESS;
}
