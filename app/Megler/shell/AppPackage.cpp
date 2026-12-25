#include "pch.h"

#include "shell/AppPackage.h"
#include "shell/Arm64Runtime.h"

#include "megler.h"
#include "library/Library.h"
#include "player/Session.h"
#include "shell/BundledApks.h"
#include "shell/ExtendedExecution.h"
#if defined(MEGLER_XBOX)
#include "shell/DevicePortal.h"
#endif
#include "shell/Files.h"
#include "shell/Graphics.h"
#include "shell/OwnUpdate.h"
#include "shell/PackageVersions.h"
#include "shell/PickedFile.h"
#include "shell/Placement.h"
#include "shell/Platform.h"
#include "shell/Settings.h"
#include "shell/SharedApks.h"
#include "shell/ShellLog.h"
#include "shell/Strings.h"
#include "shell/Text.h"

#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Management.Deployment.h>
#include <winrt/Windows.System.Power.h>

#include <activation.h>
#include <roapi.h>

#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <thread>

// Left out of the app partition by the SDK's headers, in every Windows's kernelbase all the same (the core declares it so
// too: core/src/host/mg_host_win32.c).
extern "C" __declspec(dllimport) HMODULE WINAPI GetModuleHandleW(LPCWSTR moduleName);

namespace megler::app::appPackage {

using namespace winrt;
using namespace winrt::Windows::ApplicationModel;
using namespace winrt::Windows::Storage;

namespace {

/// A "key=value" line's value, or empty.
std::string iniValue(const std::string& text, const char* key) {
    const std::string k = std::string(key) + "=";
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, k.size(), k) == 0) return line.substr(k.size());
        at = end + 1;
    }
    return {};
}

/// `xml` (a package's manifest) with its Identity's Version set to `version`; empty where it has none.
std::string withIdentityVersion(const std::string& xml, const std::string& version) {
    size_t tag = xml.find("<Identity");
    while (tag != std::string::npos && tag + 9 < xml.size() && xml[tag + 9] != ' ' && xml[tag + 9] != '\t' && xml[tag + 9] != '\r' &&
           xml[tag + 9] != '\n')
        tag = xml.find("<Identity", tag + 9);
    if (tag == std::string::npos) return {};
    const size_t end = xml.find('>', tag);
    if (end == std::string::npos) return {};
    for (size_t at = xml.find("Version=\"", tag); at != std::string::npos && at < end; at = xml.find("Version=\"", at + 9)) {
        const char before = xml[at - 1];
        if (before != ' ' && before != '\t' && before != '\r' && before != '\n') continue; // (not MinVersion and the like)
        const size_t value = at + 9, close = xml.find('"', value);
        if (close == std::string::npos || close > end) return {};
        return xml.substr(0, value) + version + xml.substr(close);
    }
    return {};
}

/// This package's own version, as Windows has it.
std::string ownPackageVersion() {
    const auto v = Package::Current().Id().Version();
    return format("%u.%u.%u.%u", unsigned(v.Major), unsigned(v.Minor), unsigned(v.Build), unsigned(v.Revision));
}

/// The version of the Megler this is, or that made this app's own package (madeByVersion).
std::string versionString() { return madeByVersion(ownPackageVersion()); }

bool sameName(const std::wstring& a, const wchar_t* b) { return _wcsicmp(a.c_str(), b) == 0; }

/// A folder and everything in it; false at the first failure. With `missingOnly`, a file already there as large is left.
bool copyTree(const std::wstring& from, const std::wstring& to, uint64_t& copied, bool missingOnly = false) {
    if (!files::makeDirectories(to)) return false;
    for (const auto& name : files::list(from, L"*")) {
        if (missingOnly && files::exists(to + L"\\" + name) && files::size(to + L"\\" + name) == files::size(from + L"\\" + name)) continue;
        if (!files::copy(from + L"\\" + name, to + L"\\" + name)) return false;
        copied += files::size(to + L"\\" + name);
    }
    for (const auto& name : files::listFolders(from, L"*"))
        if (!copyTree(from + L"\\" + name, to + L"\\" + name, copied, missingOnly)) return false;
    return true;
}

/// A name a package's part may have as it is (core/src/appx/mg_appx.c): letters, digits, '.', '-', '_' and '/'.
bool plainName(const std::string& name) {
    for (char c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_' || c == '/'))
            return false;
    return !name.empty();
}

/// Megler's own files for an app's package: all of the install folder but what the package gets in its own form (the
/// manifest, resources.pri, MeglerApp.ini, app\), what the packaging adds (block map, content types, signature,
/// AppxMetadata), and what an app's package has no use for (Android's files, which are shared; the self-test's
/// libraries; the demos; the codec samples of the auto runs; the template its resources.pri is made from; Mesa's freedreno,
/// some 20 MB, and its licences, but `withMesa`, for an app that goes by it: shell/Graphics.h).
void collect(const std::wstring& root, const std::wstring& rel, std::vector<std::pair<std::string, std::wstring>>& out,
             std::vector<std::string>& skipped, bool withMesa, bool withArm64) {
    const std::wstring dir = rel.empty() ? root : root + L"\\" + rel;
    for (const auto& name : files::list(dir, L"*")) {
        if (rel.empty() && (sameName(name, L"AppxManifest.xml") || sameName(name, L"AppxBlockMap.xml") ||
                            sameName(name, L"[Content_Types].xml") || sameName(name, L"AppxSignature.p7x") || sameName(name, L"MeglerApp.ini") ||
                            sameName(name, L"resources.pri") || (!withMesa && graphics::isMesaFile(name)) ||
                            (!withArm64 && (sameName(name, L"megler-arm64-runtime.dll") || sameName(name, L"megler-core-arm64.so")))))
            continue;
        std::string zip = narrow(rel.empty() ? name : rel + L"\\" + name);
        for (char& c : zip)
            if (c == '\\') c = '/';
        if (!plainName(zip)) {
            skipped.push_back(zip);
            continue;
        }
        out.emplace_back(zip, dir + L"\\" + name);
    }
    // (bitgapps, Google's APKs Megler offers in its library, some 100 MB: an app's own package has its app, and the services
    // it hosts come from the shared folder's services\ -- each package of before carried them all the same.)
    for (const auto& name : files::listFolders(dir, L"*")) {
        if (rel.empty() && (sameName(name, L"android") || sameName(name, L"android-arm64") || sameName(name, L"selftest") || sameName(name, L"demo") ||
                            sameName(name, L"codec") || sameName(name, L"app") || sameName(name, L"AppxMetadata") ||
                            sameName(name, L"appx-template") || sameName(name, L"bitgapps") ||
                            (!withMesa && graphics::isMesaFolder(name))))
            continue;
        collect(root, rel.empty() ? name : rel + L"\\" + name, out, skipped, withMesa, withArm64);
    }
}

std::string oneLine(std::string s) {
    for (char& c : s)
        if (c == '\r' || c == '\n') c = ' ';
    return s;
}

/*
 * AddPackageAsync onto `volume` (the one Megler's apps are kept on, or Megler's own: installWithPackageManager), or with none
 * named where there is none. Where Windows has not that call or will not take a volume with it (E_NOINTERFACE, E_NOTIMPL or
 * E_INVALIDARG thrown), with none named too, said once; whatever else it throws or answers is the caller's.
 */
winrt::Windows::Management::Deployment::DeploymentResult addPackage(winrt::Windows::Management::Deployment::PackageManager const& manager,
                                                                    winrt::Windows::Foundation::Uri const& package,
                                                                    winrt::Windows::Management::Deployment::DeploymentOptions options,
                                                                    winrt::Windows::Management::Deployment::PackageVolume const& volume) {
    if (volume) {
        try {
            return manager.AddPackageAsync(package, nullptr, options, volume).get();
        } catch (hresult_error const& e) {
            const int32_t code = e.code();
            if (code != E_NOINTERFACE && code != E_NOTIMPL && code != E_INVALIDARG) throw;
            static std::atomic<bool> said{false};
            if (!said.exchange(true))
                shellLog::write(format("app package: Windows would not take a package volume with an install (0x%08x): packages go where "
                                       "Windows puts new apps",
                                       unsigned(code)));
        }
    }
    return manager.AddPackageAsync(package, nullptr, options).get();
}

}  // namespace

std::string describeCapabilities(int capabilities) {
    // (In Megler's language, shell/Text.h: capability.*.)
    if (capabilities < 0) return i18n::t("capability.all");
    static const struct {
        int cap;
        const char* key;
    } names[] = {{MEGLER_APPX_CAP_NETWORK, "network"},          {MEGLER_APPX_CAP_PICTURES, "pictures"},
                 {MEGLER_APPX_CAP_VIDEOS, "videos"},            {MEGLER_APPX_CAP_MUSIC, "music"},
                 {MEGLER_APPX_CAP_WEBCAM, "camera"},            {MEGLER_APPX_CAP_MICROPHONE, "microphone"},
                 {MEGLER_APPX_CAP_LOCATION, "location"},        {MEGLER_APPX_CAP_CHAT, "sms"},
                 {MEGLER_APPX_CAP_CALL_HISTORY, "callHistory"}, {MEGLER_APPX_CAP_BLUETOOTH, "bluetooth"},
                 {MEGLER_APPX_CAP_WIFI, "wifi"},                {MEGLER_APPX_CAP_VOIP, "voip"},
                 {MEGLER_APPX_CAP_NFC, "nfc"}};
    std::string out;
    for (const auto& n : names)
        if (capabilities & n.cap) out += (out.empty() ? "" : ", ") + i18n::t(std::string("capability.") + n.key);
    return out.empty() ? i18n::t("capability.none") : out;
}

namespace {

/// The logos of a package (Megler's are Assets\*.png, drawn by Assets\make-assets.ps1): each file, its size, and how much of
/// its shorter side the icon takes. The same names and sizes as Megler's, which resources.pri's template lists.
struct Logo {
    const char* name;
    int width, height;
    double iconFraction;
};
constexpr Logo kLogos[] = {
    {"Assets/StoreLogo.png", 50, 50, 0.92},
    {"Assets/Square44x44Logo.png", 44, 44, 0.92},
    {"Assets/Square150x150Logo.png", 150, 150, 0.66},
    {"Assets/Wide310x150Logo.png", 310, 150, 0.66},
    {"Assets/SplashScreen.png", 620, 300, 0.6},
};

/// An icon of `width` x `height` fitted in a square of `side`, its proportions kept.
void fit(uint32_t width, uint32_t height, int side, int& w, int& h) {
    const double scale = double(side) / double(std::max(width, height));
    w = std::max(1, int(width * scale + 0.5));
    h = std::max(1, int(height * scale + 0.5));
}

/// The app's icon (megler_apk_icon's bytes: PNG, or WebP, which WIC on the phone has no codec for and the core decodes)
/// drawn in the middle of each of a package's logos, on nothing: the tile's colour shows round it. Each as a PNG, named as
/// in the package; none when the icon is no picture this reads.
std::vector<std::pair<std::string, std::string>> drawLogos(const std::string& icon) {
    using namespace winrt::Windows::Graphics::Imaging;
    using namespace winrt::Windows::Storage::Streams;
    std::vector<std::pair<std::string, std::string>> out;
    const auto* bytes = reinterpret_cast<const uint8_t*>(icon.data());
    try {
        int webpWidth = 0, webpHeight = 0;
        const bool webp = megler_webp_size(bytes, icon.size(), &webpWidth, &webpHeight) && webpWidth > 0 && webpHeight > 0;
        BitmapDecoder decoder{nullptr};
        if (!webp) {
            InMemoryRandomAccessStream stream;
            DataWriter writer(stream);
            writer.WriteBytes(array_view<const uint8_t>(bytes, bytes + icon.size()));
            writer.StoreAsync().get();
            writer.DetachStream();
            stream.Seek(0);
            decoder = BitmapDecoder::CreateAsync(stream).get();
        }
        const uint32_t iconWidth = webp ? uint32_t(webpWidth) : decoder.PixelWidth(), iconHeight = webp ? uint32_t(webpHeight) : decoder.PixelHeight();
        for (const Logo& logo : kLogos) {
            // The icon at its size, B, G, R, A premultiplied.
            int w = 0, h = 0;
            fit(iconWidth, iconHeight, int(std::min(logo.width, logo.height) * logo.iconFraction + 0.5), w, h);
            std::vector<uint8_t> pixels(size_t(w) * h * 4);
            if (webp) {
                if (!megler_webp_decode(bytes, icon.size(), pixels.data(), w, h, w * 4)) return {};
            } else {
                BitmapTransform transform;
                transform.ScaledWidth(uint32_t(w));
                transform.ScaledHeight(uint32_t(h));
                transform.InterpolationMode(BitmapInterpolationMode::Fant);
                const auto data = decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Premultiplied, transform,
                                                            ExifOrientationMode::IgnoreExifOrientation, ColorManagementMode::DoNotColorManage)
                                      .get()
                                      .DetachPixelData();
                if (data.size() < pixels.size()) return {};
                memcpy(pixels.data(), data.data(), pixels.size());
            }
            // In the middle of the logo, the rest transparent; and its alpha made straight again, as a PNG has it.
            std::vector<uint8_t> canvas(size_t(logo.width) * logo.height * 4, 0);
            const int x0 = (logo.width - w) / 2, y0 = (logo.height - h) / 2;
            for (int y = 0; y < h; y++) {
                const uint8_t* from = &pixels[size_t(y) * w * 4];
                uint8_t* to = &canvas[(size_t(y0 + y) * logo.width + x0) * 4];
                for (int x = 0; x < w; x++, from += 4, to += 4) {
                    const unsigned a = from[3];
                    for (int c = 0; c < 3; c++) to[c] = a ? uint8_t(std::min(255u, (from[c] * 255u + a / 2) / a)) : 0;
                    to[3] = uint8_t(a);
                }
            }
            InMemoryRandomAccessStream png;
            auto encoder = BitmapEncoder::CreateAsync(BitmapEncoder::PngEncoderId(), png).get();
            encoder.SetPixelData(BitmapPixelFormat::Bgra8, BitmapAlphaMode::Straight, uint32_t(logo.width), uint32_t(logo.height), 96.0,
                                 96.0, array_view<const uint8_t>(canvas.data(), canvas.data() + canvas.size()));
            encoder.FlushAsync().get();
            std::string file(size_t(png.Size()), '\0');
            DataReader reader(png.GetInputStreamAt(0));
            reader.LoadAsync(uint32_t(file.size())).get();
            reader.ReadBytes(array_view<uint8_t>(reinterpret_cast<uint8_t*>(file.data()), reinterpret_cast<uint8_t*>(file.data()) + file.size()));
            out.emplace_back(logo.name, std::move(file));
        }
    } catch (hresult_error const& e) {
        shellLog::write(format("app package: the app's icon could not be drawn on its tiles: 0x%08x ", unsigned(e.code())) + narrow(e.message()));
        return {};
    }
    return out;
}

/// Use a kept icon first. Recover it from the APK and its splits when the cache is missing or invalid.
std::vector<std::pair<std::string, std::string>> logosForKeptApk(const std::wstring& apk, const std::wstring& libraryIcon) {
    const std::wstring keptIcon = apk + L".icon";
    std::string icon;
    if (files::read(keptIcon, icon) && !icon.empty()) {
        auto logos = drawLogos(icon);
        if (!logos.empty()) return logos;
    }
    if (!libraryIcon.empty() && _wcsicmp(libraryIcon.c_str(), keptIcon.c_str()) != 0 &&
        files::read(libraryIcon, icon) && !icon.empty()) {
        auto logos = drawLogos(icon);
        if (!logos.empty()) return logos;
    }

    const std::wstring splitsPath = Library::splitsDirFor(apk);
    const std::string splits = files::exists(splitsPath) ? narrow(splitsPath) : std::string();
    uint8_t* bytes = nullptr;
    size_t size = 0;
    const bool found = megler_apk_icon_splits(narrow(apk).c_str(), splits.empty() ? nullptr : splits.c_str(), &bytes, &size);
    if (found && bytes && size > 0) icon.assign(reinterpret_cast<const char*>(bytes), size);
    else icon.clear();
    if (bytes) megler_free(bytes);
    if (icon.empty()) return {};

    auto logos = drawLogos(icon);
    if (!logos.empty()) {
        const std::wstring part = keptIcon + L".part";
        if (!files::write(part, icon) || !files::move(part, keptIcon)) {
            shellLog::write(format("app package: the recovered icon could not be kept beside the APK (error %lu)", GetLastError()));
            files::remove(part);
        }
    }
    return logos;
}

}  // namespace

std::wstring sharedFolder() {
    static const std::wstring path = [] {
        try {
            return std::wstring(ApplicationData::Current().GetPublisherCacheFolder(L"shared").Path());
        } catch (...) {
            return std::wstring();
        }
    }();
    return path;
}

const SingleApp& single() {
    static const SingleApp app = [] {
        SingleApp s;
        std::string text;
        const std::wstring install = platform::installDirectory();
        if (!files::read(install + L"\\MeglerApp.ini", text)) return s;
        s.package = iniValue(text, "package");
        s.label = iniValue(text, "label");
        const std::string apk = iniValue(text, "apk"), root = iniValue(text, "root");
        const std::wstring shared = sharedFolder();
        // Since 645 the app's APK is in the shared folder (make: apk=shared:apks\<identity>\<token>); before, in the package.
        // Where Windows gave the package no shared folder (one on a memory card may have none), neither is anywhere: both left
        // empty, and nothing is looked for at the drive's root ("" + "\apks\..."). The app's screen says why it cannot start
        // (singleAppProblem).
        if (apk.rfind("shared:", 0) == 0)
            s.apkFolder = shared.empty() ? std::wstring() : shared + L"\\" + widen(apk.substr(7));
        else
            s.apkFolder = install + L"\\" + widen(apk);
        if (!shared.empty() && !root.empty()) s.androidRoot = shared + L"\\" + widen(root);
        const std::string arm64Root = iniValue(text, "arm64Root");
        if (!shared.empty() && !arm64Root.empty()) s.arm64Root = shared + L"\\" + widen(arm64Root);
        s.megler = widen(iniValue(text, "megler"));
        s.gles = iniValue(text, "gles");
        shellLog::write("app package: this is " + s.package + "'s own package; " +
                        (shared.empty() ? std::string("Windows gave it no shared folder, where its APK and Android's files are")
                                        : "Android's files in " + narrow(s.androidRoot) + ", its APK in " + narrow(s.apkFolder)));
        return s;
    }();
    return app;
}

bool mesaChoosable() {
    // (A phone's alone: the ARM64 package, which Windows 10 Mobile's arm64 builds and ARM64 PCs share, carries Mesa for the
    // Lumia 950 and 950 XL, and Mesa's D3DKMT core knows no PC's Snapdragon: an app set to it there would get ANGLE.)
    static const bool choosable = isSingleApp() ? !single().gles.empty()
                                                : graphics::hasMesaFiles(platform::installDirectory()) &&
                                                  (platform::isMobile() || platform::isXbox());
    return choosable;
}

std::string glesFor(const std::string& package) {
    if (!mesaChoosable()) return "angle";
    return graphics::resolve(package.empty() ? std::nullopt : settings::app(package, settings::gles), settings::megler(settings::gles),
                             graphics::packageDefault(platform::installDirectory()), true);
}

const std::string& singleAppProblem() {
    static const std::string problem = [] {
        const SingleApp& app = single();
        if (app.package.empty()) return std::string();
        const std::wstring shared = sharedFolder(), apk = app.apkFolder.empty() ? std::wstring() : app.apkFolder + L"\\app.apk";
        const placement::Missing missing = placement::missingFor(shared, apk, app.androidRoot);
        if (missing == placement::Missing::nothing) return std::string();
        const char* what = missing == placement::Missing::sharedFolder ? "Windows gave it no shared folder"
                           : missing == placement::Missing::apk        ? "its APK is not in the shared folder, or cannot be read there"
                                                                       : "Android's files are not in the shared folder";
        shellLog::write("app package: " + app.package + " cannot start: " + what + " (its APK looked for as " + narrow(apk) +
                        ", Android's files in " + narrow(app.androidRoot) + "); " +
                        placement::summary(platform::installDirectory(), platform::localStateDirectory(), shared));
        return placement::missingText(missing, app.label.empty() ? app.package : app.label, shared, platform::isMobile());
    }();
    return problem;
}

const std::string& meglerOnCard() {
    static const std::string text = [] {
        if (isSingleApp()) return std::string();
        const std::wstring install = platform::installDirectory(), shared = sharedFolder();
        const bool onCard = platform::isMobile() && !placement::onSystemDrive(install);
        const std::string said = placement::meglerOnCardText(onCard, shared.empty(), platform::isMobile());
        shellLog::write("app package: Megler's folders: " + placement::summary(install, platform::localStateDirectory(), shared) +
                        (onCard ? "; Megler is on the memory card" : "") +
                        (said.empty() ? "" : "; with no shared folder none of its apps can be installed as an app of its own"));
        return said;
    }();
    return text;
}

