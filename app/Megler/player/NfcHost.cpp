#include "pch.h"

#include "player/NfcHost.h"
#include "player/SystemHost.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <winrt/Windows.ApplicationModel.Background.h>
#include <winrt/Windows.Devices.Enumeration.h>
#include <winrt/Windows.Devices.SmartCards.h>
#include <winrt/Windows.Networking.Proximity.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace megler::app {

namespace {

using namespace winrt::Windows::Devices::SmartCards;
using winrt::Windows::ApplicationModel::Background::BackgroundTaskBuilder;
using winrt::Windows::ApplicationModel::Background::BackgroundTaskDeferral;
using winrt::Windows::ApplicationModel::Background::BackgroundTaskRegistration;
using winrt::Windows::ApplicationModel::Background::IBackgroundTaskInstance;
using winrt::Windows::ApplicationModel::Background::SmartCardTrigger;
using winrt::Windows::Devices::Enumeration::DeviceInformation;
using winrt::Windows::Foundation::Metadata::ApiInformation;
using winrt::Windows::Networking::Proximity::ProximityDevice;
using winrt::Windows::Networking::Proximity::ProximityMessage;
using winrt::Windows::Storage::Streams::Buffer;
using winrt::Windows::Storage::Streams::IBuffer;

/// The background task's name, one in each app's package.
constexpr wchar_t taskName[] = L"MeglerNfcCardEmulation";
constexpr wchar_t groupsTaskName[] = L"MeglerNfcGroups";

/// A thread of the multithreaded apartment that runs what is posted to it, in order.
class Worker {
public:
    Worker() : thread_([this] { loop(); }) {}
    void post(std::function<void()> work) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            queue_.push_back(std::move(work));
        }
        wake_.notify_one();
    }

private:
    void loop() {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (;;) {
            std::function<void()> work;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this] { return !queue_.empty(); });
                work = std::move(queue_.front());
                queue_.pop_front();
            }
            try {
                work();
            } catch (const winrt::hresult_error& e) {
                shellLog::write(format("nfc: an error of Windows' (0x%08X): %s", unsigned(e.code()), narrow(e.message()).c_str()));
            } catch (...) {
                shellLog::write("nfc: an unexpected exception");
            }
        }
        if (SUCCEEDED(com)) CoUninitialize();
    }
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> queue_;
    std::thread thread_;
};

Worker& worker() {
    static Worker* const w = new Worker();
    return *w;
}

std::vector<uint8_t> bytesOf(const IBuffer& b) {
    if (!b || b.Length() == 0) return {};
    return std::vector<uint8_t>(b.data(), b.data() + b.Length());
}

IBuffer bufferOf(const uint8_t* data, size_t size) {
    Buffer b{ static_cast<uint32_t>(size) };
    b.Length(uint32_t(size));
    if (size) memcpy(b.data(), data, size);
    return b;
}

std::string hex(const std::vector<uint8_t>& v) {
    std::string s;
    for (uint8_t b : v) s += format("%02X", b);
    return s;
}

/// A tag held to the phone now: the shell's number for it, its card and connection.
struct Held {
    int tag = 0;
    SmartCard card{ nullptr };
    SmartCardConnection connection{ nullptr };
    bool storage = false;            // a storage card (PC/SC part 3: Ultralight, Classic...): NFC-A's frames go as pseudo-APDUs
};

std::mutex gMutex;
std::condition_variable gLookedCond;
bool gLooked = false, gLooking = false, gReading = false, gSession = false;
ProximityDevice gProximity{ nullptr };
SmartCardReader gReader{ nullptr };
SmartCardEmulator gEmulator{ nullptr };
bool gHce = false;
winrt::event_token gAdded{}, gRemoved{};
int64_t gNdefSubscription = -1, gWriteableSubscription = -1;
std::vector<uint8_t> gLastNdef;
int gLastWriteable = 0;
std::map<int, Held> gHeld;
int gNextTag = 1;
/// A reader's connections, each the event args of its last command APDU (respond answers it).
std::map<int, SmartCardEmulatorApduReceivedEventArgs> gApdus;
std::atomic<int> gNextConn{ 1 };

