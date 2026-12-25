// Pictures of Megler's own screens, for looking at them from the PC: the auto run's screenshots (auto/AutoRun.cpp) are of
// an app's surface, and the shell's XAML is not in them.
//
// Driven by flag files in LocalState\flags, as the other switches are (tools/phone-flags.py); only their names are read.
// Each is acted on once, when it is first seen, and then removed: one left there would act again whenever Megler starts.
// A new name asks again:
//   ui-shot-<name>          a picture of the window as it is now: LocalState\shot-ui-<name>.bmp (tools/phone.py shots)
//   ui-tab-<name>-<n>       the tab n (0 Library, 1 Device, 2 Log, 3 Settings)
//   ui-open-<name>-<n>      the library's app number n (from 0), its page
//   ui-back-<name>          Back, as the phone's button (an app on its first screen goes to the back with it, as on
//                           Android 12: only the button has Windows take the window away then; ui-quit closes it)
//   ui-quit-<name>          the running app stopped as its Quit stops it, and Megler closed once it has ended
//   ui-dialog-<name>-<n>    the dialog up now answered with its button n, from the left (Google Play's question: 0 microG, 1 Google Play)
//   ui-update-all           Update All (ui/SeparateApps.h): each app package made by another Megler made and installed again
//   ui-update-<package>     the same for the one app of that Android package (ui-update-com.here.app.maps), outdated or not
//   ui-gles-<package>-<g>   that app's own Graphics set to g (mesa, angle, or default: Megler's), as its Settings set it;
//                           ui-update-<package> then makes its package again for it
//   ui-rescan-library       the library rescanned (Settings › Apps' Storage › Rescan the Library): the installed apps it lacks added
//   ui-uninstall-<package>  that app's package uninstalled, as its page's Uninstall does once asked (its APK into the library first)
//   ui-probe-breakpoints    whether the system stops a thread at a hardware breakpoint (megler_probe_breakpoints), in the log
//   ui-stacks-<n>           where every thread of the running app is now, in the log once: each Java thread's stack and each
//                           native thread's place (megler_say_stacks) -- for an app that stands still, asked while it does
//   ui-checks-probe-<name>  the Device tab's probe started, as its button starts it: megler-probe.log and megler-probe-steps.log
//                           (the latter written out before each step: the flag probe-cube's draws, which may hang the device)
//   ui-type-<text>          the text typed into the running app's field being edited, each '_' a space (a flag's name has
//                           none) and %XX a byte of its UTF-8, as in a URL, for what a name cannot hold (/ : ? *) and '_'
//                           (%5F): ui-type-never_gonna, ui-type-browserbench.org%2FSpeedometer3.1 (megler_text_commit,
//                           as the keyboard's text goes)
//   ui-enter-<n>            Enter in that field: its action, Search in a search box (megler_text_key)
//   ui-saver, ui-saver-<n>  the screen saver at once, over whatever screen of Megler's is in front (ui/ScreenSaver.h), as
//                           if its minutes without input had passed; ui-back-<n> takes it away, as Back does
//
// Every flag here but the pictures (ui-shot, ui-frame), ui-saver, ui-stacks and the probes stands for the user's doing something: the
// screen saver's time starts again, and a saver that is up goes before the flag is acted on.
#pragma once

namespace megler::app::ui {

class AppShell;

namespace uiShots {

/// UI thread, at every poll: looks for new flags about once a second and does what they say.
void poll(AppShell& shell);

} // namespace uiShots

} // namespace megler::app::ui
