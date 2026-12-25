// The device key a compatibility report is signed with (docs/REPORTS.md), as far as the device can give one to an app
// (the Probe's TPM step found what that is: host/mg_tpm_probe.c, shell/TpmHello.cpp):
//   hello-attested  a Windows Hello key, which Windows attests through the TPM: made once the user opts in (Windows Hello
//                   asks for the PIN), kept, and asked to sign each report (Windows may ask for the PIN again);
//   system-id       no key: the system's id for Megler's publisher (SystemIdentification, from the TPM or UEFI where the
//                   device has one), hashed with the project's salt, so that reports of one device can be counted
//                   together and never traced to it;
//   none            neither.
// The kinds are a list a new one joins (a TPM key of the Platform Crypto Provider's, "tpm", which an app container may make
// but Windows does not attest for an app): the worker quarantines every report whose key is not attested.
#pragma once

#include "shell/ReportJson.h"

#include <functional>
#include <string>

namespace megler::app::reports {

struct DeviceKey {
    std::string kind = "none";     // "hello-attested", "tpm", "system-id", "none"
    std::string pub;               // base64 of its SubjectPublicKeyInfo, where it has a key
    std::string attestation;       // base64 of Windows' attestation, where it has one
    std::string idHash;            // "system-id": lower-case hex
    /// Signs (RSASSA-PKCS1-v1_5, SHA-256); null where the kind has no key. May ask the user (Windows Hello).
    std::function<bool(const std::string& data, std::string& signature, std::string& error)> sign;
};

/// The summary's "device_key": its kind and what it has.
Json describe(const DeviceKey& key);
/// Protocol v1's attestation before its base64: u32 LE length || Windows' AttestationBuffer || u32 LE length ||
/// CertificateChainBuffer.
std::string attestationBlob(const std::string& statement, const std::string& chain);

/// The system's id for the publisher hashed with the project's salt: SHA-256 of the salt and the id's bytes, in hex; empty
/// where Windows gives none.
std::string systemIdHash();
/// The salt (protocol v1's).
extern const char* const systemIdSalt;

namespace deviceKey {

/// The key the next report goes with: the Windows Hello key where the user opted in and it is still there, else the
/// system id, else none. Asks the user nothing. Off the UI thread.
DeviceKey current();
/// Whether the user opted in to the Windows Hello key (Settings).
bool helloChosen();
/// The Windows Hello key made (Windows Hello's dialog: the PIN) and Windows' attestation of it kept; `said` what came of it
/// for the user. Off the UI thread: it waits for the dialog, which is shown on the UI thread.
bool makeHello(std::string& said);
/// The opt-in taken back and the key deleted.
void dropHello();
/// What the kind is, for the form.
std::string describeForUser(const DeviceKey& key);

} // namespace deviceKey

} // namespace megler::app::reports
