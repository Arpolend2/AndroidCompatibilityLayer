#import "MGPicker.h"

#import <MobileCoreServices/MobileCoreServices.h>
#import <UIKit/UIKit.h>

#import "MGCore.h"
#import "MGStorage.h"
#import "MGSystem.h"

/* The request as the picker keeps it (the core's strings are the call's alone). */
@interface MGPickJob : NSObject
@property (nonatomic) unsigned ident;
@property (nonatomic) int kind, max, duration, quality, start;
@property (nonatomic) BOOL multiple;
@property (nonatomic, copy) NSArray *types;
@property (nonatomic, copy) NSString *folder, *initial;
@end
@implementation MGPickJob
@end

static MGPickJob *g_job;               /* the picker up now, nil when none */
static UIPopoverController *g_popover;
static id g_delegate;                  /* the picker's delegate, kept while it is up */
@class MGPickBrowser;
static __weak MGPickBrowser *g_browser; /* the browser up now, for the script of a run nobody touches (MGPickerScript) */
static __weak UIImagePickerController *g_camera; /* the camera up now, likewise */

/* The answer, once: the job's folder holds the files named. On the main thread. */
static void answer(int status, NSArray *names)
{
    MGPickJob *job = g_job;
    const char **c = NULL;
    NSUInteger i;
    if (!job) return;
    g_job = nil;
    g_delegate = nil;
    if (names.count) {
        c = (const char **)calloc(names.count, sizeof(*c));
        for (i = 0; i < names.count; i++) c[i] = [names[i] UTF8String];
    }
    MGLog(@"picker: request %u answered %@%@", job.ident, status == MEGLER_PICK_OK ? @"with " : status == MEGLER_PICK_CANCELED ? @"backed out" : @"failed",
          status == MEGLER_PICK_OK ? [names componentsJoinedByString:@", "] : @"");
    MGCALL4(megler_pick_done, job.ident, status, (int)names.count, c);
    free(c);
}

/* A name not yet taken in the folder: "photo.jpg", then "photo (2).jpg"... */
static NSString *unique_name(NSString *folder, NSString *name)
{
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *base = name.stringByDeletingPathExtension, *ext = name.pathExtension, *n = name;
    int i;
    for (i = 2; [fm fileExistsAtPath:[folder stringByAppendingPathComponent:n]]; i++)
        n = ext.length ? [NSString stringWithFormat:@"%@ (%d).%@", base, i, ext] : [NSString stringWithFormat:@"%@ (%d)", base, i];
    return n;
}

static NSString *stamp_name(NSString *prefix, NSString *ext)
{
    NSDateFormatter *f = [[NSDateFormatter alloc] init];
    f.dateFormat = @"yyyyMMdd_HHmmss";
    return [NSString stringWithFormat:@"%@_%@.%@", prefix, [f stringFromDate:[NSDate date]], ext];
}

/* Whether a file of this name is of one of the types the app takes: any at all, every picture, a PDF... */
static BOOL type_taken(NSArray *types, NSString *name)
{
    NSString *mime = nil;
    CFStringRef uti;
    if (!types.count) return YES;
    uti = UTTypeCreatePreferredIdentifierForTag(kUTTagClassFilenameExtension, (__bridge CFStringRef)name.pathExtension.lowercaseString, NULL);
    if (uti) {
        mime = (__bridge_transfer NSString *)UTTypeCopyPreferredTagWithClass(uti, kUTTagClassMIMEType);
        CFRelease(uti);
    }
    for (NSString *t in types) {
        if ([t isEqualToString:@"*/*"] || [t isEqualToString:@"*"]) return YES;
        if (!mime) continue;
        if ([t hasSuffix:@"/*"] ? [mime hasPrefix:[t substringToIndex:t.length - 1]] : [mime isEqualToString:t]) return YES;
    }
    return NO;
}

/* Whether every type the app takes is a picture's or a film's: then the photo library is the picker. */
static BOOL media_only(NSArray *types, BOOL *images, BOOL *videos)
{
    *images = *videos = NO;
    if (!types.count) return NO;
    for (NSString *t in types) {
        if ([t hasPrefix:@"image/"]) *images = YES;
        else if ([t hasPrefix:@"video/"]) *videos = YES;
        else return NO;
    }
    return YES;
}

