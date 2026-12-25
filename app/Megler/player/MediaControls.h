// The system media controls (Windows.Media.SystemMediaTransportControls) for a Java app: the play, pause, next and
// previous of the lock screen and of the volume flyout, sent to the app as Android's media keys, and what the app's
// media session says it plays (megler_media_session_host, core/include/megler.h): its state, title, artist and art.
//
// Windows keeps an app's sound going while it is in the background only when the app has the backgroundMediaPlayback
// capability (Package.appxmanifest) and, for sound that is not Windows' own MediaPlayer's, has play and pause on in these
// controls and answers their presses. So they are on for as long as a Java app runs. An app that says nothing through a
// media session is shown playing while it is heard (heard()).
//
// Which controls: the window's (GetForCurrentView) while the app's sound goes through XAudio2, and Windows.Media's player's
// own (MediaPlayer.SystemMediaTransportControls) once a media app's sound goes through the player (player/AudioHost.h,
// usePlayerControls), the window's then turned off. A player whose automatic integration is off (its CommandManager) is
// to have its own controls driven by hand, Microsoft's documents say, and those are what Windows ties to the sound it
// plays. Until 0.1.0.895 the window's were driven alongside the player's, untouched: on an HP Elite x3 Spotify, playing
// through the player, was suspended five seconds after the screen was locked, and the lock screen showed no track. Each
// switch tells the controls taken everything again: the buttons, the state, the title, the artist and the picture. The
// flag smtc-view keeps the window's controls throughout, as before.
#pragma once

#include "megler.h"

#include <winrt/Windows.Media.h>

#include <string>

namespace megler::app::mediaControls {

/// UI thread: a Java app runs. The controls are on, play and pause among them.
void start();
/// UI thread: the app has ended. The controls are off.
void stop();
/// UI thread, a few times a second while the app runs: whether it was heard just now. Decides what the controls show
/// until the app's media session says it itself.
void heard(bool audible);

/// Any thread: the controls of the player that now plays the app's sound (player/AudioHost.cpp, MediaOut), or nullptr when
/// it is gone. The UI thread takes the latest said, once it comes to it.
void usePlayerControls(winrt::Windows::Media::SystemMediaTransportControls const& controls);

/// Any thread: which controls are the app's and what they show, a phrase for the log.
std::string describe();

/// The callbacks for megler_run_config.media_session.
megler_media_session_host callbacks();

} // namespace megler::app::mediaControls
