#import "MGSystem.h"

#import <CoreLocation/CoreLocation.h>
#import <MediaPlayer/MediaPlayer.h>

#include <pthread.h>
#include <spawn.h>

#import "MGAsk.h"
#import "MGAudio.h"
#import "MGBackground.h"
#import "MGCore.h"
#import "MGPhoneApps.h"
#import "MGPicker.h"
#import "MGSeparateApps.h"
#import "MGSettings.h"

extern char **environ;

static __weak UIViewController *g_player;

void MGSystemAttach(UIViewController *player) { g_player = player; }

UIViewController *MGSystemPlayer(void) { return g_player; }

/* ------------------------------------------------------------------- bars */

/*
 * iOS has a status bar and no navigation bar. When the app wants it, the status bar lies over the top of the surface
 * (translucent, as Android's), and the core is told how many pixels it covers there.
 */
static void bars_wanted(void *user, int bars)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        BOOL hide = (bars & MEGLER_BAR_STATUS) != 0;
        UIApplication *app = [UIApplication sharedApplication];
        CGFloat scale = MGSurfaceScale(), h;
        [app setStatusBarStyle:(bars & MEGLER_BAR_LIGHT_STATUS) ? UIStatusBarStyleDefault : UIStatusBarStyleBlackTranslucent animated:NO];
        [app setStatusBarHidden:hide withAnimation:UIStatusBarAnimationFade];
        /* The bar's frame is in screen coordinates: its height is its smaller side, whichever way the device is turned. */
        h = hide ? 0 : MIN(app.statusBarFrame.size.width, app.statusBarFrame.size.height);
        MGCALL4(megler_set_insets, 0, (int)lround(h * scale), 0, 0);
        MGLog(@"bars: the status bar %@ (the app asked 0x%x)", hide ? @"hidden" : @"shown over the top", bars);
    });
}

megler_system_bars_host MGBarsHost(void)
{
    megler_system_bars_host h;
    memset(&h, 0, sizeof(h));
    h.wanted = bars_wanted;
    return h;
}

/* ----------------------------------------------------------------- system */

static void sys_open_url(void *user, const char *uri)
{
    NSString *s = [NSString stringWithUTF8String:uri ?: ""];
    dispatch_async(dispatch_get_main_queue(), ^{
        NSURL *url = [NSURL URLWithString:s];
        BOOL ok = url && [[UIApplication sharedApplication] openURL:url];
        MGLog(@"system: %@ %@", ok ? @"opened" : @"could not open", s);
    });
}

static void sys_share_text(void *user, const char *text, const char *subject)
{
    NSString *t = [NSString stringWithUTF8String:text ?: ""], *subj = subject ? [NSString stringWithUTF8String:subject] : nil;
    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *vc = g_player;
        UIActivityViewController *share;
        if (!vc || !NSClassFromString(@"UIActivityViewController")) return;
        share = [[UIActivityViewController alloc] initWithActivityItems:@[ subj.length ? [NSString stringWithFormat:@"%@\n%@", subj, t] : t ]
                                                  applicationActivities:nil];
        if ([UIDevice currentDevice].userInterfaceIdiom == UIUserInterfaceIdiomPad) {
            /* On an iPad of iOS 6 the share sheet must be in a popover, or UIKit ends the app. */
            static UIPopoverController *pop;
            pop = [[UIPopoverController alloc] initWithContentViewController:share];
            [pop presentPopoverFromRect:CGRectMake(CGRectGetMidX(vc.view.bounds), CGRectGetMidY(vc.view.bounds), 1, 1) inView:vc.view
               permittedArrowDirections:0 animated:YES];
        } else {
            [vc presentViewController:share animated:YES completion:nil];
        }
    });
}

/*
 * An APK the app installs: copied into the library, where Megler shows it next time; a bundle (.apks, .xapk) as it is, for
 * the library to unpack. A folder (a PackageInstaller session's files) is taken when it holds one APK, as the W10M shell
 * takes it: a base and splits come as a bundle file.
 */
