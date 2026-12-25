/*
 * Settings, as the W10M shell's Settings screen has them (ui/SettingsScreen.cpp): the size of the surface apps draw to,
 * the language and region and where apps are told the device is, their look, the device's folders in Android's storage,
 * and what Megler is. An app's own page has the same choices, each with "As in Megler" first.
 */
#import "MGSettings.h"

#import "MGCore.h"
#import "MGStorage.h"
#import "MGTextViewController.h"

NSString *const MGSettingRenderCap = @"megler.renderCap";
NSString *const MGSettingLocale = @"megler.locale";
NSString *const MGSettingLocation = @"megler.location";
NSString *const MGSettingPlace = @"megler.location.place";
NSString *const MGSettingTheme = @"megler.appTheme";
NSString *const MGSettingAccent = @"megler.accent";

static NSString *key_for(NSString *key, NSString *package) { return package ? [NSString stringWithFormat:@"%@@%@", key, package] : key; }

/*
 * Megler's preferences domain, whichever app of Megler's reads it: an app installed on its own (MGSeparateApps.h) runs
 * under a bundle id of its own, whose user defaults would be another domain.
 */
#define MEGLER_DOMAIN CFSTR("ru.computershik.megler")

NSString *MGSettingOwn(NSString *key, NSString *package)
{
    id v;
    if (!key) return nil;
    v = (__bridge_transfer id)CFPreferencesCopyAppValue((__bridge CFStringRef)key_for(key, package), MEGLER_DOMAIN);
    return [v isKindOfClass:[NSString class]] ? v : nil;
}

NSString *MGSettingGet(NSString *key, NSString *package)
{
    return (package ? MGSettingOwn(key, package) : nil) ?: MGSettingOwn(key, nil);
}

void MGSettingSet(NSString *key, NSString *package, NSString *value)
{
    if (!key) return;
    CFPreferencesSetAppValue((__bridge CFStringRef)key_for(key, package), (__bridge CFStringRef)value, MEGLER_DOMAIN);
    CFPreferencesAppSynchronize(MEGLER_DOMAIN);
}

int MGRenderCap(NSString *package)
{
    NSString *v = MGSettingGet(MGSettingRenderCap, package);
    return v ? MAX(0, v.intValue) : 1280;
}

BOOL MGParsePlace(NSString *text, double *latitude, double *longitude)
{
    NSArray *parts = [text componentsSeparatedByString:@","];
    NSScanner *a, *b;
    double lat, lon;
    if (parts.count != 2) return NO;
    a = [NSScanner scannerWithString:parts[0]];
    b = [NSScanner scannerWithString:parts[1]];
    if (![a scanDouble:&lat] || !a.isAtEnd || ![b scanDouble:&lon] || !b.isAtEnd) return NO;
    if (lat < -90 || lat > 90 || lon < -180 || lon > 180) return NO;
    *latitude = lat;
    *longitude = lon;
    return YES;
}

BOOL MGSetPlace(NSString *package, double *latitude, double *longitude)
{
    if (![MGSettingGet(MGSettingLocation, package) isEqualToString:@"set"]) return NO;
    return MGParsePlace(MGSettingGet(MGSettingPlace, package) ?: @"55.751244,37.618423", latitude, longitude);
}

NSString *MGLocaleTag(NSString *package)
{
    NSString *v = MGSettingGet(MGSettingLocale, package);
    return v.length && ![v isEqualToString:@"device"] ? v : MGDeviceLocaleTag();
}

/* As the core takes a tag (mg_locale_set): letters, digits and hyphens, beginning with a language of two or three letters. */
static BOOL tag_ok(NSString *tag)
{
    NSCharacterSet *bad = [[NSCharacterSet characterSetWithCharactersInString:
        @"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"] invertedSet];
    NSString *lang = [[tag componentsSeparatedByString:@"-"] firstObject];
    NSCharacterSet *letters = [NSCharacterSet letterCharacterSet];
    NSUInteger i;
    if (!tag.length || [tag rangeOfCharacterFromSet:bad].location != NSNotFound || lang.length < 2 || lang.length > 3) return NO;
    for (i = 0; i < lang.length; i++)
        if (![letters characterIsMember:[lang characterAtIndex:i]]) return NO;
    return YES;
}

