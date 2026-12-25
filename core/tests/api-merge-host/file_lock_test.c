#include "../../include/megler.h"
#include "../../src/host/mg_host.h"

#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

void *mg_alloc(size_t size) { void *p = calloc(1, size); assert(p); return p; }
void mg_log(int level, const char *fmt, ...) { (void)level; (void)fmt; }
void mg_note_once(const char *fmt, ...) { (void)fmt; }
bool mg_path_is_foreign(const char *path) { (void)path; return false; }
void *mg_foreign_open(const char *path, int flags, int kind, int *err)
{ (void)path; (void)flags; (void)kind; (void)err; abort(); }

static int child_can_lock(const char *path, off_t start, off_t length)
{
    pid_t pid = fork();
    int status;
    assert(pid >= 0);
    if (pid == 0) {
        int fd = open(path, O_RDWR);
        struct flock lock = { 0 };
        lock.l_type = F_WRLCK;
        lock.l_whence = SEEK_SET;
        lock.l_start = start;
        lock.l_len = length;
        if (fd < 0) _exit(2);
        _exit(fcntl(fd, F_SETLK, &lock) == 0 ? 0 : 1);
    }
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status));
    assert(WEXITSTATUS(status) != 2);
    return WEXITSTATUS(status) == 0;
}

int main(void)
{
    char path[] = "/tmp/megler-lock-XXXXXX";
    int fd = mkstemp(path), error = 0, flags;
    mg_file *a, *b, *c;
    assert(fd >= 0);
    a = mg_file_from_native_regular(fd, &flags, &error);
    assert(a);
    close(fd);
    b = mg_file_open(path, MG_O_READ | MG_O_WRITE, &error);
    c = mg_file_open(path, MG_O_READ | MG_O_WRITE, &error);
    assert(b && c);

    assert(mg_file_lock_required(a, &error));
    assert(!mg_file_lock_required(b, &error) && error == MG_E_BUSY);
    assert(!mg_file_lock(b, 0, 1, true, &error) && error == MG_E_BUSY);
    mg_file_close(c);
    assert(!mg_file_lock_required(b, &error) && error == MG_E_BUSY);
    assert(!child_can_lock(path, 0, 1));
    mg_file_unlock(a, 0, 1);
    assert(child_can_lock(path, 0, 1));
    assert(mg_file_lock_required(b, &error));
    mg_file_close(b);
    assert(mg_file_lock_required(a, &error));
    mg_file_close(a);

    a = mg_file_open(path, MG_O_READ | MG_O_WRITE, &error);
    b = mg_file_open(path, MG_O_READ | MG_O_WRITE, &error);
    c = mg_file_open(path, MG_O_READ | MG_O_WRITE, &error);
    assert(a && b && c);
    assert(mg_file_lock(a, 10, 2, true, &error));
    assert(!mg_file_lock(b, 10, 2, true, &error) && error == MG_E_BUSY);
    mg_file_close(c);
    assert(!mg_file_lock(b, 10, 2, true, &error) && error == MG_E_BUSY);
    assert(!child_can_lock(path, 10, 2));
    mg_file_unlock(a, 10, 2);
    assert(child_can_lock(path, 10, 2));
    assert(mg_file_lock(b, 10, 2, true, &error));
    mg_file_close(a);
    mg_file_close(b);
    assert(unlink(path) == 0);
    puts("POSIX file lock checks passed");
    return 0;
}
