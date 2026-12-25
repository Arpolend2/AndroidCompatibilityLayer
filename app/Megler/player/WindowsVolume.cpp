#include "pch.h"

#include "player/WindowsVolume.h"

#include "shell/Platform.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <mmdeviceapi.h>
#include <endpointvolume.h>

#include <winrt/Windows.Media.Devices.h>

#include <atomic>
#include <chrono>
#include <mutex>

// (Not declared for an app; kernelbase.dll has it, as player/WifiHost.cpp uses it.)
extern "C" __declspec(dllimport) HMODULE WINAPI GetModuleHandleW(LPCWSTR moduleName);

namespace megler::app::windowsVolume {

namespace {

/// The context Megler's own changes of the endpoint's volume are made with: a notification with it is said as Megler's.
const GUID ownContext = {0x6d3b5f21, 0x9c4e, 0x4a8b, {0x9f, 0x31, 0x52, 0x0b, 0x7e, 0x44, 0xa1, 0x90}};

/// How long an activation is waited for.
constexpr DWORD activationMilliseconds = 5000;
/// How many changes are said in the log: a volume key held down is one every few hundred milliseconds.
constexpr unsigned changesSaid = 40;

/// ActivateAudioInterfaceAsync's answer: an agile object (winrt::implements makes it one), as Windows calls it on a thread of
/// its own's multithreaded apartment.
struct Activation : winrt::implements<Activation, IActivateAudioInterfaceCompletionHandler> {
    HANDLE done = CreateEventExW(nullptr, nullptr, CREATE_EVENT_MANUAL_RESET, EVENT_MODIFY_STATE | SYNCHRONIZE);
    ~Activation() {
        if (done) CloseHandle(done);
    }
    HRESULT __stdcall ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) noexcept override {
        if (done) SetEvent(done);
        return S_OK;
    }
};

/// ActivateAudioInterfaceAsync for IAudioEndpointVolume, with MMDevAPI.dll delay-loaded (tools/build-appx.sh), as XAudio2 is
/// (player/AudioHost.cpp): a device without it gets an HRESULT instead of an app that fails to start. (No C++ objects in
/// this frame, for __try.)
HRESULT activateAsync(LPCWSTR id, IActivateAudioInterfaceCompletionHandler* handler, IActivateAudioInterfaceAsyncOperation** operation) {
    __try {
        return ActivateAudioInterfaceAsync(id, __uuidof(IAudioEndpointVolume), nullptr, handler, operation);
    } __except (GetExceptionCode() == 0xC06D007E || GetExceptionCode() == 0xC06D007F ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
    }
}

/// IAudioEndpointVolume on the device `id`; null and why (`hr`) when Windows would not give it.
winrt::com_ptr<IAudioEndpointVolume> activate(const std::wstring& id, HRESULT& hr, unsigned& ms) {
    const auto began = std::chrono::steady_clock::now();
    const auto took = [&] { ms = unsigned(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count()); };
    auto handler = winrt::make_self<Activation>();
    winrt::com_ptr<IActivateAudioInterfaceAsyncOperation> operation;
    hr = activateAsync(id.c_str(), handler.get(), operation.put());
    if (FAILED(hr) || !operation) {
        took();
        return nullptr;
    }
    if (WaitForSingleObjectEx(handler->done, activationMilliseconds, FALSE) != WAIT_OBJECT_0) {
        took();
        hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        return nullptr;
    }
    took();
    HRESULT result = E_FAIL;
    winrt::com_ptr<IUnknown> activated;
    hr = operation->GetActivateResult(&result, activated.put());
    if (SUCCEEDED(hr)) hr = result;
    if (FAILED(hr) || !activated) return nullptr;
    auto volume = activated.try_as<IAudioEndpointVolume>();
    if (!volume) hr = E_NOINTERFACE;
    return volume;
}

/// What the endpoint's volume answers: its level, in decibels too, its range and steps, and its mute.
struct EndpointSeen {
    HRESULT levelHr = E_FAIL, dbHr = E_FAIL, rangeHr = E_FAIL, stepsHr = E_FAIL, muteHr = E_FAIL;
    float level = 0, db = 0, minDb = 0, maxDb = 0, stepDb = 0;
    UINT step = 0, steps = 0;
    BOOL muted = FALSE;
};

EndpointSeen look(IAudioEndpointVolume* v) {
    EndpointSeen s;
    s.levelHr = v->GetMasterVolumeLevelScalar(&s.level);
    s.dbHr = v->GetMasterVolumeLevel(&s.db);
    s.rangeHr = v->GetVolumeRange(&s.minDb, &s.maxDb, &s.stepDb);
    s.stepsHr = v->GetVolumeStepInfo(&s.step, &s.steps);
    s.muteHr = v->GetMute(&s.muted);
    return s;
}

std::string said(const EndpointSeen& s) {
    std::string line = SUCCEEDED(s.levelHr) ? format("level %.3f", double(s.level)) : format("no level (0x%08X)", unsigned(s.levelHr));
    if (SUCCEEDED(s.dbHr)) line += format(", %.1f dB", double(s.db));
    if (SUCCEEDED(s.rangeHr)) line += format(" of %.1f..%.1f dB by %.2f", double(s.minDb), double(s.maxDb), double(s.stepDb));
    line += SUCCEEDED(s.stepsHr) ? format(", step %u of %u", s.step, s.steps) : format(", no steps (0x%08X)", unsigned(s.stepsHr));
    line += SUCCEEDED(s.muteHr) ? (s.muted ? ", muted" : ", not muted") : format(", no mute (0x%08X)", unsigned(s.muteHr));
    return line;
}

/// The phone's volumes (WindowsVolume.h): ntdll's Windows Notification Facility calls, found by name (an app's headers have none).
struct WnfName {
    ULONG data[2];
};
using WnfCallback = LONG(NTAPI*)(WnfName name, ULONG changeStamp, const void* typeId, void* context, const void* buffer, ULONG length);
using WnfQuery = LONG(NTAPI*)(ULONG* changeStamp, WnfName name, WnfCallback callback, void* context, const void* typeId);
using WnfSubscribe = LONG(NTAPI*)(void** subscription, WnfName name, ULONG changeStamp, WnfCallback callback, void* context, const void* typeId,
                                   ULONG serializationGroup, ULONG flags);

struct Wnf {
    WnfQuery query = nullptr;
    WnfSubscribe subscribe = nullptr;
    bool found() const { return query && subscribe; }
};

const Wnf& wnf() {
    static const Wnf w = [] {
        Wnf f;
        if (HMODULE ntdll = GetModuleHandleW(L"ntdll.dll")) {
            f.query = reinterpret_cast<WnfQuery>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlQueryWnfStateData")));
            f.subscribe = reinterpret_cast<WnfSubscribe>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlSubscribeWnfStateChangeNotification")));
        }
        return f;
    }();
    return w;
}

const WnfName phoneState = {{phoneStateLow, phoneStateHigh}};

struct PhoneRead {
    LONG status = -1;
    ULONG size = 0;
    uint8_t bytes[phoneStateSize] = {};
};

LONG NTAPI phoneCopy(WnfName, ULONG, const void*, void* context, const void* buffer, ULONG length) {
    auto* read = static_cast<PhoneRead*>(context);
    read->size = length;
    if (buffer && length == phoneStateSize) memcpy(read->bytes, buffer, phoneStateSize);
    return 0;
}

PhoneRead readPhone() {
    PhoneRead r;
    if (!wnf().query) return r;
    ULONG stamp = 0;
    r.status = wnf().query(&stamp, phoneState, &phoneCopy, &r, nullptr);
    return r;
}

/*
 * The phone's own volume calls (PhoneAudio.dll, which its volume screen uses), found by name: an app's headers and
 * libraries have none. Their signatures as the Lumia 650's 10586 image has them (disassembled):
 *   PhoneAudioGetVolumeByType(type, info*, volume*): type 0 the ringer's and notifications', 1 Media + apps', 2 the call's;
 *     the volume the state's (0 to 1), and `info` 16 bytes of where it plays, both read from the WNF state (no RPC);
 *   PhoneAudioGetContextualVolume(info*, type*, volume*): the volume the phone's keys move now -- the call's in a call,
 *     Media + apps' while media plays, else the ringer's;
 *   PhoneAudioSetContextualVolume(info by value, type, float volume): an RPC to the audio policy service
 *     (AudioSrvPolicyMgrRpc, interface EB731546-8468-4C00-9273-DCD0D78CA4CF, procedure 14: a 16-byte struct, an enum16,
 *     a float, an HRESULT back), whose stub asks SecRuntime.dll's RpcClientCapabilityCheck for ID_CAP_AUDIO_INTERNAL
 *     before anything else. That capability is no app's: none of the SecurityManager's capability classes has it, the
 *     developer unlock's (capabilityClass_DevUnlock: General and Restricted) and the interop unlock's
 *     (capabilityClass_DevUnlock_Internal: those and Windows) among them; only the phone's own parts are given it
 *     (SecurityManager\Applications: COMMSAPPLICATIONS, DWM, RINGTONESANDSOUNDS, SAPISVR). Asked all the same (a phone
 *     whose SecurityManager was changed further may give it): its answer is said in the log.
 */
struct PhoneAudioInfo {
    uint32_t word[4];
};
struct PhoneAudio {
    using ByType = HRESULT(WINAPI*)(int type, PhoneAudioInfo* info, float* volume);
    using Contextual = HRESULT(WINAPI*)(PhoneAudioInfo* info, int* type, float* volume);
    using Set = HRESULT(WINAPI*)(PhoneAudioInfo info, int type, float volume);
    ByType byType = nullptr;
    Contextual contextual = nullptr;
    Set set = nullptr;
    std::string missing; // why there are none
};
enum { phoneRinger = 0, phoneMedia = 1, phoneCall = 2 };

const PhoneAudio& phoneAudio() {
    static const PhoneAudio* api = [] {
        auto* a = new PhoneAudio();
        using LoadEx = HMODULE(WINAPI*)(LPCWSTR, HANDLE, DWORD);
        HMODULE kernel = GetModuleHandleW(L"kernelbase.dll");
        if (!kernel) kernel = GetModuleHandleW(L"kernel32.dll");
        const auto loadEx = kernel ? reinterpret_cast<LoadEx>(reinterpret_cast<void*>(GetProcAddress(kernel, "LoadLibraryExW"))) : nullptr;
        const HMODULE dll = loadEx ? loadEx(L"PhoneAudio.dll", nullptr, 0x00000800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */) : nullptr;
        if (!dll) {
            a->missing = format("no PhoneAudio.dll for the app (error %lu)", (unsigned long)GetLastError());
            return a;
        }
        a->byType = reinterpret_cast<PhoneAudio::ByType>(reinterpret_cast<void*>(GetProcAddress(dll, "PhoneAudioGetVolumeByType")));
        a->contextual = reinterpret_cast<PhoneAudio::Contextual>(reinterpret_cast<void*>(GetProcAddress(dll, "PhoneAudioGetContextualVolume")));
        a->set = reinterpret_cast<PhoneAudio::Set>(reinterpret_cast<void*>(GetProcAddress(dll, "PhoneAudioSetContextualVolume")));
        if (!a->byType || !a->set) a->missing = "PhoneAudio.dll has not PhoneAudioGetVolumeByType and PhoneAudioSetContextualVolume";
        return a;
    }();
    return *api;
}

/// Whether this process's token has the capability `name`: 1, 0, or -1 not known (DeriveCapabilitySidsFromName and
/// CheckTokenCapability, kernelbase.dll's, found by name).
int tokenHas(const wchar_t* name) {
    using Derive = BOOL(WINAPI*)(LPCWSTR, PSID**, DWORD*, PSID**, DWORD*);
    using Check = BOOL(WINAPI*)(HANDLE, PSID, PBOOL);
    HMODULE kernel = GetModuleHandleW(L"kernelbase.dll");
    if (!kernel) return -1;
    const auto derive = reinterpret_cast<Derive>(reinterpret_cast<void*>(GetProcAddress(kernel, "DeriveCapabilitySidsFromName")));
    const auto check = reinterpret_cast<Check>(reinterpret_cast<void*>(GetProcAddress(kernel, "CheckTokenCapability")));
    if (!derive || !check) return -1;
    PSID* groups = nullptr;
    PSID* capabilities = nullptr;
    DWORD groupCount = 0, capabilityCount = 0;
    if (!derive(name, &groups, &groupCount, &capabilities, &capabilityCount)) return -1;
    int has = -1;
    for (DWORD i = 0; i < capabilityCount; i++) {
        BOOL yes = FALSE;
        if (!check(nullptr, capabilities[i], &yes)) continue;
        if (yes) has = 1;
        else if (has < 0) has = 0;
    }
    for (DWORD i = 0; i < groupCount; i++) LocalFree(groups[i]);
    for (DWORD i = 0; i < capabilityCount; i++) LocalFree(capabilities[i]);
    if (groups) LocalFree(groups);
    if (capabilities) LocalFree(capabilities);
    return has;
}

std::string hex(const uint8_t* p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n; ++i) s += format(i && i % 4 == 0 ? " %02x" : "%02x", p[i]);
    return s;
}

