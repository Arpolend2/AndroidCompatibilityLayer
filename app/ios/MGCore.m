#import "MGCore.h"

#import "MGEGL.h"
#import "MGSeparateApps.h"
#import "MGSettings.h"

#include <mach/mach.h>
#include <pthread.h>
#include <sys/sysctl.h>

static BOOL g_ready;
static FILE *g_log;
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;

NSString *MGApkFolder(void) { return @"/var/mobile/Media/Megler"; }
NSString *MGDataFolder(void) { return @"/var/mobile/Library/Megler"; }
/* Megler's log, or an app's of its own (MGSeparateApps.h), which may run beside Megler: logs/<package>.log. */
NSString *MGLogPath(void)
{
    NSString *package = MGSeparatePackage();
    if (package) return [[MGDataFolder() stringByAppendingPathComponent:@"logs"] stringByAppendingPathComponent:[package stringByAppendingPathExtension:@"log"]];
    return [MGDataFolder() stringByAppendingPathComponent:@"megler.log"];
}

static void write_line(const char *line)
{
    pthread_mutex_lock(&g_log_lock);
    if (g_log) {
        fputs(line, g_log);
        fputc('\n', g_log);
        fflush(g_log);
    }
    pthread_mutex_unlock(&g_log_lock);
}

void MGLog(NSString *format, ...)
{
    va_list ap;
    NSString *s;
    va_start(ap, format);
    s = [[NSString alloc] initWithFormat:format arguments:ap];
    va_end(ap);
    write_line([[@"shell: " stringByAppendingString:s] UTF8String]);
    NSLog(@"%@", s);
}

/* The core's lines, from any of its threads. */
static void core_log(int level, const char *line, void *user)
{
    (void)level;
    (void)user;
    write_line(line);
}

/* What iOS lets a process use: it ends one that goes much past about half of the memory (jetsam), with no warning to it. */
static uint64_t memory_limit(void)
{
    uint64_t mem = 0;
    size_t len = sizeof(mem);
    int mib[2] = { CTL_HW, HW_MEMSIZE };
    if (sysctl(mib, 2, &mem, &len, NULL, 0) != 0) return 0;
    return mem / 2;
}

static uint64_t memory_usage(void)
{
    struct task_basic_info info;
    mach_msg_type_number_t count = TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_BASIC_INFO, (task_info_t)&info, &count) != KERN_SUCCESS) return 0;
    return info.resident_size;
}