static bool sys_install_apk(void *user, const char *host_path, const char *name)
{
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *from = [NSString stringWithUTF8String:host_path ?: ""], *shown = name ? [NSString stringWithUTF8String:name] : from.lastPathComponent;
    NSString *to;
    BOOL dir = NO;
    NSError *err = nil;
    if (![fm fileExistsAtPath:from isDirectory:&dir]) return false;
    if (dir) {
        NSArray *apks = [[fm contentsOfDirectoryAtPath:from error:NULL] filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"self ENDSWITH[c] '.apk'"]];
        if (apks.count != 1) {
            MGLog(@"system: the app installs %@ in %u APKs at once, which Megler cannot take that way: its .apks or .xapk can be", shown,
                  (unsigned)apks.count);
            return false;
        }
        from = [from stringByAppendingPathComponent:apks[0]];
        shown = apks[0];
    }
    if (![shown.pathExtension.lowercaseString isEqualToString:@"apk"] && !MGIsBundle(shown)) shown = [shown stringByAppendingPathExtension:@"apk"];
    to = [MGApkFolder() stringByAppendingPathComponent:shown];
    [fm removeItemAtPath:to error:NULL];
    if (![fm copyItemAtPath:from toPath:to error:&err]) {
        MGLog(@"system: the app's APK %@ could not be put in the library: %@", shown, err);
        return false;
    }
    MGLog(@"system: the app's APK %@ is in Megler's library now", shown);
    dispatch_async(dispatch_get_main_queue(), ^{
        UIAlertView *a = [[UIAlertView alloc] initWithTitle:@"Megler" message:[NSString stringWithFormat:@"%@ is in Megler's library now.", shown]
                                                   delegate:nil cancelButtonTitle:@"OK" otherButtonTitles:nil];
        [a show];
    });
    return true;
}

static NSString *g_running;            /* the package of the app this process runs */

/*
 * Another app of the library: one app runs per process, so Megler is opened again on it. The APK is found by its package
 * (MGPhoneApps.h), the flag autorun names it and autorun-activity the activity asked for, and a small child process asks
 * SpringBoard to open Megler once this one has ended. One of the running app's own activities (microG's sign-in, asked
 * for by Play Store) is started where it is, as the W10M shell does (megler_start_activity).
 */
static bool sys_launch_app(void *user, const char *package, const char *activity)
{
    NSString *pkg = [NSString stringWithUTF8String:package ?: ""], *path = MGLibraryApk(pkg), *found;
    if (activity && activity[0] && [pkg isEqualToString:g_running]) {
        MGLog(@"system: the app starts its own %s", activity);
        MGCALL1(megler_start_activity, activity);
        return true;
    }
    /* An app of its own is opened beside this one, as Android's would be. */
    if (MGSeparateInstalled(pkg)) {
        NSString *a = activity && activity[0] ? [NSString stringWithUTF8String:activity] : nil;
        dispatch_async(dispatch_get_main_queue(), ^{ MGSeparateOpen(pkg, a); });
        return true;
    }
    if (!path) {
        MGLog(@"system: the app asked to start %s, which Megler's library does not have", package);
        return false;
    }
    found = [path substringFromIndex:MIN(path.length, MGApkFolder().length + 1)];
    MGRelaunchWith(found, activity && activity[0] ? [NSString stringWithUTF8String:activity] : nil);
    return true;
}

