# AndroidCompatibilityLayer for Aurora

The app is displayed as Android App Manager (Менеджер приложений Android in Russian).
The installed application ID is `ru.androidcompatibilitylayer.appmanager`.
It differs from earlier builds, so existing private data is not automatically
migrated and previously created shortcut RPMs may no longer work.

The inherited Megler core API and bundled runtime keep their original names.
The installation-status marker `MEGLER_INSTALL_STATUS_V1` also remains unchanged
because it is consumed by the bundled framework DEX.

The manager and standalone app interface use Russian when the device language
is Russian and otherwise use English. Android apps choose their own language;
the Android language setting is independent of the manager interface.

Android text rendered through ACL's host graphics callbacks uses Aurora's
theme font, including text that requests an app-provided typeface. Measurement
and native-scene labels use the same family and pixel-size rounding. This can
change app layouts and replace glyphs supplied by icon fonts. WebView, Flutter
and other renderers that draw their own text do not use these callbacks and
are not covered by this substitution. App-rendered images are not affected.
Restart the app after changing the system theme; runtime font changes are not
coordinated with Android text layout.

For renderers that read Android's font files directly, the runtime maps Android
font names to Sail Sans Pro, DejaVu and Liberation system fonts.
Some weights and decorative families use the closest available system face.
Unavailable required system fonts prevent Android apps from starting. The
package contains a mapping instead of Android font files or external symbolic
links. Android's default wallpaper images are not included.

Recognized Android drawable icons use corresponding Aurora theme icons in both
UI modes. Mapped platform PNGs are replaced in the packaged Android resources
with references resolved from the active system theme at runtime. A missing
system icon is reported as an error; those PNGs have no bundled Android copy.
Other drawables remain in the resource package, which is still required.

Splash icons use the display's physical pixel size. Aurora Store's vector logo
is rasterized at that size; standalone apps use their APK's adaptive or vector
launcher drawable where available, or its highest-density raster, with the same
Aurora styling as their installed icons. Small raster sources retain their
original resolution instead of being rewritten as artificially larger images.

At Android runtime startup, the bundled certificate authorities are combined
with Aurora's extracted server-auth TLS bundle. The p11-kit blacklist and the
bundled store's known distrust list are excluded. System certificates with an
`nss-server-distrust-after` restriction are imported only if they were already
in the bundled Android store: the Android store cannot express that restriction.
Certificates installed through Aurora's system trust configuration are included
after the system regenerates its TLS bundle; a separate per-user NSS database
is not treated as an Android user CA store. A private read-only snapshot is
published atomically, and new processes see changes on their next start.
If the bundle is absent, the built-in certificates remain available; errors
reading an existing bundle or system policy are reported instead of silently
ignoring them. The diagnostic overlay reports CA startup status.

Android notifications from a running app are sent to the system notification
service when its notification permission and channel allow them. Channel
importance `MIN` and `LOW` maps to low urgency without sound or a preview;
`DEFAULT` has normal urgency and no preview, while `HIGH` and `MAX` permit a
normal-urgency preview. A channel with no sound suppresses sound independently
of importance. Legacy apps use notification priority and sound settings. Aurora
decides whether to display previews, and has no exact equivalent of Android's
status-bar visibility or channel controls.

Updates and removals are tracked while that app process remains alive. Progress
and ongoing notifications request no automatic expiry; progress updates and
notifications marked `onlyAlertOnce` suppress repeat previews and sound. Ongoing
notifications remain manually dismissible to avoid leaving an unremovable
notification if the app exits. Custom sounds, vibration, notification actions,
and PendingIntent taps are not supported. Foreground services publish their
notifications through the same bridge. The Android package is supplied as
`x-nemo-origin-package`; compatible Lipstick implementations suppress default
vibration for Android notifications, independently of `suppress-sound`.
The app and hosted microG service managers clean up foreground notifications
when they destroy a service, even if its `onDestroy` does not call the superclass.
Notifications left after a process exit cannot yet be updated or removed by a
later process. These mappings and their presentation require device verification.

Local PendingIntent alarms now retain bounded descriptors in the application's
private files and restore them when that Android runtime next starts. Explicit
broadcast and service targets within the same Android package are supported.
Updates and cancellations retain PendingIntent identity; stale completion or
cancellation cannot remove a newer revision. A delivery remains pending until
all broadcast handlers (including `goAsync().finish()`) finish, or the service's
`onStartCommand` returns successfully. Failures retain the record for retry.
Delivery is at-least-once: a process exit after execution but before durable
acknowledgement can cause the handler to execute again. Arbitrary Parcelable,
Binder and Serializable extras, activity targets, and listener objects are not
persisted; unsupported PendingIntent targets/payloads are logged as process-local.
Generated standalones declare their own RuntimeManager `BackgroundDelivery`
periodic task. The first normal standalone launch registers it with a 900-second
interval, 60-second maximum runtime and autostart; registration errors are
reported and retried while that foreground process is alive. Aurora launches
the same installed binary with `--standalone-background`, without an Activity
or window. The entry checks its application/task identity, accepts an empty
instance ID or its own singleton application ID, uses the minimal Qt font
platform, and holds the same private-data lock as the foreground runtime.
A busy foreground runtime defers the task without removing deliveries. Opening
the GUI while a task owns the lock requests that own task's termination through
RuntimeManager, without disabling its recurring schedule, then acquires the
lock before starting another Android runtime. Timeouts and handoff errors are
reported; no concurrent private-data access or PID polling is used.

Generated standalones also declare a separate `BackgroundAlarm` worker for
the nearest supported persistent alarm scheduled while the GUI is running.
It can wake the runtime after the window closes, including for a delay around
30 seconds. When replacing a running worker, the foreground waits for both a
successful disable request and the worker's actual stopped state before
scheduling the latest deadline. The worker and periodic task use the same
private-data lock and durable delivery/acknowledgement queue as the GUI.
The worker can wait up to five seconds for an imminent alarm if Aurora starts
it early. This is not a real-time guarantee, and background execution does not
automatically rearm a chain of later alarms; those fall back to periodic delivery.
Deadline changes and delivery completion from Android threads are posted to the
Qt event loop, rather than scheduling Qt timers on those threads.

The shared microG worker persists `com.google.android.c2dm.intent.RECEIVE`
messages even after its last client disconnects. Only manager-authorized
package mappings are accepted; another package's channel cannot acknowledge
them. A standalone's verified shared client pulls these messages after its
Application is initialized. Callback receipt is not an ACK: broadcast completion,
including `goAsync().finish()`, commits deletion. Failed execution or a lost ACK
retains the message for a later channel, so repeated execution is possible.
The native task bounds startup and processing to 50 seconds without extending
the deadline after activation, and reports partial failure if shared microG is
unavailable; local alarms do not require a running manager
or microG process (the shared runtime files must still be installed).
Camera, microphone and audio hosts are not connected by this entry, and its
task profile omits those hardware permissions.

Periodic delivery is not immediate push: FCM and alarms not reached by the
nearest-alarm worker can wait at least one 15-minute scheduling interval, and
Aurora may delay either task further.
Existing installed standalones need regenerated desktop metadata and the new
native and framework runtime; updating only the manager does not add their tasks.
An isolated device probe using an Android receiver and the production delivery
path posted a notification after GUI exit, acknowledged the alarm and completed
the worker. It also checked replacement and cancellation. This does not establish
notification visibility or general application readiness. Wake from deep sleep,
reboot lifecycle and MCS/FCM transport remain unverified; shared microG was
unavailable during the probe.
After an explicitly authorized IDE build/deployment, launch a recreated
standalone once and confirm `task registered`, schedule a local notification
and send FCM, then close its window. Confirm `native task started without window`,
receiver completion and the actual system notification on the device; test
opening the GUI during delivery and an interrupted delivery/retry separately.
Successful receiver execution is not proof that the notification daemon
displayed the requested notification.

When a microG APK is available, the manager starts and retains its shared worker even
without an attached client, and retries after a worker failure while the manager
is running. A RuntimeManager periodic task is registered with a 15-minute
interval and autostart. If the manager's D-Bus service is absent, it attempts to
start a detached background manager; otherwise it asks the manager to check and
restart the shared worker. When the APK is absent, the manager requests that
the task be disabled. Failed scheduling or disable requests are logged and
retried every 30 seconds while the manager remains running; operations are
serialized and converge on the latest selection.
The watchdog task omits Camera and Audio permissions, which the SDK disallows
for background tasks; the main application's permissions are unchanged.
Aurora may suspend or stop the background manager, including after
the task exits; uninterrupted operation, restart after reboot and permissions
require device verification. Stopped Android standalones now have the separate
periodic delivery path described above; real push delivery on Aurora remains
unverified.

The manager does not check for or download its own updates. Install a newer
manager RPM through the system package installer.

While a standalone RPM is being prepared, the matching app page shows the
current phase and an indeterminate progress indicator. Away from that page,
including when the manager is minimized, a system notification shows the
package and phase without inventing a percentage. A separate transient banner
announces each reported phase. The progress notification is removed when the
page becomes visible again or the build ends; errors are reported separately.

The log menu can pause detailed capture without clearing existing entries.
The report header identifies the RPM architecture from the running executable's
build ABI, rather than the device CPU; unknown builds are reported as such.
Standalone processes receive the paused state through the existing polling
channel, so they may take a moment to stop recording. Capture resumes when
the manager restarts; this does not control system logs outside the manager.
Diagnostic frame-pair capture is available only while detailed logging is
active, not while it is paused. The control follows the same interprocess
state polling, so changes may take a moment to reach an open preview.
Disabling detailed logging clears the current manager history and shared
snapshots but retains exported files in Documents. Updated standalone runtimes
discard pending events when capture is disabled, including across rapid
off/on transitions. Older standalone packages do not observe this coordination
and may recreate snapshots until they receive the disabled state. Clearing the
log folder also clears the current manager history; active apps may recreate
shared snapshots.
The exported report is limited to 10,000,000 bytes. Standalone snapshot and
pending event limits allow up to that much formatted event data per process;
on overflow, the report indicates lost events. Events that do not fit in an
exported report remain available for a subsequent export.
Consecutive identical standalone errors are summarized with repeat counts and
the last occurrence time; errors from different sources remain separate.
The Android log channel splits longer messages into packets and reconstructs
them on a dedicated receiver thread. Its queue is bounded to 10,000,000 bytes
including per-message accounting. A saturated socket can still lose messages
before the queue fills; such losses and queue overflow are reported. The
legacy D-Bus transport also has independent queue and rate limits. Core log
formatting can truncate messages before they reach the channel.

For Google Maps (`com.google.android.apps.maps`), the runtime attempts to
instrument both its Java Cronet fallback URL requests and Android's system
OkHttp `HttpURLConnection`. With detailed logging enabled, `maps-net:`
records identify a request or connection within one process and engine. The
Java Cronet path records HTTP status, redirects, outcome, coarse error category
and bytes read; a zero status means unavailable, bytes read may be less than
the complete response, and redirects are not included in the count.
The system HTTP path records the connection and the first final HTTP status or
coarse error; it does not measure response size or request completion.
System HTTP events can include other Maps traffic, and a single request can
appear in both paths: their identifiers are independent.

For the first 16 system HTTP failures with an IOException directly caused by
an otherwise unclassified checked exception, `checked_group` groups exception
classes by process-local numbers (up to eight classes), without logging names;
additional classes are `overflow`.
`checked_scope` is a coarse package category, and `provider_frame` reports only
whether one of a few fixed ProviderInstaller class names occurs in the first
48 frames of that exception. `not_seen` does not exclude obfuscated or
truncated frames. `gms_provider` reports whether `GmsCore_OpenSSL` is registered
at that moment, not whether it is active or whether provider installation
caused the failure. `checked_sample=limit_reached` marks unsampled failures.
`cause_origin` is the first recognized subsystem frame in the deepest sampled
cause, not necessarily where the exception originated.

These records do not contain URLs, headers, bodies, credentials or coordinates.
`ready` indicates the expected hooks were installed; `unavailable` includes the
fixed name of the failed stage, and `instrumentation_error` indicates
incomplete capture. Each collector tracks at most 2,048 active objects and
emits at most 10,000 events per process; `capacity_exceeded` and
`event_limit_reached` indicate incomplete capture. A system HTTP connection is
tracked until disconnect or garbage collection; a client keeping many
connections open can fill the system HTTP collector.
Native Cronet, gRPC bidirectional streams, other engines and requests in other
processes are not covered. Hook installation and actual coverage depend on the
app and runtime versions and have not been verified on Aurora.

