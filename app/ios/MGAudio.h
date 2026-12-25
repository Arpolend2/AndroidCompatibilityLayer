/*
 * The core's sound out of the device's speaker (megler_audio_host): a ring of
 * 16-bit stereo frames that the core's mixer fills and RemoteIO's render
 * callback empties. And the microphone (megler_microphone_host): an
 * AudioQueue's input handed to the core as it fills.
 */
#import <Foundation/Foundation.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The host the core is given; its functions are called on the core's mixer thread. */
megler_audio_host MGAudioHost(void);
/* The microphone for a Java app's AudioRecord; its functions come on the app's threads. */
megler_microphone_host MGMicrophoneHost(void);
/* Interrupted (a call) or back. */
void MGAudioSetPaused(BOOL paused);
/* Whether the sound is a player's, as a Java app's media session says while it plays: then it is iOS's Playback, which goes
   on with the screen locked, the ring switch on silent and Megler in the background (Info.plist's UIBackgroundModes); a
   game's is SoloAmbient, which the ring switch silences, as games' are. */
void MGAudioSetPlayback(BOOL playback);

#ifdef __cplusplus
}
#endif
