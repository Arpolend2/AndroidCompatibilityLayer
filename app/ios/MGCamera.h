/*
 * The device's cameras for an Android app's android.hardware.Camera (megler_camera_host, megler.h) over AVFoundation:
 * a capture session per camera, its pictures handed over as NV12 by an AVCaptureVideoDataOutput. What
 * Windows.Media.Capture is to Megler on Windows 10 Mobile (app/Megler/player/CameraHost.cpp there).
 *
 * Called by the core (built to Android's calling convention) with 32-bit arguments and pointers only; the pictures and
 * focus's answers go back to it through the aligned trampoline (MGCore.h).
 */
#import <Foundation/Foundation.h>

#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The host for megler_run_config.camera. On the main thread, once the app's surface has the orientation it keeps (the
   player's -start, beside MGAudioHost): how far a camera's pictures are turned is said for the screen as it is then. */
megler_camera_host MGCameraHost(void);

#ifdef __cplusplus
}
#endif