To collect them, enable logging in the manager, start Maps, reproduce the
problem, then choose Log > Save to file. The report in Documents includes
available standalone snapshots. Inspect the entire report before sharing:
other existing log entries can still contain sensitive information. Pausing
or disabling capture affects the manager's report as described above, not
system output; exported files remain in Documents until deleted separately.

Native EGL/GLES rendering is always built into the Aurora runtime, including
Aurora IDE builds. New runtime features do not require experimental build or
environment switches; diagnostic fixtures do not replace normal application
execution. Device support is still subject to validation.
Android GL frames use system EGL pbuffers and CPU readback for preview; this
is not the Windows GPU compositor or zero-copy presentation. The default EGL
display, device drivers and actual Android apps still need device validation.
Native-activity frame readback currently requires the same draw and read surface;
multisampled window configurations are refused, and composition with
native-activity Java overlays is not implemented.
If EGL initialization fails, GL contexts are unavailable; non-GL CPU drawing
continues to use the existing preview path.
The optional `android_compatibility_layer_native_egl_system_test` target exercises pbuffer rendering
and native-window frame delivery against the system EGL; it requires an EGL
display and GLES driver. On a headless Mesa system, run it with
`EGL_PLATFORM=surfaceless`. This software-renderer test does not verify a
device GPU.

The runtime includes an EGLImage-to-Qt scenegraph
path for native-activity window frames and Java SurfaceView layers. It copies
EGL frames on the GPU; the premultiplied Java views image is uploaded from CPU
memory. It falls back
to CPU readback if the Qt context, display, extensions, import or handoff are
unavailable. The whole-window path sets alpha to opaque without changing RGB,
matching the CPU preview; SurfaceView layers preserve premultiplied alpha when
placed above the Java views as translucent. The handoff waits for Qt, normally
with a one-second timeout; driver calls and lock contention may take longer.
After a fallback, other SurfaceView layers cannot recover their last GPU-only
frames until they swap again. Qt scenegraph interoperation, concurrent layers,
and device drivers have not been verified on an Aurora device. This is an
experimental device test configuration, not a complete GPU implementation, and
remains experimental.
Back-gesture frame comparison cannot detect changed GPU-only frames, so its
existing timeout may be used instead.

The Android GPU Canvas path is also always included.
If the shared graphics context or presentation is unavailable,
the Canvas path falls back to CPU rendering. When combined with SurfaceView,
the Canvas texture occupies the same composition position as the CPU views:
above ordinary SurfaceView layers and below layers placed on top. This path
has been exercised on an Aurora device with standalone RuStore, but other
devices and applications can behave differently. The former experimental CMake
options no longer control the build, including values retained in an existing
CMake cache.

microG settings open as a page in the manager, where the back gesture can start
anywhere on the page. The Android runtime remains in a separate process.
Aurora Store and the embedded microG settings page attempt GPU Canvas
presentation automatically. CPU rendering
and the bounded CPU frame channel remain available as fallback.
Embedded previews exchange CPU fallback pixels through a private file in
`/dev/shm` when available. The authenticated
socket still carries the frame notice and ACK; the reader copies the pixels
before acknowledging them. If shared storage cannot be used, frames travel
over the socket as before. This CPU transport does not replace GPU rendering.
Back-history preparation reuses an acknowledged, unchanged CPU image instead
of transmitting it again; inline retry still resends the image when shared
storage fails. Standalone native-scene and single GPU Canvas history captures
are asynchronous. While one is pending, the previous scene or Canvas texture
remains displayed; a new Canvas texture is copied to a separate pending texture
and published after capture completes. A capture that has not completed within
400 ms is abandoned and the held frame is released. Standalone previews normally
present through the native scene; the direct GPU Canvas path applies only when
the native scene renderer is not requested. Replaying scene state (save, restore,
matrix, clip) and queuing bitmap or shape commands do not bind an EGL context.
Capturing a new bitmap snapshot still needs a current context, but reusing an
unchanged snapshot does not. Standalone GPU frames with additional
layers retain the existing capture path. Embedded history preparation is also
asynchronous, so the activity transition does not wait for the capture; the
manager commits the history entry and acknowledges it when capture finishes.
For a single GPU Canvas, the current-frame fallback is prepared from an asynchronous
grab and cached when it completes, rather than capturing the frame during the
Back gesture. GPU and native-scene history captures use half the source width
and height, current-frame captures use the same dimensions, and history retains at most
eight entries in both Android-only and additional-Aurora-elements modes. CPU
preview frames are also scaled to half the width and height.

GPU diagnostics are explicit, non-installed test targets, not manager launch
modes. The former manager GPU probe switch has been removed. EGL DMA-BUF,
GBM/import and Qt scene-graph checks remain in the GPU transport, import and
state tests. Capability detection in the runtime does not initialize Hybris
gralloc or use it for frames: the platform ABI and peer import are unverified.
Advertised extensions alone do not prove GPU screen output.

Embedded workers probe the current EGL context for DMA-BUF export support.
If direct export is unavailable, the one-time `Embedded GPU GBM probe` checks
allocation and rendering at the current preview size on a visible DRM render
node. If successful, each live frame is copied on the GPU into a freshly
allocated ARGB8888 GBM buffer, imported as a GLES render target, then sent to
Qt as DMA-BUF. Allocation and copy are currently per-frame, not a buffer pool.
The frame transport itself does not read pixels back on the successful GPU
path; unsupported Canvas operations can still use their CPU fallbacks.
The Android core may also read back before Canvas self-copy, even when the
copy itself runs on the GPU. GPU presentation therefore does not mean every
Canvas operation is CPU-free.
The one-time probe checks local GBM capability; it does not send a discarded
test frame instead of live application output. The former probe-only
environment override is no longer read by the manager or worker.
For live frames, the parent verifies the actual format and modifier against its EGL
importer, imports the file descriptors, and copies into a parent-owned GPU
texture before acknowledging buffer release. A credential-checked local
`SOCK_SEQPACKET` channel carries the descriptors and per-plane format, stride,
offset, and modifier metadata; EGL handles and process pointers are never
serialized. Only one frame may be in flight, producer and consumer GPU work is
completed before buffer reuse, and runtime handoff/import failure falls back
to CPU texture readback and the existing CPU frame channel. The GPU path is
logged as active only after a live GPU frame is imported and acknowledged. This
experimental path still requires device validation; it does not establish
DMA-BUF support on Aurora ARM64.