void MGRelaunchWith(NSString *found, NSString *activity)
{
    NSString *flag = [MGDataFolder() stringByAppendingPathComponent:@"flags/autorun-activity"];
    [[NSFileManager defaultManager] createDirectoryAtPath:[flag stringByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil
                                                    error:NULL];
    [found writeToFile:[MGDataFolder() stringByAppendingPathComponent:@"flags/autorun"] atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    [[NSFileManager defaultManager] removeItemAtPath:flag error:NULL];
    if (activity) [activity writeToFile:flag atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    {
        pid_t pid;
        char *argv[] = { "/bin/sh", "-c", "sleep 1; /usr/bin/uiopen megler://", NULL };
        posix_spawn(&pid, "/bin/sh", NULL, NULL, argv, environ);
    }
    MGLog(@"system: %@ starts in a new Megler", found);
    dispatch_async(dispatch_get_main_queue(), ^{ exit(0); });
}

megler_system_host MGSystemHost(NSString *package)
{
    megler_system_host h;
    memset(&h, 0, sizeof(h));
    g_running = [package copy];
    h.open_url = sys_open_url;
    h.share_text = sys_share_text;
    h.install_apk = sys_install_apk;
    h.launch_app = sys_launch_app;
    /* What the user is asked (MGAsk.m), and the picker and the camera (MGPicker.m). */
    MGAskSetPackage(package);
    h.uninstall_app = MGAskUninstall;
    h.permission = MGAskPermission;
    h.pick = MGPick;
    h.adb_key = MGAskAdbKey;
    /* Another app of the library started out of sight for a request of this one's (MGBackground.m). */
    h.background_app = MGBackgroundApp;
    return h;
}

/* ---------------------------------------------------------- media session */

static NSMutableDictionary *g_now;
static BOOL g_playing;

BOOL MGMediaSessionPlaying(void) { return g_playing; }

static void ms_publish(void)
{
    Class center = NSClassFromString(@"MPNowPlayingInfoCenter");
    if (center) [(MPNowPlayingInfoCenter *)[center defaultCenter] setNowPlayingInfo:g_now.count ? [g_now copy] : nil];
}

/*
 * The session's state: the lock screen's controls and whether the sound goes on in the background. As the W10M shell has
 * it, a Java app's sound goes on there only while the system's media controls stand for it: while it plays (3) or buffers
 * (6). Paused or stopped in the background, the sound stops, and iOS suspends Megler until a control wakes it.
 */
static void ms_state(void *user, int state, long long actions)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        BOOL playing = state == 3 || state == 6;
        if (!g_now) g_now = [NSMutableDictionary dictionary];
        if (state == 0) [g_now removeAllObjects];
        /* (0 none and 1 stopped take the controls away; paused and playing keep them.) */
        if (state == 1) [g_now removeAllObjects];
        if (g_now.count) g_now[MPNowPlayingInfoPropertyPlaybackRate] = @(playing ? 1.0 : 0.0);
        if (playing != g_playing) MGLog(@"media session: %@", playing ? @"plays" : @"does not play");
        g_playing = playing;
        if (playing) {
            MGAudioSetPlayback(YES);
            [[UIApplication sharedApplication] beginReceivingRemoteControlEvents];
        }
        if ([UIApplication sharedApplication].applicationState == UIApplicationStateBackground) MGAudioSetPaused(!playing);
        ms_publish();
    });
}

static void ms_metadata(void *user, const char *title, const char *artist, const char *album, const uint32_t *art, int art_w, int art_h)
{
    NSString *t = title ? [NSString stringWithUTF8String:title] : nil, *ar = artist ? [NSString stringWithUTF8String:artist] : nil,
             *al = album ? [NSString stringWithUTF8String:album] : nil;
    UIImage *image = nil;
    if (art && art_w > 0 && art_h > 0) {
        /* 0xAARRGGBB a pixel, which in memory is B, G, R, A: CoreGraphics' little-endian, alpha first, not premultiplied. */
        CFDataRef d = CFDataCreate(NULL, (const UInt8 *)art, (CFIndex)art_w * art_h * 4);
        CGDataProviderRef dp = CGDataProviderCreateWithCFData(d);
        CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
        CGImageRef img = CGImageCreate((size_t)art_w, (size_t)art_h, 8, 32, (size_t)art_w * 4, rgb, kCGImageAlphaFirst | kCGBitmapByteOrder32Little, dp,
                                       NULL, false, kCGRenderingIntentDefault);
        if (img) image = [UIImage imageWithCGImage:img];
        if (img) CGImageRelease(img);
        CGColorSpaceRelease(rgb);
        CGDataProviderRelease(dp);
        CFRelease(d);
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!g_now) g_now = [NSMutableDictionary dictionary];
        [g_now removeAllObjects];
        if (t) g_now[MPMediaItemPropertyTitle] = t;
        if (ar) g_now[MPMediaItemPropertyArtist] = ar;
        if (al) g_now[MPMediaItemPropertyAlbumTitle] = al;
        if (image) g_now[MPMediaItemPropertyArtwork] = [[MPMediaItemArtwork alloc] initWithImage:image];
        g_now[MPNowPlayingInfoPropertyPlaybackRate] = @(g_playing ? 1.0 : 0.0);
        [[UIApplication sharedApplication] beginReceivingRemoteControlEvents];
        ms_publish();
    });
}

megler_media_session_host MGMediaSessionHost(void)
{
    megler_media_session_host h;
    memset(&h, 0, sizeof(h));
    h.state = ms_state;
    h.metadata = ms_metadata;
    return h;
}

