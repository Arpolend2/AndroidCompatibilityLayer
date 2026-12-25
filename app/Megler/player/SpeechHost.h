// The phone's speech synthesis for an Android app's TextToSpeech: megler_speech_host (core/include/megler.h) over
// Windows.Media.SpeechSynthesis. The framework keeps Android's side (megler/Speech.java: the engine every app's TextToSpeech
// binds, its languages, the SSML of an utterance with its rate, pitch and word marks, the sound handed to the app's own
// AudioTrack); this speaks with Windows' voices:
//
//   voices   SpeechSynthesizer.AllVoices: each voice's Id, DisplayName, Language and Gender, and which is DefaultVoice (the
//            one Windows' speech settings chose). A phone has the voices of its speech languages; a PC its own.
//   speak    the voice of that id set on a SpeechSynthesizer, SynthesizeSsmlToStreamAsync of the SSML, and the stream read
//            whole: a WAV, whose PCM is handed over as 16-bit samples (8-bit and float ones turned into them), and its
//            Markers -- one for each <mark> of the SSML, at its time -- as frames of that sound. Windows makes all of an
//            utterance before it hands any of it over, so the framework asks for a sentence or so at a time.
//   stop     the synthesis that runs cancelled (IAsyncOperation.Cancel, from a thread of its own): speak says STOPPED.
//
// Only what Windows 10 Mobile's SDK has (10240's): the rate and the pitch come in the SSML's <prosody>, not by
// SpeechSynthesizer.Options, which a phone has not. The core's calls come on the app's threads; what needs WinRT runs on
// this host's own thread of the multithreaded apartment while the caller waits. The log says the voices once, and a
// synthesis Windows refuses.
//
// One SpeechHost serves the process: shared().
#pragma once

#include "megler.h"

#include <string>

namespace megler::app {

class SpeechHost {
public:
    static SpeechHost& shared();
    SpeechHost(const SpeechHost&) = delete;
    SpeechHost& operator=(const SpeechHost&) = delete;

    /// The callbacks for megler_run_config.speech, with this as their user.
    megler_speech_host callbacks();
    /// Windows' voices, in a line.
    std::string summary();

private:
    SpeechHost() = default;
};

} // namespace megler::app
