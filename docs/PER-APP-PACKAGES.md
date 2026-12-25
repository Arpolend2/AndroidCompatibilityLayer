# A package for each Android app

Megler runs one Android app in its one process, and a process here has 2 GB: the
app memory limit Windows sets on the phone tried (`MemoryManager.
AppMemoryUsageLimit`, 2048 MB on the HP Elite x3, 4 GB of memory), which is
also the 32-bit user address space. Two apps at once would share those 2 GB, and
one's crash would end both.

On Android each app is a process of its own. The way to have that here is a
package of its own for each Android app: Megler and the app's APK, with the app's
name and icon, its own process, memory limit and data, and its own entry in the
phone's task switcher. Windows 10 Mobile (15254) has no multi-instance apps
(desktop 1803 and later), and a packaged app cannot start processes of its own
with a window, so a package is the unit.

What such packages share is what Android apps share: external storage,
`/sdcard`, where a file manager such as Total Commander sees
`/sdcard/Android/data/<package>` of the others. A package's own folders are its
own; the folder they can share is the publisher cache folder
(`ApplicationData.GetPublisherCacheFolder`), the same for every package of one
publisher that declares it in its manifest:

    <Extensions>
      <Extension Category="windows.publisherCacheFolders">
        <PublisherCacheFolders>
          <Folder Name="shared" />
        </PublisherCacheFolders>
      </Extension>
    </Extensions>

## The probe

`app/PubCacheProbe`, built twice by `tools/build-pubcache-probe.sh` as
MeglerProbeA and MeglerProbeB (Megler's publisher, `CN=Computershik`) and run on the
phone by `tools/pubcache-probe.py`: A started, B started a quarter of a minute
later, which sends A to the background. On the HP Elite x3 (15254.603),
2026-10-20:

- The phone takes the manifest, and both packages get the same folder,
  `C:\Data\Users\DefApps\AppData\Local\Publishers\7p434m16tbgc6\shared` (the
  publisher id's folder).
- Win32 calls reach it, as Megler's file layer makes them: `CreateFile2`,
  `FindFirstFileExW`, `CreateDirectoryW`, `LockFileEx`.
- B reads what A wrote, lists it, and reads a file A made in
  `sdcard\Android\data\com.example.A`, a folder made level by level.
- Locks hold across the two processes while A lives: A's byte-range lock on
  `lock.dat` (as SQLite takes) leaves B error 33 (`ERROR_LOCK_VIOLATION`) for
  the lock and for reading those bytes, and A's `excl.dat`, opened with no
  sharing, leaves B error 32 (`ERROR_SHARING_VIOLATION`).
- Each process has a limit of 2048 MB, and both are alive at once (the portal's
  process list).
- A is suspended in the background: its heartbeat file, rewritten every half
  second, stood still at the same count over three seconds once B was in front.
  An app in the background holds its locks while it is suspended.
- A file a running app holds open (the probe's log, opened by the C runtime) is
  answered 404 by the portal; the probe script ends both apps before reading.
- The phone's own Device Portal, from an app (Winsock, five seconds to
  connect): port 443 connects on 127.0.0.1 and on the phone's Wi-Fi and USB
  addresses; port 80 connects on none of them (no answer, no refusal), though
  the PC reaches port 80 over Wi-Fi and USB. So an app on the phone reaches the
  portal by HTTPS only, the portal's certificate being one the phone made for
  itself. (One cellular address answered on neither port.)
- The portal has no install from a loose folder: `register` and `networkapp`
  under `/api/app/packagemanager/` answer 404, as an endpoint that does not
  exist. A package installed from the phone has to be a signed `.appx`.

## Making and signing a package on the phone

`core/src/appx/mg_appx.c` makes a package and signs it, with CNG (`bcrypt.dll`,
which a packaged app may use) for SHA-256 and RSA; on other hosts its calls
fail.

- The ZIP is laid out as makeappx lays one out (ZIP64, version 45 local headers
  with 24-byte data descriptors; `[Content_Types].xml` and the signature last,
  version 20, sizes in their local headers; an end record of all ones after
  the ZIP64 record and locator). Files are stored, not compressed: Megler without
  the Android root is some 9.5 MB, and a stored file's blocks need no sizes in
  the block map.
- `AppxBlockMap.xml`: each file's size, its local header's size and the SHA-256
  of each 64 KB block, in base 64. File names are kept to letters, digits,
  `.`, `-`, `_` and `/`, which need no percent-encoding as part names.
- The signature is Authenticode's for a package, as signtool makes it: a
  PKCS #7 SignedData (after the four bytes `PKCX`) over an
  SpcIndirectDataContent whose SpcSipInfo is the APPX subject interface
  package's (version 0x01010000 and its GUID) and whose digest is `APPX`
  followed by the tagged SHA-256 digests AXPC (every byte before the
  signature's local header), AXCD (the central directory without the
  signature's entry, then the ZIP64 end record, locator and end record
  written as if the signature were not there), AXCT (the content types) and
  AXBM (the block map). The signer's attributes are an empty SpcSpOpusInfo,
  the content type, the statement type (individual code signing) and the
  message digest, which is of the SpcIndirectDataContent's content without its
  own header. These were taken from osslsigncode's description of the format
  and checked against a package makeappx made and signtool signed: the five
  digests (that one has a code integrity catalog, AXCI) recomputed match.
- The key is an RSA key of 2048 bits made once and kept as CNG's full private
  blob; its certificate, self-signed and made with it, has the subject
  `CN=Computershik` (UTF8String), key usage digital signature, extended key
  usage code signing, basic constraints end entity and a subject key
  identifier, as signtool's certificates have, and is valid for twenty years.
  A package's publisher id is computed from the Publisher string, not the key,
  so packages signed with a key made on the phone are of the same publisher as
  Megler itself, and share its publisher cache folder. The phone has to trust the
  certificate. The phone's Device Portal installed it with the first package it was
  sent, which Megler did until 2026-11-07 where Windows's deployment engine refused
  a package; now, where Windows refuses one for its certificate (0x800b0109,
  `appPackage::untrustedCertificate`), the app's page says so and offers the
  certificate to Windows's own installer of certificates (**Open the
  Certificate**), and the user installs it once.
- No code integrity catalog (`AppxMetadata/CodeIntegrity.cat`) is made, and
  the phone does not want one: the probe packed and signed this way (MeglerProbeC,
  `tools/appx-phone-check.py` builds it) was installed on the HP Elite x3 by
  hand, through the Device Portal's page in the phone's own browser with its
  certificate, and started (2026-10-20).

On a PC, `tools/build-appx-tool.sh` builds `appx-tool` (the same code, x64),
which packs a folder; `tools/appx-verify.py` checks a package independently:
each file's blocks against the block map, the package digests against the
signed ones, the message digest, and the RSA signature with openssl. Both a
package of makeappx's and signtool's and one of `appx-tool`'s pass it;
`makeappx unpack /v` unpacks `appx-tool`'s, and `signtool verify /pa` stops at
the certificate's root not being trusted on the PC (as it should, and not at a
digest). On the phone such a package installs and runs (above).

## Installing: Windows's deployment engine

Since 0.1.0.614 an app's package, and since 0.1.0.612 Megler's own update from
`Pictures\Megler`, are installed by Windows's deployment engine
(`PackageManager.AddPackageAsync`, the restricted capability `packageManagement`,
`shell/AppPackage.cpp` installWithPackageManager), which reads the package where
it lies; ForceApplicationShutdown closes the app being updated -- Megler itself,
for its own update. Since 0.1.0.640 a package is installed as the Store installs
an app (ForceApplicationShutdown, else None), as WinArchive's developer, whose
way of installing it is, advised, and as a developer's package (Windows 10
Mobile's option 0x8000) only where that is refused: a phone takes only so many
developer's packages and refuses one more with 0x80073d11
(ERROR_DEV_SIDELOAD_LIMIT_EXCEEDED). A Megler 575 could not install Aurora Store
so, and a Lumia 650 had 20 developer's packages (the portal's PackageOrigin 5),
Megler's and its four apps' among them, installed so by 0.1.0.612 to 0.1.0.639.
The packages are listed by `PackageManager.FindPackagesForUser` (the restricted
capability `packageQuery`) and uninstalled by `RemovePackageAsync`. Megler's own
update goes onto the package volume Megler itself is installed on; an app's
package onto the one volume Megler's apps are kept on, which the user chooses
once where Windows has more than one -- the phone's memory or a memory card --
and not where Windows saves new apps (below, "A memory card").

A phone needs its full interop unlock for this, the capability part included:
`packageManagement` is a restricted capability, and Windows 10 Mobile grants it
to a sideloaded app only once Interop Tools' Unlock has **Interop/Cap Unlock** and
**New Capability Engine Unlock** turned on and the phone has been restarted. The
basic unlock alone grants `codeGeneration` (Android code runs, and Megler warns
where it does not) and lets the package manager list the packages, but every
install is refused at once: a user's phone with Megler 0.1.0.671 refused all four
tries with `0x80070005 Access is denied.`, which the app's page said as it was.
Since then a refusal for access at every try (`E_ACCESSDENIED`, thrown by the call
or in its result) is an outcome of its own (`InstallResult::accessDenied`), said
once a run in the log, and the shell says what happened and what to do instead of
Windows's words (`appPackage::accessDeniedText`): on the app's page, with Open the
Package and Open the Certificate as before (Windows's own installer installs the
package meanwhile); in the Library, once for all the apps, Update All's included;
for Google Play's installs at the first start, which then wait for Megler's next
start instead of being made and refused again every minute; for an uninstall; and
for Megler's own update, whose package is then left in (or, downloaded from
GitHub, moved to) `Pictures\Megler`, where the phone's file manager opens it and
Megler tries it again at each start, so that the start after the unlock installs
it. Desktop Windows grants a sideloaded package its restricted capabilities as a
rule; where it refuses this one, the shell says so, without Interop Tools. The
last refusal of any kind is kept in `LocalState\install-refusal.txt`, which Save
All Logs takes along and its summary says ([STATUS.md](STATUS.md), "Logs").