enum { S_SURFACE, S_LOCALE, S_LOCATION, S_THEME, S_ACCENT, S_STORAGE, S_ABOUT };

@interface MGSettingsViewController () <UIAlertViewDelegate> {
    NSString *_package;
    NSArray *_sections;                /* section numbers (S_*) shown */
}
@end

@implementation MGSettingsViewController

- (instancetype)initForPackage:(NSString *)package label:(NSString *)label
{
    if ((self = [super initWithStyle:UITableViewStyleGrouped])) {
        _package = [package copy];
        self.title = package ? (label ?: package) : @"Settings";
        _sections = package ? @[ @(S_SURFACE), @(S_LOCALE), @(S_LOCATION), @(S_THEME), @(S_ACCENT) ]
                            : @[ @(S_SURFACE), @(S_LOCALE), @(S_LOCATION), @(S_THEME), @(S_ACCENT), @(S_STORAGE), @(S_ABOUT) ];
    }
    return self;
}

- (int)kind:(NSInteger)section { return [_sections[(NSUInteger)section] intValue]; }

/* A choice's rows: @[title, value] -- value nil for "As in Megler", NSNull for a row that is not a value (a link, a check). */
- (NSArray *)rows:(int)kind
{
    NSMutableArray *rows = [NSMutableArray array];
    CGSize screen = [UIScreen mainScreen].bounds.size;
    CGFloat scale = [UIScreen mainScreen].scale;
    if (_package && kind <= S_ACCENT) [rows addObject:@[ @"As in Megler" ]];
    switch (kind) {
    case S_SURFACE:
        [rows addObject:@[ [NSString stringWithFormat:@"The screen's own (%.0f x %.0f)", MAX(screen.width, screen.height) * scale,
                                                      MIN(screen.width, screen.height) * scale], @"0" ]];
        for (NSString *v in @[ @"1600", @"1280", @"960", @"800" ])
            [rows addObject:@[ [v isEqualToString:@"1280"] ? @"1280 (the default)" : v, v ]];
        break;
    case S_LOCALE: {
        NSString *own = MGSettingOwn(MGSettingLocale, _package);
        [rows addObject:@[ [NSString stringWithFormat:@"The device's (%@)", MGDeviceLocaleTag()], @"device" ]];
        [rows addObject:@[ @"English (United States)", @"en-US" ]];
        [rows addObject:@[ own && ![own isEqualToString:@"device"] && ![own isEqualToString:@"en-US"] ? [NSString stringWithFormat:@"Another: %@", own]
                                                                                                     : @"Another…",
                           @"?locale" ]];
        break;
    }
    case S_LOCATION:
        [rows addObject:@[ @"Where the device is", @"phone" ]];
        [rows addObject:@[ [NSString stringWithFormat:@"A place set here: %@", MGSettingGet(MGSettingPlace, _package) ?: @"55.751244,37.618423"], @"set" ]];
        break;
    case S_THEME:
        [rows addObject:@[ @"Light", @"light" ]];
        [rows addObject:@[ @"Dark", @"dark" ]];
        break;
    case S_ACCENT:
        [rows addObject:@[ @"Green (Megler's)", @"FF3DDC84" ]];
        [rows addObject:@[ @"Blue", @"FF0063B1" ]];
        [rows addObject:@[ @"Teal", @"FF00ABA9" ]];
        [rows addObject:@[ @"Purple", @"FF6A00FF" ]];
        [rows addObject:@[ @"Pink", @"FFE671B8" ]];
        [rows addObject:@[ @"Red", @"FFE51400" ]];
        [rows addObject:@[ @"Orange", @"FFF09609" ]];
        break;
    case S_STORAGE:
        for (NSArray *link in MGStorageLinks())
            [rows addObject:@[ [NSString stringWithFormat:@"/sdcard/%@: %@%@", link[0], link[1], [link[2] boolValue] ? @"" : @" (read only)"], [NSNull null] ]];
        [rows addObject:@[ @"Check the folders", @"?check" ]];
        break;
    case S_ABOUT:
        [rows addObject:@[ @"About Megler", @"?about" ]];
        [rows addObject:@[ @"Log", @"?log" ]];
        break;
    }
    return rows;
}

