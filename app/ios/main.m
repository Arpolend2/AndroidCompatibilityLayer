#import <UIKit/UIKit.h>

#import "MGCore.h"
#import "MGLibraryViewController.h"
#import "MGAudio.h"
#import "MGBackground.h"
#import "MGEGL.h"
#import "MGPlayerViewController.h"
#import "MGSeparateApps.h"
#import "MGSystem.h"

@interface MGAppDelegate : UIResponder <UIApplicationDelegate, UIAlertViewDelegate>
@property (strong, nonatomic) UIWindow *window;
@property (strong, nonatomic) MGLibraryViewController *library;
@end

/* The library's navigation, turning as the device does on an iPad and upright on a phone; a running app sets its own. */
@interface MGNavigation : UINavigationController
@end

@implementation MGNavigation
- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
    return [UIDevice currentDevice].userInterfaceIdiom == UIUserInterfaceIdiomPad ? UIInterfaceOrientationMaskAll : UIInterfaceOrientationMaskPortrait;
}
- (BOOL)shouldAutorotate { return YES; }
@end

/* Whether the app's databases were let go as it went to the background (applicationDidEnterBackground). */
static BOOL g_databases_settled;

@implementation MGAppDelegate

/*
 * An app of its own (MGSeparateApps.h): its APK at once, and no library. What cannot run says why, and Megler ends when
 * that is read, as it does when the app ends.
 */
- (BOOL)startSeparate:(NSURL *)url
{
    NSString *apk = MGSeparateApk(), *why = nil;
    NSDictionary *report;
    MGCoreInit();
    self.window = [[UIWindow alloc] initWithFrame:[UIScreen mainScreen].bounds];
    report = [[NSFileManager defaultManager] fileExistsAtPath:apk] ? MGApkReport(apk) : nil;
    MGLog(@"apps: %@ (%@), as an app of its own", apk.lastPathComponent, MGSeparatePackage());
    if (MGSeparateActivityOf(url)) MGPlayerStartActivity(MGSeparateActivityOf(url));
    if (!report) why = @"Its APK is no longer in Megler's library.";
    else if (!MGCoreReady()) why = @"This device gives Megler no executable memory: Android code cannot run (is it jailbroken?).";
    else if (![report[@"runnable"] boolValue] || ![report[@"supported"] boolValue]) why = report[@"reason"] ?: @"It cannot run here.";
    if (!why) {
        MGPlayerViewController *player = [[MGPlayerViewController alloc] initWithApk:apk report:report];
        self.window.rootViewController = player;
        /* Launched out of sight for another app's request (MGBackground.h): started whether or not the view appears. */
        if (MGBackgroundFirstRequest()) dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue(), ^{ [player startNow]; });
    } else {
        if (MGBackgroundFirstRequest()) MGBackgroundFailed(MGBackgroundFirstRequest(), why);
        UIViewController *empty = [[UIViewController alloc] init];
        empty.view.backgroundColor = [UIColor blackColor];
        self.window.rootViewController = empty;
        dispatch_async(dispatch_get_main_queue(), ^{
            UIAlertView *a = [[UIAlertView alloc] initWithTitle:@"The app cannot start" message:why delegate:self cancelButtonTitle:@"OK"
                                              otherButtonTitles:nil];
            a.tag = 4242;
            [a show];
        });
    }
    [self.window makeKeyAndVisible];
    return YES;
}

- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options
{
    NSURL *url = options[UIApplicationLaunchOptionsURLKey];
    NSString *demo = [[NSBundle mainBundle] pathForResource:@"megler-demo" ofType:@"apk"];
    NSString *seeded = [MGDataFolder() stringByAppendingPathComponent:@"demo-added"];
    if (MGSeparateApk()) return [self startSeparate:url];
    MGCoreInit();
    /* The first time, the demo the package carries (a NativeActivity drawing with OpenGL ES, following fingers and making a
       sound): something to try before any APK is put on the device. Once only, so that a user who deleted it keeps it so. */
    if (demo && ![[NSFileManager defaultManager] fileExistsAtPath:seeded]) {
        [[NSFileManager defaultManager] copyItemAtPath:demo toPath:[MGApkFolder() stringByAppendingPathComponent:@"Megler Demo.apk"] error:NULL];
        [[NSData data] writeToFile:seeded atomically:YES];
    }
    self.window = [[UIWindow alloc] initWithFrame:[UIScreen mainScreen].bounds];
    self.library = [[MGLibraryViewController alloc] init];
    self.window.rootViewController = [[MGNavigation alloc] initWithRootViewController:self.library];
    [self.window makeKeyAndVisible];
    if (url.isFileURL) [self.library takeFile:url];
    /* (A megler://run URL Megler was opened with comes again to application:openURL:..., where it is taken.) */
    {
        /* Flag autorun: a file of that name in the data folder's flags, holding an APK's file name, runs it at once. Read
           once and removed, so that it does not run again each time Megler is opened. */
        NSString *flag = [MGDataFolder() stringByAppendingPathComponent:@"flags/autorun"];
        NSString *name = [[NSString stringWithContentsOfFile:flag encoding:NSUTF8StringEncoding error:NULL]
            stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
        if (name.length) {
            [[NSFileManager defaultManager] removeItemAtPath:flag error:NULL];
            dispatch_async(dispatch_get_main_queue(), ^{ [self.library runNamed:name]; });
        }
    }
    {
        /* Flag autocheck: likewise, one of the checks' pages by its name (probe, storage, net, selftest). */
        NSString *flag = [MGDataFolder() stringByAppendingPathComponent:@"flags/autocheck"];
        NSString *name = [[NSString stringWithContentsOfFile:flag encoding:NSUTF8StringEncoding error:NULL]
            stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
        if (name.length) {
            [[NSFileManager defaultManager] removeItemAtPath:flag error:NULL];
            dispatch_async(dispatch_get_main_queue(), ^{ [self.library checkNamed:name]; });
        }
    }
    return YES;
}

- (BOOL)application:(UIApplication *)app openURL:(NSURL *)url sourceApplication:(NSString *)source annotation:(id)annotation
{
    NSString *apk = MGRunUrlApk(url);
    if (MGSeparateApk()) {
        /* An app of its own, opened by its scheme: by another app that asks for one of its activities, or by its icon. */
        if (MGSeparateActivityOf(url)) MGPlayerStartActivity(MGSeparateActivityOf(url));
        return YES;
    }
    if (url.isFileURL) [self.library takeFile:url];
    if (apk) [self openApk:apk];
    return YES;
}

/* megler://run?apk=...: the app of its own, when it has one; else its page, playing; the app already, when it is the one
   running; Megler again on it, when this process has run another. */
- (void)openApk:(NSString *)apk
{
    NSString *running = MGPlayerStartedApk(), *package;
    MGLog(@"run: %@ asked for%@", apk, running ? [NSString stringWithFormat:@" while %@ runs", running] : @"");
    package = MGApkReport([MGApkFolder() stringByAppendingPathComponent:apk])[@"package"];
    if ([package isKindOfClass:[NSString class]] && MGSeparateInstalled(package)) {
        MGSeparateOpen(package, nil);
        return;
    }
    if ([running isEqualToString:apk]) return;
    if (running) {
        MGRelaunchWith(apk, nil);
        return;
    }
    [self.library.navigationController popToRootViewControllerAnimated:NO];
    [self.library runNamed:apk];
}

/*
 * Leaving the front: the app's drawing is stopped first, at its next frame and with the GPU finished (MGPlayerHold), and
 * only then is the app told it is paused. The other order let the app stop drawing on its own, its last frame never
 * finished, and iOS killed Megler as it was suspended (0xdead10cc: OpenGL's shader cache still locked).
 */
- (void)applicationWillResignActive:(UIApplication *)app
{
    MGPlayerHold(YES);
    MGEGLFinish();
    MGScreenFront(NO);
    MGCALL1(megler_set_focused, 0);
    MGCALL1(megler_set_paused, 1);
    /* A Java app whose media session plays goes on being heard, paused as Android pauses an app that is not seen (MGSystem.m). */
    MGAudioSetPaused(!MGMediaSessionPlaying());
}

- (void)applicationDidBecomeActive:(UIApplication *)app
{
    MGPlayerHold(NO);
    MGScreenFront(YES);
    /* Opened by its user while it ran with no window for another app's requests: shown from now on. */
    if (MGBackgroundHeadless()) {
        MGBackgroundShown();
        MGPlayerShowLauncher();
    }
    MGAudioSetPaused(NO);
    MGCALL1(megler_set_paused, 0);
    if (MGCALL0(megler_running) & 1) MGCALL1(megler_set_focused, 1);
}

/*
 * Suspended, an app is frozen as it is, and iOS may end it then without a word (the user's swipe, memory): what it wrote
 * into its shared mappings goes to the files now, and no thread of its may hold a database's lock while it is frozen --
 * another app of Megler's, in a process of its own (MGSeparateApps.h), may want that database meanwhile (Google's
 * services' are every app's). Not while its media session plays: it is not frozen then, and goes on with its databases.
 */
- (void)applicationDidEnterBackground:(UIApplication *)app
{
    MGEGLFinish();
    if (!(MGCALL0(megler_running) & 1)) return;
    /* (Launched into the background for another app's request: it is to work there, its databases with it.) */
    if (MGBackgroundHeadless()) return;
    MGCALL0(megler_settle_files);
    if (!MGMediaSessionPlaying()) {
        bool settled = MGCALL1(megler_settle_databases, 2000) & 1;
        g_databases_settled = YES;
        MGLog(@"background: the app's files written out, its databases %@", settled ? @"let go" : @"still held by a thread after 2 s (the log says which)");
    }
}

- (void)applicationWillEnterForeground:(UIApplication *)app
{
    if (g_databases_settled) {
        g_databases_settled = NO;
        MGCALL0(megler_resume_databases);
    }
}

/* The alert that says the app has ended: one app per process, so Megler closes (MGPlayerViewController.m). */
- (void)alertView:(UIAlertView *)alert clickedButtonAtIndex:(NSInteger)index
{
    if (alert.tag == 4242) exit(0);
}

@end

int main(int argc, char *argv[])
{
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([MGAppDelegate class]));
    }
}
