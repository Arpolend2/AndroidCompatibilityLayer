#include "../core/src/apk/mg_apk.c"
#include "../core/src/bionic/mg_bionic.h"
#include "../core/src/bionic/mg_fd.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static const char *test_apk;
static int lookups;

static char *other_apk(const char *package, void *user)
{
    (void)user;
    lookups++;
    return !strcmp(package, "example.other") ? mg_strdup(test_apk) : NULL;
}

static void descriptor_begin(acts_ctx *c, bool enabled)
{
    attr package = {0}, application[2] = {{0}};
    strcpy(package.name, "package");
    strcpy(package.text, "example.other");
    acts_start(c, "manifest", &package, 1);
    application[0].id = ATTR_PERMISSION;
    application[0].type = 0x03;
    strcpy(application[0].text, "example.permission.WORK");
    application[1].id = ATTR_ENABLED;
    application[1].type = 0x12;
    application[1].data = enabled;
    acts_start(c, "application", application, 2);
}

static void service(acts_ctx *c, const char *name, bool exported, const char *permission)
{
    attr attributes[3] = {{0}};
    attributes[0].id = ATTR_NAME;
    strcpy(attributes[0].text, name);
    attributes[1].id = ATTR_EXPORTED;
    attributes[1].type = 0x12;
    attributes[1].data = exported;
    attributes[2].id = ATTR_PERMISSION;
    attributes[2].type = 0x03;
    if (permission) strcpy(attributes[2].text, permission);
    acts_start(c, "service", attributes, permission ? 3 : 2);
    acts_end(c, "service");
}

static void descriptor_free(acts_ctx *c)
{
    free(c->out.s); free(c->act.s); free(c->filters.s); free(c->services.s);
}

int main(int argc, char **argv)
{
    acts_ctx descriptor = {0};
    CHECK(argc == 3);
    test_apk = argv[2];
    descriptor_begin(&descriptor, true);
    service(&descriptor, ".Work", true, NULL);
    service(&descriptor, ".Private", false, NULL);
    service(&descriptor, ".Open", true, "");
    CHECK(descriptor.nservices == 2);
    CHECK(strstr(descriptor.services.s, "\"name\":\"example.other.Work\""));
    CHECK(strstr(descriptor.services.s, "\"permission\":\"example.permission.WORK\""));
    CHECK(!strstr(descriptor.services.s, "Private"));
    CHECK(strstr(descriptor.services.s, "\"name\":\"example.other.Open\",\"enabled\":true,\"exported\":true"));
    descriptor_free(&descriptor);
    memset(&descriptor, 0, sizeof(descriptor));
    descriptor_begin(&descriptor, false);
    service(&descriptor, ".Disabled", true, NULL);
    CHECK(strstr(descriptor.services.s, "\"enabled\":false"));
    descriptor_free(&descriptor);

    mg_fs_configure("example.caller", argv[1], argv[1]);
    mg_fs_mount("/", argv[1]);
    mg_fs_other_apks(other_apk, NULL);
    char *path = mg_fs_host_path("/data/app/example.other-1/base.apk");
    CHECK(path && !strcmp(path, test_apk) && lookups == 1);
    free(path);
    mg_bionic_init();
    int (*guest_open)(const char *, int, int) = mg_bionic_find("open");
    CHECK(guest_open);
    int fd = guest_open("/data/app/example.other-1/base.apk", 0, 0);
    char bytes[8] = {0};
    CHECK(fd >= 0 && mg_fd_read(fd, bytes, 8) == 8 && !memcmp(bytes, "test APK", 8));
    CHECK(mg_fd_write(fd, "x", 1) < 0);
    CHECK(mg_fd_close(fd) == 0);
    CHECK(guest_open("/data/app/example.other-1/base.apk", 1, 0) < 0);
    CHECK(guest_open("/data/app/example.other-1/base.apk", 2, 0) < 0);
    CHECK(lookups == 1);
    path = mg_fs_host_path("/data/app/example.caller-1/base.apk");
    free(path);
    CHECK(lookups == 1);
    mg_fs_other_apks(NULL, NULL);
    CHECK(guest_open("/data/app/example.missing-1/base.apk", 0, 0) < 0 && lookups == 1);
    puts("HostedApps descriptor and read-only APK mount OK");
    return 0;
}
