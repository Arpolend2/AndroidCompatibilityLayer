#import "MGSeparateApps.h"

#import "MGCore.h"
#import "MGSettings.h"

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>

static NSString *const SETTING = @"megler.separate";

/* Names as the device takes them: a bundle id and a URL scheme have no "_", which an Android package may have. */
static NSString *dashed(NSString *package) { return [package stringByReplacingOccurrencesOfString:@"_" withString:@"-"]; }
static NSString *bundle_name(NSString *package) { return [@"Megler-" stringByAppendingString:package]; }
static NSString *app_folder(NSString *package) { return [NSString stringWithFormat:@"/Applications/%@.app", bundle_name(package)]; }
static NSString *bundle_id(NSString *package) { return [@"ru.computershik.megler.app." stringByAppendingString:dashed(package)]; }
static NSString *url_scheme(NSString *package) { return [@"megler-" stringByAppendingString:dashed(package).lowercaseString]; }
static NSString *staging(void) { return [MGDataFolder() stringByAppendingPathComponent:@"separate"]; }

NSString *MGSeparateApk(void)
{
    static NSString *apk;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        NSString *rel = [[NSBundle mainBundle] objectForInfoDictionaryKey:@"MeglerAPK"];
        if ([rel isKindOfClass:[NSString class]] && rel.length) apk = [MGApkFolder() stringByAppendingPathComponent:rel];
    });
    return apk;
}

NSString *MGSeparatePackage(void)
{
    NSString *p = MGSeparateApk() ? [[NSBundle mainBundle] objectForInfoDictionaryKey:@"MeglerPackage"] : nil;
    return [p isKindOfClass:[NSString class]] ? p : nil;
}

static NSDictionary *installed_info(NSString *package)
{
    return [NSDictionary dictionaryWithContentsOfFile:[app_folder(package) stringByAppendingPathComponent:@"Info.plist"]];
}

BOOL MGSeparateInstalled(NSString *package) { return package && installed_info(package) != nil; }

BOOL MGSeparateWanted(NSString *package) { return ![MGSettingOwn(SETTING, package) isEqualToString:@"off"]; }

void MGSeparateSetWanted(NSString *package, BOOL wanted) { MGSettingSet(SETTING, package, wanted ? nil : @"off"); }