BOOL MGCoreInit(void)
{
    static megler_config config;
    static char data[512], package[512];
    NSFileManager *fm = [NSFileManager defaultManager];
    if (g_ready) return YES;
    {
        /*
         * OpenGL ES keeps a cache of compiled shaders in <Caches>/<bundle id>/com.apple.opengl/shaders.maps, and holds a lock
         * on it while a context lives. For an app in /Applications that folder is the user's shared Caches, not a
         * container of the app's, and iOS ends an app that is suspended holding a lock on a file there (0xdead10cc,
         * "suspended with locked system files", every time Megler went to the background on an iPad 2 with a game on
         * screen). A plain file that cannot be written stands where the folder would be: OpenGL then keeps no cache.
         */
        NSString *caches = [NSSearchPathForDirectoriesInDomains(NSCachesDirectory, NSUserDomainMask, YES) firstObject];
        NSString *gl = [[caches stringByAppendingPathComponent:[NSBundle mainBundle].bundleIdentifier] stringByAppendingPathComponent:@"com.apple.opengl"];
        BOOL dir = NO;
        if (caches && (![fm fileExistsAtPath:gl isDirectory:&dir] || dir)) {
            [fm removeItemAtPath:gl error:NULL];
            [fm createDirectoryAtPath:[gl stringByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil error:NULL];
            [fm createFileAtPath:gl contents:[NSData data] attributes:@{ NSFilePosixPermissions: @0444 }];
        }
    }
    [fm createDirectoryAtPath:MGDataFolder() withIntermediateDirectories:YES attributes:nil error:NULL];
    [fm createDirectoryAtPath:MGApkFolder() withIntermediateDirectories:YES attributes:nil error:NULL];
    /* The log of the run before is kept beside, as megler.prev.log: the one that matters is often the one that ended. */
    [fm createDirectoryAtPath:[MGLogPath() stringByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil error:NULL];
    [fm removeItemAtPath:[[MGLogPath() stringByDeletingPathExtension] stringByAppendingPathExtension:@"prev.log"] error:NULL];
    [fm moveItemAtPath:MGLogPath() toPath:[[MGLogPath() stringByDeletingPathExtension] stringByAppendingPathExtension:@"prev.log"] error:NULL];
    g_log = fopen([MGLogPath() fileSystemRepresentation], "w");
    MGLog(@"Megler for iOS, %@ %@, %@", [UIDevice currentDevice].systemName, [UIDevice currentDevice].systemVersion, MGEGLDescribe());
    strlcpy(data, [MGDataFolder() fileSystemRepresentation], sizeof(data));
    strlcpy(package, [[[NSBundle mainBundle] bundlePath] fileSystemRepresentation], sizeof(package));
    config.data_dir = data;
    config.package_dir = package;
    config.log = core_log;
    config.memory_limit = memory_limit;
    config.memory_usage = memory_usage;
    MGCALL1(megler_set_gl_provider, MGEGLResolve);
    g_ready = (BOOL)(MGCALL1(megler_init, &config) & 1);
    {
        /* The device's time zone (tzdata's names: iOS's are the same); the language and region and the look as Settings has
           them, which the player sets again for the app it runs. */
        NSString *zone = [NSTimeZone localTimeZone].name;
        if (zone) MGCALL1(megler_set_timezone, [zone UTF8String]);
        MGCALL1(megler_set_locale, [MGLocaleTag(nil) UTF8String]);
        MGCALL2(megler_set_theme, MGThemeAccent(nil), MGThemeNight(nil));
    }
    MGLog(@"the core %@", g_ready ? @"is ready" : @"could not start: no executable memory (is the device jailbroken?)");
    return g_ready;
}

BOOL MGCoreReady(void) { return g_ready; }

/* iOS 6 has no accent colour and no night mode of its own: Megler's green, and day, unless Settings says otherwise. */
uint32_t MGThemeAccent(NSString *package)
{
    NSString *v = MGSettingGet(MGSettingAccent, package);
    unsigned argb = 0;
    return v && [[NSScanner scannerWithString:v] scanHexInt:&argb] ? (uint32_t)argb : 0xFF3DDC84u;
}

BOOL MGThemeNight(NSString *package) { return [MGSettingGet(MGSettingTheme, package) isEqualToString:@"dark"]; }

NSString *MGDeviceLocaleTag(void)
{
    NSString *lang = [[NSLocale preferredLanguages] firstObject] ?: @"en";
    NSString *region = [[NSLocale currentLocale] objectForKey:NSLocaleCountryCode];
    return [lang rangeOfString:@"-"].location == NSNotFound && region ? [NSString stringWithFormat:@"%@-%@", lang, region] : lang;
}

static CGFloat g_surface_scale;

CGFloat MGSurfaceScale(void) { return g_surface_scale > 0 ? g_surface_scale : [UIScreen mainScreen].scale; }
void MGSetSurfaceScale(CGFloat scale) { g_surface_scale = scale; }

NSString *MGSplitsFolder(NSString *apk)
{
    NSString *dir = [apk stringByAppendingPathExtension:@"splits"];
    BOOL isDir = NO;
    return [[NSFileManager defaultManager] fileExistsAtPath:dir isDirectory:&isDir] && isDir ? dir : nil;
}

BOOL MGIsBundle(NSString *path)
{
    NSString *ext = path.pathExtension.lowercaseString;
    return [ext isEqualToString:@"apks"] || [ext isEqualToString:@"xapk"] || [ext isEqualToString:@"apkm"];
}

/* The core's JSON, parsed, and given back to it. */
static NSDictionary *json_taken(char *json)
{
    NSDictionary *d;
    if (!json) return nil;
    d = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:json length:strlen(json)] options:0 error:NULL];
    MGCALL1(megler_free, json);
    return [d isKindOfClass:[NSDictionary class]] ? d : nil;
}

/*
 * megler_bundle_unpack's progress, called by the core in Android's calling convention: its two 64-bit counts are in r2:r3
 * (r1 left unused, to start a pair on an even register) and in the next two words on the stack -- where this function,
 * in iOS's convention, finds them as the words after one it does not use (docs/IOS-ABI.md).
 */
