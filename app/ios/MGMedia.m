/*
 * Films (megler_media_host) over AVFoundation's AVAssetReader: what an engine plays through libmediandk's
 * AMediaExtractor and AMediaCodec (Unity's VideoPlayer, core/src/ndk/mg_media.c), and the compressed sound a Java app's
 * MediaPlayer and SoundPool hand over (MP3, AAC, M4A: core/src/drivers/mg_java_audio.c).
 *
 * The core copies whatever the app opened -- a range of its APK by descriptor, a file by name, a data source of its
 * own -- to a file of its own under <data>/media, and deletes that file itself when it is done with it. So `path` is
 * always a whole file, which is what AVURLAsset wants, and no copy is made here.
 *
 * A film is two readers on one asset, one with the picture's track as its only output and one with the sound's: the
 * core asks for pictures and for sound at paces of their own (the app's two decoders are separate objects), and one
 * reader feeds all its outputs from one pipeline, so an output nobody reads from holds the other up. The picture comes
 * out as BGRA, the RGB form iOS's decoders convert to best, and is turned into the RGBA the core wants here; the sound
 * as interleaved 16-bit PCM at the track's own rate and channels, which are taken from the first block the reader
 * gives (a format description can say less than the decoder does: HE-AAC's rate). A reader cannot be moved, so a seek
 * makes new ones whose time range starts at that place, and drops anything they give from before it.
 *
 * The callbacks come on the app's threads, whose stacks are of the size the app chose and which have no autorelease
 * pool. The work is done on a serial GCD queue of the film's own (a stack of GCD's size, a pool around each call) and
 * each call waits for it; films are decoded side by side, each one call at a time.
 */
#import "MGMedia.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#ifdef __ARM_NEON__
#include <arm_neon.h>
#endif

#import "MGCore.h"

#define NO_TIME INT64_MIN
#define MAX_SIDE 8192
#define MAX_CHANNELS 8

@interface MGFilm : NSObject {
@public
    dispatch_queue_t queue;            /* where everything of this film is done */
    NSString *name;                    /* for the log */
    AVURLAsset *asset;
    AVAssetTrack *vtrack, *atrack;     /* nil: no picture, no sound (or none that can be decoded) */
    AVAssetReader *vreader, *areader;
    AVAssetReaderTrackOutput *vout, *aout;
    NSDictionary *asettings;           /* what the sound's output is made with, again at every seek */

    /* What the core was told at open; it sizes its buffers by these. */
    int width, height, fps_num, fps_den, rate, channels;
    int64_t frame_us, duration_us;

    CMSampleBufferRef vnext;           /* a picture read and not handed over yet: the first, read at open for its size */
    int64_t vlast_us;                  /* the last picture handed over (NO_TIME: none since the readers were made) */
    int64_t vskip_us, askip_us;        /* after a seek: what comes before this is dropped (NO_TIME: nothing) */
    int vrestarts, arestarts;          /* readers made again, in a row, after one failed */
    BOOL vended;                       /* sought to the end: no reader */
    unsigned pictures;

    /* Sound decoded and not handed over yet, in samples (frames times channels), and the time of its first frame. */
    int16_t *pend;
    size_t pend_cap, pend_len, pend_at;
    int64_t pend_us;
    int64_t aread_us;                  /* just past the last frame taken from the reader */
    BOOL aended, afailed;

    int64_t at_us;                     /* where the readers were made */
    BOOL untouched;                    /* and nothing has been handed over since */
}
@end

@implementation MGFilm
- (void)dealloc
{
    if (vnext) CFRelease(vnext);
    free(pend);
}
@end

/* --------------------------------------------------------------- helpers */

static int64_t us_of(CMTime t)
{
    if (!CMTIME_IS_NUMERIC(t)) return NO_TIME;
    return CMTimeConvertScale(t, 1000000, kCMTimeRoundingMethod_RoundHalfAwayFromZero).value;
}

/* Runs `work` on `q` and waits for it. */
static void run_on(dispatch_queue_t q, dispatch_block_t work)
{
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    dispatch_async(q, ^{
        @autoreleasepool {
            work();
        }
        dispatch_semaphore_signal(done);
    });
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
}

