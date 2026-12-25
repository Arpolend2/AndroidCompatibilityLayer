#import <UIKit/UIKit.h>

/* The APKs Megler has: those in /var/mobile/Media/Megler, and those opened in it from another app. */
@interface MGLibraryViewController : UITableViewController
- (void)reload;
/* An APK another app handed over ("Open in…"): moved into the folder and shown. */
- (void)takeFile:(NSURL *)url;
/* Runs the APK of that file name in the folder at once, as its page's Play would (flag autorun). */
- (void)runNamed:(NSString *)name;
/* One of the checks' pages, by its name in the flag autocheck: probe, storage, net or selftest; or, for looking at Megler's
   own screens unattended, settings, or app:<APK file name> (its page, then its settings). Megler's window is written to
   <data>/shots/ui-<name>.png a few seconds after. */
- (void)checkNamed:(NSString *)name;
@end
