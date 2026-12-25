/*
 * The touch keyboard for a Java app's text fields (megler_keyboard_host, megler.h): iOS's keyboard is Android's.
 *
 * A view of the player's that takes the keyboard's keys (UIKeyInput) and passes them on: text as megler_text_commit,
 * Backspace and Return as megler_text_key. It becomes the first responder when the app asks for the keyboard and lets it
 * go when the app asks it away; when the user puts the keyboard away themselves, the app is told (megler_keyboard_closed).
 * How much of the screen the keyboard covers goes to the core as megler_keyboard_height, in the surface's pixels.
 */
#import <UIKit/UIKit.h>

#include "megler.h"

@interface MGKeyboard : UIView <UIKeyInput>
/* The host the core is given; its calls come on the app's thread and are carried out on the main thread. */
- (megler_keyboard_host)host;
/* Whether the keyboard is up: then Android's Back puts it away instead of going to the app. */
@property (nonatomic, readonly) BOOL up;
/* Puts the keyboard away as the user would (Back while it is up). */
- (void)close;
@end