For live device verification, build and deploy normally in Aurora IDE.
Launch the manager, open Aurora Store and then microG settings, and
inspect each worker's log. `Embedded GPU DMA-BUF frame imported and
acknowledged` confirms a live frame reached Qt; a fallback warning identifies
failure instead. Exercise redraw, resize/rotation, input and back navigation
in both views, and compare the actual screen with CPU presentation. An ACK
alone does not verify visible pixels or the absence of per-operation CPU
fallbacks. Device GPU/GBM and peer import are not yet verified by this change.
The optional `android_compatibility_layer_embedded_gpu_import_test --gbm-live`
exercises live GBM copying, pixel import, resizing and rejection without a Qt
scene graph; exit code 77 means no suitable GBM/EGL device is available.
Returning from the microG page stops that process after the transition;
cancelling the gesture leaves it running.

Preview orientation and size changes are coalesced in one event-loop turn.
The runtime receives the final viewport and display rotation together, including
embedded workers, instead of relaying intermediate width/height or rotation-only
configurations during a page rotation. This avoids redundant Android relayouts;
the app still needs to render a frame for the new configuration. Android display
density is set from the initial viewport and remains fixed while the app runs;
resizing the window still updates its surface dimensions and configuration.
For standalone previews, Silica's keyboard panel does not shrink the Android
surface: keyboard occlusion is handled by the Android IME inset instead. The
keyboard rectangle is mapped into surface coordinates before measuring the
inset, including when Aurora rotates the page.
All ACL-owned
windows, pages and dialogs, including standalone runtime errors and Android UI,
follow Aurora's system orientation policy; Android orientation requests do not
rotate Aurora windows. Each
generated standalone RPM contains the runtime executable present at build time;
updating the manager alone does not establish that an already installed package
uses the updated executable. Rebuild and reinstall that RPM to test the current
runtime.

The orientation cover tracks the surface sequence attached to Java-rendered
frames, including embedded and shared microG scene, CPU and GPU transports, and
to native EGL frames from the NativeActivity driver. It fades out after Qt
presents a matching frame. In the native-scene path, visible GLSurfaceView
layers also need a matching frame drawn after the configuration was applied.
Unity EGL surfaces created inside its surface-update callback carry the updated
configuration, as do surfaces created later from a native window acquired during
that callback. If Unity acquires the native window asynchronously after the
callback, or a visible SurfaceView layer uses another untracked EGL path,
presentation retains the legacy behavior without waiting behind the orientation
cover. Unknown frames are not treated as proof of a new orientation; stale frames
with a known sequence are still rejected.
SurfaceView layers transported by other paths and device presentation, including
rapid rotations, still require verification.

With Aurora's dynamic orientation policy, ACL-owned screens support landscape
whenever Aurora allows it. An explicit Aurora orientation lock remains
authoritative.

Aurora Store opens as a page in the manager window while its Android process
continues to be supervised across restarts. A completed system back gesture
sends Android Back to the store. If the store requests to go to the background,
the manager page is restored without stopping the worker. Android is paused
when the store page is closed and resumed when it is opened again. This behavior
has not yet been verified on an Aurora device. A later `moveTaskToBack` also requests the manager
without requiring another gesture. Previous-frame history covers recognized
Activity, platform Fragment and supported Compose navigation transitions. The
supervisor recognizes the ProcessPhoenix default-launcher restart used by
known versions of the store; other restart intents are not replayed. It limits
restarts to three per minute, and does not restart after a crash or user close.
If an accepted restart's worker does not exit within 500 ms, the
supervisor terminates it and waits for its exit before starting the replacement.
On manual close, after the worker confirms a successful Android exit and host
shutdown, it has 500 ms to finish teardown. Without that confirmation the
existing seven-second stop watchdog still applies. Manual close never restarts it.
This path still requires validation with the installed store on an Aurora device.
Before Qt tears down the offscreen Canvas surface, the Android main and frame
threads release their own GL contexts. This applies to both pixel and remote
texture presentation, including fallback from remote texture to pixels.
If the worker remains alive after
`host shutdown complete`, its `teardown:`
messages show which destructor boundaries it reached. If it logged `leaving main`
but was still killed, look at process-exit cleanup rather than the Android stop
or host shutdown. GPU builds log which threads release a Canvas context and
how many drawing contexts remain immediately before offscreen surface destruction.
A live owner entry gives the thread ID, OS thread name, first Canvas operation,
and whether its context was ever bound to the surface or is being released.
A zero count rules out a still-live Canvas drawing context at that point, not
the Qt share context or the platform surface cleanup itself. The supervisor still
reports the actual process exit status.

For the current device experiment, the RPM spec explicitly enables all three
options, including when its build directory has cached values from an earlier
build. The detailed log records the GL vendor, renderer and version when the
shared Canvas context is created. Rendering artifacts may occur.
IDE options for a separate CMake build do not change the packaged
configuration.

`tools/native-egl-image-test.c` tests the transport for copying
a pbuffer into an EGL image and importing it in an independent GLES context,
using an EGL fence without CPU pixel transfer. It reads pixels only to verify
the result. Build the optional `android_compatibility_layer_native_egl_image_test` target in the
SDK and run it with a working EGL display.
The test requires EGL image and fence extensions and `GL_OES_EGL_image`; an
unsupported or unavailable display is reported as a failure. Passing does
not verify Qt scenegraph interoperation, device hardware, or production frame
composition.

Open the repository's `CMakeLists.txt` in Aurora IDE and select an aarch64
Aurora SDK kit matching the device's OS version. Build and deploy the
`ru.androidcompatibilitylayer.appmanager` application and launch it on the device.
If the debug launcher passes the desktop `%u` field code as its only argument,
the manager treats it as an ordinary launch, not an APK request.

The RPM build disables optional test targets to speed up IDE configuration.
For tests, configure CMake separately with `ANDROID_COMPATIBILITY_LAYER_BUILD_TEST_TARGETS=ON`
(the default for direct CMake builds), then build the desired test target.
`android_compatibility_layer_preview_theme_icon_test` requires an active Sailfish
theme with its icons; it exits 77 when the theme is unavailable. Run it on a
themed device with `--require-theme` to treat a missing theme as a failure.
Debug builds use reduced debug information for the bundled SQLite amalgamation
to limit build time and object size; other sources keep their normal debug info.
IDE builds from a Git checkout reuse SQLite and private FFmpeg artifacts in
`.prebuilt-cache` at the source root. The cache is ignored by Git and can be
removed to reclaim space. Compiler, flags, source and dependency changes
invalidate entries; incomplete or damaged entries are rebuilt. FFmpeg checks
the compiler and linker search directories and hashes used inputs. It reruns
configure before restoring a cached build, and checks for changes on each
incremental build. If the search paths cannot be checked, FFmpeg is built
normally. An install preserves the built FFmpeg and fails if its inputs changed;
run the build again before installing. After changing the SDK, use a clean
build to recheck SQLite as well. RPM package version and release are removed
from the library build environment and do not invalidate these caches; values
passed explicitly in compiler flags or source inputs still affect the key.
Existing entries remain untouched, but entries made with the previous key
scheme are not reused. Source archives without a Git checkout build
both libraries normally.

Logging is off by default. In the Log tab, select **Enable logs** and confirm
the existing consent dialog to record detailed diagnostics. The warning calls
out that raw logs may contain passwords, tokens, app data, paths and network
addresses, and that standalone snapshots are stored in the shared organization
folder, which other apps in that organization can access. Disabling logging
stops new entries but does not delete saved files.

Standalone processes use the manager's trusted D-Bus `State` only to control
capture. New RPMs publish bounded, atomic per-instance snapshots under
`Aurora::Application::organizationFilesDir(false)`; they do not send raw
standalone events through D-Bus `Append` and do not request `Documents` or
`UserDirs` permissions for logging. RPM metadata enables snapshots independently
of the logging state at build time. Older standalone D-Bus `Append` calls are
rejected. The shared folder is untrusted: snapshots
are validated as bounded ordinary files, but their contents and claimed
application identity are not cryptographically authenticated. The manager
refreshes these snapshots in the Log view. Built-in preview/Store logging
retains its existing D-Bus transport.
When the 32-snapshot limit is reached, a new standalone snapshot replaces the
oldest unlocked valid snapshot. Export logs first if they must be retained.

The Log view shows the combined report in export order. Search filters its
lines case-insensitively without changing the saved report. The Android window
shows up to six short, redacted diagnostic messages while capture is active;
it currently sees only events recorded in the window's own process. It does
not expose raw log lines, Intent contents, or tokens in the overlay.
The feature-tagged rules and their fixed display text are in `overlayRules`
in `aurora/error_log.cpp`: add an entry when a feature needs testing and
remove its entries after the feature is confirmed. Keep the display text
free of private data, and update the focused overlay tests for rule changes.

The detailed report identifies an unconfigured or unavailable snapshot directory
and an empty directory; an empty directory can also mean that snapshots were
already exported. Bounded snapshots retain an initial startup window and prefer
keeping errors when dropping older entries, with a loss count in the report.
Events produced before the standalone process receives the manager's confirmed
logging state are not retained, even if logging is subsequently enabled.

**Save to file** atomically writes one combined
`AndroidCompatibilityLayer-*.txt` report under
`Documents/AndroidCompatibilityLayer-Error-Logs`, with manager history and
available standalone snapshots. It does not import arbitrary files or older
exports from Documents. A partial export is marked in the report and leaves
omitted snapshots in place. After a successful save, only included snapshots
that did not change during export are removed from the organization folder; if removal
fails, the export still succeeds and the UI warns separately. A failed save
leaves the source snapshots untouched. Legacy `StandaloneDiagnostic-*.txt`
files in Documents are not imported automatically.

**Clear log folder** deletes matching saved manager/legacy standalone files in
Documents and standalone snapshots in the organization folder after
confirmation; it does not clear the current journal or unrelated files. Close
diagnostic apps first because active writers may recreate snapshots.
**Send to developer** opens the public Yandex form inside the manager using
Aurora WebView (Chromium). The
form and its system file pickers support portrait and landscape. Single-file
requests use the regular picker; multi-file requests use the system
`MultiFilePickerDialog` and return the full selected list to the form. The form
may still limit how many files it accepts. Check the saved combined report for
private data, then select and submit it manually.
The embedded page returns to the log view when the form reaches its success
page with an answer key. Attachments and failed submissions do not close it.
Opening the form does not create or attach a report, or submit the form. For apps started by the
manager, process IDs and completion, failure or forced-stop categories help
correlate lifecycle events; standalone processes do not have a manager
observing their termination. Raw output may still appear in the IDE. Older
reports created before this change are not modified and may contain private
data. The manager declares the WebView's `Internet`, `UserDirs` and
`DeviceInfo` permissions and depends on the system `ru.auroraos.webview`
package. The manager links against the system WebView using `aurorawebview`
pkg-config metadata, retaining its system CEF search path. The dynamic loader
loads CEF when the manager process starts so it can allocate static thread-local
storage. The manager initializes the system WebView with the original command
line before creating Qt's application; CEF subprocesses enter this same early
initialization rather than launching another manager UI. The report button only
opens the page and does not initialize CEF again. Preview, import and builder actions again launch the manager binary;
they load CEF at startup but do not initialize Aurora WebView. For the native
bridge, the manager process owns a preview child's browser; Android apps still
use their `WebView` API through the Aurora-backed provider described below. The CEF-free
`/usr/share/ru.androidcompatibilitylayer.appmanager/ru.androidcompatibilitylayer.appmanager.runtime`
is a non-executable launcher copied into new standalone RPMs. It and the manager
load one CEF-free native library from
the manager's vendor-common `appmanager/native` directory. On APM-managed
devices, the launcher reads its own installed `aurora.pkg` metadata to select
`/usr/share/common/ru.androidcompatibilitylayer/<certificate-id>/appmanager/native`;
the shared Android runtime and FFmpeg libraries use the same certificate-scoped
directory. The manager
and new standalone RPMs must be signed with the same key for access to this
directory. New packages require the native runtime ABI provided by the manager;
the launcher checks `.native-abi`, dynamically loads the matching
`libacl-runtime-abiN.so`, and resolves `acl_runtime_entry_abiN` before entering
the runtime. A missing marker, inaccessible library, or mismatched entry point
is reported without starting Android. Background workers report failures without
opening a window. No custom RPM capability is used for this check.
Changing this native ABI requires recreating standalone apps unless an explicit
compatibility strategy is provided; existing standalone RPMs are not migrated.

Debug sections for the launchers and native library are kept outside the RPM in
the build directory's `debug-symbols/`, named with the SHA-256 of each original
unstripped file. Preserve this directory for each release; `.gnu_debuglink` in
each packaged ELF identifies its matching file. For debugging, place that file
beside the executable or library, or in its `.debug/` subdirectory.

When the RPM is created, the app's base and split DEX files
are scanned once for `android.webkit.WebView`; nothing is checked at launch. Apps that reference it get a compact
CEF-linked launcher as `/usr/bin/<appId>`. CEF and Aurora WebView remain startup dependencies so their static TLS
is allocated by the system loader. The launcher loads the manager's shared
`libacl-webview-bridge-abi1.so` and resolves `acl_webview_bridge_abi1` before entering the native runtime;
an inaccessible or incompatible bridge is reported and the app does not start. The bridge initializes the system WebView
before Qt, including in CEF subprocesses. Such RPMs depend on
`ru.auroraos.webview` and declare `DeviceInfo`; `Internet` and user folders still follow the app's Android permissions.
A WebView named only in layout XML or loaded from downloaded code is not detected; such an app gets no WebView.
An update that introduces WebView into a previously WebView-free standalone also requires recreating its RPM.
Existing standalone launchers keep their original WebView implementation until recreated. Future manager packages
must preserve bridge ABI 1 for already installed launchers, or those launchers must be recreated.

Bundle inspection detects Java bytecode in the base and accepted split APKs,
including feature splits whose base has no DEX. Native ABI checks still apply.
This fixes rejection of that bundle layout, but does not establish that a
particular Chrome release installs or runs: its original complete bundle and
device execution are still required for that conclusion.
Focused regressions: build and run
`android_compatibility_layer_report_webview_startup_test` with the SDK, and run
`python3 core/tests/apk-split-code/test.py` on a Linux x86_64 host with GCC and
zlib development files. Add `--manager /path/to/built/manager` to exercise
the real store bundle importer with split-only code and rejection cases.

The manager holds bounded activity and detailed histories in RAM and periodically
atomically saves them in its private application files directory. They are
restored when the manager restarts. The oldest output is discarded when a
buffer fills and this is marked in the report. Snapshot write and recovery
errors are shown in the Log page; a malformed snapshot is not overwritten.
The snapshot and its single reusable pending file are each limited to 96 MiB.
Preview/Store processes send events to the manager over an append-only D-Bus
interface; it does not offer remote log reads or accept standalone log content.
Standalone RPMs use organization snapshots. The manager remains running
when its window closes, but Aurora may suspend or terminate it. Events received
since the most recent snapshot (normally up to five seconds, or longer if
writes fail or the process is suspended) can be lost. Delivery is best effort:
queue limits, unavailable services, process termination and platform background
policies can cause loss. Known drops are reported where possible. The interface
uses system-provided process identity for routing, not proof of authorship: remote
events are untrusted and can be forged. Per-source quotas limit their impact.
For log submission the manager requires a nonempty key ID of at most 256
characters and accepts only its own executable (also used by the built-in Store
worker). Version 1 manager log snapshots are no longer read; the existing file
is preserved and a recovery error is reported. Device verification of activation
and sandbox permissions is still required.
Reports include per-manager-process counts of state and append requests,
accepted calls and rejected or limited requests without sender identities.
Clients also send bounded, predefined diagnostic stages and failure categories
without log contents to the manager's public service name, before manager
identification and when their connection status changes. These aggregate counts
are untrusted and may be forged; they do not prove which app sent them. No
log events are sent before manager identification. If the diagnostic request
itself cannot reach the manager, zero requests cannot distinguish an app that
did not start from a connection failure. Counters reset when the manager
process restarts. Standalone processes also emit sanitized connection-failure
stages to stderr (for example in the IDE).
If manager identification fails, the client reports whether the executable
matched and whether the key was empty or oversized, without printing either
value. It also compares the unique and well-known names once for diagnosis;
the comparison does not authorize log delivery.
Detailed events observed after the client starts but before it learns the
manager's detailed setting are not retained; if the setting is enabled, their
count is reported after a connection succeeds. Earlier startup events are not
counted.

The Log page pulley can enable detailed logging after a privacy warning. While
enabled, unfiltered Qt, Android runtime and captured stdout/stderr may include
credentials, application data, paths and network addresses. Its state and
history are also saved privately. Disabling it clears the detailed history and
attempts to save the cleared state immediately; if this fails, the previous
snapshot can reappear after restart. Saved or shared copies are not cleared.
State propagation is
polled, so output around mode changes may be missed or buffered; native output
may be duplicated. No new `activity.log` or `detailed.log` files are written;
the private snapshot has a separate name.
Existing files and older packages are not modified; older packages may continue
using their previous on-disk logging until rebuilt.

GPU Canvas performance summaries are emitted on the next completed frame
after each roughly three-second interval while extended logging is active in
the rendering process. Timing samples are still taken on one in sixteen frames.
For embedded GPU Canvas, `producer_us` includes readback but not submission;
`readback_present` counts presentation readbacks, `readback_gl_us` and
`readback_convert_us` split sampled readback time. On ARM64 the CPU conversion
uses NEON to swap RGBA to BGRA while flipping the rows. `pixel_submit_*` measure
the subsequent CPU pixel submission callback. `qt_wait_us` applies to the
shared-texture path only. These are elapsed times, not GPU execution times.
`readback_cache_*` counts operations satisfied by an up-to-date CPU mirror,
separately from readback attempts. For filters, compare `readback_cache_filter`
with `readback_filter` to see how often a readback was skipped.
Bitmap flush orders submitted drawing without an extra whole-context `glFinish`:
GPU writes already publish a fence, with synchronous completion on hosts without
sync support. CPU readback retains the cross-context bitmap wait and synchronous
`glReadPixels`, but does not drain the whole context with another `glFinish`.
The core calls the flush and read-back that make a bitmap's CPU pixels current
(`bm_settle`) without its graphics lock: other threads keep recording and
drawing other bitmaps meanwhile, and only presenting, copying, flushing or
freeing that bitmap's canvases waits for it.
`filter_fallback_mode`, `filter_fallback_blend`, `filter_fallback_self`,
`filter_fallback_gles` and `filter_fallback_invalid` count why a color-filter
draw used the CPU path; `filter_draw_errors` records GLES errors after the
filtered draw was submitted. Shared-texture presentation does not read pixels
back; `readback_present` applies to the CPU pixel-presentation callback.
The GPU Canvas applies all declared Android color-filter blend
modes (`CLEAR` through `LIGHTEN`) with paint `SRC_OVER` directly to a GPU
source texture for shape and external-bitmap draws. For the outer paint blend,
`DST` is a no-op; `SRC_OVER`, `DST_OVER`, `DST_OUT`, `SRC_ATOP`, `XOR`, `PLUS`
and `SCREEN` use premultiplied GLES blend factors when the selected filter
preserves source coverage (`CLEAR`, `DST`, `SRC_IN`, `DST_IN`, `DST_OUT`,
`SRC_ATOP` or `MODULATE`). Other filter/blend combinations, invalid filter
modes and GLES setup failures retain the CPU fallback. `canvas_copies_gpu`
counts Canvas copies that avoid a source readback; `canvas_copies_direct` counts
the subset that sample a different source bitmap directly. Integer-aligned 1:1
copies support paint opacity and supported color
filters and blend modes. Standalone GLES 2 and 3 also support nearest-neighbor
scaled copies at integer-aligned source and
destination coordinates when no destination pixel center lands on a source
pixel boundary, including independently scaled axes and destinations cropped
at target bounds. With `FILTER_BITMAP`, scaled copies use bilinear filtering
on a GPU snapshot cropped to the source rectangle, preventing samples outside
it. Copies can use a source written by another shared context. Both copy paths
support integer rectangular clips, including closed rectangular paths and up to
eight rectangular difference clips. Ambiguous nearest-neighbor sampling,
nonrectangular or fractional path clips, unsupported paint combinations,
unsupported context combinations, reversed destination coordinates, and shader
setup failures (including unavailable fragment high precision) keep the existing
CPU fallback.
`GPU direct copy profile` samples one in 32 direct-copy attempts that complete
successfully and reports
the summed wall time of preparation, GL state setup, drawing, state restoration
and synchronization. These are CPU-side elapsed times, not GPU execution times.
`GPU direct copy restore` breaks the same sampled restoration interval down into
vertex state, program and texture bindings, raster and blend state, enable
switches, and framebuffer restoration. The additional clock reads add some
measurement overhead.
`GPU direct copy targets` counts sampled successful copies preceded by a
successful direct copy to the same canvas with no intervening scoped GPU Canvas
callback, and those whose destination or default framebuffer was already bound.
Nested scoped callbacks count separately; unscoped operations are not tracked.
During display-list playback, direct copies may retain the destination
framebuffer until the end of the frame. The original default draw framebuffer
is restored before presentation; nested callbacks still restore their own state.
For Bitmap-aware GPU hosts, a Bitmap's texture persists across Canvas
operations. Eligible draws reuse a current source texture without creating a
temporary Canvas or source framebuffer. Flush orders GPU work without
necessarily updating CPU pixels;
CPU pixel access, encoding and operations that need a CPU image materialize
the current pixels. CPU writes invalidate the GPU copy before its next use.
GLES 3 shared-context writes and direct source reads use sync fences for cross-context ordering;
CPU-to-texture uploads, including the first upload of a new Canvas bitmap, publish the same
fence instead of draining the context with `glFinish`;
contexts without sync-object support retain the blocking completion fallback.
Core self-draws do not force a readback: eligible draws, including overlapping
copies and standalone GLES 2/3 scaling, use a GPU snapshot; unsupported cases materialize
the CPU image as needed. Text shaping, measurement and glyph-outline generation
remain CPU-side through Qt, while the GPU Canvas renders the resulting outlines.
Embedded previews use CPU Canvas from startup if the GPU channel or EGL
DMA-BUF export is unavailable. They do not use GPU readback as the startup
fallback: readback still needs a current EGL context on the drawing thread.
Standalone shared-texture presentation is unaffected.

Older standalone RPMs may continue their previous `StandaloneDiagnostic-*.txt`
behavior in Documents, but their D-Bus append requests are rejected. Current
RPMs use the shared-snapshot format and do not require a
logging option at build time. Their snapshots are bounded and atomically
replaced per process. They can contain private data and are accessible to
other apps in the same organization; the manager treats both the folder and
snapshot contents as untrusted. Existing legacy files are left untouched and
are not folded into exports automatically.

Standalone RPM generation is available on an app's library details page.
Settings can also automatically create an RPM and open the system installer
after a successful library import. This option is off by default. Imports
are queued for RPM generation if another build is in progress; the system
installer may require confirmation, and opening it does not confirm installation.
A successful import displays a banner when the library is not currently visible.
An indeterminate progress bar shows the current inspection, build, signing and
save stages; it does not estimate remaining time or report installer completion.
The SDK signer appends a CMS trailer; the SDK's generic `rpm -Kv` reports
digest mismatches for signed packages, including SDK-built packages. Signed
test packages install and their headers and files verify in an isolated SDK RPM
database with signature checks disabled. Signature acceptance and standalone
launch still require device verification. Each generated RPM
has a new application identity, its own launcher, icon and private data; new
packages use the APK and splits in the manager's shared library. It starts with empty data and does
not copy or delete the original app's data. Close the Android app before
generating its RPM. Symbolic links to files and directories are packaged as
independent copies; inaccessible or cyclic links and links to the original
app's private data are rejected.
The RPM is signed with the public Developer Mode test key,
saved with the app in the manager's library, and opened in the system installer
for confirmation. On the next standalone status check, a versioned installed
marker matching a cached RPM removes that RPM and its cache metadata. Cancellation,
an unknown outcome, or an unversioned marker leaves the cache available for retry;
other cached versions and the app identity mapping are preserved.
The saved RPMs are also removed with the library entry; avoid
removing it while the installer is still reading a package. Whether the system
installer can access the private storage requires device verification. New
packages share the manager's native runtime; their signature, library access
and standalone launch require device verification.
Older shortcut RPMs may share app data with the main app.
The manager ignores old APK layouts without `active` and leaves their files in
place; they are not automatically migrated or displayed in the current library.
The remaining current-format applications continue to load.

The manager periodically records standalone installations it can verify from
their shared installed markers, keeping the observation in its private data.
When a previously observed standalone is removed, the next library scan deletes its shared APK set, generated RPM cache
and shared component description, without a quarantine period. It leaves the
manager-side Android app data and shared runtime intact. A running app's lock
defers cleanup, and an unavailable or invalid installation status never causes
deletion. Cleanup runs only while the manager is running (or on its next start).
If the manager was never running while the standalone was installed,
it cannot distinguish its removal from an app that never had a standalone and
therefore leaves the library entry alone. This mechanism assumes standalone RPMs
are not updated or reinstalled; device behavior remains unverified.

New standalone and shortcut RPMs render Android app artwork as white,
translucent tonal shapes over a softly graded square, with safe margins and
light from the upper left. Artwork with three substantially different colors
uses a softly blended field sampled from the original palette, even when one
color dominates the edge. Otherwise a clear chromatic outer background supplies a
saturated single-color field; when the source has no such background, its
single-color artwork supplies a matching field, while multicolor artwork
supplies a spatially sampled field that preserves its gradient instead of
averaging it. Background selection analyzes a separate copy and can exclude a
uniform border or chromatic backing from that analysis. White and near-white
elements are removed throughout the artwork, including interior details; an
entirely white drawing can therefore disappear. When a white backing is
recognized, the remaining artwork is enlarged proportionally around its original
center until the white backing extends just beyond the image; artwork bounds
only limit this enlargement to avoid cropping. Detection follows the visible
contour, including rounded backings with transparent corners; a disconnected,
faint neutral rim may be removed as a backing shadow. This is approximate and
can also remove similar faint translucent details. Backing edges may therefore
remain inside the image, especially for rectangular sources. Otherwise the
original bounds determine position and scale; transparent padding is removed. No extra adaptive
mask is applied. The brightest remaining color group is opaque white; opacity
differences between groups are weighted by their original RGB color differences,
so nearby shades remain close. Each disconnected part of the remaining artwork
is processed independently, with diagonally touching pixels considered connected.
Source transparency is preserved. With two color groups within one part the levels
are 100% and 50%.
Connected gradual color transitions, including low-range and coarsely sampled
gradients, are treated as one element, while the
background still uses their original colors. Detection is approximate and can
combine adjacent details connected by a gradual transition.
Very bright background colors are darkened without changing hue and saturation.
Aurora applies its own launcher shape using `IconMode=Crop`.
The result is an approximation of the
[Aurora icon guidelines](https://developer.auroraos.ru/doc/5.2.1/ui_kit/icons),
not a replacement for a custom-designed icon. Existing installed RPMs are
unchanged until regenerated and installed.

On a repeat request, the manager reuses its last signed RPM only if its contents
and generation inputs still match, including the manager RPM version and release,
APK and splits, launcher, runtime ABI, QML, settings and app permissions. Cache
entries created before manager-version tracking are rebuilt once. Otherwise it builds a new package and
removes the previous internal RPM after publishing the replacement. Importing
an identical single APK retains the cache; an approved different APK for the
same package replaces the library copy and invalidates that cache. Existing
split installations cannot be replaced by a single APK. Installed standalone
packages and their data are not removed by these operations.

The manager uses a native SplitView below the full-width library AppBar, with
one active panel in portrait and up to two in landscape. With two panels,
the library, catalog or settings on the left take two thirds of the space,
and the right panel takes the remaining third. Settings open on a
separate page in the main PageStack and have their own SplitView for APK selection.
The settings AppBar belongs to the settings pane; the APK picker occupies the
full height of its own pane.
The installed app information panel opens in the library's SplitView and is
read-only, without a pulley menu or permission controls. Library deletion is
confirmed by a native Dialog in a PageStack inside a separate panel of the library SplitView.
Library APK/bundle selection and Google services APK selection also use the native
FilePickerPage in a PageStack inside SplitView, retaining the system directory navigation.
Google services import confirmation stays in that pane and returns to settings after acceptance.
Previously saved dangerous-permission group choices remain embedded into newly generated RPMs; this
does not change RPMs already installed. Android permission checks use the
selection, and denying camera, location or nearby devices also disables the
corresponding device bridge and Aurora permission. Denying any shared media or
storage group disables all shared-folder bridges, not private app storage.
File-picker access selected by the user remains available. These controls are
not a security sandbox: not every Android or native-code access path is covered.
The host's own Aurora permissions also apply. Device behavior requires verification.

At Android app startup, the runtime uses the current Aurora ambience highlight
colour as the seed for Material You system colours. Apps that use their own
colours may not follow it; ambience changes take effect on the next launch.

When a standalone Android app requests installation of a single APK, Megler
copies a bounded snapshot to Downloads and opens it with the system file handler.
Select Android App Manager if necessary. The manager inspects and saves
its own APK copy in the library, where an RPM can be created again or the saved
copy removed. Removing a library entry does not uninstall a standalone RPM.
The exported file remains in Downloads. The handoff cannot report the result of
the system installation to the requesting Android app, so that app receives a
failure status even when the file handler opens. Split APK installation requests
are not supported by this handoff. This flow requires device verification.

Android uninstall requests show instructions to remove the application from the
Aurora application screen. When the dialog closes, Megler checks the standalone
marker and reports success only if an observed installed marker is now absent;
an unchanged or unverifiable state is reported as failure. It does not remove
the application automatically. The dialog and removal flow require device
verification.

The manager also registers for XAPK and APKS files. On systems that identify
these bundles as ZIP, it is offered as a ZIP handler too; ordinary `.zip` files
are rejected. Opening a bundle inspects it before adding its APKs to the
library. File association and handling require device
verification.

Android preview windows provide native application covers with media information
and up to three actions, when supported by the app; media actions take priority
over dynamic shortcuts. Covers can also show PUBLIC notification text and
progress from the current app process, subject to notification and channel
permissions. Sensitive cover data and actions are hidden when the device is
locked or its lock state is unknown. With no cover data, an unlocked device and
a running app with a frame, the preview requests the system window snapshot.
Custom covers are restored when data arrives or the lock state becomes locked
or unknown. Android FLAG_SECURE does not prevent this snapshot request.
Actual snapshot display, freshness and asynchronous clearing on lock require
device verification; the diagnostic marker confirms only the mode request.
Background-process notification IPC is not implemented. Dispatching a shortcut
does not guarantee that its Activity opens.

Android apps run in their own preview windows. Text uses Qt's system fonts
and glyph outlines. Common filled text uses antialiasing; other text styles
still use the test renderer. Embedded TrueType and OpenType fonts are
registered with Qt for the preview process lifetime. Qt selects fonts by
family and style, so a name collision can select a different face; font
collections and variations are not fully supported. Colour emoji are not
supported. Other graphics, including gradients, are
simplified. This is not a production graphics backend. The preview uses a
full-screen surface at the window's native pixel size, without an on-screen
Back or Close menu. The Aurora back swipe sends Android Back
experimentally; device verification is still needed for touch gestures,
keyboard dismissal and picker cancellation. After a completed swipe, a back
arrow remains visible until a frame different from the one captured at Back
is received, or for up to five seconds. This is only a best-effort
approximation: the different frame might be unrelated to Back or already
in flight. A picker request interrupts the wait. If the image does not change,
the preview returns to the current frame at timeout without closing the app.
The primary mouse button is translated to touch, including dragging. The
surface also forwards touchscreen contacts with distinct, stable Android
pointer IDs, including through embedded-preview IPC. Pinch gestures are no
longer reduced to a single mouse drag. Touch cancellation clears the gesture
when navigation takes the grab or the surface changes size; touches starting
at the back-swipe edge remain stealable by Aurora navigation. The touch
sequence also owns the Qt mouse grab: both keep-grab flags protect contacts
starting away from the edge, because Qt 5.6 navigation filters can synthesize
mouse events from touch. Stealing either grab cancels the Android contacts,
and ending the touch sequence releases the mouse grab. Coordinates use
the displayed image bounds in portrait and landscape. Synthetic mouse events
from those touches are ignored to avoid duplicate gestures.
The mouse Back button invokes Android Back. Java guests receive wheel input
as Android mouse scroll events with both axes and modifiers, not as touches.
Real mouse hover reaches Java views in direct and embedded previews, with exit
on leaving the displayed frame or when a press takes over. It is not sent by
touch-generated mouse events or forwarded to NativeActivity, Unity or native CEF.
The pointer is mapped through the visible surface in either orientation.
The standard scrolling widgets and native CEF WebView accept these events.
Backends without a generic wheel route retain the short touch-swipe fallback.
Hover and secondary and middle buttons are not supported. Physical input on
an Aurora device is not yet verified.
Image decoding and encoding use Qt's image codecs, including PNG and JPEG
when the corresponding plugins are installed.
Ordinary Android-rendered fields still use the keyboard bridge's committed text
and editing keys; complex input methods and replacement remain limited there.
An AlertDialog whose custom view is a direct, single-line platform EditText uses
a native Silica TextField for up to 32768 UTF-16 code units. Its ordered protocol carries text, selection,
preedit, revisions and acknowledgements through both preview transports. Android
Editable, filters and TextWatchers remain authoritative; concurrent application
insertions survive user replacements. Overlapping edits remove only surviving
original characters, preserving application insertions as well as new user text.
Back and dialog buttons wait for pending text, including the last composition;
IME actions share the same ordered channel. Unsupported fields and changed editor
types retain the Android-rendered path. The native editor is not yet a general
replacement for arbitrary EditTexts, custom input callbacks, custom transformations,
subclasses or multiline controls.
Audio output uses Qt Multimedia for stereo PCM; device routing, automatic
recovery and background media policy are not implemented.
The preview's MediaCodec host currently provides MP3 only, not H.264, H.265
or AAC. Its whole-file media host decodes MP3 audio through Qt Multimedia's
QAudioDecoder when the device has a compatible decoder plugin; it does not
decode video or AAC. Seeking restarts MP3 decoding from the beginning and
discards samples up to the requested position, so long seeks can be slow
and fail after a timeout. Only little-endian 16-bit mono or stereo decoder
output is accepted; unsupported formats and decoder failures are logged.
Duration is provided by the Qt backend and may be approximate or unavailable.
The host has been exercised in the x86 SDK but not on an Aurora device.
Android video playback is not yet supported. The shared MediaCodec input normalizer accepts
Annex-B and 1-, 2- or 4-byte MP4 NAL lengths from avcC/hvcC records for a
future video decoder; this does not add a decoder or verify device playback.
Android applications use Aurora's native engine for WebView through the bridge
described below; Android's own Chromium WebView is no longer shipped; the same engine also handles the manager's feedback form.
The experimental camera bridge supports CPU-accessible NV12/NV21 preview
frames. Autofocus, macro focus and torch are available only when the Qt camera
backend reports the required capabilities. Android Camera and camera2 JPEG
captures use native `QCameraImageCapture` at resolutions reported by the
backend. Some backends tie the preview resolution to the JPEG setting; the
requested still resolution is applied for capture, then the preview-compatible
JPEG setting is restored.
When Wayland does not report a native screen orientation, the Android display
uses a portrait reference, consistent with the camera bridge's existing fallback.
This is an assumption and may be incorrect on a landscape-native device.
An experimental sensor bridge exposes supported physical sensors. Android file
requests support single and multiple selection through the Aurora picker.
Image capture requests open a QtMultimedia camera screen with explicit capture,
confirmation and cancellation; its still-image quality depends on the device
backend. Video capture requests are not supported. The camera screen requires
the QtMultimedia 5.6 QML plugin at runtime. Camera controls, the capture
screen and multiple selection require verification on a device.

Android `ACTION_VIEW` and `com.android.camera.action.REVIEW` image intents can
open Aurora's native image handler through RuntimeManager OpenURI when the host
supplies `open_image`. File and content URIs are read through the Android
caller's ContentResolver; a bounded copy is published under
`Pictures/.androidcompatibilitylayer-viewer`, without exposing the provider's
private path or changing the original. Images are limited to 64 MiB each; the
cache is limited to 64 files and 256 MiB. Copies survive caller shutdown and are
pruned after 24 hours on a later request. Read, access, launch and timeout
failures are reported; a successful OpenURI reply means system acceptance, not
verified rendering. Explicitly addressed Android handlers remain unchanged.
Native viewing requires verification on a device.

The experimental Bluetooth LE bridge reads adapter state and discovery results
from BlueZ over system D-Bus. Aurora's `Bluetooth` permission is required.
BlueZ's exposed device properties are converted into approximate advertising
data; the original packet bytes, manufacturer/service data, and connectability
are not included. Active and passive scans use the same
BlueZ discovery operation. GATT connections, service discovery, reads, writes,
notifications, MTU requests, pairing, and opening Bluetooth settings are not
implemented and report failure. Test adapter access and scan behavior on a
device; the local test covers only address and advertising-data conversion.
If an Android app does not stop within five seconds, its isolated process exits
with an error; the controller reports the failure.
The optional `android_compatibility_layer_preview_text_test` CMake target exercises glyph outlines
and text measurements; run it in a Qt GUI environment with real system fonts.
Pass one or more TrueType or OpenType file paths as arguments to test embedded
font loading, source-byte lifetime, derivation and concurrent registration.

**Add APK or bundle** imports a standalone APK or an `.apks`/`.xapk` bundle
into the organization's shared APK storage after inspection. Bundle splits are
stored with the base APK and supplied to the Android runtime when the app
launches. A complete standalone APK can replace an installed split set while
preserving app data. XAPK expansion files for the app's `Android/obb` and
`Android/data` directories are published in shared storage for manager and
standalone runtimes; existing files are retained rather than replaced. When
an update requires a new standalone RPM, the APK set and the new expansion
files stay staged until that RPM's installation is confirmed.
Android `PackageInstaller` sessions can submit a base APK and up to 96 splits.
An inherit session containing only splits adds components to the matching
installed version without creating a new RPM. Close the target app before
adding components; they become available on its next launch.
The importer keeps splits
for the runtime's supported ABI, nearby screen densities, selected languages
and feature splits up to the runtime limit. APKMirror `.apkm` bundles are not
supported. The Library lists apps alphabetically and shows the most used apps
first; the limit is configurable from 0 to 10 (default 5).
Tablets use two columns and offer even limits, rounding up any odd limit saved
on a phone.
Tap an app to open or switch to it.
Its context menu offers app information, force stop and removal with data.
Android context menus from registered views use the native menu bridge for
text items, including submenus and checked states. List long presses retain
their Android row information; custom view groups can supply their own
`ContextMenuInfo`. Item drawables are rendered into bounded images and shown
using Silica icons, preserving their current state and tint. If initial rendering
fails or the native host is unavailable, the existing Android popup is used;
an icon rendering failure during an update closes the native menu. Icons
exceeding the transport budget are omitted without disabling menu actions.
Custom menu header views and header icons are not supported.
Compose popup menus use visible accessibility actions inside a declared pane,
excluding its outside-dismiss scrim and pane lifecycle controls. Anonymous
clickable containers are traversed rather than treated as a single menu row.
Structural ancestors do not override the visibility of their accessibility
children. Empty or delayed semantics keep the Android popup visible and
recognition remains active until its window is removed; an empty native menu
is never opened. Model diagnostics contain counts only (nodes, panes,
containers, rejected rows and candidate rows), not labels. The open request
records the final row count after transport limits, and QML logs the actual
popup-open event separately.
Standard AlertDialog titles can include a static Android drawable, rendered as
a bounded Silica icon alongside the native dialog. Animated icons, unavailable
images and oversized payloads retain the Android dialog. The icon is refreshed
with the dialog state; appearance still requires device verification.
AndroidX AppCompat and Material Components alert dialogs (including
MaterialAlertDialogBuilder) use the same native Silica dialog page. They are
recognised by the AlertController layout ids (`parentPanel`, `contentPanel`,
`buttonPanel`) rather than class names, so shrunk apps work while their
resource names remain. Title, message, title icon, positive/negative/neutral
buttons, plain item lists, single- and multi-choice lists, and a single plain
`EditText`/`AppCompatEditText`/`TextInputEditText` are carried over; button
presses and list choices are performed on the Android views, so the app's
listeners, deferred dismissal and checked states stay authoritative. Changes are
picked up on the next pre-draw. Links, checkboxes or other controls in a custom
view, images, progress bars, web views, additional lists, key listeners and
obfuscated resource names retain the Android dialog; a Back press the app
consumes without dismissing also returns to it. Appearance and AndroidX
behaviour on a device still require verification.
Jetpack Compose `Dialog` and Material 3 `AlertDialog` semantics are also read
through Compose's accessibility-node provider and displayed on the native
Silica dialog page. Text, headings, buttons, radio/checkbox choices and simple
clickable choice rows keep their labels, enabled/checked state and click
actions. Editors, links, sliders/progress, scrollable or nested interactive
content, Android views outside the Compose host and unsupported semantics keep
the Android dialog instead. Semantics that have not arrived yet are retried
briefly during pre-draw; model changes are synchronized while the native page
is open. The host tests exercise landscape configuration and action/state
mapping, but Compose behavior and appearance still require device verification.
Standard Android time picker dialogs use Silica's TimePickerDialog when their
content and buttons are unchanged and the picker is enabled. Programmatic
time or format changes while it is open close the native page and leave the
Android dialog available. Stale selections or an unavailable native host also
leave the Android dialog available. Time picker appearance and gesture handling
still require device verification.
Standard date picker dialogs use Silica's DatePickerDialog for supported dates.
Dates outside Android's minimum and maximum cannot be accepted; selections are
also checked against those bounds before delivery. Silica's calendar still
allows navigating outside the range. An invalid or stale selection, or a programmatic date or range change,
closes the native page and leaves the Android dialog available. Closing the
native dialog waits for page-stack transitions and removes its year-selection
page first. The nested-page transition and back gesture require device
verification. Inline DatePicker and TimePicker widgets, custom picker dialogs
and application-library pickers retain their Android implementation.
Plain Android Toast messages use Silica's NoticeItem, with Android's short and
long durations and cancellation. The toast channel is independent of native
menus and dialogs. Custom views, placement, styled text and oversized messages
continue to use Android's toast window. NoticeItem is private SDK API and its
availability and appearance require verification on the device.
Standard ProgressDialog instances use Silica's BusyIndicator or ProgressBar,
with Android-owned progress updates and button actions. Custom progress
drawables and horizontal secondary progress remain in the Android dialog.
In native scene composition, standard framework ProgressBar widgets also use
Silica BusyIndicator or ProgressBar. Their Android drawing is retained locally
when the scene cannot substitute a native control. Custom drawables and tints,
RTL widgets, subclasses and app-drawn indicators remain unchanged; SeekBar and
RatingBar are not substituted. The secondary value uses a dimmed native
ProgressBar underneath the primary one. Device appearance still needs checking.
AndroidX `SwitchCompat`, together with Material's `SwitchMaterial` and
`MaterialSwitch` that inherit its drawing, is drawn as Silica's Switch in
native scene composition (a Silica-style Canvas fallback elsewhere). Its
`onDraw` is hooked at app start; the switch is placed over SwitchCompat's track
and thumb bounds, and is on when the thumb is past the middle of the track, so
drags and animations are followed. Only the drawing is replaced: touch, drag,
checked state, focus, accessibility, the label and the Android background or
ripple stay SwitchCompat's. On/off text inside the thumb, empty drawable bounds
and classes renamed or reshaped by R8 keep the Android drawing; the overlay
reports `SwitchCompat hook ready`, `native` or `kept Android`. The schema was
checked against appcompat 1.3.1 and 1.7.0 with Material 1.12.0 on the host (the
support-library `android.support.v7.widget.SwitchCompat` is hooked by the same
check but was not inspected); device appearance still needs checking.
Material Components `LinearProgressIndicator` and `CircularProgressIndicator`
are drawn as Silica controls in native scene composition: determinate linear
indicators as ProgressBar, determinate circular ones as a square ProgressCircle
centred in the view, and indeterminate ones as BusyIndicator sized from the
indicator's dp size. `BaseProgressIndicator.onDraw` is hooked at app start;
progress, maximum, indeterminate switching, visibility, touch and accessibility
stay with the Android view. Show/hide animations, colours, track thickness and
the wavy shape of Material 1.13 are not reproduced (the Silica controls are flat).
Inverse tracks (right-to-left, or start-to-end/end-to-start resolved against the
layout direction), subclasses with their own `onDraw`, hidden or empty drawables
and indicators drawn outside the native scene keep the Android drawing; so does
a linear indicator whose direction cannot be read (R8 removed
`getIndicatorDirection` and the spec has more than one unnamed boolean), and
classes renamed by R8 are not hooked. The overlay reports `Material progress
hook ready`, `native requested` (linear, circle or busy) or `kept Android` with
the reason, and `Silica widget ProgressCircle active` once a circle is shown.
The schema was checked on the host against Material 1.4.0, 1.6.1, 1.9.0, 1.12.0
and 1.13.0; device appearance and acceptance of the clipped linear capture
still need checking.
Compose accessibility-backed check boxes, radio buttons, switches, sliders
and progress indicators can also request the corresponding Silica controls in
native scene composition. Recognition is restricted to standard accessibility
classes, fully visible draw modifiers with bounds matching their semantics,
and controls without merged text. Buttons, fields, clipped controls and
unknown semantics retain Compose drawing. The hook wraps only
the individual Compose draw modifier, leaving its state, accessibility actions
and Android input in control. RangeInfo values are retained by the framework
accessibility bridge. Synthetic host tests cover state and range mapping, but
real Compose draw structure, layout behavior and device appearance have not
been verified.
The back gesture starts only at the screen edge, allowing horizontal swipes
elsewhere in the app. Aurora Store uses a 16 dp edge zone; other apps use 32 dp.
After a completed gesture, a captured previous screen or current frame stays
visible until Android handles Back and its fresh frame arrives, with no added
hold or blur. A five-second watchdog releases the preview if either is missing.
When no frame is available, synthetic glass still fades for 500 ms after a
handled Back result.
When neither a previous screen nor a current frame is available, the
embedded Store and standalone windows share the same synthetic glass background.
This background is not a captured Android screen and requires no frame readback.
The first three completed back gestures show a short hint on the previous page.
The back preview can also retain a presented screen for a platform
`android.app.FragmentManager` transaction that replaces one visible fragment
with another in the same container and adds a back-stack entry. It is accepted
only after the transaction succeeds, with no intervening frame handoff.
Failed, multi-operation, hidden, headless or other unsupported fragment changes clear
the previous-screen cache; existing frame-generation and GPU composition guards
still apply. AndroidX Fragment, WebView and arbitrary in-Activity routers have
no verified navigation hook here; the preview falls back to a current
frame or synthetic glass when a previous frame is unavailable. Compose
Navigation additionally reports a root only for Aurora Store's single
`Screen.Main` entry and microG's `SettingsFragment`; unknown destinations are
not inferred from a missing frame. For these confirmed roots, the embedded
page becomes transparent during Back so the exact manager page underneath is
visible, and a completed Back returns to that manager page.
`tools/fragment-navigation-test.ps1` compiles only the changed Java classes and
runs the real transaction/frame-tracking code with isolated native UI fixtures.
Pass `-Jdk`, `-FrameworkClasses` (an existing compiled framework) and a new
`-Output` directory; it does not rebuild the framework DEX or application.
Apps persist across restarts and run in separate processes with their own data
directories. Aurora may decline window activation; use the system app switcher
in that case. Close an app before removing it. Bundle and standalone APK
updates are not supported; an existing installation and its data are left
unchanged if the same package is selected again. This does not install
applications into Aurora.
Closing a standalone app window pauses its Android activities. Megler keeps
that process alive only while it has an active service, scheduled job or alarm,
and the launcher icon's `Start` intent can reopen the window while the process
still exists. This state is process-local: Aurora may suspend or terminate the
process. Jobs remain process-local; supported own-package alarms are restored
when that Android runtime next starts. The standalone's nearest-alarm worker and
separate periodic BackgroundDelivery task can also restore alarms and pull durable shared FCM
without reopening a window, subject to the scheduling and device limitations
described above. This does not guarantee continuous background execution.
Only trusted APKs and bundles should be used: Android app permissions and
isolation are not implemented, so code can access Megler's Aurora permissions
and data.
Megler requests Aurora's Internet, UserDirs, Camera, Sensors and Audio permissions; Android apps can
use these permissions too.
Standalone RPMs instead derive Aurora permissions from the APK's requested Android permissions
and any previously saved permission-group choices. Internet is included when requested by the APK; Audio is
included for playback. Android groups without an Aurora equivalent cannot be mapped one-to-one,
and selecting a permission does not implement an unsupported Android feature. Permissions are
fixed when the RPM is built. Without access to shared folders, APK handoff and saving error logs
to Documents may be unavailable.
Previously saved resolution, language and region, theme, and fixed-location
settings remain effective, although they can no longer be changed in the manager.
For standalone RPMs, these choices are captured when the RPM is created; system
language, theme and location are resolved by the standalone app at each start.
The default surface size is native.
**Additional Aurora elements** is off by default when no preference has been
saved. In that mode apps draw their own Android elements instead of Aurora
replacements for controls, menus, popups, dialogs, toasts, app bars, text
overlays and theme icons. Enabling it allows these native Aurora elements.
The existing `runtime/androidUiOnly` setting is retained with inverted
semantics, so previously saved preferences keep their behavior.
`android.webkit` still uses the native Aurora WebView (see "Android Chromium
provider removed"). The value is read once per app process,
so it applies the next time an app is opened; a running app is not switched.
Standalone RPMs capture it when created (the RPM cache key includes it). The
library checks the selected app's cached RPM only when Install is pressed;
if it is missing or outdated, the manager builds a new one before opening the
installer. Some phone services stay Aurora's because the Android
runtime has no Android counterpart to return to: the keyboard (no Android IME),
the file, photo and camera pickers (no DocumentsUI, photo picker or camera app;
`megler.Pickers` answers intents that would otherwise throw
`ActivityNotFoundException`), the camera hardware backend and notifications.
Standalone apps do not reserve the Aurora edge-swipe Back gesture in this mode;
touch input reaches the Android app instead. The app's log records `ACL native-ui: ...`,
the core log `phone: native Aurora UI is on|off`.
Device location uses Qt Positioning and the Aurora Location permission.
Its source, device permissions and updates require verification on Aurora.
The host permission is shared with the Android guest; it does not provide
individual Android-app consent isolation. Fixed coordinates simulate a position.
microG is the Google services provider when its APK is available, including for
previously saved `none` settings. Without an APK, including when a previously
selected file has been removed, the effective provider is `none` and apps start
without Google services. Android package and service queries do not advertise
Google Play services when its APK is absent. Invalid or unreadable APKs remain errors. It is not
downloaded automatically. When opened with
Configure, it downloads the latest official GitHub release if no microG APK
is selected. Updates can download the release or select a local
microG or Companion APK; the manager identifies the package automatically.
An imported Companion provides package information and resources to apps but
its code is not run. Downloads are checked against GitHub release metadata; local updates work
offline after explicit confirmation. APK signatures are not verified. Updates preserve app data and
require all running Android apps to be closed. The downloaded microG APK is
used by subsequently opened apps. Google account sign-in through microG has
been confirmed on an Aurora ARM64 tablet; that does not confirm individual
Google APIs or Play Integrity. No Aurora Wi-Fi scan host is
connected for Android apps. In microG settings, a completed Aurora back
gesture returns to the manager and closes the settings instead of sending
Android Back. A canceled gesture leaves the settings running.

The manager's account list reads display names and cached avatar images from
microG's local profile database and image cache. It does not download avatars;
when a name or cached photo is unavailable, the list uses a generic account
label or the system user icon. Profile data is not included in diagnostics.

The manager also exposes an experimental D-Bus `GetProvider` method at
`/ru/androidcompatibilitylayer/appmanager/microg` on
`ru.androidcompatibilitylayer.appmanager.microg`. It returns only the manager's
effective provider `microg` or `none` according to APK availability; it does not
guarantee that the APK is valid or the service is working. The D-Bus launch command starts the manager without creating its
window. A normal launch or an incoming APK request creates the window in that
same process. An idle windowless process schedules exit after 60 seconds;
system suspension or termination may change that timing. The desktop launcher,
D-Bus activation, sandbox permissions, simultaneous clients and APK handling
still need device verification. Closing the window exits the manager; a later
request may activate it again.

Standalone exports use the shared worker (except the microG app itself).
Older standalone packages may need to be re-exported to obtain the required
D-Bus permissions and startup contract.

`OpenClientChannelWithMetadata()` takes bounded APK metadata and returns one Unix stream FD plus the
manager-resolved UID, virtual PID and package, only after the worker accepts that
same identity. The standalone verifies the reply's unique D-Bus sender through
Aurora `IdentifyByBusName` and holds its dedicated connection until guest teardown.
The host transfers the bootstrap directly into the core, not through guest
arguments or environment. The guest installs its UID before ApplicationInfo is
cached and its Binder router before Application construction or provider startup.
Shared GMS binds fail explicitly on unsupported intents or disconnect; they do not
silently start a local microG. If the shared service is unavailable, the app starts
without Google services and records the error.

The optional CMake target `android_compatibility_layer_shared_microg_startup_client`
opens the same verified channel and runs a real guest APK through
`megler_run_headless`, without BinderGuestTest-specific expectations. Its arguments
are `APK DATA ANDROID_ROOT PICTURES WAIT_MS`; `PICTURES` is reserved for fixture
compatibility and unused. It logs the manager's UID/PID/package and guest output,
stops after `WAIT_MS`, and waits up to another 15 seconds for guest teardown before
failing. `--bootstrap-check` checks native FD validation and ownership separately.

The export registry is a package mapping, not APK attestation. PackageManager's
synthetic GMS version/signature are not verified metadata of the worker APK.
This is not proof that Google login, arbitrary Google APIs or Play Integrity work.
The real Aurora/Sailjail identity, D-Bus FD forwarding and sandbox permissions
still require device verification. The separate `dbus-identity` test clients
provide an identity check without accounts or secrets.

The experimental `InspectCaller` method resolves the actual D-Bus sender using
Aurora's `IdentifyByBusName` and returns that sender, executable and key ID only
to the caller. It accepts no claimed identity and limits concurrent lookups.
Errors are returned instead of treating unidentified callers as trusted.
Identification is not authorization: a key ID, especially the public developer
test key, does not establish trust in an APK. Nothing in this method grants
access to account data, and device sandbox behaviour still needs verification.

Standalone APK handoffs and child log forwarding check the manager's unique
D-Bus identity against the legacy `/usr/bin/ru.androidcompatibilitylayer.appmanager`
path or the versioned `/opt/app/ru.androidcompatibilitylayer.appmanager/<version>/bin/ru.androidcompatibilitylayer.appmanager`
path. Both require a nonempty key ID of at most 256 characters.

For local checks, build `android_compatibility_layer_manager_lifecycle_test`
with test targets enabled. Run the binary under `dbus-run-session`, and run
`sh tools/manager-lifecycle-test.sh <path-to-test-binary>` for activation and
restart on an isolated bus. The optional `--actual-manager <path-to-manager>`
test mode uses Qt's `minimal` platform plugin and a temporary configuration.
These checks do not reproduce the device sandbox or launcher.

The manager's cover shows the library and offers actions to choose an APK,
save the log, and open Aurora Store. The library pulley also opens the store.
Aurora Store is hidden from the manager's library view but remains in the
underlying library. It runs in a separate preview process on a page in the manager
window; reopening it reuses the running process. Opening an installed app from this Store page
queues the launch without waiting on the Store UI thread; the manager still
handles launch failures, including a missing standalone installation. The
RPM installation offer follows the current manager page in portrait and
landscape and keeps both actions visible when the message needs to scroll. The
immediate callback result indicates that the request was queued, not that the
app started; a failed or unverified manager reply is logged.
Settings allow installing or updating it
from GitLab or a local APK. These imports stay in the manager's library even
when automatic standalone RPM installation is enabled. Signatures are not
verified. Updates preserve app data and require the store to be closed. The Android store's operation,
sign-in and compatibility on Aurora have not been verified.
Online microG and Aurora Store downloads show their progress in Settings and in
system notifications. Release checks, unknown download sizes and APK
inspection use an indeterminate indicator; closing the app stops its downloads.

The Log tab shows recent controller and app output in a bounded in-memory
buffer, with explicit notices when output is truncated or cannot be forwarded.
It can be copied or shared on request. Logs may contain private information;
review them before sharing. Capture and sharing require device verification.
The experimental renderer, runtime and lifecycle support remain incomplete;
passing inspection does not guarantee that an app will run correctly.

The library can launch different APKs in separate Megler processes, with their
own data directories and installation channels. A per-data-directory lock
prevents concurrent use of the same package by cooperating Megler processes.
Close individual apps independently;
Megler's library window remains open until all apps have closed so that
installation requests can still be confirmed. This does not create separate
system menu icons or Android security isolation. Window management and
controller close behavior still require verification on an Aurora device.

SQLite is compiled into Megler using its upstream host-layer VFS. Before
building, run `tools/sqlite-fetch.sh` and copy `build/sqlite/sqlite3.c` and
`build/sqlite/sqlite3.h` into `aurora/sqlite`. Include this directory when
Aurora IDE creates a source archive. The verified source is generated data
and is not committed to Git. SQLite is public domain.

A complete ABI-matched Android runtime with guest ICU 60 is required.
Use `aurora/android-runtime` for ARM64 or `build/android9/root` for ARMv7
(see [runtime preparation](../tools/aurora/README.md#prepare-the-android-runtime-for-aurora)).
Include the runtime in the RPM source archive. Use the CMake `ANDROID_ROOT`
cache entry only to override the default.
The upstream scripts require Android SDK build
tools, a JDK 8 and the Android NDK; see `tools/android9-*.sh`,
`tools/build-framework.sh` and `tools/dvm-android-root.sh`. Android runtime
files come from the Android 9 image and AOSP sources; their applicable licenses
and notices must be considered before redistributing a package.

## Android System WebView

Android `WebViewFactory` always selects `AuroraWebViewFactoryProvider`, with or
without **Additional Aurora elements**; Android's Chromium WebView has been removed
and is not shipped in the shared runtime. An unavailable native host is
reported explicitly.
The Java session forwards navigation, load/progress/title callbacks and
`evaluateJavascript` replies. UI operations 9–11 create, update and close one
system browser per request ID, including across embedded preview IPC. The browser
outlives individual scene frames: control 21 mounts it at the Android draw
position without replaying commands or copying pixels. The CEF-linked launcher
rejects an unavailable or non-accelerated browser rather than drawing a bitmap.
Commands arriving during browser startup are queued in order until the system
profile is ready and the browser accepts its Android User-Agent. Startup has a
bounded queue and timeout; failure is reported to the Android session.
Neither scene loading nor ordinary controls import the browser plugin.
`addJavascriptInterface` and `removeJavascriptInterface` are connected to the
page through a synchronous bridge; only public, non-static methods annotated
with `@JavascriptInterface` and scalar `String`, boolean, numeric, or `char`
arguments/results (plus `void` methods) are exposed. Injection is limited to the main frame, unlike
Android's usual all-frame behavior. URL navigation callbacks execute on the
WebView's Looper, while annotated JavaScript interface methods run on the bridge
thread. Explicit `loadUrl` is not sent back to `shouldOverrideUrlLoading`.
Only the URL overload is supported: Aurora's filter does not expose HTTP method,
headers or frame identity, so the bridge does not fabricate a full navigation
`WebResourceRequest`. Custom URI schemes can be handled by the app's callback;
the browser itself never launches external handlers or loads host files.

AndroidX `WebViewCompat.addWebMessageListener` (feature `WEB_MESSAGE_LISTENER`,
used e.g. by YouTube's `youtubewebview` consent bridge) is supported through
the overlay glue `android.webkit.AuroraSupportLib`, returned by
`org.chromium.support_lib_glue.SupportLibReflectionUtil`. Origin rules are
validated as on Android and checked both in the page and in Java; string
messages and `JavaScriptReplyProxy.postMessage` replies are delivered on the
WebView's Looper. Limitations: main frame only, injection at load start and
document availability rather than a true document-start script, no
transferred ports or `ArrayBuffer` payloads, and no other AndroidX features.
While the legacy Chromium provider is selected, this framework glue hides the
WebView APK's own glue, so AndroidX features are reported as unavailable.

Android `CookieManager` uses the launcher's global CEF 126 cookie store, including
HttpOnly cookies. Set/get/has, remove-all, remove-session and flush operations
work before the first WebView and survive its destruction. A single Java worker
orders mutations, getters and navigation barriers; callbacks return to the
calling Looper (a null callback does not require one). Profile operation 12 has
its own correlation IDs and bypasses the Android UI event queue. Native requests
time out after five seconds and are canceled on host loss; stale host replies
are discarded. The cookie bridge accepts CEF 126.0.x when Chromium is 126.0.6478;
Aurora's libcef reports CEF 126.0.0 (commit 3157). Cookie requests wait up to
four seconds for the global CEF context before failing, below the native
five-second request timeout. The bridge validates the CEF cookie-structure
layout against the Aurora aarch64 libcef ABI. Partitioned cookies are rejected
because this API provides no partition key. The runtime-only binary does not
link CEF; embedded requests are serviced by the CEF-initialized launcher.
The separate SDK diagnostic is described in `aurora/webview_native_probe.md`.
`WebView.onPause()`/`onResume()`, attach/detach and visibility control rendering
without restarting a hidden or detached view. They do not stop JavaScript timers.
On attachment, the accelerated WebView requests the display refresh rate (up to
60 fps). The test overlay reports CEF texture notifications per second while
the view is visible. This is separate from Qt scene swaps; a static page need
not produce any new textures.
Native `KeyboardInput` remains the sole keyboard owner. Android input connections
forward commit/preedit, selection, deletion and keys as Qt input events, not DOM
mutations. Editor generations reject stale connections; acknowledged state is
queried from the focused native Qt editor. Rejected input invalidates only its
own editor generation; the next native snapshot can reconnect it without
reusing acknowledged command numbers. If the SDK does not expose such an
editor through Qt input-method queries, an Android input connection is not
advertised. Native CEF/keyboard behavior still needs device verification.
`findAllAsync`, `findNext`, `clearMatches` and zero-based find callbacks use the
native find API.

The adapter supplies a **mobile Android WebView User-Agent at browser creation**,
before any app navigation. It uses the guest Android release, model and build
ID, the `wv` marker, and the Chromium version read from the launcher's linked
CEF library, without starting a second engine or scanning an APK. An explicit
`WebSettings.setUserAgentString` override affects only that instance; `null`
or `""` restores the Android UA, not Aurora's desktop UA. The manager's
feedback form is unchanged.

All Aurora-backed views use the system browser profile. The ACL native WebView
keeps third-party cookies enabled in that shared profile to support apps that
depend on cross-site consent and authentication flows. This is a global Aurora
WebView setting rather than a per-view policy; other views using the same
engine profile receive the same setting. JavaScript and image-loading getters
query Aurora's ready preferences directly via the host, even while the Android
UI thread is waiting. A lost host or a 1.5-second readiness timeout reports an
unavailable profile instead of reporting a made-up value. Other unsupported
setters log the setting name once per view, not its value; getters for
unobservable engine policies report that they are unsupported. No TLS
exceptions or host-file access are granted.

WebView commands and native text events use a length-delimited UTF-8 payload
of up to 1 MiB across embedded preview IPC; other JSON control messages keep
their 64 KiB cap. Synchronous JavaScript calls and replies also use this binary
channel, not the small JSON control channel. The Qt thread keeps processing
events while app callbacks synchronously read cookies/settings. Oversized
JavaScript results complete the individual callback with `null`. The navigation
filter admits HTTP(S), `about:blank` and opaque HTML documents, not local
files; this is not a subresource interceptor or an Android `INTERNET` check.
The Aurora navigation callback does not expose the HTTP method. Form submissions
are observed for diagnostics only and do not bypass the Android navigation
callback. Main-frame page diagnostics report trusted clicks, script errors,
unhandled promise rejections, and failed fetch/XHR resource timing statuses after
a click. They omit URLs, page text, request bodies and exception messages; request
timing diagnostics are limited to eight failures within 20 seconds of a click.

`postUrl` supports UTF-8 URL-encoded form bodies through a generated form;
invalid bodies fall back to GET with a warning and JavaScript is required.
Unsupported Android APIs include custom request headers, HTML base/history
origins, resource interception, global timer control,
full history/archive/printing APIs and the Android WebStorage, geolocation,
service-worker, tracing and WebViewDatabase management interfaces. Native page
storage is separate from those unsupported Java management APIs. No alternate
Chromium engine is started to emulate these features.

For isolated checks, run the SDK target `android_compatibility_layer_embedded_preview_test`
with `--scene-channel-test` and `--webview-profile-ipc-test` separately; the latter
also checks cookies before browser creation, large synchronous bridge payloads
and cookie reads inside a bridge callback.
Run `android_compatibility_layer_webview_host_test`
with `aurora/tests/webview_host_smoke.qml` and `QML2_IMPORT_PATH` pointing to
`aurora/tests/webview_qml_modules`. The latter exercises real bridge QML with
a test browser, not the CEF renderer. `core/tests/webview-session/run.ps1`
exercises the production Android factory, lifecycle, input and caller-Looper
callbacks with host doubles. `android_compatibility_layer_cef_cookie_store_test`
checks CEF callback lifetime, empty stores and cookie operations with a fake C API;
`android_compatibility_layer_native_webview_input_test` checks real Qt input
events on a focused Qt editor. Use `QT_QPA_PLATFORM=minimal` in the headless SDK.
To test synchronous settings/profile reads
in the Linux SDK without building the app, compile `core/tests/webview-session/profile_test.c`
and `core/src/host/mg_host_posix.c` with `-std=gnu11 -ffunction-sections
-fdata-sections -Icore/include -Icore/src -Wl,--gc-sections -pthread` and run the result.

CMake packages the selected Android runtime once, with its ABI marker, under
`/usr/share/common/ru.androidcompatibilitylayer/appmanager/android-runtime`.
APM places it on the device under
`/usr/share/common/ru.androidcompatibilitylayer/<certificate-id>/appmanager/android-runtime`.
The manager and new standalone packages select that certificate-scoped path
using their own installed `aurora.pkg` metadata. They must be signed with the same
key for access; metadata access and native library loading in an ordinary Aurora
sandbox still require verification on a device. Standalone RPMs use the manager's shared runtime and shared APKs; the current
runtime does not support standalone metadata for bundled runtime, APK or QML.
Already installed old binaries are not modified by a manager update. RPMs record
the current marker from `aurora/standalone-runtime-abi` as `sharedRuntimeAbi`.
Increment this standalone API version only when a runtime change is incompatible
with existing standalone binaries. At startup a different shared runtime version
(older or newer) is rejected before Android starts, with an instruction to
recreate and reinstall the application from the manager. A missing or
inaccessible runtime is reported separately from an ABI mismatch. Recreating an
RPM gives it a new application identity and does not migrate private data.
Megler mounts the selected root at the guest path `/system`. Rebuilding
`build/android9/root-arm64-v8a` alone does not update the IDE source runtime.

### Android Chromium provider removed

Android's own Chromium WebView (AOSP's prebuilt `webview.apk`, formerly
selected by **Android elements only**) has been removed. Both states of
**Additional Aurora elements** use the native Aurora provider described above;
that setting changes the Android controls, dialogs and menus, not whether the
WebView's GPU scene marker is recorded. The
Android root and the manager's RPM no longer carry `app/webview/webview.apk`
or its `libwebviewchromium_plat_support.so` stub, `tools/webview-fetch.sh` is
gone, and `WebView.getCurrentWebViewPackage()` reports `ru.auroraos.webview`.

The WebView test apps below exercise the standard Android `WebView` API on the
native Aurora provider.
Build the test APK at `build/guest/java/webview-smoke.apk` with
`tools/build-test-app.sh --force webview-smoke` and import it from the Android
app library. On its details page choose **Install as RPM**, confirm in the
system installer, then launch the installed app from the Aurora desktop/app
menu; APKs cannot be launched directly from the library. The standalone RPM
references the shared runtime and does not carry its own provider. Its pages
are local APK assets and require no network permission, account or JavaScript
bridge. The test-app script accepts
`MEGLER_ANDROID_SDK`, `MEGLER_BUILD_TOOLS_VERSION` and `MEGLER_ANDROID_PLATFORM`
overrides for the installed Android SDK. Its manifest opens and stays in
landscape. It creates a standard Android `WebView`, opens
`file:///android_asset/index.html`, and shows lifecycle/load events. Use the
local page link or Page 2, Back, Forward and Reload buttons to check navigation.
Leave the app and return to check pause/resume; close it to check destroy.

