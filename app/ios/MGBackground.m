#import "MGBackground.h"

#include <dlfcn.h>
#include <notify.h>

#import "MGCore.h"
#import "MGSeparateApps.h"

/* The waits (docs/PLAY-LICENSING.md, "The waits", as the W10M shell has them). */
enum { TAKEN_WAIT_S = 90, LINGER_S = 3, LONGEST_S = 600 };

static NSString *folder_of(NSString *package)
{
    return [[MGDataFolder() stringByAppendingPathComponent:@"background"] stringByAppendingPathComponent:package];
}

/* A request as a file's name: its own where it is letters, digits, dots, dashes and underscores (megler.PlayLicensing.<app>),
   else its bytes in hex. */
static NSString *file_of(NSString *package, NSString *request, NSString *ext)
{
    NSCharacterSet *bad = [[NSCharacterSet characterSetWithCharactersInString:
                                               @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-"] invertedSet];
    NSString *name = request;
    if ([request rangeOfCharacterFromSet:bad].location != NSNotFound || !request.length) {
        NSMutableString *hex = [NSMutableString stringWithString:@"x"];
        const char *c = [request UTF8String];
        while (*c) [hex appendFormat:@"%02x", (unsigned char)*c++];
        name = hex;
    }
    return [folder_of(package) stringByAppendingPathComponent:[name stringByAppendingPathExtension:ext]];
}

static NSString *notification_of(NSString *package) { return [@"ru.computershik.megler.background." stringByAppendingString:package]; }

static BOOL exists(NSString *path) { return [[NSFileManager defaultManager] fileExistsAtPath:path]; }

/* ------------------------------------------------------------- the asking side */

static NSMutableDictionary *g_asked;   /* package + "\n" + request: when START was asked (NSDate) */
static NSLock *g_asked_lock;

static BOOL launch_suspended(NSString *package)
{
    static int (*launch)(CFStringRef identifier, Boolean suspended);
    static dispatch_once_t once;
    NSString *bundle = [@"ru.computershik.megler.app." stringByAppendingString:[package stringByReplacingOccurrencesOfString:@"_" withString:@"-"]];
    int r;
    dispatch_once(&once, ^{
        void *sbs = dlopen("/System/Library/PrivateFrameworks/SpringBoardServices.framework/SpringBoardServices", RTLD_LAZY);
        launch = sbs ? (int (*)(CFStringRef, Boolean))dlsym(sbs, "SBSLaunchApplicationWithIdentifier") : NULL;
    });
    if (!launch) {
        MGLog(@"background: SpringBoard's launch of an app (SBSLaunchApplicationWithIdentifier) is not here");
        return NO;
    }
    r = launch((__bridge CFStringRef)bundle, true);
    if (r) MGLog(@"background: SpringBoard refused to launch %@ suspended (error %d)", bundle, r);
    return r == 0;
}

static int bg_start(NSString *package, NSString *request)
{
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *line;
    if (!MGSeparateInstalled(package)) {
        MGLog(@"background: %@ has no app of its own to start out of sight for %@", package, request);
        return 0;
    }
    [fm createDirectoryAtPath:folder_of(package) withIntermediateDirectories:YES attributes:nil error:NULL];
    [fm removeItemAtPath:file_of(package, request, @"taken") error:NULL];
    [fm removeItemAtPath:file_of(package, request, @"failed") error:NULL];
    line = [NSString stringWithFormat:@"%@\n%@\n%d\n", request, MGSeparatePackage() ?: @"megler", (int)getpid()];
    if (![line writeToFile:file_of(package, request, @"request") atomically:YES encoding:NSUTF8StringEncoding error:NULL]) {
        MGLog(@"background: the request for %@ could not be written", package);
        return 0;
    }
    [g_asked_lock lock];
    g_asked[[NSString stringWithFormat:@"%@\n%@", package, request]] = [NSDate date];
    [g_asked_lock unlock];
    /* Running already (in front, or with no window for another request): it hears of it. Else SpringBoard launches it. */
    notify_post([notification_of(package) UTF8String]);
    if (!launch_suspended(package)) {
        [[NSFileManager defaultManager] removeItemAtPath:file_of(package, request, @"request") error:NULL];
        return 0;
    }
    MGLog(@"background: %@ asked to start out of sight for %@", package, request);
    return 1;
}

static int bg_state(NSString *package, NSString *request)
{
    NSDate *at;
    if (exists(file_of(package, request, @"failed"))) return MEGLER_BACKGROUND_FAILED;
    if (exists(file_of(package, request, @"taken"))) return MEGLER_BACKGROUND_OPEN;
    if (!exists(file_of(package, request, @"request"))) return MEGLER_BACKGROUND_NONE;
    [g_asked_lock lock];
    at = g_asked[[NSString stringWithFormat:@"%@\n%@", package, request]];
    [g_asked_lock unlock];
    if (at && -[at timeIntervalSinceNow] > TAKEN_WAIT_S) {
        NSString *why = [NSString stringWithFormat:@"%@ did not take the request in %d s", package, TAKEN_WAIT_S];
        MGLog(@"background: %@", why);
        [why writeToFile:file_of(package, request, @"failed") atomically:YES encoding:NSUTF8StringEncoding error:NULL];
        return MEGLER_BACKGROUND_FAILED;
    }
    return MEGLER_BACKGROUND_OPENING;
}

static void bg_end(NSString *package, NSString *request)
{
    NSFileManager *fm = [NSFileManager defaultManager];
    for (NSString *ext in @[ @"request", @"taken", @"failed" ]) [fm removeItemAtPath:file_of(package, request, ext) error:NULL];
    [g_asked_lock lock];
    [g_asked removeObjectForKey:[NSString stringWithFormat:@"%@\n%@", package, request]];
    [g_asked_lock unlock];
    notify_post([notification_of(package) UTF8String]);
    MGLog(@"background: %@ let go of for %@", package, request);
}

int MGBackgroundApp(void *user, const char *package, const char *request, int what)
{
    NSString *p = [NSString stringWithUTF8String:package ?: ""], *r = [NSString stringWithUTF8String:request ?: ""];
    static dispatch_once_t once;
    (void)user;
    dispatch_once(&once, ^{
        g_asked = [NSMutableDictionary dictionary];
        g_asked_lock = [[NSLock alloc] init];
    });
    if (!p.length || [p rangeOfString:@"/"].location != NSNotFound) return 0;
    if (what == MEGLER_BACKGROUND_START) return bg_start(p, r);
    if (what == MEGLER_BACKGROUND_STATE) return bg_state(p, r);
    bg_end(p, r);
    return 0;
}

/* ---------------------------------------------------- the side started for it */

static BOOL g_headless;
static BOOL g_running;                 /* the app runs here: requests are handed to it */
static NSMutableSet *g_served;         /* requests handed over in this process */
static UIBackgroundTaskIdentifier g_task;  /* (0 none: UIBackgroundTaskInvalid is no constant to start from) */
static CFAbsoluteTime g_headless_since, g_none_since;
static int g_notify_token;

/* The requests waiting for this package, oldest first: @[request, path]. */
static NSArray *pending(void)
{
    NSString *dir = folder_of(MGSeparatePackage() ?: @"");
    NSMutableArray *out = [NSMutableArray array];
    NSArray *names = [[NSFileManager defaultManager] contentsOfDirectoryAtPath:dir error:NULL];
    for (NSString *n in [names sortedArrayUsingSelector:@selector(compare:)]) {
        NSString *path = [dir stringByAppendingPathComponent:n], *text;
        if (![n.pathExtension isEqualToString:@"request"]) continue;
        text = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:NULL];
        if (text.length) [out addObject:@[ [text componentsSeparatedByString:@"\n"][0], path ]];
    }
    return out;
}

NSString *MGBackgroundFirstRequest(void)
{
    static NSString *first;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        /* Only for a launch into the background (SpringBoard's, suspended): one the user made shows the app as always. */
        if (!MGSeparatePackage() || [UIApplication sharedApplication].applicationState != UIApplicationStateBackground) return;
        for (NSArray *r in pending())
            if (!exists([[r[1] stringByDeletingPathExtension] stringByAppendingPathExtension:@"taken"])) {
                first = r[0];
                break;
            }
        if (!first) return;
        g_headless = YES;
        g_headless_since = CFAbsoluteTimeGetCurrent();
        /* iOS's ten minutes in the background, for the request; at their end the process ends as when no request is left. */
        g_task = [[UIApplication sharedApplication] beginBackgroundTaskWithExpirationHandler:^{
            MGLog(@"background: iOS's time in the background is over: this process ends");
            MGCALL0(megler_settle_files);
            MGCALL1(megler_settle_databases, 1000);
            exit(0);
        }];
        MGLog(@"background: launched out of sight for %@, %.0f s of iOS's time in the background", first,
              [UIApplication sharedApplication].backgroundTimeRemaining);
    });
    return first;
}