static void present(UIViewController *vc, BOOL popover)
{
    UIViewController *over = MGSystemPlayer();
    if (!over) {
        answer(MEGLER_PICK_FAILED, nil);
        return;
    }
    if (popover && [UIDevice currentDevice].userInterfaceIdiom == UIUserInterfaceIdiomPad) {
        /* (On an iPad the photo library must be in a popover, or UIKit ends the app.) */
        g_popover = [[UIPopoverController alloc] initWithContentViewController:vc];
        g_popover.delegate = g_delegate;
        [g_popover presentPopoverFromRect:CGRectMake(CGRectGetMidX(over.view.bounds), CGRectGetMidY(over.view.bounds), 1, 1) inView:over.view
                 permittedArrowDirections:0
                                 animated:YES];
    } else {
        if ([UIDevice currentDevice].userInterfaceIdiom == UIUserInterfaceIdiomPad) vc.modalPresentationStyle = UIModalPresentationFormSheet;
        [over presentViewController:vc animated:YES completion:nil];
    }
}

static void dismiss(UIViewController *vc)
{
    if (g_popover) {
        [g_popover dismissPopoverAnimated:YES];
        g_popover = nil;
    } else {
        [vc dismissViewControllerAnimated:YES completion:nil];
    }
}

/* -------------------------------------------------------- camera, library */

@interface MGPickMedia : NSObject <UIImagePickerControllerDelegate, UINavigationControllerDelegate, UIPopoverControllerDelegate>
@end

@implementation MGPickMedia
- (void)imagePickerController:(UIImagePickerController *)picker didFinishPickingMediaWithInfo:(NSDictionary *)info
{
    MGPickJob *job = g_job;
    NSString *type = info[UIImagePickerControllerMediaType], *name = nil;
    NSURL *film = info[UIImagePickerControllerMediaURL];
    UIImage *image = info[UIImagePickerControllerOriginalImage];
    NSError *err = nil;
    dismiss(picker);
    if (!job) return;
    if ([type isEqualToString:(__bridge NSString *)kUTTypeMovie] && film) {
        name = unique_name(job.folder, stamp_name(@"VID", film.pathExtension.length ? film.pathExtension : @"mov"));
        if (![[NSFileManager defaultManager] copyItemAtPath:film.path toPath:[job.folder stringByAppendingPathComponent:name] error:&err]) {
            MGLog(@"picker: the film could not be copied for the app: %@", err);
            name = nil;
        }
    } else if (image) {
        /* Upright as the camera held it: JPEG keeps no orientation the app would read, so the pixels are turned. */
        UIGraphicsBeginImageContextWithOptions(image.size, YES, 1);
        [image drawInRect:CGRectMake(0, 0, image.size.width, image.size.height)];
        image = UIGraphicsGetImageFromCurrentImageContext();
        UIGraphicsEndImageContext();
        name = unique_name(job.folder, stamp_name(@"IMG", @"jpg"));
        if (![UIImageJPEGRepresentation(image, 0.9) writeToFile:[job.folder stringByAppendingPathComponent:name] atomically:YES]) name = nil;
    }
    answer(name ? MEGLER_PICK_OK : MEGLER_PICK_FAILED, name ? @[ name ] : nil);
}

- (void)imagePickerControllerDidCancel:(UIImagePickerController *)picker
{
    dismiss(picker);
    answer(MEGLER_PICK_CANCELED, nil);
}

- (void)popoverControllerDidDismissPopover:(UIPopoverController *)p
{
    g_popover = nil;
    answer(MEGLER_PICK_CANCELED, nil);
}
@end