For a separate loopback-only network test, build
`tools/build-test-app.sh --force webview-loopback` and import
`build/guest/java/webview-loopback.apk`. Install it from its library details
page and launch it from the desktop as above. It binds an HTTP server to
`127.0.0.1` on a random port and serves two static pages; its test-only
network policy permits cleartext only to that address. JavaScript and external
navigation are disabled. The on-screen events and `WebViewLoopbackSmoke` log
show server startup and requests, page loads, navigation and errors. Check Page
2, Back, Forward and Reload. `LOAD_FINISH` alone is not proof of success:
also check the displayed page, server response and any `LOAD_ERROR`. This
does not test DNS, HTTPS, external content or renderer isolation.

For the separate HTTPS test, build
`tools/build-test-app.sh --force webview-https`, then import and install
`build/guest/java/webview-https.apk` from the library and launch it from the
desktop. The default address is `https://ya.ru/robots.txt`, a plain-text
endpoint that avoids the home page's redirects. To test another trusted address
without rebuilding, enter it in the address field and tap Load. The test only
allows a main-frame GET to the entered HTTPS address. Navigations, redirects
and all subresources are blocked, and JavaScript is disabled. Normal
TLS verification remains in effect. `WebViewHttpsSmoke` reports load, HTTP
error, certificate and visual-readiness events without logging requested URLs.
The displayed `PROBE_HTTP_STATUS` is from a separate HTTPS request with
redirects disabled: Android WebView does not expose a successful main-frame
HTTP status through these callbacks. `VISUAL_READY` means ready for the next
draw, not that pixels were actually displayed; check the page on screen.
This test has not established renderer isolation or production suitability.

