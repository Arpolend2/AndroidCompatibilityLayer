#import "MGLibraryViewController.h"

#import "MGAppViewController.h"
#import "MGCore.h"
#import "MGPhoneApps.h"
#import "MGSeparateApps.h"
#import "MGSettings.h"
#import "MGTextViewController.h"

@interface MGLibraryViewController () <UIActionSheetDelegate> {
    NSArray *_paths;
    NSMutableDictionary *_reports;     /* path -> report */
    NSMutableDictionary *_icons;       /* path -> UIImage, or NSNull */
    NSMutableDictionary *_unpacking;   /* a bundle's path -> the part done (NSNumber), or why it could not be unpacked (NSString) */
    dispatch_queue_t _reader, _unpacker;
}
@end

@implementation MGLibraryViewController

- (instancetype)init
{
    if ((self = [super initWithStyle:UITableViewStylePlain])) {
        self.title = @"Megler";
        _reports = [NSMutableDictionary dictionary];
        _icons = [NSMutableDictionary dictionary];
        _unpacking = [NSMutableDictionary dictionary];
        _reader = dispatch_queue_create("megler.reports", DISPATCH_QUEUE_SERIAL);
        _unpacker = dispatch_queue_create("megler.bundles", DISPATCH_QUEUE_SERIAL);
    }
    return self;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    self.tableView.rowHeight = 64;
    self.navigationItem.leftBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"Checks" style:UIBarButtonItemStyleBordered
                                                                            target:self action:@selector(tests)];
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"Settings" style:UIBarButtonItemStyleBordered
                                                                             target:self action:@selector(settings)];
    if ([UIRefreshControl class]) {
        self.refreshControl = [[UIRefreshControl alloc] init];
        [self.refreshControl addTarget:self action:@selector(pulled) forControlEvents:UIControlEventValueChanged];
    }
    [self reload];
}

- (void)viewWillAppear:(BOOL)animated
{
    [super viewWillAppear:animated];
    [self reload];
}

- (void)pulled
{
    [self reload];
    [self.refreshControl endRefreshing];
}

- (void)reload
{
    NSFileManager *fm = [NSFileManager defaultManager];
    NSMutableArray *found = [NSMutableArray array];
    for (NSString *name in [fm contentsOfDirectoryAtPath:MGApkFolder() error:NULL]) {
        NSString *ext = name.pathExtension.lowercaseString, *path = [MGApkFolder() stringByAppendingPathComponent:name];
        if ([ext isEqualToString:@"apk"]) [found addObject:path];
        else if (MGIsBundle(name) && ![name hasPrefix:@"."]) {
            [found addObject:path];
            [self unpack:path];
        }
    }
    [found sortUsingSelector:@selector(localizedCaseInsensitiveCompare:)];
    _paths = found;
    [self.tableView reloadData];
    [self publishSoon];
    for (NSString *path in _paths) {
        if (_reports[path] || MGIsBundle(path)) continue;
        dispatch_async(_reader, ^{
            NSDictionary *report = MGApkReport(path) ?: @{ @"ok": @NO, @"error": @"not readable" };
            UIImage *icon = MGApkIcon(path);
            dispatch_async(dispatch_get_main_queue(), ^{
                self->_reports[path] = report;
                self->_icons[path] = icon ?: (id)[NSNull null];
                [self publishSoon];
                NSUInteger row = [self->_paths indexOfObject:path];
                if (row != NSNotFound)
                    [self.tableView reloadRowsAtIndexPaths:@[ [NSIndexPath indexPathForRow:(NSInteger)row inSection:0] ]
                                          withRowAnimation:UITableViewRowAnimationNone];
            });
        });
    }
}

/* The list of the device's apps for launchers (MGPhoneApps.h), once every APK has been read; a second after the last. */
- (void)publishSoon
{
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(publishApps) object:nil];
    [self performSelector:@selector(publishApps) withObject:nil afterDelay:1];
}

