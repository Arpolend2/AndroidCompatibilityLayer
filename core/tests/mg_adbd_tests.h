/* The tests of the adb daemon (mg_adbd_tests.c), and the tests program's mode that runs it for the real adb (mg_tests --adbd). */
#ifndef MG_ADBD_TESTS_H
#define MG_ADBD_TESTS_H

#include "mg_tests.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The daemon on a port of loopback with a client of the tests' own, as adb's host speaks (docs/ADB.md): CNXN and the
 * key's authorization -- a key refused by the user, then allowed, then known -- shell_v2's commands with their output and
 * status, sync's SEND, STA2, LIS2 and RECV of a file larger than one piece, logcat with a line below the log's level,
 * `adb forward`'s tcp: stream, and the RSA, base64 and MD5 it stands on. Returns the failed checks; adds those made to
 * *checks.
 */
int mg_adbd_tests_run(const char *scratch, mg_test_sink sink, void *user, int *checks);

/*
 * mg_tests --adbd <data dir> [port] [allow | refuse]: the daemon alone in this process, for the real adb to connect to
 * (`adb connect 127.0.0.1:<port>`), on a data folder of its own -- /sdcard and the app's /data/data/megler.adbd under it
 * -- with every new key allowed or refused; until the file `stop` appears in the data folder, or ten minutes.
 */
int mg_adbd_serve(const char *data_dir, int port, bool allow);

#ifdef __cplusplus
}
#endif

#endif
