/*
 * What a Java app asks the user through the phone (megler_system_host), on iOS:
 *
 *   permission     Android's dangerous permission groups: the location as iOS has it for Megler (CoreLocation's
 *                  authorization, its own question when asked), every other group granted at once (iOS 6 asks nothing
 *                  for the camera or the microphone, and Megler gives an app no contacts, calendar or messages of the
 *                  device's). Google Play services' location ("gms_location") is one question for every app, kept.
 *   adb_key        "Allow USB debugging?" for a computer's adb key: Always, Once, or no.
 *   uninstall_app  Another app of the library, uninstalled once the user says so: its APK out of the library, its app of
 *                  its own off the home screen, out of the phone's apps (apps.txt); a no told back to the app that asked
 *                  (installs/<package>.uninstall.txt, as Megler for Windows 10 Mobile tells it).
 *
 * A question that waits for its answer waits on the app's thread, never the main one.
 */
#import <UIKit/UIKit.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The user asked, `buttons` to choose from: the index of the one tapped, or -1 (asked on the main thread, which cannot
 * wait; or put away unanswered). Waits on the calling thread.
 */
NSInteger MGAskUser(NSString *title, NSString *message, NSArray *buttons);

/* The functions of megler_system_host for `package`'s run. */
int MGAskPermission(void *user, const char *group, bool ask);
int MGAskAdbKey(void *user, const char *fingerprint, const char *comment);
bool MGAskUninstall(void *user, const char *package);
void MGAskSetPackage(NSString *package);

#ifdef __cplusplus
}
#endif