struct EndpointNotify;

/// The process's one follower (start): what is followed, and what the core was last told.
struct Follower {
    std::mutex m;                       // the endpoint, its notifications' registration, the source (start, outputChanged, set)
    std::function<void(const Reading&)> tell;
    std::atomic<Source> source{Source::none}; // (read by the phone's notifications, on a thread of Windows')
    bool started = false;
    winrt::com_ptr<IAudioEndpointVolume> endpoint;
    winrt::com_ptr<EndpointNotify> notify;
    bool registered = false;
    std::wstring endpointId;
    std::atomic<bool> settable{false}; // a PC's endpoint volume, or the phone's volume (PhoneAudioSetContextualVolume), may be set
    /// The phone's setter takes Media + apps' volume as the state gives it (a position, 0 to 1) -- else as an amplitude.
    bool phoneTakesAmplitude = false;
    std::atomic<unsigned> generation{0}; // which endpoint's notifications count: a late one of the last output's does not
    std::atomic<unsigned> heard{0}, phoneHeard{0}, sets{0};
    void* subscription = nullptr;       // the phone's volumes' (never let go of: the process's own to its end)
    std::mutex toldMutex;               // told, and the call of `tell`
    Reading told;
    bool toldOnce = false;
};

Follower& follower() {
    static Follower* f = new Follower(); // (never destroyed: Windows' threads may call in until the process ends)
    return *f;
}