void MGMediaKey(UIEvent *event)
{
    int key = 0;
    if (event.type != UIEventTypeRemoteControl) return;
    switch (event.subtype) {
    case UIEventSubtypeRemoteControlPlay: key = 126; break;
    case UIEventSubtypeRemoteControlPause: key = 127; break;
    case UIEventSubtypeRemoteControlStop: key = 86; break;
    case UIEventSubtypeRemoteControlTogglePlayPause: key = 85; break;
    case UIEventSubtypeRemoteControlNextTrack: key = 87; break;
    case UIEventSubtypeRemoteControlPreviousTrack: key = 88; break;
    default: return;
    }
    MGLog(@"media session: the device's control %d, Android's key %d", (int)event.subtype, key);
    MGCALL2(megler_key, key, 1);
    MGCALL2(megler_key, key, 0);
}

/* --------------------------------------------------------------- location */

@interface MGLocationWatcher : NSObject <CLLocationManagerDelegate>
@property (strong, nonatomic) CLLocationManager *manager;
@end

static MGLocationWatcher *g_watch;
/* Settings' place set by hand (MGSettings.h), for the app being run: told as if found by the satellites, to the metre. */
static bool g_set_place;
static double g_place_lat, g_place_lon;
static pthread_mutex_t g_fix_lock = PTHREAD_MUTEX_INITIALIZER;
static megler_location g_fix;
static bool g_have_fix;

static void fix_keep(CLLocation *loc);
static int access_now(void);
static BOOL access_now_known(void);

@implementation MGLocationWatcher
- (void)locationManager:(CLLocationManager *)m didUpdateToLocation:(CLLocation *)loc fromLocation:(CLLocation *)old { fix_keep(loc); }
@end

static void fix_keep(CLLocation *loc)
{
    megler_location f;
    if (!loc) return;
    memset(&f, 0, sizeof(f));
    f.latitude = loc.coordinate.latitude;
    f.longitude = loc.coordinate.longitude;
    f.accuracy_m = (float)loc.horizontalAccuracy;
    f.time_ms = (long long)([loc.timestamp timeIntervalSince1970] * 1000);
    if (loc.verticalAccuracy >= 0) {
        f.altitude = loc.altitude;
        f.altitude_accuracy_m = (float)loc.verticalAccuracy;
        f.has |= MEGLER_LOCATION_HAS_ALTITUDE | MEGLER_LOCATION_HAS_ALTITUDE_ACCURACY;
    }
    if (loc.speed >= 0) {
        f.speed_mps = (float)loc.speed;
        f.has |= MEGLER_LOCATION_HAS_SPEED;
    }
    if (loc.course >= 0) {
        f.bearing_deg = (float)loc.course;
        f.has |= MEGLER_LOCATION_HAS_BEARING;
    }
    /* Within a hundred metres it was the satellites; further, Wi-Fi or the cells. */
    f.source = loc.horizontalAccuracy <= 100 ? MEGLER_LOCATION_SATELLITES : MEGLER_LOCATION_NETWORK;
    pthread_mutex_lock(&g_fix_lock);
    g_fix = f;
    g_have_fix = true;
    pthread_mutex_unlock(&g_fix_lock);
}

static void location_make(void)
{
    if (g_watch) return;
    g_watch = [[MGLocationWatcher alloc] init];
    g_watch.manager = [[CLLocationManager alloc] init];
    g_watch.manager.delegate = g_watch;
    /* What iOS still knows from before, for the app's getLastKnownLocation before it asks for any. */
    if (access_now_known()) fix_keep(g_watch.manager.location);
}

/* iOS 8 and later ask only when told to, and only with NSLocationWhenInUseUsageDescription in Info.plist; iOS 6 and 7
   ask at the first start. */
static void location_ask(void)
{
    if ([g_watch.manager respondsToSelector:@selector(requestWhenInUseAuthorization)])
        [g_watch.manager performSelector:@selector(requestWhenInUseAuthorization)];
    else
        [g_watch.manager startUpdatingLocation];
}

static int access_now(void)
{
    if (![CLLocationManager locationServicesEnabled]) return MEGLER_LOCATION_OFF;
    switch ([CLLocationManager authorizationStatus]) {
    case kCLAuthorizationStatusNotDetermined: return MEGLER_LOCATION_UNKNOWN;
    case kCLAuthorizationStatusDenied: case kCLAuthorizationStatusRestricted: return MEGLER_LOCATION_DENIED;
    default: return MEGLER_LOCATION_ON;
    }
}

