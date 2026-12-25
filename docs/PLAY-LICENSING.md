# Google Play licensing

An app sold (or protected) through Google Play can ask the Play Store whether
the user is licensed to run it: Google's **License Verification Library**
(LVL) does so, and so does **PairIP**'s licence check (its second version of
the same service). The answer is made and signed by Google's licensing server
and checked by the app against its own key. This document is what the app and
the Play Store say to each other, and how Megler passes the one to the other
so that the answer stays Google's.

The app that showed the need: **South Park: Phone Destroyer**
(`com.ubisoft.dragonfire`, Megler 0.1.0.836 on an HP Elite x3), whose log has
at every start

    V/LicenseChecker: Binding to licensing service.
    E/LicenseChecker: Could not bind to service.

Megler refused the bind (another package's service), and LVL takes a refused
bind for a check that failed (`RETRY`).

## What the app does

LVL's `LicenseChecker.checkAccess`:

1. Binds `com.android.vending.licensing.ILicensingService` (the action) in
   the package `com.android.vending`. The app must hold the service's
   permission, `com.android.vending.CHECK_LICENSE`, or Android's activity
   manager refuses the bind with a `SecurityException`, which LVL tells the
   app as `ERROR_MISSING_PERMISSION`. A bind that fails (`bindService` false)
   is `RETRY`.
2. In `onServiceConnected` it calls `checkLicense(nonce, packageName,
   listener)` -- transaction 1 of the interface
   `com.android.vending.licensing.ILicensingService`, one way: a long, a
   string, the listener's binder -- and from then on waits **ten seconds**
   (`TIMEOUT_MS`) for the answer; a later one is dropped and the check is
   `RETRY`.
3. The listener (`com.android.vending.licensing.ILicenseResultListener`,
   transaction 1, one way) is told `verifyLicense(responseCode, signedData,
   signature)`. LVL checks the signature against the app's public key, and
   that the signed data names its nonce, its package and its version code.

PairIP binds the same service and calls transaction 2, `checkLicenseV2(
packageName, listener, extras)` -- a string, the listener of
`com.android.vending.licensing.ILicenseV2ResultListener`, and a `Bundle` --
answered on the listener's transaction 1 with an int and a `Bundle`:
`LICENSE_DATA`, a token Google signed, when licensed; `PAYWALL_INTENT`, a
`PendingIntent` of the Play Store's, when not.

The codes (LVL's `LicenseValidator`): 0 LICENSED, 1 NOT_LICENSED, 2
LICENSED_OLD_KEY, 3 ERROR_NOT_MARKET_MANAGED, 4 ERROR_SERVER_FAILURE, 5
ERROR_OVER_QUOTA, 0x101 ERROR_CONTACTING_SERVER, 0x102
ERROR_INVALID_PACKAGE_NAME, 0x103 ERROR_NON_MATCHING_UID.

## What the Play Store does

`com.google.android.finsky.services.LicensingService` of the Play Store 53.7.23
(the one Megler installs), read from its decompiled code (obfuscated: `ajux`
is the binder, `ozz` its stub):

| Step | Failing it |
|---|---|
| The package named is one of `getPackagesForUid(Binder.getCallingUid())` (`ckbz.m`, on the calling thread, first) | 0x102 at once |
| `getPackageInfo(package).versionCode` | 0x102 |
| The Play Store's libraries loaded (`sdm.d`: it **blocks** its caller; "blockingLoad should not be called on the main thread, as it can cause a deadlock") | -- |
| The Play Store knows the app (its app state) | 0x102, "Unexpected empty appState" |
| An account of the Play Store's for the app | 1 NOT_LICENSED at once |
| The licensing server asked, for the package, its version code and the nonce, under that account | the server's answer, or an error code |

The second version answers 0 with `LICENSE_DATA`, 2 with `PAYWALL_INTENT`, and
4 on an error, after checks of its own (the installer, Play Pass).

So everything the answer depends on is the Play Store's: its account, its
record of the app, its server. What it asks of the system is the caller's uid
and the packages of that uid -- and a thread it may block.

## Megler: the check passed on

In Megler each Android app is a Windows package and a process of its own, the
Play Store too, and Windows 10 Mobile shows one at a time. What every app
shares is the shared folder. So, as for Play Feature Delivery
([PLAY-FEATURE-DELIVERY.md](PLAY-FEATURE-DELIVERY.md)), the app's process has
a stand-in for the Play Store's service (`megler/PlayLicensing.java`), the Play
Store's process is started and passes what the app asks to its **real**
service as the app's call, and the two talk through files:
`/data/megler-play-splits/<app>/licensing/` (the folder `mg_run_files` mounts
for every app, `<shared folder>\services\play-splits`). The Play Store's
process is started **in the background**, as Android starts it for the service
an app binds: nothing comes in front of the app (below, "Started in the
background").

    the app's process                       the Play Store's process
    -----------------                       ------------------------
    bindService(ILicensingService)
      -> <n>.request written
         {"app":..,"version":..,"background":true}
      -> Native.backgroundApp(Play Store,   AppService "megler.play" opened:
           "megler.PlayLicensing.<app>",    Windows starts its package with
           START)                       ->  no window (or wakes its process)
                                            -> megler_start_activity(
                                               "megler.background:" + it)
                                            -> AppRunner: no activity,
                                               PlayLicensing.requested
    (not connected yet)                     <n>.events: {"taken":true}
                                            its own LicensingService bound
                                            <n>.events: {"bound":true}
    "bound" read: onServiceConnected
    <n>.asks: {"seen":true}
    checkLicense(nonce, pkg, listener)
      -> <n>.asks: {"nonce":..,"package":..,"check":k}
                                            read: passed to the service as
                                            the app's call, off the main
                                            thread; <n>.events {"passed":k}
                                            the listener is a recorder:
                                            <n>.events {"answer":k,"code":..,
                                               "signedData":..,"signature":..}
    the answer read: verifyLicense
    given to the app's listener as it is    every check answered:
                                            <n>.events {"released":true}
    "released" read: backgroundApp(END) ->  the connection closed: a process
                                            started for this alone ends

### Why the bind waits

On Android the app's `onServiceConnected` comes once the Play Store's process
runs and its service is bound, and only then does LVL ask and start its ten
seconds. A Play Store that is not running on a phone takes seconds to start
(three on the HP Elite x3 to its first frame, more on a Lumia), and its first
check needs its libraries loaded and a server's answer. Counted in LVL's ten
seconds, the first check after the Play Store's cold start would mostly be
too late, its answer dropped. So the stand-in connects the app as Android
does: once the Play Store says its service is bound. The check then has the
ten seconds for what it has them for on Android.

### Started in the background

Until 0.1.0.886 the visit launched the Play Store's package (`megler:run?
package=com.android.vending&activity=megler.PlayLicensing.<app>`), which
Windows 10 Mobile runs in front: Subway Surfers (`com.kiloo.subwaysurf`)
checks its licence at every start, and the Play Store came over the game each
time (the owner, 2026-12-13). On Android the Play Store's process is started
for the bound service and shows nothing. Windows' way to start another app's
package with no window is an **app service**: every package of Megler's
declares one, `megler.play` (`app/Megler/Package.appxmanifest`, in the
package's own process: no entry point, Windows 10 1607's single-process model),
and the app's process opens an `AppServiceConnection` to the Play Store
package's family name (`app/Megler/player/PlayService.cpp`, through
`megler_system_host.background_app`). Windows starts the Play Store's process
in the background, or wakes the one that runs (In the Background: Keeps
Running), and keeps it while the connection is open and the app is in front.

In the Play Store's package, `App::OnBackgroundActivated` takes the
connection's deferral and logs the process's memory limit; the request (the
connection's first message, `{"request":"megler.PlayLicensing.<app>"}`) is
handed to the Android app running there, or -- none running -- the app is
started there with no window and no surface anyone sees, its core and library
made without the screens, the request its first (`megler_start_activity` with
`MEGLER_BACKGROUND_PREFIX`, `megler.background:`). `megler.AppRunner` starts no
activity for such a request, as Android starts no activity for a service:
only the Play Store's Application and its licensing service run. The answer
`{"taken":true}` (or `false` and why) goes back over the connection.

At the visit's end the app lets the connection go (`backgroundApp(END)`); the
Play Store's package completes the deferral, and a process started for this
alone ends three seconds after its last connection went (the app stopped, its
databases and files settled, the log written out, `CoreApplication.Exit`, and
`TerminateProcess` two seconds later should Windows only suspend it). It ends
too when no request comes on a connection in a minute, or a connection is held
ten minutes. Its user opening the Play Store meanwhile sees a line that it is
busy with another app's request, and the Play Store is started again, shown,
once that is over (`systemHost::startAgain`).

A start Windows refuses (`OpenAsync` not `Success`: no such package, a package
made by a Megler without the app service, no resources), the connection lost
(the process killed for its memory), a Play Store not ready in 90 s of the
app's running time, or a visit whose checks got no answer, ends the visit as on
a phone whose Play Store cannot be reached: waiting connections are told of the
stand-in, whose checks go unanswered (LVL's `RETRY`), and the binds after fail
(`bindService` false). And it **holds** the next visits back, as Play Feature
Delivery's requests are held: not again in this run of the app, then not for a
quarter of an hour, an hour, four hours, a day after the 1st, 2nd, 3rd, 4th
such visit in a row (the file `holds` in the app's licensing folder, for the
app's version: `{"version":..,"failures":k,"at":ms,"why":..}`). A visit with an
answer lets the holds go. A visit is never shown in front instead.

The flag **`play-licensing-foreground`** (the app's own, in its `LocalState\flags`)
has the visit started in front as before, for a diagnosis: the Play Store
shown, then the app again. There an app running behind the Play Store (In the
Background: Keeps Running) is connected and asks while the Play Store is in
front; one suspended there says nothing, the Play Store lets the visit go after
three seconds without its `{"seen":true}` and shows the app, and the app's
check is a second visit. (`play-splits-foreground` does the same for Play
Feature Delivery's requests.)

### The waits

All in one place each side (`megler/PlayLicensing.java`, "the waits";
`player/PlayService.h`), and each one's actual length is in the log, to be
tuned from phone logs:

| Wait | Where | Length | Its line |
|---|---|---|---|
| The Play Store started in the background to say its service is bound | the app (its running time, 250 ms looks) | 90 s (`READY_TICKS`) | `visit <n>: the Play Store's licensing service is bound, <ms> ms after the Play Store was started` |
| The Play Store's package to take the request over the connection | the app's shell | 90 s (`TAKEN_WAIT_MS`) | `play service: com.android.vending took megler.PlayLicensing.<app> in the background, <s> after the start` |
| A request on a connection | the Play Store's shell | 60 s (`REQUEST_WAIT_MS`) | `play service: connection <k> from <family> asks for <request>, <s> after the activation` |
| The longest a connection is kept | the Play Store's shell | 10 min (`LONGEST_MS`) | `play service: connection <k> ... is over after <s>: ...` |
| Its own licensing service to bind | the Play Store's relay, from taking the visit up (its own start never counted) | 60 s (`BIND_MS`) | `visit <n> of <app>: the licensing service is bound; ... (bound <ms> ms after the visit was taken up)` |
| The app's first check | the same, from the bind | 60 s (`FIRST_CHECK_MS`) | `the app's first check came <ms> ms after the service was bound` |
| Each answer of its service (a server's round trip) | the same, from passing the check | 90 s (`SILENT_MS`) | `check <k> answered <code> by the licensing service, <ms> ms after it was passed` |
| An answer, the app's side | the app | 2 min (`ANSWER_TICKS`), past LVL's own 10 s | `check <k>: ... given to the app's listener (<ms> ms after the check was written for the Play Store)` |
| The process's end after its last connection | the Play Store's shell | 3 s (`LINGER_MS`) | `play service: this process was started for another app's requests and ends now (...)` |
| A start of the Play Store in front (the user's confirmation of a feature module's session) while its process started with no window still runs | the starting app's shell | 15 s (`HEADLESS_END_WAIT_MS`) | `play service: com.android.vending runs with no window for a request; its start in front waited <s> ...` |

In front (the flag): the Play Store to take the visit up 40 s, to bind 60 s
(the app's side), its service to bind 30 s, an app not seen 3 s, one seen 20 s,
each answer 30 s (the Play Store's side).

### Other paths that start the Play Store's package

| What the app calls | What Megler does | Can the Play Store come in front? |
|---|---|---|
| Licensing, LVL and PairIP's v2 (`ILicensingService`) | passed to the Play Store started in the background (this document) | no; only under `play-licensing-foreground` |
| Play Feature Delivery (`BIND_SPLIT_INSTALL_SERVICE`) | modules the app has are answered INSTALLED at once; others passed to the Play Store started in the background, the connection held until the request ends; failures held as before ([PLAY-FEATURE-DELIVERY.md](PLAY-FEATURE-DELIVERY.md)) | no; only under `play-splits-foreground` |
| Play Age Signals (`ageverification.BIND`) | answered in the app's process: no age signal applies | no |
| Play Integrity, classic and standard | answered in the app's process: `API_NOT_AVAILABLE` | no |
| In-app review, install referrer, in-app updates, billing (`InAppBillingService.BIND`) | no stand-in: the bind fails, as on a phone without a Play Store that has them | no |
| An activity of the Play Store's the app starts (`market://details`, a store page, a purchase screen) | started by the shell in front, as Android starts it | yes, as on Android: the app's own `startActivity`, usually the user's tap |

### The lines

| File | Written by | Lines |
|---|---|---|
| `<n>.request` | the app | `{"app":..,"version":..}`, whole: a visit; `n` counts up |
| `<n>.asks` | the app | `{"seen":true}`; a check `{"nonce":..,"package":..,"check":k}`, or of the second version `{"package":..,"extras":{..},"v2":true,"check":k}` |
| `<n>.events` | the Play Store | `{"taken":true}`, `{"bound":true}`, `{"passed":k}`, an answer `{"answer":k,"code":..,"signedData":..,"signature":..}` (of the second version `{"answer":k,"code":..,"v2":true,"bundle":{..}}`) or `{"answer":k,"lost":why}`, then `{"released":true}`, or `{"lost":why}` for a visit the Play Store could not serve |

A `Bundle` is written as Play Feature Delivery's are (`PlaySplits.json`). A key
absent is a null: NOT_LICENSED comes with no signed data, and the app's
listener gets nulls, not empty texts.

### Nothing made up

- The stand-in never answers a check itself. A check the Play Store does not
  answer gets no answer here either, and LVL's own wait ends it with `RETRY`,
  as it does when the Play Store does not answer on Android.
- Nothing is kept for later: every check is passed to the Play Store with the
  app's own nonce, and its answer is given to that check's listener alone.
  The asks and events of a visit are deleted once the app has read its end.
- Nothing is changed: the code, the signed data and the signature (or the
  second version's Bundle) are given as the service gave them.
- The Play Store's service sees the app as Megler reports every app of the
  phone to it -- package, uid, version, certificates, the same answers it gets
  when it updates the app -- and its account and server are its own. For the
  one call `Binder.getCallingUid()` is the app's uid on the thread that makes
  it (`Binder.meglerCallingUid`), the uid `megler.PhoneApps` gives the app
  everywhere, whose package `getPackagesForUid` names.

### What Android does, done as Android does it

| The phone | The app gets |
|---|---|
| No Play Store among its apps, or one without this service (or with it disabled) | the bind fails (`bindService` false): LVL's `RETRY` |
| The app does not ask for `com.android.vending.CHECK_LICENSE` | `SecurityException` from `bindService`: LVL's `ERROR_MISSING_PERMISSION` |
| A Play Store with no account | the Play Store's own answer: NOT_LICENSED |
| A Play Store that could not be started, or said it has no licensing service | the connection is told, its checks get no answer (LVL's `RETRY`), and the binds after fail in this run of the app, so that a retrying app does not bring the Play Store up again and again |
| A Play Store that did not take the visit up in 40 s, or bind its service in a minute, of the app's running time | the connection is told without it; its checks wait in the visit for a Play Store that may yet come, LVL's ten seconds as on Android; a bind after this asks for the Play Store again |

### Calls passed on, each its own thread's

Megler's `Binder` gave one slot to a call passed on from another app's
process. The Play Store's licensing service must be called off its main thread
(it blocks its caller), while Play Feature Delivery's requests are passed on
the main thread; with one slot, one could be told the other's caller, or the
Play Store's own uid, and the Play Store answers 0x102 to a caller that does
not own the package. So each thread has its own: `Binder.meglerCallingUid`,
`getCallingUid`, `clearCallingIdentity` and `restoreCallingIdentity` keep the
caller by thread.

## The tests

`core/tests/app/lvlclient` (`megler.test.lvlclient`, with
`CHECK_LICENSE`) speaks LVL's and PairIP's interface by hand; the stand-in
Play Store (`core/tests/app/playstore`) has a licensing service that checks
the caller as the Play Store does and answers. Three runs over one data
folder (`tools/build-tests.sh arm`; `mg_java_tests.c`, `run_lvlclient` and
`run_lvlstore`):

| Run | What is checked |
|---|---|
| 1. client, no Play Store among the phone's apps | the bind fails at once; nothing written, nothing asked of the shell; and the step of Megler's Binder: two calls passed on at once, on two threads, each told its own caller, cleared and restored alone |
| 2. client, the stand-in Play Store among the phone's apps (described as the shell describes it) | the bind writes visit 1 (`"background":true`) and asks the shell to start the Play Store **in the background** for `megler.PlayLicensing.megler.test.lvlclient` (`background_app`), never in front; the app is **not** connected before the test, playing the Play Store, writes `bound`; then it is, told the service's name from the Play Store's manifest; `seen` before the first check; each check's line has the app's nonce and package; the answers the test writes -- LICENSED with signed data, NOT_LICENSED with none (nulls), the second version's `LICENSE_DATA` -- reach the listeners exactly; after `released` the start is let go of, two more checks are visit 2, the Play Store started in the background again, visit 1's files gone, no holds, and nothing answers them in twelve seconds |
| 3. the stand-in Play Store, started as the shell starts it in the background for the client | no activity (no `onCreate` of its own); Megler takes visit 2 up, binds the Play Store's own licensing service, passes both checks as the client's calls -- the package one of the calling uid's, off the main thread -- records each answer as the service gave it, after `passed`, ends with `released`, asks nothing of the shell (the client is in front), and ends at the shell's stop with no activity |
| 4. client, the Play Store's start in the background refused | the bind fails (LVL's `RETRY`); the visit is held: not again in this run, nor for 15 minutes (`holds`: one failure, the app's version) |
| 5. client, the run after | the bind fails at once, the hold said; nothing asked of the shell |

And the Play Feature Delivery client (`playclient`), which does not ask for
`CHECK_LICENSE`, binds the licensing service in each of its runs: the bind
fails on a phone without the Play Store, and is refused with a
`SecurityException` on one with it.

What the runs do not cover: the two processes alive at once (the test plays
the other side through the files instead); the shell's app service, its
connection and the process's end (`player/PlayService.cpp`: only a phone shows
them); Windows suspending the app; the real Play Store, its account and
Google's server. The manifest of an app's own package keeps the app service
(`mg_tests`, `test_appx_manifest`).

## What is not known

What the phone has not shown yet, in the order it would show:

1. **The Play Store's own service in Megler's Play Store process.** Its
   `LicensingService` is made by its Dagger component and bound in the
   process, as its split install service is (which works). The log line to
   look for is `MeglerPlayLicensing: visit <n> of <app>: the licensing service
   is bound`.
2. **Its checks of the caller.** By reading they pass as Play Feature
   Delivery's do (the same uid, package and version). The Play Store logs
   "Unexpected empty appState for %s" if it does not know the app, and
   answers 0x102 (258) then; the app's log line is `check <k>: the Play
   Store's licensing service answers 258`.
3. **Google's answer.** For an app installed by that Play Store under its
   account, LICENSED is what Android would get; an app installed from an APK
   file Google may answer NOT_LICENSED, which is its answer to give.
4. **Timing on a phone.** The first visit includes the Play Store's cold
   start in the background, which is not in LVL's ten seconds; the check
   itself is a server's round trip. The lines of "The waits" say each part.
5. **The background start on Windows 10 Mobile** -- seen on the HP Elite x3
   (887, 2026-12-13, Instagram Lite's feature modules): Windows started the Play
   Store's package with no window, the connection opened in 0.9-1.7 s, the
   Play Store's relay took the first request 9.9 s after the start (its cold
   start), a second was handed to the process that ran; after the last
   connection closed Windows suspended the process at once and raised Exiting
   2 s later, and the log stops 3.5 s after the request's end. Windows gave it
   a background limit of **70 MB** while it used 190-270 MB, and did not end
   it in 30 s; on a phone of 1 GB that is not known. Since the build after 887
   such a run makes no sound output, asks for no extended execution and is
   offered none of the phone's devices or the host's fonts. A process killed
   for its memory is a connection lost: the visit ends as one whose Play Store
   cannot be reached, and is held.

### Known gaps

- **The second version's PAYWALL_INTENT** (NOT_LICENSED, a `PendingIntent`
  of the Play Store's) has no way across, as Play Feature Delivery's
  `user_confirmation_intent` has none: the code and the rest of the Bundle
  are passed on, the `PendingIntent` is left out with a line in the log
  (`MeglerPlaySplits: the android.app.PendingIntent under "PAYWALL_INTENT"
  has no way across`), and the app does what it does with a NOT_LICENSED
  that has no paywall to show.
- **Transaction 3** of the service (a package's name alone; the Play Store
  uses it under a flag) is not passed on.
- **`IBackgroundLicensingService`** (the Play Store's `:background` process)
  is not bound here.
- **The shared folder is every Megler app's.** A visit's asks and answers lie
  there until the app has read the visit's end. An answer is signed for one
  app's package and nonce, and is no use to another.
- **Packages made by an older Megler** have no app service: their Play
  Store's start in the background is refused (`OpenAsync` answers
  `AppServiceUnavailable`), the bind fails and the visit is held, until Update
  All makes the packages again.
- **The Play Store's process started in the background is not counted** as
  shown: the start's watch (`shell/Startup.h`) says now and then, until the
  process ends, that its window is not shown yet.