/// Where Windows' volume stands, to the core: the same again is no news.
void tellCore(const Reading& now) {
    Follower& f = follower();
    std::lock_guard<std::mutex> lock(f.toldMutex);
    if (f.toldOnce && f.told == now) return;
    f.told = now;
    f.toldOnce = true;
    if (f.tell) f.tell(now);
}

struct EndpointNotify : winrt::implements<EndpointNotify, IAudioEndpointVolumeCallback> {
    unsigned generation = 0;
    bool follows = false; // a PC's: its level is told; a phone's: counted and said only (WindowsVolume.h)
    HRESULT __stdcall OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA d) noexcept override {
        if (!d) return S_OK;
        Follower& f = follower();
        const unsigned n = ++f.heard;
        const bool own = IsEqualGUID(d->guidEventContext, ownContext) != FALSE;
        if (n <= changesSaid)
            shellLog::write(format("volume: the endpoint's volume moved (%s): level %.3f%s%s", changeWhose(own), double(d->fMasterVolume),
                                   d->bMuted ? ", muted" : "", follows ? "" : ", not followed (a phone's endpoint volume is the call's)"));
        if (!follows || generation != f.generation.load()) return S_OK;
        Reading r;
        r.followed = true;
        r.level = d->fMasterVolume;
        r.muted = d->bMuted != FALSE;
        r.settable = f.settable.load();
        tellCore(r);
        return S_OK;
    }
};

