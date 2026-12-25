#import "MGAppViewController.h"

#import "MGCore.h"
#import "MGPlayerViewController.h"
#import "MGSeparateApps.h"
#import "MGSettings.h"

/*
 * Sections: Play; what the APK is; what to do with it (the W10M app page's: the app on the home screen, its own settings,
 * Clear data, Remove); the report's notes.
 */
enum { S_PLAY, S_FACTS, S_ACTIONS, S_NOTES };
enum { A_HOME, A_SETTINGS, A_CLEAR, A_REMOVE };

@interface MGAppViewController () <UIAlertViewDelegate> {
    BOOL _busy;                        /* the app of its own is being made or taken away */
    NSString *_apk;
    NSDictionary *_report;
    UIImage *_icon;
    NSArray *_rows;                    /* @[title, value] */
    NSArray *_notes;
}
@end

@implementation MGAppViewController

- (instancetype)initWithApk:(NSString *)path report:(NSDictionary *)report icon:(UIImage *)icon
{
    if ((self = [super initWithStyle:UITableViewStyleGrouped])) {
        _apk = [path copy];
        _report = report ?: MGApkReport(path) ?: @{};
        _icon = icon;
        self.title = [_report[@"label"] isKindOfClass:[NSString class]] ? _report[@"label"] : path.lastPathComponent;
    }
    return self;
}

- (BOOL)canRun { return [_report[@"runnable"] boolValue] && [_report[@"supported"] boolValue] && MGCoreReady(); }

- (NSString *)verdict
{
    if (![_report[@"ok"] boolValue]) return [NSString stringWithFormat:@"The file cannot be read: %@", _report[@"error"] ?: @"?"];
    if (![_report[@"runnable"] boolValue]) return _report[@"reason"] ?: @"It cannot run here.";
    if (![_report[@"supported"] boolValue])
        return [NSString stringWithFormat:@"Made with %@, which Megler has no driver for yet.", _report[@"engine"] ?: @"an engine"];
    if (!MGCoreReady()) return @"This device gives Megler no executable memory: Android code cannot run (is it jailbroken?).";
    return @"It can run.";
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    NSMutableArray *rows = [NSMutableArray array];
    void (^add)(NSString *, id) = ^(NSString *title, id value) {
        if (value && value != [NSNull null]) [rows addObject:@[ title, [value description] ]];
    };
    add(@"Package", _report[@"package"]);
    add(@"Version", _report[@"versionName"] ? [NSString stringWithFormat:@"%@ (%@)", _report[@"versionName"], _report[@"versionCode"] ?: @"?"] : nil);
    add(@"Engine", _report[@"engine"]);
    add(@"Code", _report[@"abi"] ?: [_report[@"abis"] componentsJoinedByString:@", "]);
    add(@"Orientation", _report[@"orientation"]);
    add(@"Android", _report[@"minSdk"] ? [NSString stringWithFormat:@"API %@ and later", _report[@"minSdk"]] : nil);
    add(@"File", _apk.lastPathComponent);
    _rows = rows;
    _notes = [_report[@"notes"] isKindOfClass:[NSArray class]] ? _report[@"notes"] : @[];
    {
        UIView *head = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 320, 110)];
        UIImageView *iv = [[UIImageView alloc] initWithFrame:CGRectMake(20, 16, 76, 76)];
        UILabel *name = [[UILabel alloc] initWithFrame:CGRectMake(110, 24, 190, 60)];
        iv.image = _icon;
        iv.layer.cornerRadius = 12;
        iv.layer.masksToBounds = YES;
        name.text = self.title;
        name.numberOfLines = 2;
        name.font = [UIFont boldSystemFontOfSize:20];
        name.backgroundColor = [UIColor clearColor];
        name.autoresizingMask = UIViewAutoresizingFlexibleWidth;
        head.autoresizingMask = UIViewAutoresizingFlexibleWidth;
        [head addSubview:iv];
        [head addSubview:name];
        self.tableView.tableHeaderView = head;
    }
}

- (NSString *)package { return [_report[@"package"] isKindOfClass:[NSString class]] ? _report[@"package"] : nil; }

- (NSInteger)numberOfSectionsInTableView:(UITableView *)tv { return _notes.count ? 4 : 3; }

- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)section
{
    if (section == S_PLAY) return 1;
    if (section == S_FACTS) return (NSInteger)_rows.count;
    if (section == S_ACTIONS) return [self package] ? 4 : 1;
    return (NSInteger)_notes.count;
}

- (NSString *)tableView:(UITableView *)tv titleForFooterInSection:(NSInteger)section
{
    if (section == S_PLAY) return [self verdict];
    if (section == S_ACTIONS && [self package]) return @"Clear data removes what the app keeps, as Android's Clear storage does, when it next starts.";
    return nil;
}

- (NSString *)tableView:(UITableView *)tv titleForHeaderInSection:(NSInteger)section { return section == S_NOTES ? @"Notes" : nil; }