The same APK also has an **Offline JS** button. It opens a separate WebView
with a bundled page, blocked network, no file or content access and no JavaScript
bridge. Wait for **JavaScript ready**, then tap **Tap to test**; the visible
counter should increment. Type a short sample in the text field, move the caret
into the middle, insert a character and delete one. The on-page preview should
match after each edit, including with the on-screen keyboard in landscape.
The text is not logged or sent; the `WebViewOfflineJsSmoke` tag reports only
the JavaScript startup and tap events. JavaScript stays disabled in the HTTPS test.

`WebViewDelegate.isMultiProcessEnabled()` currently returns `false`, so
Chromium runs its renderer on threads in the embedding app process. This
diagnostic does not establish an OS renderer sandbox and must not be treated as
suitable for real accounts or untrusted browsing. Do not add `--no-sandbox`,
bypass TLS/signature/trust policy or use real credentials to make the smoke
test pass. A separate renderer-process boundary and a secure provider update
and qualification plan remain outstanding.

The compatibility layer cannot run arbitrary APKs reliably. Development tests
remain separate from the application build.
The experimental port does not yet provide a complete Aurora graphics backend
or Android application isolation and lifecycle integration.

### Host EGL frame transport benchmark

On a Linux host with EGL and GLES2 development libraries, compile the isolated
test without building the application:

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror \
  aurora/tests/egl_frame_transport_benchmark.c aurora/egl_frame_transport.c \
  -o /tmp/acl-egl-frame-benchmark -lEGL -lGLESv2