void push(megler_nfc_event& e) { megler_nfc_push(&e); }

/// Looked for once: the proximity device, the NFC readers, the emulator.
void lookOnce() {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gLooked || gLooking) return;
        gLooking = true;
    }
    worker().post([] {
        ProximityDevice proximity{ nullptr };
        SmartCardReader reader{ nullptr };
        SmartCardEmulator emulator{ nullptr };
        bool hce = false;
        try {
            proximity = ProximityDevice::GetDefault();
        } catch (...) {
        }
        try {
            auto found = DeviceInformation::FindAllAsync(SmartCardReader::GetDeviceSelector(SmartCardReaderKind::Nfc)).get();
            if (found.Size()) reader = SmartCardReader::FromIdAsync(found.GetAt(0).Id()).get();
        } catch (...) {
        }
        try {
            if (ApiInformation::IsTypePresent(L"Windows.Devices.SmartCards.SmartCardEmulator")) {
                emulator = SmartCardEmulator::GetDefaultAsync().get();
                hce = emulator && emulator.IsHostCardEmulationSupported();
            }
        } catch (...) {
        }
        shellLog::write(format("nfc: %s; %s; %s", proximity ? "a proximity device (NDEF)" : "no proximity device",
                               reader ? ("a smart card reader of the kind Nfc, " + narrow(reader.Name())).c_str() : "no NFC smart card reader",
                               !emulator ? "no card emulation" : hce ? "card emulation for apps (host card emulation)" : "card emulation of the SIM's alone"));
        std::lock_guard<std::mutex> lock(gMutex);
        gProximity = proximity;
        gReader = reader;
        gEmulator = emulator;
        gHce = hce;
        gLooked = true;
        gLookedCond.notify_all();
    });
}

bool waitLooked() {
    std::unique_lock<std::mutex> lock(gMutex);
    return gLookedCond.wait_for(lock, std::chrono::seconds(15), [] { return gLooked; });
}

int MEGLER_CB stateThunk(void*, int* features) {
    lookOnce();
    if (!waitLooked()) return MEGLER_NFC_NONE;
    std::lock_guard<std::mutex> lock(gMutex);
    if (features) *features = (gReader ? MEGLER_NFC_FEATURE_READER : 0) | (gHce ? MEGLER_NFC_FEATURE_HCE : 0);
    // (No radio object for NFC on Windows 10 Mobile: either device there is NFC on. The proximity device is a package's
    // only with the capability proximity; the HP Elite x3 gives the reader, its NXP PN547's, and the emulator to a package
    // that declares nothing of NFC -- Mir Pay's own on 0.1.0.764.)
    if (!gProximity && !gReader) return MEGLER_NFC_NONE;
    return MEGLER_NFC_ON;
}

/// The technologies and ISO-DEP's historical bytes of a card, from its answer to reset as PC/SC part 3 makes it.
void technologies(const std::vector<uint8_t>& atr, int& techs, std::vector<uint8_t>& historical, bool& storage) {
    techs = MEGLER_NFC_TECH_NFCA;
    storage = false;
    historical.clear();
    if (atr.size() < 5 || atr[0] != 0x3B) return;
    const size_t n = atr[1] & 0x0F, at = 4;
    if (at + n > atr.size()) return;
    historical.assign(atr.begin() + at, atr.begin() + at + n);
    // A storage card: 80 4F 0C, the RID A0 00 00 03 06, the standard, the card's name.
    static const uint8_t rid[] = { 0xA0, 0x00, 0x00, 0x03, 0x06 };
    if (n >= 11 && historical[0] == 0x80 && historical[1] == 0x4F && memcmp(&historical[3], rid, 5) == 0) {
        storage = true;
        const int standard = historical[8], name = historical[9] << 8 | historical[10];
        historical.clear();
        if (standard == 0x11) techs = MEGLER_NFC_TECH_NFCF;
        else if (standard == 0x0B || standard == 0x0C) techs = MEGLER_NFC_TECH_NFCV;
        else if (standard == 0x07) techs = MEGLER_NFC_TECH_NFCB;
        if (name == 0x0001 || name == 0x0002 || name == 0x0026) techs |= MEGLER_NFC_TECH_MIFARE_CLASSIC;
        if (name == 0x0003 || name == 0x003A) techs |= MEGLER_NFC_TECH_MIFARE_ULTRALIGHT;
        return;
    }
    techs |= MEGLER_NFC_TECH_ISODEP;
}