- (void)publishApps
{
    NSMutableDictionary *apps = [NSMutableDictionary dictionary];
    for (NSString *path in _paths) {
        if (MGIsBundle(path)) continue;
        if (!_reports[path]) return;
        apps[path] = _reports[path];
    }
    MGPhoneAppsPublish(apps);
    /* Every app of the library as an app of the device's own (MGSeparateApps.h). */
    MGSeparateSync(apps, ^{ [self.tableView reloadData]; });
}

/* The row of the bundle's path again, from the main thread. */
- (void)showRowOf:(NSString *)path
{
    NSUInteger row = [_paths indexOfObject:path];
    if (row != NSNotFound)
        [self.tableView reloadRowsAtIndexPaths:@[ [NSIndexPath indexPathForRow:(NSInteger)row inSection:0] ] withRowAnimation:UITableViewRowAnimationNone];
}

/*
 * A bundle of split APKs found in the folder: unpacked by the core into X.apk and X.apk.splits, the pair the rest of Megler
 * runs (MGSplitsFolder), and then removed, as the W10M shell keeps only what it unpacked. One at a time, off the main
 * thread; a bundle that could not be unpacked stays, with the reason on its row, until it is removed or replaced.
 */
- (void)unpack:(NSString *)bundle
{
    NSString *apk = [[bundle stringByDeletingPathExtension] stringByAppendingPathExtension:@"apk"];
    __block CFAbsoluteTime shown = 0;
    if (_unpacking[bundle]) return;
    _unpacking[bundle] = @0.0;
    dispatch_async(_unpacker, ^{
        NSDictionary *answer = MGBundleUnpack(bundle, apk, ^(double part) {
            CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
            if (now - shown < 0.25) return;
            shown = now;
            dispatch_async(dispatch_get_main_queue(), ^{
                if (![self->_unpacking[bundle] isKindOfClass:[NSNumber class]]) return;
                self->_unpacking[bundle] = @(part);
                [self showRowOf:bundle];
            });
        });
        BOOL ok = [answer[@"ok"] boolValue];
        NSString *why = [answer[@"error"] isKindOfClass:[NSString class]] ? answer[@"error"] : @"the bundle could not be unpacked";
        if (ok) {
            MGLog(@"library: %@ unpacked: %@ and %u splits kept, %u left out, %u expansion files", bundle.lastPathComponent, apk.lastPathComponent,
                  (unsigned)[answer[@"splits"] count], (unsigned)[answer[@"leftOut"] count], (unsigned)[answer[@"expansions"] count]);
            [[NSFileManager defaultManager] removeItemAtPath:bundle error:NULL];
        } else {
            MGLog(@"library: %@ could not be unpacked: %@", bundle.lastPathComponent, why);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            if (ok) {
                [self->_unpacking removeObjectForKey:bundle];
                [self->_reports removeObjectForKey:apk];
                [self->_icons removeObjectForKey:apk];
            } else {
                self->_unpacking[bundle] = why;
            }
            [self reload];
        });
    });
}

- (void)takeFile:(NSURL *)url
{
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *name = url.lastPathComponent, *to = [MGApkFolder() stringByAppendingPathComponent:name];
    NSError *err = nil;
    if (![name.pathExtension.lowercaseString isEqualToString:@"apk"] && !MGIsBundle(name)) name = [name stringByAppendingPathExtension:@"apk"];
    to = [MGApkFolder() stringByAppendingPathComponent:name];
    [fm removeItemAtPath:to error:NULL];
    if (![fm moveItemAtPath:url.path toPath:to error:&err] && ![fm copyItemAtPath:url.path toPath:to error:&err])
        MGLog(@"library: %@ could not be taken: %@", url.path, err);
    else
        MGLog(@"library: %@ added", name);
    [_reports removeObjectForKey:to];
    [_unpacking removeObjectForKey:to];
    [self reload];
}

- (void)runNamed:(NSString *)name
{
    NSString *path = [MGApkFolder() stringByAppendingPathComponent:name];
    NSDictionary *report = MGApkReport(path);
    MGAppViewController *page;
    if (!report) {
        MGLog(@"autorun: %@ is not there", name);
        return;
    }
    page = [[MGAppViewController alloc] initWithApk:path report:report icon:MGApkIcon(path)];
    [self.navigationController pushViewController:page animated:NO];
    MGLog(@"autorun: %@", name);
    [page play];
}

- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)section { return (NSInteger)_paths.count; }

- (NSString *)tableView:(UITableView *)tv titleForFooterInSection:(NSInteger)section
{
    if (_paths.count) return nil;
    return @"No APKs yet.\n\nPut them in /var/mobile/Media/Megler (iFunBox, iTools or Filza see it), or open an APK in Megler from Safari or Mail. "
            "An app in several APKs (.apks, .xapk) is unpacked there.\n\n"
            "Megler runs apps and games with 32-bit ARM code (armeabi-v7a).";
}

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    UITableViewCell *cell = [tv dequeueReusableCellWithIdentifier:@"apk"];
    NSString *path = _paths[(NSUInteger)ip.row];
    NSDictionary *r = _reports[path];
    id icon = _icons[path];
    if (!cell) {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleSubtitle reuseIdentifier:@"apk"];
        cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
    }
    cell.textLabel.text = [r[@"label"] isKindOfClass:[NSString class]] ? r[@"label"] : path.lastPathComponent;
    if (MGIsBundle(path)) {
        id state = _unpacking[path];
        cell.detailTextLabel.text = [state isKindOfClass:[NSString class]]
                                        ? [NSString stringWithFormat:@"Cannot be unpacked: %@", state]
                                        : [NSString stringWithFormat:@"Unpacking… %d%%", (int)lround([state doubleValue] * 100)];
        cell.imageView.image = nil;
        return cell;
    }
    if (!r) cell.detailTextLabel.text = @"Reading…";
    else if (![r[@"ok"] boolValue]) cell.detailTextLabel.text = [NSString stringWithFormat:@"Cannot be read: %@", r[@"error"] ?: @"?"];
    else if (![r[@"runnable"] boolValue]) cell.detailTextLabel.text = [NSString stringWithFormat:@"Cannot run: %@", r[@"reason"] ?: @"?"];
    else if (![r[@"supported"] boolValue]) cell.detailTextLabel.text = [NSString stringWithFormat:@"%@ — not supported yet", r[@"engine"] ?: @"?"];
    else cell.detailTextLabel.text = [NSString stringWithFormat:@"%@ %@ · %@%@", r[@"package"] ?: @"", r[@"versionName"] ?: @"", r[@"engine"] ?: @"",
                                                                MGSeparateInstalled(r[@"package"]) ? @" · on the home screen" : @""];
    cell.imageView.image = [icon isKindOfClass:[UIImage class]] ? icon : nil;
    return cell;
}

- (void)tableView:(UITableView *)tv didSelectRowAtIndexPath:(NSIndexPath *)ip
{
    NSString *path = _paths[(NSUInteger)ip.row];
    id icon = _icons[path];
    [tv deselectRowAtIndexPath:ip animated:YES];
    if (MGIsBundle(path)) return;
    [self.navigationController pushViewController:[[MGAppViewController alloc] initWithApk:path report:_reports[path]
                                                                                      icon:[icon isKindOfClass:[UIImage class]] ? icon : nil]
                                         animated:YES];
}

- (BOOL)tableView:(UITableView *)tv canEditRowAtIndexPath:(NSIndexPath *)ip { return YES; }

- (void)tableView:(UITableView *)tv commitEditingStyle:(UITableViewCellEditingStyle)style forRowAtIndexPath:(NSIndexPath *)ip
{
    NSString *path = _paths[(NSUInteger)ip.row];
    if (style != UITableViewCellEditingStyleDelete) return;
    /* A bundle being unpacked is the unpacking's until it is done. */
    if (MGIsBundle(path) && [_unpacking[path] isKindOfClass:[NSNumber class]]) return;
    [[NSFileManager defaultManager] removeItemAtPath:path error:NULL];
    [[NSFileManager defaultManager] removeItemAtPath:[path stringByAppendingPathExtension:@"splits"] error:NULL];
    [_reports removeObjectForKey:path];
    [_unpacking removeObjectForKey:path];
    [self reload];
}

