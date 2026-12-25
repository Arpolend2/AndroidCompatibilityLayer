#import "MGAsk.h"

#import <CoreLocation/CoreLocation.h>

#import "MGCore.h"
#import "MGPhoneApps.h"
#import "MGSeparateApps.h"

/* ------------------------------------------------------------- questions */

@interface MGAskBox : NSObject <UIAlertViewDelegate>
@property (nonatomic) dispatch_semaphore_t done;
@property (nonatomic) NSInteger answer;
@end

@implementation MGAskBox
- (void)alertView:(UIAlertView *)a didDismissWithButtonIndex:(NSInteger)index
{
    self.answer = index;
    dispatch_semaphore_signal(self.done);
}
@end

NSInteger MGAskUser(NSString *title, NSString *message, NSArray *buttons)
{
    MGAskBox *box;
    if ([NSThread isMainThread] || !buttons.count) return -1;
    box = [[MGAskBox alloc] init];
    box.done = dispatch_semaphore_create(0);
    box.answer = -1;
    dispatch_async(dispatch_get_main_queue(), ^{
        UIAlertView *a = [[UIAlertView alloc] initWithTitle:title message:message delegate:box cancelButtonTitle:nil otherButtonTitles:nil];
        for (NSString *b in buttons) [a addButtonWithTitle:b];
        [a show];
    });
    /* (Ten minutes at most: an app whose question nobody answers goes on with no.) */
    if (dispatch_semaphore_wait(box.done, dispatch_time(DISPATCH_TIME_NOW, 600 * NSEC_PER_SEC)) != 0) return -1;
    return box.answer;
}

static NSString *g_package;

void MGAskSetPackage(NSString *package) { g_package = [package copy]; }

static NSString *app_name(void) { return (g_package ? MGPhoneAppLabel(g_package) : nil) ?: g_package ?: @"The app"; }

/* ------------------------------------------------------------ permissions */

/*
 * The location: CoreLocation's answer for Megler, every app's (iOS asks once for the whole of Megler). Asked, iOS puts its
 * question when a manager first wants fixes; the answer is waited for (two minutes at most).
 */
@interface MGAskLocation : NSObject <CLLocationManagerDelegate>
@property (nonatomic, strong) CLLocationManager *manager;
@property (nonatomic) dispatch_semaphore_t changed;
@end

@implementation MGAskLocation
- (void)locationManager:(CLLocationManager *)m didChangeAuthorizationStatus:(CLAuthorizationStatus)status
{
    if (status != kCLAuthorizationStatusNotDetermined) dispatch_semaphore_signal(self.changed);
}
- (void)locationManager:(CLLocationManager *)m didUpdateLocations:(NSArray *)locations { }
- (void)locationManager:(CLLocationManager *)m didFailWithError:(NSError *)error { }
@end

static int location_answer(CLAuthorizationStatus st)
{
    if (st == kCLAuthorizationStatusAuthorized) return [CLLocationManager locationServicesEnabled] ? MEGLER_PERMISSION_GRANTED : MEGLER_PERMISSION_DENIED;
    if (st == kCLAuthorizationStatusDenied || st == kCLAuthorizationStatusRestricted) return MEGLER_PERMISSION_DENIED_FIXED;
    return MEGLER_PERMISSION_UNDECIDED;
}

static int location_permission(bool ask)
{
    MGAskLocation *box;
    CLAuthorizationStatus st = [CLLocationManager authorizationStatus];
    if (st != kCLAuthorizationStatusNotDetermined || !ask) return location_answer(st);
    box = [[MGAskLocation alloc] init];
    box.changed = dispatch_semaphore_create(0);
    dispatch_sync(dispatch_get_main_queue(), ^{
        box.manager = [[CLLocationManager alloc] init];
        box.manager.delegate = box;
        [box.manager startUpdatingLocation];
    });
    dispatch_semaphore_wait(box.changed, dispatch_time(DISPATCH_TIME_NOW, 120 * NSEC_PER_SEC));
    dispatch_sync(dispatch_get_main_queue(), ^{
        [box.manager stopUpdatingLocation];
        box.manager.delegate = nil;
    });
    return location_answer([CLLocationManager authorizationStatus]);
}

/* Google Play services' location in every app's process: one answer of the user's, kept. */
static int gms_location_permission(bool ask)
{
    NSUserDefaults *d = [NSUserDefaults standardUserDefaults];
    NSInteger kept = [d integerForKey:@"permission-gms_location"];
    NSInteger b;
    if (kept == MEGLER_PERMISSION_GRANTED || kept == MEGLER_PERMISSION_DENIED_FIXED || !ask) return (int)kept;
    b = MGAskUser(@"Google Play services' location",
                  @"Google Play services, in each app that uses them, may tell the app where the device is (its fused location, "
                  @"nearby places). Allow it for every app?",
                  @[ @"Don't allow", @"Allow" ]);
    if (b < 0) return (int)kept;
    kept = b == 1 ? MEGLER_PERMISSION_GRANTED : MEGLER_PERMISSION_DENIED_FIXED;
    [d setInteger:kept forKey:@"permission-gms_location"];
    [d synchronize];
    return (int)kept;
}

