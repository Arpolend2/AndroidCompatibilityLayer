# Start here: what a device needs before Megler runs an app

One page for the steps before the first Android app can run, each device's in order, and what Windows says when one of
them is missing. The details are in [README.md](../README.md) ("On the phone"), [PER-APP-PACKAGES.md](PER-APP-PACKAGES.md),
[DESKTOP.md](DESKTOP.md), [XBOX.md](XBOX.md) and [RT.md](RT.md). The packages are on
[the latest release](https://github.com/Computershik73/megler-w10m/releases/latest): pick the one for your device by its
name ([RELEASES.md](RELEASES.md), "The packages' names"), and take `Megler.cer` from the same release.

## A phone (Windows 10 Mobile, `Megler_<version>_ARM.appx`; `_ARM64` on the Lumia 950 and 950 XL's ARM64 builds)

1. **Developer mode**: Settings › Update & security › For developers › Developer mode.
2. **The interop unlock, the capability part included**: in Interop Tools › Unlock, turn on the interop unlock, then
   **Interop/Cap Unlock** and **New Capability Engine Unlock**, and **restart the phone**. Without the basic unlock no
   Android code runs (Windows grants no `codeGeneration`); without the capability part, or before the restart, Windows
   refuses every package Megler installs -- the apps' and its own updates -- with `0x80070005` (access denied).
3. **`Megler.cer`**: open it on the phone (the file manager hands it to Windows's certificate installer) and install it.
4. **The package**: open `Megler_<version>_ARM.appx` in the phone's file manager (Windows's App Installer), or install it
   from a PC through the phone's Device Portal.
5. In Megler, **Device › Probe** says what this phone allows. From then on Megler updates itself (Settings › Updates).

## A PC (Windows 10 or 11: `_x64`, `_x86` or `_ARM64`; Windows RT's 15035: `_RT_ARM`)

1. **Developer mode** (or Sideload apps): Settings › Update & security › For developers (Windows 11: Settings › System ›
   For developers).
2. **`Megler.cer` trusted for the machine**, once, as an administrator -- in PowerShell:
   `Import-Certificate -FilePath .\Megler.cer -CertStoreLocation Cert:\LocalMachine\TrustedPeople` (or open the file,
   Install Certificate, Local Machine, Trusted People). Until then Windows refuses the package with `0x800b0109`.
3. **The package**: open the `.appx` (App Installer), or `Add-AppxPackage .\Megler_<version>_x64.appx` in PowerShell.
4. **The apps' certificate**, the first time Megler installs an app of its own (Google Play services and Play Store at its
   first start): Megler signs the apps' packages with a certificate it makes on this PC, `LocalState\signing\MeglerApps.cer`,
   and Windows refuses them with `0x800b0109` until it is trusted too. The app's page offers **Copy the Command** (the same
   `Import-Certificate` line for it, for PowerShell as administrator) and **Show the Certificate**; Google Play's installs
   wait meanwhile, and the Library says so.

## An Xbox (`_Xbox_x64`)

Developer Mode (the Xbox Dev Mode app), the Device Portal on, and Megler let reach the console's own address once after
each start of the console: [XBOX.md](XBOX.md), "On the console", says how. The package goes in through the Device Portal
from a PC.

## What a code means

| Code | Where | What is missing |
|---|---|---|
| `0x800b0109` | installing Megler, or an app's package on a PC | the certificate: `Megler.cer` (Megler's own package), `MeglerApps.cer` (the apps' packages on a PC) |
| `0x80070005` | a phone, every install Megler makes | the capability part of the interop unlock, or the restart after it; Megler then says so on the app's page and in the Library |
| `0x80073D11` | a phone | its limit of developer's packages (20): Megler installs as the Store does and uses the developer's way only where that is refused; uninstall developer-installed packages you do not need |
| `0x80073CFB` | an app's package | a package of the same version with other contents is installed: Update All makes it again with a version of its own |
| error 112 | copying Android's files to the shared folder | the drive is full (`ERROR_DISK_FULL`): free space on the drive Megler's shared folder is on |

Everything Megler can check once it runs, it checks and says in its own words: no code generation, installs refused for
access, an untrusted certificate (with Open the Certificate, Copy the Command). What it cannot check is what comes before
it runs at all -- developer mode, the unlock for its own install, `Megler.cer` -- because Windows does not install or
start it without them: those are the steps above, and the code Windows's App Installer shows says which one.