/* The key of a choice's section, and what is chosen now (nil: As in Megler, or Megler's default). */
- (NSString *)keyOf:(int)kind
{
    switch (kind) {
    case S_SURFACE: return MGSettingRenderCap;
    case S_LOCALE: return MGSettingLocale;
    case S_LOCATION: return MGSettingLocation;
    case S_THEME: return MGSettingTheme;
    case S_ACCENT: return MGSettingAccent;
    default: return nil;
    }
}

- (NSString *)chosen:(int)kind
{
    NSString *v;
    static NSString *const defaults[] = { @"1280", @"device", @"phone", @"light", @"FF3DDC84" };
    /* (The sections that are no choice have no key: asked for one, the user defaults ended Megler.) */
    if (kind > S_ACCENT) return nil;
    v = MGSettingOwn([self keyOf:kind], _package);
    if (_package || v) return v;
    return defaults[kind];
}

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tv { return (NSInteger)_sections.count; }
- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)s { return (NSInteger)[self rows:[self kind:s]].count; }

- (NSString *)tableView:(UITableView *)tv titleForHeaderInSection:(NSInteger)s
{
    static NSString *const titles[] = { @"Surface", @"Language and region", @"Location", @"Look", @"Accent colour", @"Android storage", @"Megler" };
    return titles[[self kind:s]];
}

- (NSString *)tableView:(UITableView *)tv titleForFooterInSection:(NSInteger)s
{
    switch ([self kind:s]) {
    case S_SURFACE: return @"The longer side of the picture an app draws, in pixels; the screen shows it stretched. Fewer pixels, more frames a second.";
    case S_LOCATION: return @"A place set here is what apps are told, as if found by satellites: for trying an app somewhere else.";
    case S_ACCENT: return @"An app takes these when it starts.";
    case S_STORAGE: return @"The device's folders in every app's shared storage. iFunBox, iTools and Filza reach /var/mobile/Media/Megler.";
    default: return nil;
    }
}

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    int kind = [self kind:ip.section];
    NSArray *row = [self rows:kind][(NSUInteger)ip.row];
    id value = row.count > 1 ? row[1] : nil;
    NSString *chosen = [self chosen:kind];
    UITableViewCell *cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.textLabel.text = row[0];
    cell.textLabel.font = [UIFont systemFontOfSize:15];
    cell.textLabel.adjustsFontSizeToFitWidth = YES;
    if (kind <= S_ACCENT) {
        BOOL on = value ? [chosen isEqualToString:value] || ([value isEqualToString:@"?locale"] && chosen && ![chosen isEqualToString:@"device"] &&
                                                              ![chosen isEqualToString:@"en-US"])
                        : chosen == nil;
        cell.accessoryType = on ? UITableViewCellAccessoryCheckmark : UITableViewCellAccessoryNone;
        if (kind == S_ACCENT && value) {
            unsigned argb = 0;
            UIView *swatch = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 22, 22)];
            [[NSScanner scannerWithString:value] scanHexInt:&argb];
            swatch.backgroundColor = [UIColor colorWithRed:((argb >> 16) & 255) / 255.0 green:((argb >> 8) & 255) / 255.0 blue:(argb & 255) / 255.0 alpha:1];
            swatch.layer.cornerRadius = 11;
            UIGraphicsBeginImageContextWithOptions(swatch.bounds.size, NO, 0);
            [swatch.layer renderInContext:UIGraphicsGetCurrentContext()];
            cell.imageView.image = UIGraphicsGetImageFromCurrentImageContext();
            UIGraphicsEndImageContext();
        }
    } else if (value == [NSNull null]) {
        cell.selectionStyle = UITableViewCellSelectionStyleNone;
        cell.textLabel.font = [UIFont systemFontOfSize:13];
    } else {
        cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    }
    return cell;
}