void cardAdded(SmartCard card) {
    Held held;
    held.card = card;
    std::vector<uint8_t> atr, historical, uid;
    int techs = 0;
    try {
        atr = bytesOf(card.GetAnswerToResetAsync().get());
        held.connection = card.ConnectAsync().get();
        static const uint8_t getUid[] = { 0xFF, 0xCA, 0x00, 0x00, 0x00 };
        uid = bytesOf(held.connection.TransmitAsync(bufferOf(getUid, sizeof(getUid))).get());
        if (uid.size() >= 2 && uid[uid.size() - 2] == 0x90 && uid.back() == 0x00) uid.resize(uid.size() - 2);
        else uid.clear();
    } catch (const winrt::hresult_error& e) {
        shellLog::write(format("nfc: a card held to the phone does not answer (0x%08X)", unsigned(e.code())));
    }
    technologies(atr, techs, historical, held.storage);
    megler_nfc_event e = {};
    std::vector<uint8_t> ndef;
    int writeable;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        held.tag = gNextTag++;
        gHeld[held.tag] = held;
        ndef = gLastNdef;
        writeable = gLastWriteable;
        gLastNdef.clear();
        gLastWriteable = 0;
    }
    e.kind = MEGLER_NFC_EVENT_TAG;
    e.tag = held.tag;
    e.value = techs;
    e.id = uid.data();
    e.id_size = int(uid.size());
    // (Windows says neither: the usual ones of such a card.)
    e.atqa[0] = (techs & MEGLER_NFC_TECH_ISODEP) ? 0x04 : 0x44;
    e.sak = (techs & MEGLER_NFC_TECH_ISODEP) ? 0x20 : (techs & MEGLER_NFC_TECH_MIFARE_CLASSIC) ? 0x08 : 0x00;
    e.data = historical.data();
    e.size = int(historical.size());
    push(e);
    shellLog::write(format("nfc: a card or tag held to the phone (%d), its answer to reset %s, its UID %s", held.tag, hex(atr).c_str(), hex(uid).c_str()));
    // Its NDEF message, where the proximity device read one as it came (they come in either order: a moment is waited).
    for (int i = 0; i < 10 && ndef.empty(); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        std::lock_guard<std::mutex> lock(gMutex);
        ndef.swap(gLastNdef);
        if (gLastWriteable) writeable = gLastWriteable;
    }
    if (!ndef.empty() || writeable) {
        megler_nfc_event n = {};
        n.kind = MEGLER_NFC_EVENT_NDEF;
        n.tag = held.tag;
        n.data = ndef.data();
        n.size = int(ndef.size());
        n.value = (techs & MEGLER_NFC_TECH_ISODEP) ? 4 : (techs & MEGLER_NFC_TECH_NFCF) ? 3 : 2;
        n.extra = writeable;
        n.flags = writeable > 0 ? 1 : 0;
        push(n);
    }
}

void cardRemoved() {
    std::vector<int> gone;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        for (auto& [tag, held] : gHeld) gone.push_back(tag);
        gHeld.clear();
    }
    for (int tag : gone) {
        megler_nfc_event e = {};
        e.kind = MEGLER_NFC_EVENT_TAG_LOST;
        e.tag = tag;
        push(e);
    }
}

