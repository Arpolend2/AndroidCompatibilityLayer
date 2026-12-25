/*
 * Cameras (megler_camera_host) over AVFoundation, with only what iOS 6 has; what came later is used where it is there.
 *
 * A camera open is an AVCaptureSession with the camera's AVCaptureDeviceInput and an AVCaptureVideoDataOutput that
 * hands over NV12 in BT.601 video range ('420v', the camera's own format, which is what the core converts from), not
 * mirrored, as the sensor reads it. Each picture goes to the core while its CVPixelBuffer is locked.
 *
 * Which way a picture comes. iOS hands both cameras' pictures over landscape, upright on a device held with the home
 * button on the right for the back camera and on the left for the front one (the table of orientations in Apple's
 * SquareCam sample). The core tells an app that its display is never turned (Display.getRotation is 0), so the
 * "natural position" megler.h's `orientation` is said for is the screen as the app's surface lies, which the player
 * fixes when the app starts (MGCameraHost reads it then). From portrait that is 90 for both cameras; the screen turned
 * further clockwise adds to the back camera's number and takes from the front's, which looks the other way. A flag
 * file camera-orientation-<n>-<degrees> in <data>/flags puts another number in its place, as on Windows 10 Mobile.
 *
 * Sizes. iOS 6 has no list of a camera's formats (AVCaptureDevice.formats is iOS 7's): a session streams at a preset,
 * and the presets of a fixed size the session takes with this camera are the sizes offered: 1280 x 720, 640 x 480,
 * 352 x 288, and 1920 x 1080 with the flag file camera-large-sizes (every picture is copied into the app's Java, as on
 * Windows 10 Mobile). The others (High, Medium, Low, Photo) are of a size that differs from device to device. A preset
 * streams at up to 30 frames a second; the rate the app asked for is set as the shortest time between pictures, on the
 * output's connection on iOS 6, on the device on iOS 7 and later.
 *
 * Focus. iOS focuses once (AVCaptureFocusModeAutoFocus, at the middle of the picture) or continuously, and says only
 * whether the lens is moving (adjustingFocus), not whether the picture came sharp: that is looked at every 50 ms, and
 * the answer is "focused" once it has moved and stopped, or when it has not moved within 400 ms (it was sharp
 * already); "not focused" when it still moves after four seconds. Close up is iOS 7's (autoFocusRangeRestriction).
 *
 * iOS 7 and later ask the user, the first time, whether Megler may use the camera: open waits for the answer. One
 * camera is open at a time: iOS streams from one at a time, and so do most phones of Android's old camera API.
 *
 * The core's calls come on the app's threads (stacks of the app's size, no autorelease pool): each is done on one
 * serial queue of this file's while the caller waits, as Windows 10 Mobile's are on one worker thread. That queue also
 * keeps focus's answers in order with the calls. The pictures come on a serial queue of the camera's own.
 */
#import "MGCamera.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <UIKit/UIKit.h>

#include <mach/mach_time.h>
#include <pthread.h>

#import "MGCore.h"

#define FPS_MIN 15                      /* what a preset is offered at: Android's usual (15, 30) */
#define FPS_MAX 30
#define FOCUS_POLL_MS 50
#define FOCUS_STILL_POLLS 8             /* no movement within 400 ms: sharp already */
#define FOCUS_GIVE_UP_POLLS 80          /* four seconds */

@class MGCam;
static void deliver(MGCam *c, CMSampleBufferRef sample);

@interface MGCam : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate> {
@public
    int number;                         /* the core's index */
    AVCaptureDevice *device;
    AVCaptureDeviceInput *input;
    AVCaptureSession *session;
    AVCaptureVideoDataOutput *output;
    dispatch_queue_t pictures;          /* where the output hands its pictures over */
    NSArray *observers;
    megler_camera_caps caps;
    NSArray *presets;                   /* the session preset of each of caps.sizes */
    BOOL once, continuous;              /* the focus modes it has */

    /* The control queue's. */
    BOOL live, torch_on, orientation_said;
    unsigned focus_asked;               /* grows with every focus call and with stop: an answer for an older one is dropped */
    megler_camera_focus_fn focus_done;
    void *focus_core;

