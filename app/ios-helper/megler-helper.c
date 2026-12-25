/*
 * megler-helper: puts the apps Megler makes of APKs in /Applications and takes them away (app/ios/MGSeparateApps.m).
 *
 *   megler-helper install NAME...   /var/mobile/Library/Megler/separate/NAME.app -> /Applications/NAME.app
 *   megler-helper remove NAME...    /Applications/NAME.app taken away
 *
 * then uicache, as mobile, so that SpringBoard shows what changed. Megler runs as mobile, and /Applications is root's:
 * the package installs this program setuid root (postinst). So it does as little as it can as root and trusts nothing it
 * is given: a NAME is "Megler-" and letters, digits, dots, hyphens and underscores; an app is made only of the regular
 * files of its staging folder (an Info.plist, icons), copied, and of the one executable there is, a symbolic link this
 * program makes itself to Megler's own (/Applications/Megler.app/Megler). Nothing else in /Applications is touched.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define STAGING "/var/mobile/Library/Megler/separate"
#define APPS "/Applications"
#define MEGLER "/Applications/Megler.app/Megler"
#define MOBILE 501

static int name_ok(const char *name)
{
    const char *p;
    if (strncmp(name, "Megler-", 7) || strlen(name) < 8 || strlen(name) > 200) return 0;
    for (p = name + 7; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '.' || *p == '-' || *p == '_'))
            return 0;
    return strcmp(name + 7, ".") && strcmp(name + 7, "..");
}

/* A folder and everything in it, without following a link out of it. */
static int remove_tree(const char *path)
{
    struct stat st;
    DIR *d;
    struct dirent *e;
    char sub[1024];
    if (lstat(path, &st) != 0) return errno == ENOENT ? 0 : -1;
    if (!S_ISDIR(st.st_mode)) return unlink(path);
    if (!(d = opendir(path))) return -1;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(sub, sizeof(sub), "%s/%s", path, e->d_name);
        remove_tree(sub);
    }
    closedir(d);
    return rmdir(path);
}

static int copy_file(const char *from, const char *to)
{
    char buf[65536];
    ssize_t n;
    int in = open(from, O_RDONLY | O_NOFOLLOW), out, ok = 1;
    if (in < 0) return -1;
    out = open(to, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    if (out < 0) {
        close(in);
        return -1;
    }
    while ((n = read(in, buf, sizeof(buf))) > 0)
        if (write(out, buf, (size_t)n) != n) ok = 0;
    if (n < 0) ok = 0;
    close(in);
    close(out);
    return ok ? 0 : -1;
}

static int install(const char *name)
{
    char from[512], to[512], file_from[1024], file_to[1024];
    DIR *d;
    struct dirent *e;
    struct stat st;
    int files = 0;
    snprintf(from, sizeof(from), STAGING "/%s.app", name);
    snprintf(to, sizeof(to), APPS "/%s.app", name);
    if (lstat(from, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != MOBILE) {
        fprintf(stderr, "megler-helper: no staged %s\n", from);
        return -1;
    }
    remove_tree(to);
    if (mkdir(to, 0755) != 0) {
        fprintf(stderr, "megler-helper: %s: %s\n", to, strerror(errno));
        return -1;
    }
    if (!(d = opendir(from))) return -1;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || strchr(e->d_name, '/') || !strcmp(e->d_name, "Megler")) continue;
        snprintf(file_from, sizeof(file_from), "%s/%s", from, e->d_name);
        snprintf(file_to, sizeof(file_to), "%s/%s", to, e->d_name);
        if (lstat(file_from, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (copy_file(file_from, file_to) == 0) files++;
    }
    closedir(d);
    snprintf(file_to, sizeof(file_to), "%s/Megler", to);
    if (symlink(MEGLER, file_to) != 0 || files == 0) {
        fprintf(stderr, "megler-helper: %s could not be made\n", to);
        remove_tree(to);
        return -1;
    }
    remove_tree(from);
    printf("installed %s\n", name);
    return 0;
}

static int uninstall(const char *name)
{
    char to[512];
    snprintf(to, sizeof(to), APPS "/%s.app", name);
    if (remove_tree(to) != 0) {
        fprintf(stderr, "megler-helper: %s: %s\n", to, strerror(errno));
        return -1;
    }
    printf("removed %s\n", name);
    return 0;
}

/* uicache as the user mobile, as it is meant to run, waited for. */
static void refresh(void)
{
    pid_t pid = fork();
    int status;
    if (pid == 0) {
        setgid(MOBILE);
        setuid(MOBILE);
        execl("/usr/bin/uicache", "uicache", (char *)NULL);
        _exit(127);
    }
    if (pid > 0) waitpid(pid, &status, 0);
}

int main(int argc, char **argv)
{
    int i, failed = 0, install_mode;
    if (argc < 3 || (strcmp(argv[1], "install") && strcmp(argv[1], "remove"))) {
        fprintf(stderr, "usage: megler-helper install|remove Megler-NAME...\n");
        return 2;
    }
    if (setuid(0) != 0 || setgid(0) != 0) {
        fprintf(stderr, "megler-helper: not setuid root (the package's postinst makes it so)\n");
        return 1;
    }
    umask(022);
    install_mode = !strcmp(argv[1], "install");
    for (i = 2; i < argc; i++) {
        if (!name_ok(argv[i])) {
            fprintf(stderr, "megler-helper: not an app of Megler's: %s\n", argv[i]);
            failed++;
            continue;
        }
        if ((install_mode ? install(argv[i]) : uninstall(argv[i])) != 0) failed++;
    }
    refresh();
    return failed ? 1 : 0;
}
