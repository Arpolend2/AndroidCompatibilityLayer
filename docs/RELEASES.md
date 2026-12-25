# Releases, and how Megler updates itself from them

Megler's releases are on GitHub: <https://github.com/Computershik73/megler-w10m/releases>. Since 0.1.0.638 Megler
updates itself from them over the air (`app/Megler/ui/Ota.cpp`): it asks GitHub's API for the releases when it starts and
while it is open, at most once an hour (Settings › Updates: at start, or only when asked; Check Now), and offers the newest that has a
package for it. Taken, the package is downloaded into `LocalState\update`, its size and its SHA-256 checked against what
GitHub says of the asset, and installed as an update copied to `Pictures\Megler` is: Windows's deployment engine (on an
Xbox, the console's Device Portal) closes Megler and installs the new one, and Megler is opened again. While it comes, a
dialog (and, hidden, a card in the Library) says how far it is, how fast it comes and how long it has left. A download
that breaks off or is stopped keeps what had come (`LocalState\update\<file>.part`) and goes on from there with an HTTP
`Range`, which the assets answer after the redirect to GitHub's CDN (206 and a `Content-Range`; one range a request):
asked again at once five times in a row where nothing comes, then on Try Again, Check Now or the next start
(`shell/HttpRange.h`, issue #105).

From the release after 0.1.0.885 on, the package is downloaded in part where Megler still has the package it was
installed from (issue #105; `app/Megler/shell/OwnDelta.h`): `LocalState\update\base` keeps the one the OTA downloaded (moved there at the next start,
once it is installed; not where less than 1 GB of the disk would be left), or the one fetched with the browser; a package
copied to `Pictures\Megler` over USB serves where it is. Megler reads the new asset's central directory and its
`AppxBlockMap.xml` with HTTP Range requests (GitHub's assets answer one range a request, 206, also after the redirect to
its CDN; `bytes=-N` and several ranges at once are refused), copies every entry of the same CRC-32, sizes and compression
from the base, and of a file that changed every 64 KB block the base has (same SHA-256, compressed size and place), makes
the local headers and data descriptors from the central directory (where the base's are made so to the byte; else they
are downloaded), downloads the rest in few requests (pieces less than 64 KB apart are one), and writes the new package in
its own layout, byte for byte; its SHA-256 is computed as it is written and must be GitHub's. Anything else -- no base, no
SHA-256 from GitHub, more than 70% of it to download, a request that fails, a SHA-256 that differs (a base with a byte
gone wrong) -- and the whole package is downloaded as before, going on from its `.part` as above. The dialog says what is downloaded of the whole ("10.1 MB
of the package's 378 MB"), then that the package is put together; the log has a line with the numbers. Between 0.1.0.884
and 885 that is 10.1 MB of 378 MB for ARM and RT_ARM, about 19 MB of 382 to 446 MB for ARM64, x64, x86 and Xbox_x64 (MB as
Megler counts them, 2^20 bytes). Nothing changes in how releases are published.

Where that download is too slow, the package can be fetched with the browser: **In Browser** (in the offer, in the
download's dialog and in a failed download's; not on an Xbox) shows the asset's own direct link --
`https://github.com/Computershik73/megler-w10m/releases/download/v<version>/Megler_<version>_<suffix>.appx`, which a
browser saves as a file, not the release's page --, opens it in the browser (Download) or copies it (Copy Link), and says
where the file is to be put: the folder `Megler` in Pictures (on a phone `This device › Pictures › Megler`, or the memory
card's). From then on Megler's own download gives way, and Megler looks there every ten seconds for two hours, and at
every start: once the file is whole and of the size GitHub says, Windows is asked to install it. Windows checks the
package's signature as it installs it; the SHA-256 is not compared on this way. `LocalState\update-browser.txt` keeps
which version is fetched so; once that Megler is installed, its file is removed from `Pictures\Megler`.

`Pictures\Megler` takes the package of this Megler's own Windows and processor, by the same name as the release's asset
(a browser's second download, `Megler_<version>_<suffix> (1).appx`, too); `Megler.cer` beside it is needed on an Xbox
alone. A file that does not end as a whole package does -- still being copied, or cut short -- is not tried, and the
Library says so.

For a test, the flag `LocalState\flags\ota-again` has the newest release offered though it is not newer than the Megler
that asks, so that what follows an offer can be tried without a release made for it (all but the end of the browser's
way: a file in `Pictures\Megler` that is not newer than the Megler that finds it is not installed).

A test phone that should not have every app's package made again by each new Megler gets the testers' list first, over
USB: `powershell -File tools/phone-update-list.ps1 <android package>...` writes `Pictures\Megler\diag\update-after.txt`,
and the new Megler updates by itself only the outdated apps it names (docs/PER-APP-PACKAGES.md, "which apps it updates by
itself"; `-Show` says what the phone's list names, `-Clear` takes it away). Write it before copying the appx: Megler reads
it at its start and decides once for each version.

Megler finds its package by name alone, so every release keeps to these rules.

## The packages' names

One release is one version, `vX.Y.Z.N` (the tag) and `Megler X.Y.Z.N` (the title), not a draft and not a pre-release:
Megler takes neither. Its assets:

| Asset | For |
|---|---|
| `Megler_X.Y.Z.N_ARM.appx` | Windows 10 Mobile, 32-bit ARM: the phones (1703 and later) |
| `Megler_X.Y.Z.N_ARM64.appx` | desktop Windows 10 and 11 on 64-bit ARM, and Windows 10 Mobile's ARM64 builds (15254 on the Lumia 950 and 950 XL): one package, linked against SDK 15063's libraries |
| `Megler_X.Y.Z.N_x64.appx` | desktop Windows 10 and 11 on x64 |
| `Megler_X.Y.Z.N_x86.appx` | desktop Windows 10 and 11 on 32-bit x86 |
| `Megler_X.Y.Z.N_Xbox_x64.appx` | an Xbox One or Xbox Series X\|S in Developer Mode (`tools/build-appx.sh x64 --xbox`, docs/XBOX.md): Megler's own identity and publisher |
| `Megler_X.Y.Z.N_Xbox-Edge_x64.appx` | where the owner adds one: the same with Microsoft Edge's identity and Microsoft's publisher, for a USB mouse (`MEGLER_XBOX_EDGE_IDENTITY=1`, docs/XBOX.md, "Mouse support"); signed with its own certificate, not `Megler.cer`. Megler's own build never makes it |
| `Megler_X.Y.Z.N_RT_ARM.appx` | desktop Windows 10 on 32-bit ARM: build 15035 on Windows RT's tablets (Surface RT, Surface 2) and on Lumias ([RT.md](RT.md)) |
| `Megler_X.Y.Z.N_iOS.deb` | iOS 6 and later, jailbroken, 32-bit ARM: Cydia's package (`tools/build-ios.sh`, [IOS.md](IOS.md)) |
| `Megler.cer` | the certificate every package is signed with (the same one for all) |

- `_ARM.appx` is Windows 10 Mobile's alone. A 32-bit ARM package of any other Windows has its Windows in its name:
  `Megler_X.Y.Z.N_RT_ARM.appx` is desktop Windows 10 on 32-bit ARM, the build 15035 that Windows RT's tablets run (the
  phone's package with another manifest, which that Windows takes: `tools/build-appx.sh arm --rt` with the phone's
  options, on the release's number like every package of it -- app/Megler/build-number.txt at N-1 before the build --
  [RT.md](RT.md)). Any further Windows likewise: `Megler_X.Y.Z.N_<Windows>_<processor>.<ext>`. A 32-bit ARM
  phone takes `_ARM.appx` only, and never one of those.
- Which one a Megler takes: on a phone, `_ARM` (`_ARM64` on Windows 10 Mobile's ARM64 builds, whose Megler is the ARM64
  package); on desktop Windows, its own processor's, `_ARM64`, `_x64` or `_x86`; a
  32-bit ARM Megler on desktop Windows `_RT_ARM` where that Windows is a 32-bit ARM one (15035), `_ARM64` where it is an
  ARM64 one, which runs it (IsWow64Process2 says which; a Windows without it is older than 1709, the first on ARM64); on
  an Xbox (the device family `Windows.Xbox`), `_Xbox_x64`, which it installs through the console's Device Portal, and
  never the PC's `_x64`, whose manifest is not the Xbox's -- the desktop's x64 Megler on a console too, whose update makes
  it the Xbox's (the same identity); a Megler built with Microsoft Edge's identity `_Xbox-Edge_x64` alone, which no
  other Megler takes (`shell/OwnUpdate.h`, packageSuffix).
- `.msix` in place of `.appx` is taken too, for the day the desktop's packages are MSIX.
- Packages of other systems end otherwise, so that Windows' Megler, which takes only `Megler_X.Y.Z.N_<suffix>.appx` or
  `.msix` (`app/Megler/ui/Ota.cpp`, newestFor), never takes them: `_iOS.deb` (iOS), `_BB10.bar` (BlackBerry 10, whose
  Megler takes that one alone).
- A release need not have every package: a phone's Megler skips a release without `_ARM.appx` and takes the newest
  release that has one. Packages of one version for several Windows go into the one release of that version.
- An asset's name is exactly that: no other words in it, no copies with other names (`Megler_X.Y.Z.N_ARM (1).appx`).

## Google's apps in each package

Every package brings Google Play services, Google Play Store, Google Services Framework and microG
(`tools/build-appx.sh --bitgapps --gms --play-store --microg`), each package Google Play services of its own processor:
Megler runs no other processor's code, and Google's variant for a 64-bit processor has a few of its libraries for the
32-bit one only (docs/PER-APP-PACKAGES.md, "Google's APKs for each processor"). `tools/bitgapps-check.py` refuses
any other.

| Package | Google Play services (APKMirror's variant) |
|---|---|
| `_ARM` | armeabi-v7a, Android 9.0+, nodpi (`26.41.31 (100300-...)`, 264131009) |
| `_ARM64` | arm64-v8a + armeabi-v7a, Android 9.0+, nodpi (`100400`, 264131013) |
| `_x64` | x86 + x86_64, Android 7.0+, nodpi (`040800`, 264131008) |
| `_x86` | x86, Android 7.0+, nodpi (`040700`, 264131007) |

Google Play Store 53.7.23 (universal, Android 7.0+: 11 libraries of each processor), microG 0.3.17 (6 of each) and the
BiTGApps archive's Google Services Framework (no native code) are the same file in every package. The APKs are not in
the repository: whoever builds a release keeps them (the builds of 2026-11-07 took them from
`Downloads\megler-google-apks\<abi>` and `...\universal`), and checks each one's signer before it goes in: Google's
APKs `CN=Android, OU=Android, O=Google Inc.`, certificate SHA-256 `f0fd6c5b...2d60db83`; microG's `O=NOGAPPS Project`,
`9bd06727...d14165`.

Google's sign-in is a web page in Android's System WebView, so each package's Android root carries the WebView of its
processor: `tools/webview-fetch.sh` (32-bit ARM's) and `tools/webview-fetch.sh x86_64|x86|arm64-v8a` before the
builds; `tools/build-appx.sh` refuses Google's apps without it. (0.1.0.669's desktop packages had none, and Play Store's
Sign In came back at once on them.)

A phone that installed Google Play services from an earlier package's has it made from the later one at its next
Update All (`bundledApks::replacementFor`): a later version, or another variant of the same release with more of the
processor's libraries. An older one never replaces a later one.

## Publishing one

1. Merge the work branch into `megler` with a merge commit, check that the merged tree is the branch's, tag
   `vX.Y.Z.N` (annotated) and push both.
2. `gh release create vX.Y.Z.N --latest --title "Megler X.Y.Z.N" --notes-file <notes>` with each package under its name
   above and `Megler.cer`.
3. Compare the assets' SHA-256 digests (`gh release view vX.Y.Z.N --json assets`) with the files': Megler checks what it
   downloads against them, and refuses a package whose digest is not GitHub's.
4. The notes say which file is for which Windows and processor, and the SHA-256 of each.
5. The section the offer shows -- the notes' first `## What's new` heading down to the next `## ` heading, at most about
   700 characters of it, under the offer's own few lines -- is short: a few lines, the details under a heading of another
   name after it. Megler before 0.1.0.690 shows the offer in a dialog that does not scroll, and where its text is higher
   than the phone's screen its buttons are below the screen: no Update, no Later (699's notes, a user's report of
   2026-11-16). Since 690 the text scrolls and the buttons stay, and since 0.1.0.718 a `### ` sub-heading in it is shown
   as a line "Fixed:" rather than as written.
6. Each package's linker map is kept by its build as `build/maps/Megler_<version>_<ARCH>.map`, named as the package is
   (`_ARM`, `_ARM64`, `_x64`, `_x86`, `_RT_ARM`, `_Xbox_x64`), with what it was built as in the `.txt` beside it; before
   2026-12-01 there was one `Megler_<version>.map` a version, the last processor's. The compatibility reports' worker
   checks a crash's `Megler.exe+0x...` offsets against the map of the package that sent the report
   ([REPORTS.md](REPORTS.md)): make each package's map index with megler-reports/inbox's `tools/make-map-index.py`
   (`--map build/maps/Megler_<version>_<ARCH>.map`) and put it into megler-reports/logs as `maps/<version>/<arch>.json`.
