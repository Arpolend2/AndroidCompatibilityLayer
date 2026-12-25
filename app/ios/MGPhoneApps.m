#import "MGPhoneApps.h"

#import "MGCore.h"

static NSString *folder(void) { return [MGDataFolder() stringByAppendingPathComponent:@"phone-apps"]; }

/* A field of a line: no tab or line end in it. */
static NSString *field(id v)
{
    NSString *s = v ? [v description] : @"";
    for (NSString *c in @[ @"\t", @"\r", @"\n" ]) s = [s stringByReplacingOccurrencesOfString:c withString:@" "];
    return s;
}

/* The app's activities in <folder>/<package>, written again only when the APK is another one: its path, size and version
   are in source.txt there. NO when they could not be read. */
static BOOL describe(NSString *dir, NSString *package, NSString *apk, NSDictionary *report)
{
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *out = [dir stringByAppendingPathComponent:package], *splits = MGSplitsFolder(apk);
    NSString *source = [NSString stringWithFormat:@"%@\n%llu\n%@\n", apk, [[fm attributesOfItemAtPath:apk error:NULL] fileSize], report[@"versionCode"] ?: @0];
    NSString *had = [NSString stringWithContentsOfFile:[out stringByAppendingPathComponent:@"source.txt"] encoding:NSUTF8StringEncoding error:NULL];
    if ([had isEqualToString:source] && [fm fileExistsAtPath:[out stringByAppendingPathComponent:@"activities.json"]]) return YES;
    [fm removeItemAtPath:out error:NULL];
    if (!(MGCALL3(megler_apk_describe_activities, [apk fileSystemRepresentation], splits ? [splits fileSystemRepresentation] : NULL,
                  [out fileSystemRepresentation]) & 1)) {
        MGLog(@"phone apps: the activities of %@ could not be read", package);
        return NO;
    }
    [source writeToFile:[out stringByAppendingPathComponent:@"source.txt"] atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    return YES;
}

void MGPhoneAppsPublish(NSDictionary *apps)
{
    static dispatch_queue_t queue;
    static int asked;
    int mine;
    if (!queue) queue = dispatch_queue_create("megler.phone-apps", DISPATCH_QUEUE_SERIAL);
    mine = ++asked;
    dispatch_async(queue, ^{
        NSFileManager *fm = [NSFileManager defaultManager];
        NSString *dir = folder();
        NSMutableString *text = [NSMutableString string], *paths = [NSMutableString string];
        unsigned listed = 0, described = 0;
        if (mine != asked) return;
        [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
        for (NSString *path in [apps.allKeys sortedArrayUsingSelector:@selector(compare:)]) {
            NSDictionary *r = apps[path];
            NSString *package = r[@"package"];
            UIImage *icon;
            if (![r[@"ok"] boolValue] || ![package isKindOfClass:[NSString class]] || !package.length) continue;
            [paths appendFormat:@"%@\t%@\n", field(package), field(path)];
            if (![r[@"runnable"] boolValue]) continue;
            [text appendFormat:@"%@\t%@\t%@\t%@\t%@\n", field(package), field(r[@"activity"]), field(r[@"label"] ?: path.lastPathComponent.stringByDeletingPathExtension),
                               field(r[@"versionName"]), field(r[@"versionCode"] ?: @0)];
            listed++;
            @autoreleasepool {
                icon = MGApkIcon(path);
                if (icon) [UIImagePNGRepresentation(icon) writeToFile:[dir stringByAppendingPathComponent:[package stringByAppendingPathExtension:@"png"]] atomically:YES];
                if (describe(dir, package, path, r)) described++;
            }
        }
        if ([paths writeToFile:[dir stringByAppendingPathComponent:@"paths.txt"] atomically:YES encoding:NSUTF8StringEncoding error:NULL]
            && [text writeToFile:[dir stringByAppendingPathComponent:@"apps.txt"] atomically:YES encoding:NSUTF8StringEncoding error:NULL])
            MGLog(@"phone apps: %u listed for launchers, the activities of %u", listed, described);
        else
            MGLog(@"phone apps: the list could not be written");
    });
}

NSString *MGPhoneAppsFolder(void)
{
    return [[NSFileManager defaultManager] fileExistsAtPath:[folder() stringByAppendingPathComponent:@"apps.txt"]] ? folder() : nil;
}

NSString *MGLibraryApk(NSString *package)
{
    NSString *text = [NSString stringWithContentsOfFile:[folder() stringByAppendingPathComponent:@"paths.txt"] encoding:NSUTF8StringEncoding error:NULL];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        NSArray *f = [line componentsSeparatedByString:@"\t"];
        if (f.count == 2 && [f[0] isEqualToString:package] && [[NSFileManager defaultManager] fileExistsAtPath:f[1]]) return f[1];
    }
    return nil;
}

NSString *MGPhoneAppLabel(NSString *package)
{
    NSString *text = [NSString stringWithContentsOfFile:[folder() stringByAppendingPathComponent:@"apps.txt"] encoding:NSUTF8StringEncoding error:NULL];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        NSArray *f = [line componentsSeparatedByString:@"\t"];
        if (f.count >= 3 && [f[0] isEqualToString:package]) return f[2];
    }
    return nil;
}

void MGPhoneAppsForget(NSString *package)
{
    for (NSString *name in @[ @"apps.txt", @"paths.txt" ]) {
        NSString *file = [folder() stringByAppendingPathComponent:name];
        NSString *text = [NSString stringWithContentsOfFile:file encoding:NSUTF8StringEncoding error:NULL];
        NSMutableString *kept = [NSMutableString string];
        if (!text) continue;
        for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
            if (!line.length || [[line componentsSeparatedByString:@"\t"][0] isEqualToString:package]) continue;
            [kept appendFormat:@"%@\n", line];
        }
        [kept writeToFile:file atomically:YES encoding:NSUTF8StringEncoding error:NULL];
    }
    MGLog(@"phone apps: %@ taken out of the list", package);
}
