#include "pch.h"

#include "shell/TpmHello.h"

#include "shell/Strings.h"

#include <winrt/Windows.Security.Credentials.h>
#include <winrt/Windows.Security.Credentials.UI.h>

#include <chrono>
#include <condition_variable>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace megler::app::tpmHello {

const wchar_t* const flagName = L"probe-tpm-hello";

namespace {

using winrt::Windows::ApplicationModel::Core::CoreApplication;
using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Foundation::IAsyncOperation;
using winrt::Windows::Security::Credentials::KeyCredential;
using winrt::Windows::Security::Credentials::KeyCredentialAttestationStatus;
using winrt::Windows::Security::Credentials::KeyCredentialCreationOption;
using winrt::Windows::Security::Credentials::KeyCredentialManager;
using winrt::Windows::Security::Credentials::KeyCredentialRetrievalResult;
using winrt::Windows::Security::Credentials::KeyCredentialStatus;
using winrt::Windows::Security::Credentials::UI::UserConsentVerifier;
using winrt::Windows::Security::Credentials::UI::UserConsentVerifierAvailability;
using winrt::Windows::Security::Cryptography::Certificates::Certificate;
using winrt::Windows::Security::Cryptography::Certificates::CmsAttachedSignature;
using winrt::Windows::Security::Cryptography::Certificates::CmsDetachedSignature;
using winrt::Windows::Storage::Streams::Buffer;
using winrt::Windows::Storage::Streams::IBuffer;
using winrt::Windows::System::Profile::SystemIdentification;
using winrt::Windows::System::Profile::SystemIdentificationSource;
using winrt::Windows::UI::Core::CoreDispatcher;
using winrt::Windows::UI::Core::CoreDispatcherPriority;

using Say = std::function<void(const std::string&)>;
using Clock = std::chrono::steady_clock;

/// The probe's Windows Hello key, made only with the flag and deleted again.
constexpr wchar_t keyName[] = L"Megler TPM probe";

unsigned msSince(Clock::time_point t0) {
    return unsigned(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count());
}

std::string code(const winrt::hresult_error& e) { return format("0x%08X", unsigned(e.code())); }

const char* word(KeyCredentialStatus s) {
    switch (s) {
    case KeyCredentialStatus::Success: return "ok";
    case KeyCredentialStatus::UnknownError: return "an unknown error";
    case KeyCredentialStatus::NotFound: return "no such key";
    case KeyCredentialStatus::UserCanceled: return "the user canceled";
    case KeyCredentialStatus::UserPrefersPassword: return "the user prefers a password";
    case KeyCredentialStatus::CredentialAlreadyExists: return "already there";
    case KeyCredentialStatus::SecurityDeviceLocked: return "the security device is locked";
    default: return "a status this probe does not know";
    }
}

const char* word(KeyCredentialAttestationStatus s) {
    switch (s) {
    case KeyCredentialAttestationStatus::Success: return "ATTESTED";
    case KeyCredentialAttestationStatus::UnknownError: return "an unknown error";
    case KeyCredentialAttestationStatus::NotSupported: return "not supported";
    case KeyCredentialAttestationStatus::TemporaryFailure: return "a temporary failure (Windows' AIK certificate not there yet?)";
    default: return "a status this probe does not know";
    }
}

const char* word(UserConsentVerifierAvailability a) {
    switch (a) {
    case UserConsentVerifierAvailability::Available: return "set up";
    case UserConsentVerifierAvailability::DeviceNotPresent: return "not on this device";
    case UserConsentVerifierAvailability::NotConfiguredForUser: return "not set up for the user";
    case UserConsentVerifierAvailability::DisabledByPolicy: return "turned off by a policy";
    case UserConsentVerifierAvailability::DeviceBusy: return "busy";
    default: return "in a state this probe does not know";
    }
}

const char* word(SystemIdentificationSource s) {
    switch (s) {
    case SystemIdentificationSource::None: return "nowhere (none)";
    case SystemIdentificationSource::Tpm: return "the TPM";
    case SystemIdentificationSource::Uefi: return "UEFI";
    case SystemIdentificationSource::Registry: return "the registry";
    default: return "a source this probe does not know";
    }
}

IBuffer bufferOf(const uint8_t* data, size_t size) {
    Buffer b{static_cast<uint32_t>(size)};
    b.Length(uint32_t(size));
    if (size) memcpy(b.data(), data, size);
    return b;
}

/// The length of the DER element at `p` (header and content), 0 where it is not one within `n` bytes; `head` its header.
size_t derLength(const uint8_t* p, size_t n, size_t& head) {
    if (n < 2) return 0;
    size_t len = p[1];
    head = 2;
    if (len & 0x80) {
        const size_t bytes = len & 0x7F;
        if (bytes == 0 || bytes > 3 || n < 2 + bytes) return 0;
        len = 0;
        for (size_t k = 0; k < bytes; k++) len = (len << 8) | p[2 + k];
        head += bytes;
    }
    return head + len <= n ? head + len : 0;
}

/// The certificates in a buffer -- a PKCS #7 SignedData's, or DER ones after another -- and in `kind` which.
std::vector<Certificate> certificatesIn(const IBuffer& buffer, std::string& kind) {
    static const uint8_t signedData[] = {0x06, 0x09, 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x07, 0x02};
    std::vector<Certificate> out;
    const uint8_t* p = buffer ? buffer.data() : nullptr;
    const size_t n = buffer ? buffer.Length() : 0;
    size_t head = 0;
    if (!n || p[0] != 0x30 || !derLength(p, n, head)) {
        kind = n ? format("not DER (it starts %02X)", p[0]) : "empty";
        return out;
    }
    if (n >= head + sizeof(signedData) && !memcmp(p + head, signedData, sizeof(signedData))) {
        kind = "PKCS #7";
        try {
            for (const Certificate& c : CmsAttachedSignature(buffer).Certificates()) out.push_back(c);
        } catch (const winrt::hresult_error&) {
            try {
                for (const Certificate& c : CmsDetachedSignature(buffer).Certificates()) out.push_back(c);
            } catch (const winrt::hresult_error& e) {
                kind = "PKCS #7 that Windows would not read, " + code(e);
            }
        }
        return out;
    }
    kind = "DER certificates";
    for (size_t at = 0; at < n;) {
        const size_t len = p[at] == 0x30 ? derLength(p + at, n - at, head) : 0;
        if (!len) break;
        try {
            out.push_back(Certificate(bufferOf(p + at, len)));
        } catch (const winrt::hresult_error& e) {
            kind += ", one Windows would not read (" + code(e) + ")";
        }
        at += len;
    }
    return out;
}

/// A Windows Hello key's attestation by Windows (no dialog): its status, kind, size and certificates' names.
void attest(const Say& line, const KeyCredential& credential) {
    const auto t0 = Clock::now();
    try {
        const auto result = credential.GetAttestationAsync().get();
        const IBuffer attestation = result.AttestationBuffer(), chain = result.CertificateChainBuffer();
        std::string magic;
        if (attestation && attestation.Length() >= 4)
            for (uint32_t i = 0; i < 4; i++) magic += char(attestation.data()[i] >= 0x20 && attestation.data()[i] < 0x7F ? attestation.data()[i] : '.');
        line(format("KeyCredential.GetAttestationAsync (%u ms): %s, the attestation %u bytes%s%s%s, its certificate chain %u bytes", msSince(t0),
                    word(result.Status()), attestation ? unsigned(attestation.Length()) : 0u, magic.empty() ? "" : " starting \"",
                    magic.c_str(), magic.empty() ? "" : "\"", chain ? unsigned(chain.Length()) : 0u));
        std::string kind;
        const std::vector<Certificate> certificates = certificatesIn(chain, kind);
        bool rooted = false;
        line(format("  the chain: %s, %u certificate%s", kind.c_str(), unsigned(certificates.size()), certificates.size() == 1 ? "" : "s"));
        for (size_t i = 0; i < certificates.size(); i++) {
            const std::string issuer = narrow(certificates[i].Issuer()), subject = narrow(certificates[i].Subject());
            if (issuer == subject && !issuer.empty()) rooted = true;
            line(format("  certificate %u: issuer \"%s\", subject \"%s\"", unsigned(i + 1), issuer.c_str(), scrubbed(subject).c_str()));
        }
        if (!certificates.empty())
            line(rooted ? "  the chain reaches a self-signed root" : "  the chain does NOT reach a self-signed root: its root is not in the buffer");
        if (const IBuffer key = credential.RetrievePublicKey()) line(format("  the key's public half: %u bytes (not written)", unsigned(key.Length())));
    } catch (const winrt::hresult_error& e) {
        line(format("KeyCredential.GetAttestationAsync: %s %s (%u ms)", code(e).c_str(), narrow(e.message()).c_str(), msSince(t0)));
    }
}

/// The probe's key deleted (no dialog), and looked for again.
void removeKey(const Say& line) {
    const auto t0 = Clock::now();
    try {
        KeyCredentialManager::DeleteAsync(keyName).get();
        const KeyCredentialStatus again = KeyCredentialManager::OpenAsync(keyName).get().Status();
        line(format("KeyCredentialManager.DeleteAsync (%u ms): looked for again, %s", msSince(t0),
                    again == KeyCredentialStatus::NotFound ? "gone" : word(again)));
    } catch (const winrt::hresult_error& e) {
        line(format("KeyCredentialManager.DeleteAsync: %s (%u ms) -- THE KEY MAY BE LEFT", code(e).c_str(), msSince(t0)));
    }
}

/// RequestCreateAsync on the UI thread, which shows Windows Hello's dialog, waited for (five minutes at the most).
KeyCredentialRetrievalResult requestCreate(const Say& line) {
    struct State {
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
        KeyCredentialRetrievalResult result{nullptr};
        std::string error;
    };
    CoreDispatcher dispatcher{nullptr};
    try {
        dispatcher = CoreApplication::MainView().Dispatcher();
    } catch (const winrt::hresult_error&) {
    }
    if (!dispatcher) {
        line("no window to show Windows Hello's dialog over: no key made");
        return nullptr;
    }
    auto state = std::make_shared<State>();
    auto finish = [state](KeyCredentialRetrievalResult result, std::string error) {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->result = result;
        state->error = std::move(error);
        state->done = true;
        state->cv.notify_all();
    };
    dispatcher.RunAsync(CoreDispatcherPriority::Normal, [finish] {
        try {
            const IAsyncOperation<KeyCredentialRetrievalResult> op =
                KeyCredentialManager::RequestCreateAsync(keyName, KeyCredentialCreationOption::ReplaceExisting);
            op.Completed([finish](const IAsyncOperation<KeyCredentialRetrievalResult>& done, AsyncStatus status) {
                if (status == AsyncStatus::Completed) finish(done.GetResults(), {});
                else finish(nullptr, status == AsyncStatus::Canceled ? std::string("canceled") : format("0x%08X", unsigned(done.ErrorCode().value)));
            });
        } catch (const winrt::hresult_error& e) {
            finish(nullptr, code(e));
        }
    });
    std::unique_lock<std::mutex> lock(state->mutex);
    if (!state->cv.wait_for(lock, std::chrono::minutes(5), [&state] { return state->done; })) {
        line("Windows Hello's dialog had no answer within five minutes");
        return nullptr;
    }
    if (!state->error.empty()) line("KeyCredentialManager.RequestCreateAsync: " + state->error);
    return state->result;
}

void run(const Say& line, bool prompt) {
    auto t0 = Clock::now();
    try {
        const auto info = SystemIdentification::GetSystemIdForPublisher();
        line(format("SystemIdentification.GetSystemIdForPublisher (%u ms): the system's id for the publisher comes from %s (the id itself not written)",
                    msSince(t0), word(info.Source())));
    } catch (const winrt::hresult_error& e) {
        line(format("SystemIdentification.GetSystemIdForPublisher: %s (%u ms)", code(e).c_str(), msSince(t0)));
    }
    t0 = Clock::now();
    try {
        line(format("Windows Hello: %s (UserConsentVerifier, %u ms)", word(UserConsentVerifier::CheckAvailabilityAsync().get()), msSince(t0)));
    } catch (const winrt::hresult_error& e) {
        line(format("Windows Hello: UserConsentVerifier %s", code(e).c_str()));
    }
    t0 = Clock::now();
    try {
        const bool supported = KeyCredentialManager::IsSupportedAsync().get();
        line(format("KeyCredentialManager.IsSupportedAsync (%u ms): %s", msSince(t0), supported ? "keys of Windows Hello's can be made" : "NO keys of Windows Hello's"));
        if (!supported) return;
        // A key of the probe's that an earlier run made and did not delete (no dialog for any of this).
        t0 = Clock::now();
        const KeyCredentialRetrievalResult left = KeyCredentialManager::OpenAsync(keyName).get();
        if (left.Status() == KeyCredentialStatus::Success) {
            line(format("a Windows Hello key an earlier probe left (%u ms): its attestation, then deleted", msSince(t0)));
            attest(line, left.Credential());
            removeKey(line);
        } else if (left.Status() != KeyCredentialStatus::NotFound) {
            line(format("KeyCredentialManager.OpenAsync of the probe's key (%u ms): %s", msSince(t0), word(left.Status())));
        }
    } catch (const winrt::hresult_error& e) {
        line(format("KeyCredentialManager: %s %s (%u ms)", code(e).c_str(), narrow(e.message()).c_str(), msSince(t0)));
        return;
    }
    if (!prompt) {
        line("a Windows Hello key and Windows' attestation of it (KeyCredentialManager.RequestCreateAsync, then KeyCredential.GetAttestationAsync) need "
             "Windows Hello's dialog: not asked; the flag probe-tpm-hello asks");
        return;
    }
    line("the flag probe-tpm-hello: a Windows Hello key made, which shows Windows Hello's dialog");
    t0 = Clock::now();
    const KeyCredentialRetrievalResult made = requestCreate(line);
    if (!made) return;
    line(format("KeyCredentialManager.RequestCreateAsync (%u ms): %s", msSince(t0), word(made.Status())));
    if (made.Status() != KeyCredentialStatus::Success) return;
    attest(line, made.Credential());
    removeKey(line);
}

} // namespace

