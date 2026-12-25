/*
 * The device's folders in an app's shared storage, for the layer's foreign paths (megler.h, megler_storage_host).
 *
 * Megler for Windows 10 Mobile needs this to reach the user's libraries through Windows' broker. Megler on a jailbroken
 * device may open them by path, so each call here is the plain file function on the link's folder; what the layer is
 * handed for a file or a folder is its descriptor plus one (mg_host.h, mg_foreign), which it reads and closes itself.
 * The calls come on the app's threads, several at once: nothing here is shared but the links, made once.
 */
#import "MGStorage.h"

#import "MGCore.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#define LINKS 6

static megler_storage_link g_links[LINKS];
static char g_roots[LINKS][512];
static int g_count;

static int error_of(int e)
{
    switch (e) {
    case ENOENT: return MEGLER_STORAGE_NOT_FOUND;
    case EACCES: case EPERM: case EROFS: return MEGLER_STORAGE_DENIED;
    case EEXIST: return MEGLER_STORAGE_EXISTS;
    case ENOTDIR: return MEGLER_STORAGE_NOT_A_FOLDER;
    case EISDIR: return MEGLER_STORAGE_IS_A_FOLDER;
    case ENOSPC: case EDQUOT: return MEGLER_STORAGE_FULL;
    case ENOTEMPTY: return MEGLER_STORAGE_NOT_EMPTY;
    case EBUSY: case ETXTBSY: return MEGLER_STORAGE_BUSY;
    case EXDEV: return MEGLER_STORAGE_OTHER_DEVICE;
    case EINVAL: case ENAMETOOLONG: case ELOOP: return MEGLER_STORAGE_INVALID;
    default: return MEGLER_STORAGE_FAILED;
    }
}

/* The link's folder and the path in it; "" is the folder itself. */
static bool where(int link, const char *rel, char *out, size_t size, int *error)
{
    int n;
    if (link < 0 || link >= g_count || !rel) {
        *error = MEGLER_STORAGE_INVALID;
        return false;
    }
    n = rel[0] ? snprintf(out, size, "%s/%s", g_roots[link], rel) : snprintf(out, size, "%s", g_roots[link]);
    if (n < 0 || (size_t)n >= size) {
        *error = MEGLER_STORAGE_INVALID;
        return false;
    }
    return true;
}

static void *st_open(void *user, int link, const char *rel, int flags, int kind, int *error)
{
    char path[1024];
    struct stat st;
    int fd, how = O_CLOEXEC;
    *error = MEGLER_STORAGE_OK;
    if (!where(link, rel, path, sizeof(path), error)) return NULL;
    if (kind == MEGLER_STORAGE_FILE) {
        how |= (flags & MEGLER_STORAGE_WRITE) ? ((flags & MEGLER_STORAGE_READ) ? O_RDWR : O_WRONLY) : O_RDONLY;
        if (flags & MEGLER_STORAGE_CREATE) how |= O_CREAT | ((flags & MEGLER_STORAGE_EXCLUSIVE) ? O_EXCL : 0);
        if (flags & MEGLER_STORAGE_TRUNCATE) how |= O_TRUNC;
        if (flags & MEGLER_STORAGE_APPEND) how |= O_APPEND;
    } else {
        how |= O_RDONLY;
    }
    fd = open(path, how, 0644);
    if (fd < 0) {
        *error = error_of(errno);
        return NULL;
    }
    /* A folder opens for reading as a file does; a file does as a folder would. Told apart here, as megler.h asks. */
    if (kind != MEGLER_STORAGE_ANY && fstat(fd, &st) == 0 && (kind == MEGLER_STORAGE_FOLDER) != (bool)S_ISDIR(st.st_mode)) {
        close(fd);
        *error = kind == MEGLER_STORAGE_FOLDER ? MEGLER_STORAGE_NOT_A_FOLDER : MEGLER_STORAGE_IS_A_FOLDER;
        return NULL;
    }
    return (void *)(intptr_t)(fd + 1);
}

static bool st_make_folder(void *user, int link, const char *rel, int *error)
{
    char path[1024];
    *error = MEGLER_STORAGE_OK;
    if (!where(link, rel, path, sizeof(path), error)) return false;
    if (mkdir(path, 0755) == 0) return true;
    *error = error_of(errno);
    return false;
}

static bool st_remove(void *user, int link, const char *rel, bool folder, int *error)
{
    char path[1024];
    struct stat st;
    *error = MEGLER_STORAGE_OK;
    if (!where(link, rel, path, sizeof(path), error)) return false;
    if (folder) {
        if (rmdir(path) == 0) return true;
    } else if (lstat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        *error = MEGLER_STORAGE_IS_A_FOLDER;
        return false;
    } else if (unlink(path) == 0) {
        return true;
    }
    *error = error_of(errno);
    return false;
}

static bool st_rename(void *user, int from_link, const char *from, int to_link, const char *to, int *error)
{
    char a[1024], b[1024];
    *error = MEGLER_STORAGE_OK;
    if (!where(from_link, from, a, sizeof(a), error) || !where(to_link, to, b, sizeof(b), error)) return false;
    if (rename(a, b) == 0) return true;
    *error = error_of(errno);
    return false;
}

static void link_add(NSString *name, NSString *folder, bool writable)
{
    NSFileManager *fm = [NSFileManager defaultManager];
    BOOL dir = NO;
    if (g_count >= LINKS) return;
    if (writable) [fm createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:NULL];
    if (![fm fileExistsAtPath:folder isDirectory:&dir] || !dir) {
        MGLog(@"storage: no %@ (%@): the layer's own folder stands there", name, folder);
        return;
    }
    strlcpy(g_roots[g_count], [folder fileSystemRepresentation], sizeof(g_roots[0]));
    g_links[g_count].name = strdup([name UTF8String]);
    g_links[g_count].writable = writable;
    g_count++;
}

NSArray *MGStorageLinks(void)
{
    NSMutableArray *a = [NSMutableArray array];
    int i;
    MGStorageHost();
    for (i = 0; i < g_count; i++)
        [a addObject:@[ [NSString stringWithUTF8String:g_links[i].name], [NSString stringWithUTF8String:g_roots[i]], @(g_links[i].writable) ]];
    return a;
}

megler_storage_host MGStorageHost(void)
{
    megler_storage_host h;
    memset(&h, 0, sizeof(h));
    if ([[NSFileManager defaultManager] fileExistsAtPath:[MGDataFolder() stringByAppendingPathComponent:@"flags/no-links"]]) {
        MGLog(@"storage: flag no-links: the device's folders are left out");
        return h;
    }
    if (!g_count) {
        /* The camera roll is the Photos app's: an app may read it, and what it wrote there Photos would not know of. */
        link_add(@"DCIM", @"/var/mobile/Media/DCIM", false);
        for (NSString *name in @[ @"Download", @"Documents", @"Music", @"Movies", @"Pictures" ])
            link_add(name, [MGApkFolder() stringByAppendingPathComponent:name], true);
        MGLog(@"storage: %d of the device's folders in the apps' storage", g_count);
    }
    h.links = g_links;
    h.link_count = g_count;
    h.open = st_open;
    h.make_folder = st_make_folder;
    h.remove = st_remove;
    h.rename = st_rename;
    return h;
}
