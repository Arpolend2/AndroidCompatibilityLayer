#import "MGTextViewController.h"

#import "MGCore.h"
#import "MGStorage.h"

@interface MGTextViewController () {
    MGTextKind _kind;
    UITextView *_text;
    NSMutableString *_lines;
    BOOL _running;
}
- (void)append:(NSString *)line;
@end

static NSString *page_title(MGTextKind kind)
{
    return kind == MGTextSelfTest ? @"self-test" : kind == MGTextProbe ? @"probe" : kind == MGTextStorageCheck ? @"storage" : @"net";
}

/* A line from the core's test, on its thread: handed to the page on the main thread, and to the log. */
static void line_out(const char *line, void *user)
{
    NSString *s = [NSString stringWithUTF8String:line] ?: @"?";
    MGTextViewController *page = (__bridge MGTextViewController *)user;
    MGLog(@"checks: %@", s);
    dispatch_async(dispatch_get_main_queue(), ^{ [page append:s]; });
}

@implementation MGTextViewController

- (instancetype)initWithKind:(MGTextKind)kind
{
    if ((self = [super initWithNibName:nil bundle:nil])) {
        _kind = kind;
        _lines = [NSMutableString string];
        self.title = kind == MGTextSelfTest ? @"Self-test" : kind == MGTextProbe ? @"Device checks" : kind == MGTextLog ? @"Log"
                     : kind == MGTextStorageCheck ? @"Shared folders" : kind == MGTextNetCheck ? @"Network" : @"About";
    }
    return self;
}

- (void)loadView
{
    _text = [[UITextView alloc] initWithFrame:[UIScreen mainScreen].applicationFrame];
    _text.editable = NO;
    _text.font = _kind == MGTextAbout ? [UIFont systemFontOfSize:15] : [UIFont fontWithName:@"Courier" size:11];
    _text.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    _text.dataDetectorTypes = UIDataDetectorTypeLink;
    self.view = _text;
}

- (void)viewDidLoad
{
    [super viewDidLoad];
    if (_kind == MGTextAbout) {
        _text.text = [NSString stringWithFormat:
            @"Megler for iOS\n\n"
             "Runs Android apps and games -- their own 32-bit ARM code (armeabi-v7a) -- on an iPhone, iPad or iPod touch with iOS 6 "
             "or later and a jailbreak. It is a translation layer, not an emulator: the app's code runs on the device's processor, and "
             "Megler stands in for Android around it -- the dynamic linker, the C library, the NDK, the Java side, OpenGL ES and sound.\n\n"
             "Megler %s\n"
             "Device: %@ %@\n"
             "Log: %@\n\n"
             "Developer\n"
             "Developed by Computershik: development, building and debugging on the device.\n"
             "Profile on 4pda: https://4pda.to/forum/index.php?showuser=4458524\n"
             "Telegram channel @cmplog: https://t.me/cmplog\n"
             "Donate (within the CIS for now): https://pay.cloudtips.ru/p/83821e32\n",
            (const char *)(uintptr_t)MGCALL0(megler_version), [UIDevice currentDevice].model, [UIDevice currentDevice].systemVersion, MGLogPath()];
        self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"Log" style:UIBarButtonItemStyleBordered
                                                                                 target:self action:@selector(showLog)];
        return;
    }
    if (_kind == MGTextLog) {
        _text.text = [NSString stringWithContentsOfFile:MGLogPath() encoding:NSUTF8StringEncoding error:NULL] ?: @"(no log yet)";
        return;
    }
}

- (void)viewDidAppear:(BOOL)animated
{
    [super viewDidAppear:animated];
    if (_kind != MGTextAbout && _kind != MGTextLog && !_running) {
        MGTextKind kind = _kind;
        void *me = (__bridge_retained void *)self;
        _running = YES;
        [UIApplication sharedApplication].idleTimerDisabled = YES;
        [self append:kind == MGTextSelfTest ? @"The core's own tests, in this process. It takes a few seconds; no app can be run after them "
                                               "until Megler is opened again."
                     : kind == MGTextProbe ? @"Facts about this device."
                     : kind == MGTextStorageCheck ? @"The device's folders in an app's storage, gone through as an app goes through them: in "
                                                     "each, a folder megler-storage-check made, a file written, read, renamed and removed, "
                                                     "the folder removed. Nothing else is touched."
                                                  : @"The network as an app uses it: names, a web page, a server and UDP of its own on this "
                                                     "device. Up to half a minute when the network does not answer."];
        dispatch_async(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_DEFAULT, 0), ^{
            int failed = 0, checks = 0, refused = 0;
            NSString *done;
            if (kind == MGTextSelfTest) {
                failed = (int)MGCALL2(megler_selftest, line_out, me);
                done = [NSString stringWithFormat:@"-- done: %d failed", failed];
            } else if (kind == MGTextProbe) {
                MGCALL2(megler_probe, line_out, me);
                done = @"-- done";
            } else if (kind == MGTextStorageCheck) {
                megler_storage_host storage = MGStorageHost();
                failed = (int)MGCALL4(megler_storage_check, &storage, line_out, me, &checks);
                done = [NSString stringWithFormat:@"-- done: %d checks, %d failed", checks, failed];
            } else {
                failed = (int)MGCALL4(megler_net_check, line_out, me, &checks, &refused);
                done = [NSString stringWithFormat:@"-- done: %d checks, %d failed%@", checks, failed,
                                                  refused ? [NSString stringWithFormat:@" (%d refused by the device)", refused] : @""];
            }
            MGLog(@"checks: %@ %@", page_title(kind), done);
            dispatch_async(dispatch_get_main_queue(), ^{
                MGTextViewController *page = (__bridge_transfer MGTextViewController *)me;
                [page append:done];
                [UIApplication sharedApplication].idleTimerDisabled = NO;
            });
        });
    }
}

- (void)append:(NSString *)line
{
    [_lines appendString:line];
    [_lines appendString:@"\n"];
    _text.text = _lines;
    [_text scrollRangeToVisible:NSMakeRange(_lines.length ? _lines.length - 1 : 0, 0)];
}

- (void)showLog { [self.navigationController pushViewController:[[MGTextViewController alloc] initWithKind:MGTextLog] animated:YES]; }

@end