/* B, G, R, A to R, G, B, A; opaque, whatever the decoder put in its alpha. Sixteen pixels at a time with NEON, which
   every armv7 device iOS runs on has: a whole picture goes through here for every frame. */
static void bgra_to_rgba(const uint8_t *s, uint8_t *d, size_t n)
{
    size_t i = 0;
#ifdef __ARM_NEON__
    for (; i + 16 <= n; i += 16) {
        uint8x16x4_t p = vld4q_u8(s + 4 * i);
        uint8x16_t b = p.val[0];
        p.val[0] = p.val[2];
        p.val[2] = b;
        p.val[3] = vdupq_n_u8(255);
        vst4q_u8(d + 4 * i, p);
    }
#endif
    for (; i < n; i++) {
        d[4 * i] = s[4 * i + 2];
        d[4 * i + 1] = s[4 * i + 1];
        d[4 * i + 2] = s[4 * i];
        d[4 * i + 3] = 255;
    }
}

static NSDictionary *picture_settings(void)
{
    return @{ (__bridge NSString *)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) };
}

/* Interleaved signed 16-bit, little-endian. Without a rate and channels the output keeps the track's own. */
static NSDictionary *sound_settings(int rate, int channels)
{
    NSMutableDictionary *d = [@{ AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: @16, AVLinearPCMIsFloatKey: @NO,
                                 AVLinearPCMIsBigEndianKey: @NO, AVLinearPCMIsNonInterleaved: @NO } mutableCopy];
    if (rate > 0) d[AVSampleRateKey] = @(rate);
    if (channels > 0) d[AVNumberOfChannelsKey] = @(channels);
    return d;
}

/* --------------------------------------------------------------- readers */

static void stop_reader(MGFilm *f, BOOL video)
{
    if (video) {
        [f->vreader cancelReading];
        f->vreader = nil;
        f->vout = nil;
    } else {
        [f->areader cancelReading];
        f->areader = nil;
        f->aout = nil;
    }
}

/* A reader of the picture's or the sound's track alone, from `from_us` on, started in place of the one before. NO, and
   why in the log, when it cannot be made. */
static BOOL start_reader(MGFilm *f, BOOL video, int64_t from_us)
{
    NSError *err = nil;
    AVAssetReader *r;
    AVAssetReaderTrackOutput *o = nil;
    stop_reader(f, video);
    r = [AVAssetReader assetReaderWithAsset:f->asset error:&err];
    if (!r) {
        MGLog(@"media: %@: no reader for its %@ (%@)", f->name, video ? @"picture" : @"sound", err.localizedDescription);
        return NO;
    }
    /* (Settings the track's decoder cannot meet are refused with an exception, not an error.) */
    @try {
        o = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:video ? f->vtrack : f->atrack
                                                       outputSettings:video ? picture_settings() : f->asettings];
    } @catch (NSException *e) {
        MGLog(@"media: %@: its %@ cannot be read so (%@)", f->name, video ? @"picture" : @"sound", e.reason);
        return NO;
    }
    /* Nothing is written into what the reader gives: it need not copy it first. */
    o.alwaysCopiesSampleData = NO;
    if (![r canAddOutput:o]) {
        MGLog(@"media: %@: the reader would not take the %@'s output", f->name, video ? @"picture" : @"sound");
        return NO;
    }
    [r addOutput:o];
    if (from_us > 0) r.timeRange = CMTimeRangeMake(CMTimeMake(from_us, 1000000), kCMTimePositiveInfinity);
    if (![r startReading]) {
        MGLog(@"media: %@: the %@'s reader would not start at %lld ms (%@)", f->name, video ? @"picture" : @"sound",
              (long long)(from_us / 1000), r.error.localizedDescription);
        return NO;
    }
    if (video) {
        f->vreader = r;
        f->vout = o;
    } else {
        f->areader = r;
        f->aout = o;
    }
    return YES;
}

/* After a reader failed (iOS takes the decoders away from an app in the background, and a reader then fails): one more,
   from where the last one had got to, once in a row. */
