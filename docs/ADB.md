# adb for Megler's apps

The plan for Megler's own adb daemon, written before the code, and then what was built. The aim: a developer debugs an
Android app under Megler with the usual tools -- `adb devices`, `adb shell` with the commands developers use, `adb
logcat`, `adb push`/`pull`, `adb install`, `adb forward`/`reverse`, and in the end `adb jdwp` and Android Studio's
debugger -- over Wi-Fi and over USB, while at least one Android app is open.

## What a developer does

- **Turns it on as on a phone**, in Android's own Settings, which Megler carries (AOSP Settings 9, `com.android.settings`):
  System > About phone, Build number tapped seven times, then System > Developer options > USB debugging. Off until the
  user turns it on. The one switch covers both ways in, the network and IP over USB (Settings 9 has no "Wireless
  debugging"; that came with Android 11). Developer options' "Revoke USB debugging authorizations" forgets every
  computer allowed.
- **Learns where to connect.** The port is always 5555. The address is the phone's on its Wi-Fi: Windows' own Settings
  (Wi-Fi, the network's properties), or Android's Settings > About phone > Status > IP address where Megler's
  framework fills it in. Megler's shell will say it as well (phase 2: when the daemon begins to listen, a notice of the
  shell's with `adb connect <address>:5555`); meanwhile the log of the app says it ("adb: USB debugging is on: listening
  on port 5555").
- **Wi-Fi.** `adb connect <the phone's address>:5555`. The first time, Megler asks "Allow USB debugging?" with the key's
  fingerprint, as Android's SystemUI does: Always allow (the key kept, not asked about again, in any app), Allow once,
  or Don't allow.
- **USB, Windows 10 Mobile.** Once on the PC, as an administrator, an entry for IP over USB and a restart of its
  service (below); then `adb connect 127.0.0.1:5556`, or nothing at all with port 5555 (adb finds it as an emulator).
- **Desktop Windows.** `adb connect 127.0.0.1:5555` on the same PC (with Windows' loopback rule for packaged apps,
  below), or from another machine over the network.

## Why a daemon of Megler's own

Android's adbd is a Linux program: a `fork`ed `/system/bin/sh` behind a pty, `setuid` for `run-as`, a USB gadget
function, `/data/misc/adb`. None of it is there. A UWP app cannot add a USB function to the phone, start processes, or
run a shell. What is there is the core, in every Android app's process, with sockets, the guest's file system, the log,
the Java runtime and the app itself. So the daemon is part of the core, and every service is done by Megler.

It is native C (`core/src/adb`), not Java in the framework:

- JDWP must go on answering while the debugger has every Java thread suspended: a daemon of Java threads would be
  suspended with them. ART's own adbd connection (`adbconnection`) is native for that reason.
- It works for an app whose code is native (a game on NativeActivity, Unity) as for one in Java.
- The collector stops every thread to scan it (mg_dvm_gc.c); a daemon outside the heap neither waits for it nor adds to
  its roots, and a `push` of 200 MB makes no garbage.

What needs the framework (`am`, `pm`, `cmd`, `dumpsys`) is asked of Java through a native method the framework
registers (phase 2), on a thread attached for it, never holding the daemon's connection.

## The process model: one daemon among several app processes

Several Android apps can be open at once, each in its own Windows process: Megler, or the app's own package
(`MeglerApp.<package>`, docs/PER-APP-PACKAGES.md). What they all reach is the shared folder. So:

- **Every app process starts the daemon** at `megler_run` (run/mg_run.c), after the app's files are set up and before
  its driver starts. It listens only while USB debugging is on.
- **The switch is one for every process.** Android keeps Settings.Global in one store that every process reads, and
  tells a ContentObserver of any process of a change. Megler kept an app's settings in its own process, in memory
  (`android/provider/Settings.java`'s table), nothing shared and nothing told: Settings' switch would have been
  Settings' alone. So the phone's own switches -- `adb_enabled` and `development_settings_enabled` -- are kept in the
  apps folder every package of Megler's shares (`megler_run_config.apps_dir`, `defaults.ini`, name=value lines,
  written whole and renamed into place, the store of the phone's other settings too: JAVA.md, "The phone's settings"), read from there each time they are asked for, and written only by an app of the
  platform's own (Android's Settings: `megler.Native.platformApp`), any other app being refused as Android refuses it
  (SecurityException, WRITE_SECURE_SETTINGS). A write tells the writing process's observers and its daemon at once
  (`megler.Native.adbSettingsChanged`); the daemon of every other process looks at the file every half second (its size
  and time; a read only when they changed), and the observers of another process are told within half a second by the store's watcher
  that the first observer of one of those settings starts. Switched off, the port is let go and every connection ended.
- **One of them holds the port.** Each tries to listen on 5555 (Winsock refuses a second bind of a port without
  SO_REUSEADDR, which the daemon never sets; `SO_EXCLUSIVEADDRUSE` would also keep a process that sets it from taking the
  port: the host layer has no such option yet). The one whose bind succeeds is the *holder*; the others are *followers* and try again
  every two seconds, so when the holder's process ends (the user closed that app, Windows suspended and ended it) a
  follower takes the port within two seconds. adb's server reconnects to a device it was told to `connect` to, so the
  developer sees the device go `offline` and come back.
- **Each process says who it is** in `<shared>\adb\procs\<pid>.txt`: its Android package and process name, the guest
  pid, the loopback port of its own (below), its start time, and a secret of 32 random bytes; the file goes as the
  process ends (and a stale one -- the pid not answering on its port -- is removed by the holder). `ps` and `track-jdwp`
  list from these, `pidof <package>` reads them.
- **The others are reached through the holder.** Each follower listens on 127.0.0.1 on a port of the system's choosing,
  for the holder alone: the same adb protocol, its AUTH answered with the secret of its file (HMAC-SHA-256 of the
  follower's token) instead of an RSA key. The holder serves what is the phone's -- the shared storage, the apps' list,
  the files of every app's logs, `getprop`, `pm list` -- itself, and relays a stream that belongs to another process --
  `run-as <package>`, `jdwp:<pid>`, `am force-stop <package>`, the private files of an app (`/data/data/<package>`),
  `logcat --pid` of another -- by opening the same service on that process's port and passing the stream through. A
  stream relayed so keeps working when the holder changes only as long as the holder lives; adb's client opens a new one.
- **Where loopback between packages is refused**, the relay cannot be made. On desktop Windows an app container may not
  reach another one's loopback port unless it is exempted (below); on Windows 10 Mobile this is to be found out on a
  phone (`megler_net_check`'s loopback probe says it for one process). The fallback is a request in the shared folder,
  `<shared>\adb\requests\<pid>\<n>.req`, which the target's daemon picks up (it looks every 250 ms while a holder is
  there) and answers with a `.out` file it appends to: slow (a quarter of a second each way), but enough for `run-as`,
  `am` and `pm`; not for JDWP, whose relay then needs the developer to debug the app that holds the port (opening it
  first does that).

## Transports

### Wi-Fi and any network: TCP

The daemon listens on TCP 5555 of every interface (IPv6 `::` with V6ONLY off, so IPv4 too). The package has
`internetClientServer` and `privateNetworkClientServer`, which an app container needs to accept connections from the
network. adb's legacy TCP transport is plain: what goes over it is authenticated (below) but not encrypted, as with
Android's `adb tcpip`. Android 11's wireless debugging is the encrypted way (TLS, after `adb pair`): phase 4.

### USB on Windows 10 Mobile: IP over USB

A UWP app cannot be a USB function. But the PC and the phone already talk TCP over USB: Windows Phone's IP over USB
(`IpOverUsbSvc`, "Windows Phone IP over USB Transport", installed with the Windows SDK's phone tools), which is how
`127.0.0.1:10080` on the PC reaches the phone's Device Portal. Its tunnels are entries of the registry on the PC, each
a local port on the PC and a destination on the phone, read from the 32-bit view (on this PC, 2026-11-22, the portal's
`Web` entry and a user's own `Ssh` entry are under `WOW6432Node` alone; the 64-bit view has only the SDK's own):

    HKLM\SOFTWARE\WOW6432Node\Microsoft\IpOverUsbSdk\Web     LocalAddress 127.0.0.1  LocalPort 10080  DestinationAddress 127.0.0.1  DestinationPort 80
    HKLM\SOFTWARE\WOW6432Node\Microsoft\IpOverUsbSdk\Ssh     LocalAddress 127.0.0.1  LocalPort 1022   DestinationAddress 127.0.0.1  DestinationPort 22

So the developer adds one more, once, as an administrator, and restarts the service:

    reg add HKLM\SOFTWARE\WOW6432Node\Microsoft\IpOverUsbSdk\MeglerAdb /v LocalAddress /t REG_SZ /d 127.0.0.1
    reg add HKLM\SOFTWARE\WOW6432Node\Microsoft\IpOverUsbSdk\MeglerAdb /v LocalPort /t REG_DWORD /d 5556
    reg add HKLM\SOFTWARE\WOW6432Node\Microsoft\IpOverUsbSdk\MeglerAdb /v DestinationAddress /t REG_SZ /d 127.0.0.1
    reg add HKLM\SOFTWARE\WOW6432Node\Microsoft\IpOverUsbSdk\MeglerAdb /v DestinationPort /t REG_DWORD /d 5555
    net stop IpOverUsbSvc && net start IpOverUsbSvc
    adb connect 127.0.0.1:5556

(LocalPort 5555 would have adb's server find the tunnel by itself, as `emulator-5554`: it looks at the odd ports from
5555 to 5585 of 127.0.0.1 for emulators. 5556 keeps it apart from a real emulator. Megler can write a `.reg` file with
this into Documents for the user, phase 2.)

On the phone, IP over USB makes the connection to `127.0.0.1:5555` itself. What is not known yet, and needs the phone:
whether a connection from the phone's IP-over-USB service to an app container's listening socket on loopback is let
through. The signs: an app on the phone reaches the portal on 127.0.0.1 (Megler installs through it, PER-APP-PACKAGES),
so outgoing loopback is not refused there as it is on the desktop; but a connection to a closed loopback port goes
unanswered for two minutes there (ARCHITECTURE.md, "The network"), which is a filter's way, not the stack's. The test:
the daemon on with `usb`, the entry above, `adb connect 127.0.0.1:5556` from the PC. If it is refused, there is no USB
way for a UWP app, and Wi-Fi is the way (the phone and the PC on one network; the phone's own hotspot with the PC on it
works too).

### Desktop Windows

Megler on a PC is a packaged app as well, in an app container, and Windows keeps other processes' loopback connections
from it unless the package is exempted. `CheckNetIsolation.exe LoopbackExempt -a -n=Megler_7p434m16tbgc6` (as an
administrator, once) exempts it for its own connections out, which docs/XBOX.md uses; for connections *in* (adb.exe to
Megler's 5555) Windows wants `CheckNetIsolation.exe LoopbackExempt -is -n=<family>` running meanwhile, which is a
debugging tool's way. Whether the first suffices for a server on this Windows is to be tried with an installed
package (not done here: no package in this round). Each of Megler's packages is a container of its own, and the port
may be held by any app's (MeglerApp.<package>_7p434m16tbgc6 as well as Megler_7p434m16tbgc6): each needs it. On this
PC (2026-11-22) Megler 0.1.0.699 and six apps' packages are installed and none is exempted. Connections from another
machine on the network are not loopback and need nothing of this, only Windows Firewall's question, which Windows asks
the first time the app listens. The tests' own program is no app container, and adb.exe reaches it on 127.0.0.1 with
nothing (below, "What was built").

## Authorization

No service is given before the host is authorized, and nothing listens unless the user turned USB debugging on.

- **adb's RSA keys** (the way of `adb connect` and of USB). After the host's `CNXN` the daemon sends `AUTH TOKEN` with
  20 random bytes (`mg_random`); the host signs it with its key (`~/.android/adbkey`, RSA 2048) and sends `AUTH
  SIGNATURE`; the daemon checks the signature, PKCS#1 v1.5 with SHA-1's DigestInfo around the token, against each key
  it keeps, and sends its own `CNXN` when one fits. When none does, it sends a new token; the host, out of keys, sends
  `AUTH RSAPUBLICKEY` with its public key (adb's own format: the modulus' length in words, n0inv, the modulus, R^2 mod
  n, the exponent, little-endian words, in base64, then " user@host"). The daemon asks the user, once at a time, with
  the key's fingerprint (MD5 of the decoded key, as Android shows it). Nothing is asked again for the same key within a
  connection; a key not allowed leaves the connection unauthorized (adb says so).
- **Where the keys are**: `<shared>\adb\adb_keys` (the shared storage's folder, `megler_config.storage_dir`), one line
  each as Android's `/data/misc/adb/adb_keys`, shared by every Megler package, so a key allowed in one app is allowed in
  all. That folder outside `sdcard` is no guest path: an app's Java code cannot reach it through the file system. (An
  app's native code runs in the same process as the core and could reach anything the process can; Megler does not
  defend against the app it runs.)
- **The question** is Megler's, as Android's is SystemUI's: `megler_system_host.adb_key` (megler.h), which the shell
  answers with its own dialog over the app (`systemHost::askUser`, as Megler's permission questions are asked; shell's
  player/SystemHost.cpp, adbKeyThunk): "Allow USB debugging?", "The computer's RSA key fingerprint is: AB:CD:...", the
  name the computer gave, and three buttons for Android's dialog and its check box -- Always allow (kept), Allow once
  (this connection), Don't allow. It waits on a thread of the daemon's. With no shell to ask the key is refused.
- **Revoking**: Developer options' "Revoke USB debugging authorizations" (shown where `ro.adb.secure` is 1, which Megler
  says) calls `IUsbManager.clearUsbDebuggingKeys` through the service manager (Settings 9's
  ClearAdbKeysPreferenceController); Megler answers that interface in the process of a platform app
  (`megler.PlatformInterfaces.Usb`, and Android 11's `IAdbManager.clearDebuggingKeys` likewise), which has the core forget
  the keys and end every connection (`mg_adbd_clear_keys`); each computer is asked about again as it comes back.
- **Rate**: a host whose signatures fail more than three times waits a second before each next token, as adbd does.
- **Wireless pairing** (Android 11: `adb pair <ip>:<port> <code>`, SPAKE2 over the code Megler shows, then TLS 1.3 with
  the host's certificate kept; `STLS` after `CNXN` on the transport): the encrypted way, and the only one a host with
  only a pairing record knows. It needs SPAKE2 (BoringSSL's, which Android 9's libcrypto does not have) and a TLS 1.3
  server with client certificates. Phase 4; the RSA way works with every adb since 4.2.2.

## The protocol

From AOSP's `packages/modules/adb` documents (protocol.txt, SERVICES.TXT, SYNC.TXT, shell_v2's header), Apache-2.0;
the code here is Megler's own, written from those descriptions.

- Messages: six little-endian words (command, arg0, arg1, length, checksum, command ^ 0xffffffff) and the payload.
  Version `0x01000001` (the checksum not checked, and sent as the sum of the bytes only to a host of `0x01000000`).
  The payload limit is the smaller of the host's and ours (256 KB here: a phone's memory).
- `CNXN`: the banner `device::ro.product.name=<name>;ro.product.model=<model>;ro.product.device=<device>;features=...`
  from the system properties the app sees, so `adb devices -l` shows what Build says.
- Streams: `OPEN` (the host's id, the service name), `OKAY` (ours, theirs: opened, or ready for the next write), `WRTE`
  (one write in flight each way, the next only after its `OKAY`: adb's flow control), `CLSE`. A stream's service runs
  on a thread of its own; the connection's reader thread only hands payloads over and never waits for a service. A
  write to the host waits for its `OKAY`.
- Features by phase: phase 1 `shell_v2,stat_v2,ls_v2,fixed_push_mkdir`; phase 2 adds `cmd,abb,abb_exec`
  (`adb install` streams through `cmd package install` or `abb_exec:package`; without them adb pushes the APK to
  /data/local/tmp and runs `pm install`), `fixed_push_symlink_timestamp,sendrecv_v2,track_app`; `delayed_ack` and
  compression later.

## Services by phase

### Phase 1 (this round)

- The transport: TCP on port 5555 of every interface, in every app's process while USB debugging is on, the holder
  chosen by the bind and a follower taking over within two seconds; RSA key authorization with Megler's question
  (Always allow, Allow once, Don't allow) and Developer options' revoking; the banner from the system properties;
  features `shell_v2,stat_v2,ls_v2,fixed_push_mkdir`.
- `shell:` and `shell,v2,raw:`/`shell,v2,pty:` (shell_v2: stdin, stdout, stderr, the exit status; the window's size read
  past), and `exec:` (`adb exec-out`): Megler's own little shell -- commands joined by `;`, `&&`, `||` and `|` (what a
  command writes is the next one's input, whole), words quoted as sh quotes them, `$?`, `>`, `>>`, `<`, `2>&1`,
  `2>/dev/null`, assignments and `export` taken and forgotten, `exec`. Interactive `adb shell` echoes what is typed, takes
  backspace, Ctrl-C and Ctrl-D, and prompts `<device>:<folder> $ `.
- Commands: `echo`, `true`, `false`, `exit`, `id`, `whoami`, `pwd`, `cd`, `uname [-a -m -r]`, `getprop [name [default]]`,
  `setprop` (refused, as to an app), `ls [-l -a -d]`, `cat`, `ps`, `pidof`, `mkdir [-p]`, `rm [-r -f]`, `rmdir`, `mv`,
  `touch`, `date`, `sleep`, `grep [-i -v -c]` (a string, as -F), `wc [-l]`, `head`/`tail [-n N]`, `which`, `help`,
  `logcat`, `pm list packages [-f] [filter]`, `pm path <package>`, `pm install [-r] <file>` (below). `am`, `cmd`, `dumpsys`, `input`, `run-as` and
  `screencap` say they are phase 2's. An unknown one says `<name>: inaccessible or not found` with status 127, as
  Android's sh does.
- `logcat`: a ring of the process's last 4096 lines, kept from the first time debugging is on in the process, filled
  from the core's log (`mg_log_set_tap`: every line of every level, so an app's native Log.d too, which the core's log
  drops); Android's `X/Tag: text` lines with their letter and tag, the pieces after the first of a long one (a stack
  trace) with its, the core's own lines tagged by their first word (`dvm`, `network`, `adb`); `-d`, `-c`, `-t N`, `-s`,
  `-v brief|threadtime|time|tag|raw|process`, filters `Tag:L` and `*:S`, and following while the host keeps the stream
  (the plain `adb logcat`); into a pipe what there is, as `-d`.
- `sync:`: `STAT`, `STA2`/`LST2`, `LIST`/`LIS2` (with "." and ".." as adbd sends them), `SEND` (push: its folders
  made, its time set, a failure said after all of it is read, as adbd does), `RECV` (pull) in pieces of 64 KB, `QUIT`,
  on the guest's paths as the app sees them (`/sdcard`, `/data/data/<package>`, `/data/local/tmp`, the app's own).
- `tcp:<port>` (`adb forward tcp:X tcp:Y`): a connection to the phone's 127.0.0.1:Y, both ways.
- An unknown service is closed at once, as adbd closes it (`CLSE` with no id of ours), and adb says so.

- `adb install`: with no `cmd` feature adb pushes the APK to /data/local/tmp and runs `pm install`, which hands it to
  Megler's installer as an app hands one (`megler_system_host.install_apk`) and waits -- up to twenty minutes, a phone
  making the app's package -- for the phone's apps (apps.txt) to have it at the APK's version ("Success"), or for the
  installer's word in installs/<name>.txt ("Failure [INSTALL_FAILED_...: why]"); an APK of the version there already is
  taken as installed once ten seconds pass with no failure said. Split APKs (`install-multiple`) are phase 2's.

Not in phase 1: `localabstract:` (the WebView's DevTools socket: the layer's AF_UNIX sockets are guest descriptors, phase
2), `adb install-multiple` and the streamed install of `cmd package`, the other processes (phase 2).

Size: about 3500 lines of C (core/src/adb) and 850 of its tests, and 150 of Java for the switch; done in this round.

### Phase 2: the phone's commands and the other processes (about 2 weeks)

- The relay to followers (loopback, and the shared folder's requests where loopback is refused): `run-as <package>`
  (a shell in that app's process, its private files its own), `ps` of every app's processes, `logcat` of all of them
  merged by time (each process's ring, plus the logs' mirror files of those no longer running).
- `am`: `start [-D] [-W] [-n component] [-a action] [-d data] [-e...]`, `start-activity`, `force-stop`, `kill`,
  `broadcast`, `startservice`, `instrument` (later): through the framework's megler.AppRunner and PhoneApps in the
  target's process, or the shell's launch of an app that does not run (`megler_system_host.launch_app`). `am start -D`
  waits for a debugger (phase 3).
- `pm`: `list packages [-3 -s -f]`, `path`, `install` (`-r -t -g -S size`, from a file or from stdin through
  `cmd package install` and `abb_exec:package\0install`), `install-create/-write/-commit` (split APKs, what `adb
  install-multiple` sends), `uninstall`, `clear`, `grant`/`revoke`, `dump` (a little): the shell's library and
  installer (megler.Install*, `install_apk`) with the shell's answer waited for and said as `Success` or
  `Failure [reason]`. On Windows 10 Mobile an install makes a package for the app (minutes): `adb install` waits.
- `cmd package`, `abb_exec` (Android 10's binder-less `pm`), `getprop`/`setprop` of Megler's own properties,
  `settings get/put` (the app's Settings.Global/Secure/System), `dumpsys` (activity top, package, meminfo of one
  process: the few sections Android Studio reads), `input tap/swipe/text/keyevent` (megler_touch, megler_key,
  megler_text_commit), `wm size/density`, `screencap -p` (the shell's last picture of the window, PNG).
- `reverse:forward:tcp:X;tcp:Y` (`adb reverse`): the daemon listens on 127.0.0.1:X in the phone and opens a stream to
  the host for each connection (`OPEN tcp:Y` sent by the device).
- `sendrecv_v2` with no compression, `fixed_push_symlink_timestamp`, `track-app`.

### Phase 3: JDWP and Android Studio's debugger (about 5 to 7 weeks)

The transport part is small: `jdwp` lists the debuggable processes' pids (each app process is one, marked debuggable
where its manifest says `android:debuggable` or Megler's per-app setting "Debuggable" is on), `track-jdwp` sends the
list again when it changes, `jdwp:<pid>` gives a stream to that process's JDWP agent (relayed to the process that has
it), and `am start -D` makes the app wait in `Debug.waitForDebugger()` before its Application is made. It needs a pid
of its own for each process: the layer's getpid says 4242 in every app (bionic/mg_libc_misc.c), and so do `ps` and
logcat here; phase 2 gives each process the low bits of its Windows process id, the same for getpid,
`Process.myPid()`, `/proc/self` and the daemon. What is large is the agent in the Dalvik runtime (core/src/dvm), which
has none of it yet:

| part | what the runtime needs | size |
|---|---|---|
| handshake, packets, ids | "JDWP-Handshake", command/reply packets, ids of objects held in a table the collector takes as roots (ids live until DisposeObjects), ids of classes, methods, fields, frames | 600 lines |
| VirtualMachine, ReferenceType, ClassType, Method, Field, ObjectReference, StringReference, ArrayReference, ClassLoaderReference | the runtime's class, method and field tables (mg_dvm_class.c) read out; signatures, modifiers, superclass, interfaces, fields' and statics' values, `InvokeMethod` on a suspended thread | 2000 lines |
| threads and suspension | ThreadReference (name, status, frames, suspend count), VM-wide and per-thread suspend: a thread parks at the interpreter's next safe point (the jump back and call checks of `g_dvm.slow`, which the JIT's code also checks and exits at) on a condition until resumed; a thread in native code counts as suspended and parks as it comes back. The collector's own stop (mg_thread_suspend) is not the debugger's: the debugger's must let the collector run | 700 lines |
| frames and locals | StackFrame.GetValues/SetValues/ThisObject from the interpreter's frames (`f->regs`), the method's local variable table out of its debug info (the runtime reads the line table already: mg_dvm_dex_line) | 500 lines |
| breakpoints and stepping | a breakpoint is a (method, pc): the method is taken from the JIT (no compiled code runs for it; its code is thrown away) and the interpreter checks a per-method flag at each instruction of such a method; step into/over/out by line or by instruction with the interpreter's frame depth, on `g_dvm.slow` | 700 lines |
| events | EventRequest.Set/Clear with their modifiers (count, thread, class match and exclude, location, exception, step, instance): breakpoint, single step, class prepare, exception thrown and caught, method entry and exit (with value), thread start and death, VM death, field access and modification (later) | 900 lines |
| Android Studio's extras | DDMS's `DDMS` chunks Studio asks for (HELO, FEAT, APNM: the process's name), which a debugger gets in its packets (ART's "chunk" command set, 0xc7) | 300 lines |

About 6000 lines with their tests (a debugger in Python on loopback under qemu, driving the data app). The interpreter's
cost when no debugger is there: nothing beyond today's `g_dvm.slow` check. With one attached, only methods with
breakpoints run interpreted; stepping runs the stepping thread interpreted.

### Phase 4: the rest (about 2 weeks)

Wireless pairing and TLS (SPAKE2, a TLS 1.3 server; BoringSSL's of a newer Android or a library of Megler's own),
`screenrecord` (the shell's frames into the phone's H.264 encoder), `bugreport` (the logs' archive the shell already
makes), `sendrecv_v2` compression, `delayed_ack`.

## Security

- Off by default; on only by the user's switch, USB debugging in Android's Settings: Settings.Global's adb_enabled,
  which only an app of the platform's own may write (an app's Java is refused, as on Android; an app's native code,
  in the core's own process, is not kept from the file -- but even so it opens the port, not the door: every computer
  still needs the user's Allow).
- No stream before authorization, on any transport; no unauthenticated shell, file, or port forward.
- What an authorized host may do is what the app's process may do -- its own files, the shared storage, the phone's
  apps' list -- and in phase 2 what Megler may do for the developer (start, stop and install apps): never anything of
  Windows' beyond the package's capabilities. On Android an authorized host is the `shell` user; here it is the app.
- The port is on every network the phone is on, as Android's `adb tcpip` is: Settings 9 has one switch for USB
  debugging and no separate one for the network. (A setting for loopback alone -- IP over USB and a PC's own adb, never
  the Wi-Fi -- is the daemon's `loopback_only`, which no switch sets yet.)
- The followers' loopback ports take only the holder (the secret of the shared folder), and the holder takes them only
  as relays of streams it has authorized.

## What was built (phase 1)

2026-11-22, branch adbd-1122:

- `core/src/adb`: the daemon (mg_adbd.c: transport, authorization, listening and its switch, `tcp:`), its keys and
  signatures (mg_adb_rsa.c), its shell (mg_adb_shell.c), sync (mg_adb_sync.c) and logcat (mg_adb_log.c); the log's tap
  in mg_base.c. Started for every app at `megler_run`.
- The switch: `android/provider/Settings.java`'s shared settings (defaults.ini of the apps folder), their observers
  (`ContentResolver.registerContentObserver` starts the watcher), `megler.Native.adbSettingsChanged` and `adbClearKeys`
  (drivers/mg_java.c), `megler.PlatformInterfaces.Usb` for Developer options' revoke, `ro.adb.secure` 1 in Java's and
  bionic's properties.
- The question: `megler_system_host.adb_key`, the shell's `adbKeyThunk` (player/SystemHost.cpp).

What Megler takes from Android's Settings 9 for this, unchanged (another agent goes through its screens): Developer options
made visible by Build number's seven taps (DevelopmentSettingsEnabler: Settings.Global's development_settings_enabled),
USB debugging (AbstractEnableAdbPreferenceController: Settings.Global's adb_enabled, and Settings' own warning before it
is turned on), the master switch's turning everything off (onDeveloperOptionsSwitchDisabled writes adb_enabled 0), and
"Revoke USB debugging authorizations" (ClearAdbKeysPreferenceController: shown where ro.adb.secure is 1, then
IUsbManager.Stub.asInterface(ServiceManager.getService("usb")).clearUsbDebuggingKeys()).

### Proven

- **Under qemu** (32-bit ARM, `mg_tests --adbd-tests`; the same tests run with the rest of the core's): 89 checks, 0
  failed -- RSA, base64 and MD5 against known answers, the key refused, allowed, kept; shell_v2's output and status;
  sync's push of 150 KB in three pieces, STA2, LIS2, pull and its FAIL; logcat with a line below the log's level;
  `tcp:` both ways; the switch off, on, off again (the port let go, the connection ended), the keys revoked (the
  connection ended, the computer asked again, allowed once and nothing kept).
- **On this PC with the real adb** (platform-tools 36.0.0, its own key `~/.android/adbkey`), against `mg_tests.exe
  --adbd` of the desktop x64 build (the core's ELF, the daemon alone, every new key allowed as the shell's Always allow
  would): `adb connect 127.0.0.1:5600` (the first time adb says "failed to authenticate", as it says to a phone whose
  dialog is up, and the device is there a moment later), `adb devices -l` (product, model and device from the
  properties), `adb shell` with commands, quotes, `;` and `&&`, its exit status (`false` 1, `exit 3` 3, an unknown
  command 127), `adb exec-out`, `adb push` and `adb pull` of 300 KB (the same bytes back), `adb ls`, `adb logcat -d` and
  `-s`, `adb forward tcp:5611 tcp:5612` with an HTTP server's file through it, and a second `adb connect` with the key
  kept, nothing asked.
- The real adb's key, signature and format check against the daemon's own RSA (the first connection is the proof: adb
  signs the token with its private key, the daemon checks it with the public key adb sent).
- **In a Java app's process, over a network**: the test app `hello` run by `megler_run` under qemu in WSL
  (`mg_tests --java app`), its apps folder's `global-settings.ini` (since then `defaults.ini`) saying `adb_enabled=1` as Android's Settings writes
  it: the daemon started with the app ("adb: USB debugging is on: listening on port 5555"), and the real adb of the
  Windows side connected to WSL's address (172.29.12.124:5555, from 172.29.0.1: another host on a network, not
  loopback; WSL's NAT forwards no localhost to it): `adb devices -l` (`sailfish`, `Pixel`), `adb shell` (`getprop
  ro.build.version.release` 14, `ps` with `megler.test.hello`), `pm list packages` (the phone's apps from apps.txt and the
  app), `pm path`, `ls /data/data/megler.test.hello`, `cat /proc/cpuinfo` (the layer's own file, through its open),
  `adb logcat -d -s HelloTest` (the app's own Log lines), and in a second run `adb install -r adbtest-plugin.apk`
  ("Performing Push Install", "Success", the app then in `pm list packages`; the tests' stand-in for the shell's
  installer adds an APK of that name to apps.txt as Megler's would). Then `adb_enabled=0` written into the file: "USB debugging was
  turned off: the port is let go and every connection ended", and adb's device went offline.
- The data app's step `global-switches` (an app that is not the platform's: adb_enabled and development_settings_enabled
  0, Secure's adb_enabled the same, its putInt refused with SecurityException, nothing changed): the data app 556 checks,
  0 failed, under qemu with this framework.

### Not verified

- On a phone: nothing. Whether IP over USB's tunnel reaches an app container's listening socket on the phone; whether
  the phone's firewall lets the Wi-Fi in to an app (internetClientServer, privateNetworkClientServer).
- From another machine on a real network: only WSL's virtual one.
- An app of the platform's own writing the switch (Android's Settings itself, the write and its watcher's notice in
  another process): compiled, not run.
- In a package: the shell's dialog (SystemHost.cpp compiles; it was not run), Megler's own process with debugging on,
  Android's Settings switching it (the switch's file and the daemon's reading of it are tested; Settings' screens were not
  run here), desktop Windows' loopback rule for packaged apps.