    /* The way to the core: one call at a time, and none once `streaming` has gone false under the lock. */
    pthread_mutex_t frame_lock;
    BOOL streaming, gone, first_said;
    megler_camera_frame_fn frame;
    void *core;
    int width, height;                  /* as started */
    uint64_t frames;
}
@end

@implementation MGCam

- (instancetype)init
{
    if ((self = [super init])) pthread_mutex_init(&frame_lock, NULL);
    return self;
}

- (void)dealloc { pthread_mutex_destroy(&frame_lock); }

- (void)captureOutput:(AVCaptureOutput *)out didOutputSampleBuffer:(CMSampleBufferRef)sample fromConnection:(AVCaptureConnection *)connection
{
    @autoreleasepool {
        deliver(self, sample);
    }
}

@end

static dispatch_queue_t g_ctl;          /* everything but the pictures, one thing at a time */
static NSArray *g_devices;              /* g_ctl's: the cameras in Android's order, once looked for */
static int g_open = -1;                 /* g_ctl's: the camera open, -1 for none */
static int g_turn;                      /* how far clockwise the screen as the app's surface lies is turned from portrait */

/* Runs `work` on the control queue and waits for it. */
static void run(dispatch_block_t work)
{
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    dispatch_async(g_ctl, ^{
        @autoreleasepool {
            work();
        }
        dispatch_semaphore_signal(done);
    });
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
}

static BOOL has_flag(NSString *name)
{
    return [[NSFileManager defaultManager] fileExistsAtPath:[[MGDataFolder() stringByAppendingPathComponent:@"flags"] stringByAppendingPathComponent:name]];
}

static NSString *describe(NSError *e)
{
    return e ? [NSString stringWithFormat:@"%@ (%@ %d)", e.localizedDescription, e.domain, (int)e.code] : @"no reason given";
}

/* ---------------------------------------------------------------- cameras */

static int rank_of(AVCaptureDevice *d)
{
    return d.position == AVCaptureDevicePositionBack ? 0 : d.position == AVCaptureDevicePositionFront ? 1 : 2;
}

static int forced_orientation(int index)
{
    int deg;
    for (deg = 0; deg < 360; deg += 90)
        if (has_flag([NSString stringWithFormat:@"camera-orientation-%d-%d", index, deg])) return deg;
    return -1;
}

static int orientation_of(int index, AVCaptureDevice *d)
{
    int forced = forced_orientation(index);
    if (forced >= 0) return forced;
    if (d.position == AVCaptureDevicePositionBack) return (90 + g_turn) % 360;
    if (d.position == AVCaptureDevicePositionFront) return (450 - g_turn) % 360;
    return 0;
}

/* The cameras, looked for once: Android's order, the back ones first, then the front ones, then the rest. */
static void search(void)
{
    NSArray *all;
    NSMutableArray *list;
    NSMutableString *said;
    NSUInteger i;
    int rank;
    if (g_devices) return;
    all = [AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo];
    list = [NSMutableArray array];
    for (rank = 0; rank < 3; rank++)
        for (AVCaptureDevice *d in all)
            if (rank_of(d) == rank) [list addObject:d];
    g_devices = list;
    said = [NSMutableString string];
    for (i = 0; i < list.count; i++) {
        AVCaptureDevice *d = list[i];
        int forced = forced_orientation((int)i);
        [said appendFormat:@"%@%d %@ (%@, turned %d%@)", i ? @"; " : @": ", (int)i, d.localizedName,
                           d.position == AVCaptureDevicePositionFront ? @"front" : d.position == AVCaptureDevicePositionBack ? @"back" : @"unknown side",
                           orientation_of((int)i, d), forced >= 0 ? @", by its flag file" : @""];
    }
    MGLog(@"camera: %d cameras%@; the screen is turned %d degrees from portrait", (int)list.count, said, g_turn);
}

static AVCaptureDevice *device_at(int index)
{
    search();
    return index >= 0 && index < (int)g_devices.count ? g_devices[(NSUInteger)index] : nil;
}