EGL_PLATFORM=surfaceless /tmp/acl-egl-frame-benchmark
```

It verifies RGB and RGBA pbuffer capture, import, alpha and context restoration,
and keeps an exported image alive while later frames change colour to detect
accidental texture reuse. It compares a fresh copy context per frame with a
reusable copy context, including switching its RGB/RGBA configuration, then
reports mean, p95 and maximum for 120 warmed-up 320×480 captures including import
and GPU completion. Both non-multisampled RGB8 and RGBA8 configurations
and EGL image/fence extensions are required. The driver and GLES version are
printed with the results. This measures EGL transport only: software Mesa
results are not device FPS and exclude Qt Scene Graph, vsync and application
rendering.

Production capture reuses only the native EGL copy context, not exported texture
storage. Each image remains independent until its consumer releases it.
Producer/consumer EGL fences still protect the source surface and image; the
successful capture path has no `glFinish`. Captures are serialized per host and
the cached context is released at host destruction or after capture failure.
The display must remain initialized until its images and cached context have
been released. This is not zero-copy or damage-only capture: the current surface
API does not guarantee ownership of an immutable producer buffer or provide
damage rectangles. Existing shared-texture and DMA-BUF paths are unchanged.

### Host Scene Graph workload benchmark

The optional `android_compatibility_layer_preview_scene_gpu_benchmark` CMake
target renders a landscape list with image, text and rectangle commands. It
checks crop/background pixels and reports actual intercepted draw calls,
state-setting calls, CPU texture upload bytes and synchronous grab timings over
90 warmed-up frames. Its first argument optionally saves the final scene PNG.
Build only that target in an already configured development test build:

```sh
cmake --build build --target android_compatibility_layer_preview_scene_gpu_benchmark
LIBGL_ALWAYS_SOFTWARE=1 QT_XCB_GL_INTEGRATION=xcb_egl xvfb-run -a \
  build/android_compatibility_layer_preview_scene_gpu_benchmark /tmp/scene.png
