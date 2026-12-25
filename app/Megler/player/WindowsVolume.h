// Windows' volume, which is Android's media volume (megler_set_media_volume, megler.h; android.media.AudioManager): where it
// stands, followed as it moves, and set where an app sets it, so that the phone's volume keys, Windows' own slider and an
// app's swipe or Android's Settings' slider are one volume. Before, Android's was a volume of Megler's own under Windows':
// an app or Android's Settings that left it low left every app quiet, and the phone's keys could not raise it.
//
// What Windows allows, and so which volume is followed (each said in the log once, at the start: "volume:" lines):
//
//   - A PC (and every other Windows but the phone's): the default output's IAudioEndpointVolume, activated through
//     ActivateAudioInterfaceAsync on MediaDevice's default render endpoint -- one of the activations Windows' documentation
//     names "explicitly safe" for a UWP app (no consent, any thread). Its master volume scalar is the position of Windows'
//     own slider, which the volume keys move; it is read, set (SetMasterVolumeLevelScalar, SetMute), and its changes are
//     heard (RegisterControlChangeNotify). Followed again on the new default output when the output changes (AudioHost).
//
//   - Windows 10 Mobile: not the endpoint's volume. There ActivateAudioInterfaceAsync hands IAudioEndpointVolume to the
//     phone's own stand-in (MMDevAPI.dll asks AudiocorePalWp.dll, whose IsUsingActivateAudioInterfacePal says yes, and its
//     ActivateAudioInterfacePal is PhoneAudioSes.dll's ActivateAudioInterface, the Windows Phone 8 way): in the Lumia 650's
//     10586 image every setter of it (SetMasterVolumeLevel[Scalar], SetChannelVolumeLevel[Scalar], SetMute, VolumeStepUp
//     and Down) returns E_ACCESSDENIED, GetMute is always false, and its level is the second of the three volumes the phone's
//     audio policy service (AudioSrvPolicyManager.dll) publishes -- the one PhoneAudio.dll's PhoneAudioGetContextualVolume
//     answers for in a call, in 11 steps: the call's, not media's. The phone's volumes themselves are a Windows Notification
//     Facility state the policy service publishes (WNF state 41821B2C A3BFE075, 32 bytes: the ringer's and notifications'
//     volume, the call's, Media + apps', each 0 to 1 -- the first and last as positions over 45 dB, as the phone's own
//     slider has them), which PhoneAudioSes.dll reads in every app's process and subscribes to: a well-known state (its
//     owner tag "AUD"), whose security descriptor in the phone's SYSTEM hive (Control\Notifications) gives read to the
//     capability every phone app has, ID_CAP_EVERYONE. That state's Media + apps volume is followed, read with
//     RtlQueryWnfStateData and heard with RtlSubscribeWnfStateChangeNotification. Setting it goes to the policy service over
//     RPC (PhoneAudio.dll's PhoneAudioSetContextualVolume, AudioSrvPolicyMgrRpc procedure 14), whose stub asks for
//     ID_CAP_AUDIO_INTERNAL, which the SecurityManager gives no app, developer- or interop-unlocked (WindowsVolume.cpp,
//     PhoneAudio). It is asked all the same, at the start, by setting Media + apps to the level it has: the token's
//     capability and the setter's answer are said in the log, and where the phone takes it (a test package with
//     --capability id_CAP_AUDIO_INTERNAL on a phone whose SecurityManager was changed to grant it), an app's volume is the
//     phone's. Where it does not, an app that lowers its media volume is quieter itself until Windows' volume next moves
//     (AudioManager), and the phone's keys always have the last word.
//
//   - Neither to be had: the media volume is each app's own (AudioManager), at its highest as the app starts.
//
// The endpoint's volume is also asked on the phone, its level, steps and an attempt to set it to the level it has, and its
// notifications counted, all for the log alone: so that one phone's log says what that phone allows. And
// IMMDeviceEnumerator through CoCreateInstanceFromApp, which an app container is not expected to be given, the same way.
//
// The pure parts are here, for the shell's tests (core/tests/mg_shell_windows.cpp, testWindowsVolume).
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace megler::app::windowsVolume {

/// Windows' volume as it is told to the core (megler_set_media_volume): not followed, or where it stands (0 to 1, as
/// Windows' own slider shows it), muted, and whether an app may set it.
struct Reading {
    bool followed = false;
    float level = 0;
    bool muted = false;
    bool settable = false;
    bool operator==(const Reading& o) const {
        return followed == o.followed && (!followed || (level == o.level && muted == o.muted && settable == o.settable));
    }
    bool operator!=(const Reading& o) const { return !(*this == o); }
};

/// Which of Windows' volumes is followed.
enum class Source { none, endpoint, phone };

inline const char* sourceName(Source s) {
    return s == Source::endpoint ? "the default output's endpoint volume" : s == Source::phone ? "the phone's Media + apps volume" : "none";
}

/// A phone's (Windows 10 Mobile) volume (WNF state 41821B2C A3BFE075, 32 bytes): the ringer's and notifications', the call's
/// and Media + apps', each 0 to 1, and the word after them (which volume the phone's keys move now: not used).
struct PhoneVolumes {
    bool valid = false;
    float ringer = 0, call = 0, media = 0;
    uint32_t context = 0;
};

constexpr uint32_t phoneStateLow = 0xA3BFE075u, phoneStateHigh = 0x41821B2Cu;
constexpr size_t phoneStateSize = 32;

/// The phone's volumes from the state's bytes: valid only for 32 of them whose three volumes are numbers from 0 to 1 (a
/// hair over, from the float's rounding, is taken for 1).
inline PhoneVolumes decodePhone(const void* data, size_t size) {
    PhoneVolumes v;
    if (!data || size != phoneStateSize) return v;
    float f[3];
    memcpy(f, data, sizeof(f));
    memcpy(&v.context, static_cast<const uint8_t*>(data) + 16, sizeof(v.context));
    for (float& x : f) {
        if (!std::isfinite(x) || x < -0.001f || x > 1.001f) return v;
        x = x < 0 ? 0 : x > 1 ? 1 : x;
    }
    v.ringer = f[0];
    v.call = f[1];
    v.media = f[2];
    v.valid = true;
    return v;
}

/// The volume followed: on a phone its Media + apps volume where that can be read -- never the endpoint's, which there is
/// the call's and refuses every change; on any other Windows the default output's endpoint volume where it can be
/// activated; else none.
inline Source choose(bool mobile, bool endpointReads, bool phoneReads) {
    if (mobile) return phoneReads ? Source::phone : Source::none;
    return endpointReads ? Source::endpoint : Source::none;
}

/// Android's step of a level (0 to `max`), as android.media.AudioManager rounds it.
inline int step(float level, int max = 15) {
    if (!(level > 0)) return 0;
    if (level >= 1) return max;
    return int(std::floor(level * float(max) + 0.5f));
}

/// The context Megler's own changes of the endpoint's volume are made with, so that their notifications say whose they were.
inline const char* changeWhose(bool own) { return own ? "Megler's own (an app set it)" : "Windows' (the keys, its slider, another app)"; }

/// Any thread, once per process: what Windows allows is found out and said in the log, the volume to follow chosen and
/// followed, `tell` given where it stands now and at each change (on threads of Windows'). On a thread in COM's
/// multithreaded apartment (AudioHost's owner thread): it waits for Windows' answers, a few seconds at the most.
void start(std::function<void(const Reading&)> tell);

/// Windows' default output changed (AudioHost): on a PC the endpoint's volume is followed on the new one. Any thread in
/// the multithreaded apartment.
void outputChanged();

/// AudioHost's owner thread, each time it comes round (half a second): where Windows' word of a change cannot be had (its
/// notifications refused), the volume is read again.
void poll();

/// An app set the media volume (megler_audio_host.volume): Windows' volume to `level`, `mute` 1 muted, 0 unmuted, -1 as
/// it is. Whether Windows took it.
bool set(float level, int mute);

/// The endpoint's volume asked of this PC once, without setting anything, for the shell's tests: a line per answer
/// ("activation 0x00000000 ...").
std::vector<std::string> probeEndpoint();

} // namespace megler::app::windowsVolume
