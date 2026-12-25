// The Probe's TPM step, its Windows Runtime half (shell/Checks.cpp runs it after the core's, host/mg_tpm_probe.c): what
// an app may learn and do through Windows' own APIs without asking the user -- where the system's id for the publisher
// comes from (Windows.System.Profile.SystemIdentification: the TPM, UEFI, the registry; never the id), whether Windows
// Hello is set up and whether KeyCredentialManager keeps keys -- and the one way to a key whose attestation Windows makes
// for an app through its broker, a Windows Hello key (KeyCredentialManager.RequestCreateAsync, then
// KeyCredential.GetAttestationAsync), which shows Windows Hello's dialog: not done by the Probe, which says so, and done by
// the flag probe-tpm-hello for the owner to try by hand -- the attestation's status, kind and size, its certificate chain's
// issuer and subject names and whether it reaches a self-signed root, and the key deleted again (KeyCredentialManager
// .DeleteAsync). Nothing is sent anywhere; no id, serial number or public key is written.
#pragma once

#include <functional>
#include <string>

namespace megler::app::tpmHello {

/// The flag's name: LocalState\flags\probe-tpm-hello.
extern const wchar_t* const flagName;

/// Each line ("tpm-winrt: ...") to `say` as it is found, on the calling thread (a background one). With `prompt`, the
/// Windows Hello key is made, which shows Windows Hello's dialog on the UI thread and waits for the user (five minutes at
/// the most); without it nothing is shown. A key of the probe's left by an earlier run that did not end is deleted.
void probe(const std::function<void(const std::string&)>& say, bool prompt);

/// A name of a certificate of the device's own with what could tell one device from another taken out: any run of 12 hex
/// digits or more, any run of 16 base64 characters or more with two digits and both cases in it (and its padding):
/// "<id left out>".
std::string scrubbed(const std::string& name);

} // namespace megler::app::tpmHello
