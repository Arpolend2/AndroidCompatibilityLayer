#include <assert.h>
#include <stdarg.h>

#include "../../src/apk/mg_apk.c"
#include "../../src/apk/mg_apk_splits_path.h"

char *mg_sprintf(const char *fmt, ...)
{
    char *result;
    int size;
    va_list args, copy;
    va_start(args, fmt);
    va_copy(copy, args);
    size = vsnprintf(NULL, 0, fmt, copy);
    va_end(copy);
    assert(size >= 0);
    result = malloc((size_t)size + 1);
    assert(result);
    vsnprintf(result, (size_t)size + 1, fmt, args);
    va_end(args);
    return result;
}

size_t mg_strlcpy(char *dst, const char *src, size_t cap)
{
    size_t n = strlen(src);
    if (cap) {
        size_t copied = n < cap - 1 ? n : cap - 1;
        memcpy(dst, src, copied);
        dst[copied] = 0;
    }
    return n;
}

int main(void)
{
    mg_apk_info info = {0};
    manifest_ctx ctx = {0};
    attr a = {0};
    split_dependency deps[3] = {0};
    const char *sharedBase = "/shared/apps/org.example/active/base.apk";
    char *splits;
    assert(mg_apk_shared_splits("description 3\n", 14, sharedBase));
    assert(!mg_apk_shared_splits("description 2\n", 14, sharedBase));
    assert(!mg_apk_shared_splits("description 3\n", 13, sharedBase));
    assert(!mg_apk_shared_splits("description 3\n", 14, "/other/base.apk"));
    splits = mg_apk_splits_path(sharedBase, true);
    assert(!strcmp(splits, "/shared/apps/org.example/active/splits"));
    free(splits);
    splits = mg_apk_splits_path("/other/base.apk", false);
    assert(!strcmp(splits, "/other/base.apk.splits"));
    free(splits);
    ctx.info = &info;
    ctx.depth = 2;
    a.id = ATTR_NAME;
    a.type = 0x03;
    strcpy(a.text, "feature.graphics");
    start_element(&ctx, "uses-split", &a, 1);
    assert(info.uses_split_declared && !strcmp(info.uses_split, "feature.graphics"));
    strcpy(a.text, "android.hardware.gamepad");
    start_element(&ctx, "uses-feature", &a, 1);
    assert(info.declares_gamepad);
    info.declares_gamepad = false;
    ctx.in_application = true;
    start_element(&ctx, "uses-feature", &a, 1);
    assert(!info.declares_gamepad);
    ctx.in_application = false;
    strcpy(a.text, "android.hardware.camera");
    start_element(&ctx, "uses-feature", &a, 1);
    assert(!info.declares_gamepad);
    info.nsplits = 3;
    strcpy(info.splits[0], "config");
    strcpy(info.splits[1], "child");
    strcpy(info.splits[2], "browser");
    info.split_feature[1] = info.split_feature[2] = true;
    deps[0].required = deps[1].required = true;
    strcpy(deps[0].name, "child");
    strcpy(deps[1].name, "browser");
    assert(resolve_split_graph(&info, deps));
    assert(info.split_parent[0] == 1 && info.split_parent[1] == 2 && info.split_parent[2] == -1);
    strcpy(deps[1].name, "absent");
    assert(!resolve_split_graph(&info, deps) && strstr(info.error, "missing feature"));
    strcpy(deps[1].name, "browser");
    deps[2].required = true;
    strcpy(deps[2].name, "child");
    assert(!resolve_split_graph(&info, deps) && strstr(info.error, "cyclic dependency"));
    strcpy(info.splits[2], "child");
    assert(!resolve_split_graph(&info, deps) && strstr(info.error, "more than once"));
    {
        int i;
        char permission[32];
        for (i = 0; i < MG_APK_MAX_PERMISSIONS; ++i) {
            snprintf(permission, sizeof(permission), "permission.%d", i);
            assert(add_permission(&info, permission, 0));
        }
        assert(add_permission(&info, "permission.1", 0));
        assert(!add_permission(&info, "permission.overflow", 0));
        strcpy(a.text, "permission.overflow");
        start_element(&ctx, "uses-permission", &a, 1);
        assert(ctx.invalid_permissions);
    }
    return 0;
}