/* iOS 7 on: whether the user lets Megler use the camera, asked the first time. iOS 6 does not ask. */
static int authorize(char *why, size_t size)
{
    __block BOOL granted = NO;
    dispatch_semaphore_t answered;
    NSInteger status;
    if (![AVCaptureDevice respondsToSelector:@selector(authorizationStatusForMediaType:)]) return MEGLER_CAMERA_OK;
    status = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
    if (status == AVAuthorizationStatusAuthorized) return MEGLER_CAMERA_OK;
    if (status != AVAuthorizationStatusNotDetermined) {
        snprintf(why, size, "iOS's privacy setting for the camera keeps it from Megler (%s)", status == AVAuthorizationStatusRestricted ? "restricted" : "denied");
        return MEGLER_CAMERA_DENIED;
    }
    MGLog(@"camera: iOS asks the user whether Megler may use the camera");
    answered = dispatch_semaphore_create(0);
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo completionHandler:^(BOOL yes) {
        granted = yes;
        dispatch_semaphore_signal(answered);
    }];
    /* Given up on before the user can be expected to answer no more, so that this queue is free again. */
    if (dispatch_semaphore_wait(answered, dispatch_time(DISPATCH_TIME_NOW, (int64_t)170 * (int64_t)NSEC_PER_SEC))) {
        snprintf(why, size, "nobody answered iOS's question about the camera within 170 seconds");
        return MEGLER_CAMERA_FAILED;
    }
    if (!granted) {
        snprintf(why, size, "the user said no when iOS asked whether Megler may use the camera");
        return MEGLER_CAMERA_DENIED;
    }
    return MEGLER_CAMERA_OK;
}

/* megler.h's word for why iOS would not open a camera. */
static int error_of(NSError *e)
{
    if (![e.domain isEqualToString:AVFoundationErrorDomain]) return MEGLER_CAMERA_FAILED;
    switch (e.code) {
    case AVErrorApplicationIsNotAuthorizedToUseDevice: return MEGLER_CAMERA_DENIED;
    case AVErrorDeviceInUseByAnotherApplication:
    case AVErrorDeviceAlreadyUsedByAnotherSession: return MEGLER_CAMERA_BUSY;
    default: return MEGLER_CAMERA_FAILED;
    }
}

/* NV12 in video range where the output has it (every iOS camera does), else in full range. */
static OSType nv12_of(AVCaptureVideoDataOutput *o)
{
    NSArray *have = o.availableVideoCVPixelFormatTypes;
    if ([have containsObject:@(kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange)]) return kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
    if ([have containsObject:@(kCVPixelFormatType_420YpCbCr8BiPlanarFullRange)]) return kCVPixelFormatType_420YpCbCr8BiPlanarFullRange;
    return 0;
}

/* The presets of a fixed size, the largest first: { preset, width, height }. */
static NSArray *sized_presets(BOOL large)
{
    NSMutableArray *a = [NSMutableArray array];
    if (large) [a addObject:@[ AVCaptureSessionPreset1920x1080, @1920, @1080 ]];
    [a addObject:@[ AVCaptureSessionPreset1280x720, @1280, @720 ]];
    [a addObject:@[ AVCaptureSessionPreset640x480, @640, @480 ]];
    [a addObject:@[ AVCaptureSessionPreset352x288, @352, @288 ]];
    return a;
}

static void session_failed(MGCam *c, NSNotification *n);
static void interrupted(MGCam *c, BOOL began);