- (void)ask:(NSString *)title message:(NSString *)message text:(NSString *)text tag:(NSInteger)tag
{
    UIAlertView *a = [[UIAlertView alloc] initWithTitle:title message:message delegate:self cancelButtonTitle:@"Cancel" otherButtonTitles:@"OK", nil];
    a.alertViewStyle = UIAlertViewStylePlainTextInput;
    [a textFieldAtIndex:0].text = text;
    [a textFieldAtIndex:0].autocapitalizationType = UITextAutocapitalizationTypeNone;
    [a textFieldAtIndex:0].autocorrectionType = UITextAutocorrectionTypeNo;
    a.tag = tag;
    [a show];
}

- (void)tableView:(UITableView *)tv didSelectRowAtIndexPath:(NSIndexPath *)ip
{
    int kind = [self kind:ip.section];
    NSArray *row = [self rows:kind][(NSUInteger)ip.row];
    id value = row.count > 1 ? row[1] : nil;
    [tv deselectRowAtIndexPath:ip animated:YES];
    if (value == [NSNull null]) return;
    if ([value isEqual:@"?locale"]) {
        [self ask:@"Language and region" message:@"A BCP 47 tag, as ru-RU, en-GB or zh-Hant-TW." text:MGSettingGet(MGSettingLocale, _package) tag:1];
        return;
    }
    if ([value isEqual:@"set"]) {
        [self ask:@"A place" message:@"Latitude and longitude in degrees, as 55.751244,37.618423."
             text:MGSettingGet(MGSettingPlace, _package) ?: @"55.751244,37.618423" tag:2];
        return;
    }
    if ([value isEqual:@"?check"] || [value isEqual:@"?about"] || [value isEqual:@"?log"]) {
        MGTextKind page = [value isEqual:@"?check"] ? MGTextStorageCheck : [value isEqual:@"?about"] ? MGTextAbout : MGTextLog;
        [self.navigationController pushViewController:[[MGTextViewController alloc] initWithKind:page] animated:YES];
        return;
    }
    MGSettingSet([self keyOf:kind], _package, value);
    MGLog(@"settings: %@%@ is %@", [self keyOf:kind], _package ? [@" of " stringByAppendingString:_package] : @"", value ?: @"Megler's");
    [tv reloadData];
}

- (void)alertView:(UIAlertView *)a clickedButtonAtIndex:(NSInteger)index
{
    NSString *text = [[a textFieldAtIndex:0].text stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceCharacterSet]];
    double lat, lon;
    if (index == a.cancelButtonIndex) return;
    if (a.tag == 1) {
        if (!tag_ok(text)) {
            [[[UIAlertView alloc] initWithTitle:@"Not a language" message:[NSString stringWithFormat:@"%@ is not a BCP 47 tag.", text] delegate:nil
                              cancelButtonTitle:@"OK" otherButtonTitles:nil] show];
            return;
        }
        MGSettingSet(MGSettingLocale, _package, text);
    } else {
        if (!MGParsePlace(text, &lat, &lon)) {
            [[[UIAlertView alloc] initWithTitle:@"Not a place" message:@"Two numbers: latitude (-90 to 90) and longitude (-180 to 180), with a comma between."
                                       delegate:nil cancelButtonTitle:@"OK" otherButtonTitles:nil] show];
            return;
        }
        MGSettingSet(MGSettingPlace, _package, text);
        MGSettingSet(MGSettingLocation, _package, @"set");
    }
    MGLog(@"settings: %@%@ is %@", a.tag == 1 ? MGSettingLocale : MGSettingPlace, _package ? [@" of " stringByAppendingString:_package] : @"", text);
    [self.tableView reloadData];
}

@end
