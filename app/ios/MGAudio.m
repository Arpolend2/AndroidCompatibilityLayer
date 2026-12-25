/*
 * Sound: the core mixes everything the app plays into 16-bit stereo and hands
 * it over ten milliseconds at a time (megler_audio_host.write); RemoteIO, the
 * output unit, asks for what to play on a real-time thread of its own.
 * Between them a ring of frames. The writer waits while more than about 50 ms
 * is queued, which is how the core's mixer is paced; the render callback
 * never waits and plays silence when the ring is empty.
 */
#import "MGAudio.h"

#import <AudioToolbox/AudioToolbox.h>
#import <AVFoundation/AVFoundation.h>

#include <pthread.h>

#import "MGCore.h"

#define RING_FRAMES 16384               /* a power of two; about 370 ms at 44.1 kHz */

static int16_t g_ring[RING_FRAMES * 2];
static volatile uint32_t g_head, g_tail;     /* frames written, frames played: they only grow */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_room = PTHREAD_COND_INITIALIZER;
static AudioUnit g_unit;
static int g_rate;
static uint32_t g_max_queued;
static volatile BOOL g_paused;
static BOOL g_playback;

static OSStatus render(void *user, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *time, UInt32 bus, UInt32 frames,
                       AudioBufferList *out)
{
    int16_t *dst = (int16_t *)out->mBuffers[0].mData;
    uint32_t have = g_head - g_tail, n = frames < have ? frames : have, i;
    (void)user; (void)flags; (void)time; (void)bus;
    for (i = 0; i < n; i++) {
        uint32_t at = (g_tail + i) & (RING_FRAMES - 1);
        dst[2 * i] = g_ring[2 * at];
        dst[2 * i + 1] = g_ring[2 * at + 1];
    }
    if (n < frames) memset(dst + 2 * n, 0, (frames - n) * 4);
    __sync_synchronize();
    g_tail += n;
    pthread_mutex_lock(&g_lock);
    pthread_cond_signal(&g_room);
    pthread_mutex_unlock(&g_lock);
    return noErr;
}

static void category_apply(void);

static bool audio_open(void *user, int rate)
{
    AudioComponentDescription desc = { kAudioUnitType_Output, kAudioUnitSubType_RemoteIO, kAudioUnitManufacturer_Apple, 0, 0 };
    AudioComponent comp;
    AudioStreamBasicDescription fmt;
    AURenderCallbackStruct cb = { render, NULL };
    OSStatus st;
    (void)user;
    category_apply();
    comp = AudioComponentFindNext(NULL, &desc);
    if (!comp || AudioComponentInstanceNew(comp, &g_unit) != noErr) {
        MGLog(@"audio: no RemoteIO unit");
        return false;
    }
    memset(&fmt, 0, sizeof(fmt));
    fmt.mSampleRate = rate;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
    fmt.mBytesPerPacket = 4;
    fmt.mFramesPerPacket = 1;
    fmt.mBytesPerFrame = 4;
    fmt.mChannelsPerFrame = 2;
    fmt.mBitsPerChannel = 16;
    st = AudioUnitSetProperty(g_unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &fmt, sizeof(fmt));
    if (st == noErr) st = AudioUnitSetProperty(g_unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof(cb));
    if (st == noErr) st = AudioUnitInitialize(g_unit);
    if (st == noErr) st = AudioOutputUnitStart(g_unit);
    if (st != noErr) {
        MGLog(@"audio: RemoteIO refused 16-bit stereo at %d Hz (OSStatus %d)", rate, (int)st);
        AudioComponentInstanceDispose(g_unit);
        g_unit = NULL;
        return false;
    }
    g_rate = rate;
    g_max_queued = (uint32_t)rate / 20;
    MGLog(@"audio: RemoteIO plays 16-bit stereo at %d Hz", rate);
    return true;
}

static void audio_write(void *user, const int16_t *samples, int frames)
{
    int done = 0;
    (void)user;
    while (done < frames) {
        uint32_t room, n, i;
        pthread_mutex_lock(&g_lock);
        while (g_unit && !g_paused && g_head - g_tail > g_max_queued) {
            struct timespec ts = { 0, 20 * 1000 * 1000 };
            pthread_cond_timedwait_relative_np(&g_room, &g_lock, &ts);
        }
        pthread_mutex_unlock(&g_lock);
        if (g_paused) {
            /* Nobody plays: the mixer is held at real time so that the app's sounds do not race ahead. */
            usleep((useconds_t)((frames - done) * 1000000ull / (unsigned)(g_rate ? g_rate : 44100)));
            return;
        }
        room = RING_FRAMES - (g_head - g_tail);
        n = (uint32_t)(frames - done) < room ? (uint32_t)(frames - done) : room;
        for (i = 0; i < n; i++) {
            uint32_t at = (g_head + i) & (RING_FRAMES - 1);
            g_ring[2 * at] = samples[2 * (done + (int)i)];
            g_ring[2 * at + 1] = samples[2 * (done + (int)i) + 1];
        }
        __sync_synchronize();
        g_head += n;
        done += (int)n;
    }
}

megler_audio_host MGAudioHost(void)
{
    megler_audio_host h;
    memset(&h, 0, sizeof(h));
    h.open = audio_open;
    h.write = audio_write;
    return h;
}

static BOOL g_recording;

