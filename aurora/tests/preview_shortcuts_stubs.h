#ifndef PREVIEW_SHORTCUTS_TEST_STUBS_H
#define PREVIEW_SHORTCUTS_TEST_STUBS_H

#include "../../core/src/drivers/mg_java_shortcuts.h"

static mg_shortcut_snapshot testShortcutSnapshot = {};
static bool testShortcutsRunning = false;
static uint64_t testShortcutToken = 0;
static int testShortcutStatus = MG_SHORTCUT_UNKNOWN;

extern "C" bool mg_java_shortcuts_snapshot(mg_shortcut_snapshot *out)
{
    if (!out || !testShortcutsRunning) return false;
    *out = testShortcutSnapshot;
    return true;
}

extern "C" uint64_t mg_java_shortcuts_request(uint64_t generation, int index)
{
    if (!testShortcutsRunning || generation != testShortcutSnapshot.generation ||
        index < 0 || index >= testShortcutSnapshot.count || testShortcutStatus == MG_SHORTCUT_PENDING) return 0;
    testShortcutStatus = MG_SHORTCUT_PENDING;
    return ++testShortcutToken;
}

extern "C" int mg_java_shortcuts_status(uint64_t token)
{
    return token && token == testShortcutToken ? testShortcutStatus : MG_SHORTCUT_UNKNOWN;
}

extern "C" bool mg_java_shortcuts_cancel(uint64_t token)
{
    if (!token || token != testShortcutToken || testShortcutStatus != MG_SHORTCUT_PENDING) return false;
    testShortcutStatus = MG_SHORTCUT_CANCELLED;
    return true;
}

#endif