static void pick_media(MGPickJob *job, BOOL camera, BOOL images, BOOL videos)
{
    UIImagePickerController *p = [[UIImagePickerController alloc] init];
    NSMutableArray *media = [NSMutableArray array];
    UIImagePickerControllerSourceType source =
        camera && [UIImagePickerController isSourceTypeAvailable:UIImagePickerControllerSourceTypeCamera] ? UIImagePickerControllerSourceTypeCamera
                                                                                                           : UIImagePickerControllerSourceTypePhotoLibrary;
    if (images) [media addObject:(__bridge NSString *)kUTTypeImage];
    if (videos) [media addObject:(__bridge NSString *)kUTTypeMovie];
    p.sourceType = source;
    p.mediaTypes = media;
    if (source == UIImagePickerControllerSourceTypeCamera) g_camera = p;
    if (videos && job.duration > 0) p.videoMaximumDuration = job.duration;
    if (videos && job.quality >= 0) p.videoQuality = job.quality ? UIImagePickerControllerQualityTypeHigh : UIImagePickerControllerQualityTypeLow;
    g_delegate = [[MGPickMedia alloc] init];
    p.delegate = g_delegate;
    MGLog(@"picker: request %u: %@ of %@", job.ident, source == UIImagePickerControllerSourceTypeCamera ? @"the camera" : @"the photo library",
          images && videos ? @"a photo or a film" : images ? @"a photo" : @"a film");
    present(p, source == UIImagePickerControllerSourceTypePhotoLibrary);
}

/* ------------------------------------------------------------ the browser */

/*
 * A folder of the app's shared storage: `path` its path under /sdcard ("" for /sdcard itself), `real` the device's folder
 * it is (the layer's own under the data folder, or a linked folder of the device's).
 */
@interface MGPickBrowser : UITableViewController
- (instancetype)initWithPath:(NSString *)path real:(NSString *)real chosen:(NSMutableArray *)chosen;
- (void)scriptChoose:(NSString *)real;
- (void)cancel;
@end

@implementation MGPickBrowser {
    NSString *_path, *_real;
    NSArray *_names;            /* @[name, real path, is folder] */
    NSMutableArray *_chosen;    /* real paths, every level's */
}

/* /sdcard: the layer's own folder, with the device's folders linked in by name over it. */
static NSArray *root_entries(void)
{
    NSMutableDictionary *by = [NSMutableDictionary dictionary];
    NSString *own = [MGDataFolder() stringByAppendingPathComponent:@"sdcard"];
    for (NSString *n in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:own error:NULL]) {
        BOOL dir = NO;
        if ([n hasPrefix:@"."]) continue;
        [[NSFileManager defaultManager] fileExistsAtPath:[own stringByAppendingPathComponent:n] isDirectory:&dir];
        by[n] = @[ n, [own stringByAppendingPathComponent:n], @(dir) ];
    }
    for (NSArray *link in MGStorageLinks()) by[link[0]] = @[ link[0], link[1], @YES ];
    return [by.allValues sortedArrayUsingComparator:^NSComparisonResult(NSArray *a, NSArray *b) { return [a[0] localizedCaseInsensitiveCompare:b[0]]; }];
}

- (instancetype)initWithPath:(NSString *)path real:(NSString *)real chosen:(NSMutableArray *)chosen
{
    if ((self = [super initWithStyle:UITableViewStylePlain])) {
        _path = [path copy];
        _real = [real copy];
        _chosen = chosen;
        self.title = path.length ? path.lastPathComponent : @"Storage";
    }
    return self;
}

- (void)viewDidLoad
{
    NSMutableArray *names = [NSMutableArray array];
    MGPickJob *job = g_job;
    [super viewDidLoad];
    if (!_real) {
        for (NSArray *e in root_entries())
            if ([e[2] boolValue] || (job.kind != MEGLER_PICK_FOLDER && type_taken(job.types, e[0]))) [names addObject:e];
    } else {
        for (NSString *n in [[[NSFileManager defaultManager] contentsOfDirectoryAtPath:_real error:NULL] sortedArrayUsingSelector:@selector(localizedCaseInsensitiveCompare:)]) {
            BOOL dir = NO;
            NSString *p = [_real stringByAppendingPathComponent:n];
            if ([n hasPrefix:@"."]) continue;
            [[NSFileManager defaultManager] fileExistsAtPath:p isDirectory:&dir];
            if (dir || (job.kind != MEGLER_PICK_FOLDER && type_taken(job.types, n))) [names addObject:@[ n, p, @(dir) ]];
        }
    }
    _names = names;
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemCancel target:self
                                                                                           action:@selector(cancel)];
    if (job.kind == MEGLER_PICK_FOLDER)
        self.toolbarItems = @[ [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemFlexibleSpace target:nil action:nil],
                               [[UIBarButtonItem alloc] initWithTitle:@"Use this folder" style:UIBarButtonItemStyleDone target:self
                                                               action:@selector(useFolder)] ];
    else if (job.multiple)
        self.toolbarItems = @[ [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemFlexibleSpace target:nil action:nil],
                               [[UIBarButtonItem alloc] initWithBarButtonSystemItem:UIBarButtonSystemItemDone target:self action:@selector(done)] ];
}