A package refused at every try for anything but access is tried each other way
once (since 0.1.0.712): with no volume named (Megler's own update too; until
then an app's package alone, since 0.1.0.699); from a copy in the shared
folder's `install-copy`, where the package lies on another drive than the shared
folder or which drive is not known, as the folders' handles say past a junction
(the volume's name, which a Lumia 650 does not say, its NT device, or its serial
number), onto the volume named and then with none. Not through
`InstallationManager`: on a Lumia 650 that installs everything otherwise, its
`AddPackageAsync` answered `0x800703F0` (ERROR_NO_TOKEN), as a company hub's
install would without its company's enrollment token, so the way tried where
Windows refuses Megler for access has not been seen to install either. A user's
Lumia 950 XL (15254.603, Megler 696)
had every package refused at once with `0x80073CF9` ("Install failed", nothing
more), Update All's and Megler 699's from GitHub alike; its Megler's LocalState,
where the packages are made and the update downloaded, was on the memory card,
the packages were to go to the phone's memory, and its apps had been installed by
673, which named no volume. Which of these Windows refused them for is not known.
The log says where the package lies, where the shared folder is (each drive's
volume and size) and Windows's default package volume, and the refusal what each
other way answered. On a phone that refuses nothing the flags
`test-install-skip-main` (the engine's tries left out as if refused, and the copy
made whatever drive the package is on), `test-install-skip-novolume` and
`test-install-skip-copy` let each way be tried in turn (tried on the Lumia 650
with 0.1.0.712: no volume named, then the copy).

The engine is the only way since 2026-11-07 (the owner's wish): Megler asks the
phone's Device Portal nothing, and needs neither the portal nor its
authentication turned off. Before, the portal (`https://127.0.0.1`, the phone's
own) was what Megler installed through up to 0.1.0.611, and then what it fell
back on where the engine refused a package or the package manager would not list
or uninstall them. It gave nothing
the engine does not: it installs only a developer's package, which the engine's
last tries are too; its upload went through Megler's memory, and a phone of 1 GB
lets an app have 390 MB, so that a Lumia 650's Megler 574 sending a Megler of
356 MB was ended by Windows with nothing said; its list of the packages took 11 s
on an HP Elite x3, more than a minute on a Lumia 650, and at times never came on
a Lumia 950 XL, where the package manager answers at once. Through the engine the
Lumia 650 updated Megler in under a minute and installed Google Play services'
package (277 MB) in 16 s, where the portal had taken almost 4 minutes. The one
thing the portal did besides was to install the certificate the apps' packages
are signed with along with the first of them (above, "Making and signing a
package"); it did so only where all four of the engine's tries had been refused,
for a developer's package needs no certificate the phone trusts on a phone in
Developer mode (as Microsoft says of WinAppDeployCmd, which installs one and
installs no certificate), and the Store's way does. Where Windows refuses a
package for its certificate now, the user installs the certificate once from
the app's page. A package Windows refuses stays made, for Windows's installer
(below).

An Xbox is the exception: there the Xbox's build (`tools/build-appx.sh x64
--xbox`) installs, lists and
uninstalls the apps' packages and its own update through the console's own
Device Portal, `https://localhost:11443`, as DesktopMode_uwp's installer does
([XBOX.md](XBOX.md)). Only that build has the portal's client
(`shell/DevicePortal.cpp`).

## Megler as the place the apps are managed from

Since 0.1.0.359 Megler does not run the library's apps itself (the player is left
for an auto run, `auto/AutoRun.cpp`, which pushes it on its own): an app is
installed as an app of the phone's own, and Megler is where that is done
(`ui/SeparateApps.cpp`, `ui/LibraryScreen.cpp`, `ui/AppDetailScreen.cpp`):

- which apps are installed, and by which Megler, is asked when the library or an
  app's page is shown and after every action: of Windows's package manager
  (`PackageManager.FindPackagesForUser`, the restricted capability `packageQuery`,
  which a phone grants only with its interop unlock's capability part), and where it
  refuses Megler, of `Windows.Phone.Management.Deployment.InstallationManager`
  (`FindPackagesForCurrentPublisher`, as the Store's and a company hub's apps list
  their own: no capability); the flag `no-package-manager` takes the second way alone,
  for installs and uninstalls too. A package of Megler's publisher whose
  name begins `MeglerApp.` is an app's. Its version says which Megler made it
  (`shell/PackageVersions.h`): Megler's own is `<major>.<minor>.0.<build>`, an
  app's package since 0.1.0.682 `<major>.<minor>.<Megler's build>.<n>`, the n-th
  package of the app that build made, so that an app updated in Megler (through
  Aurora Store or Google Play) gets its package made again by the same Megler as an
  update; until 0.1.0.681 it had Megler's version, and Windows refused such a
  package, 0x80073CFB (the same identity with other contents). Each
  row of the library says Installed, Installed and made by another Megler (to
  update), or Not installed; a list that cannot be had is said above the list;
- a package carries the Megler that made it, so an update of Megler updates none:
  above the list, **Update All** makes and installs again every app made by
  another Megler. Since 0.1.0.773 Megler starts it by itself at the first start
  of a new version that finds such apps (`ui/AfterUpdate.cpp`, decided by
  `shell/AfterUpdate.h`), once for that version -- `LocalState\update-all.txt`
  says it began, then that it is done -- and again at the next start when Megler
  was closed in the middle of it; it waits, the Library saying why, while the
  battery is under 20% and the phone not charging, and while an app runs in
  Megler itself;
- **which apps it updates by itself** (since 2026-12-14, the owner: "not all the
  dozens of packages, only the ones we test"): Megler's Settings, **After a
  Megler Update**, say **Update All Apps** (the above) or **Only the Listed
  Apps** (`megler.afterUpdate` = `all` / `listed`): only the outdated apps named
  in the testers' list `Pictures\Megler\diag\update-after.txt` -- one Android
  package per line, `#` comments, put there over USB by
  `tools/phone-update-list.ps1` before the new Megler's appx is copied -- and no
  other. Not chosen in Settings, Megler goes by Update All Apps, a release's
  way, unless the list is on the phone: a phone a tester put the list on goes by
  it. Only the Listed Apps with no list, or an empty one, updates nothing by
  itself. The list is read once at Megler's start (`shell/PicturesDiag.cpp`,
  `readUpdateList`; the log says `update after: the list ... names N apps`), and
  Settings show what it names. Every other outdated app stays outdated in the
  Library until **Update All** or its own **Update**, and runs meanwhile as it
  was: its package carries the whole Megler that made it (the core, the
  framework, the shell), no Megler checks another's version, and the APK folder
  of the shared folder it reads stays while it is installed ("Which APK folders
  stay" below);
- an app's page has the section **On This Phone**: its state, **Install** (or
  **Update**, **Install Again**), which makes the package and installs it
  by Windows's deployment engine in one go, **App Settings** (below), and
  **Uninstall** (`RemovePackageAsync`: the package goes with its LocalState; its
  part of the shared storage stays). When Windows does not install a package
  made, the page offers it to Windows's installer, and its certificate;
- the actions go one at a time on a worker thread, whichever page is shown.

**The APK, kept once** (since 0.1.0.360). An app container may not open a file
the user picked by its path, which is why Megler used to copy every APK into
`LocalState\apks` before anything else. Windows' broker hands out real handles
to such a file (`IStorageItemHandleAccess`), and the core now takes a file by
handle under a path of the shell's (`megler_file_by_handle`; `mg_file_open` asks
the shell for a new handle at each open, so that each has a position of its
own): the report, the icon, a bundle's unpacking and the package's making read
the picked file where it is (`shell/PickedFile.cpp`). **Install APK** in the
library picks an APK and installs it at once: read where it is, made into a
package, installed by Windows's deployment engine. A bundle (`.apks`, `.xapk`) is unpacked
from where it is into its base and splits in `LocalState\apks`, then installed
from them.

After an install, the package made (`LocalState\packages\<identity>.appx`) is
removed; it stays only when Windows did not install it, for Windows's
installer. Megler keeps no copy of the app's APK: the one in the shared folder,
which the installed package's app reads (above), is the library's entry from
then on (`Library::adopt`), its report and icon cached as before, and an update
of the app (Update All) is made from it. Packages made before 0.1.0.645 had the
APK in them, and Megler read it there (`app\app.apk` in the package's install
folder, beside Megler's own: the folder above `Package::Current().InstalledLocation`)
while Windows let it. A package installed as the Store installs an app
(0.1.0.640 on) does not: it lets Megler open some of its app's files by their
paths, but shows it none of its folders (`app\app.apk.splits` has no attributes
and no list for Megler, though the app's own package starts with its splits),
its own files (`AppxBlockMap.xml`) give error 5, and so did the APK of every
package first installed so (Google Maps, AIDA64, Avito, Apktool M, Apple Music
on a Lumia 650, 644) and of Google Play services' from its third update so;
Megler then kept a copy of each such APK beside the package's. Hence the shared
folder. A package of 640 to 644 that let Megler's copy of an app in several
APKs go, its splits unseen (TikTok Lite on a Lumia 650), has them copied back
at the library's load, named by the report packed with the app
(`app\app.apk.json`, `appPackage::reportedSplits`). Before Uninstall, the APK
and splits are copied back into `LocalState\apks` (`Library::restore`), so that
the library keeps the app. A picked APK that cannot run here, or that was not
installed, is copied into the library, so that its page and Install stay.

**Settings** (`shell/Settings.h`, `ui/SettingsScreen.cpp`). Render size,
language and region, and location are kept in the shared folder, where every
package reads them when it starts: Megler's in `<shared>\settings.ini`, which
every app goes by, and an app's own in `<shared>\apps\<package>\settings.ini`,
over them, a key not there being Megler's. Megler's Settings tab changes Megler's;
**App Settings** on an app's page, and **Settings** in the player's menu of the
app's own package, change the app's, with **As in Megler** at the top of each
choice. They apply at the app's next start. Each file is written beside and
moved into place, so that a package reading it meanwhile finds a whole one. The
`settings.ini` of before, in LocalState, is copied to its new place the first
time. An app's permission answers are kept in its own file too
(`megler.permission.<group>`), and Megler's file keeps the one answer for every
app of whether Google Play services' own features may use the location
(`megler.gmsLocation`), which the package that asked writes and every package
reads as the file has it then (`settings::meglerNow`).

**Graphics** (`megler.gles`, `shell/Graphics.h`), on Windows 10 Mobile alone,
where Megler's package carries Mesa's freedreno beside ANGLE: which OpenGL ES an
app draws with, ANGLE (Direct3D 11) or Mesa freedreno (experimental, Adreno GPUs);
docs/ARCHITECTURE.md, "Mesa's freedreno, chosen per app". Unlike the others it
changes what an app's package has to carry: Mesa's DLLs, some 20 MB, are in it
only while the app goes by Mesa (below, step 5). Changed for an app, or in
Megler's for the apps that go by Megler's, it makes the app "to update" in the
Library -- its Update, or Update All, makes its package again with Mesa's DLLs or
without -- and the setting says so where it is changed. An app set to Mesa whose
package was made without it draws with ANGLE meanwhile, its log saying why.

**Clear Data** and **Clear Cache** on an app's page ask the app's own package to
clear its data or its cache at its next start, before anything of it is open: a
file named after the package in `<shared>\clear-data` or `<shared>\clear-cache`
(`megler_ask_clear_data`, `megler_ask_clear_cache`; also in Megler's storage
while that is not the shared folder), which the core carries out
(`mg_run_clear_data_if_asked`, `mg_run_clear_cache_if_asked`). The data is the
app's private folder and its Android/data, its permission answers forgotten
with it; the cache is what is in its cache and code_cache folders and in its
Android/data/<package>/cache, nothing else, its permissions kept. Android's app
info screen in the app offers both too (Clear storage, Clear cache).

**Megler's own storage** (`shareMeglersStorage` in `shell/AppPackage.cpp`). Megler's
`/sdcard` is the shared folder's too: once, in the background, Megler copies its
storage of before there (`LocalState\sdcard`, and each app's part
`LocalState\apps\<package>\sdcard` but those an app's own package has had
handed over), a file already there as large left, and writes
`LocalState\storage-in-shared.txt`; from its next start it gives the core the
shared folder as its storage, as an app's own package does. What it copied
stays in LocalState. From then on the handover of an app's data (below) takes
the private files alone: its part of the storage is the app's already.

**An app that restarts its own process** (ProcessPhoenix's way: Viber at every
start of 0.1.0.758; docs/JAVA.md, "Jobs, and an app's other processes"). Its
process ends with an activity still to come, and the core asks for the app to be
started again (`megler_restart_asked`). A process cannot start its own package
again while it is alive -- Windows hands the activation to the running one -- so
the ending process asks (`player/SystemHost.cpp`, `startAgain`, from the
session's on_exit): Windows' own restart of the package
(`CoreApplication.RequestRestartAsync`, Windows 10 1709 on: a PC's, the launch's
arguments `megler-restart`, or `megler-restart:<package>` for an app of Megler's
own library), else, on Windows 10 Mobile, Megler's own package with
`megler:relaunch?package=` (`ui/AppShell.cpp`, `openLink`): Megler waits until the
ending process has let go of a file of the shared folder it holds unshared,
`relaunch\<package>` (`shell/Relaunch.h`; Windows closes it as the process goes,
20 s at most), and starts the app's package again (`megler:run`), which takes
what the core wrote and starts those activities. The ending process keeps its
extended execution session and ends at once once on_exit has returned, its exit
handlers not run, so that it is not suspended in the background holding that
file. Megler's own screen is in front for that moment. Where neither can be
had (Megler running a library app itself on a phone), the end panel says the
app could not be started again.

### What has to be there first

Two things are asked for before anything else (the owner's wish, 2026-11-02):

- **The list of the installed apps.** Megler lists, installs and uninstalls
  every app's package, Update All's and its own update through Windows's
  package manager (above), and without the list an install went as far as
  making the package and then failed. Nothing is installed while the list has
  not come (`separateApps::requireList`): picking an APK, opening one, an
  app's request (Play Store's: it is told "Not installed: Windows's package
  manager did not tell Megler which apps are installed ..."), Install and
  Update All each wait for it, or say why it could not be had, and ask for it
  again for the next try. There is nothing for the user to turn on: the
  restricted capabilities `packageQuery` and `packageManagement` are in
  Megler's manifest. (Until 2026-11-07 the list came from the phone's Device
  Portal where Windows would not give it, and this said to turn the portal on
  in Settings › Update & security › For developers and its Authentication off;
  neither is needed any more.)
  An app's request waits for the list first when Megler has not had one
  (`separateApps::askList`): Megler started or woken by the request itself has
  not asked for it yet, and Play Store's installer session waits for the
  outcome meanwhile. Woken by Play Store's request for WhatsApp, after Play
  Store's request to uninstall the one installed before had started it, Megler
  said at once that the portal, which listed the apps then, "has not answered
  yet", and Play Store showed the install as failed (576). The app that asked
  is told the list could not be had only when it does not come then.
- **Google's own Google Play services before Google Play Store.** Play Store
  starts, in its own package or when an app asks for it, only once Google's own
  Google Play services, which Megler has built in, is installed as an app of its
  own (`AppShell::playStoreCanStart`, `appPackage::hasGoogleServices`); until
  then it says so, with the way to Google Play services' page in the Library
  (from Play Store's own package: Megler opened with `megler:library`). And it
  starts with Google's own whatever the setting of Google services says
  (`player/Session.cpp`): with microG's, or with none, users' Play Store had no
  Android ID and its front page said "Server error".

## A separate app, made on the phone

`shell/AppPackage.cpp` makes an app's package, on a worker thread:

  1. Android's libcore and framework (the package's `android` folder, some
     170 MB) are copied once for each build of Megler to
     `<shared>\android\<Megler's version>`, a file `complete` written last; every
     app package of that build reads them there, so a package carries none.
     Whenever Megler has the list of the packages (after its jobs, Update
     All's too, and when the list is asked for again), it removes
     the folders of older builds that no installed package is of
     (`removeUnusedAndroidRoots`), `complete` first: after Update All, all of
     them. Until 0.1.0.459 none was removed, and each build that made a
     package left its 170 MB there.
  2. The signing key and certificate are made on the first use, in
     `LocalState\signing` (`key.bin`, `MeglerApps.cer`), the certificate's
     subject Megler's own Publisher.
  3. The manifest is Megler's installed one with the identity name
     `MeglerApp.<Android package>` (`_` made `-`), always 50 characters: a
     shorter one filled with a dot and a hash of the package, a longer one
     cut and given one; a phone product id made from the Android package (the
     same each time, so that a package made again is an update); and the
     app's label for the shown names (`core/src/appx/mg_appx_manifest.c`).
     Its capabilities are those the app's permissions need and Megler's own
     (below, "What a package declares"). Dependencies, the entry point and the
     publisher cache folder stay Megler's. Where the app's icon is drawn on the logos (below),
     the tile's background is `transparent`, the phone's own colour; the
     splash screen keeps Megler's black.
  4. `resources.pri`, below.
  5. The package, `LocalState\packages\<identity name>.appx`, holds Megler's
     installed files but `android`, `selftest`, `demo`, `codec`,
     `appx-template`, `bitgapps` (Google's APKs, some 100 MB, which only
     Megler's library offers; the services an app hosts come from
     `<shared>\services`; the packages up to 0.1.0.458 carried them, some
     110 MB of Megler's in each instead of some 12 MB), its `resources.pri`
     and what the packaging makes itself, and Mesa's freedreno (`libEGL_mesa.dll`,
     `libGLESv2_mesa.dll`, `libgallium_wgl.dll`, some 20 MB, and the folder of
     their licences, `mesa-licenses`) unless the app goes
     by it when the package is made (its Graphics, `appPackage::glesFor`); that
     manifest and `resources.pri`; and `MeglerApp.ini`, which says `gles=mesa` or
     `gles=angle` where Megler has Mesa. Which packages have it is written down
     by full name in `<shared>\apks\<identity name>\graphics.txt`, for the
     Library: an installed app whose package does not have what its Graphics ask
     for now is to update (`ui/SeparateApps.cpp`).
     The app's APK is not in it since 0.1.0.645: it is in the shared folder,
     `<shared>\apks\<identity name>\<token>\app.apk`, with the library's report
     and icon of it (`app.apk.json`, `app.apk.icon`, `reports.version`), so
     that the app is not read again, and `MeglerApp.ini` says
     `apk=shared:apks\<identity name>\<token>`. An app of split APKs (an
     `.apks` or `.xapk` unpacked) has its splits in `app.apk.splits` beside the
     base, where the library looks for them. The first package of an app copies
     them there (byte for byte, `files::mend`; `<token>` is the time it began);
     the app's next packages (every Update All) take that folder as it is, so
     a package is Megler's own files alone, some 12 MB, whatever the app's
     size. Before the package exists, the folder's `made.txt` gets its full
     name, a line for each package made with the folder; once its file is
     begun, `<identity name>.appx.txt` beside it says the folder and full name
     of the package waiting there (below, "Which APK folders stay"). After
     Megler's own install `<shared>\apks\<identity name>\installed.txt` says
     which folder the installed package reads, and the library's entry is that
     APK (`Library::adopt`: `<id>.installed` says the package's full name, then
     `shared=<folder>`): one copy of each APK on the phone. A folder that no
     installed package was made with, no package waiting for Windows's
     installer reads and no entry of the library names any more (a newer APK
     installed, the app uninstalled) goes at a later listing of the packages,
     when no package is being made and it is over an hour old
     (`appPackage::settleSharedApks`). Packages made before 0.1.0.645
     carried the APK as `app\app.apk` (`apk=app`), and are read as they are
     until Update All makes them again.
     The certificate is copied beside it.
  6. The logos: the app's icon (`megler_apk_icon`'s PNG, decoded by
     `Windows.Graphics.Imaging`, or WebP, which the phone's WIC cannot read,
     decoded by the core: `megler_webp_decode`; for an app that gives only an
     adaptive or a vector icon, a PNG the core draws from its drawables,
     `core/src/apk/mg_icon.c`) drawn in the middle of each of
     Megler's logos, with their names and sizes, which the `resources.pri`
     template lists: `StoreLogo` 50x50, `Square44x44Logo`, `Square150x150Logo`,
     `Wide310x150Logo` and `SplashScreen` 620x300, the icon taking as much of
     the shorter side as Megler's own does in them (`Assets/make-assets.ps1`),
     transparent round it. An APK with no icon that can be drawn keeps Megler's.
  7. The app's data in Megler goes along, once for each app: the first package
     made of it (the shared folder has no `apps\<package>\megler-data.txt`, which
     is written when the package has been made) copies the app's part of
     Megler's storage, `LocalState\apps\<package>\sdcard` (`Android/data`,
     `Android/obb`, whatever else it has there), to the same place in the shared
     folder, the separate apps' storage, a file already there as large left
     (the OBB of an earlier make); what the separate app had in its own
     `Android/data` is put aside first, as `apps\<package>\Android-data.before-megler`.
     The app's private files (`/data/data`, `LocalState\apps\<package>\data`),
     which no other package can write into, go to `<shared>\handover\<package>\data`
     with a file `complete` written last; the separate app, before its app
     starts (`takeHandover`), copies them into its own LocalState, its own put
     aside as `data.before-megler` (and put back if the copy fails), and removes the
     handover, `complete` first. Megler keeps its own copy of everything. An app
     running in Megler is not handed over (its files are being written). Later
     packages of the app leave the separate app's data alone; only the
     expansion files (`Android/obb/<package>`, an `.xapk`'s OBB) are copied
     again where they are missing.

**resources.pri.** A packaged XAML app reads its `resources.pri` at its start,
and the resource map in it is named after the package's identity name. Megler's
names `Megler`; the first app package (353), which carried Megler's, ended at
once when started (Total Commander). makepri is not on the phone, so Megler
carries one made for a placeholder name of 50 characters
(`appx-template\resources.pri`, `tools/build-appx.sh`), and the app's name,
as long, is put in its place (`core/src/appx/mg_appx_pri.c`). The name is in
the file twice, in UTF-16: the map's name and its unique name
`ms-appx://<name>/`. The hierarchical schema's checksum (in `[def_hnamesx]`, 24
bytes on) is a CRC-32 (zlib's) over data in which the name is twice too,
lower-cased and in UTF-16, followed by 520 and 628 bytes of the rest; found on
the PC from files makepri made for names a character apart (the checksums'
differences are linear, as a CRC's are, and the same for capitals and small
letters). A CRC being linear, the checksum of the new name is the old one
changed by the CRC of the two names' difference followed by as many zero
bytes as come after each place; the two tails are found at each build by
`tools/pri-tails.py`, from a second file made for a name one character apart,
and written to `appx-template\resources.txt`. The file so made is byte for
byte the one makepri makes for that name (checked on the PC for Total
Commander's and for names with capitals, digits, `.` and `-`).
- Until 2026-11-07 a package the deployment engine refused (and before
  0.1.0.612 every one) was sent with the certificate to the phone's own Device
  Portal, `https://127.0.0.1/api/app/packagemanager/package`, with Windows's own
  HTTP client, after a GET of `/api/os/info` for the portal's CSRF cookie, and
  `/api/app/packagemanager/state` was asked until it said how it went; the
  phone's build has none of that now (above, "Installing"). The Xbox's build
  installs so still, through the console's portal ([XBOX.md](XBOX.md)).
- **Open the Package (Windows Installer)** and **Open the Certificate**, when
  Windows's deployment engine did not install it, hand the file to Windows
  (`Launcher.LaunchFileAsync`), as a file manager would: the package to its
  installer, the certificate to Windows's installer of certificates. On the
  HP Elite x3 (353) Windows's installer installed a package so. Megler is not
  told of such an install: up to 0.1.0.675 the APK folder of a package
  installed so went an hour after it was made, and since 2026-11-09 the
  package's full name in the folder's `made.txt` tells it (below, "Which APK
  folders stay").

A package with `MeglerApp.ini` in its install folder is one app's
(`shell/AppPackage.cpp`, `single()`):

- the library reads the app's folder (`MeglerApp.ini`'s `apk`: in the shared
  folder since 0.1.0.645, the package's `app` folder before) instead of
  `LocalState\apks`, and leaves it as it is;
- the shell opens the app as soon as the library has it, into the player (or
  its page, when it cannot run here), and Back after the app has ended leaves
  (Back on the app's first screen, where the app goes to the back as on
  Android 12, is the system's, which takes the window away and leaves the app
  as it is; one that ends its last activity with Back closes Megler as it
  ends);
  until then it shows the splash screen's picture on black, as Windows showed
  it a moment before (`ui/StartScreen.cpp`), not Megler's library;
- the core is given the shared folder as `megler_config.storage_dir`
  (`core/include/megler.h`): `/sdcard` is `<shared>\sdcard`, and each app's own
  part of it (`Android/data` and `obb`) `<shared>\apps\<package>\sdcard`,
  mounted for the others as on Android 9, so a file manager in its own package
  sees every app's; the app's private files (`/data/data/<package>`) stay in
  its package's LocalState (taken from Megler's once, step 7 above);
- the Java driver is given `<shared>\android\<version>` from `MeglerApp.ini` as
  the Android root, and the fonts from there.

**What a package declares.** Windows lists an app under each capability its
package declares (Settings › Privacy) and asks the user for a device's the
first time the app opens it. Until this was chosen, every app's package
declared all of Megler's: a calculator was listed with the text messages and
the call history, and one whose Google Play services looked for the location
had Windows ask for it. Now `megler_appx_capabilities` (`core/src/appx/
mg_appx_manifest.c`) makes the list from the permissions the app's manifest asks
for (the report's `permissions`, `maxSdkVersion` notwithstanding: an app that
asks for `WRITE_EXTERNAL_STORAGE` up to Android 9 alone saves its pictures
through MediaStore on later ones), and the package declares those and Megler's
own, nothing else:

| Android | Windows |
|---|---|
| `INTERNET` | `internetClient`, `internetClientServer`, `privateNetworkClientServer` |
| `CAMERA` | `webcam` |
| `RECORD_AUDIO` | `microphone` |
| `ACCESS_FINE_LOCATION`, `ACCESS_COARSE_LOCATION`, `ACCESS_BACKGROUND_LOCATION` | `location` |
| `READ_EXTERNAL_STORAGE`, `WRITE_EXTERNAL_STORAGE`, `MANAGE_EXTERNAL_STORAGE`, `MANAGE_MEDIA` | `picturesLibrary`, `videosLibrary`, `musicLibrary` |
| `READ_MEDIA_IMAGES`; `READ_MEDIA_VIDEO`; `READ_MEDIA_VISUAL_USER_SELECTED`, `ACCESS_MEDIA_LOCATION`; `READ_MEDIA_AUDIO` | `picturesLibrary`; `videosLibrary`; both; `musicLibrary` |
| `RECEIVE_SMS`, `READ_SMS`, or Google Play services' SMS Retriever, a receiver of it in the manifest or its names in the app's code (the report's `smsRetriever`) | `chat` |
| `READ_PHONE_STATE`, `READ_CALL_LOG` | `phoneCallHistoryPublic` |
| `BLUETOOTH_SCAN`, `BLUETOOTH_CONNECT`, `BLUETOOTH_ADVERTISE`, `BLUETOOTH`, `BLUETOOTH_ADMIN` | the device capability `bluetooth` (Bluetooth LE, `player/BluetoothHost.h`) |
| `ACCESS_FINE_LOCATION`, `ACCESS_COARSE_LOCATION`, `NEARBY_WIFI_DEVICES` | the device capability `wiFiControl` (the Wi-Fi networks a scan hears, `player/WifiHost.h`): Android gives an app a scan's results only with the location (or Android 13's `NEARBY_WIFI_DEVICES`), and Google Play services in the app finds the phone's location from them -- the app needs no Wi-Fi permission of its own for that (Transit names none). The Wi-Fi's own permissions and the background location alone give no scans |
| `MODIFY_AUDIO_SETTINGS` | `voipCall`: where a call's sound goes (`player/AudioHost.cpp`). A phone's audio policy service answers `AudioRoutingManager.SetAudioEndpoint` with 0x80070005 to a package without it, the earpiece and the loudspeaker alike; Android lets an app say so (`setMode`, `setSpeakerphoneOn`) only with this permission |
| `NFC`, `NFC_PREFERRED_PAYMENT_INFO` | the device capability `proximity`: Windows gives the NDEF messages of tags (`ProximityDevice`, `player/NfcHost.cpp`, docs/NFC.md) only to a package with it; the NFC smart card reader and the card emulator came to Mir Pay's package without it on the HP Elite x3 |
| every package | `picturesLibrary` (Megler's diagnosis folder `Pictures\Megler\diag`, `shell/PicturesDiag.h`; the APKs a PC puts in `Pictures\Megler\apks` over USB, which Megler takes into its library at its start, `library/Library.cpp` takeUsbApks; and an app's own pictures, which Android 10 and later let it save without asking), `codeGeneration`, `packageQuery` (the shell checks the Google Play services package is still installed), `backgroundMediaPlayback` (no permission on Android) |
| no package of an app's | `documentsLibrary` and `removableStorage`, reached only with file types declared, and an app's package declares none; `packageManagement`, Megler's alone |

A capability Megler's manifest has that this does not know is kept. A report an
older core made names no permissions, and the package then declares all of
Megler's, as before; Update All after an update of Megler reads every app again.
At run time the same list decides what the shell watches for the app: the text
messages and the call history only where its package declares them
(`player/PhoneEvents.h`). An app's permissions themselves are Android's runtime
ones (docs/JAVA.md, "Permissions"): the user is asked when the app requests one,
by Windows for the camera, the microphone and the location, by Megler for the
rest, and an app's App Permissions (its page's Permissions, its App Settings, and
its own package's Settings) list them as Android's App info does and change them:
Allow, Ask every time, Don't allow, for any group.

**The phone's folders** (`ui/SharedFolders.cpp`). Music, Pictures, Movies and
DCIM come from the libraries' capabilities, which a package declares as above:
an app that asks for no storage has the shared storage's own folders there
(Pictures is the phone's in every package). The
Documents and Downloads folders and a memory card come in only through the
folder picker (`player/StorageHost.h`), and Windows remembers a picked folder
for the one package it was picked in (`FutureAccessList`): no other package of
the publisher, not even with the publisher cache folder, gets it. So each
separate app that asks for the storage has to be given each such folder by the
user once (an app that asks for none is not offered them, and one the user
refused the storage for good neither):

- Megler writes the folders added in its Settings (their names in `/sdcard` and
  their paths) to `<shared>\folders.txt`, once its search of the phone's folders
  is over and whenever Settings adds or takes one out;
- a separate app, before its app starts, offers each listed folder it has not
  got (by name or path): a dialog that says the folder, then the folder picker,
  started in Downloads or Documents; the folder chosen is added under Megler's
  name for it (`StorageHost::add`). "Not Now" is remembered
  (`megler.folders.notNow` in its `settings.ini`) and not asked at start again;
- the player's menu of a separate app has **Settings**, whose Android Storage
  has **Folders Megler Has**, which offers all of those it has not got, the "Not
  Now" ones too, and **Add a Folder** for any other; the app finds a folder
  added so from its next start (the links are given to the core when an app
  starts).

Flags (`LocalState\flags`) are each package's own: `tools/phone-flags.py --app
<Android package>` sets those of an app's own package.

**The Google APKs Megler brings** (`shell/BundledApks.cpp`). Megler's package
carries Google Play services, Google Play Store, Google Services Framework and
microG's Google Play services in its `bitgapps` folder, and Megler copies them:
into the library (`LocalState\apks\bitgapps-*.apk`), from there into an app's
folder of the shared folder (`apks\<identity>\<token>\app.apk`), and into
`<shared>\services` (`gsf`, `microg`, and Google Play services' copy for each
install of it, `registerServiceApk`). The apps run from those copies, and a byte
wrong in one stays wrong. On a Lumia 650, Google Play Store hashed its own APK
as `8xSmBxCuqpRxccCNeBfkQfAGRjU` (SHA-1, as it prints it) where the package's
`Phonesky.apk` is `DMRUOLPpLf0DK7_5xdCCavX_PrE`, so it refused every patch of
itself ("SU: Cannot patch com.android.vending:85372300, bad base file hash");
its APK in the shared folder had come byte for byte (0.1.0.645) from the
library's copy, which a plain copy had made before copies were compared with
anything. The same phone's copies of Google Play services had come out twice
with a bit wrong in a DEX file (0.1.0.625 and 632).

- Every copy of a bundled APK is made byte for byte: copied, put on the disk,
  and compared chunk by chunk with the package's as the disk holds it
  (`FILE_FLAG_NO_BUFFERING`, past Windows's cache, which just after a copy
  still has the pages it wrote), a chunk that differs written again
  (`files::copyWhole`, `files::mend`). An app's APK, and the services' copy of
  Google Play services, are copied from the package's own APK, not from the
  library's, where the library's is a copy of one (`bundledApks::originalOf`).
- Megler's own copies -- Google Services Framework and microG's Google Play
  services into `<shared>\services`, Google Play services and Google Play Store
  offered in the library once (`bitgapps-*.apk`, `apks\bitgapps.added`), a
  library copy that is not the package's made again, one whose app's package
  Windows took away put back -- are decided at the start by names, sizes and
  the last 64 KB of two files (`bundledApks::plan`), and made once the window
  is shown, on a thread of their own at background priority
  (`Library::afterStart`, `bundledApks::start`): each said in the log before it
  begins (`bundled apks: copying ...`, written out at once), every 10 s while it
  goes, and with its times after (to copy, to put on the disk, to compare);
  refused where the disk lacks the room; each library entry listed and read as
  its copy is made, the Library showing a card while they go, and Google Play's
  install at the first start waiting for them. A copy of 8 MB or more is made
  past Windows's cache, and compared with its source as the disk holds both,
  so that hundreds of megabytes do not push out of a phone's memory what
  everything else had in it. They were made in `Library::load` before, on the
  UI thread, before the window was shown: a Lumia 630 (512 MB, Windows 10
  Mobile 15063) with Megler 0.1.0.671 showed the splash screen for a few
  seconds and closed at every start -- Windows ends an app whose window it has
  not been shown in time, and tells it nothing -- each log ending a second in
  with the phone's folders, which another thread had looked up, and each start
  beginning the copies again. Google Play services' own package registers its
  APK for the other apps (a copy of it into `<shared>\services`) likewise after
  its window is shown, and outside the library's lock.
- Once for each build of Megler (`LocalState\bundled-apks-checked.txt`), a
  thread of its own at background priority compares every APK Megler keeps
  (the library's, each folder of `<shared>\apks`, `<shared>\services`) that is
  a copy of one of the package's -- of its size, and with its last 64 KB, the
  ZIP's central directory, differing in 64 bytes at most (another APK's differs
  in thousands) -- with that one, and mends it where it differs. The log says
  each copy mended and where, and at the end `bundled apks: N copies of the
  package's M Google APKs compared with them in S s`. A copy that differs and
  cannot be mended has it done again at the next start. It runs after the
  copies above, and leaves out those just made, which were compared as they
  were made (a first start's are all such).
- The flag `check-bundled-apks` (Megler's) has the check done at every start,
  and the log say each file's SHA-1 and SHA-256, each byte of a copy that
  differs (a copy's first 16 one by one; then how many bytes, bits and zeros,
  in how many pages, and whether each chunk that differed read alike three
  times), and the copy's differing pages are kept in
  `LocalState\bundled-apks\<n>.pages` (an 8-byte offset, then the page). In an
  app's own package (`phone-flags.py --app`), the same flag has the log say the
  size and digests of the app's own APK as that app reads it. The flag
  `test-copies` copies the package's largest Google APK three times as copies
  were made before (CopyFile2 and a flush), compares each with it so, and
  removes it: whether a phone gets copies wrong.

On the Lumia 650 (0.1.0.668, 2026-11-07) the first check found Google Play
Store's APK in the shared folder 2 bits off the package's: SHA-1
`8xSmBxCuqpRxccCNeBfkQfAGRjU` before, as Play Store had said, and
`DMRUOLPpLf0DK7_5xdCCavX_PrE` once mended. Google Play services' (made the same
way, by 645 from the library's copy of 2026-11-01) was 3 bits off, all in its
`resources.arsc`. Play Store's two were in stored libraries for x86 and x86-64
(`lib/x86/libcronet.156.0.8078.39.so`, `lib/x86_64/libtensorflowlite_jni.so`),
which nothing here loads, which is why only its patching noticed. All five were
the same bit at the same place of a 4 KB page: bit 3 (the value 8) of the byte
at 0x80D, a 1 become 0; the DEX file of 632's damaged copy summed 8 short as
well. That is this phone's memory -- one cell that loses a 1, in a page of
memory that whatever the phone copies passes through in turn -- not Megler's
copying, and nothing but comparing a copy with its source as the disk holds it
finds it. It does not lose it every time: the same start's `test-copies` made
three copies of the 279 MB Google Play services, each the same byte for byte
(7 to 12 s to copy and 10 to 11 s to compare each, at background priority).
The check took 279 s there, Update All's twelve packages going on beside it;
Play Store, started after, read its own APK as `DMRUOL...` (the flag in its
package).

**Google's APKs for each processor.** Megler runs the native code of its own
processor alone (32-bit ARM on a phone; x86_64, x86 or arm64-v8a on desktop
Windows, [DESKTOP.md](DESKTOP.md)), and Google builds Google Play services in a
variant for each processor -- APKMirror lists them by architecture and Android
version, the six digits in brackets after the version saying both: `100300`
armeabi-v7a for Android 9 and later, `100400` arm64-v8a + armeabi-v7a, `040700`
x86 and `040800` x86 + x86_64 for Android 7 and later (there is no x86 build
for Android 9). The variant for a 64-bit processor carries a few libraries of
the 32-bit one beside its own, for 32-bit apps that load its code: the
arm64-v8a variant 8 armeabi-v7a libraries of its 40, the x86_64 one 8 x86
libraries. The phones' packages carried the arm64-v8a variant (26.41.30,
264130013) until 2026-11-07, and the phones' logs said `libgmscore.so` and
`libleveldbjni.so` were not found. `tools/build-appx.sh` now checks each APK it
bundles (`tools/bitgapps-check.py`): it must be the app its name says, with
its native code wholly of the package's processor (as many libraries of its
ABI as of any other). Google Play Store (53.7.23, 11 libraries of each ABI),
microG (0.3.17, 6 of each) and Google Services Framework (no native code) are
the same APK for every package.

The bundles since then are Google Play services 26.41.31, the nearest release
APKMirror has for all four processors, of a variant that stores its DEX files
(mapped from the APK, not inflated into each app's data, `dvm/mg_dvm_apk.c`)
where one is built: `100300` (armeabi-v7a) and `100400` (arm64-v8a) for Android
9 and later, as before. For x86 and x86_64 the only ones are for Android 7 and
later (`040700`, `040800`), which deflate their DEX files (each app inflates
them once into its `dex` folder), and for Android 12 and later (`190700`,
`190800`), which store them but are built for API 31: Megler's libcore is
Android 9's, the R8 back-ports of the Java 9 to 11 methods Android added at
API 30 (`List.of` and its kin) are not in them, and APKMirror lists them as
signed with a second, newer key of Google's beside the old one. Read for what
they call, 26.41.31's Android 7 build calls 111 methods of the system's that
Megler's Android root does not have, its Android 9 build 214; of them 14 and 17
of `java.*`, the 14 among the 17 (`Stream.toList`, `takeWhile` and their like,
which Google's code calls on the Android versions that have them).

**A later APK of Megler's than the one installed.** Update All makes an app's
next package from the APK the app has (its folder in the shared folder), so a
later Megler's Google Play services never reached a phone that had installed
an earlier one's: the phones would have kept the arm64-v8a variant.
`bundledApks::replacementFor` compares an installed Google Play services
(Google's, not microG's) or Google Play Store with the one Megler's package
brings when the two files differ, by their reports, and the package's takes
the installed one's place when it is of a later version (264131009 after
264130013), or of the same release (version codes equal but for their last
three digits, the variant) with more libraries of this processor -- the x86
variant after the x86_64 one on a PC where x86 Megler followed x64 Megler. Its
package is then made from Megler's APK (a new folder of the shared folder,
copied from the package's own), its report is the library's once the package
is installed, and the old folder goes with the next listing. An older APK is
never put over a later one, as Android keeps an update of a system app over an
older system image; and an APK of the library's that is not installed yet is
installed as it is, the user's choice.

## Which APK folders stay

An app's own package reads the APK of one folder of the shared folder,
`apks\<identity>\<token>`, which its `MeglerApp.ini` names. Megler cannot read
another package's install folder on a phone, so it cannot ask a package which
folder it reads; it goes by what it wrote down itself. Up to 0.1.0.675 that was
`installed.txt` and the library's entries, both written only when Megler's own
install had succeeded, and a folder neither named went at the first listing of
the packages an hour after it was begun (`removeUnusedSharedApks`). A package
installed any other way lost its APK so:

- **Open the Package.** Where Windows refuses Megler's install (`0x80070005` on
  a phone without the capability part of its interop unlock, a certificate it
  does not trust), the app's page offers the package made to Windows's own
  installer, which installs it, and Megler is not told. A user's Candy Crush
  Saga, its package made by 0.1.0.673 on Windows 10 Mobile 15254 (2026-11-08),
  ran at 09:16, 09:29 and 09:42 (its library: `1 APKs`), and from 17:41 on found
  none (`library: 0 APKs in LocalState\apks, 0 to read (the reports are another
  build's)`: the folder's `reports.version` had gone with it). Megler's own log
  was not to be had; the code removed such a folder at any listing of the
  packages an hour after it was begun -- Megler's Library shown, an app's page.
  673's package then stood still (its shell opens the app once the library has
  its entry, `AppShell::poll`); 675's says its APK is not in the shared folder
  (`appPackage::singleAppProblem`).
- The same package opened in a file manager (`LocalState\packages\<identity
  name>.appx` stays where Windows did not install it).
- An install Windows finished after Megler had given up on it (Megler ended
  under it, or suspended and its run lost).
- The package waiting for Windows's installer, before it is installed: its
  folder went an hour after it was begun, and the package the user opened later
  found no APK.
- Update All of Google Play services from Megler's newer APK (a folder of its
  own, `bundledApks::replacementFor`) refused, and the package made installed
  another way (a file manager, or Windows after Megler had given up on it):
  `installed.txt` and the library named the old folder.
- A folder of a package Megler had not installed itself, whose library entry the
  user took out of the Library, or replaced with a newer APK not yet installed.

Since 2026-11-09 (`shell/SharedApks.h`, `appPackage::settleSharedApks`):

- **What is written down.** `make` writes the package's full name
  (`MeglerApp.<...>_<version>_arm__<publisher id>`, as Windows's package manager
  lists it) into the folder's `made.txt`, a line for each package made with the
  folder (Update All makes each next package with the same folder), before the
  package exists: a package whose record cannot be written is not made. Once
  the package's file is begun, `LocalState\packages\<identity name>.appx.txt`
  beside it says the folder and full name of the package waiting there for
  Windows's installer (where the file cannot be begun again -- Windows's
  installer holding it open, as is thought -- it keeps the record it had); it
  goes with the file, after Megler's own install or once the package is seen
  installed.
- **What stays**, decided at each listing of the packages while no package is
  being made, by a function of what was read (`sharedApks::plan`):
  - the folder whose `made.txt` names an installed package's full name, however
    that package was installed -- but not one made before Megler itself installed
    the same package from another folder (a newer APK of the app installed with
    the same Megler: `installed.txt` is written after that install, which
    replaced the package of that name, and the file of a package made before it
    is gone, each make writing it anew and Megler's install removing it);
  - the folder of the package waiting for Windows's installer, while it waits
    (in this Megler's LocalState: another Megler of the publisher on the same PC,
    an x86 one beside an x64 one, does not see it, and may remove that folder an
    hour after it was begun, as before, until the package is installed);
  - the library's folders, and those begun within the hour (a package being
    made, by Megler or another Megler of the publisher);
  - for an installed package made up to 0.1.0.675, which no `made.txt` names,
    what it may read: `installed.txt`'s folder and those begun after it, or,
    with no `installed.txt`, every folder of the app's -- until its next package
    (Update All after an update of Megler) is made and written down; likewise
    for a package made up to 0.1.0.675 that waits, with no record beside it;
  - a folder whose `made.txt` cannot be read, and every folder of an installed
    app whose `installed.txt` cannot be read.

  Every other goes: a later APK's package installed, the app uninstalled, a
  package never installed, a copy that never finished. Its APK goes first: a
  folder whose APK an app has open stays whole, `made.txt` with it, for the next
  time.
- **A package installed by another than Megler is taken as Megler's own install
  is.** Where one folder alone was made for an installed package, `installed.txt`
  is written for it, the package made that waited and is the one installed goes,
  and the library's entry of the app reads that APK (`Library::adopt`,
  `ui/SeparateApps.cpp`): Update All makes the next package from it, Uninstall
  copies it back first, and Google Play services' is registered for the apps.
  An entry that is Megler's copy of another APK (one picked since, to be
  installed) is left as it is, and none is made where the library has none (the
  user took the app out of it). Where two folders were made for one full name --
  the same Megler made two packages of the app from different APKs, and Megler
  installed neither after both were made -- which one is read cannot be told:
  both stay until the app's next package.
- **The log says each decision once a run**: `app package: apks\<identity>\<token>
  kept: the installed <full name> was made with it`, `... removed (<size>): <why>`,
  `app package: apks\<identity>\installed.txt names <token> now: ...`, and
  `separate apps: the installed <full name>, installed by another than Megler,
  reads apks\<identity>\<token>: the library's <id> is its APK now`.

Whether the app's own package could tell Megler what it reads (it knows: its
`MeglerApp.ini`) was considered and left. The packages that lost their APK are
0.1.0.645's to 0.1.0.675's, whose shell would write nothing; a package made
since is written down by Megler before it exists, where the app's own record
would come only at its first start, after a listing that may already have
removed the folder of a package installed and not yet started; and it would be
a second writer into the folders Megler removes. What it would add is telling
which of two folders made for one full name is read, which keeping both
settles.

*Proven* on a PC (`tools/build-tests.sh win`, `mg_shell_tests`): Open the
Package first -- the folder of a package waiting for Windows's installer kept
hours on, and once installed, kept and known (`installed.txt` to name it, the
library to read it), the package made gone; an install Windows finished after
Megler had given up on it; Megler's own installs, an older folder of the same
full name going; Update All refused, then opened; Google Play services from
Megler's newer APK; two folders of one full name; packages made up to
0.1.0.675, with `installed.txt` and without, and one waiting with no record;
what goes; and on the disk, `made.txt` and the record beside the package as
`make` writes them, a listing read, decided and carried out, a folder whose APK
is open left whole, each decision said once. *Not tried yet*: the same on a
phone (below, what to check).

What a user whose app lost its APK so does (Candy Crush's): update Megler, then
Update All or the app's Update: its package is made again from the library's
copy, written down, and installed by Megler; its folder stays. Where Windows
refuses Megler's installs, the app's page offers the package made to Windows's
installer only while the app is not installed (Open the Package): the app is
uninstalled from the phone's list of apps first (its private files go with it),
then installed from Megler's Library and opened in Windows's installer; its
folder stays then too. Where the library has no copy of the app any more, its
APK is added again.

On a phone, the log of Megler's listing says it: after Open the Package and a
return to the Library, `app package: apks\MeglerApp.<...>\installed.txt names
<token> now: the installed ... was made with it, and installed by another than
Megler`, `separate apps: ... the library's <id> is its APK now`, and an hour
and more later `apks\MeglerApp.<...>\<token> kept: the installed ... was made
with it`; the app's own package starts into its app, its log saying `library: 1
APKs`, at every start after.

### Installed apps the library lacks: Rescan the Library

An installed package whose folder is known for sure but whose app has no entry in
the library is taken for one the user took out of the library, and no entry is
made for it by itself. Two other ways lead there: the apps moved from another
phone with Megler's shared folder (the owner's WP Migrate installs Megler and
its apps' packages there, made again and signed on the new phone, with the
shared folder's `apks` and their `made.txt`, while Megler's own `LocalState`,
where the library is, stays behind), and Megler installed afresh while its
apps' packages stayed. Their apps were in the phone's Start and ran, and Megler
had no page of them, Update All and Uninstall none either.

Since 0.1.0.738 the listing keeps those apps (`separateApps::strayCount`): the
Library says how many there are, with **Add to Library**, and Settings › Apps'
Storage has **Rescan the Library**, the flag `ui-rescan-library` the same. A
rescan takes the APKs in `Pictures\Megler\apks`, lists the packages again, and
gives each such app an entry that reads the APK its package reads, with the
report and icon the package was made with (`addToLibrary`, `Library::adopt`), as
Megler's own install leaves one; its id is its Android package's. The next
listing then takes it as Megler's own install. The log says each one
(`separate apps: the installed ..., which the library had no entry of, added to
it as ...`) and how many of how many were added.

## A memory card

A user reported (2026-11-08, no log with it) that Megler crashes once it, or its
apps, are installed on the memory card: Windows 10 Mobile's Settings › System ›
Storage, "New apps will save to: SD card", or an app moved there. No phone with a
card was at hand; what follows is from the code and from how Windows keeps a
package on another volume than the system's. Such a package has its app data on
that volume too (`<drive>:\WpSystem\...\AppData\...`), the files an app writes
there encrypted for it; its publisher cache folder is that volume's, a folder
other than the phone's memory's, or Windows gives it none
(`GetPublisherCacheFolder` throws, `appPackage::sharedFolder` is empty) -- so it
was thought that day, and it is not so: the folder is one for the user wherever
a package is, as Windows's own code says ("One place for the apps", below). A card
is FAT32 or exFAT as a rule: no hard links, junctions, symbolic links, sparse
files or ACLs, a time of writing kept to two seconds, no file of 4 GB on FAT32.

What that did to Megler:

- **Its apps went to the card.** `installWithPackageManager` named no volume, so
  Windows put every package Megler made where it saves new apps. An app's own
  package on the card has the card's shared folder (or none), where Megler, in
  the phone's memory, had put neither Android's files nor the app's APK: its
  library found no APK and the app showed its splash picture for ever, which is
  a crash to whoever waits for it. An APK such an app handed Megler to install
  (`<shared>\incoming`) was in a folder Megler does not see. (A guess, as the
  card's own shared folder it rests on was: no log ever showed either.)
- **No shared folder is no folder.** Many places made their paths as
  `sharedFolder() + L"\\..."`: with none, `\apks\...`, `\services\...`,
  `\incoming\...` -- the current drive's root. An app's own package listed
  `\apks\<identity>\<token>\*.apk` as its library and wrote its
  `reports.version` there, removing an app's registration took
  `\services\gms-package.txt` away, and `files::makeDirectories` would walk such
  a path up to the drive's root and make what it could there (an app container
  is refused most of it, which was all that stood in the way).

What Megler does since 2026-11-08 (where its apps' packages go is another matter
since 0.1.0.699: "One place for the apps", below):

- Megler knows **the package volume it is itself on** (`packageVolumes`,
  `shell/AppPackage.cpp`), where its own update goes, and until 0.1.0.699 every
  package it installed: Windows's package manager lists its
  volumes (`FindPackageVolumes`, else `GetPackageVolumesAsync`), and the one that
  holds Megler's install folder (`Package::Current().InstalledLocation()`) is the
  one whose store path the folder is in, else whose volume name the folder's own
  handle gives (`GetFinalPathNameByHandle`, `\\?\Volume{...}`: a store path named
  by another drive letter, as a phone's data volume may be both `C:\Data` and
  `U:`), else whose mount point it is under (`placement::volumeHolding`,
  `shell/Placement.h`, tested on a PC with the volumes of a PC, of a phone and of
  a phone with a card). It is handed to `AddPackageAsync(uri, null, options,
  volume)` (`addPackage`); where none is found, Windows lists none, or the call
  with a volume is not there or not taken (E_NOINTERFACE, E_NOTIMPL or
  E_INVALIDARG thrown, said once), the call is as before. What Windows answers is
  taken as before, every set of options in its turn. The log says the volumes
  once, and again when they or the choice are other: `app package: Windows's
  package volumes: C:\Data\Programs\WindowsApps (mounted at ..., \\?\Volume{...},
  the system's, Megler's own); D:\WindowsApps (...). The apps' packages are kept
  on ...`.
- **Paths that are not absolute are refused** by every function of
  `shell/Files.cpp` (ERROR_BAD_PATHNAME, the first said in the log once), and
  `files::removeTree` refuses a drive's or a volume's root: nothing is listed,
  made, written or removed at a drive's root whatever a caller forgot. And the
  callers know no shared folder from one: an app's own package has no APK folder
  and no Android root then (`single()`), its library reads nothing, Megler's
  library takes an installed app's APK for none, a link `megler:install` whose
  APK is not in Megler's shared folder says so (until 0.1.0.699 it said the app
  that asked was on other storage), and making a package says that Megler is on
  the card.
- **An app's own package says what it lacks.** At its start
  (`appPackage::singleAppProblem`, `placement::missingFor`) it reads the first
  bytes of its APK and Android's `complete` in its shared folder; where Windows
  gave it no shared folder, or either is not there or cannot be read, its app is
  not opened, and its screen (`ui/StartScreen.cpp`) says so: what it lacks, that
  Megler puts it there anew when the app is installed again (from Megler's
  Library, **Open Megler**; an APK that is gone has to be opened with Megler
  again, or the app taken from its store), and that moving the app changes
  nothing of it. 0.1.0.699's screen said the app and Megler might be on
  different storage and told the user to keep the app where Megler is, which
  Windows's own code does not bear out (below). The log says which was missing,
  where it was looked for, and each folder with its drive.
- **Megler with no shared folder says so** once at each start, a dialog, and
  above the Library (`appPackage::meglerOnCard`): no app can be installed as an
  app of its own, and where Megler should be then (a phone's memory, where it is
  on the card). Until 0.1.0.699 Megler on the card said at every start that the
  phone's memory is where it should be, whether or not it had a shared folder;
  nothing bore that out (below), and with a shared folder it says nothing now.
  That a card is why Windows would give Megler no shared folder is a guess too,
  which no log and no code bears out; the text still names the phone's memory,
  a move being the one thing at hand to try.
- **The log says where everything is.** At each start, `storage: the install
  folder on C: (\\?\Volume{...}), LocalState on C:, the shared folder on C:
  (...); Windows on C:`; Save All Logs' summary says it as `Folders:`, and the
  drive each of Megler's packages is installed on.
- **A memory card's file system:** a copy that CopyFile2 refuses for what it
  copies besides the bytes (ERROR_ENCRYPTION_FAILED, extended attributes or
  streams the card has not, ERROR_ACCESS_DENIED from an app container) is made by
  reading and writing, the time of writing kept; a file Windows encrypted (an
  app's on the card) is copied so at once, so that the copy in the shared folder
  is plain and the publisher's other packages read it. A file whose reads past
  Windows's cache are refused once opened so (`files::DiskFile`: sectors larger
  than a page, a driver without them) is compared through the cache. A folder
  of the phone's whose file system lists no files' ids (FileIdBothDirectoryInfo
  refused) is listed with FileFullDirectoryInfo, by the core's layer
  (`list_handle`, `core/src/host/mg_host_win32.c`) and by the shell's check of
  its links (`player/StorageHost.cpp`) -- not tried: a PC's NTFS answers the
  first, and FAT and exFAT are thought to. The logs' mirror takes a copy's time to
  two seconds. The library takes from its listing of `*.apk` only names that end
  so: Windows matches a pattern against short names too, which FAT always has
  (`x.apks` is `X~1.APK`). Each way round is said once in the log. Megler's own code made no
  hard links, junctions, symbolic links or sparse files, and asked for no file
  ids; the core's POSIX rename (FileRenameInfoEx) went round a file system
  without it before (a file put aside, then the plain rename), and its locks
  count a file system without them as granted.

### One place for the apps (0.1.0.699)

A user's report of 2026-11-14 (0.1.0.696, a phone with a card, no shell log):
Megler was installed on the card, and Google Play services and Google Play Store
went to the phone's memory; moved to the card by the phone's Settings, Play Store
ended as it started, on the card and in the phone's memory alike. The second was
another fault -- the app's logs came from the shared folder and said it: the file
layer's mount table was full, 155 apps having run on that phone (fixed apart,
`mg_libc_io.c`). The first is not explained: the 696 named Megler's own volume
at every install, and no log of Megler's own (its LocalState) came with the
report. Whatever it was, a volume found by where Megler happens to be is not
what the user asked Windows for, and nothing in Megler said or let one say where
its apps go. Since 0.1.0.699:

- **One volume for all of Megler's apps**, Google Play services and Google Play
  Store as any other, and none of an app's own (`appPackage::AppsStorage`,
  `placement::appsPlace`). It is kept by its volume's name in Megler's settings
  (`megler.appsVolume`, `shell/Settings.h`). Megler's own update is not part of
  it: it goes where Megler is, and Megler itself is moved by Windows's Settings.
- **Asked once, before the first install of anything** -- as a rule Google Play
  services, which Megler installs by itself after its first start -- where
  Windows lists two or more package volumes that are there and have names, and
  none is chosen (`separateApps::requirePlace`, the dialog "Where to Keep the
  Apps": each volume with its free space and "Megler is here", and Not Now). An
  install by hand, an update and Update All ask the same, and go on once a
  volume is chosen. Not Now installs nothing; what Megler installs by itself
  (Google Play) then waits and the Library says why, and the next install by
  hand asks again. With one volume nothing is asked: there is nothing to choose.
  The question comes again when the volume chosen is gone for another (a card
  taken out and another put in); while the chosen card is merely not there and
  one volume is left, packages go to Megler's own volume, unasked.
- **Changed in Megler's Settings, Apps' Storage**: the volumes, each with its
  free space, how many of Megler's apps are on it, and which is chosen. Choosing
  another is confirmed ("Keep the Apps Here?") and remembered, and every package
  of Megler's apps that is elsewhere is moved there, one after another, by
  `PackageManager.MovePackageToVolumeAsync` (which closes the app, and takes its
  private files along). "Move N Apps Here" is there while some are still
  elsewhere: Windows refused a move, or an app was moved by the phone's Settings.
  There is no setting for one app.
- **An install names the volume**: a new package is added on it
  (`AddPackageAsync` with the volume). A package that is installed on another
  volume is updated where it is, as Windows updates a package, and moved after;
  where Windows will not move it the install is done all the same, and the app's
  step and the log say where it is and what Windows said. Where the package goes
  in by the system's installer (`InstallationManager`, the way where Windows
  refuses Megler the deployment engine) no volume can be named: Windows puts it
  where it saves new apps, and it is moved after if Megler may.
- **What is kept there, and what is not.** A package and its private files (its
  LocalState: the app's own data) are on the volume chosen. The apps' APKs,
  Android's files, Google's apps' files and the apps' shared storage are in
  Megler's shared folder (since 0.1.0.645 a package carries no APK), which
  Windows keeps in the user's own folder -- a phone's memory -- wherever the
  packages are. So the card takes less off the phone's memory than "everything
  on the card" suggests: some 11 MB of package for each app and what the app
  itself writes. The question and Settings say so. Moving the shared folder's
  content is not something a package can ask of Windows.
- **The log says it all**: the volumes with store path, mount point and name,
  which is Megler's own and which the apps are kept on, by whose choice; the
  question, its answer; for each install where the package was and where it is
  told to go; each move and what Windows said. A phone with a card that still
  puts a package elsewhere will say there what it was told and what it did.
- An Xbox has none of this (the console puts apps where it will), nor has an
  app's own package.

That the shared folder is one for the user, wherever a package is -- so that an
app on the memory card and Megler in the phone's memory, or the other way
round, have the same one -- is taken from Windows's own code and from one
phone:

- **The path.** `GetPublisherCacheFolder` (KernelBase.dll) makes it in
  `StateSpace::GetPublisherRootPath`: the user's Local AppData folder (the
  profile's shell folder "Local AppData", asked of the user and of nothing
  else), `\Publishers\`, the publisher's id; then `\` and the folder's name.
  Nothing of the package's volume enters -- unlike the package's own state
  folders (`GetStateRootPathInternal`), which is where a card's
  `<drive>:\WpSystem\...\AppData\Local\Packages` comes from. Read so in the
  disassembly of a PC's KernelBase (10.0.26300, with its symbols) and of a
  Lumia 650's own (10.0.15063.297, ARM, taken out of the phone's flash image;
  no symbols: found by the export and the string `\Publishers\`, the profile
  helper called with 6, which is its case for "Local AppData"). Windows 10
  Mobile 15254 is of that line of code. So on a phone the folder is
  `C:\Data\Users\DefApps\AppData\Local\Publishers\<publisher id>\shared`
  for Megler in the phone's memory and for an app on the card alike.
- **Who may open it** is not the path's matter: the folder carries entries for
  the publisher's packages, which Windows's deployment puts there when a
  package that declares the folder is registered (on a PC: capability SIDs
  with full control, inherited by what is in it). A package's volume has no
  part in what its token holds; the phone's deployment code was not read.
- **One phone.** That user's Google Play Store, on another volume than its
  Megler, found in its shared folder what Megler had put there (its logs,
  which are written there, name the files it opened).
- **Megler's own code** takes nothing for granted of where an app's package
  is: what passes between Megler and an app goes through the shared folder
  by copies (an APK handed over in `incoming\`, an app's files handed over in
  `handover\`, the logs' mirror), and every rename of the shell's is within
  one folder. An app's renames between its private files (the card) and the
  shared storage (the phone's memory) are told EXDEV, as Android tells them
  between `/data` and `/sdcard`.

It is still not run on a phone with a card by us. What to look at there: the
app's log line `storage: the install folder on D: (...), LocalState on D:, the
shared folder on C: (...)`, and that the app opens instead of saying what it
lacks. What an app on the card has that one in the phone's memory has not is
its private files on the card's file system (above: "A memory card's file
system"), wherever Megler is.

*Tried* on a PC (0.1.0.697, a build for this, x64): the flag `test-second-volume`
(Megler's LocalState\flags) adds a pretend second package volume, `T:\WindowsApps`
(desktop Windows and a phone alike; it has no volume of Windows's behind it, so a
move to it is refused with those words and an install on it goes where Windows
puts it). With it: the question before the first install, with both volumes; Not
Now, and the next install asking again; a volume chosen, the install going on,
the package updated where it was and the move asked for; Settings' Apps' Storage
with the volumes, the count of apps and "Move 6 Apps Here"; the other volume
chosen there through "Keep the Apps Here?"; and one volume alone without the
flag. *Not tried*, for want of a phone with a card at this PC: any of it on
Windows 10 Mobile -- what its volumes are called, whether `AddPackageAsync` puts a
new package on the card when told, whether `MovePackageToVolumeAsync` is granted
to Megler there and how long a move of Google Play services takes, and that an
app on the card with Megler in the phone's memory (and the other way round)
starts.

*Proven* on a PC (`tools/build-tests.sh win`, `mg_shell_tests`): the volume
chosen for a PC's, a phone's and a phone-with-a-card's volumes; which volume the
apps are kept on and whether the user is asked (nothing chosen, a volume chosen,
one volume, the chosen card gone or not there, another card, volumes without
names, none listed) and what the volumes are called on a phone and a PC; paths that are not
absolute refused and no drive's root removed; what an app's own package finds
missing and says; what Megler says of itself on the card; the copies made by
reading and writing where CopyFile2 is refused, and compared through the cache
where uncached reads are, each said once (`files::testing`); and
`tools/log-mirror-test.sh`, a copy's time kept to two seconds. *Not known* until a
phone with a card is tried: what its package volumes' store paths and mount
points are (the log line above says them); and whether the deployment engine
reads a package that Megler on the card made in its LocalState there, which is
encrypted for Megler.

What a user with a memory card does: install Megler where they like, answer the
question at the first install, and change the answer in Megler's Settings, Apps'
Storage, which moves the apps. An app of Megler's that says it cannot start is
moved where Megler is the same way, or installed again from its page in Megler's
Library (Install Again, or Update All after an update of Megler). Save All Logs
shows each package's drive (its summary's `Megler's packages` and `Folders`), and
Megler's log the volumes, the choice, and where each install and move went.

### A link to the card: the flag `probe-card` (2026-12-14)

A user with a card could not install Minion Rush: copying its APK into the shared
folder ended with error 112, C: being full, though the card had room. Everything
an app's own package reads is in the shared folder, on C:: its APK
(`apks\<identity>\<token>`), Android's files (`android\<build>`), and /sdcard
with each app's `Android/data` and `obb` (`<shared>\sdcard`,
`<shared>\apps\<package>\sdcard`). The card's FAT32 or exFAT can hold no link,
but a link in the shared folder, on C:'s NTFS, may lead to it. Whether Windows
lets Megler make one, and lets an app's package through it, can be learned only
on a phone, so this is a probe and changes nothing (`shell/CardProbe.h`).

The flag goes in Megler's flags (`Pictures\Megler\diag\megler\flags\probe-card`,
or `tools/phone-flags.py`) and, for the second half, in one app's
(`Pictures\Megler\diag\<package>\flags\probe-card`). Start Megler, then the app,
then Megler again (it lists what the app wrote on the card). Each step is one
line, `card probe: <step>: ok` or `card probe: <step>: failed (error N)`, N
being GetLastError's number or the HRESULT:

- **The drives** (Megler): `card probe: volume D:\: removable, exFAT, serial ...,
  ... free of ...`; `package volume N` (FindPackageVolumes); `removable device
  N` (KnownFolders.RemovableDevices, whose folders are the broker's view of the
  card).
- **The card** (Megler, each drive but C: that is removable or fixed): `D: make
  D:\Megler-probe (plain)`, `D: write ...\probe.apk (plain)`, `D: read back
  probe.apk (plain)` are the plain file functions (Win32, what the core's file
  layer uses); `D: make ... (Windows.Storage)`, `D: probe-broker.apk
  (Windows.Storage) write` and `read back` are the broker that Megler's
  `removableStorage` capability opens the card to. The broker shows Megler only
  the file types it declares (.apk, .apks, .xapk, .apkm), so every probe file is
  an `.apk`, though none is one.
- **The links** (Megler, in `<shared>\cardprobe`): `D: symlink
  ...\symlink-D -> D:\Megler-probe (unprivileged)` (CreateSymbolicLinkW with
  SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE; after a refusal, `(plain flags)`
  without it) and `D: junction ...\junction-D -> D:\Megler-probe` (an empty
  directory made a mount point, FSCTL_SET_REPARSE_POINT). For each one made:
  `where the symlink leads`, `read probe.apk through the symlink`, `write
  through-symlink-megler.apk through the symlink`, and `... is on the card`;
  the same for the junction. `D: summary` says it all in one line.
