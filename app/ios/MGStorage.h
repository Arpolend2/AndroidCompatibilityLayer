#import <Foundation/Foundation.h>

#include "megler.h"

/*
 * The device's own folders in an Android app's shared storage (megler_storage_host): /sdcard/DCIM is the camera roll's
 * folder, to read; /sdcard/Download, Documents, Music, Movies and Pictures are folders of those names in
 * /var/mobile/Media/Megler, beside the APKs, where iFunBox, iTools and Filza reach them. The flag no-links leaves them
 * all out: the layer's own folders stand there then.
 */
megler_storage_host MGStorageHost(void);
/* The links, for Settings: @[name in /sdcard, the folder, writable (NSNumber)] each. */
NSArray *MGStorageLinks(void);