```

Image/text textures can use Qt's atlas with atlas-aware crop and vertical-flip
coordinates. Only provably redundant rectangular clips are detached; paths,
strokes and partial clips remain intact. Texture alpha still determines the
opaque material. Host list draw counts and grab timings do not prove device FPS.
Both benchmarks are `EXCLUDE_FROM_ALL`, not part of the application build.

### Native GPU diagnostics

`Native scene GPU:` is reported every five seconds alongside frame timings in
the journal and `Documents/NativeSceneFrameMetrics-<pid>.txt`. The test overlay
shows mean/max draw calls, logical CPU upload bytes per rendered frame and
mean/max native EGL capture time with failures. `state_calls` counts calls to
`glBindTexture`, `glUseProgram` and `glScissor`, not unique state transitions.
Upload counters cover CPU-backed `glTexImage2D`/`glTexSubImage2D` through Qt's
native EGL resolver: GLES2 byte ALPHA/LUMINANCE/LUMINANCE_ALPHA/RGB/RGBA/BGRA and
packed 565/4444/5551. They exclude null allocations, row padding, compressed
uploads, PBO transfers and copies/imports. Unsupported formats increment
`upload_unknown` and make the overlay label the byte count partial.
The counters cover synchronization through `afterRendering`, not swap/vsync.
An uninstrumented backend is shown as `GL counters unavailable`, not zero work.
Transport bytes represent successfully captured full RGBA frames; transport
time measures CPU capture submission, not total GPU execution or presentation.
Device backend hook coverage and steady-state FPS require device verification.

Timing reports run on one worker, with file and journal I/O outside the shared
counter lock. A slow sink extends the reporting interval without queueing extra
reports or discarding intervening counters. The `over33` swap counter uses a
strict 33 ms threshold; swap intervals still include idle/background gaps.

`frame budget:` separately counts every completed Android UI traversal, including
33-50 ms frames and frames whose detailed `slow frame:` trace was suppressed.
`over33ms` counts wall times strictly greater than 33,000,000 ns; the test overlay
shows the count/total and independent wall/layout/draw/host maxima. These are
traversal costs, not display FPS or deadlines for frames not yet started.
The existing sampler emits the bounded aggregate about every five seconds,
including the last partial window after rendering becomes idle. Detailed stack
sampling stays rate-limited at 50 ms; no log I/O is added to the UI frame path.

Swipe-refresh recognition caches the structural result for shared interfaces as
well as concrete view classes. Both positive and negative interface results use
weak class keys, avoiding repeated method/parameter resolution when different
views implement the same nested-scrolling interface.

AppCompat toolbar discovery checks class hierarchies only for view groups.
Traversal stops once its node budget is exhausted or multiple candidate bars
make the result ambiguous; remaining siblings are not visited. Visibility,
eligibility and the exact-budget boundary keep the same behavior.

GPU Canvas orders cross-context bitmap accesses with `glWaitSync` when available,
instead of blocking the issuing CPU thread in `glClientWaitSync`. CPU pixel reads
still wait in `glReadPixels`; resource teardown and backends without server waits
keep client synchronization. `fence_gpu_orders` (overlay: `GPU queued`) counts
successful GPU ordering submissions separately from blocking `fence_waits`.
Neither submission time nor this count measures GPU completion latency.

The immutable scene snapshot owns each captured node's display list and outline
until replay ends. Playback uses these references without reacquiring the shared
graphics lock for each list. The snapshot uses the same content predicate as node
replay and damage tracking. It retains a hidden node's captured state but does not traverse
its content or read back its GPU bitmaps. A node reached separately through a
visible branch is still captured, and making a hidden node visible takes effect
in the next snapshot. When native EGL image sharing is available, a visible
GPU-backed bitmap is copied to an immutable GPU texture and queued as a native
scene image, avoiding `glReadPixels` and its CPU wait. The copy is made in the
host's own offscreen context (bound on demand, as UI-thread callbacks usually
arrive with it released) and is reused until the bitmap's texture is written
again, so an unchanged bitmap is not copied or re-imported every frame.
Unsupported bitmap filters and hosts without EGL image sharing retain the CPU
readback fallback. A failed GPU copy also falls back to `snapshot_settle_ns`.
`snapshot_gpu_capture_ns` reports elapsed time spent in the GPU snapshot attempt; it
does not measure GPU completion. The copy still consumes GPU bandwidth and this
is not a zero-copy path or a device FPS guarantee.

### Native scene wire

`Native scene wire:` reports scene packets decoded by the embedded manager:
packet bytes, inline image count/bytes, reused cached image count/bytes,
evictions, decode time and failures. The test overlay summarizes the same
values as `Wire/frame`. The protocol sends an image's pixels once and
references its stable ID in later frames. Version 5 also carries the tile mode
for supported two-color linear gradients. The sender maintains a bounded
LRU cache; changes, evictions, transport errors or scene resets cause pixels
to be sent again or both caches to be cleared. These counters measure packet
decoding and payload reuse, not GPU rendering or frame presentation.
The GPU scene supports CLAMP linear gradients with two valid stops and REPEAT
or MIRROR linear gradients with two stops at 0 and 1, subject to shader
transform and precision limits. Other shader combinations remain unsupported;
the test overlay distinguishes omitted linear, radial, sweep and bitmap
shaders. This does not establish which shader a particular app uses.
In native-scene mode, Back navigation captures the previous scene without
waiting on the application thread; the scene publication is held only until
the capture completes or its timeout. `Back preview: snapshot_ms=...` and the
`Back capture` test-overlay line report capture latency. Other presentation
paths retain their existing capture behavior.

The repository is licensed under GPL-3.0; see the root `LICENSE`.