void MEGLER_CB readerThunk(void*, bool on) {
    worker().post([on] {
        if (!waitLooked()) return;
        std::lock_guard<std::mutex> lock(gMutex);
        if (on == gReading) return;
        gReading = on;
        if (on) {
            if (gProximity) {
                gNdefSubscription = gProximity.SubscribeForMessage(L"NDEF", [](ProximityDevice const&, ProximityMessage const& m) {
                    std::lock_guard<std::mutex> lock(gMutex);
                    gLastNdef = bytesOf(m.Data());
                });
                gWriteableSubscription = gProximity.SubscribeForMessage(L"WriteableTag", [](ProximityDevice const&, ProximityMessage const& m) {
                    std::vector<uint8_t> v = bytesOf(m.Data());
                    std::lock_guard<std::mutex> lock(gMutex);
                    if (v.size() >= 4) gLastWriteable = int(v[0] | v[1] << 8 | v[2] << 16 | v[3] << 24);
                });
            }
            if (gReader) {
                gAdded = gReader.CardAdded([](SmartCardReader const&, CardAddedEventArgs const& a) {
                    SmartCard card = a.SmartCard();
                    worker().post([card] { cardAdded(card); });
                });
                gRemoved = gReader.CardRemoved([](SmartCardReader const&, CardRemovedEventArgs const&) { worker().post([] { cardRemoved(); }); });
            }
        } else {
            if (gProximity && gNdefSubscription >= 0) gProximity.StopSubscribingForMessage(gNdefSubscription);
            if (gProximity && gWriteableSubscription >= 0) gProximity.StopSubscribingForMessage(gWriteableSubscription);
            gNdefSubscription = gWriteableSubscription = -1;
            if (gReader) {
                gReader.CardAdded(gAdded);
                gReader.CardRemoved(gRemoved);
            }
            worker().post([] { cardRemoved(); });
        }
    });
}

void answer(int kind, int tag, int request, int status, const std::vector<uint8_t>& data) {
    megler_nfc_event e = {};
    e.kind = kind;
    e.tag = tag;
    e.request = request;
    e.status = status;
    e.data = data.data();
    e.size = int(data.size());
    push(e);
}

void MEGLER_CB transceiveThunk(void*, int tag, int request, int kind, const unsigned char* data, int size) {
    std::vector<uint8_t> bytes(data, data + (size > 0 ? size : 0));
    worker().post([tag, request, kind, bytes] {
        SmartCardConnection connection{ nullptr };
        bool storage = false;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            auto it = gHeld.find(tag);
            if (it != gHeld.end()) {
                connection = it->second.connection;
                storage = it->second.storage;
            }
        }
        if (!connection) return answer(MEGLER_NFC_EVENT_TRANSCEIVED, tag, request, MEGLER_NFC_ERROR_LOST, {});
        std::vector<uint8_t> command = bytes;
        bool pseudo = false, write = false;
        if (kind == MEGLER_NFC_TX_NFCA) {
            // A type 2 tag's READ (30 page): 16 bytes; WRITE (A2 page 4 bytes): ACK. As PC/SC's READ and UPDATE BINARY.
            if (storage && bytes.size() == 2 && bytes[0] == 0x30) command = { 0xFF, 0xB0, 0x00, bytes[1], 0x10 };
            else if (storage && bytes.size() == 6 && bytes[0] == 0xA2) {
                command = { 0xFF, 0xD6, 0x00, bytes[1], 0x04, bytes[2], bytes[3], bytes[4], bytes[5] };
                write = true;
            } else return answer(MEGLER_NFC_EVENT_TRANSCEIVED, tag, request, MEGLER_NFC_ERROR_UNSUPPORTED, {});
            pseudo = true;
        }
        try {
            std::vector<uint8_t> r = bytesOf(connection.TransmitAsync(bufferOf(command.data(), command.size())).get());
            if (pseudo) {
                if (r.size() < 2 || r[r.size() - 2] != 0x90 || r.back() != 0x00) return answer(MEGLER_NFC_EVENT_TRANSCEIVED, tag, request, MEGLER_NFC_ERROR_IO, {});
                r.resize(r.size() - 2);
                if (write) r = { 0x0A };
            }
            answer(MEGLER_NFC_EVENT_TRANSCEIVED, tag, request, 0, r);
        } catch (const winrt::hresult_error&) {
            answer(MEGLER_NFC_EVENT_TRANSCEIVED, tag, request, MEGLER_NFC_ERROR_IO, {});
        }
    });
}

