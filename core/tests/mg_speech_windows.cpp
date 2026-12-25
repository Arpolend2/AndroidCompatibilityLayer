// The test program's way to the shell's speech synthesis: megler_speech_host as app/Megler/player/SpeechHost.cpp implements
// it over Windows.Media.SpeechSynthesis, for mg_tests --speech-windows (mg_tests_main.c), which has this PC's voices speak
// the SSML Megler's engine makes (megler/Speech.java) and checks what comes back.
//
// What that shows: the host's own work -- Windows' voices listed, the SSML Windows takes (its <prosody> rate and pitch, its
// <mark>s), the stream read and its WAV turned into samples, the marks as frames, a synthesis stopped -- against this PC's
// Windows. A PC without voices says so.
//
// Only tools/build-tests.sh win builds this file, with SpeechHost.cpp itself; the shell's log it writes to is stood in for by
// mg_storage_windows.cpp.
#include "pch.h"

#include "player/SpeechHost.h"

#include <cstdio>

extern "C" {

const megler_speech_host* mg_speech_windows_host(void) {
    static megler_speech_host host;
    host = megler::app::SpeechHost::shared().callbacks();
    return &host;
}

/// Windows' voices, in a line.
void mg_speech_windows_summary(char* out, size_t size) { snprintf(out, size, "%s", megler::app::SpeechHost::shared().summary().c_str()); }

} // extern "C"