/* A session for camera `index`, its sizes and what it can do; nil with c->caps.why said when iOS would not have it. */
static MGCam *open_camera(AVCaptureDevice *d, int index, megler_camera_caps *caps, int *error)
{
    MGCam *c = [[MGCam alloc] init];
    NSMutableArray *presets = [NSMutableArray array];
    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    NSError *e = nil;
    BOOL large = has_flag(@"camera-large-sizes");
    __weak MGCam *weak = c;
    OSType format;
    *error = MEGLER_CAMERA_FAILED;
    c->number = index;
    c->device = d;
    c->input = [AVCaptureDeviceInput deviceInputWithDevice:d error:&e];
    if (!c->input) {
        *error = error_of(e);
        snprintf(caps->why, sizeof(caps->why), "iOS would not open it: %s", describe(e).UTF8String);
        return nil;
    }
    c->session = [[AVCaptureSession alloc] init];
    c->output = [[AVCaptureVideoDataOutput alloc] init];
    if (![c->session canAddInput:c->input]) {
        snprintf(caps->why, sizeof(caps->why), "a capture session would not take it");
        return nil;
    }
    [c->session addInput:c->input];
    if (![c->session canAddOutput:c->output]) {
        snprintf(caps->why, sizeof(caps->why), "a capture session would not hand its pictures over");
        return nil;
    }
    [c->session addOutput:c->output];
    format = nv12_of(c->output);
    if (!format) {
        snprintf(caps->why, sizeof(caps->why), "it hands over no NV12");
        return nil;
    }
    c->output.videoSettings = @{ (__bridge NSString *)kCVPixelBufferPixelFormatTypeKey: @(format) };
    c->output.alwaysDiscardsLateVideoFrames = YES;
    if (large) MGLog(@"camera: flag camera-large-sizes: sizes up to 1920 x 1080 are offered");
    for (NSArray *p in sized_presets(large)) {
        megler_camera_size *s;
        if (c->caps.size_count == MEGLER_CAMERA_MAX_SIZES || ![c->session canSetSessionPreset:p[0]]) continue;
        s = &c->caps.sizes[c->caps.size_count++];
        s->width = [p[1] intValue];
        s->height = [p[2] intValue];
        s->min_fps = FPS_MIN;
        s->max_fps = FPS_MAX;
        [presets addObject:p[0]];
    }
    if (!c->caps.size_count) {
        snprintf(caps->why, sizeof(caps->why), "it streams at none of 1280 x 720, 640 x 480 and 352 x 288");
        return nil;
    }
    c->presets = presets;
    c->once = [d isFocusModeSupported:AVCaptureFocusModeAutoFocus];
    c->continuous = [d isFocusModeSupported:AVCaptureFocusModeContinuousAutoFocus];
    c->caps.focus = c->once || c->continuous;
    c->caps.macro = c->caps.focus && [d respondsToSelector:@selector(isAutoFocusRangeRestrictionSupported)] && d.autoFocusRangeRestrictionSupported;
    c->caps.torch = d.hasTorch && [d isTorchModeSupported:AVCaptureTorchModeOn];
    c->pictures = dispatch_queue_create("megler.camera.pictures", DISPATCH_QUEUE_SERIAL);
    [c->output setSampleBufferDelegate:c queue:c->pictures];
    c->observers = @[
        [nc addObserverForName:AVCaptureSessionRuntimeErrorNotification object:c->session queue:nil usingBlock:^(NSNotification *n) { session_failed(weak, n); }],
        [nc addObserverForName:AVCaptureSessionWasInterruptedNotification object:c->session queue:nil usingBlock:^(NSNotification *n) { interrupted(weak, YES); }],
        [nc addObserverForName:AVCaptureSessionInterruptionEndedNotification object:c->session queue:nil usingBlock:^(NSNotification *n) { interrupted(weak, NO); }],
    ];
    *caps = c->caps;
    *error = MEGLER_CAMERA_OK;
    return c;
}

/* ---------------------------------------------------------------- pictures */

/* When the picture was taken, in microseconds of the host's clock (the capture session's). */
static int64_t time_of(CMSampleBufferRef sample)
{
    static mach_timebase_info_data_t tb;
    CMTime t = CMSampleBufferGetPresentationTimeStamp(sample);
    if (CMTIME_IS_NUMERIC(t)) return CMTimeConvertScale(t, 1000000, kCMTimeRoundingMethod_RoundTowardZero).value;
    if (!tb.denom) mach_timebase_info(&tb);
    return (int64_t)(mach_absolute_time() / 1000 * tb.numer / tb.denom);
}