LONG NTAPI phoneChanged(WnfName, ULONG, const void*, void*, const void* buffer, ULONG length) {
    Follower& f = follower();
    const PhoneVolumes v = decodePhone(buffer, length);
    const unsigned n = ++f.phoneHeard;
    if (n <= changesSaid)
        shellLog::write(v.valid ? format("volume: the phone's volumes moved: ringer and notifications %.3f, call %.3f, Media + apps %.3f (word %u)", double(v.ringer),
                                         double(v.call), double(v.media), unsigned(v.context))
                                : format("volume: the phone's volumes' state came as %lu bytes that are not volumes", length));
    if (!v.valid || f.source != Source::phone) return 0;
    Reading r;
    r.followed = true;
    r.level = v.media;
    r.settable = f.settable.load();
    tellCore(r);
    return 0;
}

/// The phone's Media + apps volume a position over 45 dB (the state's, the phone's slider's) and the amplitude of it.
float amplitudeOf(float position) { return position <= 0 ? 0.0f : float(std::pow(10.0, 45.0 * (double(position) - 1.0) / 20.0)); }

/// The phone's state read again, waited for up to `ms` to differ from `was` (a setter's change is published at once).
PhoneVolumes phoneNow(const PhoneVolumes& was, unsigned ms) {
    PhoneVolumes v;
    for (unsigned waited = 0;; waited += 20) {
        const PhoneRead r = readPhone();
        v = r.status == 0 ? decodePhone(r.bytes, r.size) : PhoneVolumes();
        if (!v.valid || waited >= ms || std::fabs(v.media - was.media) > 0.001f || std::fabs(v.ringer - was.ringer) > 0.001f || std::fabs(v.call - was.call) > 0.001f)
            return v;
        Sleep(20);
    }
}