static void unpack_progress(void *user, uint32_t unused, uint32_t done_lo, uint32_t done_hi, uint32_t total_lo, uint32_t total_hi)
{
    void (^progress)(double) = (__bridge void (^)(double))user;
    uint64_t done = ((uint64_t)done_hi << 32) | done_lo, total = ((uint64_t)total_hi << 32) | total_lo;
    (void)unused;
    if (progress && total) progress((double)done / (double)total);
}

NSDictionary *MGBundleUnpack(NSString *bundle, NSString *apk, void (^progress)(double part))
{
    /* The languages whose strings are kept: the user's, by their codes, and English, which an app's defaults often are. */
    NSMutableArray *langs = [NSMutableArray array];
    static int dpi;
    for (NSString *l in [NSLocale preferredLanguages]) {
        NSString *code = [[l componentsSeparatedByString:@"-"] firstObject].lowercaseString;
        if (code.length && ![langs containsObject:code]) [langs addObject:code];
        if (langs.count >= 3) break;
    }
    if (![langs containsObject:@"en"]) [langs addObject:@"en"];
    /* The density the player will tell the app (MGPlayerViewController.m), whose pictures are the ones to keep. */
    if (!dpi) dpi = (int)lround(160 * [UIScreen mainScreen].scale);
    MGLog(@"library: unpacking %@ for %d dpi, languages %@", bundle.lastPathComponent, dpi, [langs componentsJoinedByString:@","]);
    return json_taken((char *)(uintptr_t)MGCALL7(megler_bundle_unpack, [bundle fileSystemRepresentation], [apk fileSystemRepresentation],
                                                 [[apk stringByAppendingPathExtension:@"splits"] fileSystemRepresentation], dpi,
                                                 [[langs componentsJoinedByString:@","] UTF8String], unpack_progress, (__bridge void *)progress));
}

NSDictionary *MGApkReport(NSString *path)
{
    NSString *splits = MGSplitsFolder(path);
    if (splits) return json_taken((char *)(uintptr_t)MGCALL2(megler_apk_report_splits, [path fileSystemRepresentation], [splits fileSystemRepresentation]));
    return json_taken((char *)(uintptr_t)MGCALL1(megler_apk_report, [path fileSystemRepresentation]));
}

UIImage *MGApkIcon(NSString *path)
{
    uint8_t *bytes = NULL;
    size_t size = 0;
    UIImage *image = nil;
    NSString *splits = MGSplitsFolder(path);
    bool got = splits ? MGCALL4(megler_apk_icon_splits, [path fileSystemRepresentation], [splits fileSystemRepresentation], &bytes, &size) & 1
                      : MGCALL3(megler_apk_icon, [path fileSystemRepresentation], &bytes, &size) & 1;
    if (!got || !bytes) return nil;
    image = [UIImage imageWithData:[NSData dataWithBytes:bytes length:size]];
    if (!image) {
        /* A WebP, which iOS cannot read: the core decodes it. */
        int w = 0, h = 0;
        if ((MGCALL4(megler_webp_size, bytes, size, &w, &h) & 1) && w > 0 && h > 0 && w <= 1024 && h <= 1024) {
            NSMutableData *pixels = [NSMutableData dataWithLength:(NSUInteger)(w * h * 4)];
            if (MGCALL6(megler_webp_decode, bytes, size, pixels.mutableBytes, w, h, w * 4) & 1) {
                /* B, G, R, A premultiplied: what CoreGraphics calls little-endian premultiplied-first. */
                CGColorSpaceRef rgb = CGColorSpaceCreateDeviceRGB();
                CGContextRef ctx = CGBitmapContextCreate(pixels.mutableBytes, (size_t)w, (size_t)h, 8, (size_t)w * 4, rgb,
                                                         kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Little);
                CGImageRef cg = ctx ? CGBitmapContextCreateImage(ctx) : NULL;
                if (cg) image = [UIImage imageWithCGImage:cg];
                if (cg) CGImageRelease(cg);
                if (ctx) CGContextRelease(ctx);
                CGColorSpaceRelease(rgb);
            }
        }
    }
    MGCALL1(megler_free, bytes);
    return image;
}