/* The W10M shell's Device screen: the core's checks, each on a page of its own as it runs. */
- (void)tests
{
    UIActionSheet *sheet = [[UIActionSheet alloc] initWithTitle:@"What Megler checks on this device" delegate:self cancelButtonTitle:@"Cancel"
                                         destructiveButtonTitle:nil
                                              otherButtonTitles:@"Device facts", @"Shared folders", @"Network", @"Self-test", nil];
    [sheet showFromBarButtonItem:self.navigationItem.leftBarButtonItem animated:YES];
}

/* Megler's window as it is drawn now, UIKit's layers (not OpenGL's), for a run nobody watches. */
- (void)shootWindow:(NSString *)name
{
    UIWindow *w = [UIApplication sharedApplication].keyWindow;
    NSString *dir = [MGDataFolder() stringByAppendingPathComponent:@"shots"];
    UIImage *img;
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:NULL];
    UIGraphicsBeginImageContextWithOptions(w.bounds.size, YES, 0);
    [w.layer renderInContext:UIGraphicsGetCurrentContext()];
    img = UIGraphicsGetImageFromCurrentImageContext();
    UIGraphicsEndImageContext();
    name = [name stringByReplacingOccurrencesOfString:@"/" withString:@"_"];
    MGLog(@"shots: ui-%@.png %@", name,
          [UIImagePNGRepresentation(img) writeToFile:[dir stringByAppendingPathComponent:[NSString stringWithFormat:@"ui-%@.png", name]] atomically:YES]
              ? @"written" : @"FAILED");
}

- (void)checkNamed:(NSString *)name
{
    NSUInteger i = [@[ @"probe", @"storage", @"net", @"selftest" ] indexOfObject:name];
    static const MGTextKind kinds[] = { MGTextProbe, MGTextStorageCheck, MGTextNetCheck, MGTextSelfTest };
    if ([name isEqualToString:@"settings"]) {
        MGSettingsViewController *page = [[MGSettingsViewController alloc] initForPackage:nil label:nil];
        [self.navigationController pushViewController:page animated:NO];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            UITableView *tv = page.tableView;
            NSInteger last = tv.numberOfSections - 1;
            [self shootWindow:@"settings"];
            /* Its end too: every cell made once. */
            [tv scrollToRowAtIndexPath:[NSIndexPath indexPathForRow:[tv numberOfRowsInSection:last] - 1 inSection:last]
                      atScrollPosition:UITableViewScrollPositionBottom animated:NO];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [self shootWindow:@"settings-end"]; });
        });
        return;
    }
    if ([name hasPrefix:@"app:"]) {
        NSString *path = [MGApkFolder() stringByAppendingPathComponent:[name substringFromIndex:4]];
        NSDictionary *report = MGApkReport(path);
        MGAppViewController *page = [[MGAppViewController alloc] initWithApk:path report:report icon:MGApkIcon(path)];
        [self.navigationController pushViewController:page animated:NO];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
            [self shootWindow:@"app"];
            if (report[@"package"])
                [self.navigationController pushViewController:[[MGSettingsViewController alloc] initForPackage:report[@"package"] label:page.title]
                                                     animated:NO];
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{ [self shootWindow:@"app-settings"]; });
        });
        return;
    }
    if (i == NSNotFound) {
        MGLog(@"autocheck: no check named %@", name);
        return;
    }
    MGLog(@"autocheck: %@", name);
    [self.navigationController pushViewController:[[MGTextViewController alloc] initWithKind:kinds[i]] animated:NO];
}

- (void)actionSheet:(UIActionSheet *)sheet clickedButtonAtIndex:(NSInteger)index
{
    static const MGTextKind kinds[] = { MGTextProbe, MGTextStorageCheck, MGTextNetCheck, MGTextSelfTest };
    NSInteger i = index - sheet.firstOtherButtonIndex;
    if (index == sheet.cancelButtonIndex || i < 0 || i >= 4) return;
    [self.navigationController pushViewController:[[MGTextViewController alloc] initWithKind:kinds[i]] animated:YES];
}

- (void)settings
{
    [self.navigationController pushViewController:[[MGSettingsViewController alloc] initForPackage:nil label:nil] animated:YES];
}

@end