std::string scrubbed(const std::string& name) {
    std::string out;
    const size_t n = name.size();
    for (size_t i = 0; i < n;) {
        size_t hex = 0, b64 = 0, digits = 0, upper = 0, lower = 0;
        while (i + hex < n && isxdigit(static_cast<unsigned char>(name[i + hex]))) hex++;
        for (char c; i + b64 < n && (isalnum(static_cast<unsigned char>(c = name[i + b64])) || c == '+' || c == '/'); b64++) {
            digits += c >= '0' && c <= '9';
            upper += c >= 'A' && c <= 'Z';
            lower += c >= 'a' && c <= 'z';
        }
        if (hex >= 12) {
            out += "<id left out>";
            i += hex;
        } else if (b64 >= 16 && digits >= 2 && upper && lower) {
            out += "<id left out>";
            i += b64;
            for (int pad = 0; pad < 2 && i < n && name[i] == '='; pad++) i++; // its padding
        } else {
            out += name[i++];
        }
    }
    return out;
}

void probe(const Say& say, bool prompt) {
    const Say line = [&say](const std::string& text) { say("tpm-winrt: " + text); };
    // In the multithreaded apartment, on a thread of its own: the check's thread has none, and waits here.
    std::thread worker([&line, prompt] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try {
            run(line, prompt);
        } catch (const winrt::hresult_error& e) {
            line(format("%s %s", code(e).c_str(), narrow(e.message()).c_str()));
        } catch (...) {
            line("an exception");
        }
        winrt::uninit_apartment();
    });
    worker.join();
}

} // namespace megler::app::tpmHello