static BOOL restart(MGFilm *f, BOOL video)
{
    AVAssetReader *old = video ? f->vreader : f->areader;
    int64_t from;
    if (video) {
        if (f->vrestarts++ >= 1) return NO;
        from = f->vlast_us != NO_TIME ? f->vlast_us : f->at_us;
        /* The picture already handed over comes again first: dropped. */
        f->vskip_us = f->vlast_us != NO_TIME ? f->vlast_us + f->frame_us : (f->at_us > 0 ? f->at_us : NO_TIME);
    } else {
        if (f->arestarts++ >= 1) return NO;
        from = f->aread_us != NO_TIME ? f->aread_us : f->at_us;
        f->askip_us = from > 0 ? from : NO_TIME;
    }
    if (from < 0) from = 0;
    MGLog(@"media: %@: the %@'s reader stopped (status %d, %@); a new one from %lld ms", f->name, video ? @"picture" : @"sound",
          old ? (int)old.status : -1, old ? (old.error.localizedDescription ?: @"no error said") : @"there was none", (long long)(from / 1000));
    return start_reader(f, video, from);
}

/* The next picture (retained), past what a seek drops; NULL at the end, or with *failed set when it cannot be decoded. */
static CMSampleBufferRef next_picture(MGFilm *f, BOOL *failed)
{
    *failed = NO;
    for (;;) {
        CMSampleBufferRef s = f->vout ? [f->vout copyNextSampleBuffer] : NULL;
        int64_t t;
        if (!s) {
            if (f->vreader && f->vreader.status == AVAssetReaderStatusCompleted) return NULL;
            if (restart(f, YES)) continue;
            *failed = YES;
            return NULL;
        }
        t = us_of(CMSampleBufferGetPresentationTimeStamp(s));
        /* (A buffer may carry no picture: a marker of the stream's.) */
        if (!CMSampleBufferGetImageBuffer(s) || (f->vskip_us != NO_TIME && t != NO_TIME && t + f->frame_us / 2 < f->vskip_us)) {
            CFRelease(s);
            continue;
        }
        f->vskip_us = NO_TIME;
        f->vrestarts = 0;
        return s;
    }
}

/* The next block of sound (retained); NULL at the end, or with *failed set when it cannot be decoded. */
static CMSampleBufferRef next_sound(MGFilm *f, BOOL *failed)
{
    *failed = NO;
    for (;;) {
        CMSampleBufferRef s = f->aout ? [f->aout copyNextSampleBuffer] : NULL;
        if (!s) {
            if (f->areader && f->areader.status == AVAssetReaderStatusCompleted) return NULL;
            if (restart(f, NO)) continue;
            *failed = YES;
            return NULL;
        }
        if (!CMSampleBufferGetDataBuffer(s) || CMSampleBufferGetNumSamples(s) <= 0) {
            CFRelease(s);
            continue;
        }
        return s;
    }
}

/* A block of sound onto what is waiting, less the frames before a place sought (a reader starts at a packet's edge). */
static void take_sound(MGFilm *f, CMSampleBufferRef s)
{
    CMBlockBufferRef block = CMSampleBufferGetDataBuffer(s);
    size_t frame = (size_t)f->channels * 2, frames = CMBlockBufferGetDataLength(block) / frame, skip = 0, values;
    int64_t us = us_of(CMSampleBufferGetPresentationTimeStamp(s));
    if (us == NO_TIME) us = f->aread_us != NO_TIME ? f->aread_us : f->at_us;
    if (f->askip_us != NO_TIME) {
        int64_t drop = us < f->askip_us ? (f->askip_us - us) * f->rate / 1000000 : 0;
        if (drop >= (int64_t)frames) skip = frames;
        else {
            skip = (size_t)drop;
            f->askip_us = NO_TIME;
        }
        us += (int64_t)skip * 1000000 / f->rate;
    }
    f->aread_us = us + (int64_t)(frames - skip) * 1000000 / f->rate;
    if (skip == frames) return;
    values = (frames - skip) * (size_t)f->channels;
    if (f->pend_at == f->pend_len) {
        f->pend_at = f->pend_len = 0;
        f->pend_us = us;
    } else if (f->pend_at) {
        memmove(f->pend, f->pend + f->pend_at, (f->pend_len - f->pend_at) * 2);
        f->pend_len -= f->pend_at;
        f->pend_at = 0;
    }
    if (f->pend_len + values > f->pend_cap) {
        size_t cap = f->pend_len + values + 8192;
        int16_t *p = (int16_t *)realloc(f->pend, cap * 2);
        if (!p) return;
        f->pend = p;
        f->pend_cap = cap;
    }
    if (CMBlockBufferCopyDataBytes(block, skip * frame, values * 2, f->pend + f->pend_len) != kCMBlockBufferNoErr) return;
    f->pend_len += values;
    f->arestarts = 0;
}