const std::wstring& linkScheme() {
    static const std::wstring scheme = [] {
        std::string manifest;
        const std::string tag = "<uap:Protocol Name=\"";
        if (files::read(platform::installDirectory() + L"\\AppxManifest.xml", manifest)) {
            const size_t at = manifest.find(tag), end = at == std::string::npos ? at : manifest.find('"', at + tag.size());
            if (end != std::string::npos && end > at + tag.size()) return widen(manifest.substr(at + tag.size(), end - at - tag.size()));
        }
        return std::wstring(L"megler");
    }();
    return scheme;
}

std::wstring meglerFamilyName() {
    const auto id = Package::Current().Id();
    if (!isSingleApp()) return std::wstring(id.FamilyName());
    // (A test identity's app was handed to megler: as Megler_<publisher id>, which was not there: Windows asked which of the
    // release's Megler and its apps should open it, and the one picked looked for the APK in its own shared folder.)
    return !single().megler.empty() ? single().megler : L"Megler_" + std::wstring(id.PublisherId());
}

void takeHandover() {
    const SingleApp& app = single();
    const std::wstring shared = sharedFolder();
    if (app.package.empty() || shared.empty()) return;
    const std::wstring package = widen(app.package), handover = shared + L"\\handover\\" + package;
    if (!files::exists(handover + L"\\complete")) return;
    // The app's private files where the core keeps them (core/src/run/mg_run.c: <data>\apps\<package>\data); its own
    // until now put aside, and put back if the copy fails.
    const std::wstring own = platform::localStateDirectory() + L"\\apps\\" + package + L"\\data", aside = own + L".before-megler";
    const bool hadOwn = files::exists(own);
    if (hadOwn) {
        files::removeTree(aside);
        if (!files::move(own, aside)) {
            shellLog::write(format("app package: the app's own private files could not be put aside (error %lu): Megler's not taken", GetLastError()));
            return;
        }
    }
    uint64_t copied = 0;
    if (!copyTree(handover + L"\\data", own, copied)) {
        shellLog::write(format("app package: the private files Megler handed over could not be copied (error %lu): taken at the next start", GetLastError()));
        files::removeTree(own);
        if (hadOwn) files::move(aside, own);
        return;
    }
    // "complete" first: once it is gone, nothing is taken again, whatever of the rest stays.
    files::remove(handover + L"\\complete");
    files::removeTree(handover);
    shellLog::write("app package: the private files Megler handed over taken, " + formattedByteCount(copied) +
                    (hadOwn ? "; the app's own are in " + narrow(aside) : std::string()));
}

namespace {

/// The name of this build's folder of Android's files in the shared folder (android\<name>): its version, and on any Windows
/// but a phone's the ABI of its native code too. The shared folder is the publisher's, which an x86 and an x64 Megler of one
/// version both have on one PC: an x64 645's apps found the x86 one's files there ("libnativehelper.so: not a shared object
/// of x86_64"). A phone's (32-bit ARM) keeps the name it always had.
std::string androidRootName() {
#if defined(_M_ARM64)
    return versionString() + "-arm64-v8a";
#elif defined(_M_X64)
    return versionString() + "-x86_64";
#elif defined(_M_IX86)
    return versionString() + "-x86";
#else
    return versionString();
#endif
}

/// The newest folder under `apks` (apks\<identity>) that holds a whole copy of an APK (app.apk, and each of `splits` in
/// app.apk.splits); empty: none.
std::wstring keptCopy(const std::wstring& apks, const std::vector<std::wstring>& splits) {
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileExW((apks + L"\\*").c_str(), FindExInfoBasic, &found, FindExSearchLimitToDirectories, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE) return std::wstring();
    std::wstring best;
    FILETIME bestTime = {};
    do {
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || found.cFileName[0] == L'.') continue;
        const std::wstring name = found.cFileName;
        if (name.size() > 5 && name.compare(name.size() - 5, 5, L".part") == 0) continue;
        const std::wstring dir = apks + L"\\" + name;
        bool whole = files::exists(dir + L"\\app.apk");
        for (size_t i = 0; whole && i < splits.size(); i++) whole = files::exists(dir + L"\\app.apk.splits\\" + splits[i]);
        if (whole && (best.empty() || CompareFileTime(&found.ftLastWriteTime, &bestTime) > 0)) {
            best = dir;
            bestTime = found.ftLastWriteTime;
        }
    } while (FindNextFileW(find, &found));
    FindClose(find);
    return best;
}

/// The folder of the shared folder `entry`'s files are kept in for its package (make), in `folder`: the entry's own when it is
/// there already (an app whose package was made before: nothing is copied), else a new one, apks\<identity>\<token>, its APK
/// and splits copied into it (`picked`: read where it was picked), byte for byte (files::mend), and put in place whole; then
/// its report, its icon and the build its report is of, as the library has them now. Empty, or why not.
std::string keepInShared(const ApkEntry& entry, const std::string& identity, const std::vector<std::wstring>& splits,
                         const PickedFile* picked, const std::function<void(const std::string&)>& progress, std::wstring& folder) {
    if (sharedFolder().empty()) return i18n::t("make.noSharedFolder.apk");
    const std::wstring apks = sharedFolder() + L"\\apks\\" + widen(identity);
    if (entry.path.size() > apks.size() + 1 && _wcsnicmp(entry.path.c_str(), (apks + L"\\").c_str(), apks.size() + 1) == 0 &&
        files::exists(entry.path)) {
        folder = entry.path.substr(0, entry.path.find_last_of(L'\\'));
    } else if (!picked && !files::exists(entry.path) && !(folder = keptCopy(apks, splits)).empty()) {
        // The library's APK has gone (deleted to make room on the phone), but the copy its package was made from is still in
        // the shared folder: the package is made again from that one.
        shellLog::write("app package: " + identity + "'s APK is gone from the library (" + narrow(entry.path) +
                        "): its copy in the shared folder is used (" + narrow(folder) + ")");
    } else {
        progress(i18n::t("make.copyingApk"));
        FILETIME time;
        GetSystemTimeAsFileTime(&time);
        folder = apks + L"\\" + widen(format("%08lx%08lx-%08lx", time.dwHighDateTime, time.dwLowDateTime, GetCurrentProcessId()));
        const std::wstring part = folder + L".part";
        files::removeTree(part);
        if (!files::makeDirectories(part)) return format("The APK's folder in the shared folder could not be made (error %lu).", GetLastError());
        uint64_t mended = 0;
        const auto put = [&mended](const std::wstring& from, const std::wstring& to) {
            uint64_t more = 0;
            const bool whole = files::copyWhole(from, to, more);
            mended += more;
            return whole;
        };
        // The library's copy of an APK Megler's package brings (bitgapps) is not copied on: the package's own is. A Lumia 650's
        // copy of Google Play Store, made before copies were compared with what they were made from, had bytes of its own,
        // and its app's APK in the shared folder took them along byte for byte (shell/BundledApks.h).
        const std::wstring bundled = picked ? std::wstring() : bundledApks::originalOf(entry.path);
        std::string error;
        if (picked)
            error = picked->copyTo(part + L"\\app.apk");
        else if (!put(bundled.empty() ? entry.path : bundled, part + L"\\app.apk"))
            error = format("The APK could not be copied to the shared folder (error %lu).", GetLastError());
        if (error.empty() && !splits.empty() && !files::makeDirectory(part + L"\\app.apk.splits"))
            error = format("The folder of the split APKs in the shared folder could not be made (error %lu).", GetLastError());
        for (size_t i = 0; error.empty() && i < splits.size(); i++)
            if (!put(entry.splitsDir + L"\\" + splits[i], part + L"\\app.apk.splits\\" + splits[i]))
                error = format("The split APK %s could not be copied to the shared folder (error %lu).", narrow(splits[i]).c_str(), GetLastError());
        if (error.empty() && !files::move(part, folder))
            error = format("The APK's folder in the shared folder could not be put in place (error %lu).", GetLastError());
        if (!error.empty()) {
            const DWORD why = GetLastError();
            files::removeTree(part);
            // A full drive (ERROR_DISK_FULL, 112; ERROR_HANDLE_DISK_FULL, 39) said as such, with what it has and what the APKs
            // take. The shared folder is Windows' publisher cache, in the user's Local AppData: on a phone always the phone's
            // memory (C:), an SD card or not (docs/PER-APP-PACKAGES.md). A Lumia with a card said only "error 112" (Minion Rush).
            if (why == ERROR_DISK_FULL || why == ERROR_HANDLE_DISK_FULL) {
                uint64_t need = files::size(picked || bundled.empty() ? entry.path : bundled);
                for (const auto& split : splits) need += files::size(entry.splitsDir + L"\\" + split);
                ULARGE_INTEGER free = {};
                const bool known = GetDiskFreeSpaceExW(sharedFolder().c_str(), &free, nullptr, nullptr) != 0;
                return format("The APK could not be copied to the shared folder: its drive is full (%s free, %s needed; error %lu). "
                              "The shared folder is always in the phone's memory (C:), even when apps are on an SD card: free some "
                              "space there and make the package again.",
                              known ? formattedByteCount(free.QuadPart).c_str() : "how much is not known",
                              need ? formattedByteCount(need).c_str() : "how much is not known", why);
            }
            return error;
        }
        if (mended)
            shellLog::write(format("app package: %llu bytes of the APK's copy in the shared folder differed after the copy, and were written again",
                                   (unsigned long long)mended));
        shellLog::write("app package: the APK copied to " + narrow(folder) + ", " + formattedByteCount(entry.size) +
                        (bundled.empty() ? std::string() : ", from Megler's package's " + narrow(bundled.substr(bundled.find_last_of(L'\\') + 1))));
    }
    // Small: each written beside and moved into place.
    const std::wstring cached = Library::instance().directory() + L"\\" + widen(entry.id);
    const std::wstring icon = !entry.iconPath.empty() && files::exists(entry.iconPath) ? entry.iconPath : entry.path + L".icon";
    const std::pair<std::wstring, const wchar_t*> besides[] = {{files::exists(cached + L".json") ? cached + L".json" : entry.path + L".json", L"app.apk.json"},
                                                             {icon, L"app.apk.icon"},
                                                             {Library::instance().directory() + L"\\reports.version", L"reports.version"}};
    for (const auto& [from, name] : besides) {
        const std::wstring to = folder + L"\\" + name;
        if (_wcsicmp(from.c_str(), to.c_str()) == 0 || !files::exists(from)) continue;
        if (sameName(name, L"app.apk.icon") && files::exists(to)) continue;
        if (!files::copy(from, to + L".part") || !files::move(to + L".part", to))
            shellLog::write(format("app package: %s could not be put beside the APK in the shared folder (error %lu)", narrow(name).c_str(), GetLastError()));
    }
    return std::string();
}

}  // namespace

bool hasKeptCopy(const std::string& androidPackage) {
    if (androidPackage.empty() || sharedFolder().empty()) return false;
    char identity[64] = {};
    megler_appx_app_identity(androidPackage.c_str(), identity, sizeof(identity));
    return !keptCopy(sharedFolder() + L"\\apks\\" + widen(identity), {}).empty();
}

