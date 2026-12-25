#import <UIKit/UIKit.h>

/*
 * iOS ends an app that uses the GPU in the background (and one suspended while OpenGL holds its shader cache's lock:
 * 0xdead10cc, seen on an iPad 2). Held, the app's render thread stops at its next frame, after glFinish, and stays there
 * until let go; MGPlayerHold returns once it has stopped, or after a second (an app that draws nothing then has nothing in
 * flight either).
 */
void MGPlayerHold(BOOL hold);
/* The APK this process has run (its file name in the library), nil before one was started: it can run no other. */
NSString *MGPlayerStartedApk(void);
/* One of the app's activities, asked for by another app: started now when the app runs, else once its first is up. */
void MGPlayerStartActivity(NSString *activity);
/* An app that ran with no window for another app's request (MGBackground.h), opened by its user: its launcher activity. */
void MGPlayerShowLauncher(void);
/* The app comes to the front (its brightness and its idle timer as it wants them) or leaves it (the screen's own brightness back). */
void MGScreenFront(BOOL front);

/* An Android app running full-screen: its OpenGL ES window, its touches, its sound. One per process (megler.h, "running"). */
@interface MGPlayerViewController : UIViewController
- (instancetype)initWithApk:(NSString *)path report:(NSDictionary *)report;
/* Started now, if it was not: an app launched into the background may get no viewDidAppear. */
- (void)startNow;
@end