/* A picture to the core, on the camera's queue: NV12 as it lies in the locked buffer, each plane with its own rows. */
static void deliver(MGCam *c, CMSampleBufferRef sample)
{
    CVPixelBufferRef pb = CMSampleBufferGetImageBuffer(sample);
    OSType type = pb ? CVPixelBufferGetPixelFormatType(pb) : 0;
    megler_camera_frame f;
    if (!pb || CVPixelBufferGetPlaneCount(pb) != 2
        || (type != kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange && type != kCVPixelFormatType_420YpCbCr8BiPlanarFullRange)) {
        static int said;
        if (said++ < 3) MGLog(@"camera: a picture that is not NV12 (format 0x%08x) is dropped", (unsigned)type);
        return;
    }
    pthread_mutex_lock(&c->frame_lock);
    if (c->streaming && !c->gone && c->frame && CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly) == kCVReturnSuccess) {
        memset(&f, 0, sizeof(f));
        f.width = (int)CVPixelBufferGetWidthOfPlane(pb, 0);
        f.height = (int)CVPixelBufferGetHeightOfPlane(pb, 0);
        f.y = (const uint8_t *)CVPixelBufferGetBaseAddressOfPlane(pb, 0);
        f.uv = (const uint8_t *)CVPixelBufferGetBaseAddressOfPlane(pb, 1);
        f.y_stride = (int)CVPixelBufferGetBytesPerRowOfPlane(pb, 0);
        f.uv_stride = (int)CVPixelBufferGetBytesPerRowOfPlane(pb, 1);
        f.time_us = time_of(sample);
        if (f.y && f.uv) {
            MGCALL2(c->frame, c->core, &f);
            if (!c->first_said) {
                c->first_said = YES;
                MGLog(@"camera: camera %d's first picture: %dx%d NV12 in %@ range, rows of %d and %d bytes%@", c->number, f.width, f.height,
                      type == kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ? @"video" : @"full", f.y_stride, f.uv_stride,
                      f.width != c->width || f.height != c->height ? [NSString stringWithFormat:@", not the %dx%d asked for", c->width, c->height] : @"");
            }
            c->frames++;
        }
        CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    }
    pthread_mutex_unlock(&c->frame_lock);
}

/* The camera stopped for good: the core hears it once, unless it has stopped the stream itself. */
static void gone(MGCam *c)
{
    pthread_mutex_lock(&c->frame_lock);
    if (c->streaming && !c->gone && c->frame) MGCALL2(c->frame, c->core, NULL);
    c->gone = YES;
    pthread_mutex_unlock(&c->frame_lock);
}

/*
 * The session failed while streaming. After media services were reset (iOS's media server restarted) it is started
 * again, as Apple's AVCam does; anything else is the camera gone. An interruption (Megler not in front, or a call) is
 * not: iOS starts the session again by itself when it ends.
 */
static void session_failed(MGCam *c, NSNotification *n)
{
    NSError *e = n.userInfo[AVCaptureSessionErrorKey];
    if (!c) return;
    dispatch_async(g_ctl, ^{
        @autoreleasepool {
            if (!c->live) return;
            MGLog(@"camera: camera %d's capture session failed: %@", c->number, describe(e));
            if ([e.domain isEqualToString:AVFoundationErrorDomain] && e.code == AVErrorMediaServicesWereReset) {
                [c->session startRunning];
                if (c->session.running) {
                    MGLog(@"camera: camera %d streams again", c->number);
                    return;
                }
            }
            gone(c);
        }
    });
}

static void interrupted(MGCam *c, BOOL began)
{
    if (!c) return;
    @autoreleasepool {
        MGLog(@"camera: camera %d %@", c->number, began ? @"is interrupted: iOS gives it back when Megler is in front again" : @"is given back");
    }
}

/* ------------------------------------------------------------------ control */

/*
 * At most `fps` pictures a second: on the device where it has the setting (iOS 7), the nearest its format runs at (a
 * time outside its ranges is an exception there); else on the output's connection.
 */
static void set_rate(MGCam *c, AVCaptureConnection *link, int fps)
{
    AVCaptureDevice *d = c->device;
    CMTime period = CMTimeMake(1, fps);
    if ([d respondsToSelector:@selector(activeVideoMinFrameDuration)]) {
        BOOL fits = NO;
        for (AVFrameRateRange *r in d.activeFormat.videoSupportedFrameRateRanges) {
            if (CMTimeCompare(period, r.maxFrameDuration) > 0) continue;
            if (CMTimeCompare(period, r.minFrameDuration) < 0) period = r.minFrameDuration;
            fits = YES;
            break;
        }
        if (fits && [d lockForConfiguration:NULL]) {
            @try {
                d.activeVideoMinFrameDuration = period;
            } @catch (NSException *x) {
                MGLog(@"camera: camera %d would not be held to %d frames a second: %@", c->number, fps, x.reason);
            }
            [d unlockForConfiguration];
        }
    } else if (link.supportsVideoMinFrameDuration) {
        link.videoMinFrameDuration = period;
    }
}