BOOL MGBackgroundHeadless(void) { return g_headless; }

static void mark(NSString *request, NSString *ext, NSString *text)
{
    [text ?: @"" writeToFile:file_of(MGSeparatePackage() ?: @"", request, ext) atomically:YES encoding:NSUTF8StringEncoding error:NULL];
}

static void end_process(NSString *why)
{
    MGLog(@"background: this process was started for another app's requests and ends now (%@)", why);
    MGCALL0(megler_settle_files);
    MGCALL1(megler_settle_databases, 1000);
    exit(0);
}

/* The requests that came meanwhile handed to the app; a process with no window and nothing left to serve ends. */
static void serve(void)
{
    NSArray *now = pending();
    if (g_running) {
        for (NSArray *r in now) {
            NSString *request = r[0];
            if ([g_served containsObject:request] && exists([[r[1] stringByDeletingPathExtension] stringByAppendingPathExtension:@"taken"])) continue;
            [g_served addObject:request];
            MGCALL1(megler_start_activity, [[@MEGLER_BACKGROUND_PREFIX stringByAppendingString:request] UTF8String]);
            mark(request, @"taken", @"");
            MGLog(@"background: %@ handed to the app that runs here%@", request, g_headless ? @" (with no window)" : @"");
        }
    }
    if (!g_headless) return;
    if (now.count) g_none_since = 0;
    else if (!g_none_since) g_none_since = CFAbsoluteTimeGetCurrent();
    if (g_none_since && CFAbsoluteTimeGetCurrent() - g_none_since >= LINGER_S) end_process(@"no request is left");
    else if (CFAbsoluteTimeGetCurrent() - g_headless_since > LONGEST_S) end_process(@"ten minutes of requests");
}