/* --------------------------------------------------------------- a film */

static void film_close(MGFilm *f)
{
    stop_reader(f, YES);
    stop_reader(f, NO);
    if (f->vnext) CFRelease(f->vnext);
    f->vnext = NULL;
    free(f->pend);
    f->pend = NULL;
    f->pend_cap = f->pend_len = f->pend_at = 0;
    f->vtrack = f->atrack = nil;
    f->asset = nil;
}

/* The picture's rate, its size (that of the first picture the decoder gives: a track's natural size is the size it is
   shown at, which may not be the size it is decoded to), and that first picture, kept for the first read. */
static BOOL open_picture(MGFilm *f)
{
    float fps = f->vtrack.nominalFrameRate;
    CVImageBufferRef pb;
    BOOL failed = NO;
    if (fps > 0.5f && fps <= 240.f) {
        int num = (int)(fps * 1000.f + 0.5f), den = 1000, a = num, b = den;
        while (b) {
            int t = a % b;
            a = b;
            b = t;
        }
        f->fps_num = num / a;
        f->fps_den = den / a;
    } else {
        f->fps_num = 30;
        f->fps_den = 1;
    }
    f->frame_us = 1000000LL * f->fps_den / f->fps_num;
    if (!start_reader(f, YES, 0)) return NO;
    f->vnext = next_picture(f, &failed);
    pb = f->vnext ? CMSampleBufferGetImageBuffer(f->vnext) : NULL;
    if (pb) {
        f->width = (int)CVPixelBufferGetWidth(pb);
        f->height = (int)CVPixelBufferGetHeight(pb);
    } else if (!failed) {
        /* A track with no picture in it: what it says, and the first read is the end. */
        CGSize size = f->vtrack.naturalSize;
        f->width = (int)(size.width + 0.5f);
        f->height = (int)(size.height + 0.5f);
    } else {
        MGLog(@"media: %@: its picture cannot be decoded", f->name);
        return NO;
    }
    if (f->width <= 0 || f->height <= 0 || f->width > MAX_SIDE || f->height > MAX_SIDE) {
        MGLog(@"media: %@: a picture of %dx%d cannot be played", f->name, f->width, f->height);
        return NO;
    }
    return YES;
}

/* The sound's rate and channels, from the first block the reader gives, which is kept for the first read. */
static BOOL open_sound(MGFilm *f)
{
    const AudioStreamBasicDescription *got;
    CMSampleBufferRef s;
    BOOL failed = NO;
    f->asettings = sound_settings(0, 0);
    if (!start_reader(f, NO, 0)) {
        /* An output that wants the rate and the channels said: the track's own, two channels at most (more would want a
           channel layout said as well). */
        NSArray *descs = f->atrack.formatDescriptions;
        const AudioStreamBasicDescription *src =
            descs.count ? CMAudioFormatDescriptionGetStreamBasicDescription((__bridge CMAudioFormatDescriptionRef)descs[0]) : NULL;
        if (!src || src->mSampleRate < 1000 || !src->mChannelsPerFrame) return NO;
        f->asettings = sound_settings((int)(src->mSampleRate + 0.5), src->mChannelsPerFrame > 1 ? 2 : 1);
        if (!start_reader(f, NO, 0)) return NO;
    }
    s = next_sound(f, &failed);
    if (!s) {
        MGLog(@"media: %@: %@", f->name, failed ? @"its sound cannot be decoded" : @"its sound track is empty");
        return NO;
    }
    got = CMAudioFormatDescriptionGetStreamBasicDescription(CMSampleBufferGetFormatDescription(s));
    if (!got || got->mFormatID != kAudioFormatLinearPCM || got->mBitsPerChannel != 16 ||
        (got->mFormatFlags & (kAudioFormatFlagIsFloat | kAudioFormatFlagIsBigEndian | kAudioFormatFlagIsNonInterleaved)) ||
        got->mChannelsPerFrame < 1 || got->mChannelsPerFrame > MAX_CHANNELS || got->mSampleRate < 1000 || got->mSampleRate > 384000) {
        MGLog(@"media: %@: its sound does not come out as interleaved 16-bit PCM (%u bits, %.0f Hz, %u channels, flags 0x%x)", f->name,
              got ? (unsigned)got->mBitsPerChannel : 0, got ? got->mSampleRate : 0.0, got ? (unsigned)got->mChannelsPerFrame : 0,
              got ? (unsigned)got->mFormatFlags : 0);
        CFRelease(s);
        return NO;
    }
    f->rate = (int)(got->mSampleRate + 0.5);
    f->channels = (int)got->mChannelsPerFrame;
    take_sound(f, s);
    CFRelease(s);
    return YES;
}

