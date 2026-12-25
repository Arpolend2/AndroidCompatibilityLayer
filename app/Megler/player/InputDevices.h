// The input devices a Java app is told of, as Android lists them (megler_input_device, core/include/megler.h): the PC's (or
// a phone's Bluetooth) keyboard and mouse while Windows says they are there, and game controllers through
// Windows.Gaming.Input -- an Xbox controller and the like as a Gamepad, any other (a DualShock 4, a MOGA in its HID mode) as
// a RawGameController -- whose buttons go to the app as Android's gamepad keys (megler_device_key) and whose sticks,
// triggers and hat as its joystick axes (megler_gamepad_axes), read many times a second while the app runs.
#pragma once

namespace megler::app::inputDevices {

/// UI thread: an app runs. The keyboard and the mouse are said, the controllers looked for and read.
void start();
/// UI thread: the app has ended or the player went. The controllers are read no more.
void stop();
/// A key or a mouse event came from the window: that device is there, whatever Windows' capabilities said (said once).
void keyboardUsed();
void mouseUsed();

} // namespace megler::app::inputDevices
