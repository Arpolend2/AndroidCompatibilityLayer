#ifndef MG_APK_SPLITS_PATH_H
#define MG_APK_SPLITS_PATH_H

#include "../mg_base.h"

static bool mg_apk_shared_active_base(const char *base)
{
    static const char suffix[] = "/active/base.apk";
    size_t len = strlen(base);
    return len >= sizeof(suffix) - 1 &&
        !strcmp(base + len - (sizeof(suffix) - 1), suffix);
}

static bool mg_apk_shared_splits(const char *description, size_t size, const char *base)
{
    static const char prefix[] = "description 3\n";
    return size >= sizeof(prefix) - 1 &&
        !strncmp(description, prefix, sizeof(prefix) - 1) &&
        mg_apk_shared_active_base(base);
}

static char *mg_apk_splits_path(const char *base, bool shared)
{
    static const char suffix[] = "/base.apk";
    size_t len = strlen(base), suffix_len = sizeof(suffix) - 1;
    if (shared && len > suffix_len && !strcmp(base + len - suffix_len, suffix))
        return mg_sprintf("%.*s/splits", (int)(len - suffix_len), base);
    return mg_sprintf("%s.splits", base);
}

#endif
