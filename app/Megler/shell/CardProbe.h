// The flag probe-card: what a memory card lets Megler and an app's own package do, asked on the phone itself, for the
// question whether what now fills the phone's memory -- the shared folder's APKs (apks\<identity>\<token>), Android's
// files (android\<build>) and each app's /sdcard (<shared>\sdcard, <shared>\apps\<package>\sdcard) -- could be on the card
// instead. The shared folder is the user's Local AppData on C: wherever the packages are (docs/PER-APP-PACKAGES.md, "One
// place for the apps"), and a user with a card could not install Minion Rush for C: being full (error 112 copying the
// APK). A card is FAT32 or exFAT as a rule, where no link can be made; but a link in the shared folder, on C:'s NTFS, may
// lead to it -- if Windows lets an app container make one, and lets the publisher's other packages through it. Nothing of
// that can be known on a PC: this is a probe, not the feature, and it changes nothing of how Megler keeps anything.
//
// In Megler's own package, with the flag in its LocalState\flags (Pictures\Megler\diag\megler\flags\probe-card, or
// tools/phone-flags.py), once a start, on a thread of its own:
//   1. the drives -- GetLogicalDriveStrings (else every letter GetDriveType knows), each one's type, file system, serial
//      number and free space -- and Windows's package volumes (FindPackageVolumes) and KnownFolders.RemovableDevices;
//   2. on each drive but C: that is removable or fixed: <drive>:\Megler-probe made, probe.apk written there and read back
//      by the plain file functions; and the same through Windows.Storage (StorageFolder.GetFolderFromPathAsync, the broker
//      Megler's removableStorage capability opens the card to), whose files are only those of the types Megler declares --
//      so every probe file is an .apk, though none is one; what the folder held already (an app's files from its last
//      probe) is listed first;
//   3. in <shared>\cardprobe, for each such drive, a directory symbolic link symlink-<letter> (CreateSymbolicLinkW,
//      unprivileged first) and a junction junction-<letter> (an empty directory made a mount point by
//      FSCTL_SET_REPARSE_POINT) to <drive>:\Megler-probe; where each leads (GetFinalPathNameByHandle); probe.apk read
//      through each, and a file written through each that is then looked for on the card;
//   4. <shared>\cardprobe\megler.txt: each drive's probe folder, links and results, for the apps' side.
// In an app's own package, with the flag in that app's flags, at its start:
//   5. probe.apk read on the card by its plain path, and a file written there;
//   6. the same through each link megler.txt names;
//   7. a line that says which of these worked.
// Every step is one line of the shell's log, "card probe: <step>: ok" or "card probe: <step>: failed (error N)" with
// GetLastError's number or the HRESULT; nothing is retried, nothing throws out of the probe, and nothing is left but the
// probe's folders (<drive>:\Megler-probe, <shared>\cardprobe: the links in it are made anew at each of Megler's probes).
#pragma once

namespace megler::app::cardProbe {

/// Under the flag probe-card: the probe of Megler's package (steps 1-4) or of an app's own (5-7), on a thread of its own,
/// once a run; nothing without the flag. From OnLaunched, after picturesDiag::start (the probe waits for its flags).
void start();

} // namespace megler::app::cardProbe
