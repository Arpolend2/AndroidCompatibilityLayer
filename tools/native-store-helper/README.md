# Native Store helper

This Android-runtime helper provides account-free Google Play search and delivery for the
manager's native Aurora UI. It uses `gplayapi` 4.0.1, licensed under GPL-3.0-or-later.
The catalog initially displays Google Play's top free application chart for the current locale.
The unmodified upstream source and license are available at:

- https://gitlab.com/AuroraOSS/gplayapi/-/tree/4.0.1
- https://gitlab.com/AuroraOSS/gplayapi/-/raw/4.0.1/LICENSE

The manager's CMake build invokes Gradle to build and package the helper APK.
Build with Gradle 9.5.0 or newer, Java 21, and Android SDK Platform 36 installed:

```text
gradle :app:assembleRelease
```

The manager and helper exchange atomic JSON files under the helper's external-files
directory. The helper returns complete `.apks` archives, or `.xapk` archives when Play
provides OBB expansions. Every downloaded file is checked against Play's size and hash
metadata. Play API availability and anonymous delivery remain service-dependent.
Catalog browsing and update checks use separate request channels so they can run
while an app is downloading. The popular-app list is cached until the manager exits;
an explicit refresh requests it again.
Starting a search cancels an in-progress popular-app request without interrupting
downloads or update checks.
The library's manual update check compares valid local version codes with the Play
API. Apps without a usable local or remote version are reported as unchecked.
Package and version matching does not establish APK signing compatibility.
Updates replace the shared APK set without rebuilding the standalone RPM.
Store downloads and update downloads can be paused or cancelled before import. Pause requests are
observed between network operations and reads, not during a blocking call. If
the server closes an idle connection, resuming a partial file requires HTTP
Range support; otherwise the update fails without replacing the installed APK.