void MEGLER_CB writeNdefThunk(void*, int tag, int request, const unsigned char* data, int size) {
    std::vector<uint8_t> bytes(data, data + (size > 0 ? size : 0));
    worker().post([tag, request, bytes] {
        ProximityDevice proximity{ nullptr };
        {
            std::lock_guard<std::mutex> lock(gMutex);
            proximity = gProximity;
        }
        if (!proximity) return answer(MEGLER_NFC_EVENT_WRITTEN, tag, request, MEGLER_NFC_ERROR_UNSUPPORTED, {});
        auto id = std::make_shared<int64_t>(-1);
        *id = proximity.PublishBinaryMessage(L"NDEF:WriteTag", bufferOf(bytes.data(), bytes.size()),
                                             [tag, request, id, proximity](ProximityDevice const&, int64_t) {
                                                 proximity.StopPublishingMessage(*id);
                                                 answer(MEGLER_NFC_EVENT_WRITTEN, tag, request, 0, {});
                                             });
    });
}

/* ------------------------------------------------------------------ card emulation */

/// A group's registration by the core's name for it, its id kept in the package's local settings.
winrt::Windows::Foundation::Collections::IPropertySet groupSettings() {
    return winrt::Windows::Storage::ApplicationData::Current().LocalSettings().CreateContainer(L"nfc", winrt::Windows::Storage::ApplicationDataCreateDisposition::Always).Values();
}

SmartCardAppletIdGroupRegistration registrationOf(const std::string& group) {
    auto kept = groupSettings().TryLookup(widen(group));
    if (!kept) return nullptr;
    const winrt::guid id = winrt::unbox_value<winrt::guid>(kept);
    for (auto const& r : SmartCardEmulator::GetAppletIdGroupRegistrationsAsync().get())
        if (r.Id() == id) return r;
    return nullptr;
}

void pushGroup(const std::string& group, int policy) {
    megler_nfc_event e = {};
    e.kind = MEGLER_NFC_EVENT_GROUP;
    e.group = group.c_str();
    e.value = policy;
    push(e);
}

/// The background tasks of card emulation (a reader's APDUs) and of the groups' changes in Settings, in the app's own process
/// (no entry point: Application::OnBackgroundActivated; an in-process task needs nothing in the manifest). Made afresh once
/// a process, access asked for again first: Windows wants RemoveAccess and RequestAccessAsync after an app is updated, and
/// Megler's packages are updated often.
void registerTasks() {
    static bool done = false;
    if (done) return;
    done = true;
    using winrt::Windows::ApplicationModel::Background::BackgroundAccessStatus;
    using winrt::Windows::ApplicationModel::Background::BackgroundExecutionManager;
    BackgroundExecutionManager::RemoveAccess();
    const BackgroundAccessStatus access = BackgroundExecutionManager::RequestAccessAsync().get();
    for (auto const& [id, task] : BackgroundTaskRegistration::AllTasks())
        if (task.Name() == taskName || task.Name() == groupsTaskName) task.Unregister(false);
    BackgroundTaskBuilder b;
    b.Name(taskName);
    b.SetTrigger(SmartCardTrigger(SmartCardTriggerType::EmulatorHostApplicationActivated));
    b.Register();
    BackgroundTaskBuilder g;
    g.Name(groupsTaskName);
    g.SetTrigger(SmartCardTrigger(SmartCardTriggerType::EmulatorAppletIdGroupRegistrationChanged));
    g.Register();
    shellLog::write(format("nfc: the background tasks of card emulation registered (background access %d)", int(access)));
}

