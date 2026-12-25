/*
 * The phone's picker of files and its camera, for what a Java app asks of Android's documents UI, gallery and camera app
 * (megler_system_host.pick, megler_pick_request):
 *
 *   a photo or a video to take    UIImagePickerController on the camera (the photo library where there is none): a JPEG
 *                                 or the film iOS made, copied into the request's folder.
 *   pictures or films to pick     the photo library (UIImagePickerController, one at a time on iOS 6), where every type
 *                                 the app takes is a picture's or a film's.
 *   any other files               a browser of the app's shared storage, /sdcard -- the device's folders linked there
 *                                 (MGStorage.h) and the layer's own -- files of the types the app takes, one or several.
 *   a folder                      the same browser, folders alone: the answer is the folder's path under /sdcard.
 *
 * One picker at a time; the answer goes to megler_pick_done once, from the main thread.
 */
#include "megler.h"

#ifdef __cplusplus
extern "C" {
#endif

bool MGPick(void *user, const megler_pick_request *request);
/*
 * For a run nobody touches (MGPlayerViewController.m's script): the picker up now answered -- "cancel"; a file by its path
 * under /sdcard, picked; "folder:<path>" (or "folder:." for /sdcard) for a folder asked for; "shoot" for the camera, which
 * takes its picture as if its button were pressed. False where no picker is up to answer so (yet).
 */
#ifdef __OBJC__
#import <Foundation/Foundation.h>
BOOL MGPickerScript(NSString *what);
#endif

#ifdef __cplusplus
}
#endif
