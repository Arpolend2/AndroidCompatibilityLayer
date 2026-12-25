#import <UIKit/UIKit.h>

/*
 * Every APK of the library as an app of the device's own, as Megler for Windows 10 Mobile installs one (its
 * ui/SeparateApps.h): Megler itself is the library, and each app has its icon on the home screen, its name, its place in
 * the app switcher and a process of its own.
 *
 * Such an app is /Applications/Megler-<package>.app: Megler's Info.plist with a bundle id, a name, a URL scheme and icons
 * of the app's, and Megler's own executable, through a symbolic link. Started, Megler finds in its Info.plist which APK
 * of the library it is (MeglerAPK) and runs it at once, with no library (MGSeparateApk). Its data folder is Megler's, so
 * an app keeps its files whether it runs here or in Megler, and every app sees the same shared storage (/sdcard) and the
 * device's folders in it. /Applications is root's: app/ios-helper/megler-helper.c, setuid root, puts the apps there and
 * takes them away, and has SpringBoard know (uicache).
 */

/* This process's APK (its path in the library) and package, when it is one of those apps; nil in Megler itself. */
NSString *MGSeparateApk(void);
NSString *MGSeparatePackage(void);

/* Whether the package has an app of its own on the device. */
BOOL MGSeparateInstalled(NSString *package);
/* Whether the user wants it to (Settings key megler.separate of the app: "off" when they took it off the home screen). */
BOOL MGSeparateWanted(NSString *package);
void MGSeparateSetWanted(NSString *package, BOOL wanted);

/* The device's apps brought in line with the library: an app for every APK that can run and is wanted, made again when
   the APK or Megler changed; none for what the library no longer has. `reports`: @{ path: report }. On a queue of its own;
   `done` comes on the main thread. */
void MGSeparateSync(NSDictionary *reports, void (^done)(void));
/* The same for one APK of the library alone (its page's Add to / Remove from Home Screen, its removal): the others stay as
   they are. An APK that is no longer there has its app taken away. */
void MGSeparateSyncOne(NSString *path, NSDictionary *report, void (^done)(void));

/* The app opened, as SpringBoard opens one: by its own URL scheme, with an activity of it to start (nil: its launcher's). */
BOOL MGSeparateOpen(NSString *package, NSString *activity);
/* The activity a URL of this app's scheme asks for, nil for none or for another URL. */
NSString *MGSeparateActivityOf(NSURL *url);

/* The APK in megler://run?apk=<file name in the library>, the URL scripts and old home-screen clips open; nil for another. */
NSString *MGRunUrlApk(NSURL *url);