static NSString *held_name(int o)
{
    switch (o) {
    case AVCaptureVideoOrientationPortrait: return @"upright";
    case AVCaptureVideoOrientationPortraitUpsideDown: return @"upside down";
    case AVCaptureVideoOrientationLandscapeRight: return @"with the home button on the right";
    case AVCaptureVideoOrientationLandscapeLeft: return @"with the home button on the left";
    default: return @"in a way iOS did not say";
    }
}

static bool start_camera(MGCam *c, int width, int height, int fps, megler_camera_frame_fn frame, void *core)
{
    NSString *preset = nil;
    AVCaptureConnection *link;
    int i, most = FPS_MAX;
    for (i = 0; i < c->caps.size_count; i++)
        if (c->caps.sizes[i].width == width && c->caps.sizes[i].height == height) {
            preset = c->presets[(NSUInteger)i];
            most = c->caps.sizes[i].max_fps;
        }
    if (!preset) {
        MGLog(@"camera: camera %d does not stream: it offers no %dx%d", c->number, width, height);
        return false;
    }
    if (c->live) return true;
    fps = fps < 1 ? 1 : fps > most ? most : fps;
    [c->session beginConfiguration];
    c->session.sessionPreset = preset;
    [c->session commitConfiguration];
    link = [c->output connectionWithMediaType:AVMediaTypeVideo];
    if (link.supportsVideoMirroring) {
        /* As the sensor sees it: the core mirrors a front camera's picture for the view, as Android does. */
        if ([link respondsToSelector:@selector(setAutomaticallyAdjustsVideoMirroring:)]) link.automaticallyAdjustsVideoMirroring = NO;
        link.videoMirrored = NO;
    }
    if (!c->orientation_said && link.supportsVideoOrientation) {
        c->orientation_said = YES;
        MGLog(@"camera: iOS says camera %d's pictures are upright on a device held %@ (AVCaptureVideoOrientation %d)", c->number,
              held_name((int)link.videoOrientation), (int)link.videoOrientation);
    }
    pthread_mutex_lock(&c->frame_lock);
    c->frame = frame;
    c->core = core;
    c->width = width;
    c->height = height;
    c->streaming = YES;
    c->gone = NO;
    c->first_said = NO;
    c->frames = 0;
    pthread_mutex_unlock(&c->frame_lock);
    [c->session startRunning];
    if (!c->session.running) {
        pthread_mutex_lock(&c->frame_lock);
        c->streaming = NO;
        pthread_mutex_unlock(&c->frame_lock);
        MGLog(@"camera: camera %d does not stream at %dx%d: its capture session would not run", c->number, width, height);
        return false;
    }
    set_rate(c, link, fps);
    c->live = YES;
    MGLog(@"camera: camera %d streams at %dx%d (%@), %d frames a second at most", c->number, width, height, preset, fps);
    return true;
}

static void set_torch(MGCam *c, BOOL on)
{
    AVCaptureDevice *d = c->device;
    NSError *e = nil;
    if (![d isTorchModeSupported:on ? AVCaptureTorchModeOn : AVCaptureTorchModeOff]) return;
    if (![d lockForConfiguration:&e]) {
        MGLog(@"camera: camera %d's torch would not turn %@: %@", c->number, on ? @"on" : @"off", describe(e));
        return;
    }
    d.torchMode = on ? AVCaptureTorchModeOn : AVCaptureTorchModeOff;
    [d unlockForConfiguration];
    c->torch_on = on;
}

static void stop_camera(MGCam *c)
{
    uint64_t frames;
    /* No call of the core's after this: one under way ends first, holding the lock. */
    pthread_mutex_lock(&c->frame_lock);
    c->streaming = NO;
    frames = c->frames;
    pthread_mutex_unlock(&c->frame_lock);
    c->focus_asked++;
    c->focus_done = NULL;
    if (!c->live) return;
    c->live = NO;
    if (c->torch_on) set_torch(c, NO);
    [c->session stopRunning];
    MGLog(@"camera: camera %d stopped after %llu pictures", c->number, (unsigned long long)frames);
}