/*
 * Under f.m, on a phone whose volumes read (`was`): whether the phone lets this app set Media + apps' volume. Asked by
 * setting it to the level it has -- nothing is heard to change -- and the state read back: the setter's answer, and what
 * moved. The type is passed (Media + apps); were the phone to set the volume its keys move now instead, or to take the
 * volume as an amplitude, what moved is set back and said, and the setter is not used, or used with amplitudes.
 */
bool probePhoneSetter(Follower& f, const PhoneVolumes& was) {
    const PhoneAudio& pa = phoneAudio();
    const int has = tokenHas(L"ID_CAP_AUDIO_INTERNAL");
    shellLog::write(std::string("volume: ID_CAP_AUDIO_INTERNAL, which the phone's audio policy service asks of a caller that sets a volume "
                                "(AudioSrvPolicyMgrRpc procedure 14), in this process's token: ") +
                    (has > 0 ? "yes" : has == 0 ? "no" : "not known"));
    if (!pa.missing.empty()) {
        shellLog::write("volume: the phone's volume calls: " + pa.missing);
        return false;
    }
    PhoneAudioInfo info = {};
    float media = -1;
    const HRESULT got = pa.byType(phoneMedia, &info, &media);
    int contextType = -1;
    float contextVolume = -1;
    PhoneAudioInfo contextInfo = {};
    const HRESULT ctx = pa.contextual ? pa.contextual(&contextInfo, &contextType, &contextVolume) : E_NOTIMPL;
    shellLog::write(format("volume: PhoneAudioGetVolumeByType(Media + apps): 0x%08X, %.3f (where it plays %08X %08X %08X %08X); "
                           "PhoneAudioGetContextualVolume: 0x%08X, type %d (0 ringer, 1 Media + apps, 2 call), %.3f",
                           unsigned(got), double(media), info.word[0], info.word[1], info.word[2], info.word[3], unsigned(ctx), contextType,
                           double(contextVolume)));
    if (FAILED(got) || !(media >= 0 && media <= 1)) return false;
    const HRESULT set = pa.set(info, phoneMedia, media);
    const PhoneVolumes now = SUCCEEDED(set) ? phoneNow(was, 500) : was;
    shellLog::write(format("volume: PhoneAudioSetContextualVolume(Media + apps, %.3f, the level it has): 0x%08X%s", double(media), unsigned(set),
                           set == E_ACCESSDENIED ? " (refused: the capability is not this app's)" : ""));
    if (FAILED(set)) return false;
    if (!now.valid) return false;
    const bool ringerMoved = std::fabs(now.ringer - was.ringer) > 0.02f, callMoved = std::fabs(now.call - was.call) > 0.02f;
    const bool mediaSame = std::fabs(now.media - was.media) <= 0.02f;
    if (ringerMoved || callMoved) {
        // The phone set the volume its keys move now, not the one asked for: set back, and not used.
        if (ringerMoved) pa.set(info, phoneRinger, was.ringer);
        if (callMoved) pa.set(info, phoneCall, was.call);
        if (!mediaSame) pa.set(info, phoneMedia, was.media);
        shellLog::write(format("volume: the phone set another volume than Media + apps' (ringer %.3f -> %.3f, call %.3f -> %.3f): set back; "
                               "not set again",
                               double(was.ringer), double(now.ringer), double(was.call), double(now.call)));
        return false;
    }
    if (mediaSame) {
        shellLog::write("volume: the phone lets this app set Media + apps' volume (PhoneAudioSetContextualVolume): an app's volume is the phone's");
        return true;
    }
    // Media + apps' moved: the setter took the position for an amplitude. Set back as an amplitude, and used so if that holds.
    const float expected = media <= 0 ? 0.0f : float((20.0 * std::log10(double(media)) + 45.0) / 45.0);
    pa.set(info, phoneMedia, amplitudeOf(media));
    const PhoneVolumes back = phoneNow(now, 500);
    const bool amplitude = std::fabs(now.media - expected) <= 0.03f && back.valid && std::fabs(back.media - was.media) <= 0.02f;
    shellLog::write(format("volume: the phone took %.3f as %.3f (an amplitude would be %.3f); set back as an amplitude: %.3f%s", double(media),
                           double(now.media), double(expected), double(back.media),
                           amplitude ? ": the setter takes amplitudes, and is used so" : ": not understood, not set again"));
    f.phoneTakesAmplitude = amplitude;
    return amplitude;
}