void MGBackgroundWatch(void)
{
    static dispatch_once_t once;
    if (!MGSeparatePackage()) return;
    dispatch_once(&once, ^{
        if (!g_served) g_served = [NSMutableSet set];
        notify_register_dispatch([notification_of(MGSeparatePackage()) UTF8String], &g_notify_token, dispatch_get_main_queue(), ^(int token) {
            (void)token;
            serve();
        });
        static dispatch_source_t timer;
        timer = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_timer(timer, dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), NSEC_PER_SEC / 2, NSEC_PER_SEC / 10);
        dispatch_source_set_event_handler(timer, ^{ serve(); });
        dispatch_resume(timer);
    });
}

void MGBackgroundStarted(NSString *request)
{
    if (!g_served) g_served = [NSMutableSet set];
    g_running = YES;
    if (request) {
        [g_served addObject:request];
        mark(request, @"taken", @"");
        MGLog(@"background: the app started here with no window for %@", request);
    }
    MGBackgroundWatch();
}

void MGBackgroundFailed(NSString *request, NSString *why)
{
    mark(request, @"failed", why);
    end_process([NSString stringWithFormat:@"the app could not be started for %@: %@", request, why]);
}

void MGBackgroundShown(void)
{
    if (!g_headless) return;
    g_headless = NO;
    MGLog(@"background: the user opens the app, which ran with no window for another app's requests: it is shown from now on");
    if (g_task && g_task != UIBackgroundTaskInvalid) {
        [[UIApplication sharedApplication] endBackgroundTask:g_task];
        g_task = 0;
    }
}