void MEGLER_CB registerGroupThunk(void*, const char* group, int category, const unsigned char* aids, const int* sizes, int count, const char* description) {
    std::string name = group;
    std::string display = description && *description ? description : group;
    std::vector<std::vector<uint8_t>> list;
    for (int i = 0, at = 0; i < count; at += sizes[i], i++) list.emplace_back(aids + at, aids + at + sizes[i]);
    worker().post([name, display, category, list] {
        bool hce = waitLooked();
        {
            std::lock_guard<std::mutex> lock(gMutex);
            hce = hce && gHce;
        }
        if (!hce) return pushGroup(name, MEGLER_NFC_GROUP_FAILED);
        try {
            try {
                registerTasks();
            } catch (const winrt::hresult_error& e) {
                shellLog::write(format("nfc: the background tasks of card emulation not registered (0x%08X): %s", unsigned(e.code()), narrow(e.message()).c_str()));
            }
            SmartCardAppletIdGroupRegistration r = registrationOf(name);
            if (r) {
                // (Kept from an earlier run: the same AIDs keep it; others replace it.)
                std::vector<std::vector<uint8_t>> had;
                for (auto const& b : r.AppletIdGroup().AppletIds()) had.push_back(bytesOf(b));
                if (had != list) {
                    SmartCardEmulator::UnregisterAppletIdGroupAsync(r).get();
                    r = nullptr;
                }
            }
            if (!r) {
                auto ids = winrt::single_threaded_vector<IBuffer>();
                for (auto const& aid : list) ids.Append(bufferOf(aid.data(), aid.size()));
                SmartCardAppletIdGroup g(widen(display), ids, category == MEGLER_NFC_CATEGORY_PAYMENT ? SmartCardEmulationCategory::Payment : SmartCardEmulationCategory::Other,
                                         SmartCardEmulationType::Host);
                r = SmartCardEmulator::RegisterAppletIdGroupAsync(g).get();
                groupSettings().Insert(widen(name), winrt::box_value(r.Id()));
                shellLog::write("nfc: the AID group " + name + " registered with the phone (\"" + display + "\")");
            }
            pushGroup(name, int(r.ActivationPolicy()));
        } catch (const winrt::hresult_error& e) {
            shellLog::write(format("nfc: the AID group %s was not registered (0x%08X): %s", name.c_str(), unsigned(e.code()), narrow(e.message()).c_str()));
            pushGroup(name, MEGLER_NFC_GROUP_FAILED);
        }
    });
}

void MEGLER_CB activateThunk(void*, const char* group, int policy) {
    std::string name = group;
    worker().post([name, policy] {
        try {
            SmartCardAppletIdGroupRegistration r = registrationOf(name);
            if (!r) return pushGroup(name, MEGLER_NFC_GROUP_FAILED);
            // (For a payment group Windows asks the user whether it is the card for tap to pay.)
            auto result = r.RequestActivationPolicyChangeAsync(SmartCardAppletIdGroupActivationPolicy(policy)).get();
            shellLog::write(format("nfc: the AID group %s asked to be %d: %d", name.c_str(), policy, int(result)));
            pushGroup(name, int(registrationOf(name).ActivationPolicy()));
        } catch (const winrt::hresult_error& e) {
            shellLog::write(format("nfc: the AID group %s: its policy not changed (0x%08X)", name.c_str(), unsigned(e.code())));
            pushGroup(name, MEGLER_NFC_GROUP_FAILED);
        }
    });
}

void MEGLER_CB respondThunk(void*, int conn, const unsigned char* data, int size) {
    SmartCardEmulatorApduReceivedEventArgs args{ nullptr };
    {
        std::lock_guard<std::mutex> lock(gMutex);
        auto it = gApdus.find(conn);
        if (it == gApdus.end()) return;
        args = it->second;
    }
    // (Not waited for: Windows sends it to the reader as it can.)
    args.TryRespondAsync(bufferOf(data, size_t(size > 0 ? size : 0)));
}

void MEGLER_CB settingsThunk(void*, int) {
    const megler_system_host system = systemHost::callbacks();
    if (system.open_url) system.open_url(system.user, "ms-settings:nfctransactions");
}

} // namespace