/* Nil, and why in the log, when iOS cannot play the file. A file with no picture (an MP3, an M4A: what a Java app's
   MediaPlayer and SoundPool hand over) is opened for its sound alone, as megler_media_host allows; a picture that is
   there and cannot be decoded is a film that cannot be played. */
static MGFilm *film_open(const char *path)
{
    MGFilm *f = [MGFilm new];
    NSString *file = [[NSFileManager defaultManager] stringWithFileSystemRepresentation:path length:strlen(path)];
    dispatch_semaphore_t loaded = dispatch_semaphore_create(0);
    NSError *err = nil;
    NSArray *tracks;
    f->name = file.lastPathComponent;
    f->vlast_us = f->vskip_us = f->askip_us = f->aread_us = NO_TIME;
    /* Precise: the core counts a film's samples from its duration, and a seek is to an exact time. */
    f->asset = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:file] options:@{ AVURLAssetPreferPreciseDurationAndTimingKey: @YES }];
    /* Loaded before anything is asked of it, so that a file iOS cannot read says why. */
    [f->asset loadValuesAsynchronouslyForKeys:@[ @"tracks", @"duration" ] completionHandler:^{
        dispatch_semaphore_signal(loaded);
    }];
    if (dispatch_semaphore_wait(loaded, dispatch_time(DISPATCH_TIME_NOW, (int64_t)20 * (int64_t)NSEC_PER_SEC))) {
        MGLog(@"media: %@: iOS did not read it within 20 seconds", f->name);
        return nil;
    }
    if ([f->asset statusOfValueForKey:@"tracks" error:&err] != AVKeyValueStatusLoaded) {
        MGLog(@"media: %@: iOS cannot read it (%@)", f->name, err.localizedDescription);
        return nil;
    }
    tracks = [f->asset tracksWithMediaType:AVMediaTypeVideo];
    f->vtrack = tracks.count ? tracks[0] : nil;
    tracks = [f->asset tracksWithMediaType:AVMediaTypeAudio];
    f->atrack = tracks.count ? tracks[0] : nil;
    f->duration_us = us_of(f->asset.duration);
    if (f->duration_us == NO_TIME || f->duration_us < 0) f->duration_us = 0;
    if (!f->duration_us)
        for (AVAssetTrack *t in f->asset.tracks) {
            int64_t end = us_of(CMTimeRangeGetEnd(t.timeRange));
            if (end != NO_TIME && end > f->duration_us) f->duration_us = end;
        }
    if (f->vtrack && !open_picture(f)) {
        film_close(f);
        return nil;
    }
    if (f->atrack && !open_sound(f)) {
        stop_reader(f, NO);
        f->atrack = nil;
        f->rate = f->channels = 0;
        f->pend_len = f->pend_at = 0;
        if (f->vtrack) MGLog(@"media: %@: the film plays without sound", f->name);
    }
    if (!f->vtrack && !f->atrack) {
        MGLog(@"media: %@: neither a picture nor sound that iOS can decode", f->name);
        film_close(f);
        return nil;
    }
    f->at_us = 0;
    f->untouched = YES;
    f->queue = dispatch_queue_create("megler.media", DISPATCH_QUEUE_SERIAL);
    /* A film's pictures and sound are wanted on time. */
    dispatch_set_target_queue(f->queue, dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_HIGH, 0));
    if (f->vtrack)
        MGLog(@"media: %@: a film of %dx%d, %d/%d frames a second, sound %d Hz in %d channels, %lld ms", f->name, f->width, f->height,
              f->fps_num, f->fps_den, f->rate, f->channels, (long long)(f->duration_us / 1000));
    else
        MGLog(@"media: %@: sound alone, %d Hz in %d channels, %lld ms", f->name, f->rate, f->channels, (long long)(f->duration_us / 1000));
    return f;
}