/// Under f.m: Media + apps' volume to `level` (a position, 0 to 1). Whether the phone took it.
bool setPhone(Follower& f, float level) {
    const PhoneAudio& pa = phoneAudio();
    PhoneAudioInfo info = {};
    float media = -1;
    if (!pa.byType || !pa.set || FAILED(pa.byType(phoneMedia, &info, &media))) return false;
    const HRESULT hr = pa.set(info, phoneMedia, f.phoneTakesAmplitude ? amplitudeOf(level) : level);
    if (++f.sets <= changesSaid || FAILED(hr))
        shellLog::write(format("volume: an app set the phone's Media + apps volume to %.3f (from %.3f): 0x%08X", double(level), double(media), unsigned(hr)));
    return SUCCEEDED(hr);
}

/// Under f.m: the endpoint's volume let go of (its notifications first).
void dropEndpoint(Follower& f) {
    ++f.generation;
    if (f.endpoint && f.notify && f.registered) f.endpoint->UnregisterControlChangeNotify(f.notify.get());
    f.registered = false;
    f.notify = nullptr;
    f.endpoint = nullptr;
    f.endpointId.clear();
}

std::wstring defaultOutput(HRESULT& hr) {
    hr = S_OK;
    try {
        return std::wstring(winrt::Windows::Media::Devices::MediaDevice::GetDefaultAudioRenderId(winrt::Windows::Media::Devices::AudioDeviceRole::Default));
    } catch (winrt::hresult_error const& e) {
        hr = e.code().value;
        return std::wstring();
    }
}

/*
 * Under f.m: the endpoint's volume of the default output activated, asked and said in the log; on a PC followed (its
 * notifications registered, whether an app may set it found by setting it to the level it has), on a phone only asked.
 * Whether it reads.
 */
bool takeEndpoint(Follower& f, bool mobile, const char* why) {
    dropEndpoint(f);
    HRESULT idHr = S_OK;
    const std::wstring id = defaultOutput(idHr);
    if (id.empty()) {
        shellLog::write(format("volume: %s: Windows names no default output (0x%08X): no endpoint volume", why, unsigned(idHr)));
        return false;
    }
    HRESULT hr = E_FAIL;
    unsigned ms = 0;
    auto volume = activate(id, hr, ms);
    if (!volume) {
        shellLog::write(format("volume: %s: IAudioEndpointVolume through ActivateAudioInterfaceAsync on the default output %s: refused (0x%08X) after %u ms",
                               why, narrow(id).c_str(), unsigned(hr), ms));
        return false;
    }
    const EndpointSeen seen = look(volume.get());
    // (Set to the level it has: nothing is heard to change, and Windows says whether an app may set it. A phone's is said
    // to refuse; asked all the same, so that its log says it.)
    HRESULT setHr = E_FAIL;
    if (SUCCEEDED(seen.levelHr)) setHr = volume->SetMasterVolumeLevelScalar(seen.level, &ownContext);
    auto notify = winrt::make_self<EndpointNotify>();
    notify->generation = f.generation.load();
    notify->follows = !mobile;
    const HRESULT registerHr = volume->RegisterControlChangeNotify(notify.get());
    shellLog::write(format("volume: %s: IAudioEndpointVolume through ActivateAudioInterfaceAsync on the default output %s: given in %u ms; ", why,
                           narrow(id).c_str(), ms) +
                    said(seen) + format("; set to that level: 0x%08X; change notifications: 0x%08X", unsigned(setHr), unsigned(registerHr)));
    f.endpoint = volume;
    f.notify = notify;
    f.registered = SUCCEEDED(registerHr);
    f.endpointId = id;
    if (!mobile) f.settable.store(SUCCEEDED(setHr));
    return SUCCEEDED(seen.levelHr);
}

