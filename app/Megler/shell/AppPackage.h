// The package of one Android app (docs/PER-APP-PACKAGES.md): made here from Megler's own files and the app's APK, signed
// (core/src/appx, megler.h), and installed by Windows's deployment engine or by the system's installer -- on an Xbox, through
// the console's own Device Portal (docs/XBOX.md); and, inside such a package, what it is.
//
// Such a package is Megler with a file MeglerApp.ini in its install folder, which says the app (its Android package and
// label), where its APK is (with the library's report and icon of it beside), and where Android's libcore and framework
// are: a folder of the publisher cache folder "shared", copied there by Megler the first time it makes a package with that
// build. The APK is in the shared folder too since 0.1.0.645 (apks\<identity>\<token>, MeglerApp.ini's apk=shared:...),
// where Megler reads it as well; before, in the package (apk=app: app\app.apk). Started, it goes straight to the app, and
// keeps its shared storage (/sdcard and the apps' own parts of it) in that folder too, where every such package finds it;
// the app's private files stay in its own LocalState.
#pragma once

#include "shell/Placement.h"
#include "shell/SharedApks.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace megler::app {
struct ApkEntry;
class PickedFile;
}

namespace megler::app::appPackage {

/// What MeglerApp.ini says; an empty package when this is Megler itself.
struct SingleApp {
    std::string package;
    std::string label;
    std::wstring apkFolder;    // the folder with app.apk and its report (in the shared folder; in the install folder before 645)
    std::wstring arm64Root;    // shared Android files for translated Java apps
    std::wstring androidRoot;  // Android's libcore and framework, in the shared folder
    std::wstring megler;       // the package family name of the Megler that made it; empty in a package made before Megler wrote it
    std::string gles;          // what its Graphics were when it was made (shell/Graphics.h): "mesa", Mesa's DLLs in it; "angle",
                               // left out; empty: made by a Megler without Mesa (or before it was written)
};
const SingleApp& single();
inline bool isSingleApp() { return !single().package.empty(); }

/// Whether an app's Graphics can be Mesa's freedreno here (shell/Graphics.h), and the setting is shown: Megler's own package
/// carries Mesa (Windows 10 Mobile's ARM and ARM64 packages) and runs on a phone (the ARM64 package on a PC: not); an app's
/// own package was made by a Megler that does (MeglerApp.ini's gles=).
bool mesaChoosable();
/// The Graphics `package` goes by now: "mesa" or "angle" -- its own setting, else Megler's, else the package's default
/// (graphics::resolve); "angle" wherever Mesa cannot be chosen.
std::string glesFor(const std::string& package);
/// An app's own package: why its app cannot start from what Megler put in the shared folder for it -- Windows gave the package
/// no shared folder, or its APK or Android's files are not there (or cannot be read); not for where the package and Megler
/// are, the shared folder being one for a memory card and the phone's memory (shell/Placement.h) -- in words
/// for its screen, with what to do (placement::missingText, ui/StartScreen.cpp); the app is not opened then. Empty when
/// nothing is missing, and in Megler. Looked at at the first call, which says it in the log with each folder and its drive.
const std::string& singleAppProblem();
/// Megler itself (not an app's own package) with no shared folder from Windows: what it says once at its start and above
/// the Library (placement::meglerOnCardText), and where it should be then; empty with a shared folder, wherever Megler is
/// (on a memory card too: since 0.1.0.699 that alone is nothing to say). Looked at at the first call, which says in the
/// log where Megler is.
const std::string& meglerOnCard();

/// The scheme of the links by which a package of Megler's asks another (megler:install, megler:run...): the protocol this
/// package declares, which an app's own package has from the Megler that made it -- "megler" for the release's Megler,
/// another for a test identity's (meglertest) -- read from its manifest once.
const std::wstring& linkScheme();
/// The package family name of Megler's own package: this one's in Megler, the one that made it in an app's own package (its
/// MeglerApp.ini; the release's name, Megler_<publisher id>, for a package made before that was written there).
std::wstring meglerFamilyName();
/// The id the library gives the packaged APK.
inline const char* singleAppId() { return "app.apk"; }

/// The publisher cache folder "shared", which every package of Megler's publisher has; empty when Windows gives none.
std::wstring sharedFolder();
/// Whether the shared folder still has a whole copy of the APK an app's package was made from (apks\<identity>), which an
/// update can make the package again from when the library's APK has gone.
bool hasKeptCopy(const std::string& androidPackage);
/// What a package that declares `capabilities` (megler_appx_capabilities' MEGLER_APPX_CAP_*; -1, all of Megler's) is let
/// have, in words: "the network, the pictures library, the camera".
std::string describeCapabilities(int capabilities);
/// Remember an installed microG APK for clients of the same publisher; no service APK is bundled into each client.
bool registerServiceApk(const ApkEntry& entry, const std::string& installedFullName, bool replace = false);
void unregisterServiceApk(const std::string& installedFullName);
/// The copies of Google Play services' APK in <shared>\services that are not the registered one, removed: one was made for
/// each install of its package (every Update All), some 266 MB each, and none ever went. A copy a running app still has
/// open, which Windows does not let go, stays until the next time. Slow: off the UI thread.
void removeUnusedServiceCopies();
/// The APKs apps' own packages handed over for Megler to install (<shared>\incoming) that are over an hour old: what was
/// left there before Megler removed each once its request was answered (ui/AppShell.cpp); and a package's copy left in
/// <shared>\install-copy (installWithPackageManager). Slow: off the UI thread.
void removeOldHandedApks();
/// What the shared folder holds, said in the log once a run: each of its folders' size (an app's own storage the largest).
/// The Device Portal cannot look there. Slow: off the UI thread.
void logSharedSpace();
/// Google Play services' APK an app starts with: microG's when `microg` and it is registered, else Google's own, else
/// microG's; nothing when neither is. Each kind is registered apart (registerServiceApk), the last installed of each.
std::wstring serviceApk(bool microg = false);
/// The folder of the splits of that APK (serviceApk's), which registerServiceApk copies beside it: Google's own from Play
/// Store is a base and splits of the phone's density and languages. Empty when it has none.
std::wstring serviceSplits(const std::wstring& apk);
/// Whether a microG's Google Play services is registered.
bool hasMicroG();
/// microG's GmsCore.apk: the one registered by microG's own package, else the one published in the shared folder; empty when none.
std::wstring microgApk();
/// Whether Google's own Google Play services is installed as an app of its own (registered for the apps to start with).
bool hasGoogleServices();
/// Whether `package` is a name Google Play services go by: com.google.android.gms, or another ending in .android.gms, as
/// ReVanced's MicroG RE is app.revanced.android.gms (core's mg_apk_gms_name).
bool gmsName(const std::string& package);
/// Whether the library's app is Google Play services an app may host: Google's own or microG's, or a microG of another name
/// (ApkReport::microg with gmsName): registerServiceApk registers it.
bool serviceEntry(const ApkEntry& entry);
/*
 * A microG of another name than Google Play services' -- ReVanced's MicroG RE, app.revanced.android.gms -- that an app asks
 * for, installed as an app and registered (registerServiceApk: <shared>\services\variant-<package>.txt): the one whose name's
 * head ("app.revanced.", in place of "com.google.") begins one of `permissions`, the app's manifest's (YouTube ReVanced
 * Extended's app.revanced.android.gms.permission.AD_ID). An app ReVanced patched binds to it by that name and no other, and
 * the core hosts it under that name (megler_run_config.gms_package). Empty for none; `apk` gets its registered APK.
 */
std::string gmsVariantFor(const std::vector<std::string>& permissions, std::wstring& apk);
std::wstring gsfApk();

/// An app's own package, before its app starts: the app's private files that Megler handed over when it made the package
/// (the shared folder's handover\<package>, see make) copied into its LocalState in place of its own, which are kept
/// aside (data.before-megler). Nothing when there is no handover. Off the UI thread.
void takeHandover();

struct Made {
    std::wstring appx;         // the package, in LocalState\packages (its record beside it: shell/SharedApks.h, recordWaiting)
    std::wstring certificate;  // the certificate it is signed with (the phone has to trust it), beside it
    std::string identity;      // its identity name
    std::string fullName;      // its full name once installed: the name of its install folder
    std::wstring apkFolder;    // the folder of the shared folder its app's APK is in, relative to it: apks\<identity>\<token>
    std::string version;       // the package's own version, "0.1.682.0" (appPackageVersion)
    std::string error;         // set when it was not made
    bool mesa = false;         // Mesa's freedreno is in it: its app went by it when it was made (shell/Graphics.h)
};
/// Makes the package of `entry` (`picked`: the APK picked where it is, which entry's path names for the core). Its APK, splits,
/// report and icon are put in the shared folder, where the package's app reads them: a folder of their own the first time,
/// which the app's next packages take as it is; the package's full name is written down in it before the package exists,
/// and the folder beside the package made (shell/SharedApks.h). Slow (copies Android's files once per build and the APK
/// once): off the UI thread. The first package made of an app takes the app's data in Megler along: its part of Android's
/// storage to the shared one, its private files to the shared folder's handover\<package>, for takeHandover. `progress` is
/// told each step. `installedVersion` is the package version of the app's package installed now, if any: a package made
/// again by the same Megler (the app updated in it, through Aurora Store or Google Play) gets the next version of that
/// build (appPackageVersion), as Windows refuses a package of an installed package's version with other contents. Mesa's
/// freedreno goes in only where the app goes by it now (glesFor), which is written down for the Library (shell/Graphics.h).
Made make(const ApkEntry& entry, const std::function<void(const std::string&)>& progress, const PickedFile* picked = nullptr,
          const std::string& installedVersion = {});
/// The version of an app's own package this Megler makes: "<major>.<minor>.<its build>.<n>", n one more than that of
/// `installedVersion` when this build made that one, else 0. Megler's own version is "<major>.<minor>.0.<build>": the build
/// goes up a place, so that each build's packages stay newer than every package an earlier build made, and a build may make
/// an app's package again. (Until 0.1.0.681 an app's package had Megler's version: an app updated in Megler -- Aurora
/// Store's update of Max, 0.1.0.681 -- made a package of the same version with other contents, which Windows refused,
/// 0x80073CFB "the provided package has the same identity as an already-installed package but the contents are different".)
std::string appPackageVersion(const std::string& installedVersion);

/// What an install or an uninstall did: whether it was done, and what Windows (on an Xbox, the console's Device Portal) said,
/// or why it was not done.
struct InstallResult {
    bool ok = false;
    std::string said;
    /// Windows refused every try for access (E_ACCESSDENIED, 0x80070005), the call itself or its result: Megler has not got
    /// the restricted capability packageManagement, which Windows 10 Mobile grants a sideloaded app only with the capability
    /// part of the phone's interop unlock. What is said then is accessDeniedText, not Windows's "Access is denied.".
    bool accessDenied = false;
    /// What else is to be said of an install that was done: that the package could not be moved to where Megler's apps are
    /// kept (appsStorage), with what Windows said. Empty as a rule.
    std::string note;
    /// Megler's own update not begun: the battery is low and the phone not charging (ownUpdateWaitsForPower). Nothing was
    /// asked of Windows, and no try is written down: it is made when Megler next starts with power enough.
    bool waitsForPower = false;
};

/// What Megler says where Windows refused it for access (InstallResult::accessDenied): that Windows does not let Megler
/// install apps, and on a phone that its interop unlock is not complete and how to complete it (Interop Tools); then
/// `meanwhile`, what the user can do until then: "Open the Package (below): Windows's own installer installs it." Desktop
/// Windows rarely refuses it: there, that Windows refused Megler the packageManagement capability.
std::string accessDeniedText(const std::string& meanwhile);

/// Installs `made` by Windows's deployment engine (installWithPackageManager, on the volume Megler's apps are kept on:
/// appsStorage); on an Xbox, through the console's own Device Portal (shell/DevicePortal.h), the way an app installs
/// packages there (DesktopMode_uwp's). Off the UI thread.
InstallResult install(const Made& made, const std::function<void(const std::string&)>& progress);
/// A package installed by Windows's deployment engine itself (PackageManager.AddPackageAsync, the restricted capability
/// packageManagement), which reads it where it lies: nothing of it goes through Megler's memory. Installed as the Store
/// installs an app, and as a developer's package (of which a phone takes only so many) only where that is refused. An update
/// of Megler's own package closes Megler. Not installed, with what Windows said, when every option was refused; written down
/// then as the last refusal (LocalState\install-refusal.txt, which Save All Logs takes along). Off the UI thread.
///
/// Where it goes: Megler's own package (`identity` empty) to the package volume Megler is installed on. An app's own
/// (`identity`, its identity name) to the one volume Megler's apps are kept on (appsStorage: the one the user chose, else
/// Megler's own); one that is installed on another volume is updated where it is, as Windows updates a package, and moved
/// there after (InstallResult::note says when Windows did not move it). Windows is told no volume, and puts the package
/// where it puts new apps, where it lists Megler none -- and where the package goes in by the system's installer
/// (Windows.Phone.Management.Deployment's, the way where Windows refuses Megler the deployment engine), which takes none.
InstallResult installWithPackageManager(const std::wstring& path, const std::function<void(const std::string&)>& progress,
                                        const std::string& identity = {});
/// Under the flag diag-deploy (LocalState\flags): whether Windows's deployment engine takes Megler's calls now, asked four
/// ways on a thread of its own and said in the log as "deploy probe (<when>): ..." -- the engine's answer to a package that
/// is not there (0x80070002 or the like where it takes the call, 0x80070005 where it refuses Megler), through C++/WinRT's
/// PackageManager, one made from a fresh activation factory, one made on a new thread, and FindPackagesForUser. From the
/// start and from each resume: installs were refused for access after Megler had been suspended and resumed.
void probeDeployment(const char* when);
/// Whether `said` (an install's refusal) is Windows not trusting the certificate the package is signed with
/// (CERT_E_UNTRUSTEDROOT, CERT_E_CHAINING, TRUST_E_NOSIGNATURE's kin): the certificate is to be installed for the machine.
bool untrustedCertificate(const std::string& said);

/// An app's own package installed on the phone.
struct InstalledApp {
    std::string identity;        // its identity name, "MeglerApp...." (megler_appx_app_identity)
    std::string version;         // the version of the Megler that made it: "0.1.0.358" (madeByVersion of packageVersion)
    std::string fullName;        // its full name, which it is uninstalled by
    std::string packageVersion;  // the package's own version: "0.1.682.1" since 0.1.0.682 (appPackageVersion), else as version
    int volume = -1;             // of AppsStorage::volumes, the one it is installed on (appsStorage fills it); -1: not known
};
/// The apps' own packages of Megler's publisher installed on the phone; false, with why, when they could not be listed.
/// Windows's package manager lists them (the restricted capability packageQuery, which a phone grants only with its
/// interop unlock's capability part), and where it refuses Megler, as the Store's and a company hub's apps list theirs:
/// Windows.Phone.Management.Deployment's InstallationManager (FindPackagesForCurrentPublisher: no capability); on an Xbox,
/// the console's Device Portal. `reachable` is told as soon as the lister has answered at all, before a list that takes its time.
/// Off the UI thread.
bool installedApps(std::vector<InstalledApp>& out, std::string& error, const std::function<void()>& reachable = {});
/// What lists, installs and uninstalls the apps' packages here, for a sentence: "Windows's package manager", on an Xbox
/// "the Xbox's Device Portal".
std::string packageLister();
/// The version of the Megler that made a package of version `packageVersion`. An app's own package made by Megler 0.1.0.682
/// or later is "<major>.<minor>.<Megler's build>.<n>", the n-th package of the app that build made (appPackageVersion), and
/// was made by "<major>.<minor>.0.<Megler's build>"; Megler's own package, and an app's made before 682, are the version as
/// it is.
std::string madeByVersion(const std::string& packageVersion);
/// Uninstalls one by Windows's package manager (packageManagement; on an Xbox, through its Device Portal): the package goes,
/// with the app's own LocalState; what it has in the shared folder stays. Off the UI thread.
InstallResult uninstall(const InstalledApp& app);

/// A package volume Megler's apps can be kept on: a phone's memory, its memory card; a PC's drive.
struct AppsVolume {
    placement::Volume place;
    std::string title;        // "The phone's memory", "The memory card (D:)", "Drive D:" (placement::volumeTitle)
    uint64_t freeBytes = 0;   // free and whole, 0 where Windows does not say
    uint64_t totalBytes = 0;
    bool megler = false;      // Megler itself is installed on it
    bool kept = false;        // Megler's apps are kept on it: new packages are installed there, the others moved there
};
/// Where Megler's apps' packages are kept: one package volume for them all -- Google Play services and Play Store too --
/// and none of an app's own. Where Windows has more than one (a phone with a memory card), the user is asked before the
/// first install (ui/SeparateApps.cpp) and may choose another in Megler's Settings since, which moves the apps there. What
/// is kept there is an app's package and its private files (its LocalState, which Windows moves along); the apps' APKs,
/// Android's files and the apps' shared storage are in Megler's shared folder, which Windows keeps in the user's own
/// folder -- a phone's memory -- wherever the packages are.
struct AppsStorage {
    std::vector<AppsVolume> volumes;  // none on an Xbox, in an app's own package, and where Windows lists Megler none
    bool ask = false;                 // more than one to choose of, and none chosen (or the one chosen is gone): ask
    bool chosen = false;              // the one kept is the user's choice (else Megler's own volume)
    std::string why;                  // why there are none, where Windows said
};
/// The package volumes and where the apps are kept, and each of `apps` (installedApps' list) told the volume it is on
/// (InstalledApp::volume). Slow (Windows's package manager lists each volume's packages): off the UI thread.
AppsStorage appsStorage(std::vector<InstalledApp>& apps);
/// The apps are kept on the volume named `volumeName` (AppsVolume::place.name) from now on: remembered in Megler's
/// settings (settings::appsVolume). The packages installed elsewhere are moved one by one (moveToKeptVolume).
void keepAppsOn(const std::string& volumeName);
/// Moves an app's own package, with its private files, to the volume the apps are kept on (PackageManager's
/// MovePackageToVolumeAsync, which closes the app); done at once when it is there already. Off the UI thread.
InstallResult moveToKeptVolume(const InstalledApp& app, const std::function<void(const std::string&)>& progress);

#if defined(MEGLER_XBOX)
/// Whether the Xbox's Device Portal asked, the last time, for a user name and password Megler has not got, or refused those
/// it was given (which are forgotten then): the Library asks for them (ui/SeparateApps.cpp).
bool portalWantsSignIn();
/// The way to the Xbox's Device Portal, in sentences for the user where it could not be reached: the portal turned on in Dev
/// Home, and Megler let reach the console's own address (CheckNetIsolation's loopback exemption, from an SSH session, after
/// every start of the console).
std::string portalHelp();
#endif

/// This Megler's version, "0.1.0.358" (in an app's own package, that of the Megler that made it: madeByVersion).
std::string meglerVersion();
/// Whether version `a` ("0.1.0.354") is older than `b` ("0.1.0.358").
bool olderVersion(const std::string& a, const std::string& b);
/// The part of a package's name that says which Windows and processor it is for, as this Megler needs: "ARM" on a phone,
/// "ARM64", "x64" or "x86" on desktop Windows, "Xbox_x64" on an Xbox, "RT_ARM" on desktop Windows on 32-bit ARM; empty
/// where there is none for it. Its releases' packages on GitHub are named by it (ui/Ota.h), and so are those taken from
/// Pictures\Megler (installCopiedUpdate).
std::string ownPackageSuffix();

/// A newer package of Megler's own at `appx`, its certificate at `certificate`, installed by Windows's deployment engine,
/// which reads it where it lies and closes this Megler (on an Xbox, through the console's Device Portal, which closes it
/// likewise). The try and its result are written down (LocalState\update-tried-<version>), the screen kept on meanwhile
/// (selfUpdating), and `from` says in the log where the package came from. Off the UI thread: the Pictures folder's update
/// and GitHub's (ui/Ota.h).
InstallResult installOwnUpdate(const std::wstring& appx, const std::wstring& certificate, const std::string& version, const std::string& from);
/// Why Megler's own update to `version` is not to be installed now (ownUpdate::powerWaitText): the battery under
/// ownUpdate::minimumChargePercent and the phone not charging, or the flag test-low-battery. Empty when it may be.
std::string ownUpdateWaitsForPower(const std::string& version);
/// Whether Megler's own update to `version` waits in Pictures\Megler for power this run (installCopiedUpdate found the battery
/// low, or GitHub's download was kept there for it): GitHub's package of it is not downloaded again by itself (ui/Ota.cpp).
bool updateWaitsForPower(const std::string& version);

/// Megler's own update put into Pictures\Megler -- copied to the phone over USB (MTP), or downloaded with the browser and
/// moved there (ui/Ota.h) --: the newest Megler_<version>_<ownPackageSuffix>.appx there (in the folder Megler of any of the
/// Pictures library's folders: a phone's own and its memory card's), when it is newer than this Megler, installed by
/// Windows's deployment engine (installOwnUpdate), which closes this Megler to replace it. Megler.cer beside it is needed on
/// an Xbox alone, whose Device Portal is sent it. A file that does not end as a whole package does -- still being copied, or
/// cut short -- is not tried, and the Library says so (selfUpdateFailure). Tried once for each file
/// (LocalState\update-tried-<version>): a file put there again is tried anew. Megler's own package only, not an app's. Off
/// the UI thread: started on a thread of its own; one look at a time, and none while an update is being installed -- false
/// then, and in an app's own package: no look was begun.
bool installCopiedUpdate();
/// Megler's own package of `version` in Pictures\Megler, as installCopiedUpdate would find it: its name, the folder it is
/// in, its size, when it was changed last (0 not known), and whether it ends as a whole package does. Of several files of
/// that version (a browser's second download, "Megler_0.1.0.700_ARM (1).appx") a whole one, then the one changed last.
/// Nothing where none is there. Off the UI thread.
struct CopiedUpdate {
    std::string name;
    std::wstring folder;
    uint64_t size = 0, changed = 0;
    bool whole = false;
};
std::optional<CopiedUpdate> copiedUpdate(const std::string& version);
/// Where Megler's own updates are put: the folder Megler in Pictures, made where there is none yet (in the folder the
/// Pictures library saves to: a phone's own, or its memory card's). Empty where it could not be made. Off the UI thread.
std::wstring copiedUpdateFolder();
/// Megler's own packages of `version` removed from Pictures\Megler, once that Megler is installed (some 370 MB a phone has
/// better use for): how many. Megler.cer stays. Off the UI thread.
int removeCopiedUpdates(const std::string& version);
/// Whether installCopiedUpdate is installing the newer Megler now (the screen is kept on meanwhile: ui/AppShell).
bool selfUpdating();
/// The version installCopiedUpdate is installing ("0.1.0.610"), empty when it is not: the Library says so.
std::string selfUpdateVersion();
/// Why the newer Megler in Pictures\Megler was not installed, as the Library says it: that the file is not whole, that it
/// is damaged and is to be put there again, that Windows does not let Megler install it (ownUpdateRefusedText), or
/// Windows's reason. Empty when nothing failed.
std::string selfUpdateFailure();
/// What is said of Megler's own update `file` (Megler_<version>_ARM.appx) that Windows refused for access: accessDeniedText,
/// with the file to open meanwhile from Pictures\Megler in the file manager, which hands it to Windows's own installer
/// (where `inPictures`; else to download it from GitHub's releases).
std::string ownUpdateRefusedText(const std::string& version, const std::string& file, bool inPictures);
/// Megler's own update downloaded from GitHub (ui/Ota.cpp) that Windows refused for access: moved, with its certificate, from
/// LocalState\update to Pictures\Megler, where the file manager opens it and where Megler tries it again at each start
/// (installCopiedUpdate) -- by itself, once the phone's interop unlock is complete; and what the Library says
/// (selfUpdateFailure) set to that. Whether it is there now. Off the UI thread. `why`, where it is not empty, is what the
/// Library says instead: the update that waits for power is kept so too (InstallResult::waitsForPower).
bool keepRefusedUpdate(const std::wstring& appx, const std::wstring& certificate, const std::string& version, const std::string& why = {});
/// Whether Megler's last try of its update to `version` was refused for access (LocalState\update-tried-<version>): GitHub's
/// package of it is not offered again by itself (ui/Ota.cpp), for it waits in Pictures\Megler.
bool updateRefusedForAccess(const std::string& version);
/// Megler: the Android files of older builds in the shared folder (<shared>\android\<version>, on desktop Windows
/// <version>-<ABI>, some 170 MB each) that no
/// package in `installed` (installedApps' whole list) is of any more -- after Update All, every older build's. Slow:
/// off the UI thread.
void removeUnusedAndroidRoots(const std::vector<InstalledApp>& installed);

/// An installed app's own package's APK, app\app.apk in its install folder, beside Megler's (the folder of the packages
/// installed on the phone's storage), and whether Megler can read it there. When it can, Megler keeps no copy of the APK: an
/// update is made from the installed one (Library, ui/SeparateApps.cpp).
std::wstring installedApk(const std::string& fullName);
bool canRead(const std::wstring& apk);
/// An app's split APKs (the folder `apk`.splits), by their files' names, as the report beside `apk` (`apk`.json) names them;
/// none for an app in one APK. A package installed as the Store installs an app (installWithPackageManager) lets another
/// package open some files of its app by their paths, but shows it none of its folders: their attributes and lists are
/// refused (a Lumia 650, 640: TikTok Lite's splits were not seen, though its own package started with them).
std::vector<std::wstring> reportedSplits(const std::wstring& apk);

/// Whether `path` is in the shared folder's apks, where apps' APKs are kept for their packages (make).
bool inSharedApks(const std::wstring& path);
/// After `made` was installed by Megler: its folder of the shared folder (Made::apkFolder) written down as its package's
/// (apks\<identity>\installed.txt), which settleSharedApks keeps while the package is installed.
void sharedApkInstalled(const Made& made);
/// The folders of apps' APKs in the shared folder set right with what is installed (`installed`: installedApps' whole list),
/// as shell/SharedApks.h decides: the folder an installed package was made with is kept however it was installed (by Megler,
/// Windows's own installer, a file manager), and installed.txt written for it; so is the folder of the package made that
/// waits for Windows's installer (LocalState\packages), each the library reads (`read`, full paths), each begun within the
/// hour, and, for a package made before Megler wrote down which folder it reads (up to 0.1.0.675), each it may read. The rest
/// is removed: a later APK's package installed, the app uninstalled, a package never installed. Each decision is said in the
/// log once a run. Returns the installed packages whose folder is known for sure, for the library to read their APKs there
/// (ui/SeparateApps.cpp). Nothing in an app's own package. Off the UI thread, while no package is being made.
std::vector<sharedApks::Known> settleSharedApks(const std::vector<InstalledApp>& installed, const std::vector<std::wstring>& read);

/// Megler's own storage (/sdcard, and each app's part of it) is the shared folder's, as the apps' own packages' is: true
/// once shareMeglersStorage has copied Megler's of before there (LocalState\storage-in-shared.txt). From the start after.
bool meglersStorageShared();
/// Megler, once: its storage of before (LocalState\sdcard, LocalState\apps\<package>\sdcard) copied to the shared folder, a
/// file already there as large left, and an app's part left out where its own package has had it handed over (that app's
/// is the one in the shared folder). What it copied stays in LocalState. Slow: off the UI thread.
void shareMeglersStorage();

/// Hands a file to Windows to open as it opens one in the file manager: a package to its installer, a certificate to its
/// own. On the UI thread; `done` is told whether Windows took it. (Desktop Windows opens no certificate an app hands it:
/// Launcher refuses the file type, and Megler said "Windows didn't open it" -- see trustCommand.)
void openWithSystem(const std::wstring& path, std::function<void(bool)> done);

/// The certificate the apps' packages are signed with (LocalState\signing\MeglerApps.cer, made with the first package).
std::wstring signingCertificate();
/// What makes this machine trust it, which only an administrator may: PowerShell's Import-Certificate of it into the
/// machine's Trusted People. Desktop Windows refuses an app's packages until then (0x800b0109); a phone in Developer mode
/// installs them as developer packages without it, and the app's page opens the certificate for Windows to install.
std::string trustCommand();
/// Shows the certificate's folder in File Explorer, the certificate selected (opened there, it has Install Certificate).
/// On the UI thread; `done` is told whether Windows took it.
void showSigningCertificate(std::function<void(bool)> done);

}  // namespace megler::app::appPackage
