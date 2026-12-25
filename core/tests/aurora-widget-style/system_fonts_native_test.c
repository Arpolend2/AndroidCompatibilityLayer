#include "../../src/drivers/mg_java.c"
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <unistd.h>

struct mg_file { FILE *stream; };
static int mount_count;
static char mounted_guest[256], mounted_host[256];

char *mg_strdup(const char *text) { return strdup(text); }

void mg_fs_mount_host_file(const char *guest, const char *host)
{
    ++mount_count;
    snprintf(mounted_guest, sizeof(mounted_guest), "%s", guest);
    snprintf(mounted_host, sizeof(mounted_host), "%s", host);
}

char *mg_sprintf(const char *format, ...)
{
    va_list ap, copy;
    va_start(ap, format);
    va_copy(copy, ap);
    int n = vsnprintf(NULL, 0, format, copy);
    va_end(copy);
    char *result = malloc((size_t)n + 1);
    assert(result);
    vsnprintf(result, (size_t)n + 1, format, ap);
    va_end(ap);
    return result;
}

bool mg_path_stat(const char *path, mg_stat *out, int *err)
{
    struct stat st;
    if (stat(path, &st)) {
        if (err) *err = errno == ENOENT ? MG_E_NOENT : MG_E_ACCESS;
        return false;
    }
    memset(out, 0, sizeof(*out));
    out->is_dir = S_ISDIR(st.st_mode);
    out->size = (u64)st.st_size;
    return true;
}

mg_file *mg_file_open(const char *path, int flags, int *err)
{
    (void)flags; (void)err;
    FILE *stream = fopen(path, "rb");
    if (!stream) return NULL;
    mg_file *file = malloc(sizeof(*file));
    assert(file);
    file->stream = stream;
    return file;
}

i64 mg_file_read(mg_file *file, void *data, size_t size, int *err)
{ (void)err; return (i64)fread(data, 1, size, file->stream); }
void mg_file_close(mg_file *file) { fclose(file->stream); free(file); }

u8 *mg_file_read_all(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    assert(!fseek(f, 0, SEEK_END));
    long length = ftell(f);
    assert(length >= 0 && !fseek(f, 0, SEEK_SET));
    u8 *data = malloc((size_t)length + 1);
    assert(data);
    *size = fread(data, 1, (size_t)length, f);
    data[*size] = 0;
    fclose(f);
    return data;
}

void mg_log(int level, const char *format, ...) { (void)level; (void)format; }

static void write_file(const char *path, const void *data, size_t size)
{
    FILE *file = fopen(path, "wb");
    assert(file && fwrite(data, 1, size, file) == size && !fclose(file));
}

int main(void)
{
    char root[] = "/tmp/acl-system-font-test-XXXXXX";
    char directory[256], marker[256], link[256], target[256], prefix[256], mapping[1024];
    static const char name[] = "Roboto-Regular.ttf\n";
    static const unsigned char font[] = {0, 1, 0, 0};
    assert(mkdtemp(root));
    snprintf(directory, sizeof(directory), "%s/fonts", root);
    snprintf(marker, sizeof(marker), "%s/.acl-system-font-links", directory);
    snprintf(link, sizeof(link), "%s/Roboto-Regular.ttf", directory);
    snprintf(target, sizeof(target), "%s/host.ttf", root);
    assert(!mkdir(directory, 0700));
    assert(system_font_links_ready(root)); /* Older runtime without the manifest. */
    write_file(target, font, sizeof(font));
    assert(!symlink(target, link));
    write_file(marker, name, sizeof(name) - 1);
    assert(system_font_links_ready(root));
    assert(!unlink(link));
    snprintf(prefix, sizeof(prefix), "%s/", root);
    snprintf(mapping, sizeof(mapping), "Roboto-Regular.ttf\t%s\n", target);
    write_file(marker, mapping, strlen(mapping));
    assert(system_font_links_ready_at(root, prefix));
    assert(mount_count == 1 && !strcmp(mounted_guest, "/system/fonts/Roboto-Regular.ttf"));
    assert(!strcmp(mounted_host, target));
    assert(!unlink(target));
    assert(!system_font_links_ready_at(root, prefix));
    write_file(target, "bad!", 4);
    assert(!system_font_links_ready_at(root, prefix));
    write_file(target, font, sizeof(font));
    snprintf(mapping, sizeof(mapping), "Roboto-Regular.ttf\t%s\nOther.ttf\t%s/missing.ttf\n", target, root);
    write_file(marker, mapping, strlen(mapping));
    assert(!system_font_links_ready_at(root, prefix));
    assert(mount_count == 1);
    snprintf(mapping, sizeof(mapping), "Roboto-Regular.ttf\t%s/../host.ttf\n", root);
    write_file(marker, mapping, strlen(mapping));
    assert(!system_font_links_ready_at(root, prefix));
    snprintf(mapping, sizeof(mapping), "Roboto-Regular.ttf\t/etc/passwd\n");
    write_file(marker, mapping, strlen(mapping));
    assert(!system_font_links_ready_at(root, prefix));
    assert(mount_count == 1);
    write_file(marker, "../host.ttf\n", 12);
    assert(!system_font_links_ready(root));
    write_file(marker, name, sizeof(name) - 2);
    assert(!system_font_links_ready(root));
    assert(!unlink(marker) && !unlink(target));
    assert(!rmdir(directory) && !rmdir(root));
    puts("system_fonts_native_test passed");
    return 0;
}