NfcHost& NfcHost::shared() {
    static NfcHost* const host = new NfcHost();
    return *host;
}

megler_nfc_host NfcHost::callbacks() {
    lookOnce();
    megler_nfc_host host = {};
    host.user = this;
    host.state = &stateThunk;
    host.reader = &readerThunk;
    host.transceive = &transceiveThunk;
    host.write_ndef = &writeNdefThunk;
    host.register_group = &registerGroupThunk;
    host.activate = &activateThunk;
    host.respond = &respondThunk;
    host.settings = &settingsThunk;
    return host;
}

std::string NfcHost::summary() {
    if (!waitLooked()) return "not known: Windows did not answer in time";
    std::lock_guard<std::mutex> lock(gMutex);
    return format("%s, %s, %s", gProximity ? "NDEF" : "no NDEF", gReader ? "a reader" : "no reader", gHce ? "card emulation" : "no card emulation");
}

void NfcHost::sessionRunning(bool running) {
    std::lock_guard<std::mutex> lock(gMutex);
    gSession = running;
}

bool NfcHost::backgroundActivated(IBackgroundTaskInstance const& task) {
    auto details = task.TriggerDetails().try_as<SmartCardTriggerDetails>();
    if (!details) return false;
    if (details.TriggerType() == SmartCardTriggerType::EmulatorAppletIdGroupRegistrationChanged) {
        // The user turned one of the app's groups on or off in Settings: each said again.
        BackgroundTaskDeferral deferral = task.GetDeferral();
        worker().post([deferral] {
            try {
                auto names = groupSettings();
                for (auto const& r : SmartCardEmulator::GetAppletIdGroupRegistrationsAsync().get())
                    for (auto const& [key, value] : names)
                        if (winrt::unbox_value<winrt::guid>(value) == r.Id()) pushGroup(narrow(key), int(r.ActivationPolicy()));
            } catch (...) {
            }
            deferral.Complete();
        });
        return true;
    }
    if (details.TriggerType() != SmartCardTriggerType::EmulatorHostApplicationActivated) return false;
    // A reader selected one of the app's AIDs: its APDUs to the app's session, each answered by respond, until it goes.
    const int conn = gNextConn++;
    BackgroundTaskDeferral deferral = task.GetDeferral();
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto finish = [deferral, done, conn] {
        if (done->exchange(true)) return;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            gApdus.erase(conn);
        }
        deferral.Complete();
    };
    SmartCardEmulator emulator = details.Emulator();
    emulator.ApduReceived([conn](SmartCardEmulator const&, SmartCardEmulatorApduReceivedEventArgs const& a) {
        std::vector<uint8_t> command = bytesOf(a.CommandApdu());
        bool session;
        {
            std::lock_guard<std::mutex> lock(gMutex);
            session = gSession;
            gApdus.insert_or_assign(conn, a);
        }
        if (!session) {
            // No app runs to answer: "no precise diagnosis", as a card that cannot answer now says.
            static const uint8_t busy[] = { 0x6F, 0x00 };
            a.TryRespondAsync(bufferOf(busy, sizeof(busy)));
            return;
        }
        megler_nfc_event e = {};
        e.kind = MEGLER_NFC_EVENT_APDU;
        e.conn = conn;
        e.data = command.data();
        e.size = int(command.size());
        push(e);
    });
    emulator.ConnectionDeactivated([conn, finish](SmartCardEmulator const&, SmartCardEmulatorConnectionDeactivatedEventArgs const& a) {
        megler_nfc_event e = {};
        e.kind = MEGLER_NFC_EVENT_DEACTIVATED;
        e.conn = conn;
        e.value = a.Reason() == SmartCardEmulatorConnectionDeactivatedReason::ConnectionRedirected ? 1 : 0;
        push(e);
        finish();
    });
    task.Canceled([finish](auto&&, auto&&) { finish(); });
    emulator.Start();
    shellLog::write(format("nfc: a reader's field: connection %d%s", conn, gSession ? "" : ", and no app session runs: answered 6F00"));
    return true;
}

} // namespace megler::app