- (void)viewWillAppear:(BOOL)animated
{
    [super viewWillAppear:animated];
    [self.navigationController setToolbarHidden:self.toolbarItems.count == 0 animated:animated];
    [self.tableView reloadData];
}

- (NSInteger)tableView:(UITableView *)tv numberOfRowsInSection:(NSInteger)section { return (NSInteger)_names.count; }

- (UITableViewCell *)tableView:(UITableView *)tv cellForRowAtIndexPath:(NSIndexPath *)ip
{
    UITableViewCell *cell = [tv dequeueReusableCellWithIdentifier:@"e"] ?: [[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:@"e"];
    NSArray *e = _names[(NSUInteger)ip.row];
    cell.textLabel.text = [e[2] boolValue] ? [e[0] stringByAppendingString:@"/"] : e[0];
    cell.accessoryType = [e[2] boolValue] ? UITableViewCellAccessoryDisclosureIndicator
                         : [_chosen containsObject:e[1]] ? UITableViewCellAccessoryCheckmark : UITableViewCellAccessoryNone;
    return cell;
}

- (void)tableView:(UITableView *)tv didSelectRowAtIndexPath:(NSIndexPath *)ip
{
    NSArray *e = _names[(NSUInteger)ip.row];
    MGPickJob *job = g_job;
    [tv deselectRowAtIndexPath:ip animated:YES];
    if ([e[2] boolValue]) {
        NSString *path = _path.length ? [_path stringByAppendingPathComponent:e[0]] : e[0];
        [self.navigationController pushViewController:[[MGPickBrowser alloc] initWithPath:path real:e[1] chosen:_chosen] animated:YES];
        return;
    }
    if (!job.multiple) {
        [_chosen removeAllObjects];
        [_chosen addObject:e[1]];
        [self done];
        return;
    }
    if ([_chosen containsObject:e[1]]) [_chosen removeObject:e[1]];
    else if (!job.max || (int)_chosen.count < job.max) [_chosen addObject:e[1]];
    [tv reloadRowsAtIndexPaths:@[ ip ] withRowAnimation:UITableViewRowAnimationNone];
}

- (void)viewDidAppear:(BOOL)animated
{
    [super viewDidAppear:animated];
    g_browser = self;
}

- (void)scriptChoose:(NSString *)real
{
    [_chosen removeAllObjects];
    [_chosen addObject:real];
    [self done];
}

- (void)cancel
{
    [self dismissViewControllerAnimated:YES completion:nil];
    answer(MEGLER_PICK_CANCELED, nil);
}

- (void)useFolder
{
    NSString *path = _path.length ? _path : @".";
    [self dismissViewControllerAnimated:YES completion:nil];
    answer(MEGLER_PICK_OK, @[ path ]);
}

/* The files chosen copied into the request's folder, under the names they had. */
- (void)done
{
    MGPickJob *job = g_job;
    NSMutableArray *names = [NSMutableArray array];
    BOOL failed = NO;
    [self dismissViewControllerAnimated:YES completion:nil];
    if (!job) return;
    for (NSString *real in _chosen) {
        NSString *name = unique_name(job.folder, real.lastPathComponent);
        NSError *err = nil;
        if ([[NSFileManager defaultManager] copyItemAtPath:real toPath:[job.folder stringByAppendingPathComponent:name] error:&err]) {
            [names addObject:name];
        } else {
            MGLog(@"picker: %@ could not be copied for the app: %@", real, err);
            failed = YES;
        }
    }
    answer(names.count ? MEGLER_PICK_OK : failed ? MEGLER_PICK_FAILED : MEGLER_PICK_CANCELED, names);
}
@end

static void pick_browse(MGPickJob *job)
{
    NSMutableArray *chosen = [NSMutableArray array];
    UINavigationController *nav;
    MGPickBrowser *root = [[MGPickBrowser alloc] initWithPath:@"" real:nil chosen:chosen];
    nav = [[UINavigationController alloc] initWithRootViewController:root];
    /* Opened where the app asked (EXTRA_INITIAL_URI), as far as the folders go. */
    if (job.kind == MEGLER_PICK_FOLDER && job.initial.length) {
        NSString *path = @"", *real = nil;
        for (NSString *part in [job.initial pathComponents]) {
            NSString *next = nil;
            BOOL dir = NO;
            if (!real) {
                for (NSArray *e in root_entries())
                    if ([e[0] isEqualToString:part] && [e[2] boolValue]) next = e[1];
            } else {
                next = [real stringByAppendingPathComponent:part];
            }
            if (!next || ![[NSFileManager defaultManager] fileExistsAtPath:next isDirectory:&dir] || !dir) break;
            real = next;
            path = path.length ? [path stringByAppendingPathComponent:part] : part;
            [nav pushViewController:[[MGPickBrowser alloc] initWithPath:path real:real chosen:chosen] animated:NO];
        }
    }
    MGLog(@"picker: request %u: the storage's %@", job.ident, job.kind == MEGLER_PICK_FOLDER ? @"folders" : @"files");
    present(nav, NO);
}

BOOL MGPickerScript(NSString *what)
{
    MGPickBrowser *b = g_browser;
    UIImagePickerController *camera = g_camera;
    if (g_job && camera && [what isEqualToString:@"shoot"]) {
        /* (Its own controls off: the picture comes to the delegate at once, as for a view of the camera of an app's own.) */
        camera.showsCameraControls = NO;
        [camera takePicture];
        return YES;
    }
    if (!g_job || !b) return NO;
    if ([what isEqualToString:@"cancel"]) {
        [b cancel];
        return YES;
    }
    if ([what hasPrefix:@"folder:"] && g_job.kind == MEGLER_PICK_FOLDER) {
        NSString *path = [what substringFromIndex:7];
        [b dismissViewControllerAnimated:YES completion:nil];
        answer(MEGLER_PICK_OK, @[ path.length ? path : @"." ]);
        return YES;
    }
    {
        /* A file by its path under /sdcard, its first part a folder of the root's. */
        NSArray *parts = [what pathComponents];
        NSString *real = nil;
        for (NSArray *e in root_entries())
            if (parts.count && [e[0] isEqualToString:parts[0]]) real = e[1];
        if (!real) {
            MGLog(@"script: no %@ under /sdcard", what);
            return YES;
        }
        for (NSUInteger i = 1; i < parts.count; i++) real = [real stringByAppendingPathComponent:parts[i]];
        [b scriptChoose:real];
        return YES;
    }
}

/* ------------------------------------------------------------- the request */

bool MGPick(void *user, const megler_pick_request *r)
{
    MGPickJob *job;
    NSMutableArray *types = [NSMutableArray array];
    (void)user;
    if (!r || g_job) return false;
    for (NSString *t in [[NSString stringWithUTF8String:r->types ?: ""] componentsSeparatedByString:@"\n"])
        if (t.length) [types addObject:t.lowercaseString];
    job = [[MGPickJob alloc] init];
    job.ident = r->id;
    job.kind = r->kind;
    job.types = types;
    job.multiple = r->multiple;
    job.max = r->max;
    job.folder = [NSString stringWithUTF8String:r->folder ?: ""];
    job.duration = r->duration_s;
    job.quality = r->quality;
    job.start = r->start;
    job.initial = [NSString stringWithUTF8String:r->initial ?: ""];
    g_job = job;
    MGLog(@"picker: request %u, kind %d, types %@%@", job.ident, job.kind, types.count ? [types componentsJoinedByString:@" "] : @"(any)",
          job.multiple ? @", several" : @"");
    dispatch_async(dispatch_get_main_queue(), ^{
        BOOL images, videos;
        if (job.kind == MEGLER_PICK_PHOTO) pick_media(job, YES, YES, NO);
        else if (job.kind == MEGLER_PICK_VIDEO) pick_media(job, YES, NO, YES);
        else if (job.kind == MEGLER_PICK_FILES && media_only(job.types, &images, &videos) && !job.multiple) pick_media(job, NO, images, videos);
        else pick_browse(job);
    });
    return true;
}