/* One row-ordered copy of the picture into the core's RGBA, width * height * 4, top row first. A picture of another
   size than the first (the stream changed it) is cut, or put at the top left on black. */
static BOOL copy_picture(MGFilm *f, CVImageBufferRef pb, uint8_t *rgba)
{
    size_t row = (size_t)f->width * 4, w, h, stride, y;
    const uint8_t *base;
    if (!pb || CVPixelBufferGetPixelFormatType(pb) != kCVPixelFormatType_32BGRA || CVPixelBufferIsPlanar(pb)) {
        MGLog(@"media: %@: the decoder gave a picture that is not BGRA", f->name);
        return NO;
    }
    if (CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) return NO;
    base = (const uint8_t *)CVPixelBufferGetBaseAddress(pb);
    w = MIN(CVPixelBufferGetWidth(pb), (size_t)f->width);
    h = MIN(CVPixelBufferGetHeight(pb), (size_t)f->height);
    stride = CVPixelBufferGetBytesPerRow(pb);
    if (base) {
        if (w < (size_t)f->width || h < (size_t)f->height) memset(rgba, 0, row * (size_t)f->height);
        for (y = 0; y < h; y++) bgra_to_rgba(base + y * stride, rgba + y * row, w);
    }
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    return base != NULL;
}

/* 1 and the next picture, 0 at the end, -1 when it cannot be decoded. */
static int read_picture(MGFilm *f, uint8_t *rgba, int64_t *time_us)
{
    CMSampleBufferRef s;
    BOOL failed = NO, copied;
    int64_t t;
    if (!f->vtrack || f->vended) return 0;     /* sound alone, or sought to the end */
    f->untouched = NO;
    s = f->vnext;
    f->vnext = NULL;
    if (!s) s = next_picture(f, &failed);
    if (!s) {
        if (failed) MGLog(@"media: %@: the picture's decoder failed after %u pictures", f->name, f->pictures);
        return failed ? -1 : 0;
    }
    t = us_of(CMSampleBufferGetPresentationTimeStamp(s));
    if (t == NO_TIME) t = f->vlast_us != NO_TIME ? f->vlast_us + f->frame_us : f->at_us;
    copied = copy_picture(f, CMSampleBufferGetImageBuffer(s), rgba);
    CFRelease(s);
    if (!copied) return -1;
    if (f->pictures++ == 0) MGLog(@"media: %@: the first picture, at %lld ms", f->name, (long long)(t / 1000));
    f->vlast_us = t;
    *time_us = t;
    return 1;
}

/* How many frames of sound were written (up to `max_frames`), 0 at the end, -1 when it cannot be decoded. */
static int read_sound(MGFilm *f, int16_t *out, int max_frames, int64_t *time_us)
{
    size_t want, frames;
    if (!f->atrack || max_frames <= 0) return 0;
    f->untouched = NO;
    want = (size_t)max_frames * (size_t)f->channels;
    while (f->pend_len - f->pend_at < want && !f->aended) {
        BOOL failed = NO;
        CMSampleBufferRef s = next_sound(f, &failed);
        if (!s) {
            f->aended = YES;
            f->afailed = failed;
            if (failed) MGLog(@"media: %@: the sound's decoder failed", f->name);
            break;
        }
        take_sound(f, s);
        CFRelease(s);
    }
    frames = MIN(want, f->pend_len - f->pend_at) / (size_t)f->channels;
    if (!frames) return f->afailed ? -1 : 0;
    memcpy(out, f->pend + f->pend_at, frames * (size_t)f->channels * 2);
    *time_us = f->pend_us;
    f->pend_at += frames * (size_t)f->channels;
    f->pend_us += (int64_t)frames * 1000000 / f->rate;
    return (int)frames;
}