/// Under f.m: the endpoint's volume as it is now, to the core (a PC's, where notifications are not had, or after a set).
void tellEndpoint(Follower& f) {
    if (f.source != Source::endpoint || !f.endpoint) return;
    float level = 0;
    BOOL muted = FALSE;
    if (FAILED(f.endpoint->GetMasterVolumeLevelScalar(&level))) return;
    f.endpoint->GetMute(&muted);
    Reading r;
    r.followed = true;
    r.level = level;
    r.muted = muted != FALSE;
    r.settable = f.settable.load();
    tellCore(r);
}

/// IMMDeviceEnumerator, the desktop's way to the outputs, as an app container is given it or not (CoCreateInstanceFromApp): for the log.
std::string enumeratorSaid() {
    static const CLSID enumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
    static const IID enumeratorIid = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
    MULTI_QI qi = {&enumeratorIid, nullptr, S_OK};
    HRESULT hr = CoCreateInstanceFromApp(enumerator, nullptr, CLSCTX_INPROC_SERVER, nullptr, 1, &qi);
    if (SUCCEEDED(hr)) hr = qi.hr;
    if (qi.pItf) qi.pItf->Release();
    return format("volume: IMMDeviceEnumerator through CoCreateInstanceFromApp: 0x%08X%s", unsigned(hr), SUCCEEDED(hr) ? " (given; not used)" : "");
}

} // namespace

void start(std::function<void(const Reading&)> tell) {
    Follower& f = follower();
    std::lock_guard<std::mutex> lock(f.m);
    if (f.started) return;
    f.started = true;
    {
        std::lock_guard<std::mutex> told(f.toldMutex);
        f.tell = std::move(tell);
    }
    const bool mobile = platform::isMobile();
    shellLog::write(std::string("volume: Windows' volume, which Android's media volume is, on ") + (mobile ? "Windows 10 Mobile" : "this Windows") +
                    " (player/WindowsVolume.h):");
    const bool endpointReads = takeEndpoint(f, mobile, "at the start");
    shellLog::write(enumeratorSaid());
    bool phoneReads = false;
    if (mobile) {
        const Wnf& w = wnf();
        if (!w.found()) {
            shellLog::write("volume: the phone's volumes: ntdll.dll has no RtlQueryWnfStateData or RtlSubscribeWnfStateChangeNotification");
        } else {
            const PhoneRead r = readPhone();
            const PhoneVolumes v = r.status == 0 ? decodePhone(r.bytes, r.size) : PhoneVolumes();
            phoneReads = v.valid;
            std::string line = format("volume: the phone's volumes (WNF state %08X %08X): read 0x%08X, %lu bytes", unsigned(phoneStateHigh),
                                      unsigned(phoneStateLow), unsigned(r.status), r.size);
            if (r.size == phoneStateSize) line += " (" + hex(r.bytes, phoneStateSize) + ")";
            if (v.valid)
                line += format(": ringer and notifications %.3f, call %.3f, Media + apps %.3f (word %u)", double(v.ringer), double(v.call), double(v.media),
                               unsigned(v.context));
            shellLog::write(line);
            if (phoneReads) {
                // (Whether this app may set it, first: what the core is told says so.)
                f.settable.store(probePhoneSetter(f, v));
                // (Its notifications are Windows' word of each move; the current state comes with the first, too.)
                f.source = Source::phone;
                const LONG st = w.subscribe(&f.subscription, phoneState, 0, &phoneChanged, nullptr, nullptr, 0, 0);
                shellLog::write(format("volume: the phone's volumes watched: 0x%08X%s", unsigned(st), st == 0 ? "" : " (read again as the app's sound host comes round)"));
                if (st != 0) f.subscription = nullptr;
                Reading now;
                now.followed = true;
                now.level = v.media;
                now.settable = f.settable.load();
                tellCore(now);
            }
        }
    }
    f.source = choose(mobile, endpointReads, phoneReads);
    if (f.source == Source::endpoint) tellEndpoint(f);
    if (f.source == Source::none) tellCore(Reading());
    const Reading now = [&] {
        std::lock_guard<std::mutex> told(f.toldMutex);
        return f.told;
    }();
    shellLog::write(f.source == Source::none
                        ? std::string("volume: Android's media volume follows none of Windows' volumes here: it is each app's own")
                        : format("volume: Android's media volume follows %s: %.3f (%d of 15)%s, ", sourceName(f.source.load()), double(now.level), step(now.level),
                                 now.muted ? ", muted" : "") +
                              (now.settable ? "set where an app sets it" : "which Windows doesn't let an app set"));
}