/* Whether the lens has come to rest, every 50 ms on the control queue; the answer only if nothing was asked since. */
static void focus_poll(MGCam *c, unsigned asked, int polls, BOOL moved)
{
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)FOCUS_POLL_MS * (int64_t)NSEC_PER_MSEC), g_ctl, ^{
        BOOL adjusting, seen;
        int answer = -1;
        megler_camera_focus_fn done;
        if (c->focus_asked != asked || !c->focus_done) return;
        adjusting = c->device.adjustingFocus;
        seen = moved || adjusting;
        if (!adjusting && (seen || polls >= FOCUS_STILL_POLLS)) answer = 1;
        else if (polls >= FOCUS_GIVE_UP_POLLS) answer = 0;
        if (answer < 0) {
            focus_poll(c, asked, polls + 1, seen);
            return;
        }
        done = c->focus_done;
        c->focus_done = NULL;
        MGCALL2(done, c->focus_core, answer);
    });
}

/*
 * MEGLER_CAMERA_FOCUS_NONE drops the answer of what was asked before and leaves the lens as it is: Android's
 * cancelAutoFocus, after which a continuous mode goes on by itself.
 */
static bool focus_camera(MGCam *c, int mode, megler_camera_focus_fn done, void *core)
{
    AVCaptureDevice *d = c->device;
    NSError *e = nil;
    unsigned asked;
    if (!c->live) return false;
    asked = ++c->focus_asked;
    c->focus_done = NULL;
    if (mode == MEGLER_CAMERA_FOCUS_NONE) return true;
    if (!c->caps.focus || !done) return false;
    if (![d lockForConfiguration:&e]) {
        MGLog(@"camera: camera %d would not focus: %@", c->number, describe(e));
        return false;
    }
    if (d.focusPointOfInterestSupported) d.focusPointOfInterest = CGPointMake(0.5f, 0.5f);
    if (c->caps.macro)
        d.autoFocusRangeRestriction = mode == MEGLER_CAMERA_FOCUS_MACRO ? AVCaptureAutoFocusRangeRestrictionNear : AVCaptureAutoFocusRangeRestrictionNone;
    /* Focusing once again after it has locked is setting the mode again: that starts a new search. */
    d.focusMode = (mode == MEGLER_CAMERA_FOCUS_CONTINUOUS && c->continuous) || !c->once ? AVCaptureFocusModeContinuousAutoFocus : AVCaptureFocusModeAutoFocus;
    [d unlockForConfiguration];
    c->focus_done = done;
    c->focus_core = core;
    focus_poll(c, asked, 0, NO);
    return true;
}

static void close_camera(MGCam *c)
{
    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    stop_camera(c);
    [c->output setSampleBufferDelegate:nil queue:NULL];
    /* A picture under way when the delegate went is done with before the camera can go. */
    dispatch_sync(c->pictures, ^{ });
    for (id o in c->observers) [nc removeObserver:o];
    c->observers = nil;
    [c->session removeOutput:c->output];
    [c->session removeInput:c->input];
    if (g_open == c->number) g_open = -1;
    MGLog(@"camera: camera %d closed", c->number);
}

/* ------------------------------------------------------------------ the host */

static int cam_count(void *user)
{
    __block int n = 0;
    @autoreleasepool {
        run(^{
            search();
            n = (int)g_devices.count;
        });
    }
    return n;
}

static bool cam_info(void *user, int index, megler_camera_info *info)
{
    __block bool ok = false;
    if (!info) return false;
    memset(info, 0, sizeof(*info));
    @autoreleasepool {
        run(^{
            AVCaptureDevice *d = device_at(index);
            if (!d) return;
            info->facing = d.position == AVCaptureDevicePositionFront ? MEGLER_CAMERA_FRONT : MEGLER_CAMERA_BACK;
            info->orientation = orientation_of(index, d);
            /* Known without opening it, unlike on Windows. */
            info->focus = [d isFocusModeSupported:AVCaptureFocusModeAutoFocus] || [d isFocusModeSupported:AVCaptureFocusModeContinuousAutoFocus] ? 1 : 0;
            info->light = d.hasTorch && [d isTorchModeSupported:AVCaptureTorchModeOn] ? 1 : 0;
            snprintf(info->name, sizeof(info->name), "%s", d.localizedName.UTF8String ?: "camera");
            ok = true;
        });
    }
    return ok;
}