static bool film_seek(MGFilm *f, int64_t us)
{
    BOOL ok = YES;
    if (us < 0) us = 0;
    /* Where the readers already are, with nothing taken from them (an engine seeks to 0 before it starts): kept, and
       with them the first picture and sound read at open. */
    if (f->untouched && us == f->at_us) return true;
    if (f->vnext) CFRelease(f->vnext);
    f->vnext = NULL;
    f->pend_at = f->pend_len = 0;
    f->aended = f->afailed = f->vended = NO;
    f->vlast_us = f->aread_us = NO_TIME;
    f->vskip_us = f->askip_us = us > 0 ? us : NO_TIME;
    f->vrestarts = f->arestarts = 0;
    f->at_us = us;
    if (f->duration_us > 0 && us >= f->duration_us) {
        /* Past the end: a reader of nothing would not start, which would read as a failure. Both just end. */
        stop_reader(f, YES);
        stop_reader(f, NO);
        f->vended = f->aended = YES;
        f->untouched = YES;
        return true;
    }
    if (f->vtrack) ok = start_reader(f, YES, us);
    if (f->atrack) {
        BOOL sound = start_reader(f, NO, us);
        if (!f->vtrack) ok = sound;
    }
    f->untouched = ok;
    if (!ok) MGLog(@"media: %@: the film would not go to %lld ms", f->name, (long long)(us / 1000));
    return ok;
}

/* ------------------------------------------------------------- the host */

static void *media_open(void *user, const char *path, megler_media_info *info)
{
    __block void *handle = NULL;
    if (!path || !path[0] || !info) return NULL;
    @autoreleasepool {
        run_on(dispatch_get_global_queue(DISPATCH_QUEUE_PRIORITY_HIGH, 0), ^{
            MGFilm *f = film_open(path);
            if (!f) return;
            info->width = f->vtrack ? f->width : 0;
            info->height = f->vtrack ? f->height : 0;
            info->frame_rate_num = f->vtrack ? f->fps_num : 0;
            info->frame_rate_den = f->vtrack ? f->fps_den : 0;
            info->sample_rate = f->rate;
            info->channels = f->channels;
            info->duration_us = f->duration_us;
            handle = (__bridge_retained void *)f;
        });
    }
    return handle;
}

static int media_read_video(void *user, void *media, uint8_t *rgba, int64_t *time_us)
{
    __block int got = -1;
    if (!media || !rgba || !time_us) return -1;
    @autoreleasepool {
        MGFilm *f = (__bridge MGFilm *)media;
        run_on(f->queue, ^{ got = read_picture(f, rgba, time_us); });
    }
    return got;
}

static int media_read_audio(void *user, void *media, int16_t *samples, int max_frames, int64_t *time_us)
{
    __block int got = -1;
    if (!media || !samples || !time_us) return -1;
    @autoreleasepool {
        MGFilm *f = (__bridge MGFilm *)media;
        run_on(f->queue, ^{ got = read_sound(f, samples, max_frames, time_us); });
    }
    return got;
}

static bool media_seek(void *user, void *media, int64_t time_us)
{
    __block bool ok = false;
    if (!media) return false;
    @autoreleasepool {
        MGFilm *f = (__bridge MGFilm *)media;
        run_on(f->queue, ^{ ok = film_seek(f, time_us); });
    }
    return ok;
}

static void media_close(void *user, void *media)
{
    if (!media) return;
    @autoreleasepool {
        /* The readers are let go of where they were used; the film itself when the last reference goes. */
        MGFilm *f = (__bridge_transfer MGFilm *)media;
        run_on(f->queue, ^{ film_close(f); });
    }
}

megler_media_host MGMediaHost(void)
{
    megler_media_host h;
    memset(&h, 0, sizeof(h));
    h.open = media_open;
    h.read_video = media_read_video;
    h.read_audio = media_read_audio;
    h.seek = media_seek;
    h.close = media_close;
    return h;
}
