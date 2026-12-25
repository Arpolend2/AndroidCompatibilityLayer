/*
 * Another app of the library started out of sight for a request of this one's (megler_system_host.background_app), as
 * Android starts a process for a service another app binds: the Play Store for an app's licence check or its feature
 * modules (megler.PlayLicensing, megler.PlaySplits), the request then served through the shared folder.
 *
 * iOS has no app service; it has apps launched suspended. The asking app's process writes the request down in the data
 * folder, <data>/background/<package>/<request>.request, and asks SpringBoard to launch the other app's app of its own
 * (MGSeparateApps.h) in the background (SBSLaunchApplicationWithIdentifier, suspended: nothing comes in front), and tells
 * it (a Darwin notification) in case it runs already. That process, launched so, runs its APK with no activity: the
 * request is the app's first (megler_start_activity with MEGLER_BACKGROUND_PREFIX), and <request>.taken says it was taken
 * -- or <request>.failed why not. iOS gives it ten minutes in the background (a background task). When the asking app lets
 * the request go (END: its .request file removed) and none is left, the process ends three seconds later, its files and
 * databases settled first. One that runs in front already takes the request where it is.
 *
 *   START  1 when the other app was asked to start, 0 when it cannot be (no app of its own for it, SpringBoard refused)
 *   STATE  OPENING until the other app took the request (90 s at most), OPEN once it did, FAILED when it could not, or
 *          NONE when there is no such request
 *   END    0
 */
#import <UIKit/UIKit.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

int MGBackgroundApp(void *user, const char *package, const char *request, int what);

/* The other side, in an app of its own: its first request when it was launched for one (nil when it was not). */
NSString *MGBackgroundFirstRequest(void);
/* Whether this process runs its app with no activity, for requests alone (and nobody has opened it since). */
BOOL MGBackgroundHeadless(void);
/* The app started for `request` (megler_run succeeded, the request handed over first): said taken, and the requests that
   come after served as they come. */
void MGBackgroundStarted(NSString *request);
/* The app could not be started for it: said failed, and the process ends. */
void MGBackgroundFailed(NSString *request, NSString *why);
/* Watches for requests while this app of its own runs in front too (called once, whatever the start). */
void MGBackgroundWatch(void);
/* The user opened the app while it ran for requests alone: from now on it is an app in front, its launcher activity shown. */
void MGBackgroundShown(void);

#ifdef __cplusplus
}
#endif