/* The session's category: PlayAndRecord while the microphone is heard (its sound out of the speaker, not the receiver), else
   a player's Playback or a game's SoloAmbient. */
static void category_apply(void)
{
    AVAudioSession *session = [AVAudioSession sharedInstance];
    if (g_recording) [session setCategory:AVAudioSessionCategoryPlayAndRecord withOptions:AVAudioSessionCategoryOptionDefaultToSpeaker error:NULL];
    else [session setCategory:g_playback ? AVAudioSessionCategoryPlayback : AVAudioSessionCategorySoloAmbient error:NULL];
    [session setActive:YES error:NULL];
}

void MGAudioSetPlayback(BOOL playback)
{
    if (g_playback == playback) return;
    g_playback = playback;
    category_apply();
    MGLog(@"audio: %@", playback ? @"a player's sound (Playback): it goes on in the background" : @"a game's sound (SoloAmbient)");
}

void MGAudioSetPaused(BOOL paused)
{
    g_paused = paused;
    if (!g_unit) return;
    if (paused) AudioOutputUnitStop(g_unit);
    else AudioOutputUnitStart(g_unit);
}

/*
 * The microphone (megler_microphone_host): an AudioQueue's input, 16-bit PCM at the rate and in the channels the app asked
 * for -- iOS's converter makes them of the microphone's own -- in buffers of 20 ms that its own thread hands to the core
 * (megler_microphone_push) as they fill. The session is PlayAndRecord meanwhile. iOS 6 asks the user nothing; a later iOS
 * asks the first time, and gives silence until it is allowed.
 */
enum { MIC_BUFFERS = 3 };
static AudioQueueRef g_mic;
static volatile BOOL g_mic_on;
static pthread_mutex_t g_mic_lock = PTHREAD_MUTEX_INITIALIZER;

static void mic_heard(void *user, AudioQueueRef q, AudioQueueBufferRef b, const AudioTimeStamp *time, UInt32 packets,
                      const AudioStreamPacketDescription *desc)
{
    int channels = (int)(intptr_t)user;
    (void)time; (void)desc;
    if (!g_mic_on) return;
    if (b->mAudioDataByteSize) MGCALL2(megler_microphone_push, b->mAudioData, (int)(b->mAudioDataByteSize / (2u * (unsigned)channels)));
    AudioQueueEnqueueBuffer(q, b, 0, NULL);
}

static void mic_stop_locked(void)
{
    if (!g_mic) return;
    g_mic_on = NO;
    AudioQueueStop(g_mic, true);
    AudioQueueDispose(g_mic, true);
    g_mic = NULL;
}

static bool mic_start(void *user, int rate, int channels)
{
    AudioStreamBasicDescription fmt;
    OSStatus st;
    UInt32 bytes;
    int i;
    (void)user;
    if (channels < 1 || channels > 2 || rate <= 0) return false;
    pthread_mutex_lock(&g_mic_lock);
    mic_stop_locked();
    /* (On the app's thread: AVAudioSession takes any; the main thread may be waiting for this one.) */
    g_recording = YES;
    category_apply();
    if (![AVAudioSession sharedInstance].inputAvailable) {
        MGLog(@"microphone: the device has none");
        st = -1;
    } else {
        memset(&fmt, 0, sizeof(fmt));
        fmt.mSampleRate = rate;
        fmt.mFormatID = kAudioFormatLinearPCM;
        fmt.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
        fmt.mChannelsPerFrame = (UInt32)channels;
        fmt.mBitsPerChannel = 16;
        fmt.mBytesPerFrame = fmt.mBytesPerPacket = 2u * (UInt32)channels;
        fmt.mFramesPerPacket = 1;
        st = AudioQueueNewInput(&fmt, mic_heard, (void *)(intptr_t)channels, NULL, kCFRunLoopCommonModes, 0, &g_mic);
        bytes = (UInt32)(rate / 50) * fmt.mBytesPerFrame;
        for (i = 0; st == noErr && i < MIC_BUFFERS; i++) {
            AudioQueueBufferRef b;
            st = AudioQueueAllocateBuffer(g_mic, bytes, &b);
            if (st == noErr) st = AudioQueueEnqueueBuffer(g_mic, b, 0, NULL);
        }
        if (st == noErr) {
            g_mic_on = YES;
            st = AudioQueueStart(g_mic, NULL);
        }
        if (st != noErr) {
            MGLog(@"microphone: iOS refused 16-bit PCM at %d Hz in %d channel(s) (OSStatus %d)", rate, channels, (int)st);
            if (g_mic) AudioQueueDispose(g_mic, true);
            g_mic = NULL;
            g_mic_on = NO;
        } else {
            MGLog(@"microphone: heard as 16-bit PCM at %d Hz in %d channel(s)", rate, channels);
        }
    }
    if (st != noErr) {
        g_recording = NO;
        category_apply();
    }
    pthread_mutex_unlock(&g_mic_lock);
    return st == noErr;
}

static void mic_stop(void *user)
{
    (void)user;
    pthread_mutex_lock(&g_mic_lock);
    mic_stop_locked();
    g_recording = NO;
    category_apply();
    pthread_mutex_unlock(&g_mic_lock);
    MGLog(@"microphone: stopped");
}

megler_microphone_host MGMicrophoneHost(void)
{
    megler_microphone_host h;
    memset(&h, 0, sizeof(h));
    h.start = mic_start;
    h.stop = mic_stop;
    return h;
}