int MGAskPermission(void *user, const char *group, bool ask)
{
    NSString *g = [NSString stringWithUTF8String:group ?: ""];
    NSString *key = [NSString stringWithFormat:@"permission-%@@%@", g, g_package ?: @""];
    NSUserDefaults *d = [NSUserDefaults standardUserDefaults];
    int answer;
    (void)user;
    /* What the user set for the app in Settings comes first: refused (3), or asked each run (0) where nothing else says. */
    if ([d objectForKey:key] && [d integerForKey:key] == MEGLER_PERMISSION_DENIED_FIXED) answer = MEGLER_PERMISSION_DENIED_FIXED;
    else if ([g isEqualToString:@"location"]) answer = location_permission(ask);
    else if ([g isEqualToString:@"gms_location"]) answer = gms_location_permission(ask);
    else answer = MEGLER_PERMISSION_GRANTED;
    MGLog(@"permission: %@ %@%@", g, answer == MEGLER_PERMISSION_GRANTED ? @"granted" : answer == MEGLER_PERMISSION_DENIED ? @"denied"
                                     : answer == MEGLER_PERMISSION_DENIED_FIXED ? @"denied for good" : @"not decided",
          ask ? @" (asked)" : @"");
    return answer;
}

/* -------------------------------------------------------------------- adb */

int MGAskAdbKey(void *user, const char *fingerprint, const char *comment)
{
    NSString *fp = [NSString stringWithUTF8String:fingerprint ?: ""], *who = comment && comment[0] ? [NSString stringWithUTF8String:comment] : nil;
    NSString *message = [NSString stringWithFormat:@"The computer's RSA key fingerprint is:\n%@%@", fp,
                                                    who ? [NSString stringWithFormat:@"\n\nIt calls itself %@.", who] : @""];
    NSInteger b;
    (void)user;
    MGLog(@"system: a computer asks to debug over adb: %@, key %@", who ?: @"(no name)", fp);
    b = MGAskUser(@"Allow USB debugging?", message, @[ @"Don't allow", @"Allow once", @"Always allow from this computer" ]);
    MGLog(@"system: adb's question answered %@", b == 2 ? @"Always allow" : b == 1 ? @"Allow once" : b == 0 ? @"Don't allow" : @"by nobody");
    return b == 2 ? 2 : b == 1 ? 1 : 0;
}

/* -------------------------------------------------------------- uninstall */

/* The user's no, for the app that asked (megler.Installs reads it): installs/<package>.uninstall.txt in the phone's apps. */
static void uninstall_declined(NSString *package, NSString *why)
{
    NSString *dir = [MGPhoneAppsFolder() stringByAppendingPathComponent:@"installs"];
    NSString *line = [NSString stringWithFormat:@"%llu\tdeclined\t%@\n", (unsigned long long)(CFAbsoluteTimeGetCurrent() * 1000), why];
    if (!MGPhoneAppsFolder()) return;
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
    [line writeToFile:[dir stringByAppendingPathComponent:[package stringByAppendingString:@".uninstall.txt"]] atomically:YES
             encoding:NSUTF8StringEncoding
                error:NULL];
}

bool MGAskUninstall(void *user, const char *package)
{
    NSString *pkg = [NSString stringWithUTF8String:package ?: ""], *path = MGLibraryApk(pkg), *label = MGPhoneAppLabel(pkg) ?: pkg;
    (void)user;
    if (!path) {
        MGLog(@"system: the app asked to uninstall %@, which Megler's library does not have", pkg);
        return false;
    }
    MGLog(@"system: the app asks to uninstall %@", pkg);
    dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
        NSInteger b = MGAskUser([NSString stringWithFormat:@"Uninstall %@?", label],
                                [NSString stringWithFormat:@"%@ asks to uninstall %@. Its APK goes from Megler's library, and its icon from the "
                                                           @"home screen.", app_name(), label],
                                @[ @"Cancel", @"Uninstall" ]);
        if (b != 1) {
            MGLog(@"system: %@ kept: the user said no", pkg);
            uninstall_declined(pkg, @"The user kept it");
            return;
        }
        [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
        [[NSFileManager defaultManager] removeItemAtPath:[path stringByAppendingPathExtension:@"splits"] error:NULL];
        MGPhoneAppsForget(pkg);
        MGLog(@"system: %@ uninstalled (%@)", pkg, path.lastPathComponent);
        /* Its app of its own goes with it (the APK gone, MGSeparateApps takes the app away). */
        dispatch_async(dispatch_get_main_queue(), ^{ MGSeparateSyncOne(path, @{ @"package": pkg }, nil); });
    });
    return true;
}
