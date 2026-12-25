#include "pch.h"

#include "shell/ReportKey.h"

#include "shell/Files.h"
#include "shell/Platform.h"
#include "shell/ReportCrypto.h"
#include "shell/ReportText.h"
#include "shell/Settings.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include <winrt/Windows.Security.Credentials.h>
#include <winrt/Windows.Security.Credentials.UI.h>
#include <winrt/Windows.Security.Cryptography.Core.h>

#include <condition_variable>

namespace megler::app::reports {

const char* const systemIdSalt = "megler-reports/v1/system-id";

namespace {

using winrt::Windows::ApplicationModel::Core::CoreApplication;
using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Security::Credentials::KeyCredential;
using winrt::Windows::Security::Credentials::KeyCredentialAttestationStatus;
using winrt::Windows::Security::Credentials::KeyCredentialCreationOption;
using winrt::Windows::Security::Credentials::KeyCredentialManager;
using winrt::Windows::Security::Credentials::KeyCredentialStatus;
using winrt::Windows::Storage::Streams::Buffer;
using winrt::Windows::Storage::Streams::IBuffer;

/// The Windows Hello key's name, Megler's own (the Probe's is another).
constexpr wchar_t keyName[] = L"Megler compatibility reports";
/// Megler's setting: "on" once the user opted in.
constexpr const char* helloSetting = "megler.reports.hello";

std::wstring helloFile() { return platform::localStateDirectory() + L"\\reports\\hello.json"; }

std::string bytesOf(const IBuffer& b) { return b ? std::string(reinterpret_cast<const char*>(b.data()), b.Length()) : std::string(); }

IBuffer bufferOf(const std::string& s) {
    Buffer b{uint32_t(s.size())};
    b.Length(uint32_t(s.size()));
    if (!s.empty()) memcpy(b.data(), s.data(), s.size());
    return b;
}

std::string code(const winrt::hresult_error& e) { return format("0x%08X", unsigned(e.code())); }

std::string word(KeyCredentialStatus s) {
    switch (s) {
    case KeyCredentialStatus::Success: return "ok";
    case KeyCredentialStatus::NotFound: return "no such key";
    case KeyCredentialStatus::UserCanceled: return reportText::t("key.status.canceled");
    case KeyCredentialStatus::UserPrefersPassword: return reportText::t("key.status.password");
    case KeyCredentialStatus::SecurityDeviceLocked: return reportText::t("key.status.locked");
    default: return reportText::t("key.status.unknown");
    }
}

/// An async operation started on the UI thread (Windows Hello's dialogs need it) and waited for here: five minutes at the most
/// for a user's answer.
template <typename Op, typename Result> bool awaitOnUi(std::function<Op()> start, Result& out, std::string& error) {
    struct State {
        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
        Result result{nullptr};
        std::string error;
    };
    winrt::Windows::UI::Core::CoreDispatcher dispatcher{nullptr};
    try {
        dispatcher = CoreApplication::MainView().Dispatcher();
    } catch (const winrt::hresult_error&) {
    }
    if (!dispatcher) return error = "no window to show Windows Hello's dialog over", false;
    auto state = std::make_shared<State>();
    auto finish = [state](Result r, std::string e) {
        std::lock_guard<std::mutex> lock(state->mutex);
        state->result = r;
        state->error = std::move(e);
        state->done = true;
        state->cv.notify_all();
    };
    dispatcher.RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal, [start, finish] {
        try {
            Op op = start();
            op.Completed([finish](Op const& done, AsyncStatus status) {
                if (status == AsyncStatus::Completed) finish(done.GetResults(), {});
                else finish(nullptr, status == AsyncStatus::Canceled ? std::string("canceled") : format("0x%08X", unsigned(done.ErrorCode().value)));
            });
        } catch (const winrt::hresult_error& e) {
            finish(nullptr, code(e));
        }
    });
    std::unique_lock<std::mutex> lock(state->mutex);
    if (!state->cv.wait_for(lock, std::chrono::minutes(5), [&state] { return state->done; })) return error = "no answer in five minutes", false;
    out = state->result;
    error = state->error;
    return error.empty();
}

struct HelloRecord {
    std::string pub, attestation, chain;
    bool attested = false;
};

bool readHello(HelloRecord& r) {
    std::string text;
    Json j;
    if (!files::read(helloFile(), text) || !Json::parse(text, j)) return false;
    r.pub = j.get("pub").asString();
    r.attestation = j.get("attestation").asString();
    r.chain = j.get("chain").asString();
    r.attested = j.get("attested").asBool();
    return !r.pub.empty();
}

} // namespace

std::string attestationBlob(const std::string& statement, const std::string& chain) {
    const auto u32 = [](size_t n) {
        std::string s(4, '\0');
        for (int i = 0; i < 4; i++) s[size_t(i)] = char((n >> (8 * i)) & 0xFF);
        return s;
    };
    return u32(statement.size()) + statement + u32(chain.size()) + chain;
}

Json describe(const DeviceKey& key) {
    Json j = Json::object();
    j["kind"] = key.kind;
    if (!key.pub.empty()) j["pub"] = key.pub;
    if (!key.attestation.empty()) j["attestation"] = key.attestation;
    if (key.kind == "system-id") j["id_hash"] = key.idHash;
    return j;
}

std::string systemIdHash() {
    try {
        const auto info = winrt::Windows::System::Profile::SystemIdentification::GetSystemIdForPublisher();
        const std::string id = bytesOf(info.Id());
        if (id.empty()) return std::string();
        return crypto::hex(crypto::sha256(std::string(systemIdSalt) + id));
    } catch (...) {
        return std::string();
    }
}

