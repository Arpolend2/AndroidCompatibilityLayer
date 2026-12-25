#include <assert.h>

#include "../../src/apk/mg_apk.c"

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
    return 0;
}
