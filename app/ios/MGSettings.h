#import <UIKit/UIKit.h>

/*
 * The settings of the W10M shell (its shell/Settings.h), kept in the user defaults: Megler's, which every app goes by, and
 * an app's own over them, under the key with "@<package>" after it. Each app takes them as it starts.
 *
 *   megler.renderCap       the longer side of the surface an app draws to, in pixels: "1600", "1280", "960", "800", or "0"
 *                          for the screen's own; 1280 when not set
 *   megler.locale          the language and region apps are told, a BCP 47 tag; "device" or not set: the device's
 *   megler.location        "phone": where the device is; "set": the place in megler.location.place ("latitude,longitude")
 *   megler.appTheme        "light" or "dark" (iOS 6 has no theme of its own: light when not set)
 *   megler.accent          the accent colour, eight hex digits AARRGGBB; Megler's green when not set
 */
extern NSString *const MGSettingRenderCap, *const MGSettingLocale, *const MGSettingLocation, *const MGSettingPlace,
    *const MGSettingTheme, *const MGSettingAccent;

/* What an app goes by: its own, else Megler's; nil when neither is set. `package` nil: Megler's alone. */
NSString *MGSettingGet(NSString *key, NSString *package);
/* Megler's (package nil) or one app's own; a nil value removes it, and an app goes by Megler's again. */
void MGSettingSet(NSString *key, NSString *package, NSString *value);
/* An app's own only, nil when it goes by Megler's. */
NSString *MGSettingOwn(NSString *key, NSString *package);

/* The longer side of an app's surface, 0 for the screen's own. */
int MGRenderCap(NSString *package);
/* The place set by hand, when the app is to be told it: YES with its latitude and longitude. */
BOOL MGSetPlace(NSString *package, double *latitude, double *longitude);
/* "latitude,longitude" read: NO when it is not two numbers on Earth. */
BOOL MGParsePlace(NSString *text, double *latitude, double *longitude);
/* The language and region an app is told: its setting, else the device's. */
NSString *MGLocaleTag(NSString *package);

/* Megler's Settings, or one app's (`package`, shown as `label`), where every choice may be "As in Megler". */
@interface MGSettingsViewController : UITableViewController
- (instancetype)initForPackage:(NSString *)package label:(NSString *)label;
@end