/* The row of the actions section: without a package (an APK that could not be read) only Remove. */
- (int)action:(NSInteger)row { return [self package] ? (int)row : A_REMOVE; }

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    UITableViewCell *cell;
    if (ip.section == 0) {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
        cell.textLabel.text = MGSeparateInstalled([self package]) ? @"Open" : @"Play";
        cell.textLabel.textAlignment = NSTextAlignmentCenter;
        cell.textLabel.textColor = [self canRun] ? [UIColor colorWithRed:0.1 green:0.5 blue:0.2 alpha:1] : [UIColor grayColor];
        cell.selectionStyle = [self canRun] ? UITableViewCellSelectionStyleBlue : UITableViewCellSelectionStyleNone;
        return cell;
    }
    if (ip.section == S_ACTIONS) {
        static NSString *const titles[] = { @"Add to Home Screen", @"Settings", @"Clear data", @"Remove" };
        int a = [self action:ip.row];
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
        cell.textLabel.text = a == A_HOME && MGSeparateInstalled([self package]) ? @"Remove from Home Screen" : titles[a];
        if (a == A_HOME && _busy) cell.textLabel.text = @"…";
        if (a == A_SETTINGS) cell.accessoryType = UITableViewCellAccessoryDisclosureIndicator;
        else if (a == A_HOME) cell.textLabel.textColor = [self canRun] ? cell.textLabel.textColor : [UIColor grayColor];
        else cell.textLabel.textColor = [UIColor colorWithRed:0.75 green:0.1 blue:0.1 alpha:1];
        return cell;
    }
    if (ip.section == S_FACTS) {
        cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleValue1 reuseIdentifier:nil];
        cell.textLabel.text = _rows[(NSUInteger)ip.row][0];
        cell.detailTextLabel.text = _rows[(NSUInteger)ip.row][1];
        cell.selectionStyle = UITableViewCellSelectionStyleNone;
        return cell;
    }
    cell = [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:nil];
    cell.textLabel.text = [_notes[(NSUInteger)ip.row] description];
    cell.textLabel.numberOfLines = 0;
    cell.textLabel.font = [UIFont systemFontOfSize:13];
    cell.selectionStyle = UITableViewCellSelectionStyleNone;
    return cell;
}

- (CGFloat)tableView:(UITableView *)tv heightForRowAtIndexPath:(NSIndexPath *)ip
{
    if (ip.section == S_NOTES) {
        NSString *s = [_notes[(NSUInteger)ip.row] description];
        CGSize size = [s sizeWithFont:[UIFont systemFontOfSize:13] constrainedToSize:CGSizeMake(tv.bounds.size.width - 60, 1000)
                        lineBreakMode:NSLineBreakByWordWrapping];
        return size.height + 20;
    }
    return 44;
}

- (void)tableView:(UITableView *)tv didSelectRowAtIndexPath:(NSIndexPath *)ip
{
    [tv deselectRowAtIndexPath:ip animated:YES];
    if (ip.section == S_ACTIONS) {
        int a = [self action:ip.row];
        UIAlertView *ask;
        if (a == A_SETTINGS) {
            [self.navigationController pushViewController:[[MGSettingsViewController alloc] initForPackage:[self package] label:self.title] animated:YES];
            return;
        }
        if (a == A_HOME) {
            [self addToHomeScreen];
            return;
        }
        ask = [[UIAlertView alloc] initWithTitle:a == A_CLEAR ? @"Clear the app's data?" : @"Remove the app?"
                                         message:a == A_CLEAR ? @"Its settings, accounts, saved games and other files go when it next starts."
                                                              : @"Its APK goes from Megler's library. What the app keeps stays, for when it is added again."
                                        delegate:self
                               cancelButtonTitle:@"Cancel"
                               otherButtonTitles:a == A_CLEAR ? @"Clear" : @"Remove", nil];
        ask.tag = a;
        [ask show];
        return;
    }
    if (ip.section != S_PLAY) return;
    [self play];
}

/* The app on the home screen as an app of its own (MGSeparateApps.h), or taken off it: the user's choice is kept. */
- (void)addToHomeScreen
{
    NSString *package = [self package];
    BOOL wanted = !MGSeparateInstalled(package);
    if (_busy || (wanted && ![self canRun])) return;
    MGSeparateSetWanted(package, wanted);
    _busy = YES;
    [self.tableView reloadData];
    MGSeparateSyncOne(_apk, _report, ^{
        self->_busy = NO;
        [self.tableView reloadData];
        if (wanted && !MGSeparateInstalled(package))
            [[[UIAlertView alloc] initWithTitle:@"Not added" message:@"Megler could not make the app: its log says why." delegate:nil
                              cancelButtonTitle:@"OK" otherButtonTitles:nil] show];
    });
}

- (void)alertView:(UIAlertView *)a clickedButtonAtIndex:(NSInteger)index
{
    if (index == a.cancelButtonIndex) return;
    if (a.tag == A_CLEAR) {
        BOOL asked = (BOOL)(MGCALL1(megler_ask_clear_data, [[self package] UTF8String]) & 1);
        MGLog(@"app: %@'s data %@", [self package], asked ? @"is cleared when it next starts" : @"could not be asked cleared");
        [[[UIAlertView alloc] initWithTitle:asked ? @"Cleared when it starts" : @"Not cleared"
                                    message:asked ? @"The app starts afresh next time." : @"Megler could not write the ask."
                                   delegate:nil cancelButtonTitle:@"OK" otherButtonTitles:nil] show];
    } else if (a.tag == A_REMOVE) {
        [[NSFileManager defaultManager] removeItemAtPath:_apk error:NULL];
        [[NSFileManager defaultManager] removeItemAtPath:[_apk stringByAppendingPathExtension:@"splits"] error:NULL];
        MGLog(@"app: %@ removed from the library", _apk.lastPathComponent);
        /* Its app of its own goes with it. */
        if (_report) MGSeparateSyncOne(_apk, _report, nil);
        [self.navigationController popViewControllerAnimated:YES];
    }
}

- (void)play
{
    if (![self canRun]) {
        MGLog(@"play: %@ cannot run: %@", _apk.lastPathComponent, [self verdict]);
        return;
    }
    /* An app of its own is opened as the device opens it, beside Megler; Megler runs one itself only when it has none. */
    if (MGSeparateInstalled([self package])) {
        MGSeparateOpen([self package], nil);
        return;
    }
    [self presentViewController:[[MGPlayerViewController alloc] initWithApk:_apk report:_report] animated:YES completion:nil];
}

@end