void outputChanged() {
    Follower& f = follower();
    std::lock_guard<std::mutex> lock(f.m);
    if (!f.started || platform::isMobile()) return;
    HRESULT hr = S_OK;
    const std::wstring id = defaultOutput(hr);
    if (!id.empty() && id == f.endpointId) return;
    const bool reads = takeEndpoint(f, false, "the default output changed");
    f.source = choose(false, reads, false);
    if (f.source == Source::endpoint) tellEndpoint(f);
    else tellCore(Reading());
}

void poll() {
    Follower& f = follower();
    std::unique_lock<std::mutex> lock(f.m, std::try_to_lock);
    if (!lock.owns_lock() || !f.started) return;
    if (f.source == Source::endpoint && !f.registered) tellEndpoint(f);
    if (f.source == Source::phone && !f.subscription) {
        const PhoneRead r = readPhone();
        const PhoneVolumes v = r.status == 0 ? decodePhone(r.bytes, r.size) : PhoneVolumes();
        if (!v.valid) return;
        Reading now;
        now.followed = true;
        now.level = v.media;
        now.settable = f.settable.load();
        tellCore(now);
    }
}

bool set(float level, int mute) {
    Follower& f = follower();
    std::lock_guard<std::mutex> lock(f.m);
    level = level < 0 ? 0 : level > 1 ? 1 : level;
    // (A phone has no mute of its own here: Media + apps at a level, and the app's own mute in its mixer.)
    if (f.source == Source::phone) return f.settable.load() && setPhone(f, level);
    if (f.source != Source::endpoint || !f.endpoint || !f.settable.load()) return false;
    HRESULT hr = f.endpoint->SetMasterVolumeLevelScalar(level, &ownContext);
    HRESULT muteHr = S_OK;
    if (SUCCEEDED(hr) && mute >= 0) muteHr = f.endpoint->SetMute(mute ? TRUE : FALSE, &ownContext);
    if (++f.sets <= changesSaid || FAILED(hr) || FAILED(muteHr))
        shellLog::write(format("volume: an app set Windows' volume to %.3f%s: 0x%08X", double(level), mute < 0 ? "" : mute ? ", muted" : ", unmuted", unsigned(hr)) +
                        (mute >= 0 ? format(", mute 0x%08X", unsigned(muteHr)) : std::string()));
    // (Windows' word of it comes too; told here as well, in case it does not.)
    tellEndpoint(f);
    return SUCCEEDED(hr) && SUCCEEDED(muteHr);
}

std::vector<std::string> probeEndpoint() {
    std::vector<std::string> lines;
    HRESULT idHr = S_OK;
    const std::wstring id = defaultOutput(idHr);
    if (id.empty()) {
        lines.push_back(format("no default output (0x%08X)", unsigned(idHr)));
        return lines;
    }
    HRESULT hr = E_FAIL;
    unsigned ms = 0;
    auto volume = activate(id, hr, ms);
    lines.push_back(format("activation 0x%08X in %u ms", unsigned(hr), ms));
    if (volume) lines.push_back(said(look(volume.get())));
    lines.push_back(enumeratorSaid());
    return lines;
}

} // namespace megler::app::windowsVolume
