// A diagnosis asked for over USB alone, for a phone on a PC without the Device Portal: the owner makes the folder
// Pictures\Megler\diag\<name> on the phone (MTP shows Pictures to any PC), <name> the Android package of an app's own
// package or "megler" for Megler's. Then:
//   - the names of the files in its "flags" folder are this package's flags (LocalState\flags, core: mg_flag), put there
//     before the app runs, and taken away again once the folder no longer names them (LocalState\flags-from-pictures.txt
//     says which were put there so; a flag set through the portal is left alone);
//   - the names of the files in its "flags-off" folder are flags taken away before the app runs, whoever put them there --
//     the portal too, where the phone went to a PC without it with a diagnosis's flag still set (Sberbank Online's
//     gfx-text-outline, 0.1.0.792);
//   - the package's log (LocalState\megler.log, and megler.prev.log once) is copied into the folder every 10 s and when
//     the app is suspended, for the PC to copy off over MTP; and so are the pictures the flag trace-views saves in an app's
//     files (screen-N.png, window-I-N.png), each new or changed one once, and Mesa's own logs the flag mesa-diag has its
//     driver write beside megler.log (fdkmt.log, fd_egl_share.log, and with mesa-env-FDKMT_DUMP_HANG=1 the hung GPU's
//     fdkmt_hang_1.bin and fdkmt_hang_2.bin) and the D3DKMT core's bring-up journal of a GPU it was never verified on
//     (fdkmt-steps.txt, fdkmt-steps.prev.txt, fdkmt-submit-<n>.bin), each again when it has changed;
//   - the files of its newest folder mesa-<n> (the largest n) are copied into LocalState\mesa before the app runs, once:
//     Mesa's DLLs that the flag mesa-local has the app load instead of its package's (core/src/ndk/mg_egl.c).
// Nothing is done where the folder is not there. A Lumia 650's owner moved the phone to a PC without the portal while its
// TikTok Lite was being diagnosed (package 626).
//
// And in Megler's own package, the testers' list Pictures\Megler\diag\update-after.txt (shell/AfterUpdate.h): the apps Megler
// updates by itself after a Megler update, read once a run by start's thread whether or not a folder asks for a diagnosis.
#pragma once

#include <string>

namespace megler::app::picturesDiag {

/// The testers' list as start's thread found it: not looked at yet (or in an app's own package), not there, or read.
enum class List { unread, none, read };
/// Which, and the list's text when read (UTF-8 as the file has it). Any thread.
List updateList(std::string* text = nullptr);

/// Looks for the folder and puts the flags in place on a thread of its own; once a run. From OnLaunched.
void start();
/// Until start's thread has put the flags in place (at most 5 s; start() first if it was not called): before the app's run
/// reads them (player/Session.cpp). Off the UI thread.
void waitForFlags();
/// The log copied now, waited for 2 s at most: as the app is suspended. Nothing where no folder asked for it.
void exportNow();

} // namespace megler::app::picturesDiag
