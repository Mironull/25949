#define __EXTENSIONS__
#include <grp.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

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

static const char *file_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash == NULL ? path : slash + 1;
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
    time_t now;
    const char *owner_name;
    const char *group_name;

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
    if (local_time == NULL || strftime(date, sizeof(date),
        (now != (time_t)-1 && now - st.st_mtime > 180 * 24 * 60 * 60)
            ? "%b %e  %Y" : "%b %e %H:%M", local_time) == 0)
        strcpy(date, "?");
    if (S_ISREG(st.st_mode))
        (void)snprintf(size, sizeof(size), "%lld", (long long)st.st_size);
    else
        size[0] = '\0';
    printf("%-10s %4lu %-8s %-8s %10s %s %s\n", mode,
           (unsigned long)st.st_nlink, owner_name, group_name, size, date,
           file_name(path));
}

int main(int argc, char **argv)
{
    int i;
    if (argc < 2) {
        fprintf(stderr, "Usage: %s file...\n", argv[0]);
        return EXIT_FAILURE;
    }
    for (i = 1; i < argc; ++i)
        print_file(argv[i]);
    return EXIT_SUCCESS;
}
