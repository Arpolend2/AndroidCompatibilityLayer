/*
 * What a Java app asks of the phone beyond its window, and what the phone tells it, on iOS (megler.h):
 *
 *   bars           Android's status bar is iOS's: shown or hidden as the app wants, and its height given back as the
 *                  surface's top inset (megler_system_bars_host, megler_set_insets).
 *   system         links opened by iOS (Safari, Mail, the phone), text shared through iOS's share sheet, an APK the app
 *                  installs put into Megler's library, another app of the library started (megler_system_host); the
 *                  permissions, adb's question and an app uninstalled (MGAsk.h), the picker and the camera (MGPicker.h).
 *   media session  what the app plays, on the lock screen and in the multitasking bar's controls (MPNowPlayingInfoCenter);
 *                  their buttons come back as Android's media keys (megler_media_session_host).
 *   location       CoreLocation's fixes (megler_location_host).
 *   battery        UIDevice's level and state, to the core whenever they change (megler_set_battery).
 *
 * Every call from the core comes on one of the app's threads and returns at once; the work is done on the main thread.
 */
#import <UIKit/UIKit.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The view controller the app runs in: sheets and popovers are shown from it, and its status bar is the app's. */
void MGSystemAttach(UIViewController *player);
UIViewController *MGSystemPlayer(void);

megler_system_bars_host MGBarsHost(void);
megler_system_host MGSystemHost(NSString *package);
/* Megler opened again on another APK of the library (its file name there), and on one of its activities if not nil: this
   process ends, as one process runs one app. */
void MGRelaunchWith(NSString *apkName, NSString *activity);
megler_media_session_host MGMediaSessionHost(void);
/* Whether the app's media session says it plays (or is buffering): its sound goes on while Megler is in the background. */
BOOL MGMediaSessionPlaying(void);
megler_location_host MGLocationHost(NSString *package);

/* Starts telling the core the battery's level and state, now and on every change. */
void MGBatteryWatch(void);

/* A remote control event (the lock screen's buttons, a headset's) as Android's media key, down and up. */
void MGMediaKey(UIEvent *event);

#ifdef __cplusplus
}
#endif