namespace deviceKey {

bool helloChosen() { return settings::megler(helloSetting).value_or("") == "on"; }

DeviceKey current() {
    DeviceKey key;
    HelloRecord r;
    if (helloChosen() && readHello(r) && r.attested) {
        bool there = false;
        try {
            there = KeyCredentialManager::OpenAsync(keyName).get().Status() == KeyCredentialStatus::Success;
        } catch (const winrt::hresult_error&) {
        }
        if (there) {
            key.kind = "hello-attested";
            key.pub = r.pub;
            key.attestation = r.attestation;
            const std::string pub = r.pub;
            key.sign = [pub](const std::string& data, std::string& signature, std::string& error) {
                KeyCredential credential{nullptr};
                try {
                    const auto opened = KeyCredentialManager::OpenAsync(keyName).get();
                    if (opened.Status() != KeyCredentialStatus::Success) return error = word(opened.Status()), false;
                    credential = opened.Credential();
                } catch (const winrt::hresult_error& e) {
                    return error = code(e), false;
                }
                using Op = winrt::Windows::Foundation::IAsyncOperation<winrt::Windows::Security::Credentials::KeyCredentialOperationResult>;
                winrt::Windows::Security::Credentials::KeyCredentialOperationResult result{nullptr};
                const IBuffer buffer = bufferOf(data);
                if (!awaitOnUi<Op>([credential, buffer] { return credential.RequestSignAsync(buffer); }, result, error)) return false;
                if (result.Status() != KeyCredentialStatus::Success) return error = word(result.Status()), false;
                signature = bytesOf(result.Result());
                // (Checked here against the key kept: a signature the worker would refuse is not sent.)
                crypto::RsaPublic k;
                std::string der, why;
                if (crypto::unbase64(pub, der) && crypto::parsePublicKey(der, k, why) && !crypto::rsaVerify(k, data, signature))
                    return error = "Windows Hello's signature does not verify", false;
                return true;
            };
            return key;
        }
    }
    key.idHash = systemIdHash();
    if (!key.idHash.empty()) key.kind = "system-id";
    return key;
}

bool makeHello(std::string& said) {
    try {
        if (!KeyCredentialManager::IsSupportedAsync().get()) {
            said = reportText::t("key.helloUnavailable");
            return false;
        }
    } catch (const winrt::hresult_error& e) {
        said = reportText::t("key.helloFailed", {{"why", code(e)}});
        return false;
    }
    using Op = winrt::Windows::Foundation::IAsyncOperation<winrt::Windows::Security::Credentials::KeyCredentialRetrievalResult>;
    winrt::Windows::Security::Credentials::KeyCredentialRetrievalResult made{nullptr};
    std::string error;
    if (!awaitOnUi<Op>([] { return KeyCredentialManager::RequestCreateAsync(keyName, KeyCredentialCreationOption::ReplaceExisting); }, made, error) ||
        !made || made.Status() != KeyCredentialStatus::Success) {
        said = reportText::t("key.helloFailed", {{"why", error.empty() && made ? word(made.Status()) : error}});
        shellLog::write("reports: no Windows Hello key: " + said);
        return false;
    }
    const KeyCredential credential = made.Credential();
    HelloRecord r;
    std::string why;
    try {
        r.pub = crypto::base64(bytesOf(credential.RetrievePublicKey(
            winrt::Windows::Security::Cryptography::Core::CryptographicPublicKeyBlobType::X509SubjectPublicKeyInfo)));
        const auto attestation = credential.GetAttestationAsync().get();
        r.attested = attestation.Status() == KeyCredentialAttestationStatus::Success;
        if (r.attested) {
            // Protocol v1's attestation: u32 LE length || AttestationBuffer || u32 LE length || CertificateChainBuffer, the two
            // buffers as Windows gave them.
            const std::string statement = bytesOf(attestation.AttestationBuffer()), chain = bytesOf(attestation.CertificateChainBuffer());
            r.attestation = crypto::base64(attestationBlob(statement, chain));
            r.chain = crypto::base64(chain);
        } else {
            why = attestation.Status() == KeyCredentialAttestationStatus::NotSupported      ? "not supported"
                  : attestation.Status() == KeyCredentialAttestationStatus::TemporaryFailure ? "a temporary failure"
                                                                                              : "an unknown error";
        }
    } catch (const winrt::hresult_error& e) {
        why = code(e);
    }
    Json j = Json::object();
    j["pub"] = r.pub;
    j["attested"] = r.attested;
    j["attestation"] = r.attestation;
    j["chain"] = r.chain;
    files::makeDirectories(platform::localStateDirectory() + L"\\reports");
    files::write(helloFile(), j.pretty() + "\n");
    settings::setMegler(helloSetting, "on");
    said = reportText::t("key.helloMade", {{"how", r.attested ? reportText::t("key.helloAttested") : reportText::t("key.helloNotAttested", {{"why", why}})}});
    shellLog::write(std::string("reports: a Windows Hello key made, ") + (r.attested ? "attested by Windows" : "not attested: " + why));
    return true;
}

void dropHello() {
    settings::setMegler(helloSetting, "");
    files::remove(helloFile());
    try {
        KeyCredentialManager::DeleteAsync(keyName).get();
    } catch (const winrt::hresult_error&) {
    }
    shellLog::write("reports: the Windows Hello key deleted");
}

std::string describeForUser(const DeviceKey& key) {
    if (key.kind == "hello-attested") return reportText::t("key.hello");
    if (key.kind == "system-id") return reportText::t("key.systemId");
    return reportText::t("key.none");
}

} // namespace deviceKey

} // namespace megler::app::reports
