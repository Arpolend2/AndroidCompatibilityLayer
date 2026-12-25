#import <UIKit/UIKit.h>

/*
 * The apps the device has, for an Android app that lists or starts them -- a launcher (megler_run_config.apps_dir, the
 * framework's megler.PhoneApps) -- as Megler for Windows 10 Mobile writes them (its library/PhoneAppsList.h), from the
 * library, whenever it has read its APKs:
 *
 *   <data>/phone-apps/apps.txt      a line for each app that can run here: its package, launcher activity, label,
 *                                   version name, version code, separated by tabs (UTF-8)
 *   <data>/phone-apps/<package>.png its icon
 *   <data>/phone-apps/<package>/    its activities (megler_apk_describe_activities), written again only for another APK
 *   <data>/phone-apps/paths.txt     which APK of the library each package is, for starting one (MGLibraryApk)
 */

/* `apps`: @{ path: report } of the library's APKs, read. On a thread of its own; the last one asked wins. */
void MGPhoneAppsPublish(NSDictionary *apps);
/* The folder for apps_dir, nil before the list was first written. */
NSString *MGPhoneAppsFolder(void);
/* The library's APK of an Android package, by the list (nil when it has none): another app to start, and microG's
   com.google.android.gms and com.google.android.gsf, which apps that use Google's services are given. */
NSString *MGLibraryApk(NSString *package);
/* An app's label, as the list has it (nil when it has none). */
NSString *MGPhoneAppLabel(NSString *package);
/* An app taken out of the list (apps.txt, paths.txt) at once, before the library reads its APKs again: an app uninstalled. */
void MGPhoneAppsForget(NSString *package);