static void *cam_open(void *user, int index, megler_camera_caps *caps, int *error)
{
    __block void *handle = NULL;
    if (!caps || !error) return NULL;
    memset(caps, 0, sizeof(*caps));
    *error = MEGLER_CAMERA_FAILED;
    @autoreleasepool {
        run(^{
            AVCaptureDevice *d = device_at(index);
            MGCam *c = nil;
            NSMutableString *sizes;
            int err = MEGLER_CAMERA_FAILED, i;
            if (!d) {
                snprintf(caps->why, sizeof(caps->why), "there is no camera %d", index);
                return;
            }
            if (g_open >= 0) {
                err = MEGLER_CAMERA_BUSY;
                snprintf(caps->why, sizeof(caps->why), "camera %d is open, and iOS streams from one camera at a time", g_open);
            } else {
                err = authorize(caps->why, sizeof(caps->why));
                if (err == MEGLER_CAMERA_OK) c = open_camera(d, index, caps, &err);
            }
            *error = err;
            if (!c) {
                MGLog(@"camera: camera %d (%@) could not be opened: %s", index, d.localizedName, caps->why);
                if (err == MEGLER_CAMERA_DENIED)
                    MGLog(@"camera: Settings, Privacy, Camera lets Megler use the camera; Android apps are told \"Fail to connect to camera service\" until it does");
                return;
            }
            g_open = index;
            sizes = [NSMutableString string];
            for (i = 0; i < c->caps.size_count; i++)
                [sizes appendFormat:@"%@%dx%d", i ? @", " : @"", c->caps.sizes[i].width, c->caps.sizes[i].height];
            MGLog(@"camera: camera %d (%@) open: focus %@%@%@, torch %@; sizes %@ at %d to %d frames a second", index, d.localizedName,
                  c->caps.focus ? @"yes" : @"no", c->once ? @", once" : @"", c->continuous ? @", continuous" : @"", c->caps.torch ? @"yes" : @"no",
                  sizes, FPS_MIN, FPS_MAX);
            handle = (__bridge_retained void *)c;
        });
    }
    return handle;
}

static bool cam_start(void *user, void *camera, int width, int height, int fps, megler_camera_frame_fn frame, void *core)
{
    __block bool ok = false;
    if (!camera || !frame) return false;
    @autoreleasepool {
        MGCam *c = (__bridge MGCam *)camera;
        run(^{ ok = start_camera(c, width, height, fps, frame, core); });
    }
    return ok;
}

static void cam_stop(void *user, void *camera)
{
    if (!camera) return;
    @autoreleasepool {
        MGCam *c = (__bridge MGCam *)camera;
        run(^{ stop_camera(c); });
    }
}

static bool cam_focus(void *user, void *camera, int mode, megler_camera_focus_fn done, void *core)
{
    __block bool ok = false;
    if (!camera) return false;
    @autoreleasepool {
        MGCam *c = (__bridge MGCam *)camera;
        run(^{ ok = focus_camera(c, mode, done, core); });
    }
    return ok;
}

static void cam_torch(void *user, void *camera, bool on)
{
    if (!camera) return;
    @autoreleasepool {
        MGCam *c = (__bridge MGCam *)camera;
        run(^{
            if (c->live && c->caps.torch) set_torch(c, on);
        });
    }
}

static void cam_close(void *user, void *camera)
{
    if (!camera) return;
    @autoreleasepool {
        /* The reference open gave the core is taken back: the camera goes when the last block that holds it has run. */
        MGCam *c = (__bridge_transfer MGCam *)camera;
        run(^{ close_camera(c); });
    }
}

megler_camera_host MGCameraHost(void)
{
    megler_camera_host h;
    if (!g_ctl) g_ctl = dispatch_queue_create("megler.camera", DISPATCH_QUEUE_SERIAL);
    if ([NSThread isMainThread]) {
        switch ([UIApplication sharedApplication].statusBarOrientation) {
        case UIInterfaceOrientationLandscapeLeft: g_turn = 90; break;          /* the home button on the left */
        case UIInterfaceOrientationPortraitUpsideDown: g_turn = 180; break;
        case UIInterfaceOrientationLandscapeRight: g_turn = 270; break;        /* the home button on the right */
        default: g_turn = 0; break;
        }
    }
    memset(&h, 0, sizeof(h));
    h.count = cam_count;
    h.info = cam_info;
    h.open = cam_open;
    h.start = cam_start;
    h.stop = cam_stop;
    h.focus = cam_focus;
    h.torch = cam_torch;
    h.close = cam_close;
    return h;
}
