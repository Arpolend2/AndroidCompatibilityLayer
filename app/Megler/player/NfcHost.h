// The phone's NFC controller for an Android app's android.nfc: megler_nfc_host (core/include/megler.h) over
// Windows.Networking.Proximity and Windows.Devices.SmartCards (docs/NFC.md). The core and the framework keep Android's side
// (the tags, their technologies, the app's AID groups and the routing of a reader's APDUs among its services,
// core/src/run/mg_nfc.c and megler.Nfc); this does what the controller does and hands each answer over as an event
// (megler_nfc_push).
//
// What the phone has is looked for once, on a thread of the multithreaded apartment of this host's own, when the host is
// first asked for: Windows' ProximityDevice, its smart card readers of the kind Nfc, its SmartCardEmulator and whether it
// emulates cards for apps (IsHostCardEmulationSupported). Every call returns at once: the work is queued to that thread.
//
//   reader        tags wanted: the reader's CardAdded is a TAG -- its UID by PC/SC's GET DATA (FF CA 00 00 00), its
//                 technologies from its answer to reset (PC/SC part 3: an ISO 14443-4 card's historical bytes, or a
//                 storage card's standard and name) -- and ProximityDevice's NDEF message of the same tap an NDEF (with the
//                 size WriteableTag said); CardRemoved a TAG_LOST.
//   transceive    an APDU through the card's SmartCardConnection; NFC-A's READ (30) and WRITE (A2) of a type 2 tag as PC/SC's
//                 READ BINARY and UPDATE BINARY; any other frame refused.
//   write_ndef    ProximityDevice's PublishBinaryMessage("NDEF:WriteTag"), WRITTEN when Windows says it was written.
//   register_group, activate  SmartCardEmulator's AID groups, of the type Host, registered by the app's package (Windows
//                 keeps them; the group's registration id is kept in the package's local settings by the core's name for
//                 it), and the background task of SmartCardTrigger EmulatorHostApplicationActivated registered once a process, in
//                 the app's own process (no entry point: Application::OnBackgroundActivated, backgroundActivated below).
//   respond       the reader's last command APDU of that connection answered (TryRespondAsync).
//   settings      the phone's NFC settings (ms-settings:nfctransactions), through the system host.
//
// Nothing of this has run on a phone yet (docs/NFC.md, "What is done").
#pragma once

#include "megler.h"

#include <winrt/base.h>

#include <string>

namespace winrt::Windows::ApplicationModel::Background {
struct IBackgroundTaskInstance;
}

namespace megler::app {

class NfcHost {
public:
    static NfcHost& shared();
    NfcHost(const NfcHost&) = delete;
    NfcHost& operator=(const NfcHost&) = delete;

    /// The callbacks for megler_run_config.nfc, with this as their user; the phone is looked at from now on.
    megler_nfc_host callbacks();
    /// What was found, in a line (waits for the looking to end).
    std::string summary();
    /// A session of the app's runs (Session): a reader's APDUs go to it; without one they are answered 6F 00 at once.
    void sessionRunning(bool running);

    /// App::OnBackgroundActivated: a SmartCardTrigger's task -- a reader that selected one of the app's AIDs, or the user
    /// who turned one of its groups on or off in Settings. False for any other task.
    static bool backgroundActivated(winrt::Windows::ApplicationModel::Background::IBackgroundTaskInstance const& task);

private:
    NfcHost() = default;
};

} // namespace megler::app