/* What an app was made from: the APK as it is now, and the Megler that made it (a newer one may make it otherwise). */
static NSString *source_of(NSString *path, NSDictionary *report)
{
    NSDictionary *a = [[NSFileManager defaultManager] attributesOfItemAtPath:path error:NULL];
    return [NSString stringWithFormat:@"%@|%llu|%.0f|%@|%@", path.lastPathComponent, a.fileSize, a.fileModificationDate.timeIntervalSince1970,
                                      report[@"versionCode"] ?: @0, [[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleVersion"] ?: @"?"];
}

/* The icon as a home screen's: square, on white (an Android icon's transparent edges would show black), unglossed. */
static NSData *icon_png(UIImage *icon, CGFloat side)
{
    UIImage *out;
    UIGraphicsBeginImageContextWithOptions(CGSizeMake(side, side), YES, 1);
    [[UIColor whiteColor] setFill];
    UIRectFill(CGRectMake(0, 0, side, side));
    [icon drawInRect:CGRectMake(side * 0.06, side * 0.06, side * 0.88, side * 0.88)];
    out = UIGraphicsGetImageFromCurrentImageContext();
    UIGraphicsEndImageContext();
    return UIImagePNGRepresentation(out);
}

/* The app's folder as the helper is to copy it: Megler's Info.plist made the app's, and its icons. */
static BOOL stage(NSString *path, NSDictionary *report, NSString **why)
{
    static const struct { const char *name; CGFloat side; } icons[] = {
        { "Icon.png", 57 }, { "Icon@2x.png", 114 }, { "Icon-72.png", 72 }, { "Icon-72@2x.png", 144 },
        { "Icon-60@2x.png", 120 }, { "Icon-76.png", 76 }, { "Icon-76@2x.png", 152 },
    };
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *package = report[@"package"], *dir = [staging() stringByAppendingPathComponent:[bundle_name(package) stringByAppendingPathExtension:@"app"]];
    NSString *megler = [[NSBundle mainBundle] bundlePath], *label = [report[@"label"] isKindOfClass:[NSString class]] ? report[@"label"]
                                                                                                                  : path.lastPathComponent.stringByDeletingPathExtension;
    NSMutableDictionary *info = [NSMutableDictionary dictionaryWithContentsOfFile:[megler stringByAppendingPathComponent:@"Info.plist"]];
    UIImage *icon = MGApkIcon(path);
    size_t i;
    if (!info) {
        *why = @"Megler's Info.plist could not be read";
        return NO;
    }
    [fm removeItemAtPath:dir error:NULL];
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL]) {
        *why = [@"no folder " stringByAppendingString:dir];
        return NO;
    }
    info[@"CFBundleIdentifier"] = bundle_id(package);
    info[@"CFBundleName"] = label;
    info[@"CFBundleDisplayName"] = label;
    info[@"CFBundleExecutable"] = @"Megler";
    /* APK files and megler:// are Megler's to take; this app answers its own scheme only. */
    [info removeObjectForKey:@"CFBundleDocumentTypes"];
    [info removeObjectForKey:@"UTImportedTypeDeclarations"];
    info[@"CFBundleURLTypes"] = @[ @{ @"CFBundleURLName": bundle_id(package), @"CFBundleURLSchemes": @[ url_scheme(package) ] } ];
    info[@"UIStatusBarHidden"] = @YES;
    info[@"MeglerAPK"] = [path substringFromIndex:MIN(path.length, MGApkFolder().length + 1)];
    info[@"MeglerPackage"] = package;
    info[@"MeglerSource"] = source_of(path, report);
    if (![info writeToFile:[dir stringByAppendingPathComponent:@"Info.plist"] atomically:YES]) {
        *why = @"the app's Info.plist could not be written";
        return NO;
    }
    for (i = 0; i < sizeof(icons) / sizeof(icons[0]); i++) {
        NSString *name = [NSString stringWithUTF8String:icons[i].name];
        NSString *to = [dir stringByAppendingPathComponent:name];
        @autoreleasepool {
            /* An APK without an icon has Megler's. */
            if (icon) [icon_png(icon, icons[i].side) writeToFile:to atomically:YES];
            else [fm copyItemAtPath:[megler stringByAppendingPathComponent:name] toPath:to error:NULL];
        }
    }
    return YES;
}

/* megler-helper, run and waited for, with an environment of its own (Megler's has the jailbreak's DYLD_ variables, which a
   setuid program is not given and dyld says so); what it says goes to the log. */
static BOOL helper(NSString *mode, NSArray *names)
{
    static char *env[] = { "PATH=/usr/bin:/bin:/usr/sbin:/sbin", NULL };
    NSString *exe = [[[NSBundle mainBundle] bundlePath] stringByAppendingPathComponent:@"megler-helper"];
    NSString *out = [staging() stringByAppendingPathComponent:@"helper.log"];
    NSMutableArray *args = [NSMutableArray arrayWithObjects:exe, mode, nil];
    posix_spawn_file_actions_t fa;
    char **argv;
    pid_t pid;
    int status = -1, rc;
    NSUInteger i;
    [args addObjectsFromArray:names];
    argv = calloc(args.count + 1, sizeof(char *));
    for (i = 0; i < args.count; i++) argv[i] = (char *)[args[i] fileSystemRepresentation];
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 1, [out fileSystemRepresentation], O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_adddup2(&fa, 1, 2);
    rc = posix_spawn(&pid, argv[0], &fa, NULL, argv, env);
    posix_spawn_file_actions_destroy(&fa);
    free(argv);
    if (rc == 0) waitpid(pid, &status, 0);
    for (NSString *line in [[NSString stringWithContentsOfFile:out encoding:NSUTF8StringEncoding error:NULL] componentsSeparatedByString:@"\n"])
        if (line.length) MGLog(@"apps: %@", line);
    if (rc != 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        MGLog(@"apps: megler-helper %@ %@ failed (%d, status %d)", mode, [names componentsJoinedByString:@" "], rc, status);
        return NO;
    }
    return YES;
}

/* `only`: the one package to bring in line, the others left as they are; nil for all of them. */
static void sync_apps(NSDictionary *reports, NSString *only, void (^done)(void))
{
    static dispatch_queue_t queue;
    if (!queue) queue = dispatch_queue_create("megler.separate", DISPATCH_QUEUE_SERIAL);
    dispatch_async(queue, ^{
        NSFileManager *fm = [NSFileManager defaultManager];
        NSMutableDictionary *wanted = [NSMutableDictionary dictionary];       /* package -> path */
        NSMutableArray *install = [NSMutableArray array], *remove = [NSMutableArray array];
        for (NSString *path in [reports.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
            NSDictionary *r = reports[path];
            NSString *package = r[@"package"];
            if (![r[@"ok"] boolValue] || ![r[@"runnable"] boolValue] || ![r[@"supported"] boolValue] || ![package isKindOfClass:[NSString class]]
                || !package.length || wanted[package] || !MGSeparateWanted(package) || ![fm fileExistsAtPath:path])
                continue;
            wanted[package] = path;
        }
        for (NSString *package in wanted) {
            NSString *path = wanted[package], *why = nil;
            NSDictionary *have = installed_info(package);
            if ([have[@"MeglerSource"] isEqual:source_of(path, reports[path])]) continue;
            @autoreleasepool {
                if (stage(path, reports[path], &why)) [install addObject:bundle_name(package)];
                else MGLog(@"apps: %@ could not be made: %@", package, why);
            }
        }
        for (NSString *name in [fm contentsOfDirectoryAtPath:@"/Applications" error:NULL]) {
            NSString *package;
            if (![name hasPrefix:@"Megler-"] || ![name hasSuffix:@".app"]) continue;
            package = [NSDictionary dictionaryWithContentsOfFile:[[@"/Applications" stringByAppendingPathComponent:name]
                                                                     stringByAppendingPathComponent:@"Info.plist"]][@"MeglerPackage"];
            if (only && ![package isEqual:only]) continue;
            if (![package isKindOfClass:[NSString class]] || !wanted[package]) [remove addObject:name.stringByDeletingPathExtension];
        }
        MGLog(@"apps: %u of the library's APKs%@ can be apps of their own; %u to make, %u to take away", (unsigned)wanted.count,
              only ? [@" (" stringByAppendingFormat:@"%@)", only] : @"", (unsigned)install.count, (unsigned)remove.count);
        if (install.count && helper(@"install", install)) MGLog(@"apps: %u on the home screen, made now: %@", (unsigned)install.count, install);
        if (remove.count && helper(@"remove", remove)) MGLog(@"apps: %u taken off the home screen: %@", (unsigned)remove.count, remove);
        if (done) dispatch_async(dispatch_get_main_queue(), done);
    });
}

void MGSeparateSync(NSDictionary *reports, void (^done)(void)) { sync_apps(reports, nil, done); }

void MGSeparateSyncOne(NSString *path, NSDictionary *report, void (^done)(void))
{
    NSString *package = report[@"package"];
    if (![package isKindOfClass:[NSString class]]) {
        if (done) dispatch_async(dispatch_get_main_queue(), done);
        return;
    }
    sync_apps(@{ path: report }, package, done);
}

BOOL MGSeparateOpen(NSString *package, NSString *activity)
{
    NSString *url = [url_scheme(package) stringByAppendingString:@"://"];
    if (activity.length)
        url = [url stringByAppendingFormat:@"start?activity=%@",
                                          [activity stringByAddingPercentEscapesUsingEncoding:NSUTF8StringEncoding]];
    MGLog(@"apps: %@ opened (%@)", package, url);
    return [[UIApplication sharedApplication] openURL:[NSURL URLWithString:url]];
}

static NSString *query_value(NSURL *url, NSString *key)
{
    for (NSString *pair in [url.query componentsSeparatedByString:@"&"])
        if ([pair hasPrefix:[key stringByAppendingString:@"="]])
            return [[pair substringFromIndex:key.length + 1] stringByReplacingPercentEscapesUsingEncoding:NSUTF8StringEncoding];
    return nil;
}

NSString *MGSeparateActivityOf(NSURL *url)
{
    NSString *package = MGSeparatePackage();
    if (!package || ![url.scheme isEqualToString:url_scheme(package)]) return nil;
    return query_value(url, @"activity");
}

NSString *MGRunUrlApk(NSURL *url)
{
    if (![url.scheme isEqualToString:@"megler"] || ![url.host isEqualToString:@"run"]) return nil;
    return query_value(url, @"apk");
}
