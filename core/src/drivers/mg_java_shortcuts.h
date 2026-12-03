#ifndef MG_JAVA_SHORTCUTS_H
#define MG_JAVA_SHORTCUTS_H

#include "../../include/megler.h"
#include "../jni/mg_jni.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MG_SHORTCUT_LIMIT 3
#define MG_SHORTCUT_LABEL_SIZE 1024

typedef struct mg_shortcut_snapshot {
    uint64_t generation;
    int count;
    char labels[MG_SHORTCUT_LIMIT][MG_SHORTCUT_LABEL_SIZE];
} mg_shortcut_snapshot;

enum {
    MG_SHORTCUT_UNKNOWN = 0,
    MG_SHORTCUT_PENDING = 1,
    /* The Android framework accepted startActivity; the activity may still fail to open. */
    MG_SHORTCUT_DISPATCHED = 2,
    MG_SHORTCUT_REJECTED = 3,
    MG_SHORTCUT_CANCELLED = 4,
    MG_SHORTCUT_EXPIRED = 5
};

/* Thread-safe copies; indices are valid only with the generation returned in the same snapshot. */
MEGLER_API bool mg_java_shortcuts_snapshot(mg_shortcut_snapshot *out);
/* Nonzero means queued, not opened. Only one request may be pending. */
MEGLER_API uint64_t mg_java_shortcuts_request(uint64_t generation, int index);
MEGLER_API int mg_java_shortcuts_status(uint64_t request);
MEGLER_API bool mg_java_shortcuts_cancel(uint64_t request);

/* Java driver lifecycle and native table. */
void mg_java_shortcuts_start(void);
void mg_java_shortcuts_stop(void);
const mg_jhle *mg_java_shortcuts_natives(void);

#ifdef __cplusplus
}
#endif
#endif
