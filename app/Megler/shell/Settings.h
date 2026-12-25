// The shell's few settings: "key=value" lines in files of the shared folder, which every package of Megler's reads
// (shell/AppPackage.h, docs/PER-APP-PACKAGES.md):
//   <shared>\settings.ini                   Megler's: what every app is given unless it has its own
//   <shared>\apps\<package>\settings.ini    one app's own, over Megler's; a key not there is Megler's
// Megler's Settings change Megler's; an app's settings, changed in Megler on its page or in its own package from the player's
// menu, change that app's. Each package reads the files when it starts; the app's own package takes Megler's and its own.
// Where Windows gives no shared folder, Megler's are LocalState\settings.ini.
#pragma once

#include <optional>
#include <string>

namespace megler::app::settings {

/// Reads the files. Once, at start-up. `ownPackage`: the Android package of an app's own package, empty in Megler. A
/// LocalState\settings.ini of before (when they were kept there) is copied to its place in the shared folder the first time.
void load(const std::wstring& localStateDirectory, const std::wstring& sharedFolder, const std::string& ownPackage);

/// What this process goes by: its app's own, else Megler's, else `fallback`.
std::string get(const std::string& key, const std::string& fallback);
int getInt(const std::string& key, int fallback);
/// Sets and writes this process's own: Megler's in Megler, its app's in an app's own package.
void set(const std::string& key, const std::string& value);

/// Megler's, as its file had it when this process started (or Megler's Settings last changed it here); nothing when it has
/// none.
std::optional<std::string> megler(const std::string& key);
/// Megler's, as its file has it now: another package may have written it since (an answer given in an app's own package that
/// counts for every app, as gmsLocation's).
std::optional<std::string> meglerNow(const std::string& key);
void setMegler(const std::string& key, const std::string& value);
/// The app `package`'s own, as its file has it; nothing when it goes by Megler's.
std::optional<std::string> app(const std::string& package, const std::string& key);
/// Sets the app's own, or, with nothing, has it go by Megler's again.
void setApp(const std::string& package, const std::string& key, const std::optional<std::string>& value);
/// Takes out every key of the app's own that begins with `prefix`, in one write: its permission answers, when its data is
/// cleared (player/PermissionHost.h). How many went.
int eraseApp(const std::string& package, const std::string& prefix);

/// The longer side of the surface an app draws to, in pixels: 960, 1280,
/// 1600, or 0 for the panel's own size. A phone's 2560x1440 is four times the
/// pixels of 1280x720 for a GPU that was sized for games of its day.
constexpr const char* renderCap = "megler.renderCap";
constexpr int renderCapDefault = 1280;

/// Where an app is told the phone is (player/LocationHost.h): "phone", where
/// Windows finds it, or "set", the place in locationPlace instead -- for
/// testing an app somewhere else than where the phone is.
constexpr const char* locationSource = "megler.location";
/// The place set by hand: "latitude,longitude" in degrees, as 55.751244,37.618423.
constexpr const char* locationPlace = "megler.location.place";
constexpr const char* locationPlaceDefault = "55.751244,37.618423";

/// The language and region apps are told (player/PhoneState.h), a BCP 47 tag
/// as ru-RU or en-US; empty: the phone's, from Windows' settings.
constexpr const char* localeTag = "megler.locale";

/// The language of Megler's own screens (shell/Text.h, docs/I18N.md): a tag of one Megler's texts are in (en, ru, de, es,
/// pt-BR, fr, vi, zh-CN); empty or "system": the first of Windows' preferred languages Megler has, else English. Read once a
/// process, so a change counts from the next start. Not the language apps are told (localeTag).
constexpr const char* uiLanguage = "megler.language";

/// Graphics: which OpenGL ES an app draws with (shell/Graphics.h) -- "angle", ANGLE, OpenGL ES over Direct3D 11; "mesa",
/// Mesa's freedreno, OpenGL ES on the phone's Adreno itself, experimental, which an app's own package carries only while the
/// app goes by it (its package is made again when that changes). Empty: the package's default, ANGLE. Shown only where
/// Megler's package carries Mesa (Windows 10 Mobile's).
constexpr const char* gles = "megler.gles";

/// Whether apps are told the phone is dark (Configuration.uiMode's night, player/PhoneState.h): "light", "dark", or
/// empty: as Windows' theme is.
constexpr const char* appTheme = "megler.appTheme";

/// Which Google Play services an app starts with (shell/AppPackage.h, serviceApk): "google", Google's own, or "microg",
/// microG's, which takes far less memory and has fewer of Google's APIs. Empty: Google's own.
constexpr const char* googleServices = "megler.googleServices";

/// Megler's question at its first start (ui/GooglePlay.h): "yes", Google Play wanted -- Megler installs its Google Play
/// services and Google Play Store, apps running with microG until then; "no", apps run with microG; empty: not asked.
constexpr const char* googlePlay = "megler.googlePlay";

/// Whether Megler has installed the Android Settings its package brings (ui/AndroidSettings.h): "installed" once it has, after
/// which it is not installed again by itself (the user may have removed it); empty before.
constexpr const char* androidSettings = "megler.androidSettings";


/// The package volume Megler's apps' packages are kept on, one for them all (shell/AppPackage.h, appsStorage): its volume's
/// name, "\\?\Volume{...}", as the user chose it before the first install where there is more than one -- a phone with a
/// memory card, a PC with more than one drive for apps -- or in Megler's Settings since; empty: none chosen, Megler's own
/// volume, and the question where there is more than one.
constexpr const char* appsVolume = "megler.appsVolume";

/// Whether Google Play services' own features may use the phone's location in every app's process (player/PermissionHost.h,
/// gmsLocation): "granted", "denied"; empty: not asked yet. Megler's alone, one answer for every app; asked in whichever
/// package Google Play services first want it, and changed in Megler's Settings and in any app's App Permissions.
constexpr const char* gmsLocation = "megler.gmsLocation";

/// The last answer an app was given or set in its App Permissions for Google Location Accuracy (player/PermissionHost.h,
/// locationAccuracyElsewhere): "granted", "denied"; empty: none yet. Google's setting is one for every app (megler.
/// LocationAccuracy writes it where every app's Google Play services read it), so an app never asked itself goes by it.
constexpr const char* locationAccuracy = "megler.locationAccuracy";

/// A separate app (ui/SharedFolders.h): the names of Megler's folders the user said "Not Now" to, "a|b".
constexpr const char* foldersNotNow = "megler.folders.notNow";

/// Whether Megler asks GitHub for a newer Megler when it starts (ui/Ota.h): "off", only when asked (Settings' Check Now);
/// anything else, at start, at most once in six hours.
constexpr const char* otaAtStart = "megler.ota";

/// Which apps Megler updates by itself at the first start of a new Megler (shell/AfterUpdate.h): "all", Update All; "listed",
/// only those the testers' list Pictures\Megler\diag\update-after.txt names, the rest waiting for Update All. Empty: "listed"
/// where the list is there, else "all".
constexpr const char* afterUpdate = "megler.afterUpdate";

/// What a Java app does while it is minimized, not closed, and unheard (player/AudioHost.h): "run", it keeps its sound
/// output, which to Windows is an app playing, and so runs on there -- its messages arrive, its downloads go on, and the
/// battery is used until the app is closed; "rest", the output is let go of once the app has been unheard for ten
/// seconds, and Windows suspends the app until it is opened again. Empty: "run". An app that is heard, music playing,
/// goes on with either, and an app that has ended runs on with neither.
constexpr const char* background = "megler.background";

/// After how many minutes without a touch Megler's own screens give way to its screen saver while Megler keeps the display
/// on (ui/ScreenSaver.h): "1", "2", "5", "10", or "off". Empty: 2 (shell/ScreenSaver.h, minutesOf). Megler's alone; an
/// app's own package goes by it too.
constexpr const char* screenSaver = "megler.screenSaver";

} // namespace megler::app::settings

namespace megler::app::settings::location {

/// The place set by hand, when one is to be used: true with its latitude and longitude.
bool setPlace(double& latitude, double& longitude);
/// "latitude,longitude" read back: false when it is not two numbers on Earth.
bool parsePlace(const std::string& text, double& latitude, double& longitude);

} // namespace megler::app::settings::location
