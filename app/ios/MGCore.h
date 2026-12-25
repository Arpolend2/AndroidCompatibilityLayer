/*
 * The core, as the shell calls it.
 *
 * Every call into the core goes through mg_aligned_callv (MGAligned.S): the
 * core is built to Android's calling convention and needs the stack aligned
 * to 8, which iOS code does not keep (docs/IOS-ABI.md). The arguments cross as
 * 32-bit words, which both conventions place alike; a float as its bits.
 * Nothing in the shell calls a megler_ function directly.
 */
#import <UIKit/UIKit.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

uint64_t mg_aligned_callv(void *fn, const uint32_t *args, uint32_t n);

#define MG_W(x) ((uint32_t)(uintptr_t)(x))
#define MGCALL0(fn) mg_aligned_callv((void *)(fn), (const uint32_t[4]){ 0 }, 0)
#define MGCALL1(fn, a) mg_aligned_callv((void *)(fn), (const uint32_t[4]){ MG_W(a) }, 1)
#define MGCALL2(fn, a, b) mg_aligned_callv((void *)(fn), (const uint32_t[4]){ MG_W(a), MG_W(b) }, 2)
#define MGCALL3(fn, a, b, c) mg_aligned_callv((void *)(fn), (const uint32_t[4]){ MG_W(a), MG_W(b), MG_W(c) }, 3)
#define MGCALL4(fn, a, b, c, d) mg_aligned_callv((void *)(fn), (const uint32_t[4]){ MG_W(a), MG_W(b), MG_W(c), MG_W(d) }, 4)
#define MGCALL6(fn, a, b, c, d, e, f) mg_aligned_callv((void *)(fn), (const uint32_t[6]){ MG_W(a), MG_W(b), MG_W(c), MG_W(d), MG_W(e), MG_W(f) }, 6)
#define MGCALL7(fn, a, b, c, d, e, f, g) \
    mg_aligned_callv((void *)(fn), (const uint32_t[7]){ MG_W(a), MG_W(b), MG_W(c), MG_W(d), MG_W(e), MG_W(f), MG_W(g) }, 7)

static inline uint32_t MGFloatBits(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

/* Where Megler keeps things: the folder APKs are put in (reachable by iFunBox and the like: /var/mobile/Media is what
   they see), the apps' data, the bundle. */
NSString *MGApkFolder(void);
NSString *MGDataFolder(void);

/* Once, at start: the core's configuration, its log into <data>/megler.log. False when no Android code can run here. */
BOOL MGCoreInit(void);
BOOL MGCoreReady(void);
/* The core's log, as lines; also kept in the file. */
NSString *MGLogPath(void);
void MGLog(NSString *format, ...) NS_FORMAT_FUNCTION(1, 2);

/* The look a Java app is given (megler_set_theme): the accent colour, 0xAARRGGBB, and whether it is night; Settings keeps both,
   Megler's (package nil) and an app's own (MGSettings.h). */
uint32_t MGThemeAccent(NSString *package);
BOOL MGThemeNight(NSString *package);
/* The device's language and region as a BCP 47 tag ("ru-RU"). */
NSString *MGDeviceLocaleTag(void);

/* The app's surface pixels in a point of the screen: the screen's scale, less when Settings caps the surface (renderCap). For
   what the shell tells the core in pixels: touches, the status bar, the keyboard. */
CGFloat MGSurfaceScale(void);
void MGSetSurfaceScale(CGFloat scale);

/*
 * An app that came in several APKs is its base, X.apk, and beside it the folder megler_bundle_unpack made of its splits,
 * X.apk.splits, as Megler for Windows 10 Mobile keeps them; the core is given both. nil for an app in one APK.
 */
NSString *MGSplitsFolder(NSString *apk);
/* A bundle of split APKs (.apks, .xapk, .apkm), which the library unpacks into such a pair. */
BOOL MGIsBundle(NSString *path);
/* megler_bundle_unpack into `apk` and its splits folder, for this screen and the user's languages; its JSON, parsed (nil when
   out of memory). `progress` is called with the part done, 0 to 1, on the unpacking thread. Takes a while: not on the main thread. */
NSDictionary *MGBundleUnpack(NSString *bundle, NSString *apk, void (^progress)(double part));

/* What an APK is (megler_apk_report, or megler_apk_report_splits with its splits), parsed; nil when it cannot be read. */
NSDictionary *MGApkReport(NSString *path);
/* The APK's icon (with its splits'), decoded; nil when it has none. */
UIImage *MGApkIcon(NSString *path);

#ifdef __cplusplus
}
#endif