static BOOL access_now_known(void) { return access_now() == MEGLER_LOCATION_ON; }

static int loc_access(void *user, bool ask)
{
    int now = access_now(), i;
    if (g_set_place) return MEGLER_LOCATION_ON;
    if (now != MEGLER_LOCATION_UNKNOWN || !ask) return now;
    /* iOS asks the user when the first fix is asked for; the app's thread waits for the answer (megler.h allows it). */
    dispatch_async(dispatch_get_main_queue(), ^{
        location_make();
        location_ask();
    });
    for (i = 0; i < 1200 && (now = access_now()) == MEGLER_LOCATION_UNKNOWN; i++) usleep(50000);
    return now;
}

static bool loc_start(void *user, int interval_ms)
{
    if (g_set_place) return true;
    if (access_now() == MEGLER_LOCATION_DENIED || access_now() == MEGLER_LOCATION_OFF) return false;
    dispatch_async(dispatch_get_main_queue(), ^{
        location_make();
        g_watch.manager.desiredAccuracy = kCLLocationAccuracyBest;
        [g_watch.manager startUpdatingLocation];
    });
    return true;
}

static void loc_stop(void *user)
{
    dispatch_async(dispatch_get_main_queue(), ^{ [g_watch.manager stopUpdatingLocation]; });
}

static bool loc_last(void *user, megler_location *fix)
{
    bool have;
    if (g_set_place) {
        memset(fix, 0, sizeof(*fix));
        fix->latitude = g_place_lat;
        fix->longitude = g_place_lon;
        fix->accuracy_m = 1;
        fix->time_ms = (long long)([[NSDate date] timeIntervalSince1970] * 1000);
        fix->source = MEGLER_LOCATION_SET_BY_HAND;
        return true;
    }
    /* Not waited for: the main thread may be waiting for the app's. The next ask finds what iOS knew. */
    if (!g_watch && access_now_known()) dispatch_async(dispatch_get_main_queue(), ^{ location_make(); });
    pthread_mutex_lock(&g_fix_lock);
    have = g_have_fix;
    if (have) *fix = g_fix;
    pthread_mutex_unlock(&g_fix_lock);
    return have;
}

megler_location_host MGLocationHost(NSString *package)
{
    megler_location_host h;
    memset(&h, 0, sizeof(h));
    g_set_place = MGSetPlace(package, &g_place_lat, &g_place_lon);
    if (g_set_place) MGLog(@"location: the place set in Settings, %.6f,%.6f", g_place_lat, g_place_lon);
    h.access = loc_access;
    h.start = loc_start;
    h.stop = loc_stop;
    h.last = loc_last;
    return h;
}

/* ---------------------------------------------------------------- battery */

static void battery_tell(void)
{
    UIDevice *d = [UIDevice currentDevice];
    megler_battery b;
    memset(&b, 0, sizeof(b));
    b.present = d.batteryState != UIDeviceBatteryStateUnknown;
    b.level = d.batteryLevel < 0 ? 100 : (int)lroundf(d.batteryLevel * 100);
    switch (d.batteryState) {
    case UIDeviceBatteryStateCharging: b.status = 2; b.plugged = 2; break;
    case UIDeviceBatteryStateFull: b.status = 5; b.plugged = 2; break;
    case UIDeviceBatteryStateUnplugged: b.status = 3; break;
    default: b.status = 1; break;
    }
    b.temperature = INT_MIN;
    MGCALL1(megler_set_battery, &b);
}

void MGBatteryWatch(void)
{
    static BOOL watching;
    if (watching) return;
    watching = YES;
    [UIDevice currentDevice].batteryMonitoringEnabled = YES;
    [[NSNotificationCenter defaultCenter] addObserverForName:UIDeviceBatteryLevelDidChangeNotification object:nil queue:nil
                                                  usingBlock:^(NSNotification *n) { battery_tell(); }];
    [[NSNotificationCenter defaultCenter] addObserverForName:UIDeviceBatteryStateDidChangeNotification object:nil queue:nil
                                                  usingBlock:^(NSNotification *n) { battery_tell(); }];
    battery_tell();
}
