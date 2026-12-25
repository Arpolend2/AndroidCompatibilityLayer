/*
 * Films for the core (megler_media_host) over AVFoundation's AVAssetReader: what an engine plays through libmediandk's
 * AMediaExtractor and AMediaCodec (Unity's VideoPlayer), and the compressed sound a Java app's MediaPlayer and SoundPool
 * hand over. Pictures as RGBA, sound as 16-bit PCM in the file's own rate and channels.
 */
#import <Foundation/Foundation.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The host the core is given; its functions are called on the app's threads and do their work on queues of their own. */
megler_media_host MGMediaHost(void);

#ifdef __cplusplus
}
#endif