Made make(const ApkEntry& entry, const std::function<void(const std::string&)>& progress, const PickedFile* picked,
          const std::string& installedVersion) {
    Made made;
    auto fail = [&made](std::string why) {
        made.error = std::move(why);
        shellLog::write("app package: " + made.error);
        return made;
    };
    // (One of Megler's own texts: in the language for the screens, in English for the log.)
    auto failSaying = [&made](const char* key) {
        made.error = i18n::t(key);
        shellLog::write("app package: " + i18n::english([key] { return i18n::t(key); }));
        return made;
    };
    const ApkReport& r = entry.report;
    if (!entry.analysed || !r.valid || r.package.empty()) return fail("The APK hasn't been read.");
    // An app in several APKs (an .apks or .xapk unpacked) has its splits beside the base, in app\app.apk.splits, where the
    // library looks for them (Library::splitsDirFor). Their names are the unpacking's (core/src/apk/mg_bundle.c).
    std::vector<std::wstring> splits;
    if (!entry.splitsDir.empty()) {
        splits = files::list(entry.splitsDir, L"*");
        for (const auto& name : splits)
            if (!plainName(narrow(name))) return fail("A split APK's name can't go in a package as it is: " + narrow(name));
        if (splits.empty()) {
            const std::string folder = narrow(entry.splitsDir);
            made.error = i18n::t("make.splitsMissing", {{"folder", folder}});
            shellLog::write("app package: " + i18n::english([&] { return i18n::t("make.splitsMissing", {{"folder", folder}}); }));
            return made;
        }
    }
    const std::wstring shared = sharedFolder();
    // (Its manifest declares the publisher cache folder: Windows gives none where Megler is installed on a memory card.)
    if (shared.empty())
        return failSaying(platform::isMobile() ? "make.noSharedFolder.phone" : "make.noSharedFolder.pc");
    const std::wstring install = platform::installDirectory(), local = platform::localStateDirectory();
    const std::string version = versionString();
    // PickedFile can be opened by the core through the broker before keepInShared copies it.
    // Its temporary alias does not have Windows file attributes, so use the APK report here.
    const bool withArm64 = arm64Runtime::needsTranslation(entry);
    if (withArm64 && !arm64Runtime::canPackage(entry)) return fail(arm64Runtime::packagingProblem(entry));

    // Android's libcore and framework, once for each build: every app's package of this build reads them there.
    const std::wstring root = shared + L"\\android\\" + widen(androidRootName());
    if (!files::exists(root + L"\\complete")) {
        if (!files::exists(install + L"\\android")) return fail("This Megler carries no Android libcore and framework (built without --libcore).");
        progress(i18n::t("make.copyingAndroid"));
        files::removeTree(root);
        uint64_t copied = 0;
        files::makeDirectory(shared + L"\\android");
        if (!copyTree(install + L"\\android", root, copied)) {
            const DWORD why = GetLastError();
            // A drive that is full (ERROR_DISK_FULL, 112; ERROR_HANDLE_DISK_FULL, 39) said as such, with what it has and what
            // Android's files take, and what had been copied of them taken away again: an Xbox said only "error 112"
            // (issue #101).
            if (why == ERROR_DISK_FULL || why == ERROR_HANDLE_DISK_FULL) {
                files::removeTree(root);
                ULARGE_INTEGER free = {};
                const uint64_t need = files::treeSize(install + L"\\android");
                const bool known = GetDiskFreeSpaceExW(shared.c_str(), &free, nullptr, nullptr) != 0;
                return fail(format("Android's files could not be copied to the shared folder: its drive is full (%s free, %s needed; error %lu). "
                                   "Free some space on it and make the package again.",
                                   known ? formattedByteCount(free.QuadPart).c_str() : "how much is not known", formattedByteCount(need).c_str(), why));
            }
            return fail(format("Android's files could not be copied to the shared folder (error %lu).", why));
        }
        files::write(root + L"\\complete", version);
        shellLog::write("app package: Android's files copied to " + narrow(root) + ", " + formattedByteCount(copied));
    }

    std::string arm64Root;
    if (withArm64 && r.engine == "java") {
        arm64Root = "android\\" + version + "-arm64-translated";
        const std::wstring target = shared + L"\\" + widen(arm64Root);
        if (!files::exists(target + L"\\complete") || !arm64Runtime::hasAndroidRoot(target)) {
            progress("Copying the ARM64 Android files to the shared folder (once for this build)…");
            uint64_t copied = 0;
            if (!copyTree(install + L"\\android-arm64", target, copied) || !arm64Runtime::hasAndroidRoot(target) ||
                !files::write(target + L"\\complete", version))
                return fail(format("The ARM64 Android files could not be copied to the shared folder (error %lu).", GetLastError()));
            shellLog::write("app package: ARM64 Android files copied to " + narrow(target) + ", " + formattedByteCount(copied));
        }
    }

    // The app's data in Megler, once for each app: the first package made of it takes it along, so that the app goes on
    // where it was. Its part of Android's storage (Android/data, Android/obb, whatever else it has there) is copied to
    // the shared folder's, which is the separate apps' storage; its private files (/data/data) to handover\<package> in
    // the shared folder, which the separate app takes into its own LocalState at its next start (takeHandover). What the
    // separate app had in Android/data is kept aside, not removed. Megler keeps its own. Later packages leave the separate
    // app's data alone, but for the expansion files (an .xapk's OBB), copied each time where they are missing. Once Megler's
    // own storage is the shared folder's (meglersStorageShared), its part of it is the app's already: only the private files go.
    const bool sameStorage = meglersStorageShared();
    const std::wstring package = widen(r.package);
    const std::wstring inMegler = local + L"\\apps\\" + package, inShared = shared + L"\\apps\\" + package;
    const std::wstring handedOver = inShared + L"\\megler-data.txt", handover = shared + L"\\handover\\" + package;
    const bool handOver = !files::exists(handedOver);
    if (handOver) {
        const session::Snapshot running = session::snapshot();
        if (running.apkId == entry.id && (running.state == session::State::starting || running.state == session::State::running))
            return failSaying("make.appRunning");
        uint64_t copied = 0;
        if (!sameStorage && files::exists(inMegler + L"\\sdcard")) {
            progress(i18n::t("make.copyingFiles"));
            const std::wstring data = inShared + L"\\sdcard\\Android\\data\\" + package, aside = inShared + L"\\Android-data.before-megler";
            // (A make that failed after this has left a copy of Megler's there and the separate app's own aside: that stays.)
            if (files::exists(data) && !files::exists(aside) && !files::move(data, aside))
                return fail(format("The separate app's own Android/data could not be put aside (error %lu).", GetLastError()));
            files::removeTree(data);
            if (!copyTree(inMegler + L"\\sdcard", inShared + L"\\sdcard", copied, true))
                return fail(format("The app's files could not be copied to the shared storage (error %lu).", GetLastError()));
        }
        if (files::exists(inMegler + L"\\data")) {
            progress(i18n::t("make.copyingPrivate"));
            files::removeTree(handover);
            if (!copyTree(inMegler + L"\\data", handover + L"\\data", copied) || !files::write(handover + L"\\complete", version))
                return fail(format("The app's private files could not be copied to the shared folder (error %lu).", GetLastError()));
        }
        shellLog::write("app package: the app's data in Megler copied for the separate app, " + formattedByteCount(copied));
    } else if (!sameStorage) {
        const std::wstring obb = L"\\sdcard\\Android\\obb\\" + package;
        if (files::exists(inMegler + obb)) {
            progress(i18n::t("make.copyingObb"));
            uint64_t copied = 0;
            if (!copyTree(inMegler + obb, inShared + obb, copied, true))
                return fail(format("The app's expansion files could not be copied to the shared storage (error %lu).", GetLastError()));
            shellLog::write("app package: the expansion files in " + narrow(inShared + obb) + ", " + formattedByteCount(copied) + " copied");
        }
    }

    progress(i18n::t("make.signingKey"));
    const std::wstring signing = local + L"\\signing";
    files::makeDirectory(signing);
    char err[400] = {};
    const std::string publisher = narrow(Package::Current().Id().Publisher());
    megler_appx_key* key = megler_appx_key_open(narrow(signing + L"\\key.bin").c_str(), narrow(signing + L"\\MeglerApps.cer").c_str(),
                                            publisher.c_str(), err, sizeof(err));
    if (!key) return fail(std::string("The signing key could not be made or read: ") + err);
    struct KeyCloser {
        megler_appx_key* key;
        ~KeyCloser() { megler_appx_key_close(key); }
    } closer{key};

    std::string meglerManifest;
    if (!files::read(install + L"\\AppxManifest.xml", meglerManifest)) return fail("Megler's own manifest could not be read.");
    char identity[64] = {};
    megler_appx_app_identity(r.package.c_str(), identity, sizeof(identity));
    made.identity = identity;
    made.version = appPackageVersion(installedVersion);
    {
        // Its full name as Megler's is made: "<name>_<version>_<processor>__<publisher id>", the version the package's own.
        const auto id = Package::Current().Id();
        const std::string meglerFull = narrow(std::wstring(id.FullName())), meglerName = narrow(std::wstring(id.Name()));
        made.fullName = identity + std::string("_") + made.version +
                        meglerFull.substr(std::min(meglerFull.size(), meglerName.size() + 1 + ownPackageVersion().size()));
    }

    // resources.pri: XAML wants one whose resource map has the package's name. Megler carries one made for a placeholder
    // as long as every app package's name, and the name goes in its place (core/src/appx/mg_appx_pri.c).
    std::string priTemplate, priFacts;
    if (!files::read(install + L"\\appx-template\\resources.pri", priTemplate) || !files::read(install + L"\\appx-template\\resources.txt", priFacts))
        return fail("This Megler carries no template of an app package's resources.pri (appx-template).");
    std::string pri(priTemplate.size(), '\0');
    if (!megler_appx_pri_rename(reinterpret_cast<const uint8_t*>(priTemplate.data()), priTemplate.size(), iniValue(priFacts, "placeholder").c_str(),
                              uint32_t(strtoul(iniValue(priFacts, "tail1").c_str(), nullptr, 10)),
                              uint32_t(strtoul(iniValue(priFacts, "tail2").c_str(), nullptr, 10)), identity,
                              reinterpret_cast<uint8_t*>(pri.data()), err, sizeof(err)))
        return fail(std::string("The package's resources.pri could not be made: ") + err);

    const std::wstring outDir = local + L"\\packages";
    files::makeDirectory(outDir);
    made.appx = outDir + L"\\" + widen(identity) + L".appx";
    made.certificate = outDir + L"\\MeglerApps.cer";
    files::copy(signing + L"\\MeglerApps.cer", made.certificate);

    // Mesa's freedreno, some 20 MB of DLLs (shell/Graphics.h), goes in only for an app that goes by it now, its own setting
    // Graphics or Megler's: 58 apps' packages with it were 1.2 GB of a phone's. Changing it later makes the app's package to be
    // made again (ui/SeparateApps.cpp), which is why what went in is written down beside its APKs once it is made.
    const bool mesaHere = graphics::hasMesaFiles(install);
    made.mesa = mesaHere && glesFor(r.package) == "mesa";
    if (mesaHere)
        shellLog::write("app package: " + r.package + (made.mesa ? " goes by Mesa: its DLLs are in the package"
                                                                 : " goes by ANGLE: Mesa's DLLs are left out of the package"));
    std::vector<std::pair<std::string, std::wstring>> parts;
    std::vector<std::string> skipped;
    collect(install, L"", parts, skipped, made.mesa, withArm64);
    if (withArm64) shellLog::write("app package: including the ARM64 translator for " + r.package +
                                   (arm64Root.empty() ? "" : ", using " + arm64Root));
    for (const auto& s : skipped) shellLog::write("app package: left out, its name would need escaping: " + s);

    // The app's APK, its splits, its report and its icon in the shared folder, where the package's app reads them
    // (MeglerApp.ini: apk=shared:...) and Megler does too. In the package itself, as before 645, Megler could not read them
    // once Windows installed it as the Store installs an app: such a package shows another package none of its folders and
    // refuses it its files (error 5 on a Lumia 650, 644), and Megler kept a second copy of each such app's APK. One copy
    // now, which the app's next packages take as it is: Update All packs Megler's own files alone.
    std::wstring folder;
    if (const std::string error = keepInShared(entry, identity, splits, picked, progress, folder); !error.empty()) return fail(error);
    made.apkFolder = folder.substr(shared.size() + 1);
    // For a migrated app this shared copy can be the only one left.
    progress(i18n::t("make.drawingIcon"));
    const auto logos = logosForKeptApk(folder + L"\\app.apk", entry.iconPath);
    shellLog::write(logos.empty() ? std::string("app package: Megler's own logos, the app's icon is not drawn")
                                  : "app package: the app's icon drawn on " + std::to_string(logos.size()) + " logos");

    const std::string label = oneLine(entry.title());
    // What the package declares to Windows: what the app's permissions need and Megler's own, not everything Megler declares
    // (megler_appx_capabilities). A report an older core made says nothing of the permissions: Megler's, as before.
    const int capabilities = r.capabilities();
    shellLog::write("app package: " + r.package + " declares " + i18n::english([&] { return describeCapabilities(capabilities); }) + " to Windows, from " +
                    (r.permissionsKnown ? std::to_string(r.permissions.size()) + " permissions of its manifest" : std::string("a report that names no permissions")));
    char* manifest = megler_appx_app_manifest(meglerManifest.c_str(), r.package.c_str(), label.c_str(), logos.empty() ? nullptr : "transparent",
                                            nullptr, capabilities, err, sizeof(err));
    if (!manifest) return fail(std::string("The manifest could not be made: ") + err);
    // Megler's manifest carries Megler's version: the app's package has one of its own (appPackageVersion).
    const std::string manifestText = withIdentityVersion(manifest, made.version);
    megler_free(manifest);
    if (manifestText.empty()) return fail("Megler's manifest has no Identity Version to give the app's package a version of its own.");
    if (!installedVersion.empty())
        shellLog::write("app package: " + r.package + "'s package is " + made.version + ", the installed one " + installedVersion);
    // Which package is made with the folder, written down in it before the package exists (shell/SharedApks.h): a package
    // installed by another than Megler -- Windows's own installer (Open the Package), a file manager, Windows after Megler gave
    // up on it -- is known by its full name at the next listing, and its folder kept. Until this was written, such a folder was
    // removed an hour after it was begun, which installed.txt and the library did not name (a user's Candy Crush Saga, 673).
    if (!sharedApks::recordMade(folder, made.fullName))
        return fail(format("The record of the package beside its APK in the shared folder could not be written (error %lu).", GetLastError()));

    for (int attempt = 0;; attempt++) {
        progress(i18n::plural("make.packing", (long long)parts.size()));
        megler_appx* a = megler_appx_begin(narrow(made.appx).c_str(), err, sizeof(err));
        if (!a) return fail(std::string("The package could not be begun: ") + err);
        // And beside the package's file, which Windows's own installer may install whenever the user hands it the file: the folder
        // its app reads, kept while it waits. Written once the file is begun (a package Windows's installer holds open is not
        // begun again, and keeps the record it had); one that cannot be written goes, and every folder the app's package may read
        // is kept meanwhile, as for a package made before records.
        if (!sharedApks::recordWaiting(made.appx, made.apkFolder, made.fullName)) {
            shellLog::write(format("app package: %s.txt could not be written (error %lu): while the package waits, every folder of the app's "
                                   "APKs it may read is kept",
                                   narrow(made.appx).c_str(), GetLastError()));
            files::remove(made.appx + L".txt");
        }
        // (A failure on the way makes the rest fail at once; finish says what it was.)
        for (const auto& [name, path] : parts) {
            bool drawn = false;
            for (const auto& logo : logos) drawn = drawn || _stricmp(logo.first.c_str(), name.c_str()) == 0;
            if (!drawn) megler_appx_add_file(a, name.c_str(), narrow(path).c_str());
        }
        for (const auto& [name, png] : logos) megler_appx_add_data(a, name.c_str(), png.data(), png.size());
        megler_appx_add_data(a, "AppxManifest.xml", manifestText.data(), manifestText.size());
        megler_appx_add_data(a, "resources.pri", pri.data(), pri.size());
        // (megler=: the Megler the app hands APKs to and starts others through, by its package family name -- a test identity's is
        // not the release's.)
        // (gles=: whether Mesa's DLLs are in it, where Megler has them -- its own Settings offer Graphics then.)
        const std::string ini = "package=" + r.package + "\r\nlabel=" + label + "\r\napk=shared:" + narrow(made.apkFolder) + "\r\nroot=android\\" +
                                androidRootName() + "\r\nmegler=" + narrow(std::wstring(Package::Current().Id().FamilyName())) + "\r\n" +
                                (arm64Root.empty() ? std::string() : "arm64Root=" + arm64Root + "\r\n") +
                                (mesaHere ? std::string("gles=") + (made.mesa ? "mesa" : "angle") + "\r\n" : std::string());
        megler_appx_add_data(a, "MeglerApp.ini", ini.data(), ini.size());
        progress(i18n::t("make.signing"));
        if (megler_appx_finish(a, key, err, sizeof(err))) break;
        // (A file of Megler's own that could not be read at that moment -- on an Xbox one another partition has mapped -- is
        // tried again a moment later: the package begun again, twice at most.)
        if (attempt == 2 || !strstr(err, "reading ")) return fail(std::string("The package could not be made: ") + err);
        shellLog::write(std::string("app package: packing again in a second: ") + err);
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    shellLog::write("app package: " + narrow(made.appx) + " made, " + formattedByteCount(files::size(made.appx)) + ", for " + r.package);
    // Whether it has Mesa's DLLs, by its full name, for the Library to tell when the app's Graphics no longer match its package.
    if (mesaHere && !graphics::record(shared, made.identity, made.fullName, made.mesa))
        shellLog::write(format("app package: apks\\%s\\graphics.txt could not be written (error %lu): the Library takes the package for one "
                               "without Mesa",
                               made.identity.c_str(), GetLastError()));
    // The data handed over once: said only now, so that a make that failed hands it over again.
    if (handOver && (!files::makeDirectories(inShared) || !files::write(handedOver, "Megler " + version + " handed over " + r.package + "'s data in Megler\r\n")))
        shellLog::write("app package: " + narrow(handedOver) + " could not be written: the next package of the app hands its data over again");
    return made;
}

/*
 * Windows's deployment engine installs a package as the Store installs an app (ForceApplicationShutdown, which closes the
 * app the package updates -- Megler itself, for its own update -- or None), or, on Windows 10 Mobile, as a developer's
 * package (the option 0x8000, its MinDeploy's packaged developer deployment; the public DevelopmentMode, 2, is for a loose
 * manifest and refused for a package). A phone takes only so many developer's packages and refuses one more (0x80073d11,
 * ERROR_DEV_SIDELOAD_LIMIT_EXCEEDED: a Megler 575 could not install Aurora Store through the Device Portal, which installs
 * only so; a Lumia 650 had 20 of them, Megler's and its four apps' among them, each installed so by 612 to 639). The
 * Store's way is not a developer's deployment: it goes first, as WinArchive's developer, whose way of installing this is,
 * advised, and a developer's deployment only where it is refused. Each set of options is tried while the one before was
 * refused at once; a deployment that has begun is waited for.
 *
 * This is the only way Megler installs a package (since 0.1.0.612 its own update, since 0.1.0.614 the apps' packages). The
 * phone's Device Portal, which Megler sent packages to before and then where the engine refused, is asked nothing any more
 * (2026-11-07, the owner's wish): it installed only as a developer's deployment, which the engine's last tries are too, and
 * it took the package through Megler's memory, which a phone of 1 GB could not give a package of Megler's own size. What it
 * did besides -- installing the certificate an app's package is signed with, the first time -- is the user's to do once
 * where Windows does not trust it (untrustedCertificate: the app's page offers the certificate to Windows's own installer).
 *
 * Every try refused at once for access (E_ACCESSDENIED, thrown by the call or in its result) is Windows withholding the
 * restricted capability packageManagement, which Windows 10 Mobile grants a sideloaded app only with the capability part of
 * the phone's interop unlock (Interop Tools, Unlock: Interop/Cap Unlock and New Capability Engine Unlock, then a restart). A
 * user's phone with the basic unlock alone -- codeGeneration granted, Android code running -- refused all four tries so, and
 * the app's page said no more than "0x80070005 Access is denied." four times (Megler 0.1.0.671): the result says it apart
 * (InstallResult::accessDenied), and the shell says what to do (accessDeniedText).
 */
namespace {

/// Whether the flag file LocalState\flags\<name> is there (ui/UiShots.h): for a test of the way that is not taken first.
bool flagSet(const wchar_t* name) { return files::exists(platform::localStateDirectory() + L"\\flags\\" + name); }

#if !defined(MEGLER_XBOX)
/*
 * Windows.Phone.Management.Deployment.InstallationManager, the phone's own: the Store's way, and a company hub's, to the
 * packages of its own publisher. Declared here from the phone contract's metadata (winmdidl's IDL of
 * Windows.Phone.PhoneContract.winmd), as player/AudioHost.cpp declares AudioRoutingManager: the SDK's C++/WinRT headers have
 * no projection of the contract. Not on a PC, which has no such class.
 */
struct __declspec(uuid("929AA738-8D49-42AC-80C9-B4AD793C43F2")) __declspec(novtable) IInstallationManagerStatics : ::IInspectable {
    virtual HRESULT __stdcall AddPackageAsync(HSTRING title, void* sourceLocation, void** operation) = 0;
    virtual HRESULT __stdcall AddPackagePreloadedAsync(HSTRING title, void* sourceLocation, HSTRING instanceId, HSTRING offerId, void* license,
                                                       void** operation) = 0;
    virtual HRESULT __stdcall GetPendingPackageInstalls(void** items) = 0;
    virtual HRESULT __stdcall FindPackagesForCurrentPublisher(void** items) = 0;
    virtual HRESULT __stdcall FindPackages(void** items) = 0;
};

/// The packages of this app's publisher, as InstallationManager lists them; false, with why, where it would not.
bool publisherPackages(std::vector<Package>& out, std::string& why) {
    out.clear();
    try {
        const winrt::hstring name = L"Windows.Phone.Management.Deployment.InstallationManager";
        winrt::com_ptr<IInstallationManagerStatics> statics;
        HRESULT hr = RoGetActivationFactory(static_cast<HSTRING>(winrt::get_abi(name)), __uuidof(IInstallationManagerStatics), statics.put_void());
        if (FAILED(hr) || !statics) {
            why = format("there is no InstallationManager (0x%08X)", unsigned(hr));
            return false;
        }
        void* items = nullptr;
        hr = statics->FindPackagesForCurrentPublisher(&items);
        if (FAILED(hr) || !items) {
            why = format("FindPackagesForCurrentPublisher failed (0x%08X)", unsigned(hr));
            return false;
        }
        const winrt::Windows::Foundation::Collections::IIterable<Package> packages{items, winrt::take_ownership_from_abi};
        for (auto const& package : packages) out.push_back(package);
        return true;
    } catch (hresult_error const& e) {
        why = format("0x%08X %s", unsigned(e.code()), narrow(e.message()).c_str());
        return false;
    }
}

struct __declspec(uuid("7C6C2CBD-FA4A-4C8E-AB97-D959452F19E5")) __declspec(novtable) IInstallationManagerStatics2 : ::IInspectable {
    virtual HRESULT __stdcall RemovePackageAsync(HSTRING packageFullName, uint32_t removalOptions, void** operation) = 0;
    virtual HRESULT __stdcall RegisterPackageAsync(void* manifestUri, void* dependencyPackageUris, uint32_t deploymentOptions, void** operation) = 0;
    virtual HRESULT __stdcall FindPackagesByNamePublisher(HSTRING packageName, HSTRING packagePublisher, void** items) = 0;
};
struct __declspec(uuid("33E8EED5-0F7E-4473-967C-7D6E1C0E7DE1")) __declspec(novtable) IPackageInstallResult : ::IInspectable {
    virtual HRESULT __stdcall get_ProductId(HSTRING* value) = 0;
    virtual HRESULT __stdcall get_InstallState(int32_t* value) = 0; // Windows.Management.Deployment.PackageInstallState
};
struct __declspec(uuid("7149D909-3FF9-41ED-A717-2BC65FFC61D2")) __declspec(novtable) IPackageInstallResult2 : ::IInspectable {
    virtual HRESULT __stdcall get_ErrorText(HSTRING* value) = 0;
};
/// IAsyncOperationWithProgress<PackageInstallResult, UInt32>'s own methods, after IInspectable's, as its ABI lays them out.
struct __declspec(novtable) IInstallOperation : ::IInspectable {
    virtual HRESULT __stdcall put_Progress(void* handler) = 0;
    virtual HRESULT __stdcall get_Progress(void** handler) = 0;
    virtual HRESULT __stdcall put_Completed(void* handler) = 0;
    virtual HRESULT __stdcall get_Completed(void** handler) = 0;
    virtual HRESULT __stdcall GetResults(void** results) = 0;
};

/// InstallationManager's operation `raw` (taken over) waited for: true when it ended with the package installed (or
/// removed, `removing`); else false, and what it said in `said`.
bool waitInstallation(void* raw, bool removing, const std::function<void(const std::string&)>& progress, std::string& said) {
    const winrt::Windows::Foundation::IInspectable operation{raw, winrt::take_ownership_from_abi};
    const auto info = operation.as<winrt::Windows::Foundation::IAsyncInfo>();
    // (Twenty minutes of Megler's running: Windows installs on while Megler is suspended, and its answer is there at the resume.)
    const extendedExecution::Stopwatch began;
    while (info.Status() == winrt::Windows::Foundation::AsyncStatus::Started) {
        if (began.awakeMs() > 20 * 60000) {
            said = "it did not finish in 20 minutes";
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (info.Status() != winrt::Windows::Foundation::AsyncStatus::Completed) {
        said = format("0x%08x", unsigned(info.ErrorCode()));
        return false;
    }
    void* results = nullptr;
    const HRESULT hr = static_cast<IInstallOperation*>(winrt::get_abi(operation))->GetResults(&results);
    if (FAILED(hr) || !results) {
        said = format("its result could not be had (0x%08X)", unsigned(hr));
        return false;
    }
    winrt::com_ptr<IPackageInstallResult> result;
    result.attach(static_cast<IPackageInstallResult*>(results));
    int32_t state = -1;
    result->get_InstallState(&state);
    std::string text;
    if (const auto second = result.try_as<IPackageInstallResult2>()) {
        winrt::hstring error;
        if (SUCCEEDED(second->get_ErrorText(reinterpret_cast<HSTRING*>(winrt::put_abi(error))))) text = narrow(std::wstring(error));
    }
    // (PackageInstallState: 0 not installed, 1 staged, 2 installed, 6 paused.)
    const bool done = text.empty() && (removing ? state == 0 : state == 2);
    said = done ? std::string() : format("its state %d", int(state)) + (text.empty() ? std::string() : ", " + text);
    (void)progress;
    return done;
}

/// The package at `path` installed by InstallationManager, as the Store installs an app (AddPackageAsync): the way left
/// where Windows's deployment engine refuses Megler for access (no packageManagement without the interop unlock's capability
/// part). True when installed; else false, and what it said in `said`.
bool installByInstallationManager(const std::wstring& path, const std::function<void(const std::string&)>& progress, std::string& said) {
    try {
        const winrt::hstring name = L"Windows.Phone.Management.Deployment.InstallationManager";
        winrt::com_ptr<IInstallationManagerStatics> statics;
        HRESULT hr = RoGetActivationFactory(static_cast<HSTRING>(winrt::get_abi(name)), __uuidof(IInstallationManagerStatics), statics.put_void());
        if (FAILED(hr) || !statics) {
            said = format("there is no InstallationManager (0x%08X)", unsigned(hr));
            return false;
        }
        std::wstring uri = L"file:///" + path;
        std::replace(uri.begin(), uri.end(), L'\\', L'/');
        const winrt::Windows::Foundation::Uri source(uri);
        const std::wstring file = path.substr(path.find_last_of(L'\\') + 1);
        const winrt::hstring title(file.substr(0, file.find_last_of(L'.')));
        progress(i18n::t("install.step.store"));
        shellLog::flush();
        void* operation = nullptr;
        hr = statics->AddPackageAsync(static_cast<HSTRING>(winrt::get_abi(title)), winrt::get_abi(source), &operation);
        if (FAILED(hr) || !operation) {
            said = format("AddPackageAsync refused it (0x%08X)", unsigned(hr));
            return false;
        }
        return waitInstallation(operation, false, progress, said);
    } catch (hresult_error const& e) {
        said = format("0x%08x ", unsigned(e.code())) + narrow(e.message());
        return false;
    }
}

/// The package of `fullName` removed by InstallationManager (RemovePackageAsync), with its LocalState as Windows's package
/// manager removes it. True when removed; else false, and what it said in `said`.
bool removeByInstallationManager(const std::string& fullName, std::string& said) {
    try {
        const winrt::hstring name = L"Windows.Phone.Management.Deployment.InstallationManager";
        winrt::com_ptr<IInstallationManagerStatics2> statics;
        HRESULT hr = RoGetActivationFactory(static_cast<HSTRING>(winrt::get_abi(name)), __uuidof(IInstallationManagerStatics2), statics.put_void());
        if (FAILED(hr) || !statics) {
            said = format("there is no InstallationManager's RemovePackageAsync (0x%08X)", unsigned(hr));
            return false;
        }
        const winrt::hstring full(widen(fullName));
        void* operation = nullptr;
        hr = statics->RemovePackageAsync(static_cast<HSTRING>(winrt::get_abi(full)), 0, &operation);
        if (FAILED(hr) || !operation) {
            said = format("RemovePackageAsync refused it (0x%08X)", unsigned(hr));
            return false;
        }
        return waitInstallation(operation, true, [](const std::string&) {}, said);
    } catch (hresult_error const& e) {
        said = format("0x%08x ", unsigned(e.code())) + narrow(e.message());
        return false;
    }
}
#endif

/// One deployment at a time, whoever asks (an app's install, Update All's, Megler's own update).
std::mutex gDeployMutex;
/// Whether Megler's packages were seen installed on this phone when Windows refused an install for access: Megler has had
/// its packageManagement capability then, and the refusal is not the interop unlock's (accessDeniedText).
std::atomic<bool> gInstalledBefore{false};

/// A PackageManager made from an activation factory of its own, past C++/WinRT's cache of them; null where it cannot be.
winrt::Windows::Management::Deployment::PackageManager freshPackageManager() {
    try {
        winrt::com_ptr<::IActivationFactory> factory;
        const winrt::hstring name = L"Windows.Management.Deployment.PackageManager";
        if (FAILED(RoGetActivationFactory(static_cast<HSTRING>(winrt::get_abi(name)), __uuidof(::IActivationFactory), factory.put_void())))
            return nullptr;
        winrt::com_ptr<::IInspectable> made;
        if (FAILED(factory->ActivateInstance(made.put()))) return nullptr;
        return made.as<winrt::Windows::Management::Deployment::PackageManager>();
    } catch (hresult_error const&) {
        return nullptr;
    }
}

/// Said once a run: why Windows refuses Megler every install, which each try's own line does not say.
void sayRefusedForAccess() {
    static std::atomic<bool> said{false};
    if (said.exchange(true)) return;
    if (gInstalledBefore) {
        shellLog::write("app package: Windows refuses Megler every install for access (0x80070005 at every try), though Megler's packages "
                        "are installed on this phone: Windows has granted it packageManagement before, and the refusal is this run's "
                        "(it came after Megler was suspended and resumed, on a Lumia 950 whose interop unlock was whole); a new start "
                        "of Megler installs again");
        return;
    }
    shellLog::write(platform::isMobile()
                        ? "app package: Windows refuses Megler every install for access (0x80070005 at every try): Megler has not got its "
                          "packageManagement capability, which Windows 10 Mobile grants a sideloaded app only with the capability part of the "
                          "phone's interop unlock (Interop Tools, Unlock: Interop/Cap Unlock and New Capability Engine Unlock, then a "
                          "restart); nothing is installed until then"
                        : "app package: Windows refuses Megler every install for access (0x80070005 at every try): it has refused Megler its "
                          "packageManagement capability");
}

/// The last refusal written down, LocalState\install-refusal.txt, in place of the one before: Save All Logs takes it along
/// and its summary says it (shell/LogArchive.h), whatever run it was in.
void rememberRefusal(const std::wstring& path, const InstallResult& result) {
    const std::string text = localDateTime() + ", Megler " + versionString() + ": " + narrow(path.substr(path.find_last_of(L'\\') + 1)) +
                             " was not installed. " + result.said + "\r\n" +
                             (result.accessDenied ? "Every try was refused for access: Megler has not got its packageManagement capability.\r\n"
                                                  : std::string());
    files::write(platform::localStateDirectory() + L"\\install-refusal.txt", text);
}

/*
 * Windows's package volumes, as its package manager lists them to Megler (FindPackageVolumes; GetPackageVolumesAsync where
 * that will not answer, or lists none): a phone's memory and its memory card, a PC's drives that hold apps. Asked at each
 * install and each listing of the apps, since a card comes and goes. None where Windows will not say: a package then goes
 * where Windows puts new apps, as every one did before Megler named a volume.
 *
 * The flag test-second-volume adds one that is not there (null in `volumes`), for the question and Megler's Settings to be
 * tried where Windows has one volume (a PC with one drive, a phone with no card): it can be chosen; a package installed
 * "on" it goes where Windows puts it, and moving one there fails, which is said as any move that fails is.
 */
struct Volumes {
    std::vector<winrt::Windows::Management::Deployment::PackageVolume> volumes;
    std::vector<placement::Volume> places;  // each one's, by the same index
    int meglers = -1;                       // the one Megler's own package is installed on (placement::volumeHolding)
    std::string why;                        // why there are none, where Windows said
};

Volumes packageVolumes() {
    using namespace winrt::Windows::Management::Deployment;
    Volumes all;
#if !defined(MEGLER_XBOX)
    if (flagSet(L"no-package-manager")) {
        all.why = "the flag no-package-manager";
        return all;
    }
#endif
    try {
        for (auto const& volume : PackageManager().FindPackageVolumes()) all.volumes.push_back(volume);
        if (all.volumes.empty()) all.why = "FindPackageVolumes listed none";
    } catch (hresult_error const& e) {
        all.why = format("FindPackageVolumes: 0x%08x", unsigned(e.code()));
    }
    if (all.volumes.empty()) {
        try {
            for (auto const& volume : PackageManager().GetPackageVolumesAsync().get()) all.volumes.push_back(volume);
            if (all.volumes.empty()) all.why += "; GetPackageVolumesAsync listed none";
        } catch (hresult_error const& e) {
            all.why += format("; GetPackageVolumesAsync: 0x%08x", unsigned(e.code()));
        }
    }
    for (auto const& volume : all.volumes) {
        placement::Volume place;
        try {
            place.name = volume.Name();
            place.storePath = volume.PackageStorePath();
            place.mountPoint = volume.MountPoint();
            place.system = volume.IsSystemVolume();
            place.offline = volume.IsOffline();
        } catch (hresult_error const&) {
        }
        all.places.push_back(place);
    }
    if (!all.volumes.empty() && flagSet(L"test-second-volume")) {
        placement::Volume pretend;
        pretend.name = L"\\\\?\\Volume{00000000-0000-0000-0000-00007e577e57}";
        pretend.storePath = L"T:\\WindowsApps";
        pretend.mountPoint = L"T:\\";
        all.volumes.push_back(PackageVolume(nullptr));
        all.places.push_back(pretend);
    }
    const std::wstring install = platform::installDirectory();
    all.meglers = placement::volumeHolding(all.places, install, placement::volumeOf(install));
    return all;
}

/// What a volume of `all` is called in a sentence: "the phone's memory", "the memory card (D:)", "drive D:".
std::string volumeSaid(const Volumes& all, int at) {
    // (English: the log's. The screens say placement::volumeTitle in the language.)
    std::string title = i18n::english([&] { return placement::volumeTitle(all.places[size_t(at)], platform::isMobile()); });
    if (title.compare(0, 4, "The ") == 0 || title.compare(0, 6, "Drive ") == 0) title[0] = char(title[0] - 'A' + 'a');
    return title;
}

/*
 * Where Megler's apps' packages are kept, of `all`: the volume the user chose (settings::appsVolume) while it is there, else
 * Megler's own (placement::appsPlace). The log says the volumes Windows listed and which one it is, the first time and
 * whenever either is another: what a phone lists to Megler, and where it then puts a package, nobody has written down.
 */
placement::AppsPlace keptPlace(const Volumes& all) {
    const std::string chosen = settings::megler(settings::appsVolume).value_or("");
    const placement::AppsPlace place = placement::appsPlace(all.places, widen(chosen), all.meglers);
    std::string line;
    if (all.places.empty()) {
        line = "app package: Windows did not list its package volumes (" + (all.why.empty() ? std::string("it listed none") : all.why) +
               "): packages go where Windows puts new apps";
    } else {
        for (size_t i = 0; i < all.places.size(); i++) {
            const placement::Volume& v = all.places[i];
            line += std::string(line.empty() ? "app package: Windows's package volumes: " : "; ") + narrow(v.storePath) + " (mounted at " +
                    narrow(v.mountPoint) + ", " + narrow(v.name) + (v.system ? ", the system's" : "") + (v.offline ? ", offline" : "") +
                    (int(i) == all.meglers ? ", Megler's own" : "") + (all.volumes[i] ? "" : ", the pretend one of the flag test-second-volume") + ")";
        }
        const std::string gone = chosen.empty() ? std::string("none is chosen") : "the one chosen (" + chosen + ") is not there";
        if (place.volume >= 0)
            line += ". The apps' packages are kept on " + narrow(all.places[size_t(place.volume)].storePath) +
                    (place.chosen ? std::string(", which the user chose") : ", Megler's own volume: " + gone);
        else
            line += ". None holds Megler's install folder " + narrow(platform::installDirectory()) + ", and " + gone +
                    ": packages go where Windows puts new apps";
        if (place.ask) line += "; the user is asked before the next install";
    }
    static std::mutex mutex;
    static std::string said;  // the last said
    std::lock_guard<std::mutex> lock(mutex);
    if (line != said) {
        said = line;
        shellLog::write(line);
    }
    return place;
}

/// Of `all`, the volume `package`'s install folder is on; -1 where Windows does not say.
int volumeByFolder(const Volumes& all, const Package& package) {
    try {
        const std::wstring folder(package.InstalledLocation().Path());
        return placement::volumeHolding(all.places, folder, placement::volumeOf(folder));
    } catch (hresult_error const&) {
        return -1;
    }
}

/*
 * Of `all`, the volume the package of the identity name `identity` (Megler's publisher's) is installed on, with its full
 * name in `fullName`; -1 where it is not installed, or Windows does not say. Each volume is asked for it; where none has
 * it, the package manager's own list, and InstallationManager's where that is refused, say its install folder.
 */
int volumeOfPackage(const Volumes& all, const std::string& identity, std::wstring& fullName) {
    using namespace winrt::Windows::Management::Deployment;
    const std::wstring name = widen(identity);
    std::wstring family;
    try {
        family = name + L"_" + std::wstring(Package::Current().Id().PublisherId());
    } catch (hresult_error const&) {
        return -1;
    }
    for (size_t i = 0; i < all.volumes.size(); i++) {
        if (!all.volumes[i]) continue;
        try {
            for (auto const& package : all.volumes[i].FindPackagesForUser(L"", family)) {
                fullName = package.Id().FullName();
                return int(i);
            }
        } catch (hresult_error const&) {
        }
    }
    try {
        for (auto const& package : PackageManager().FindPackagesForUser(L"", family)) {
            fullName = package.Id().FullName();
            return volumeByFolder(all, package);
        }
    } catch (hresult_error const&) {
    }
#if !defined(MEGLER_XBOX)
    std::vector<Package> mine;
    std::string why;
    if (publisherPackages(mine, why)) {
        for (auto const& package : mine) {
            try {
                if (std::wstring(package.Id().Name()) != name) continue;
                fullName = package.Id().FullName();
                return volumeByFolder(all, package);
            } catch (hresult_error const&) {
            }
        }
    }
#endif
    return -1;
}

/// The package `fullName` moved to the volume `to` of `all`, with its private files, by Windows's package manager
/// (MovePackageToVolumeAsync, which closes the app). What it said where it did not.
InstallResult movePackage(const Volumes& all, const std::wstring& fullName, int to, const std::function<void(const std::string&)>& progress) {
    using namespace winrt::Windows::Management::Deployment;
    const std::string where = volumeSaid(all, to), package = narrow(fullName);
    if (!all.volumes[size_t(to)]) {
        shellLog::write("app package: " + package + " is not moved to " + where + ": that is the pretend volume of the flag test-second-volume");
        return {false, "Windows did not move it to " + where + ": that is the pretend volume of the flag test-second-volume."};
    }
    int32_t code = 0;
    std::string said;
    try {
        progress("Moving it to " + where + "…");
        shellLog::flush();
        const DeploymentResult result =
            PackageManager().MovePackageToVolumeAsync(fullName, DeploymentOptions::ForceApplicationShutdown, all.volumes[size_t(to)]).get();
        if (result.ErrorText().empty()) {
            shellLog::write("app package: " + package + " moved to " + narrow(all.places[size_t(to)].storePath) + " (" + where +
                            ") by Windows's package manager");
            return {true, "Moved to " + where + "."};
        }
        code = result.ExtendedErrorCode();
        said = format("0x%08x ", unsigned(code)) + narrow(result.ErrorText());
    } catch (hresult_error const& e) {
        code = e.code();
        said = format("0x%08x ", unsigned(code)) + narrow(e.message());
    }
    shellLog::write("app package: Windows's package manager did not move " + package + " to " + narrow(all.places[size_t(to)].storePath) + " (" +
                    where + "): " + said);
    return {false, "Windows did not move it to " + where + ": " + oneLine(said), code == E_ACCESSDENIED};
}

/*
 * What an install that was done answers. An app's own package (`identity`) that is not on the volume the apps are kept on
 * (`kept`, of `all`) -- it was updated where it was, or Windows put it elsewhere than it was told -- is moved there; where
 * Windows will not, the install is done all the same and says where the app is (InstallResult::note).
 */
InstallResult settled(const Volumes& all, const std::string& identity, int kept, const std::function<void(const std::string&)>& progress) {
    InstallResult done{true, "Installed."};
    if (identity.empty() || kept < 0 || all.volumes.size() < 2) return done;
    std::wstring fullName;
    const int at = volumeOfPackage(all, identity, fullName);
    if (at == kept) {
        shellLog::write("app package: " + identity + " is on " + volumeSaid(all, kept) + ", where the apps are kept");
        return done;
    }
    if (at < 0) {
        shellLog::write("app package: which volume " + identity + " is on Windows does not say: it is left there (the apps are kept on " +
                        volumeSaid(all, kept) + ")");
        return done;
    }
    shellLog::write("app package: " + identity + " is on " + volumeSaid(all, at) + ", and the apps are kept on " + volumeSaid(all, kept) +
                    ": it is moved there");
    const InstallResult moved = movePackage(all, fullName, kept, progress);
    if (!moved.ok)
        done.note = "It is on " + volumeSaid(all, at) + ", not on " + volumeSaid(all, kept) + " where Megler's apps are kept: " + moved.said +
                    (moved.said.empty() || moved.said.back() == '.' ? "" : ".") +
                    " Megler's Settings, Apps' Storage, tries again; Windows's Settings › System › Storage moves an app too.";
    return done;
}

/*
 * What tells the drive a folder is on from another, as the folder's handle says it (past a junction: a LocalState that
 * Windows keeps on the memory card under a path in C:\Data): its volume's name (placement::volumeOf, "\\?\Volume{...}"),
 * which a Lumia 650 does not say; its device, from its NT path ("\Device\HarddiskVolume12"); and its serial number. Each
 * empty where Windows does not say it.
 */
struct DriveIds {
    std::wstring volume, device, serial;
};

DriveIds driveIds(const std::wstring& folder) {
    DriveIds ids;
    ids.volume = placement::volumeOf(folder);
    CREATEFILE2_EXTENDED_PARAMETERS params = {};
    params.dwSize = sizeof(params);
    params.dwFileFlags = FILE_FLAG_BACKUP_SEMANTICS;  // (the one way a folder is opened)
    const HANDLE h = CreateFile2(folder.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING, &params);
    if (h == INVALID_HANDLE_VALUE) return ids;
    std::wstring path(1024, L'\0');
    DWORD n = GetFinalPathNameByHandleW(h, path.data(), DWORD(path.size()), VOLUME_NAME_NT);
    if (n >= path.size()) {
        path.assign(size_t(n) + 1, L'\0');
        n = GetFinalPathNameByHandleW(h, path.data(), DWORD(path.size()), VOLUME_NAME_NT);
    }
    if (n && n < path.size() && path.compare(0, 8, L"\\Device\\") == 0) {
        path.resize(n);
        ids.device = path.substr(0, path.find(L'\\', 8));
    }
    DWORD serial = 0;
    if (GetVolumeInformationByHandleW(h, nullptr, 0, &serial, nullptr, nullptr, nullptr, 0)) ids.serial = widen(format("%08lx", serial));
    CloseHandle(h);
    return ids;
}

/// Whether `a` and `b` are one drive: 1, 0, or -1 where no way of telling is said for both.
int sameDrive(const DriveIds& a, const DriveIds& b) {
    if (!a.volume.empty() && !b.volume.empty()) return _wcsicmp(a.volume.c_str(), b.volume.c_str()) == 0;
    if (!a.device.empty() && !b.device.empty()) return _wcsicmp(a.device.c_str(), b.device.c_str()) == 0;
    if (!a.serial.empty() && !b.serial.empty()) return a.serial == b.serial;
    return -1;
}

/// The drive `folder` is on (`ids`), said with its size: "\Device\HarddiskVolume12 (serial 1a2b3c4d), a drive of 59.4 GB".
std::string driveSaid(const std::wstring& folder, const DriveIds& ids) {
    std::string name = narrow(!ids.volume.empty() ? ids.volume : ids.device);
    if (!ids.serial.empty()) name += (name.empty() ? "serial " : " (serial ") + narrow(ids.serial) + (name.empty() ? "" : ")");
    ULARGE_INTEGER free{}, total{};
    return (name.empty() ? std::string("a drive Windows does not name") : name) +
           (GetDiskFreeSpaceExW(folder.c_str(), &free, &total, nullptr) ? ", a drive of " + formattedByteCount(total.QuadPart)
                                                                       : std::string(", a drive whose size Windows does not say"));
}

/// Where Windows puts new apps (PackageManager.GetDefaultPackageVolume), said.
std::string defaultVolumeSaid() {
    try {
        const auto volume = winrt::Windows::Management::Deployment::PackageManager().GetDefaultPackageVolume();
        if (!volume) return "Windows names no default package volume";
        return "Windows's default package volume is " + narrow(std::wstring(volume.PackageStorePath())) + " (" + narrow(std::wstring(volume.Name())) +
               (volume.IsSystemVolume() ? ", the system's)" : ")");
    } catch (hresult_error const& e) {
        return format("Windows's default package volume is not said (0x%08x)", unsigned(e.code()));
    }
}

}  // namespace

std::string accessDeniedText(const std::string& meanwhile) {
    // Megler has installed packages here before: Windows has granted it the capability, and this run's refusal goes with a new
    // start (a Lumia 950's installs were refused after Megler was suspended and resumed, its interop unlock whole).
    // (In Megler's language, shell/Text.h; `meanwhile` is a text of it too.)
    if (gInstalledBefore) return i18n::t("accessDenied.before", {{"meanwhile", meanwhile}});
    if (platform::isMobile()) return i18n::t("accessDenied.phone", {{"meanwhile", meanwhile}});
    // (Desktop Windows grants a sideloaded package its restricted capabilities as a rule: no unlock to name, only the refusal.)
    return i18n::t("accessDenied.pc", {{"meanwhile", meanwhile}});
}

InstallResult installWithPackageManager(const std::wstring& path, const std::function<void(const std::string&)>& progress,
                                        const std::string& identity) {
    using namespace winrt::Windows::Management::Deployment;
    const DeploymentOptions mobileDevelopment = static_cast<DeploymentOptions>(0x8000);
    // (0x8000 is Windows 10 Mobile's own: desktop Windows answers it E_INVALIDARG, which C++/WinRT throws,
    // so it is tried only there.)
    std::vector<DeploymentOptions> tries = {DeploymentOptions::ForceApplicationShutdown, DeploymentOptions::None};
    if (platform::isMobile()) {
        tries.push_back(mobileDevelopment | DeploymentOptions::ForceApplicationShutdown);
        tries.push_back(mobileDevelopment);
    }
    std::wstring uri = L"file:///" + path;
    std::replace(uri.begin(), uri.end(), L'\\', L'/');
    std::string said, asTheStore;
    bool denied = true;  // every try so far refused for access
    std::lock_guard<std::mutex> one(gDeployMutex);
#if !defined(MEGLER_XBOX)
    // (The flag no-package-manager takes InstallationManager's way alone: a phone with the interop unlock tries it so.)
    const bool managerless = flagSet(L"no-package-manager");
#else
    const bool managerless = false;
#endif
    /*
     * Where it goes (shell/AppPackage.h): Megler's own package onto the volume Megler is on; an app's onto the one the apps
     * are kept on -- unless it is installed on another, where it is updated as Windows updates a package, no volume named,
     * and moved after (settled). With no volume to name, where Windows puts new apps.
     */
    const Volumes all = packageVolumes();
    const placement::AppsPlace place = keptPlace(all);
    PackageVolume volume{nullptr};
    int kept = -1;
    if (identity.empty()) {
        if (all.meglers >= 0) volume = all.volumes[size_t(all.meglers)];
    } else if (place.volume >= 0) {
        kept = place.volume;
        std::wstring installedAs;
        const int was = all.volumes.size() >= 2 ? volumeOfPackage(all, identity, installedAs) : -1;
        if (was < 0 || was == kept)
            volume = all.volumes[size_t(kept)];
        else
            shellLog::write("app package: " + identity + " is installed on " + volumeSaid(all, was) + ", and the apps are kept on " +
                            volumeSaid(all, kept) + ": it is updated where it is, and moved after");
    }
    /*
     * The other ways tried after a refusal (below), each tried on a phone that refuses nothing: the flag
     * test-install-skip-main leaves these tries out as if each were refused (and copies the package to the shared folder
     * whatever drive it lies on), test-install-skip-novolume the try with no volume named, test-install-skip-copy the copy.
     */
    const bool skipMain = flagSet(L"test-install-skip-main");
    if (skipMain) {
        said = asTheStore = "not asked (the flag test-install-skip-main)";
        denied = false;
        shellLog::write("app package: the deployment engine's tries left out, as if refused: the flag test-install-skip-main");
    }
    bool first = true;
    for (const DeploymentOptions options : tries) {
        if (managerless || skipMain) break;
        int32_t code = 0;
        /*
         * Each set of options asked of C++/WinRT's PackageManager, and where that is refused for access, of one made from an
         * activation factory of its own, at once and (the first set) again after 3 s: on a Lumia 650 resumed from suspension
         * the first was refused (0x80070005) where the second, asked a moment later, took the call (the flag diag-deploy's
         * probe, 0.1.0.674), and a Lumia 950's installs were refused at every try after a resume, each through the first.
         */
        for (int way = 0; way < (first ? 3 : 2); way++) {
            try {
                if (way == 2) std::this_thread::sleep_for(std::chrono::seconds(3));
                PackageManager manager = way == 0 ? PackageManager() : freshPackageManager();
                if (!manager) {
                    shellLog::write("app package: no PackageManager from an activation factory of its own");
                    break;
                }
                progress(i18n::t("install.step.engine", {{"options", format("0x%x", unsigned(options))}}));
                // (Said before it goes: an update of Megler's own package ends Megler as soon as it is installed.)
                shellLog::flush();
                const DeploymentResult result = addPackage(manager, winrt::Windows::Foundation::Uri(uri), options, volume);
                if (result.ErrorText().empty()) {
                    shellLog::write(format("app package: %s installed by Windows's deployment engine (options 0x%x%s)",
                                           narrow(path.substr(path.find_last_of(L'\\') + 1)).c_str(), unsigned(options),
                                           way ? ", asked of a PackageManager of a fresh activation factory after a refusal for access" : ""));
                    return settled(all, identity, kept, progress);
                }
                code = result.ExtendedErrorCode();
                said = format("0x%08x ", unsigned(code)) + narrow(result.ErrorText());
                shellLog::write(format("app package: the deployment engine refused it (options 0x%x%s): ", unsigned(options), way ? ", fresh" : "") +
                                said);
            } catch (hresult_error const& e) {
                code = e.code();
                said = format("0x%08x ", unsigned(code)) + narrow(e.message());
                shellLog::write(format("app package: the deployment engine could not be asked (options 0x%x%s): ", unsigned(options), way ? ", fresh" : "") +
                                said);
            }
            if (code != E_ACCESSDENIED) break;
        }
        first = false;
        denied = denied && code == E_ACCESSDENIED;
        if (!(unsigned(options) & 0x8000) && asTheStore.empty()) asTheStore = said;
    }
    /*
     * Refused, and not for access: other ways, each tried once, in case one of them is what this phone refuses. A Lumia
     * 950 XL's Megler 0.1.0.696 had every package refused at once with 0x80073CF9 ("Install failed", nothing more), at every
     * set of options, for two days: its apps' packages from Update All and Megler 0.1.0.699 from GitHub alike. Its Megler's
     * LocalState, where the packages are made and the update is downloaded, was on the memory card (that drive 59.4 GB, the
     * shared folder's 26.2 GB), and every package was to go to the phone's memory, the volume named; its five apps had been
     * installed by 0.1.0.673, which named none. Which of these Windows refused them for is not known, and each is tried:
     *  - with no volume named: where Windows puts new apps, and a package that is installed where it is (an app on another
     *    storage than the one chosen is said so after, settled, and is more than no app);
     *  - from a copy in the shared folder, where the package lies on another drive than the shared folder or which drive is
     *    not known: onto the volume named, then with none named.
     * (Not InstallationManager, the Store's way: a Lumia 650 that installs everything otherwise had its AddPackageAsync
     * answer 0x800703F0, ERROR_NO_TOKEN, as a company hub's install would without its company's enrollment token.)
     * The log says where the package lies and Windows's default volume; the refusal says what each way answered.
     */
    const std::string file = narrow(path.substr(path.find_last_of(L'\\') + 1));
    std::string others;        // each other way and what it answered, for the refusal
    std::wstring copyFolder;   // the shared folder's install-copy, where a copy was made
    const auto addOnce = [&](const std::wstring& from, PackageVolume const& onto, const std::string& how) {
        std::wstring source = L"file:///" + from;
        std::replace(source.begin(), source.end(), L'\\', L'/');
        int32_t code = 0;
        std::string answer;
        try {
            shellLog::flush();
            const DeploymentResult result =
                addPackage(PackageManager(), winrt::Windows::Foundation::Uri(source), DeploymentOptions::ForceApplicationShutdown, onto);
            if (result.ErrorText().empty()) {
                shellLog::write("app package: " + file + " installed by Windows's deployment engine " + how + ", after it was refused: " + said);
                return true;
            }
            code = result.ExtendedErrorCode();
            answer = format("0x%08x ", unsigned(code)) + narrow(result.ErrorText());
        } catch (hresult_error const& e) {
            code = e.code();
            answer = format("0x%08x ", unsigned(code)) + narrow(e.message());
        }
        shellLog::write("app package: the deployment engine refused it " + how + " too: " + answer);
        others += "; " + how + format(", 0x%08x", unsigned(code));
        return false;
    };
    if (!denied && !managerless) {
        if (volume && !flagSet(L"test-install-skip-novolume")) {
            progress(i18n::t("install.step.default"));
            if (addOnce(path, nullptr, "with no volume named")) return settled(all, identity, kept, progress);
        }
        const std::wstring shared = sharedFolder(), folder = path.substr(0, path.find_last_of(L'\\'));
        const DriveIds lies = driveIds(folder), sharedOn = shared.empty() ? DriveIds{} : driveIds(shared);
        const int same = shared.empty() ? -1 : sameDrive(lies, sharedOn);
        shellLog::write("app package: " + file + " lies on " + driveSaid(folder, lies) + "; the shared folder is on " +
                        (shared.empty() ? std::string("no drive (there is none)")
                                        : driveSaid(shared, sharedOn) + (same < 0 ? ", whether the same is not known" : same ? ", the same" : ", another")) +
                        "; " + defaultVolumeSaid());
        // (Where whether they are one drive is not known, the copy is made too: it is a try more, made only after refusals.)
        if (!shared.empty() && (same != 1 || skipMain) && !flagSet(L"test-install-skip-copy")) {
            const uint64_t bytes = files::size(path);
            ULARGE_INTEGER room{}, total{};
            if (!GetDiskFreeSpaceExW(shared.c_str(), &room, &total, nullptr) || room.QuadPart < bytes + (256ull << 20)) {
                shellLog::write("app package: no room for a copy of " + file + " in the shared folder (" + formattedByteCount(room.QuadPart) +
                                " free, " + formattedByteCount(bytes) + " to copy)");
            } else {
                copyFolder = shared + L"\\install-copy";
                files::removeTree(copyFolder);
                files::makeDirectory(copyFolder);
                const std::wstring copy = copyFolder + L"\\" + path.substr(path.find_last_of(L'\\') + 1);
                progress(i18n::t("install.step.copying"));
                uint64_t mended = 0;
                if (!files::copyWhole(path, copy, mended)) {
                    shellLog::write(format("app package: %s could not be copied to the shared folder (error %lu)", file.c_str(), GetLastError()));
                } else {
                    progress(i18n::t("install.step.fromCopy"));
                    const bool done = addOnce(copy, volume, std::string("from a copy in the shared folder") + (volume ? "" : ", no volume named")) ||
                                      (volume && addOnce(copy, nullptr, "from a copy in the shared folder, no volume named"));
                    if (done) {
                        files::removeTree(copyFolder);
                        return settled(all, identity, kept, progress);
                    }
                }
            }
        }
    }
#if !defined(MEGLER_XBOX)
    /*
     * Refused for access every time (no packageManagement: a phone without its interop unlock's capability part), the
     * Store's own way: InstallationManager, which installs a package of the calling app's publisher, as a company hub's app
     * installs its company's. (A Lumia 650 with Megler 0.1.0.712 and the flag test-install-skip-main had it answer
     * 0x800703F0, ERROR_NO_TOKEN: it may want the enrollment token a company hub's phone has. Not seen to install yet.)
     */
    std::string byInstallationManager;
    if (denied || managerless) {
        if (installByInstallationManager(path, progress, byInstallationManager)) {
            shellLog::write("app package: " + file + " installed by InstallationManager, as the Store installs" +
                            (managerless ? std::string(" (the flag no-package-manager)") : std::string(": Windows's deployment engine refused Megler for access")));
            return settled(all, identity, kept, progress);
        }
        shellLog::write("app package: InstallationManager did not install " + file + " either: " + byInstallationManager);
    }
#endif
    if (!copyFolder.empty()) files::removeTree(copyFolder);
    // Refused for access every time: whether Megler's packages are installed here all the same (Windows has granted it the
    // capability before, and the refusal is this run's), for what is said (accessDeniedText).
    if (denied && !gInstalledBefore) {
        std::vector<InstalledApp> apps;
        std::string error;
        if (installedApps(apps, error) && !apps.empty()) gInstalledBefore = true;
    }
    // What the Store's way was refused for first: a developer's deployment is refused for their number alone.
    std::string through;
#if !defined(MEGLER_XBOX)
    if (!byInstallationManager.empty()) through = "; through InstallationManager, " + byInstallationManager;
#endif
    const InstallResult refused{false, "Windows's deployment engine did not install it: as the Store installs, " + asTheStore +
                                           "; as a developer's package, " + said + others + through,
                                denied};
    if (denied) sayRefusedForAccess();
    rememberRefusal(path, refused);
    return refused;
}

namespace {

/// One way of asking the deployment engine, said: FindPackagesForUser's count, and AddPackageAsync's answer to a package
/// that is not there -- an error of its own where the engine takes Megler's call, 0x80070005 where it refuses Megler.
std::string probeOne(winrt::Windows::Management::Deployment::PackageManager const& manager) {
    using namespace winrt::Windows::Management::Deployment;
    std::string said;
    try {
        unsigned count = 0;
        for (auto const& p : manager.FindPackagesForUser(L"")) {
            (void)p;
            count++;
        }
        said += format("lists %u packages", count);
    } catch (hresult_error const& e) {
        said += format("list refused 0x%08x", unsigned(e.code()));
    }
    try {
        const std::wstring missing = L"file:///" + platform::localStateDirectory() + L"/no-such-package.appx";
        std::wstring uri = missing;
        std::replace(uri.begin(), uri.end(), L'\\', L'/');
        const DeploymentResult result = manager.AddPackageAsync(winrt::Windows::Foundation::Uri(uri), nullptr, DeploymentOptions::None).get();
        said += format("; a missing package: 0x%08x ", unsigned(result.ExtendedErrorCode())) + narrow(result.ErrorText()).substr(0, 80);
    } catch (hresult_error const& e) {
        said += format("; a missing package: thrown 0x%08x ", unsigned(e.code())) + narrow(e.message()).substr(0, 80);
    }
    return said;
}

}  // namespace

void probeDeployment(const char* when) {
    if (!files::exists(platform::localStateDirectory() + L"\\flags\\diag-deploy")) return;
    const std::string label = when;
    std::thread([label] {
        using namespace winrt::Windows::Management::Deployment;
        try {
            winrt::init_apartment();
        } catch (...) {
        }
        std::string line = "deploy probe (" + label + "): ";
        try {
            line += "C++/WinRT's: " + probeOne(PackageManager());
        } catch (hresult_error const& e) {
            line += format("C++/WinRT's: not made 0x%08x", unsigned(e.code()));
        }
        // A factory of its own, past C++/WinRT's cache of them.
        try {
            winrt::com_ptr<::IActivationFactory> factory;
            const winrt::hstring name = L"Windows.Management.Deployment.PackageManager";
            winrt::check_hresult(RoGetActivationFactory(static_cast<HSTRING>(winrt::get_abi(name)), __uuidof(::IActivationFactory), factory.put_void()));
            winrt::com_ptr<::IInspectable> made;
            winrt::check_hresult(factory->ActivateInstance(made.put()));
            line += "; a fresh factory's: " + probeOne(made.as<PackageManager>());
        } catch (hresult_error const& e) {
            line += format("; a fresh factory's: not made 0x%08x", unsigned(e.code()));
        }
        // One made on a thread of its own, new now.
        std::string other;
        std::thread([&other] {
            try {
                winrt::init_apartment();
            } catch (...) {
            }
            try {
                other = probeOne(PackageManager());
            } catch (hresult_error const& e) {
                other = format("not made 0x%08x", unsigned(e.code()));
            }
        }).join();
        line += "; a new thread's: " + other;
        shellLog::write(line);
    }).detach();
}

#if defined(MEGLER_XBOX)
namespace {

std::atomic<bool> gPortalWantsSignIn{false};

/// The console's own portal, with the user name and password Megler has for it.
devicePortal::Client consolePortal() { return devicePortal::Client(devicePortal::consoleAddress(), devicePortal::savedCredentials()); }

/// What the portal answered, said for the Library: whether it wants a user name and password (those Megler had are
/// forgotten then: the Library asks again), and where it was not reached at all, the way to it after its own words.
std::string portalSaid(const devicePortal::Answer& answer) {
    gPortalWantsSignIn = answer.wantsSignIn();
    if (answer.wantsSignIn()) devicePortal::forgetCredentials();
    return answer.reached ? answer.said : answer.said + " " + portalHelp();
}

/*
 * A package installed through the Xbox's Device Portal, as DesktopMode_uwp's App Installer installs one on a console: the
 * package alone, no certificate, for a console in Developer Mode takes a package whatever signed it (DesktopMode's sends
 * none). Should the console refuse it for its certificate all the same, it is sent again with `certificate`, which the
 * portal installs with it, as a phone's did. `reached`, where given, says whether the portal answered at all.
 */
InstallResult installThroughPortal(const std::wstring& appx, const std::wstring& certificate, const std::function<void(const std::string&)>& progress,
                                   bool* reached = nullptr) {
    devicePortal::Client portal = consolePortal();
    progress(i18n::t("install.step.portal"));
    devicePortal::Answer answer = portal.install(appx, {}, progress);
    if (!answer.ok && answer.reached && untrustedCertificate(answer.said) && !certificate.empty() && files::exists(certificate)) {
        shellLog::write("app package: the Xbox refused " + narrow(appx.substr(appx.find_last_of(L'\\') + 1)) +
                        " for its certificate: sent again with " + narrow(certificate.substr(certificate.find_last_of(L'\\') + 1)));
        answer = portal.install(appx, {certificate}, progress);
    }
    if (reached) *reached = answer.reached;
    if (!answer.ok) return {false, portalSaid(answer)};
    gPortalWantsSignIn = false;
    return {true, "Installed."};
}

/*
 * After the portal installed `fullName`: whether Windows has it for the user Megler runs as, and where not, registered for
 * them. DesktopMode_uwp found the portal, which deploys in a service's context, to register a package for the console's
 * DefaultAccount alone, and its installer registers it for its own user so (RegisterPackageByFullNameAsync) -- unproven on a
 * console, its notes say, and so here: where Windows will not answer (packageQuery, packageManagement), the log says so and
 * nothing else is done.
 */
void registerForThisUser(const std::string& fullName) {
    using namespace winrt::Windows::Management::Deployment;
    try {
        PackageManager manager;
        if (manager.FindPackageForUser(L"", widen(fullName))) return;
        shellLog::write("app package: " + fullName + " is installed, but not for the user Megler runs as: registered for them");
        auto registering = manager.RegisterPackageByFullNameAsync(widen(fullName), std::vector<winrt::hstring>(), DeploymentOptions::None);
        if (registering.wait_for(std::chrono::seconds(60)) == winrt::Windows::Foundation::AsyncStatus::Started) {
            registering.Cancel();
            shellLog::write("app package: its registration did not end within a minute");
            return;
        }
        const DeploymentResult result = registering.get();
        shellLog::write(result.ErrorText().empty() ? "app package: " + fullName + " registered for this user"
                                                   : format("app package: its registration was refused: 0x%08x ", unsigned(result.ExtendedErrorCode())) +
                                                         narrow(result.ErrorText()));
    } catch (hresult_error const& e) {
        shellLog::write(format("app package: whether %s is this user's could not be asked: 0x%08x ", fullName.c_str(), unsigned(e.code())) +
                        narrow(e.message()));
    }
}

}  // namespace

bool portalWantsSignIn() { return gPortalWantsSignIn; }

std::string portalHelp() {
    std::string family;
    try {
        family = narrow(std::wstring(Package::Current().Id().FamilyName()));
    } catch (hresult_error const&) {
        family = "Megler_7p434m16tbgc6";
    }
    return i18n::t("portal.xbox.help", {{"family", family}});
}
#endif

InstallResult install(const Made& made, const std::function<void(const std::string&)>& progress) {
#if defined(MEGLER_XBOX)
    const InstallResult result = installThroughPortal(made.appx, made.certificate, progress);
    if (result.ok) registerForThisUser(made.fullName);
    return result;
#else
    return installWithPackageManager(made.appx, progress, made.identity);
#endif
}

bool untrustedCertificate(const std::string& said) {
    // CERT_E_UNTRUSTEDROOT and CERT_E_CHAINING, as the deployment engine says them ("0x800b0109 ...").
    std::string lower(said);
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return lower.find("0x800b0109") != std::string::npos || lower.find("0x800b010a") != std::string::npos;
}

namespace {

/*
 * The splits of Google Play services' library entry (its folder of splits' .apk files: Play Store installs Google's own as a
 * base and splits of the phone's density and languages) copied whole beside the shared copy of its APK, in <apk>.splits,
 * where the apps that host it find them (serviceSplits, megler_run_config.gms_splits_dir); those there already are kept.
 * Without them an app had the base's resources alone, and a resource whose every value is a density's was not there: the
 * Google logo of "Manage your Google Account", which ended Play Store (0.1.0.685). False when one could not be copied.
 */
bool copyServiceSplits(const ApkEntry& entry, const std::wstring& apk) {
    const std::wstring from = !entry.splitsDir.empty() ? entry.splitsDir : Library::splitsDirFor(entry.path);
    if (!files::exists(from)) return true;
    int copied = 0;
    if (!files::copyFilesWhole(from, apk + L".splits", L".apk", copied)) {
        shellLog::write(format("microG: the splits of %s could not be copied beside its shared copy (error %lu): the apps have its base alone",
                               narrow(entry.path).c_str(), GetLastError()));
        return false;
    }
    if (copied) shellLog::write(format("microG: %d split(s) of Google Play services copied beside its shared copy", copied));
    return true;
}

}  // namespace

std::wstring serviceSplits(const std::wstring& apk) {
    if (apk.empty()) return {};
    const std::wstring splits = apk + L".splits";
    return files::list(splits, L"*.apk").empty() ? std::wstring() : splits;
}

bool gmsName(const std::string& package) {
    static const std::string tail = ".android.gms";
    return package.size() > tail.size() && package.compare(package.size() - tail.size(), tail.size(), tail) == 0;
}

bool serviceEntry(const ApkEntry& entry) {
    return entry.report.package == "com.google.android.gms" || (entry.report.microg && gmsName(entry.report.package));
}

bool registerServiceApk(const ApkEntry& entry, const std::string& installedFullName, bool replace) {
    if (!serviceEntry(entry)) return true;
    if (!entry.report.ok || installedFullName.empty() || installedFullName.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos || !canRead(entry.path)) return false;
    const auto shared = sharedFolder();
    if (shared.empty()) return false;
    // (One at a time: Google Play services' own package asks after its start and again when its library reads it, and a
    // second asking meanwhile copied the APK a second time, beside the first.)
    static std::mutex registering;
    std::lock_guard<std::mutex> lock(registering);
    // microG's and Google's own are each registered apart: an app takes the one it is set to (ui/SettingsScreen.cpp). A microG
    // of another name has a record of its own, for the apps that ask for it by that name (gmsVariantFor).
    const bool variant = entry.report.package != "com.google.android.gms";
    const auto record = shared + (variant              ? L"\\services\\variant-" + widen(entry.report.package) + L".txt"
                                  : entry.report.microg ? std::wstring(L"\\services\\microg-package.txt")
                                                        : std::wstring(L"\\services\\gms-package.txt"));
    std::string previous;
    if (!replace && files::read(record, previous) && iniValue(previous, "package") == installedFullName) {
        const auto token = iniValue(previous, "cache");
        const auto registered = shared + L"\\services\\" + widen(token) + L"\\GmsCore.apk";
        // (A copy registered before its splits were copied with it gets them now, beside it: the apps that start from then on
        // have them; one running meanwhile knows nothing of them. The base stays registered whatever becomes of them.)
        if (!token.empty() && token.find_first_not_of("0123456789abcdef-") == std::string::npos && canRead(registered)) {
            copyServiceSplits(entry, registered);
            return true;
        }
    }
    // One shared service copy per installation. Fresh paths also preserve an older client's mapped APK.
    FILETIME time; GetSystemTimeAsFileTime(&time);
    const auto token = format("%08lx%08lx-%08lx", time.dwHighDateTime, time.dwLowDateTime, GetCurrentProcessId());
    const auto folder = shared + L"\\services\\" + widen(token);
    if (!files::makeDirectories(folder)) return false;
    const auto apk = folder + L"\\GmsCore.apk";
    // On the disk, and whole, before its name says it is there: a Lumia 650 that restarted by itself soon after an Update All
    // kept the copy's name and size, and one of its DEX files no longer summed to its checksum, so no app could have the
    // classes in it (package 625: TikTok Lite's advertising ID failed).
    // And byte for byte: the next copy, made so, came out with a byte wrong in the middle of another DEX file of it (632); what
    // differs is written again from the APK (files::mend).
    // (From Megler's package's own APK where the entry is a copy of one: shell/BundledApks.h.)
    const std::wstring bundled = bundledApks::originalOf(entry.path);
    uint64_t mended = 0;
    if (!files::copyWhole(bundled.empty() ? entry.path : bundled, apk + L".part", mended) || !files::move(apk + L".part", apk)) {
        shellLog::write("microG: the shared copy of " + narrow(entry.path) + " could not be made whole");
        files::remove(apk + L".part");
        return false;
    }
    if (mended) shellLog::write(format("microG: %llu bytes of the shared copy of Google Play services differed from its APK after the copy, and were written again",
                                       (unsigned long long)mended));
    // Its splits beside it, before the record names it (an app that starts then finds them there).
    copyServiceSplits(entry, apk);
    if (!files::write(record + L".part", "package=" + installedFullName + "\ncache=" + token + "\n") || !files::flush(record + L".part") ||
        !files::move(record + L".part", record)) return false;
    shellLog::write(variant ? "microG: registered " + entry.report.package + ", a microG of its own name, for the apps that ask for it: " + installedFullName
                            : std::string(entry.report.microg ? "microG: registered microG's " : "microG: registered Google's own ") + installedFullName);
    removeUnusedServiceCopies();
    return true;
}

void unregisterServiceApk(const std::string& installedFullName) {
    const auto shared = sharedFolder();
    if (shared.empty()) return;
    std::vector<std::wstring> kinds = {L"\\services\\gms-package.txt", L"\\services\\microg-package.txt"};
    for (const auto& name : files::list(shared + L"\\services", L"variant-*.txt")) kinds.push_back(L"\\services\\" + name);
    for (const auto& kind : kinds) {
        const auto record = shared + kind;
        std::string registered;
        if (files::read(record, registered) && iniValue(registered, "package") == installedFullName) files::remove(record);
    }
    // Existing clients can finish with their mapped version. The cache is not an installation.
}

namespace {

/// Whether the registered service package is still installed, asked on a thread of its own, once a run (installedApps).
/// The Device Portal's list of the phone's packages, which it was asked of until 0.1.0.614, took seconds to come, and every
/// app's start waited for it: 9 to 10 s between "session: starting" and the app's own start, in each app's log (packages
/// 484 to 491). An app does not need the answer to start. A service package uninstalled outside Megler (Megler's own uninstall unregisters it at once) is forgotten
/// here, and the next start is without it.
void verifyServiceApkLater(const std::string& name) {
    static std::atomic<bool> asked{false};
    if (asked.exchange(true)) return;
    std::thread([name] {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
        } catch (...) {
        }
        std::vector<InstalledApp> apps;
        std::string error;
        if (!installedApps(apps, error)) {
            shellLog::write("microG: cannot verify service package installation: " + error);
            return;
        }
        if (std::none_of(apps.begin(), apps.end(), [&](const InstalledApp& a) { return a.fullName == name; })) {
            unregisterServiceApk(name);
            shellLog::write("microG: " + name + " is no longer installed: apps start without it from the next start on");
        }
    }).detach();
}

}  // namespace

namespace {

/// The registered APK of a record (gms-package.txt, microg-package.txt), or nothing.
std::wstring registeredApk(const wchar_t* recordName) {
    const auto shared = sharedFolder();
    std::string record;
    if (shared.empty() || !files::read(shared + L"\\services\\" + recordName, record)) return {};
    const auto name = iniValue(record, "package"), token = iniValue(record, "cache");
    if (name.empty() || token.empty() || token.find_first_not_of("0123456789abcdef-") != std::string::npos) return {};
    if (name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._-") != std::string::npos) return {};
    const auto apk = shared + L"\\services\\" + widen(token) + L"\\GmsCore.apk";
    if (!canRead(apk)) return {};
    verifyServiceApkLater(name);
    return apk;
}

}  // namespace

/// microG's: one installed as an app and registered, else the one Megler's package brings (library/Library.cpp publishes it).
std::wstring microgApk() {
    const auto registered = registeredApk(L"microg-package.txt");
    if (!registered.empty()) return registered;
    const auto shared = sharedFolder();
    const auto bundled = shared.empty() ? std::wstring() : shared + L"\\services\\microg\\GmsCore.apk";
    return !bundled.empty() && canRead(bundled) ? bundled : std::wstring();
}

std::wstring serviceApk(bool microg) {
    const auto own = registeredApk(L"gms-package.txt");
    const auto light = microgApk();
    if (microg && !light.empty()) return light;
    return !own.empty() ? own : light;
}

bool hasMicroG() { return !microgApk().empty(); }

bool hasGoogleServices() { return !registeredApk(L"gms-package.txt").empty(); }

std::string gmsVariantFor(const std::vector<std::string>& permissions, std::wstring& apk) {
    const auto shared = sharedFolder();
    if (shared.empty() || permissions.empty()) return {};
    for (const auto& name : files::list(shared + L"\\services", L"variant-*.txt")) {
        // variant-<package>.txt
        if (name.size() <= 12) continue;
        const std::string package = narrow(name.substr(8, name.size() - 8 - 4));
        if (!gmsName(package)) continue;
        const std::string head = package.substr(0, package.size() - std::string("android.gms").size());
        if (std::none_of(permissions.begin(), permissions.end(), [&](const std::string& p) { return p.compare(0, head.size(), head) == 0; })) continue;
        const std::wstring registered = registeredApk(name.c_str());
        if (registered.empty()) continue;
        apk = registered;
        return package;
    }
    return {};
}

std::wstring gsfApk() {
    const auto shared = sharedFolder();
    if (shared.empty()) return {};
    const auto path = shared + L"\\services\\gsf\\GoogleServicesFramework.apk";
    return canRead(path) ? path : std::wstring();
}

namespace {
std::atomic<int> gPackageManager{0}; // 1 Windows's package manager answered (packageQuery), -1 it would not, 0 not asked
std::atomic<int> gInstallationManager{0}; // the same of InstallationManager (installedApps)


/// Whether Windows counts `package` with the developer's packages, of which a phone takes only so many (0x80073d11:
/// installWithPackageManager), and what signed it: "developer's, signed Developer", for the log.
/*
 * Each asked of its own interface, which the package may not have: the packages InstallationManager lists on a Lumia 650
 * (15063) have no IPackage2 (IsDevelopmentMode) or IPackage4 (SignatureKind), and C++/WinRT, asked a property of an
 * interface the object refuses, called through null -- Megler 0.1.0.682 ended at every start ("access violation at
 * Megler.exe+0x20cd6c", howInstalled, called from Windows.Phone.Management.Deployment.dll).
 */
std::string howInstalled(const Package& package) {
    static const char* const kinds[] = {"none", "Developer", "Enterprise", "Store", "System"};
    std::string developer = "?", signedBy = "?";
    try {
        if (const auto second = package.try_as<winrt::Windows::ApplicationModel::IPackage2>())
            developer = second.IsDevelopmentMode() ? "developer's" : "not a developer's";
    } catch (hresult_error const&) {
    }
    try {
        if (const auto fourth = package.try_as<winrt::Windows::ApplicationModel::IPackage4>()) {
            const unsigned kind = unsigned(fourth.SignatureKind());
            signedBy = kind < 5 ? kinds[kind] : "?";
        }
    } catch (hresult_error const&) {
    }
    return developer + ", signed " + signedBy;
}

/// Whether Windows counts `package` with the developer's packages, where its package has IPackage2 to say so (howInstalled).
bool developerPackage(const Package& package) {
    try {
        if (const auto second = package.try_as<winrt::Windows::ApplicationModel::IPackage2>()) return second.IsDevelopmentMode();
    } catch (hresult_error const&) {
    }
    return false;
}
}

bool installedApps(std::vector<InstalledApp>& out, std::string& error, const std::function<void()>& reachable) {
    out.clear();
#if defined(MEGLER_XBOX)
    /*
     * On an Xbox, the console's Device Portal, which installs them: its list has every package of the console, whichever
     * user it was registered for (a package the portal installed may be the console's DefaultAccount's alone, which
     * Windows's package manager would not list for Megler's user).
     * An answer from /api/os/info does not mean the package list is available.
     */
    std::vector<devicePortal::Package> packages;
    for (int attempt = 0; ; ++attempt) {
        auto portal = consolePortal();
        auto answer = portal.open();
        const bool opened = answer.ok;
        if (opened) answer = portal.packages(packages);
        if (answer.ok) break;
        const std::string stage = opened ? "package list" : "connection";
        shellLog::write("device portal: " + stage + " failed: " + answer.said);
        // Only retry a read, once, on a transport error or a temporarily unavailable service.
        if (attempt == 0 && (!answer.reached || answer.status == 502 || answer.status == 503 || answer.status == 504)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(750));
            continue;
        }
        error = portalSaid(answer);
        return false;
    }
    gPortalWantsSignIn = false;
    // Megler's apps: MeglerApp.*, of our publisher. (A build with Microsoft Edge's identity, MEGLER_XBOX_EDGE_IDENTITY,
    // docs/XBOX.md, names them Microsoft.MicrosoftEdge.* of the generated length, and takes the MeglerApp.* of before too.)
    const std::string publisherId = narrow(Package::Current().Id().PublisherId());
    for (const devicePortal::Package& p : packages) {
        const std::string& full = p.fullName;
        const size_t first = full.find('_'), second = first == std::string::npos ? std::string::npos : full.find('_', first + 1);
        if (second == std::string::npos) continue;
#if defined(MEGLER_XBOX_EDGE_IDENTITY)
        if (full.rfind("MeglerApp.", 0) != 0 && !(first == 50 && full.rfind("Microsoft.MicrosoftEdge.", 0) == 0)) continue;
#else
        if (full.rfind("MeglerApp.", 0) != 0) continue;
#endif
        if (full.size() < publisherId.size() || full.compare(full.size() - publisherId.size(), publisherId.size(), publisherId) != 0) continue;
        const std::string version = full.substr(first + 1, second - first - 1);
        out.push_back({full.substr(0, first), madeByVersion(version), full, version});
    }
    shellLog::write(format("device portal: %u packages listed, %u matching Megler apps",
                           unsigned(packages.size()), unsigned(out.size())));
    if (reachable) reachable();
    return true;
#else
    /*
     * Windows's package manager lists the user's packages at once (the restricted capability packageQuery), where the
     * Device Portal took 11 s on an HP Elite x3, more than a minute on a Lumia 650, and at times never answered on a Lumia
     * 950 XL; the portal is asked nothing any more on a phone or a PC. Where the package manager refuses Megler -- a phone
     * grants packageQuery only with the capability part of its interop unlock -- the Store's and a company hub's way:
     * InstallationManager's packages of this app's publisher, which every app's own package shares with Megler, and which
     * Windows gives with no capability. (0.1.0.682 asked InstallationManager first, and ended at every start on a Lumia
     * 650 over a property its packages do not have: howInstalled.) The flag no-package-manager takes its way alone.
     */
    const std::wstring publisherId(Package::Current().Id().PublisherId());
    std::string refused;
    if (!flagSet(L"no-package-manager")) {
        try {
            std::vector<InstalledApp> found;
            // Once a run, for the log: how many of the phone's packages Windows counts as a developer's, and how Megler's are.
            const bool tell = gPackageManager.load() != 1;
            unsigned all = 0, developers = 0;
            std::string own;
            for (auto const& package : winrt::Windows::Management::Deployment::PackageManager().FindPackagesForUser(L"")) {
                const auto id = package.Id();
                const std::wstring name(id.Name());
                if (tell) {
                    all++;
                    if (developerPackage(package)) developers++;
                    if ((name == L"Megler" || name.compare(0, 10, L"MeglerApp.") == 0) && std::wstring(id.PublisherId()) == publisherId)
                        own += "; " + narrow(name) + " " + howInstalled(package);
                }
                if (name.compare(0, 10, L"MeglerApp.") != 0 || std::wstring(id.PublisherId()) != publisherId) continue;
                const auto v = id.Version();
                const std::string version = format("%u.%u.%u.%u", v.Major, v.Minor, v.Build, v.Revision);
                found.push_back({narrow(name), madeByVersion(version), narrow(std::wstring(id.FullName())), version});
            }
            if (gPackageManager.exchange(1) != 1)
                shellLog::write(format("app package: Windows's package manager lists the apps' packages; %u of the %u packages are developer's",
                                       developers, all) + own);
            if (reachable) reachable();
            out = std::move(found);
            return true;
        } catch (hresult_error const& e) {
            refused = format("Windows's package manager did not list the packages (0x%08x %s)", unsigned(e.code()), narrow(e.message()).c_str());
            if (gPackageManager.exchange(-1) != -1) shellLog::write("app package: " + refused);
        }
    } else {
        refused = "Windows's package manager not asked (the flag no-package-manager)";
    }
    std::string why;
    std::vector<Package> mine;
    if (publisherPackages(mine, why)) {
        std::vector<InstalledApp> found;
        std::string own;
        const bool tell = gInstallationManager.load() != 1;
        for (auto const& package : mine) {
            const auto id = package.Id();
            const std::wstring name(id.Name());
            if (name.compare(0, 10, L"MeglerApp.") != 0 || std::wstring(id.PublisherId()) != publisherId) {
                if (tell && name == L"Megler") own += "; Megler " + howInstalled(package);
                continue;
            }
            const auto v = id.Version();
            const std::string version = format("%u.%u.%u.%u", v.Major, v.Minor, v.Build, v.Revision);
            found.push_back({narrow(name), madeByVersion(version), narrow(std::wstring(id.FullName())), version});
            if (tell) own += "; " + narrow(name) + " " + version + " " + howInstalled(package);
        }
        if (gInstallationManager.exchange(1) != 1)
            shellLog::write(format("app package: InstallationManager lists the packages of Megler's publisher, as the Store lists its own: %u "
                                   "of them the apps'",
                                   unsigned(found.size())) + own);
        if (reachable) reachable();
        out = std::move(found);
        return true;
    }
    if (gInstallationManager.exchange(-1) != -1) shellLog::write("app package: InstallationManager lists nothing here: " + why);
    error = refused + "; InstallationManager: " + why;
    return false;
#endif
}

std::string packageLister() {
#if defined(MEGLER_XBOX)
    return "the Xbox's Device Portal";
#else
    return "Windows's package manager";
#endif
}

InstallResult uninstall(const InstalledApp& app) {
#if defined(MEGLER_XBOX)
    // On an Xbox, through its Device Portal, which installed it.
    const devicePortal::Answer answer = consolePortal().uninstall(app.fullName);
    if (!answer.ok) return {false, portalSaid(answer)};
    unregisterServiceApk(app.fullName);
    shellLog::write("app package: " + app.fullName + " uninstalled through the Xbox's Device Portal");
    return {true, "Uninstalled."};
#else
    // Windows's package manager (packageManagement), as installWithPackageManager installs; refused for access where Megler
    // has not got that capability, as an install is (InstallResult::accessDenied): then InstallationManager's way, the Store's.
    const auto otherWay = [&app](const InstallResult& refused) -> InstallResult {
        if (!refused.accessDenied && !flagSet(L"no-package-manager")) return refused;
        std::string said;
        if (removeByInstallationManager(app.fullName, said)) {
            unregisterServiceApk(app.fullName);
            shellLog::write("app package: " + app.fullName + " uninstalled by InstallationManager, as the Store uninstalls");
            return {true, "Uninstalled."};
        }
        shellLog::write("app package: InstallationManager did not uninstall " + app.fullName + " either: " + said);
        InstallResult again = refused;
        again.said += "; through InstallationManager, " + said;
        return again;
    };
    if (flagSet(L"no-package-manager")) return otherWay({false, "the flag no-package-manager", false});
    /*
     * Asked of C++/WinRT's PackageManager, and where that is refused for access, of one made from an activation factory of
     * its own, at once and again after 3 s, as an install is (installWithPackageManager): a phone resumed from suspension
     * refuses the first (0x80070005) where one asked a moment later takes the call. Asked once, a Lumia's Megler (0.1.0.699,
     * Windows 10.0.15254) had two uninstalls refused so, InstallationManager's way with them, and the apps stayed on the
     * phone, while it uninstalled another twenty minutes earlier.
     */
    InstallResult refused{false, "Windows's package manager could not be asked to uninstall it", false};
    for (int way = 0; way < 3; way++) {
        int32_t code = 0;
        try {
            if (way == 2) std::this_thread::sleep_for(std::chrono::seconds(3));
            const winrt::Windows::Management::Deployment::PackageManager manager =
                way == 0 ? winrt::Windows::Management::Deployment::PackageManager() : freshPackageManager();
            if (!manager) {
                shellLog::write("app package: no PackageManager from an activation factory of its own");
                break;
            }
            const auto result = manager.RemovePackageAsync(widen(app.fullName)).get();
            if (result.ErrorText().empty()) {
                unregisterServiceApk(app.fullName);
                shellLog::write("app package: " + app.fullName + " uninstalled by Windows's package manager" +
                                (way ? ", asked of a PackageManager of a fresh activation factory after a refusal for access" : ""));
                return {true, "Uninstalled."};
            }
            code = result.ExtendedErrorCode();
            const std::string said = format("0x%08x ", unsigned(code)) + narrow(result.ErrorText());
            shellLog::write("app package: Windows's package manager did not uninstall " + app.fullName + (way ? " (fresh): " : ": ") + said);
            refused = {false, "Windows's package manager did not uninstall it: " + said, code == E_ACCESSDENIED};
        } catch (hresult_error const& e) {
            code = e.code();
            const std::string said = format("0x%08x ", unsigned(code)) + narrow(e.message());
            shellLog::write("app package: Windows's package manager could not be asked to uninstall " + app.fullName + (way ? " (fresh): " : ": ") + said);
            refused = {false, "Windows's package manager could not be asked to uninstall it: " + said, code == E_ACCESSDENIED};
        }
        if (code != E_ACCESSDENIED) break;
    }
    if (refused.accessDenied) sayRefusedForAccess();
    return otherWay(refused);
#endif
}

AppsStorage appsStorage(std::vector<InstalledApp>& apps) {
    AppsStorage storage;
#if defined(MEGLER_XBOX)
    // (An Xbox has one place for its apps, and its Device Portal installs them: nothing to choose.)
    (void)apps;
    return storage;
#else
    if (isSingleApp()) return storage;
    using namespace winrt::Windows::Management::Deployment;
    const Volumes all = packageVolumes();
    const placement::AppsPlace place = keptPlace(all);
    storage.ask = place.ask;
    storage.chosen = place.chosen;
    storage.why = all.why;
    for (size_t i = 0; i < all.places.size(); i++) {
        AppsVolume volume;
        volume.place = all.places[i];
        volume.title = placement::volumeTitle(volume.place, platform::isMobile());
        volume.megler = int(i) == all.meglers;
        volume.kept = int(i) == place.volume;
        // Its free space: of a folder on it Megler may ask it of (its own LocalState is on the volume Megler is on), else as
        // the package manager says it.
        const std::wstring folders[] = {volume.megler ? platform::localStateDirectory() : std::wstring(), volume.place.mountPoint,
                                        volume.place.storePath};
        for (const std::wstring& folder : folders) {
            ULARGE_INTEGER free = {}, total = {};
            if (folder.empty() || !GetDiskFreeSpaceExW(folder.c_str(), &free, &total, nullptr)) continue;
            volume.freeBytes = free.QuadPart;
            volume.totalBytes = total.QuadPart;
            break;
        }
        if (!volume.freeBytes && all.volumes[i]) {
            try {
                volume.freeBytes = all.volumes[i].GetAvailableSpaceAsync().get();
            } catch (hresult_error const&) {
            }
        }
        storage.volumes.push_back(volume);
    }
    // Which volume each app is on. One volume: that one. More: each volume's own list of the user's packages; for what no
    // volume lists, the install folder, as the package manager says it, and InstallationManager where that is refused.
    if (all.volumes.size() == 1) {
        for (InstalledApp& app : apps) app.volume = 0;
    } else if (all.volumes.size() >= 2 && !apps.empty()) {
        std::map<std::string, int> where;  // by a package's full name
        const std::wstring publisherId(Package::Current().Id().PublisherId());
        const auto ours = [&publisherId](const Package& package) {
            const auto id = package.Id();
            return std::wstring(id.Name()).compare(0, 10, L"MeglerApp.") == 0 && std::wstring(id.PublisherId()) == publisherId;
        };
        std::string refused;
        for (size_t i = 0; i < all.volumes.size(); i++) {
            if (!all.volumes[i]) continue;
            try {
                for (auto const& package : all.volumes[i].FindPackagesForUser(L""))
                    if (ours(package)) where[narrow(std::wstring(package.Id().FullName()))] = int(i);
            } catch (hresult_error const& e) {
                refused += format("%s%s: 0x%08x", refused.empty() ? "" : "; ", narrow(all.places[i].storePath).c_str(), unsigned(e.code()));
            }
        }
        const auto missing = [&] {
            for (const InstalledApp& app : apps)
                if (!where.count(app.fullName)) return true;
            return false;
        };
        const auto byFolder = [&](const Package& package) {
            try {
                if (!ours(package)) return;
                const std::string fullName = narrow(std::wstring(package.Id().FullName()));
                if (where.count(fullName)) return;
                const int at = volumeByFolder(all, package);
                if (at >= 0) where[fullName] = at;
            } catch (hresult_error const&) {
            }
        };
        if (missing()) {
            try {
                for (auto const& package : PackageManager().FindPackagesForUser(L"")) byFolder(package);
            } catch (hresult_error const&) {
            }
        }
        if (missing()) {
            std::vector<Package> mine;
            std::string why;
            if (publisherPackages(mine, why))
                for (auto const& package : mine) byFolder(package);
        }
        size_t unknown = 0;
        for (InstalledApp& app : apps) {
            const auto it = where.find(app.fullName);
            app.volume = it == where.end() ? -1 : it->second;
            if (app.volume < 0) unknown++;
        }
        // Said when it is another answer than the last: what a phone's volumes say of their packages is not written down.
        std::string line = format("app package: of the %u apps' packages, ", unsigned(apps.size()));
        for (size_t i = 0; i < all.places.size(); i++) {
            size_t n = 0;
            for (const InstalledApp& app : apps)
                if (app.volume == int(i)) n++;
            line += format("%u on ", unsigned(n)) + narrow(all.places[i].storePath) + ", ";
        }
        line += format("%u on a volume Windows does not say", unsigned(unknown)) +
                (refused.empty() ? std::string() : " (a volume's own list was refused: " + refused + ")");
        static std::mutex mutex;
        static std::string said;
        std::lock_guard<std::mutex> lock(mutex);
        if (line != said) {
            said = line;
            shellLog::write(line);
        }
    }
    return storage;
#endif
}

void keepAppsOn(const std::string& volumeName) {
    settings::setMegler(settings::appsVolume, volumeName);
    shellLog::write("app package: Megler's apps are kept on " + volumeName + " from now on: the user chose it");
}

InstallResult moveToKeptVolume(const InstalledApp& app, const std::function<void(const std::string&)>& progress) {
#if defined(MEGLER_XBOX)
    (void)app;
    (void)progress;
    return {false, "An Xbox keeps its apps where the console puts them."};
#else
    std::lock_guard<std::mutex> one(gDeployMutex);
    const Volumes all = packageVolumes();
    const placement::AppsPlace place = keptPlace(all);
    if (place.volume < 0)
        return {false, "Windows lists Megler no storage to move it to" + (all.why.empty() ? std::string() : " (" + all.why + ")") +
                           ". Windows's Settings › System › Storage moves an app."};
    std::wstring fullName;
    const int at = volumeOfPackage(all, app.identity, fullName);
    if (fullName.empty()) fullName = widen(app.fullName);
    if (at == place.volume) return {true, "It is on " + volumeSaid(all, at) + " already."};
    return movePackage(all, fullName, place.volume, progress);
#endif
}

std::string meglerVersion() { return versionString(); }

namespace {
/// Whether this (32-bit ARM) Megler runs on a 64-bit ARM Windows rather than a 32-bit ARM one. IsWow64Process2 says
/// which; it came with Windows 10 1709, the first Windows on 64-bit ARM, so a Windows without it -- build 15035 of
/// Windows RT's tablets -- is a 32-bit ARM one. Looked up by name, as a static import of it would keep Megler from
/// starting there at all.
bool windowsOnArm64() {
    using Wow64Process2 = BOOL(WINAPI*)(HANDLE, USHORT*, USHORT*);
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const auto fn = kernel ? reinterpret_cast<Wow64Process2>(reinterpret_cast<void*>(GetProcAddress(kernel, "IsWow64Process2"))) : nullptr;
    USHORT process = 0, native = 0;
    return fn && fn(GetCurrentProcess(), &process, &native) && native == IMAGE_FILE_MACHINE_ARM64;
}
}

std::string ownPackageSuffix() {
    static const std::string suffix = [] {
        using winrt::Windows::System::ProcessorArchitecture;
        ProcessorArchitecture arch = ProcessorArchitecture::Unknown;
        try {
            arch = winrt::Windows::ApplicationModel::Package::Current().Id().Architecture();
        } catch (...) {
        }
        const char* name = arch == ProcessorArchitecture::Arm     ? "arm"
                           : arch == ProcessorArchitecture::Arm64 ? "arm64"
                           : arch == ProcessorArchitecture::X64   ? "x64"
                           : arch == ProcessorArchitecture::X86   ? "x86"
                                                                  : "";
#if defined(MEGLER_XBOX_EDGE_IDENTITY)
        const bool edge = true;
#else
        const bool edge = false;
#endif
        // (shell/OwnUpdate.h says which: an Xbox's own, tools/build-appx.sh x64 --xbox, also for the desktop's x64 Megler put
        // on a console; the phone's, a computer's, Windows RT's.)
        const std::string family = platform::deviceFamily();
        return ownUpdate::packageSuffix(family, name, arch == ProcessorArchitecture::Arm && family == "Windows.Desktop" && windowsOnArm64(), edge);
    }();
    return suffix;
}

std::string madeByVersion(const std::string& packageVersion) { return packageVersions::madeBy(packageVersion); }

std::string appPackageVersion(const std::string& installedVersion) { return packageVersions::next(ownPackageVersion(), installedVersion); }

bool olderVersion(const std::string& a, const std::string& b) { return packageVersions::older(a, b); }

namespace {

uint64_t treeSize(const std::wstring& dir) {
    uint64_t total = 0;
    for (const auto& name : files::list(dir, L"*")) total += files::size(dir + L"\\" + name);
    for (const auto& name : files::listFolders(dir, L"*")) total += treeSize(dir + L"\\" + name);
    return total;
}

} // namespace

void removeUnusedAndroidRoots(const std::vector<InstalledApp>& installed) {
    if (isSingleApp()) return;
    const std::wstring shared = sharedFolder();
    if (shared.empty()) return;
    const std::string current = versionString();
    for (const auto& name : files::listFolders(shared + L"\\android", L"*")) {
        // <version>, or on desktop Windows <version>-<ABI> (androidRootName): every ABI's of a version is kept alike.
        const std::string version = narrow(name).substr(0, narrow(name).find('-'));
        // This build's, a newer one's (a Megler put back to an older build), and those packages are still of, stay.
        if (!olderVersion(version, current) ||
            std::any_of(installed.begin(), installed.end(), [&](const InstalledApp& a) { return a.version == version; }))
            continue;
        const std::wstring root = shared + L"\\android\\" + name;
        const uint64_t size = treeSize(root);
        // "complete" first: a root without it is never read, whatever of the rest stays.
        files::remove(root + L"\\complete");
        if (files::removeTree(root))
            shellLog::write("app package: Android's files of " + version + " removed from the shared folder (" + formattedByteCount(size) +
                            "): no app's package is of that build any more");
        else
            shellLog::write("app package: Android's files of " + version + " could not all be removed from the shared folder");
    }
}

void removeUnusedServiceCopies() {
    if (isSingleApp()) return;
    const std::wstring shared = sharedFolder();
    if (shared.empty()) return;
    std::string record, other;
    const std::string keep = files::read(shared + L"\\services\\gms-package.txt", record) ? iniValue(record, "cache") : std::string();
    const std::string keepMicroG = files::read(shared + L"\\services\\microg-package.txt", other) ? iniValue(other, "cache") : std::string();
    // And each microG's of another name (variant-<package>.txt: MicroG RE's), which was removed here as soon as it was
    // registered, and registered again at each listing (the HP Elite x3, 0.1.0.718).
    std::vector<std::string> keepVariants;
    for (const auto& name : files::list(shared + L"\\services", L"variant-*.txt")) {
        std::string variant;
        if (files::read(shared + L"\\services\\" + name, variant)) keepVariants.push_back(iniValue(variant, "cache"));
    }
    uint64_t freed = 0;
    int removed = 0, left = 0;
    for (const auto& name : files::listFolders(shared + L"\\services", L"*")) {
        // Only the copies' folders, named by their tokens (hexadecimal and '-'): gsf and the registered copy stay.
        const std::string token = narrow(name);
        if (token.empty() || token == keep || token == keepMicroG || token.find_first_not_of("0123456789abcdef-") != std::string::npos) continue;
        if (std::find(keepVariants.begin(), keepVariants.end(), token) != keepVariants.end()) continue;
        const std::wstring folder = shared + L"\\services\\" + name;
        const uint64_t size = treeSize(folder);
        if (files::removeTree(folder)) {
            freed += size;
            removed++;
        } else {
            left++;
        }
    }
    if (removed || left)
        shellLog::write(format("microG: %d older copies of Google Play services' APK removed from the shared folder (%s)", removed,
                               formattedByteCount(freed).c_str()) +
                        (left ? format("; %d still open in an app, left for the next time", left) : std::string()));
}

void removeOldHandedApks() {
    if (isSingleApp()) return;
    const std::wstring shared = sharedFolder();
    if (shared.empty()) return;
    // And a copy of a package left in install-copy (installWithPackageManager): Megler's own update, once installed, ends
    // the Megler that would have removed it. Not while a package is being installed.
    const std::wstring copies = shared + L"\\install-copy";
    if (files::exists(copies) && gDeployMutex.try_lock()) {
        const uint64_t size = treeSize(copies);
        if (files::removeTree(copies))
            shellLog::write("app package: a copy of a package left in the shared folder's install-copy removed (" + formattedByteCount(size) + ")");
        gDeployMutex.unlock();
    }
    const std::wstring incoming = shared + L"\\incoming";
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    const uint64_t nowTicks = (uint64_t(now.dwHighDateTime) << 32) | now.dwLowDateTime, hour = 36000000000ull;
    uint64_t freed = 0;
    int removed = 0;
    for (const auto& name : files::list(incoming, L"*")) {
        const std::wstring path = incoming + L"\\" + name;
        WIN32_FILE_ATTRIBUTE_DATA data = {};
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) continue;
        const uint64_t written = (uint64_t(data.ftLastWriteTime.dwHighDateTime) << 32) | data.ftLastWriteTime.dwLowDateTime;
        // A fresh one may still wait for its request's answer.
        if (written + hour > nowTicks) continue;
        const uint64_t size = (uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
        if (files::remove(path)) {
            freed += size;
            removed++;
        }
    }
    if (removed)
        shellLog::write(format("import: %d APKs apps had handed over removed from the shared folder's incoming (%s)", removed,
                               formattedByteCount(freed).c_str()));
}

void logSharedSpace() {
    static std::atomic<bool> said{false};
    if (isSingleApp() || said.exchange(true)) return;
    const std::wstring shared = sharedFolder();
    if (shared.empty()) return;
    uint64_t total = files::folderSize(shared);
    std::string parts;
    for (const auto& name : files::listFolders(shared, L"*")) {
        const uint64_t size = treeSize(shared + L"\\" + name);
        total += size;
        parts += format("%s%s %s", parts.empty() ? "" : ", ", narrow(name).c_str(), formattedByteCount(size).c_str());
    }
    shellLog::write("storage: the shared folder holds " + formattedByteCount(total) + ": " + parts);
    // Its apps' own storage, the largest five.
    std::vector<std::pair<uint64_t, std::string>> apps;
    for (const auto& name : files::listFolders(shared + L"\\apps", L"*")) apps.push_back({treeSize(shared + L"\\apps\\" + name), narrow(name)});
    std::sort(apps.begin(), apps.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::string largest;
    for (size_t i = 0; i < apps.size() && i < 5; i++)
        largest += format("%s%s %s", largest.empty() ? "" : ", ", apps[i].second.c_str(), formattedByteCount(apps[i].first).c_str());
    if (!largest.empty()) shellLog::write("storage: the apps' storage there, the largest: " + largest);
    int copies = 0;
    for (const auto& name : files::listFolders(shared + L"\\services", L"*"))
        if (narrow(name).find_first_not_of("0123456789abcdef-") == std::string::npos) copies++;
    shellLog::write(format("storage: %d copies of Google Play services' APK in the shared folder's services", copies));
}

std::wstring installedApk(const std::string& fullName) {
    const std::wstring install = platform::installDirectory();
    const size_t slash = install.find_last_of(L'\\');
    return (slash == std::wstring::npos ? install : install.substr(0, slash)) + L"\\" + widen(fullName) + L"\\app\\app.apk";
}

bool canRead(const std::wstring& apk) {
    // (Another's writing allowed: the once-a-build check of the bundled APKs holds each copy open for writing while it compares
    // it (bundledApks::checkLater, files::mend), and Google Play services' registration after Update All's install of it,
    // asking here at that moment, failed: no app had it until GMS's own package was opened.)
    winrt::file_handle h{CreateFile2(apk.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING, nullptr)};
    char head[4] = {};
    DWORD got = 0;
    return h && ReadFile(h.get(), head, sizeof(head), &got, nullptr) && got == 4 && !memcmp(head, "PK\3\4", 4);
}

std::vector<std::wstring> reportedSplits(const std::wstring& apk) {
    using namespace winrt::Windows::Data::Json;
    std::vector<std::wstring> splits;
    // The app's report, beside its APK (make: app.apk.json), names the splits it was read with; a bundle's are unpacked as
    // split_<name>.apk (core/src/apk/mg_bundle.c). (A package's block map would list them, but Windows refuses another package
    // the package's own files: AppxBlockMap.xml gave error 5 on a Lumia 650.)
    std::string json;
    if (!files::read(apk + L".json", json)) {
        shellLog::write(format("app package: the report beside %s could not be read (error %lu)", narrow(apk).c_str(), GetLastError()));
        return splits;
    }
    JsonObject o{nullptr};
    if (!JsonObject::TryParse(widen(json), o) || !o.HasKey(L"splits") || o.GetNamedValue(L"splits").ValueType() != JsonValueType::Array)
        return splits;
    for (IJsonValue const& value : o.GetNamedArray(L"splits")) {
        if (value.ValueType() != JsonValueType::String) continue;
        const std::string name = "split_" + narrow(value.GetString()) + ".apk";
        if (plainName(name) && name.find('/') == std::string::npos) splits.push_back(widen(name));
    }
    return splits;
}

bool inSharedApks(const std::wstring& path) {
    const std::wstring shared = sharedFolder();
    if (shared.empty()) return false;
    const std::wstring apks = shared + L"\\apks\\";
    return path.size() > apks.size() && _wcsnicmp(path.c_str(), apks.c_str(), apks.size()) == 0;
}

void sharedApkInstalled(const Made& made) {
    const size_t slash = made.apkFolder.find_last_of(L'\\');
    const std::wstring shared = sharedFolder();
    if (made.apkFolder.empty() || slash == std::wstring::npos || shared.empty()) return;
    const std::wstring dir = shared + L"\\" + made.apkFolder.substr(0, slash), record = dir + L"\\installed.txt";
    if (!files::write(record + L".part", narrow(made.apkFolder.substr(slash + 1))) || !files::move(record + L".part", record))
        shellLog::write(format("app package: %s could not be written (error %lu): the APK's folder stays while Megler's library reads it",
                               narrow(record).c_str(), GetLastError()));
}

std::vector<sharedApks::Known> settleSharedApks(const std::vector<InstalledApp>& installed, const std::vector<std::wstring>& read) {
    if (isSingleApp()) return {};
    const std::wstring shared = sharedFolder();
    if (shared.empty()) return {};
    std::vector<sharedApks::Installed> packages;
    for (const InstalledApp& app : installed) packages.push_back({app.identity, app.fullName});
    FILETIME time;
    GetSystemTimeAsFileTime(&time);
    const uint64_t now = (uint64_t(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    // (The packages made and not installed by Megler wait where make puts them.)
    const std::wstring made = platform::localStateDirectory() + L"\\packages";
    const sharedApks::Plan plan = sharedApks::plan(sharedApks::look(shared, made, read), packages, now);
    sharedApks::apply(plan, shared, made);
    return plan.known;
}

bool meglersStorageShared() {
    static const bool shared = !sharedFolder().empty() && files::exists(platform::localStateDirectory() + L"\\storage-in-shared.txt");
    return shared;
}

void shareMeglersStorage() {
    const std::wstring shared = sharedFolder(), local = platform::localStateDirectory(), marker = local + L"\\storage-in-shared.txt";
    if (isSingleApp() || shared.empty() || files::exists(marker)) return;
    shellLog::write("storage: Megler's storage of before being copied to the shared folder");
    uint64_t copied = 0;
    bool ok = !files::exists(local + L"\\sdcard") || copyTree(local + L"\\sdcard", shared + L"\\sdcard", copied, true);
    for (const auto& name : files::listFolders(local + L"\\apps", L"*")) {
        const std::wstring part = local + L"\\apps\\" + name + L"\\sdcard";
        if (!files::exists(part) || files::exists(shared + L"\\apps\\" + name + L"\\megler-data.txt")) continue;
        if (!copyTree(part, shared + L"\\apps\\" + name + L"\\sdcard", copied, true)) {
            shellLog::write(format("storage: %s could not be copied (error %lu)", narrow(part).c_str(), GetLastError()));
            ok = false;
        }
    }
    if (ok && files::write(marker, "Megler " + versionString() + " copied its storage to " + narrow(shared) + "\r\n"))
        shellLog::write("storage: Megler's storage copied to the shared folder, " + formattedByteCount(copied) + "; Megler uses it from its next start");
    else
        shellLog::write("storage: Megler's storage was not all copied; tried again at the next start");
}

// (Coroutines of their own rather than lambdas called where they are made: VS 2017's MSVC refuses those, C2264.)
static winrt::fire_and_forget openWithSystemAsync(std::wstring path, std::function<void(bool)> done) {
        bool ok = false;
        try {
            auto file = co_await StorageFile::GetFileFromPathAsync(path);
            ok = co_await winrt::Windows::System::Launcher::LaunchFileAsync(file);
        } catch (hresult_error const& e) {
            shellLog::write("app package: " + narrow(path) + " could not be opened: " + narrow(e.message()));
        }
        shellLog::write("app package: " + narrow(path) + (ok ? " handed to Windows" : " not taken by Windows"));
        if (done) done(ok);
}

void openWithSystem(const std::wstring& path, std::function<void(bool)> done) { openWithSystemAsync(path, std::move(done)); }

std::wstring signingCertificate() { return platform::localStateDirectory() + L"\\signing\\MeglerApps.cer"; }

std::string trustCommand() {
    return "Import-Certificate -FilePath \"" + narrow(signingCertificate()) + "\" -CertStoreLocation Cert:\\LocalMachine\\TrustedPeople";
}

static winrt::fire_and_forget showSigningCertificateAsync(std::function<void(bool)> done) {
        bool ok = false;
        const std::wstring certificate = signingCertificate();
        try {
            auto folder = co_await StorageFolder::GetFolderFromPathAsync(certificate.substr(0, certificate.find_last_of(L'\\')));
            winrt::Windows::System::FolderLauncherOptions options;
            options.ItemsToSelect().Append(co_await folder.GetFileAsync(L"MeglerApps.cer"));
            ok = co_await winrt::Windows::System::Launcher::LaunchFolderAsync(folder, options);
        } catch (hresult_error const& e) {
            shellLog::write("app package: the folder of " + narrow(certificate) + " could not be shown: " + narrow(e.message()));
        }
        shellLog::write("app package: the folder of " + narrow(certificate) + (ok ? " shown in File Explorer" : " not shown by Windows"));
        if (done) done(ok);
}

void showSigningCertificate(std::function<void(bool)> done) { showSigningCertificateAsync(std::move(done)); }

static std::atomic<bool> gSelfUpdating{false};
static std::mutex gSelfUpdateMutex;
static std::string gSelfUpdateTo, gSelfUpdateFailure;
// The version of Megler's own update that waits in Pictures\Megler for power this run (ownUpdateWaitsForPower).
static std::string gWaitsForPower;

bool selfUpdating() { return gSelfUpdating; }

std::string selfUpdateVersion() {
    std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
    return gSelfUpdating ? gSelfUpdateTo : std::string();
}

std::string selfUpdateFailure() {
    std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
    return gSelfUpdateFailure;
}

bool updateWaitsForPower(const std::string& version) {
    std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
    return !version.empty() && gWaitsForPower == version;
}

namespace {
/*
 * Whether Windows refused a package for its data, as a copy or a download damaged on its way is: invalid data, a block map
 * or a block's hash that does not match, a CRC, a digest the signature does not match. A Lumia 650's copy of 650 made over
 * USB had the right size and other bytes; Windows's installer said 0x8007000d, and Megler, which had tried it, said nothing.
 */
bool damagedCopy(std::string said) {
    std::transform(said.begin(), said.end(), said.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    for (const char* code : {"0x8007000d", "0x80080205", "0x80080206", "0x80080207", "0x80070017", "0x80096010"})
        if (said.find(code) != std::string::npos) return true;
    return false;
}

/// The newer Megler in Pictures\Megler as `file` not installed for `said` (`denied`: refused for access, InstallResult::
/// accessDenied): what the Library says (selfUpdateFailure).
void rememberFailure(const std::string& file, const std::string& version, const std::string& said, bool denied = false) {
    const std::string text = denied              ? ownUpdateRefusedText(version, file, true)
                             : damagedCopy(said) ? i18n::t("selfUpdate.damaged", {{"version", version}, {"file", file}})
                                                 : i18n::t("selfUpdate.notInstalled", {{"version", version}, {"why", said}});
    std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
    gSelfUpdateFailure = text;
}
}

std::string ownUpdateRefusedText(const std::string& version, const std::string& file, bool inPictures) {
    // (Windows's own installer takes a package the file manager hands it whatever Megler's capabilities: the way round.)
    const std::string opener = i18n::t(platform::isMobile() ? "selfUpdate.opener.phone" : "selfUpdate.opener.pc");
    return i18n::t("selfUpdate.refused", {{"version", version}}) + " " +
           accessDeniedText(i18n::t(inPictures ? "selfUpdate.openFromPictures" : "selfUpdate.downloadAndOpen", {{"file", file}, {"opener", opener}}));
}

bool keepRefusedUpdate(const std::wstring& appx, const std::wstring& certificate, const std::string& version, const std::string& why) {
    const std::string file = narrow(appx.substr(appx.find_last_of(L'\\') + 1));
    bool moved = false;
    try {
        // LocalState is out of the file manager's reach; Pictures\Megler is where a phone's owner copies Megler's updates to.
        auto folder = KnownFolders::PicturesLibrary().CreateFolderAsync(L"Megler", CreationCollisionOption::OpenIfExists).get();
        StorageFile::GetFileFromPathAsync(appx).get().MoveAsync(folder, widen(file), NameCollisionOption::ReplaceExisting).get();
        moved = true;
        // (Its certificate with it, for whoever installs it by hand; installCopiedUpdate needs it on an Xbox alone.)
        if (files::exists(certificate))
            StorageFile::GetFileFromPathAsync(certificate).get().MoveAsync(folder, L"Megler.cer", NameCollisionOption::ReplaceExisting).get();
        shellLog::write("update: " + file + " moved to Pictures\\Megler, where the file manager opens it and Megler tries it again at its next start");
    } catch (hresult_error const& e) {
        shellLog::write(format("update: %s could not be moved to Pictures\\Megler: 0x%08x ", file.c_str(), unsigned(e.code())) + narrow(e.message()));
    }
    std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
    gSelfUpdateFailure = why.empty() ? ownUpdateRefusedText(version, file, moved) : why;
    if (!why.empty() && moved) gWaitsForPower = version;
    return moved;
}

std::string ownUpdateWaitsForPower(const std::string& version) {
    if (flagSet(L"test-low-battery")) return ownUpdate::powerWaitText(version, 10);
    try {
        using namespace winrt::Windows::System::Power;
        const int percent = PowerManager::RemainingChargePercent();
        if (ownUpdate::waitsForPower(percent, PowerManager::BatteryStatus() == BatteryStatus::Discharging))
            return ownUpdate::powerWaitText(version, percent);
    } catch (hresult_error const& e) {
        // (Where Windows cannot say how the battery is, the update goes, as it always did.)
        shellLog::write(format("update: Windows does not say how the battery is (0x%08x)", unsigned(e.code())));
    }
    return {};
}

bool updateRefusedForAccess(const std::string& version) {
    std::string record;
    if (!files::read(platform::localStateDirectory() + L"\\update-tried-" + widen(version), record)) return false;
    // The last try's result (installOwnUpdate writes "denied: " for it), with no try begun after it.
    const size_t denied = record.rfind("denied: ");
    return denied != std::string::npos && (denied == 0 || record[denied - 1] == '\n') && record.find(" installs ", denied) == std::string::npos;
}

InstallResult installOwnUpdate(const std::wstring& appx, const std::wstring& certificate, const std::string& version, const std::string& from) {
    // Not with the battery low and the phone not charging (ownUpdate::minimumChargePercent): nothing is asked of Windows, and
    // no try is written down.
    if (const std::string power = ownUpdateWaitsForPower(version); !power.empty()) {
        shellLog::write("update: Megler " + version + " " + from + ": not installed now: " + power);
        InstallResult waits;
        waits.said = power;
        waits.waitsForPower = true;
        return waits;
    }
    const std::wstring tried = platform::localStateDirectory() + L"\\update-tried-" + widen(version);
    files::append(tried, "Megler " + versionString() + " installs " + version + "\r\n");
#if defined(MEGLER_XBOX)
    shellLog::write("update: Megler " + version + " " + from + " (this is " + versionString() +
                    "): installed through the Xbox's Device Portal, which closes this Megler");
#else
    // (The certificate is not handed on: Windows's deployment engine trusts what the machine trusts.)
    (void)certificate;
    shellLog::write("update: Megler " + version + " " + from + " (this is " + versionString() +
                    "): installed by Windows's deployment engine, which closes this Megler");
#endif
    // The screen stays on while the package goes: a phone that locks suspends Megler, and the try has no result.
    {
        std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
        gSelfUpdateTo = version;
    }
    struct Updating {
        Updating() { gSelfUpdating = true; }
        ~Updating() { gSelfUpdating = false; }
    } updating;
    // And Megler's own work meanwhile (shell/ExtendedExecution.h): kept running, minimized, until Windows closes it to replace it.
    extendedExecution::Work work("Megler's own update to " + version + " " + from);
    /*
     * Windows's deployment engine reads the package where it lies (installWithPackageManager). The phone's Device Portal,
     * which was asked where the engine refused until 2026-11-07, was sent it from Megler's memory: a phone of 1 GB lets an
     * app have 390 MB, and a Lumia 650's Megler 574 sending 610's 356 MB was ended by Windows with nothing said, three times.
     */
    const auto step = [](const std::string& said) { shellLog::write("update: " + said); };
#if defined(MEGLER_XBOX)
    // On an Xbox the console's Device Portal installs it, as it installs the apps' packages: sent through Megler's memory as
    // it went to a phone's portal, which a console's app has room for (the package is some 60 MB, Google's APKs being the
    // phone's alone). A portal that could not be reached said nothing of the package: that try is one without a result,
    // made again.
    bool reached = false;
    const InstallResult result = installThroughPortal(appx, certificate, step, &reached);
    const bool unreached = !result.ok && !reached;
#else
    const InstallResult result = installWithPackageManager(appx, step);
    const bool unreached = false;
#endif
    // A damaged copy is not a result either: it is tried again at the next start (Windows refuses it at once), in case a good
    // one was copied in its place. Nor is a refusal for access (Megler has not got packageManagement: accessDeniedText):
    // Windows refuses it at once too, and the next start after the phone's interop unlock is complete installs it.
    const bool damaged = !result.ok && damagedCopy(result.said);
    const bool denied = !result.ok && result.accessDenied;
    shellLog::write("update: " + std::string(result.ok ? "installed: " : "not installed: ") + result.said);
    files::append(tried, std::string(unreached ? "no result: " : damaged ? "damaged: " : denied ? "denied: " : "result: ") +
                             (result.ok ? "installed: " : "not installed: ") + result.said + "\r\n");
    return result;
}

namespace {

/// The folders named Megler in the Pictures library, where Megler's own updates are put: the one the library itself gives,
/// and that of each folder the library is made of -- a phone's own Pictures and its memory card's --, each once.
std::vector<StorageFolder> updateFolders() {
    std::vector<StorageFolder> folders;
    if (auto item = KnownFolders::PicturesLibrary().TryGetItemAsync(L"Megler").get())
        if (auto folder = item.try_as<StorageFolder>()) folders.push_back(folder);
    try {
        for (auto const& part : StorageLibrary::GetLibraryAsync(KnownLibraryId::Pictures).get().Folders()) {
            auto item = part.TryGetItemAsync(L"Megler").get();
            auto folder = item ? item.try_as<StorageFolder>() : nullptr;
            if (!folder) continue;
            const std::wstring path(folder.Path());
            bool taken = false;
            for (auto const& other : folders) taken = taken || _wcsicmp(std::wstring(other.Path()).c_str(), path.c_str()) == 0;
            if (!taken) folders.push_back(folder);
        }
    } catch (hresult_error const&) {
        // (The library's own folder is looked in all the same.)
    }
    return folders;
}

/// Whether `file` ends as a whole package does (ownUpdate::endsAsZip, of its last 4 KB). `read`: whether its end could be
/// read at all, which that of a file another program holds open -- one being written, it may be -- cannot.
bool endsWhole(StorageFile const& file, bool& read) {
    read = false;
    try {
        using namespace winrt::Windows::Storage::Streams;
        const IRandomAccessStream stream = file.OpenAsync(FileAccessMode::Read).get();
        const uint64_t size = stream.Size();
        const uint32_t n = uint32_t(std::min<uint64_t>(size, 4096));
        if (!n) {
            read = true;
            return false;
        }
        const IBuffer tail = stream.GetInputStreamAt(size - n).ReadAsync(Buffer(n), n, InputStreamOptions::None).get();
        read = true;
        return ownUpdate::endsAsZip(tail.data(), tail.Length());
    } catch (hresult_error const&) {
        return false;
    }
}

/// A package of Megler's own in Pictures\Megler.
struct Copied {
    StorageFile file{nullptr};
    StorageFolder folder{nullptr};
    std::string version;
    uint64_t size = 0, changed = 0; // changed: when it was written last, 0 not known
    bool whole = false, read = false; // endsWhole
};

/// Megler's own package for this Windows and processor in Pictures\Megler ("Megler_0.1.0.476_ARM.appx" on a phone): of
/// `version`, or (empty) the newest there that is newer than this Megler. Of one version's files -- a browser's second
/// download beside the first, "Megler_0.1.0.700_ARM (1).appx" -- a whole one before one that is not, then the one changed
/// last. Throws where the folder cannot be read.
std::optional<Copied> copiedPackage(const std::string& version) {
    const std::string suffix = ownPackageSuffix();
    std::optional<Copied> best;
    for (auto const& folder : updateFolders()) {
        for (auto const& file : folder.GetFilesAsync().get()) {
            Copied at;
            at.version = ownUpdate::versionInName(narrow(file.Name()), suffix);
            if (at.version.empty() || (version.empty() ? !olderVersion(versionString(), at.version) : at.version != version)) continue;
            if (best && olderVersion(at.version, best->version)) continue;
            at.file = file;
            at.folder = folder;
            try {
                const auto properties = file.GetBasicPropertiesAsync().get();
                at.size = properties.Size();
                at.changed = uint64_t(properties.DateModified().time_since_epoch().count());
            } catch (hresult_error const&) {
            }
            at.whole = endsWhole(file, at.read);
            if (!best || olderVersion(best->version, at.version) || (at.whole && !best->whole) || (at.whole == best->whole && at.changed > best->changed))
                best = at;
        }
    }
    return best;
}

std::atomic<bool> gCopiedLooking{false};

}

bool installCopiedUpdate() {
    if (isSingleApp()) return false;
    // One look at a time (ui/Ota.cpp asks for one when the file it waits for has come), and none while an update is installed.
    if (gSelfUpdating || gCopiedLooking.exchange(true)) return false;
    std::thread([] {
        struct Looking {
            ~Looking() { gCopiedLooking = false; }
        } looking;
        {
            std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
            gSelfUpdateFailure.clear();
        }
        try {
            const std::optional<Copied> found = copiedPackage({});
            if (!found) return;
            const std::string best = found->version;
            const StorageFile bestFile = found->file;
            const std::string name = narrow(std::wstring(bestFile.Name()));
            // The file's size and times: what tells a file copied there again from the one tried.
            std::string file;
            try {
                const auto properties = bestFile.GetBasicPropertiesAsync().get();
                file = format("%llu bytes, made %llu, changed %llu", static_cast<unsigned long long>(properties.Size()),
                              static_cast<unsigned long long>(bestFile.DateCreated().time_since_epoch().count()),
                              static_cast<unsigned long long>(properties.DateModified().time_since_epoch().count()));
            } catch (hresult_error const&) {
            }
            // A file that does not end as a package does is still being copied there, or was cut short on its way: not tried
            // (Windows would refuse it, and that be written down as its try), and said in the Library. One whose end cannot
            // be read is tried, as every file was.
            if (!found->whole && found->read) {
                shellLog::write("update: " + name + " in Pictures\\Megler does not end as a package does (" + file +
                                "): still being copied, or cut short; not tried");
                std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
                gSelfUpdateFailure = i18n::t("selfUpdate.notWhole", {{"version", best}, {"file", name}});
                return;
            }
            // Not with the battery low and the phone not charging (installOwnUpdate): said in the Library, and tried at a start
            // with power enough, no try counted.
            if (const std::string power = ownUpdateWaitsForPower(best); !power.empty()) {
                shellLog::write("update: " + name + " in Pictures\\Megler: not installed now: " + power);
                std::lock_guard<std::mutex> lock(gSelfUpdateMutex);
                gSelfUpdateFailure = power;
                gWaitsForPower = best;
                return;
            }
            /*
             * A try is written down before it is made, and its result after: a package the installer refused is not tried again.
             * A try that has no result -- this Megler was closed, or suspended before Windows had taken the package (the phone's
             * Device Portal, which installed it until 612, took minutes) -- is made again at the next start, three times in all.
             * 508's first try had no result, and every start after it said "tried once already" (the second, made by hand,
             * ended when the owner went to another app).
             * The tries are the file's: one copied there again since (of another size or time) is tried anew, and one Windows
             * found damaged at every start, in case a good copy was put in its place with the same size and times. A Lumia
             * 650's copy of 650 was damaged on its way over USB, Windows refused it (0x8007000d), and a good copy put in its
             * place would not have been tried.
             */
            const std::wstring tried = platform::localStateDirectory() + L"\\update-tried-" + widen(best);
            std::string record;
            if (files::read(tried, record)) {
                const size_t line = record.rfind("\nfile: ");
                const size_t at = line != std::string::npos ? line + 1 : record.rfind("file: ", 0) == 0 ? 0 : std::string::npos;
                const std::string triedFile = at == std::string::npos ? std::string() : record.substr(at + 6, record.find('\r', at) - (at + 6));
                const size_t damaged = record.rfind("\ndamaged: ");
                const size_t denied = record.rfind("\ndenied: ");
                if (damaged != std::string::npos && record.find(" installs ", damaged) == std::string::npos) {
                    shellLog::write("update: " + name + " in Pictures\\Megler was damaged when tried: tried again, in case it was copied again");
                    files::remove(tried);
                    record.clear();
                } else if (denied != std::string::npos && record.find(" installs ", denied) == std::string::npos) {
                    // (Refused for access: Megler had not got packageManagement. The phone's interop unlock may be complete now.)
                    shellLog::write("update: " + name + " in Pictures\\Megler was refused for access when tried: tried again, in case "
                                    "Megler may install packages now");
                    files::remove(tried);
                    record.clear();
                } else if (!file.empty() && triedFile != file) {
                    shellLog::write("update: " + name + " in Pictures\\Megler is not the file tried before (" +
                                    (triedFile.empty() ? std::string("that one's not written down") : triedFile) + "): tried anew");
                    files::remove(tried);
                    record.clear();
                }
            }
            if (!record.empty()) {
                int tries = 0;
                for (size_t at = record.find(" installs "); at != std::string::npos; at = record.find(" installs ", at + 1)) tries++;
                const size_t result = record.rfind("\nresult: ");
                if (result != std::string::npos || tries >= 3) {
                    shellLog::write(format("update: Megler %s in Pictures\\Megler was tried %d time%s already (%s)", best.c_str(), tries,
                                           tries == 1 ? "" : "s", narrow(tried).c_str()));
                    // Said in the Library too, at every start: the owner saw an update begin "for a second", and nothing more.
                    const size_t from = result == std::string::npos ? result : result + 9;
                    const std::string outcome = from == std::string::npos ? std::string() : record.substr(from, record.find('\r', from) - from);
                    if (outcome.rfind("not installed: ", 0) == 0)
                        rememberFailure(name, best, outcome.substr(15));
                    else if (outcome.empty())
                        rememberFailure(name, best, "none of its three tries ended (Megler was closed or suspended meanwhile)");
                    return;
                }
                shellLog::write(format("update: the try %d of Megler %s did not end (this Megler was closed or suspended while it sent it): tried again",
                                       tries, best.c_str()));
            }
            // Megler.cer beside it is what an Xbox's Device Portal is sent with the package. Windows's deployment engine is
            // handed none (installOwnUpdate): a package fetched with the browser needs none beside it.
            std::wstring certificate;
            if (auto item = found->folder.TryGetItemAsync(L"Megler.cer").get()) certificate = std::wstring(item.Path());
#if defined(MEGLER_XBOX)
            if (certificate.empty()) {
                shellLog::write("update: Megler " + best + " is in Pictures\\Megler without Megler.cer beside it: not installed");
                return;
            }
#endif
            if (!file.empty()) files::append(tried, "file: " + file + "\r\n");
            const InstallResult result = installOwnUpdate(std::wstring(bestFile.Path()), certificate, best, "found in Pictures\\Megler");
            if (!result.ok) rememberFailure(name, best, result.said, result.accessDenied);
        } catch (hresult_error const& e) {
            shellLog::write(format("update: Pictures\\Megler could not be read: 0x%08x ", unsigned(e.code())) + narrow(e.message()));
        }
    }).detach();
    return true;
}

std::optional<CopiedUpdate> copiedUpdate(const std::string& version) {
    if (version.empty()) return std::nullopt;
    try {
        const std::optional<Copied> found = copiedPackage(version);
        if (!found) return std::nullopt;
        CopiedUpdate at;
        at.name = narrow(std::wstring(found->file.Name()));
        at.folder = std::wstring(found->folder.Path());
        at.size = found->size;
        at.changed = found->changed;
        at.whole = found->whole;
        return at;
    } catch (hresult_error const& e) {
        // (Asked every ten seconds while a file is waited for: said once.)
        static std::atomic<bool> told{false};
        if (!told.exchange(true))
            shellLog::write(format("update: Pictures\\Megler could not be looked in: 0x%08x ", unsigned(e.code())) + narrow(e.message()));
        return std::nullopt;
    }
}

std::wstring copiedUpdateFolder() {
    try {
        for (auto const& folder : updateFolders()) {
            const std::wstring path(folder.Path());
            if (!path.empty()) return path;
        }
        return std::wstring(KnownFolders::PicturesLibrary().CreateFolderAsync(L"Megler", CreationCollisionOption::OpenIfExists).get().Path());
    } catch (hresult_error const& e) {
        shellLog::write(format("update: Pictures\\Megler could not be made: 0x%08x ", unsigned(e.code())) + narrow(e.message()));
        return {};
    }
}

int removeCopiedUpdates(const std::string& version) {
    int removed = 0;
    if (version.empty()) return removed;
    try {
        const std::string suffix = ownPackageSuffix();
        for (auto const& folder : updateFolders()) {
            for (auto const& file : folder.GetFilesAsync().get()) {
                const std::string name = narrow(file.Name());
                if (ownUpdate::versionInName(name, suffix) != version) continue;
                try {
                    file.DeleteAsync(StorageDeleteOption::PermanentDelete).get();
                    removed++;
                    shellLog::write("update: " + name + " removed from Pictures\\Megler: its Megler is installed");
                } catch (hresult_error const& e) {
                    shellLog::write(format("update: %s could not be removed from Pictures\\Megler: 0x%08x ", name.c_str(), unsigned(e.code())) +
                                    narrow(e.message()));
                }
            }
        }
    } catch (hresult_error const& e) {
        shellLog::write(format("update: Pictures\\Megler could not be read: 0x%08x ", unsigned(e.code())) + narrow(e.message()));
    }
    return removed;
}

}  // namespace megler::app::appPackage