- **What the apps read**: `<shared>\cardprobe\megler.txt` has each drive's probe
  folder, links and results.
- **An app's side** (its own package): `D: read D:\Megler-probe\probe.apk
  (plain)` and `write ...\app-<package>-plain.apk (plain)` by the card's own
  path; `(symlink)` and `(junction)` the same through the links, after `where
  the ... leads`; and `D: summary for <package>`. Megler's next probe lists the
  files there (`D: list D:\Megler-probe (plain)` or `(Windows.Storage)`).

What would make the feature possible: the junction or the symlink made by
Megler, and the app's reads and writes through it ok. The app's plain path to
the card is likely refused: an app's own package declares no `removableStorage`
(`core/src/appx/mg_appx_manifest.c` takes it out of every app's manifest, for
an app declares no file types), and even with it the plain file functions may
need the broker. Nothing but the probe's folders is left behind
(`<drive>:\Megler-probe`, `<shared>\cardprobe`); the links are made anew at
each of Megler's probes, taken away as links (RemoveDirectoryW never follows
one). Not yet run on a phone (written 2026-12-14, compiled for ARM and x64 only).

## What follows (not done yet)

- What is left of Megler in each package, some 12 MB (`Megler.exe`, ANGLE, the
  C++ runtime's DLLs, the shell's fonts; and Mesa's freedreno, 20 MB more, in the
  package of an app that draws with it), is each package's own: a process
  loads code from its own package alone, another package's install folder
  cannot be read, and a framework package of one's own is not to be had.
- How apps reach one another (Android's intents to another app, "share", "open
  with", content providers): within one process that is calls inside Megler;
  between packages it needs a way of its own (protocol activation, app services).
