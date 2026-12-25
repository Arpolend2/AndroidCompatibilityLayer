# Megler upstream parity map

**Status: partial; parity is not established.** This map records verified
work and the remaining audit boundary. A file-level diff or a cleanly
applicable upstream patch is not, by itself, evidence that a feature is
missing or that it can be ported safely.

## Comparison boundary

| Item | Reference |
|---|---|
| Local baseline and merge base | `bc39cd0a34c081061c439979a322f933231dbf80` |
| Upstream snapshot compared | `upstream/megler` at `f573665a66b96bf7b2006329310c65971194dafd` |
| Distance at that snapshot | 1,284 upstream commits after the local baseline |

The raw inventory enumerates all 1,284 upstream commits; 696 were selected
in the initial path inventory and 588 were outside that selection. Neither
bucket is a feature-level verdict. The working tree
also contains changes from concurrent work. The measured diff sizes
(including framework: 751 files, `+19024/-13626`; framework-overlay: 329
files, `+6771/-38874`) are scope indicators, not counts of missing features.

The [per-commit inventory](MEGLER-UPSTREAM-COMMITS.csv) covers that exact
range, including merges. Its mutually exclusive status values are `перенесён`,
`уже есть`, `частично`, `не применим`, `требует решения`, and `не проверен`.
An unreviewed entry is not a gap verdict; entries are updated only against
commit-level evidence, with the work package and its limitations recorded.
Count statuses by grouping the CSV's `status` column. The feature map below
contains additional work whose individual commit statuses may not yet have
been audited.

The merged `megler_run_config` is not binary-compatible with either side:
on the x86-64 host its size is 1720 bytes, versus 1568 locally and 1472
upstream, and existing field offsets differ. ARM layouts have not been
measured. The Aurora shell and core sources are linked into the same runtime
targets and must be built together; mixing independently compiled versions
of this API is unsafe. This does not establish compatibility of other
interfaces or validate a product build.

The host JNI/Unity loader fixture now covers a first load through an absolute
Unity library path, a library filename, repeated loads, and failure cleanup.
The normalized runner exits successfully. The run disables embedded SQLite
and does not validate the product or device. The CMake libxaac include
path was checked separately with an isolated object target, not a decoder
or product build.

A repeated WSL run of `aurora/tests/jni_load_test.c` against the resolved
merge reached `JNI_unity_test_passed` for absolute Unity library paths,
library filenames, repeated loads, missing libraries, `JNI_OnLoad` failure,
and exception cleanup. It uses Linux host stubs and does not validate ARM
device behavior or an embedded SQLite build.

The upstream merge's remaining local conflict files were resolved as combined
working copies and staged in the isolated checkout. WSL host GCC passed syntax
checks for `megler.h`, `mg_java.c`, `mg_java_gfx.c`, `mg_java_gl.c`,
`mg_java_ndk.c`, `mg_jni.c`, and `mg_egl.c`. The API/NFC host harness passed
network, memory, fault, suspend, input, and NFC registration checks. No
unmerged files remain in the isolated merge. `Main.java` still cannot receive a
fresh canonical javac result in this host because no Android SDK jar is present
in the worktree or known SDK locations.

ARM ABI layouts were measured with ELF symbol arrays from the three public
headers:

| Header | ARM32 `megler_run_config` | ARM64 `megler_run_config` | ARM32 `gfx` offset | ARM64 `gfx` offset |
|---|---:|---:|---:|---:|
| Stage 2 local | 792 bytes | 1568 bytes | 1092 bytes | 2168 bytes |
| Stage 3 upstream | 744 bytes | 1472 bytes | 1380 bytes | 2728 bytes |
| Resolved merge | 868 bytes | 1720 bytes | 1584 bytes | 3136 bytes |

The stage 2 header has no `nfc` run-config field. Stage 3 and the resolved
merge place it at 972/1928 bytes on ARM32/ARM64 respectively; the resolved
merge measured NFC offsets as 1176 bytes on ARM32 and 2336 bytes on ARM64.
These layouts confirm that shell and core must be built from the same resolved
header and linked together. The measurements do not prove field-by-field
runtime ABI compatibility or validate a device build.

Android SDK 35 and build-tools 35 were installed in the host WSL environment
for validation. `aapt2` generated test-app `R.java` from the data test
resources, and JDK 21 `javac --release 8 -proc:none` compiled 938 test-app,
module and stub classes with `android.jar` API35 plus the framework classpath.
This is a fresh canonical Java syntax/type check, not execution of the data
app or a product APK build.

The event protocol gap at value 9 is retained intentionally: framework
`AppRunner.deliver` handles it as `Web.deliver`, while the C enum keeps
`EV_PHONE` at 10 and later event values stable. No duplicate or reordered
input event number was found in the resolved Java/C merge.

NFC run initialization now consumes a host registered for the next run when
`config.nfc` is empty; a nonempty per-run host takes precedence. Initialization
also retains the manifest permission instead of resetting it while installing
the host. A host fixture checks these transitions, cancellation and reset; it
does not launch an APK or verify an Aurora NFC controller.

Two additional audit boundaries remain. `TextUtils.writeToParcel` currently
stores a `CharSequence` through the local parcel object table, so the
`text-charsequence-creator` data-app test reads the original span objects; it
does not validate Android's serialized-span behavior. The native JNI guard's
indirect ARM32 setjmp uses a function-pointer `returns_twice` attribute that
the Aurora cross compiler warns it ignores. Optimized ARM32 fault recovery has
not been demonstrated and should not be assumed correct from syntax checks.

## Verified and implemented items

These are selected applicable gaps addressed in the working tree; this list
does not imply that every neighboring API or subsystem has been reviewed.

| Area | Implemented or adapted |
|---|---|
| bionic / libc | `pthread_cond_clockwait`; `getgroups`; `__sched_cpualloc` and `__sched_cpufree`; `execle`, `execvpe`, and `fexecve` with the port's unsupported-operation behavior; `strptime`, `tmpnam`, `__pwrite_chk`, and xattr variants; `futimesat`, `getopt_long`, and `pause`; syscall-backed `umask`; netlink support; validation of `memfd_create` and `eventfd` flags; repeat EPOLLET delivery; liblog event writers; CJK fonts; long-double math; and reporting repeated memory-page errors. |
| bionic / time64 | The calendar-time part of `20f4c3a7`: `gmtime64`, `localtime64`, `asctime64`/`asctime64_r`, `ctime64`/`ctime64_r`, and `timelocal64` use the existing 64-bit conversions without truncating dates after 2038. |
| bionic / identity and limits | The identity and limit part of `20f4c3a7`: `getresuid` and `getresgid` return the existing guest IDs, and `getdtablesize` uses the same descriptor limit as `getrlimit`. |
| bionic / CPU reporting | `ba69f1b7`: `sched_getcpu` reports the host CPU and raw `getcpu` writes the requested CPU and guest node (0); the POSIX output path reports `EFAULT` rather than dereferencing a bad output pointer. |
| bionic / protected limit output | `0831cfdd` is already covered by the current Aurora/POSIX tree: `getrlimit` and `getrlimit64` use the checked output path; `prlimit64` and raw `ugetrlimit` route to the same implementations. The existing suite exercises read-only, inaccessible, and cross-page destinations. |
| bionic / thread signals | The thread-signal part of `20f4c3a7`: `tkill` and `tgkill` address guest TIDs, with signal 0 probing existence. The thread registry protects a target until its signal is queued and hides it before exit cleanup. An emulated fork child retains its synthetic TID; signaling it does not signal its suspended parent. |
| bionic / directory descriptors | Adapted `10fea7c4`: `mkdirat`, `renameat`, `unlinkat`, `scandirat`, `readlinkat`, and `fchownat` resolve relative paths against their directory descriptors. `fstatat` accepts `AT_EMPTY_PATH` and honors `AT_SYMLINK_NOFOLLOW` for relative paths. `linkat` and `symlinkat` validate the directory descriptors but still deny link creation. `fchownat` validates the target without changing host ownership, including on the syscall path. |
| bionic / named pipes | Adapted `df3b6b58` and `edd0a9b7`: private FIFO nodes share the guest pipe/wait implementation, with raw `mknod`/`mknodat` mappings regenerated from NDK r21e. Open backing-file identity keeps existing endpoints valid across rename/unlink and keeps a recreated node separate. The host regression covers blocking rendezvous, nonblocking opens, polling, `FIONREAD`, stat/readdir, recreation and the raw `mknodat` path. Pipe data is process-local as upstream; real Aurora app behavior is unverified. |
| bionic / SQLite I/O diagnostics | Adapted `294425b6` and the native part of `ea97145e`: name or SQLite byte-range locks identify files for bounded I/O diagnostics. Two loaded library images using the same open file are identified by their actual backing handles, not the spelling of the path. Rename, replacement and unlink use local file identity and do not report routine sidecar cleanup. This does not change lock-grant or `fsync` behavior. |
| Synthetic proc/sys paths | `/proc/self/statm`; `/proc/self/exe` `lstat`; `/proc/self/fd` `stat`, `lstat`, and `readlink`; and the `scaling_governor` path. |
| Loader diagnostics | Weak imports left unresolved are counted and logged once per symbol, excluding toolchain hooks and C++ thread-local initializers that are intentionally zero. The test uses an absent weak import and verifies both the diagnostic and zero-valued behavior. Based on upstream commit `b4338395`, adapted to avoid depending on an Android 11 thermal API. |
| Loader / weak import scope | Adapted `d521183f`: weak imports can see the namespace's `RTLD_GLOBAL` and `DF_1_GLOBAL` objects, their own dependencies and the already-loaded part of their root load group, but not unrelated local objects. The strong-import fallback is retained. An IFUNC resolver in another object is not used until that object can run code. Siblings that have not been loaded yet are not visible. |
| Loader / standalone ELF reads | Adapted the portable part of `0cb4f7ac`: extracted and explicit-path ELF files are read by offset through one open handle, not buffered in full. Stored and compressed APK paths are unchanged. ELF segments still use the port's existing patchable, privately mapped images; demand refilling and shared patched text are not implemented. |
| Loader / ARM32 | `dladdr` returns the callable Thumb symbol address (`80e2583f`), while crash diagnostics retain the instruction address without the Thumb bit. |
| Loader / ELF headers | Adapted `9f1d632f`: program headers use the ELF class's standard stride regardless of `e_phentsize`. Unlike upstream's broader tolerance, a table that does not fully fit in the file is still rejected. |
| Loader / dynamic TLS | Adapted `83783e90`: a module that exceeds static TLS capacity receives a separate block on `__tls_get_addr`, initialized from `.tdata` and zero-filled through `.tbss`. Initial-exec and ARM64 TLS descriptor relocations still require a static offset; module ID reuse after unloading is not part of this port. |
| Loader / guest paths | Adapted `7ba7365b`: `dladdr`, `dl_iterate_phdr`, and `/proc/self/maps` report the same Android library path. Explicit guest paths and dependencies found beside an explicitly loaded library retain that directory; app and runtime libraries otherwise use synthetic Android paths. Library lookup and namespace access rules are unchanged. |
| Loader / executable metadata | Adapted the executable part of `46f46e98` and `628580aa`: read-only `app_process` metadata leads to `DT_DEBUG` and a list of sealed library images. The executable is first in `dl_iterate_phdr` and in guest maps; `getauxval`, `/proc/self/auxv`, `/proc/self/stat` and `/proc/self/exe` refer to the same guest metadata. It is not a runnable file, and system-library images are still missing. |
| Loader / native library sources | Adapted `20fd7ce7`: a service scope registered against the same open base APK can load native code from the app's split APKs and library directories. Identity comes from the open files, not their spelling or matching ZIP entries. An unrelated scope still searches only its own APK; loaded libraries remain scoped. This does not implement `bindIsolatedService`. |
| Loader / far ARM32 thread-pointer reads | Adapted `2910bcc3`: when an island cannot be used, a registered UDF returns the guest TLS pointer. Thumb uses a single 32-bit instruction and advances the IT state on resume; a hardware breakpoint and an illegal-instruction trap are not interchangeable. |
| Split APKs | Adapted `20136ede`: bundle unpacking, APK metadata, the native loader, the Java driver and DEX source tracking now accommodate 96 app splits. Resource table merging and file lookup use the actual app split count, without scanning the slots reserved for shared libraries. |
| Split APK component discovery | Adapted local component discovery from `37e49815`: the base launcher retains precedence, and app-owned split manifests contribute activities, services, receivers and providers. The app's package manager reports the component's `splitName`; split metadata does not replace base application metadata. Native installed-app JSON remains activity-only. |
| Java / intent filters | All five iterators from `9e486f70` enumerate the filter's configured values, or return `null` when empty. Authority entries retain host and port; path and scheme-specific entries retain pattern and type. Copies keep the data and the existing complex-data matching guard. |
| Java / display categories | `3060286b` reports the main screen for the default, `ALL_INCLUDING_DISABLED` and `BUILT_IN_DISPLAYS` categories, and reports its type as `TYPE_INTERNAL`. Other categories return no displays. Host tests and production overlay compilation passed; device and YouTube behavior remain unverified. |
| Java / SearchView IDs | `e6b23a8e` supplies the platform IDs and `SearchAutoComplete` while preserving Aurora styling. The production view passed a host fixture with a stub Android parent; the real parent and device remain unverified. |
| Java / sparse arrays | `38305b4b` lazy deletions preserve indexes until compaction for `SparseArray` and `LongSparseArray`. Indexed operations enforce the logical size for target SDK 29 and newer while retaining upstream's legacy behavior. Host tests passed; the device was not tested. |
| Java / NDEF | Adapted the message and record classes from `eedbd071`: NDEF encoding, parsing, chunk assembly, URI/text/MIME helpers and Parcelable round-trips work without a controller. Chunk payload limits are enforced cumulatively. The host test covers malformed messages and the size bound. The nfcd reader also supports NDEF reads and restricted Type 2 writes; see NFC host discovery below for limits and device validation. |
| Java / NFC tags and reader | `Tag` metadata, technology wrappers, local Parcelable and connection state are implemented. An nfcd reader backend supports `Tag`, `NfcA` and `IsoDep`, NDEF reads and limited Type 2 writes; unsupported cases fail explicitly. Host Tag/NDEF, APDU and D-Bus stand-in tests pass. Actual hardware, sandbox access and card emulation remain unverified or unimplemented as detailed below. |
| Java / SurfaceControl view association | Adapted `825202a7` and `0e1b6d47`: a SurfaceView has a stable control; a Surface on a child follows its view and producer when reparenting is applied. Transactions can merge, clear or discard pending reparents; cycles are rejected. The host JVM test covers propagation and producer changes, and the real framework classes compile together. Previously acquired native windows do not migrate, and independently composited layers, transaction geometry and device playback are not verified or implemented here. |
| Java / URI authorities | Adapted `AuthorityEntry.match()` from `d85ba37b`: matches exact hosts or wildcard suffixes case-insensitively and requires an explicit matching port when configured. Entry-to-entry comparison preserves the original host and port. |
| Java / URI patterns | Adapted the pattern and metadata queries from `d85ba37b`: literal, prefix, suffix, simple glob, and advanced glob, plus host listing and configured authority/path/SSP queries. Advanced glob uses Android's greedy matching without backtracking rather than the upstream Java regex approximation; simple glob treats escaped dots literally. |
| Java / manifest activities | The manifest-reader part of `a6b00d58`: the own-app and archived-APK readers retain authority ports, paths, and SSPs. The activity matcher checks these with schemes, categories, and MIME types, reusing the framework pattern and authority implementations. Explicit component resolution and the separate broadcast matcher are unchanged. |
| Java / installed-app activity metadata | Adapted `3e854005` and the `PhoneApps` part of `a6b00d58`: the native APK reader writes host-aligned ports, path and SSP kinds, priority and `autoVerify`. `PhoneApps` uses the common matcher; legacy descriptions still load, and data marked incomplete does not match implicitly. |
| Java / resolved component filters | Adapted `bdab05d6`: own-app implicit receiver, service and activity queries report the matched filter's priority and, with `GET_RESOLVED_FILTER`, an independent copy of the filter. Explicit components have no filter. Query and broadcast dispatch selection are unchanged. |
| Java / Intent compatibility | Adapted `bc95bfde`: MIME normalization is locale-independent, `toURI()` delegates to the existing `toUri(0)`, and typed Parcelable array extras reject incompatible stored array types. This does not change intent URI encoding or Binder marshalling. |
| Java / hidden APK parser | Ported `225040de` and `2a5711be` to the framework overlay: binary manifest inspection for base components and lightweight single APK or split-cluster metadata. The cluster finds exactly one base by its manifest and rejects mismatched packages, long versions and duplicate split names. This is inspection, not installer validation; certificate requests fail explicitly, foreign resources are not resolved, and full parsing does not merge split components. |
| Java / HTTP extension | Adapted `4ef6a0a2` and `e9698c47` together: SDK extensions report level 7 for R, S, T and U, allowing callers to choose the existing `HttpEngine`. Bidirectional HTTP/2 headers retain `:status` for gRPC and trailers exclude pseudo-headers. No AdServices or newer extension level is advertised. |
| Java / shared-memory size | Adapted `7350ca36`: `MemoryFile.getSize` obtains the open descriptor's size through libcore `fstat`, without introducing a stream or owning the descriptor. Invalid descriptors and sizes outside the API's `int` range return `-1`. This does not implement the other `MemoryFile` operations or the `ParcelFileDescriptor`/`AssetFileDescriptor` changes from `c4f66c5f`. |
| Java / PersistableBundle XML | Adapted `6902640c`: the framework overlay reads and writes Android's typed map format, including nested bundles, arrays and explicit nulls. Parsing stops at the caller's closing tag and reports malformed values or array lengths. |
| Java / hidden storage and service accessors | Adapted `ecb52e15`, `d415db0d` and `c04fed7b`: hidden queries expose the private `/data` and primary emulated volumes without fabricating removable media, and sort volumes by description. The storage, notifications, connectivity, telephony and accessibility accessors return the supplied context's service. |
| Java / SQLite transaction mode | Adapted `547a4867`: the hidden `SQLiteSession` exposes the single connection's transactions to its owning thread. Mode 0 and `beginTransactionReadOnly` issue a deferred `BEGIN`, and a contended yield resumes with the previous mode. This matches the upstream lock behavior; it does not add a connection pool or independently enforce read-only SQL. |
| Java / geofence provider API | Ported `007f479d`: a location service can load and bind `GeofenceProvider` and construct hardware request values. Aurora does not advertise hardware geofencing or dispatch hardware callbacks; this is the upstream no-hardware behavior, not hardware integration. |
| Java / shared connectivity API | Ported `17f3a9b6`: Android 14's `SharedConnectivityService` and its six Parcelable values can be loaded by service code. Like upstream with no configured subscriber, the framework does not dispatch connection callbacks or advertise hotspot or known-network support; it does not start tethering. |
| Java / time zone data version | Ported `94291e53`: `TimeUtils.getTimeZoneDatabaseVersion()` returns the version of the active Android 9 libcore database. The libcore declaration is compile-time only. |
| Java / event diagnostics | Ported the Java portion of `ea97145e`: `EventLog` reports known tags such as `sqlite_db_corrupt` and caps output at 200 events per process. No event history is stored. |
| Java / job content triggers | Adapted `b732021b`: resolver notifications gate content jobs, with deduplicated URI/authority payloads, update/max delays, and an override deadline that is not postponed by notifications. Retries preserve the payload; completion, replacement and cancellation release observers. The Aurora background lifecycle and WorkManager logs are retained. This does not implement persisted jobs or system-wide provider integration. |
| Java / content notifications | Adapted `81fa54be` and `3f0cff0c` locally: registrations match authority and path segments, ancestor changes reach below them, and each observer receives a deduplicated collection with flags, self status and the owner identity. Dispatch retains the observer's Handler and existing overload callbacks. The shared microG transport still accepts only its existing single-URI notification; mixed batches are rejected before delivery. |
| Java / guest contacts | Adapted `43b3b777`: `com.android.contacts` is backed by the app's private SQLite database. The port provides the upstream raw-contact, data, group, lookup, sync-state and read-only photo APIs. Read/write permissions are checked independently; the shared microG worker and Aurora's address book are not connected to the store. Failed writes roll back without notifications, invalid lookup IDs cannot mutate other rows, and opening an incompatible or damaged database never deletes it. |
| Java / descriptor opening | Adapted `a53376ac`: file, asset and typed asset APIs with a cancellation parameter open through the existing resolver, rejecting an already-canceled request before it opens a descriptor. This does not interrupt an operation already inside a provider. |
| Java / WebView startup calls | Adapted `14d8276b` for both provider choices. The guest scope that starts the provider supplies its suffix and still cannot change startup settings after initialization. Other guest scopes can make the calls without disturbing the live provider or its suffix. `disableWebView` remains advisory while the factory is shared; this does not create per-scope Chromium or CEF profiles. |
| Java / job network constraints | Adapted `8a1cf587`: an explicit request or standard network type gates execution against the reported default route. A deadline still starts the job without a qualifying network; `JobParameters` keeps the network selected at dispatch, or `null` in that case. Losing the network does not stop running jobs. The Aurora bridge does not invent unknown capabilities or model all Android networks. |
| Java / certificate metadata and details | Adapted `99a12e02`: `SslCertificate` exposes issuer, subject and validity, saves and restores DER and metadata, and shows fingerprints in a scrollable details view. The host test checks DER round-trip and both viewport orientations, including scrolling to the last row in landscape. The Settings screen has not been exercised on an Aurora device. |
| Java / hidden owner profile | Adapted `04d9be6d`: hidden user queries expose only the unlocked guest Android owner (user 0, primary and admin), with Parcelable profile metadata. Queries for nonexistent profiles do not manufacture users or report them unlocked. This does not expose host administration privileges or create Android users. |
| Java / Serializable class scopes | Adapted `f3218bf3`: a Serializable in the in-process Parcel table is reconstructed with the reader's classes when its class identity differs; typed reads report incompatible values at the Parcel boundary. Binder wire encoding and its supported types are unchanged. |
| Java / asset descriptor lengths | Adapted `c4f66c5f`: `ParcelFileDescriptor` stats the open descriptor instead of consulting its original path; whole-file assets report the size without changing the declared length. Media consumers still use the declared range, and existing descriptor ownership, reliable-close and stream limits are unchanged. |
| Java / frame stall diagnostics | Adapted `cb44f2f0`: stalled-frame logs include a bounded summary of the main looper's pending work without executing callbacks. Local hosted microG logs each explicit component binding once, with the caller thread; the shared transport is unchanged. |
| Java / process instrumentation | Adapted `94a38895`: the initial Application is published before `attachBaseContext`. If it replaces `ActivityThread.mInstrumentation`, the replacement gets Application `onCreate`, guest Activity creation, and Activity lifecycle calls. Hosted microG and system screens retain platform dispatch. `InstrumentationTest` covers a replacement installed during attach, delegated creation, callback order, and isolation of a platform-dispatched Activity in the host JVM. Device behavior is unverified. This does not implement `Activity.mInstrumentation`, `execStartActivity`, providers, or separate-process Application creation. |
| Java / manager accessors and volume order | `d415db0d` and `c04fed7b` are already covered: the hidden manager accessors resolve the service through the supplied context, and the volume comparator sorts by non-null descriptions before unlabeled volumes. This does not add accessibility services. |
| Java / explicit Parcelable creators | Adapted the hand-written portion of `5ee47836`: `ComponentName`, `UserHandle`, `Rect`, `RectF`, `PointF`, `Insets` and `SizeF` reconstruct their written values; `ResultReceiver` writes a Binder endpoint and uses its owner's Handler. `AbsSavedState`, `View`, `Preference` and `TextView` have typed creators for the fields they write, including parent state, selection and nullable text. Upstream's generated creators and other saved-state classes remain open; the shared Binder allowlist is unchanged. |
| Java / resource subclass dispatch | Adapted `bd815c32` in both framework variants. `getStringArray` and `getTextArray` resolve the bag without calling each other's public API; referenced entries and plural fallback use the internal text lookup. Existing direct text/string and formatting overrides are unchanged. |
| Java / graphics values | Adapted `33639db8`: `Rect` now parses its flattened format and implements copy, edge inset and unchecked intersection helpers; `FeatureInfo` copies its declared metadata and formats the encoded GLES version; `BlendModeColorFilter` returns the mode passed to its constructor. This does not change the renderer or the GLES version advertised by the runtime. |
| Java / graphics constructor dispatch | Adapted `34ea4c29` and `f38ede6f`: the transparent `ColorDrawable()` and the affected `Paint`, `Matrix`, `Path`, `Region`, `PathMeasure`, `Canvas`, `GradientDrawable` and `LayerDrawable` constructors initialize state without calling subclass setters. `ColorDrawable(int)` is unchanged. The corresponding base and overlay constructors follow the same rule. |
| Java / drawable state and dispatch | Adapted `1cb9761a` and `92e3b40d`: the plain `Drawable.inflate` delegates to the themed overload, never the reverse. `BitmapDrawable` copies the bitmap, gravity, density, tiling, tint, paint flags and alpha from a captured constant state. `GradientDrawable` retains the captured tint and mode in both framework variants. |
| Java / nested drawable inflation | Adapted `2a761354`: `createFromXmlInner` reads the current start tag without moving to its first child; themed attribute lookup and tint parsing use the same path. `createFromXmlForDensity` inflates normally, as upstream does, without a separate density override. |
| Java / input event factories | Adapted the value/API portion of `c74d76c3`: all `MotionEvent.obtain` signatures retain pointer tools, coordinates, axes, precision and event metadata. Copies, batches and splits retain their own axis history and the native-touch path keeps raw-coordinate copy-on-write. `KeyEvent` factories and transformations preserve device, display, flags and timing; directional modifiers and the virtual US key map work without treating the touchscreen as a keyboard. Only the touchscreen and virtual keyboard are enumerated by this slice. |
| Java / input event creators | Adapted the input-event part of `5ee47836`. `KeyEvent` and `MotionEvent` keep a snapshot in the local Parcel table; the typed creators reject the wrong event type, and the base `InputEvent` creator dispatches by the event token. Decoding gives independent events and preserves key fields, pointer history and raw coordinates. The snapshots are process-local, not an Android wire format or additions to the shared Binder allowlist. |
| Java / BLE and job creators | Adapted four more creators from `5ee47836`. BLE `ScanFilter` snapshots its filter arrays and `ScanSettings` reads its supported settings as validated numeric fields. `JobParameters` and `JobWorkItem` use the local Parcel table, so a restored running job still refers to the same scheduler run. The BLE transport-block stub, radio behavior, and shared Binder allowlist are unchanged. |
| Java / Bluetooth address creator | `BluetoothDevice.BluetoothAddress` retains its nullable address and type and reconstructs both in string-then-int Parcel order. Its host test covers null and non-null addresses, field order and the typed creator. Shared Binder transport and the remaining generated creators are unchanged. Overlay: "Bluetooth: address restored from parcel". |
| Java / intent filter creator | `IntentFilter` writes an independent local Parcel snapshot and reconstructs its actions, categories, data, priority, metadata and complex-constraint guard. Supported persistable extras and nested arrays are copied, including cyclic bundle references. The host regression checks snapshots, invalid types, and existing authority and pattern matching. This is not Android wire encoding or cross-process Binder support. Overlay: "Intent: restored filter from Parcel". |
| Java / Wi-Fi info creator | `WifiInfo.CREATOR` reads the existing link information back from the local Parcel object table, as in `5ee47836`. It returns the same object, not an independent snapshot or Android wire representation. The host regression uses the merged `WifiInfo.java` including its existing overlay members; shared Binder transport is unchanged. Overlay: "Wi-Fi: restored link information from Parcel". |
| APK / isolated split loading | Adapted `2b26d13b`: the APK reader validates feature dependencies and configuration owners. In isolation mode, the base DEX path excludes the splits and each installed feature uses a dedicated parent-first class scope. Configuration splits use their owners' loader. The feature's JNI code uses the app's native namespace, with class lookup in the feature on `JNI_OnLoad`. Main-process components get the feature's loader and context; non-isolated apps still share their class path. Split-specific resource visibility is not implemented, as in pinned upstream. |
| Java / widget accessors | Adapted `d53f9dc6`: `TextView` keeps insertion and selection callbacks separately and returns the font variation set on its paint. This does not start Android's text action mode or change the Aurora editing UI. |
| Java / activity lifecycle | Adapted `a3088d01` and `c3488e36`: a transition to a hidden host window dispatches `TRIM_MEMORY_UI_HIDDEN` after stopping its activities, including to running local services, the Application and its registered callbacks. A guest-initiated last activity finish waits up to one second for a replacement; a finish requested while handling host Back, or explicit host shutdown, does not wait. Headless lifetimes are not shortened and scoped process exit is separate. |
| Java / scoped process exit | Adapted the Java slice of `df6b4563` and the uncaught-exception part of `d09645b6`: `Runtime.exit`/`System.exit` from code of another manifest process (its own class scope) reaches `JVM_Exit`, which calls `Processes.exiting`; that process alone is marked dead, `Runtime.shuttingDown` is reset and finished hooks are dropped, and `Processes$Exited` unwinds the thread. The main Looper continues, another Looper ends and other threads end quietly. Its services are removed without `onDestroy` and clients in other processes get `onServiceDisconnected` on the main thread; the next component makes a fresh scope. An uncaught exception on a non-main thread of such a scope ends that process the same way. Exit from the app's own process still ends the app. Overlay: «Process: secondary process exited alone». Verified by a full JDK 8 framework compile and a syntax check of `mg_dvm_jvm.c`; no guest-app run. Per-process PIDs and native scoped exit remain gaps. |
| Java / process shared libraries | Adapted `bdce9c32`: an app eligible for `android.test.base` passes it to its other process scopes, before their APK classes. Foreign service scopes do not inherit the client's library. A host DVM test checks scoped class identity, isolation and precedence; the end-to-end guest process is not verified. |
| Java / plugin class loaders | Adapted `54dd7bb3`: an app loader that overrides `loadClass` gets its own class scope before the app's, while using the app's native library namespace. The Android-libcore host regression checks conflicting classes, class-loader identity, and existing isolated splits. Real applications and device behavior remain unverified. Overlay: `Loader: app plugin class scope created`. |
| DVM / class and name lookup | Adapted `440901c2`: previously linked classes, interned names and stable service-scope resolutions can be read without the runtime lock. Published table heads use atomic reads and writes; child scopes and WebView's dynamically overridden glue class and its arrays are not cached. The GC class-change barrier remains in publication. Host DVM tests passed with and without JIT (5,120 checks) and with Android libcore (5,248 checks), including a WebView DEX added after the initial class and array lookup; ARM/ARM64 syntax and overlay tests passed. Device behavior is unverified. Overlay: `Runtime: service class lookup cached`. |
| Java / GL debugging | Adapted `1febab7e`: app-requested GL/EGL wrappers forward calls to the current driver, retain its public interfaces, and optionally check errors and GL thread ownership or write a trace. No rendering backend changes, readback or software fallback. |
| Java / installer session activity | Adapted `fbd70375`: newly created sessions are inactive, open handles keep a session active, and closing a handle twice does not release another handle. A committed session remains active while still listed. |
| Java / installer session persistence | Adapted the open-session part of `21887d37`: app-private records retain IDs, package names, creation time and artifact names across restart and cache clearing. One runtime owns the records at a time; a new runtime drops expired and sealed sessions, preserves unreadable records for diagnosis, and never resubmits an in-progress commit. Restored APKs still go through normal validation and Aurora confirmation. Inherited installs are blocked separately below. Offset/length parameters on `openWrite` are also ignored by pinned upstream `21887d37`, so resumable byte-range writing is outside this parity claim. |
| Java / text classifier fallback | Adapted `5cd9a4d7`: the entity configuration supports defaults, inclusions, exclusions, hints and a local Parcelable round-trip. Classification requests retain their UTF-16 range; link and language requests retain the text. The built-in fallback preserves selections and returns empty results without creating actions, links or language hypotheses. Application-provided models, custom link application and IPC marshalling for the other value types are not implemented. |
| Aurora / external guest intents | Adapted `75297adb`: the exact implicit `ACTION_MAIN` email and messaging category cases dispatch `mailto:`/`sms:` through Aurora RuntimeManager OpenURI, from the direct picker host or the existing store/install forwarding host. Host-approved `http(s)`, `mailto`, `sms`, and `tel` URIs are forwarded on the Qt UI thread; unsupported, credentialed, malformed, oversized, and control-character URIs are rejected. The result means Aurora accepted the request, not that another app launched. Custom Android choosers, host app discovery, and activity results remain unsupported. |
| Aurora / Gecko crash reason | Adapted `c7af7faf`: on POSIX, the Gecko reason pointer and string are read with the host's fault-tolerant small-memory copy, capped at 300 bytes; a separate `MOZ_CRASH:` log line precedes the complete fault report so the reason is not lost to the 1,024-byte log-line limit. Windows retains its existing access path. A malformed or inaccessible guest string is omitted. |
| Aurora / mouse wheel | Adapted the Java wheel path of `37b7a162` and generic targeting from `77504b98`. Direct and embedded previews deliver one `SOURCE_MOUSE` scroll with both fractional axes, surface coordinates, arrival time and modifiers. Pointer events go to the top eligible touchable window; non-pointer events go to the key window and focused child. The standard scroll and list views handle the wheel with density-aware distances and return it at their edges. The native CEF WebView forwards its wheel input through the SDK; the preview uses its existing swipe fallback only when the active backend does not advertise direct wheel input. |
| NativeActivity / mouse wheel and hover | The native activity driver consumes the existing host wheel and hover, with mouse source/tool, coordinates, modifiers and signed scroll axes in `AInputQueue`. The queue tracks hover enter/move/exit separately from active fingers and ends hover on focus loss or pause. This does not implement Java-window `InputQueue` forwarding or the full NDK event payload from `77504b98`. |
| Aurora / mouse hover | Adapted the Java hover path of `37b7a162`. The direct preview and worker deliver real mouse motion to the top eligible window and child, with enter/move/exit and the same letterboxed geometry as touch. Touch-generated mouse events do not start hover, and leaving, grabbing, resizing or destroying the surface ends it. The Qt window and worker IPC regressions each passed eight consecutive SDK host runs. |
| Java / context buttons | Adapted the `View` part of `071aca6b`: a secondary mouse down uses the existing context-menu path at the pointer position. After app generic-motion handlers, secondary mouse and primary stylus button presses can invoke a context-click listener; release or cancellation clears the press without dispatching a normal click. Aurora's direct preview now supplies Java mouse-button events; actual hardware delivery remains unverified. |
| Aurora / physical mouse buttons | The direct preview maps physical left, right, middle and forward buttons into Java `SOURCE_MOUSE` events; the Java runner emits button transitions and a `KEYCODE_FORWARD` pair. Held buttons and the forward key are released on host pause. If the native event queue is full only of UI actions, the latest absolute mouse-button state is deferred until the UI batch drains instead of being dropped. Back retains its existing navigation path. NativeActivity keeps the primary-button touch fallback when the Java mouse backend is unavailable. The Qt host regression passed for primary, simultaneous secondary/middle, forward cancellation and legacy touch fallback; the native queue regression verifies UI-event preservation and deferred press/release state. The Java event-factory test and Aurora hardware behavior remain unverified. |
| Aurora / direct-preview keyboard metadata | Physical Qt key events carry Android repeat counts derived from Qt's autorepeat sequence, generic Shift/Alt/Ctrl/Meta state, and the Qt native scan code through the Java driver's event queue. Back remains on the existing navigation path; drivers without the richer callback retain the old key behavior. The focused Qt regression checks modifier mapping, repeat progression, scan-code retention and cancellation releases; the Java input-queue regression checks packet retention. Qt does not provide stable device IDs or left/right modifier identity here. |
| GLES / Adreno identification | Adapted `09afa1d1` for Aurora's drivers: recognized Adreno renderer strings from Mesa, Turnip or ANGLE become `Adreno (TM) <model>` and `Qualcomm` for apps. Versions, extensions, unknown GPUs, software renderers and native Chromium/WebView callers retain their original strings. The EGL provider and renderer selection are unchanged. |
| EGL / native view-window geometry | Adapted `18171e62`: dimension queries on a live managed window use its current buffer geometry before the render loop swaps. This preserves explicitly requested buffer sizes and does not recreate a backing surface or change regular pbuffer queries. |
| OpenSL ES / buffer queue capacity | Adapted `2f9fa3bf`: the PCM player's locator limits its own queue. Standard and Android simple buffer queues both return `SL_RESULT_BUFFER_INSUFFICIENT` when full; `Clear` frees their slots. The existing limit of 64 remains the upper bound and the default for a zero request. |
| Audio / completion timing | Adapted `1aed3094`: the mixer returns an exhausted buffer before it reads the next one, including during resampling across buffers. It retains a copy of the preceding sample, invokes the callback outside the audio lock, and checks current queue state afterward. |
| Java / audio position callbacks | Adapted `c174759a`: `AudioTrack` dispatches a one-shot marker and periodic notifications from the mixer's frame position, on the supplied Handler or the track-creation Looper with main-Looper fallback. Handler replacement, pause, stop and release invalidate the old watch. Catch-up is bounded to 16 periodic notifications per poll, as upstream. Static-track resume also restarts the mixer. |
| bionic / `SO_REUSEPORT` | Adapted the Linux path from `165815d7`. Setting and reading the guest option uses the host socket; two opted-in UDP sockets can share a port while a nonparticipating socket cannot. The Windows-specific bind flags and error translation were not ported. |
| Java / default network identity | Adapted the value API from `ed8c22ed` and the identity transitions from `1d83c135`: handles and parcels round-trip by ID, capability-only updates retain the ID, and a new default link gets a new ID. `ConnectivityManager` resolves only the current ID and reports the previous ID on loss even if its poll missed the offline snapshot. This does not imply socket binding or multiroute routing. |
| Java / address and route values | The value-type portion of `3e67f095` is adapted in the overlay. `IpPrefix` masks host bits and distinguishes address families, `LinkAddress` preserves host bits and link attributes, and `RouteInfo` applies longest-prefix selection including unreachable routes. All three have value-based parcel round-trips. Host-derived `LinkProperties` are still partial. |
| Aurora / active link properties | For `3e67f095`, an unambiguous ConnMan service matching Qt's single active bearer supplies the host interface and its active per-service name servers. The core uses the guest-visible name, addresses, MTU and DNS; `LinkProperties` includes directly connected prefixes and explicit IPv4/IPv6 defaults from the interface's visible Linux route tables. It leaves absent and ambiguous defaults unset. Link changes, including DNS-only changes, are delivered without changing the network ID for capability or route-only updates. Address/route/interface/MTU/DNS identity comparisons, route-based reachability and IPv4/IPv6 provisioning are implemented for the available snapshot. |
| bionic / network-handle lookup | The synchronous part of `94c90b5c`: `android_getaddrinfofornetwork` uses the real host resolver for the current Android handle (or zero for the system default). Malformed and stale handles fail explicitly. This does not bind processes or sockets to another route. |
| bionic / default-bearer selection | Adapted the remaining native selection exports of `94c90b5c`: `android_setsocknetwork` validates the active/zero handle and the open Internet socket; process and DNS selectors independently remember a validated handle and support clearing it. The checked getters reject unwritable guest outputs. This is the upstream single-bearer contract, not a Linux routing change or a persistent socket pin. |
| bionic / pollable DNS | The descriptor APIs from `94c90b5c` use the Linux host's `libresolv` wire exchange rather than synthesizing A/AAAA records. They preserve DNS records and rcodes, notify poll and edge-triggered epoll, and consume or cancel the guest descriptor without closing a different object if its number was reused. At most eight host requests run concurrently. Cancellation does not interrupt an exchange already inside the host resolver; per-network DNS and Android-specific cache flags are not implemented. |
| Java / DNS-SD | Adapted the discovery, resolution and advertisement behavior of `acdc09c8` on the reported active link. `NsdManager` joins IPv4 mDNS on the selected interface and receives legacy unicast replies; discovery reports PTR arrival, expiry and goodbye, resolution reads SRV/TXT/A/AAAA, and registration announces and answers for local services. Link withdrawal closes the sockets and reports failure instead of advertising through an unrelated bearer. |
| Java / Wi-Fi and cellular state | Adapted part of `f3cb87c7`: `WifiManager` reports the active Wi-Fi identity and DHCP address/mask from the current link, or disconnected when no Wi-Fi link is known. Aurora does not fill unobserved Wi-Fi frequency or rates with synthetic defaults. `TelephonyManager` reports a connected default cellular bearer even without validation. Legacy shells keep their compatibility behavior. |
| Java / network broadcasts | Adapted the `CONNECTIVITY_ACTION` and Wi-Fi network-association events from `f3cb87c7` and `d248fbd7`. The sticky queries use the latest snapshot; a bearer replacement reports the old and new sides of failover. Known loss is distinct from unknown state, and validation alone does not broadcast a new link. Runtime receivers retain their Handler; manifest delivery is restricted below target SDK 24 and 26 respectively. This is not a Wi-Fi radio-state broadcast. |
| Java / Wi-Fi radio, scans and join | Ported `f5df0841` and `72169941` over ConnMan (`aurora/wifi_host.cpp`): sticky `WIFI_STATE_CHANGED_ACTION`, `getWifiState`/`isWifiEnabled` from the wifi technology's `Powered`, `setWifiEnabled` (targetSdk < 29, as Android) through `Technology.SetProperty("Powered")` with ENABLING/DISABLING broadcasts, `connect(WifiConfiguration)` through the strongest service of that SSID (`Passphrase` then `Service.Connect`), and `WifiManager` scans through `Technology.Scan` and `GetServices` with exact SSID bytes from the service path. The ConnMan sandbox permission (included by `Internet`) allows these calls. No platform-app exception exists here. Test-overlay events: "Wi-Fi: network joined for app" and "Wi-Fi: radio switched for app". |
| Java / `NetworkInfo` | Adapted the value behavior from `f3cb87c7` and the creator portion of `5ee47836`. `NetworkInfo` retains its detailed and coarse states, flags, subtype, reason and extra through an explicit Parcel format. Roaming comes only from a known active-bearer fact. Failover is represented on the loss value in the replacement broadcast, and each receiver gets its own mutable payload. |
| Java / preferences | Adapted `aa658b15` and `17fb56c6`: private writes use generations and a separate writer lock. Shared-service writes merge the latest file with the pending edit set under a host sidecar lock, without holding the readers' monitor during the merge, sync or rename. Unwritten edits remain visible and in order after a failed write. A filesystem that cannot grant the lock fails the write instead of silently writing without coordination. |
| Java / thread scheduling | Adapted `4039f915`: a Java TID addresses its live thread peer, and bionic reads or writes the same logical nice value. On Linux, background nice switches ordinary guest threads to `SCHED_BATCH` and can be reverted; existing nonstandard host policies are untouched. A negative guest nice does not grant privileged host priority. |
| JNI / thread environment | Adapted `5003b1a0`: each thread has its own `JNIEnv` table pointer, initially pointing at the shared runtime table. Replacing it on one thread does not affect another. An explicitly attached thread resets the cell on detach; storage follows the host thread's lifetime instead of being leaked. |
| JNI / dependency initializer | Adapted `60b5213b`: `JNI_OnLoad` resolves in the requested library and then its own `DT_NEEDED` closure, not in unrelated loaded libraries. Java load state, exception handling and `FindClass` context remain keyed to the requested load. Unity's explicit library load path and initialization tests predate this change. |
| DVM / 64-bit arena index | The existing heap covers `1cdfe86d`: it indexes arena starts by page, keeping the exceptional sorted-list search locked rather than reading that list during insertion. An Aurora-tree regression based on `42876c52` verified that a reader kept finding a held array while new arenas were allocated. |
| DVM / explicit GC | Adapted `1b7a1e56`: `System.gc` requests its own concurrent collection and waits for it when safe; under the runtime lock or with concurrent collection disabled it retains the stopped fallback. Registration and completion are synchronized under the same cycle lock, and failure is reported instead of returning success. Concurrent callers and fallback pass host DVM tests with JIT thresholds 0 and 1; ARM syntax is checked. Address-shortage and collector-failure paths were not injected, and device behavior is unverified. Overlay: `GC: explicit collection completed alongside` or `GC: explicit concurrent collection failed`. |
| DVM / DEX caches | Adapted `f2fe8dac`: resolution caches use lazily allocated 32-slot pages, published atomically, and the census includes cache memory. This supersedes the DEX-cache candidate in the original driver triage below. Host DVM regressions cover page boundaries and concurrent page creation; Android-libcore and loader isolation also pass. ARM syntax is checked, but device memory savings and runtime behavior are unverified. Overlay: `Loader: DEX cache uses lazy pages`. |
| DVM / interface cache | Adapted `c29b5124`: a class allocates its interface-call cache on the first resolved interface call, with atomic publication when threads race. Host tests exercise concurrent creation, replacement and actual interface dispatch; ARM syntax is checked, but device behavior and memory savings are unverified. Overlay: `Runtime: interface cache allocated lazily`. |
| DVM / class members | Adapted `80921650`: DEX class field and method lists are allocated for their exact counts, with no allocation for an empty list. Host DVM and Android-libcore tests cover class linking and dispatch; ARM syntax is checked, but device behavior and memory savings are unverified. Overlay: `Runtime: class member tables compact`. |
| DVM / method code metadata | Adapted `5e254ceb`: a bytecode method's code item is derived from its instruction pointer instead of stored separately; methods without instructions have no code item. Host DVM tests cover concrete and abstract methods and exception line numbers, and Android-libcore and ARM syntax checks pass. Device behavior and memory savings are unverified. Overlay: `Runtime: method code metadata compact`. |
| DVM / StringFactory cache | Adapted `9cc1e6d6`: up to 16 String constructor signatures retain their corresponding libcore StringFactory method; uncached signatures use the original lookup. A host Android-libcore test counts method lookups and verifies repeated construction reuses the factory. ARM syntax is checked; device behavior and speedup are unverified. Overlay: `Runtime: StringFactory lookup cached`. |
| DVM / JIT call depth | Adapted `9e8af439`: quick compiled calls no longer consume the limit reserved for native-to-interpreter entries; the host stack check still bounds them, and a hand-back into the interpreter is counted. A focused host regression exercises 220 nested quick calls, and the DVM suite passes with JIT threshold 1. ARM/device behavior remains unverified. |
| DVM / JIT native entry | Adapted `dc906c41`, `3259b290`, `d8eae3bd` and call weighting from `394c4f26`: calls from native code enter available compiled starts and count toward compilation without compiling before the first execution. Hand-backs do not re-enter the same start; `String` constructors replace aliases in compiled frames. Host regressions cover C-only calls, compiled entry, hand-back and string construction. ARM syntax is checked; runtime/device behavior remains unverified. |
| DVM / JIT conservative roots | Adapted `897e76a0`: temporary invoke arguments are cleared before compiled execution and unused call/result storage is initialized, avoiding accidental retention on conservatively scanned host stacks. A host GC census regression covers the initial JIT transition. In an exploratory repeat of that regression in the same process, an object was still retained from an unidentified conservative root; device behavior remains unverified. |
| DVM / ART DexFile cookie | Adapted `d4f4a754`: JNI and reflection expose ART 9-shaped native DEX objects, including APK multidex and in-memory DEX, while the runtime retains loader ownership. Host Android-libcore tests inspect the object layout, locations, checksums and loader isolation; invalid indices report an error. ARM layout and device execution remain unverified. Overlay: `Loader: ART DexFile cookie exposed`. |
| Binder / caller isolation | The local `Binder` already stores caller UID/PID in a `ThreadLocal` and clears/restores it per thread, covering the storage change in `c1585834`. This does not establish parity of every inter-app transport. |
| Java / sparse arrays | Adapted `38305b4b`: `SparseArray` and `LongSparseArray` mark removed slots and compact before indexed reads. Removing multiple captured indexes no longer shifts the remaining indexes between calls. Stored `null` values remain distinct from deleted entries. |
| Java / looper queue | Adapted `fdb96db3`: `quitSafely()` rejects new posts and runs messages due at the time of the request, while `quit()` drops all queued work. Adapted `6fbcd799`: enqueue wakes a waiting looper only when the post becomes the new head; shutdown and idle-handler notifications are unchanged. |
| Java / input queue allocation | Adapted `a06e7af1`: the event count is read under the queue lock, but allocating the Java result does not hold it. The bounded batch preserves the existing overflow policy, coordinate and timestamp layout; unconsumed events remain for the next poll and allocation failure consumes nothing. |
| Java / handler construction | Adapted `5868724d`: a `Handler` retains its original queue and rejects a missing looper at construction, while preserving the port's implicit main-looper fallback. Reflection can see the Android queue and async fields and the boolean Looper/MessageQueue constructors. Async handlers mark posted messages but do not add sync barriers. |
| Java / math utilities | Adapted `32a1e0e4`: numeric stubs implement normalization, interpolation, geometry and checked addition. The existing float-returning guest descriptors for integer-argument `min`/`max` are preserved rather than replaced by the upstream integer return type. Angle interpolation wraps in both directions. |
| Java / process memory summaries | Adapted `bad44c4f`: Java heap use and the host process sample fill the nine Android memory summary keys for the current PID only. Aurora falls back to actual host RSS when there is no memory probe. RSS and Java heap use estimate the breakdown; they are not kernel PSS or sharing measurements. The fallback is telemetry-only and does not change garbage-collector memory policy. |

The proc-fd behavior was adapted from upstream commit `af1181e9`. The
`mg_syscall_abi.inc` table remains generated data and must be regenerated
through the repository's script and NDK r21e headers when syscall-table
changes are needed; it must not be hand-edited.

## Deliberately not counted as gaps

- Windows host APIs and Windows-only paths are not directly portable to
  Aurora OS. They require a separate semantic adaptation, not a bulk copy.
- The upstream loader change that compares host paths using Windows rules
  is not appropriate for Aurora's filesystem semantics.
- Existing local or concurrent changes are not evidence of parity unless
  their behavior was directly verified against the upstream requirement.

## Remaining audit

| Area | Status |
|---|---|
| bionic / FIFO validation | A real Aurora app using Realm and the target ARM syscall paths have not been exercised on-device. The host test does not exhaust cancellation/restart, broken-pipe signals or epoll conformance; sharing a FIFO between standalone runtime processes is outside upstream's process-local model. |
| bionic / SQLite validation | The diagnostics report competing library images, not cross-runtime locking or SQLite corruption prevention. Path-mutation diagnostics cover local files, not paths mediated by an external storage broker. Neither actual I/O failures on Aurora nor all guest ABI lock layouts have been exercised on-device. |
| Dynamic loader | The executable is present, but not the system-library image and ordering portion of `628580aa`. Versioned `libc.so` generation and binding (`4887b2bc`, `0840fb30`) still require a matching API 28 export fixture, a trusted runtime image, scope-safe symbol resolution, and consistent `dlopen`, `dlsym`, `dladdr` and maps. Relocation, namespaces and library lifetime are only partially audited. |
| Java / thread scheduling validation | Java TID selection and the actual Linux scheduler policy were exercised separately. There is no end-to-end Java-to-DVM-to-scheduler execution result on Aurora. |
| Java / job network validation | The Aurora host has not been validated on-device against the actual Qt and ConnMan backend, including roaming, explicitly metered Wi-Fi and ambiguous multi-bearer routes. No device background scheduling claim is made. |
| Java / networking | `3e67f095` still lacks a complete per-network route/resolver model and the wider `LinkProperties` API; the link snapshot does not claim source-specific routing, multiple active routes, or per-network socket binding. Per-service DNS is exposed only for one unambiguous active ConnMan service. The native advisory selection APIs do not implement Java's binding stubs or actual route pinning. Wi-Fi radio state and association control (`f5df0841`, `72169941`) are ported but not run on the device: Sailfish ConnMan hides `Passphrase` behind its access policy, so joining a new secured network from the sandbox may be refused (reported as `JOIN_DENIED`); ConnMan gives no PHY kind or current link rate, so `e1f9acf3` is ported as the ABI (`rx_mbps`/`tx_mbps`, `PHY_EHT`) and `getConnectionInfo` on the active Wi-Fi link now carries the ConnMan service's SSID, BSSID, signal and frequency for an app that may have the location, with rates and standard left unknown (-1/0) rather than synthetic. DNS-SD uses an IPv4 multicast transport, with no subtype advertising/browsing, conflict probing, continuous service-info monitoring, or hardware offload. Target Qt/ConnMan, procfs and multicast permissions require an Aurora check. |
| Physical input | Java `Window.takeInputQueue` now creates/destroys a per-window native queue and forwards touch, key, mouse, hover, wheel, stylus and generic pointer payloads, including source/device IDs, modifiers, repeat/scancode, buttons, pointer IDs/tools and 32 axes; unhandled native keys return to the window callback. Native regressions cover payload delivery, unhandled keys and move coalescing. The NativeActivity queue retains its earlier touch/key/wheel/hover paths. Direct-preview Java apps receive standard Qt physical key presses/releases as Android keycodes; text-field commits remain on the existing IME path. Direct-preview events now carry synthesized repeat counts, generic Shift/Alt/Ctrl/Meta state, and Qt native scan codes. Qt does not supply a stable device ID or left/right modifier identity through this path. Direct previews also receive physical Qt mouse-button transitions as `SOURCE_MOUSE`; host regressions cover the input translations, while Java event-factory tests and hardware behavior remain unverified. Device enumeration and gamepad events are adapted from `c74d76c3` and `071aca6b`: the core keeps the host's keyboards, mice and game controllers (`megler_input_device`, `megler_device_key`, `megler_gamepad_axes`); `InputDevice` lists them with sources, key sets, joystick ranges and controller numbers, and `InputManager` listeners hear additions, removals and changes. Unlike upstream, a controller whose number changes is reported as changed. Java apps receive gamepad keys with repeat counting and `Generic.kcm` fallbacks; `SOURCE_JOYSTICK` moves carry both trigger axes and fall back to D-pad keys. NativeActivity queues receive the same keys and axes. On Aurora, `AuroraInputDevices` reads `/dev/input` evdev nodes (the sandboxed process is in group `input` and sees them): keyboards and mice are listed only, controllers are read with xpad/hid-sony/pedal axis layouts. A Qt key with a native scan code is attributed to the listed hardware keyboard. Regressions cover classification, button and axis mapping, normalization, and the `InputDevice` list; no physical controller on Aurora has been tested, and rumble is not exposed. Qt Back remains separate, and the `View` handlers alone do not provide host input. Native CEF does not receive Java hover. Its wheel API carries both deltas but has no modifier field; Shift is applied in the guest. The values in `c74d76c3` do not imply hardware support. No physical input on Aurora hardware has been verified. |
| Contacts scope | As in pinned Megler, distinct raw contacts are not merged, the profile is empty, only local directories are listed, and stream items and display-photo writes are not supported. The port does not expose host contacts or a shared cross-app address book. Real sync adapters and guest photo descriptors on Aurora still need a device check. |
| GPU / `SurfaceTexture` | `b74ec5bb` latches a bitmap into an external EGL texture; it does not import a GPU-only producer image at the pinned ref. The port has the matching bitmap upload path and a consumer-context check, but parity for this path still needs a guest GL regression. Aurora's separate GPU-only producer path hands frames to the compositor and rejects latching in the app's GL texture. Zero-copy latching is an Aurora integration gap, not another feature implemented by this upstream commit; it requires ownership and fencing without CPU readback. |
| Java / shared-service preferences validation | A two-JVM test verified nonblocking edits, competing writers and retry; the native Linux regression verified contention and release on descriptor close. ARMv7 and ARM64 syntax checks passed. The JVM test substitutes the lock bridge, so the complete Java-to-native path has not run on the device. Coordination requires every writer to use the sidecar. |
| DVM / runtime | Isolated features have 96 dedicated slots, separate from the 48 existing module scopes. The local implementation supports one loader per installed feature, not additional arbitrary loaders over the same APK. Scoped Java exit (`df6b4563`) is adapted (see the process row above the gaps); per-process PIDs, native `exit`/`getpid` in a scope (`e30ac8b3`, `fe6a2549`), isolated processes and library unmapping (`0eae93db`) are not implemented: native `getpid` overlaps the Vivino fork-emulation hunks in `mg_libc_misc.c`. Named-process feature instances and `bindIsolatedService` are not implemented. |
| DVM / ART compatibility | The inspectable/hookable guest `libart.so` and DEX-open path (`420efbcd`) have not been adapted. Apps that inspect or hook those ART internals may fail; the DexFile cookie adaptation and normal DEX loading are not evidence of that compatibility. |
| Java / framework / framework-overlay | The activity data matcher is shared, but verified-domain selection and newer URI-relative groups were not ported. The pinned resolver exports filter priority as metadata and keeps the first matching filter for each component; a new priority sort is not a required adaptation of that resolver. Archived manifests without a resource table cannot resolve foreign strings from the running app's resources. Main-process split routing has not been exercised through a full guest app on Aurora. The framework delta is not fully audited. |
| Java / install preapproval | `2430cac4` reports preapproval success before asking the user. Aurora's authenticated channel requires a staged candidate and has no pre-download, session-bound approval message. The guest accepts the locale metadata and sends the Android `STATUS_FAILURE_BLOCKED` result with `EXTRA_PRE_APPROVAL`; it leaves ordinary commit and its confirmation available. Actual pre-download approval and an end-to-end install on Aurora remain open. |
| Play Feature Delivery / inherited installs | Upstream `1046d665` relays Play Core requests through shared request/event files to the real `com.android.vending` split-install service; `2b3bb5e8` adds its `MODE_INHERIT_EXISTING` split-only session. This port has no `PlaySplits`. `PackageInstaller` now retains the session mode, reports it through `SessionInfo` and restores it after restart; records written before this change restore as full installs. Host tests cover both modes and legacy records. The install path still accepts whole APKs or bundles, not inherited split-only sessions. Aurora Store (`com.aurora.store`) is a different app: its [public source at `bcd6a76`](https://github.com/AuroraOSS/AuroraStore/tree/bcd6a76bf5131e9ef12615bfb008fb7483ad2621) downloads from Google Play and its session installer writes downloaded APKs with `MODE_FULL_INSTALL`. Read-only inspection of the device's installed Aurora Store 4.8.5 (version code 77, one APK) found no split-install action in its merged manifest and no split-install protocol identifiers in its DEX files; this does not rule out a different internal API. The user chose the upstream relay for a compatible Store, without requiring its installation or substituting an Aurora Store adapter, and approved adapting inherited installation through the manager. A direct `addSplit` port cannot write to the real installation: `source.txt` points at a published shared APK copy, whereas the manager's actual library and its `splits` directory are separate. Manager-mediated updates are not implemented. Standalone RPMs use the base and splits embedded in their own resources, so updating the manager's copy alone cannot make a new split available there; propagation to those runtimes is also needed. The existing app-storage lock is held while a target is running, whereas upstream accepts a split for a running target to use on its next start. Upstream `Native.addSplit` does not verify APK signatures; the user directed this path not to add that requirement. |
| Java / installed-app signers | `1841e5c7` reads certificate bytes from a guest-visible APK when the shell does not supply them. Extraction of certificate bytes is not verification of the signed APK and must not become a trust source for web links or package-identity checks. The Aurora application's package library and trusted signer metadata need to be verified together before expanding the fallback. |
| Java / text-to-speech | `5367b12d` and `b75e1ad9` are ported: Android 9's `TextToSpeech`/`TextToSpeechService` and helpers, the system engine (`megler.Speech`, labelled "System speech") listed for `TTS_SERVICE` and bound in the app's process, its check/sample/install activities, ordered utterance callbacks, WAV output, and the core's `megler_speech_host` natives. Aurora has no speech engine on the device (checked: no eSpeak/RHVoice/speech-dispatcher or D-Bus speech service), so `megler_run_config.speech` stays empty: `TextToSpeech` now initializes and answers `LANG_NOT_SUPPORTED`/`ERROR_NOT_INSTALLED_YET` instead of never calling `OnInitListener`; Windows' installable-language answers (`LANG_MISSING_DATA`, unavailable voices) are given only when a host has speech, and `INSTALL_TTS_DATA` returns `RESULT_CANCELED` without opening a Windows page. Actual speech is blocked on a host synthesizer (a bundled engine or an Aurora speech service). Test-overlay events: "Speech: TTS engine bound" and "Speech: no host voices". |
| Driver triage updates | These updates supersede the corresponding candidate labels in the original triage below. `9058e668` is ported: OpenSL ES PCM recording shares the Aurora microphone with `AudioRecord`, with serialized takeover and stopped-reader handling. A host test covers a mono PCM buffer, queue capacity, callback and stop; the microphone test covers takeover and concurrent start/stop. Float and guest-device recording remain unverified. Overlay: "OpenSL ES: microphone recorder created". `9258c7a9` is adapted for Aurora: BlueZ's asynchronous initial query now reports UNKNOWN instead of prematurely reporting no adapter; a later snapshot supplies the real state. Aurora's host state callback already returns immediately, unlike the Windows API that motivated upstream's worker. Host and core tests cover the initial UNKNOWN and subsequent state; the core suite passes 312 checks. This does not implement GATT or radio power control. `d8dab50f` is ported and its font-file regression passes in `gfx_native_test` (1879 checks, zero failures). `9c3ab404` is already covered by Aurora's `stop_shell` clearing `have_views`, so the next view image is copied whole; no device verification is claimed. The overlay-rules test passes independently; the full overlay test intermittently times out during D-Bus IPC. |
| Bluetooth discovery update | The discovery part of `6fa54242` is adapted: `startDiscovery` uses the existing LE scanner, broadcasts each found address once and finishes on cancellation, failure, radio-off or timeout. This is not classic inquiry; radio power control and GATT are still missing. The isolated host Java regression exercises broadcasts, deduplication, cancellation, stale timers, timeout, failure, radio-off and permissions using a scanner stand-in; run `core/tests/bluetooth-discovery/test.sh` with `ACL_FRAMEWORK_CLASSPATH` set to compiled framework classes and stubs. The guest stand-in regression was compiled but not executed, and device discovery is unverified. BlueZ's object manager responded on the connected device. Overlay: "Bluetooth: discovery uses LE scan". |
| NFC host discovery | This update supersedes the NFC candidate in the original driver triage below. The reader uses a separate system D-Bus connection to nfcd, requires Android NFC permission and the standard Sailjail NFC permission (standalone apps request the latter only when declared in their manifest). It supports `Tag`, `NfcA`, `IsoDep`, NDEF reads and writes to safe Type 2 tags up to 48 bytes, rechecking CC, locks and TLV under `Acquire`; other writes are reported unsupported. Host D-Bus stand-in, APDU, Tag/NDEF and standalone RPM tests pass. The connected Aurora device exposes `org.sailfishos.nfc.daemon` and an `/nfc0` adapter; read-only queries found NFC disabled and reader/writer mode but not card-emulation mode on this adapter. Actual reader exchange and Sailjail access with NFC enabled and a tag have not been tested; other devices may differ. HCE is not implemented: the installed nfcd 1.1.15 (Daemon API 3) lacks `RegisterLocalHostService` and `RegisterLocalHostApp`. These appear in nfcd API 4 (1.2.0 or later), but its `LocalHostService` may intercept a SELECT before the system wallet, its public API does not expose AID owners or prevent conflicting `LocalHostApp` registrations, and SELECT returns a fixed `9000` instead of Android's response ([host routing](https://github.com/sailfishos/nfcd/blob/1.2.0/core/src/nfc_host.c), [D-Bus plugin](https://github.com/sailfishos/nfcd/blob/1.2.0/plugins/dbus_service/dbus_service_plugin.c)). Safe support requires authoritative AID arbitration or an nfcd change. A host stand-in verifies that HCE features and callbacks stay disabled and no host service/app is registered even when an adapter advertises card emulation; real-device HCE is untested. |
| NFC / HCE decision | The user decided to leave HCE unsupported for now after reviewing the Aurora API limitations described above. |
| Running memory pressure | `cbd22805` is not ported. Its Windows address-space thresholds do not apply directly to Aurora's 64-bit host, and Aurora currently supplies no `memory_limit` or `memory_usage` callbacks: the corresponding core probes return zero. The connected device exposes `/proc/pressure/memory` and `/proc/meminfo`; reading through the manager's process root found meminfo accessible but PSI denied, while its memory cgroup reported a practically unlimited limit. This is not a direct in-process sandbox test, and an appropriate mapping to Android trim levels remains unverified. Reusing the Windows thresholds or interpreting total system usage as this process's usage would be misleading. `TRIM_MEMORY_UI_HIDDEN` remains separate and already implemented. |
| Background sampler | Adapted `9e3ef5be`: a paused app that has not produced audible mixed PCM for ten seconds reduces sampler wakeups to once per second; the sampler exits when the app ends and the mixer stops starting host writes after observing the end. Host tests cover the pause/audio policy, silence, audible samples, the timing threshold, normal playback and suppression of output after end. The sampler's full pause/resume timing and on-device power use remain unverified. Overlay: "Runtime: background sampling reduced". |
| Additional triage | `74b34bae` fixes pixel-pack buffers in the upstream CPU readback path, which this Aurora GPU-only `mg_java_gl.c` does not contain. `5da9416b` remains open: its lock-free read-only WAL workaround explicitly cannot safely follow a writer's checkpoint, so it is not a safe general replacement for proper shared-memory and locking support. |
| Aurora host and UI | The port is not tracked by Git in this workspace. The inspected shared-microG producer regenerates activity JSON from the APK in a temporary directory, forwards the JSON object without dropping fields, and `PhoneApps` already refreshes cached metadata when its bytes change. The normal standalone manager library is currently advertised as unavailable, not a persistent activities cache like upstream's Windows shell. No general cross-app discovery parity or on-device end-to-end Aurora IPC result is claimed. |
| Inter-app activity and service delivery | `9c5db786`, `b7d6c6af`, `372f2b3b`, `eeab4ae9` and `42b86c85` are ported according to the inter-app workstream: upstream file-based flat Intent/results and cold/warm activity launch, shared `source.txt` APK mounting, in-process HostedApps services and activities of an already hosted package, and alias-preserving Intent components. The user also approved the selector-copy correction in both Intent variants. The former alternative IPC was removed. Package host tests passed; on-device behavior is unverified. HostedApps keeps Megler's four-host and 16 MiB base APK limits and excludes Google packages, providers and split-code hosting. BIND_ and requested permissions are checked; signer grants are not. |
| Original driver triage | The next row preserves an earlier heuristic inventory, not current statuses. In particular, its original gap list predates the NFC reader, OpenSL ES recorder, input allocation, inter-app activity/service and background sampler updates above. Use the individual entries and commit CSV for current evidence and remaining limits. |
| Drivers and platform integrations | Triage of the 126 upstream commits touching `core/src/drivers` (added-line presence against the working tree, then by subject; a line heuristic, not a verdict). Windows-only or Windows-memory-model work, not counted as gaps: 32-bit address-space reserves and arenas (`0ae4fe48`, `0ca47566`, `1f77be38`, `25087554`, `44f612a6`, `4675dbad`, `75866a07`, `8f98575a`, `92fd06eb`, `a558447e`), commit-charge/census/address-map logging (`102eda23`, `46045e09`, `48f781bc`, `8c446f66`, `b4f5044d`, `e06035a2`), Mesa/ANGLE/D3DKMT (`23a8c7a9`, `448fe6ea`, `648cf2df`, `89389260`), Windows lock priority inheritance (`86935a0c`), Windows' AAC decoder fallbacks (`3371efc7`, `fe157ded`), Windows saved networks (`9a81c7be`), the shell's shared-texture ring (`b1f9a0e6`), ANGLE's surface rebound after a D3D keyed-mutex copy (`0b693d1a`). Diagnostics-only, deferred: profiles, wait naming and thread censuses (`13ea2905`, `1d8f1e09`, `2607a574`, `27131a28`, `27749c0b`, `30b1bd31`, `30d7dcb6`, `32a36829`, `56150775`, `74a88884`, `89935fbb`, `cb4bb32c`, `e2fce660`, `f3f827ca`, `f5617032`, `2e072362`, `09dbe11b`, `386cf45a`). Platform-app (AOSP Settings as a guest) items `a4372494`, `ba92db72`, `fbe42341`, `2d7a7f2c`, `34a88c1c`, `a6cc433d`, `f4255c74`, `6bd32007` depend on running Android's own Settings, which the port does not ship. Feature gaps not yet ported (largest first): NFC (`eedbd071`), JIT code cache across runs (`a59f79c8`), compacting collector (`bac04955`), another app's service hosted in-process (`372f2b3b`), another app's activity with its whole intent (`9c5db786`), `OPEN_DOCUMENT_TREE` (`cca3273d`), OpenSL ES recorder (`9058e668`), Chrome SurfaceControl layers (`286d17ed`), lazy library text (`2fffd13d`), `HardwareBuffer` (`0077b47a`), NativeActivity subclasses (`cda25bdf`), ProcessPhoenix restarts (`5e1ed096`), GPU name (`09afa1d1`), brightness (`925611d4`), `VideoCapabilities` (`acae5c6f`), `onTrimMemory` levels (`cbd22805`), manifest process names (`b713acc0`), DEX cache pages (`f2fe8dac`), font files (`d8dab50f`), other apps' splits/APK paths (`54065ab8`, `b7d6c6af`), screen-on/screen-saver (`63864702`, `2b685318`), thread priorities (`18bcbd15`, `adc3ba82`, `ed4f1d61`, `4039f915`), and smaller GL/canvas/EGL/surface items (`18171e62`, `74b34bae`, `9c3ab404`, `0e1b6d47`, `4383ace2`, `3a33b91c`, `a9a7484d`, `64be27a4`, `b47d89b3`, `eefb2be3`, `9e3ef5be`, `5da9416b`, `bdce9c32`, `f7f0c387`, `443c2129`, `6fa54242`, `9258c7a9`). Items that may already be adapted differently (`37b7a162`, `77504b98`, `a06e7af1`, `d36ca977`, `1d83c135`, `2b26d13b`) need a behavioural check. Ported since the triage: `6cb1bc13` (round-rect radii scaled together, core regression in `gfx_native_test`), `0683ffdd` (`BlendMode.MULTIPLY` as transfer mode 18; Aurora's QPainter canvas draws it with `CompositionMode_Multiply`, which is that formula, and the GL fast path falls back as for the other blends; the CPU stand-in has it; the GL canvas comparison test needs a GLES context and was not run on the host) `be3dafc7` (`RuntimeShader` paints fill nothing), `ea694d28` (a paint's `BlurMaskFilter` blurs what it fills through the shell's `save_layer_blur`, which Aurora's GPU canvas already has; the CPU stand-in blurs too, and `gfx_native_test` checks NORMAL and OUTER on a bar; overlay "Graphics: BlurMaskFilter blurred"), `84aec6b1` (`Typeface.createFromFile` hands the shell a view of the file, one face per unchanged file; Windows' `mg_big_alloc` reserve replaced by the heap; Aurora's `typeface_from_data` copies the bytes; checked in `gfx_native_test`; overlay "Graphics: typeface loaded from file"), `4baa1dbb` (libcamera2ndk's `ACameraManager`/`ACameraMetadata` over the shell's cameras; `test_camera_ndk` passes 25 checks on the host against the camera stand-in; overlay "Camera NDK: camera list read"), `43e7c802` (late swaps no longer sleep another period), `de4d9c6b` (a `GLSurfaceView` thread retries a refused surface) and `45858f69` (Unity's `getWindowManager()`, `PREVIEW_SDK_INT`, `HFPStatus.clearHFPStat`; its guest-library tests need ARM guest builds and were not ported). Graphics totals: `gfx_native_test` 1868 checks, 0 failures. |

## Validation and limitations

The Linux host test sources and test executable compiled. The focused weak
import regression ran and passed. With the two weak-import fixtures present,
the host suite reported **10,197 checks, 51 failures**. The remaining failures
were in the pre-existing host-run limitations: SQLite operations against a
read-only repository mount and missing Android guest APK/library fixtures
(including the basic guest and native-activity tests). This result does not
establish that the full suite passes.

For split capacity, the focused Linux bundle test generated 97 feature splits
and verified that the first 96 were kept and read back (202 checks, no
failures; external fixtures were not present). The changed Java sources
compiled against existing host classes. This does not verify launch or
resource loading on an Aurora device.

The scoped native lookup regression, with an ELF fixture supplied as
`libt_unres.so` in the bundle test's fixture directory, loaded the actual
ELF from both the split and the app library directory through the same-APK
scope and rejected both in an unrelated scope. The Linux bundle runner
reported 212 checks, zero failures; external Android bundles were not
supplied. Aurora ARMv7 and ARM64 cross compilers syntax-checked the native
sources and regression, but Windows and device execution were not tested.

`SparseArrayRemovalTest` and `LooperQuitTest` passed on the host JVM with
Java 8 bytecode. The looper regression substitutes the host clock and
disables the native input poll; it exercises the actual framework queue
and dispatch, not Aurora input or Viber on a device. It verifies both wake
decisions and fails if notification on a tail post is restored.
It also verifies the handler's reflected constructor and original queue.
`MathUtilsTest` exercised normalization and brightness-related operations,
angle wrapping, rectangle fitting, overflow and the preserved guest descriptor.
`ResolvedFilterTest` ran the actual base and overlay query code and checked
explicit and implicit results, flags, priority, URI constraints and copy
independence. Activity and `IntentFilter` Java regressions also passed.
`MemoryInfoTest` passed with both ActivityManager variants and verified
the nine summary keys, missing native input, and that foreign PIDs
receive no measurements. The Linux native suite also verified that
touching allocated pages raises the RSS sample: 10,298 checks, the same
51 normalized baseline failures. The native telemetry sources passed
Aurora ARMv7 and ARM64 syntax checks; no device run was performed.
`PackageParserTest` and `ActivityIntentMatchTest` passed with binary
manifest ZIP fixtures. The isolated HTTP tests passed both the SDK and
header checks and the bidirectional-stream and HPACK loopback cases,
using JDK TLS in place of Aurora's AndroidOpenSSL provider.
`MemoryFileSizeTest` passed with a host `Os.fstat` fixture; the real
libcore entry point was not exercised on-device.
`PersistableXmlTest` passed against a host XML Pull implementation for
typed and nested values, escaping, caller parser position, and malformed
number and array input.
`StorageVolumesTest` passed for the private/emulated volume paths, absence
of removable disks, parcel round-trip and all five context accessors.
`SQLiteSessionTest` passed with two real SQLite connections behind a
host JDBC fixture. A reader left the write lock available, an immediate
transaction reserved it, and a contended yield preserved deferred mode.
`GeofenceProviderTest` passed for provider creation, its stable binder,
and circular request/source-mask behavior.
`SharedConnectivityTest` passed for all six parcel formats, validation
of a nearby network's provider, and service behavior without a backend.

The ARMv7 fixture in `core/tests/guest/arm-tp-trap` used the Aurora compiler and
QEMU user mode with the SDK sysroot. The real patcher and POSIX fault
handler exercised ARM and Thumb opcodes, both outcomes of a Thumb IT
condition, and rejection of an unregistered or modified trap. Omitting IT
advancement makes the conditional regression fail. The core and loader
passed ARMv7 and ARM64 syntax checks. No application or Windows device was
used. The Linux host suite ran 10,296 checks and reproduced the same 51
baseline failures, with no change in the normalized failure list.

An isolated ARMv7 executable under QEMU verified that `dladdr` returns the
Thumb address with bit 0 set while the diagnostic address has that bit
cleared. It also checked the 2040 UTC conversion and formatting on ARM32;
the Linux host regression covered local-time conversion and formatting too.
The directory-descriptor regression checked cross-directory rename, removal,
scanning, ownership validation, invalid descriptors and flags, and
`AT_EMPTY_PATH`. The guest identity regression also checked the descriptor
limit and the error for a null output pointer. The combined Linux run
reported 10,239 checks and the same 51 failures in SQLite and missing guest
assets, with no change to the failing assertions.

The Java host regression checked all five iterators, empty filters, authority
ports, pattern metadata, and copying without sharing a list. Using the port's
URI parser, it also verified exact and wildcard hosts, case folding, port
matching, and rejection of a URI without a host. The pattern checks cover
all five kinds, escaped characters, repetition and ranges, rejection of
malformed bounds, and the filter queries that consume them. They do not
cover browser discovery or activity resolution end to end.

The focused activity regression verified MIME, port, path, and SSP
matching through `Manifest.resolveIn`. It also constructed an archived
binary manifest and exercised its parser through the same resolver.
The installed-app fixture passed a synthetic APK through the native
`megler_apk_describe_activities` producer and then through `PhoneApps`,
including port/path/SSP matches, legacy JSON, and incomplete metadata.
The Aurora manager IPC path was inspected but not exercised.

The split fixture checked that a launcher declared only in a feature APK
retains landscape orientation in the native report, that a base launcher
takes precedence, and that foreign and non-split APKs do not add activities
to the JSON description. The Java fixture checked split identity, launcher
metadata and inheritance of base theme and task affinity. The split component
regression also checked service filter and permission inheritance, receiver
permission and provider authority. Resolved component records preserve the
split name rather than flattening every declaration into the base APK.

The binary-manifest graph fixture also exercised a configuration APK and a
child feature listed before their owners, a missing feature, a cycle and a
duplicate name. The bundle suite reported 225 checks and zero failures with
a native ELF fixture and without external Android bundles. Both Aurora ARM
compilers accepted the changed sources; isolated class loading has not run.

The Linux DVM-only run reported 5,008 checks and no failures. The new JNI
regression verified distinct cells, their default table, stability within a
thread, and isolation when both threads replace their table pointers. The
full Linux run reported 10,296 checks and the same 51 failing assertions
after normalizing line numbers in the two edited test files.

The Linux host suite ran pinned to CPU 21 so a hardcoded CPU 0 could not pass.
It checked the `getcpu` output and fault, targeted signals and the emulated
fork child's exit status, standard ELF header stride and the rejection of a
truncated table, and TLS initialization and isolation using a real ELF with
20,032 bytes of TLS. The combined run reported 10,270 checks and the same
51 failing assertions from the host baseline. The dynamic TLS fixture tests
the x86-64 `__tls_get_addr` path, not ARM64 TLSDESC or an Aurora device.

The guest-path regression checked an explicit path, a neighboring library,
app and runtime defaults, and agreement across the three reporting APIs.
The Linux run reported 10,292 checks with the same 51 failing assertions
as the prior run.

The Linux weak-scope fixtures exercised publication via the guest's
`RTLD_GLOBAL` flags and the ELF's `DF_1_GLOBAL` tag, service-scope isolation,
and IFUNC behavior both before and after the provider's text became executable.
A 384 MiB sparse standalone ELF loaded with a 224 MiB process address-space
limit; the loader rejected the same fixture after its program headers were
truncated. The Linux run reported 10,402 checks with the same 51 normalized
baseline failures.

The host JVM job and network regressions passed, as did the isolated native
snapshot and Qt/ConnMan D-Bus tests. They exercise synthetic network changes
and a mock ConnMan service, not an actual Aurora service or device.

The Linux priority regression exercised a live peer thread's background
policy and its reversal without changing the caller, then rejected the
terminated target. The Adreno assertions exercised a real guest GLES import,
the `eglGetProcAddress` result, a Chromium DSO and the Java driver stand-in.
The JNI initializer assertions confirmed own-export precedence, dependency
fallback, no unrelated lookup, and one call per Java load handle. The Linux
JNI run reported 10,441 checks and the same 51 normalized baseline failures.

The base and overlay JVM runs checked split component `splitName`, the manual
saved-state formats and a `Resources` subclass that delegates `getTextArray`
to `getStringArray`. The Java priority fixture checked peer selection,
`tid == 0`, and rejection of terminated targets. A native regression followed
`stat` through the guest startup stack, auxv and `DT_DEBUG` to a loaded library,
and matched the executable in `dl_iterate_phdr`. Another regression queried
portrait and landscape dimensions without swapping, then applied explicit
buffer geometry. The native OpenSL ES regression used the actual engine and
queue interfaces, covering both locator kinds with capacities of one and
two. The concurrent arena regression checked actual heap growth and required
successful lookups both before and during growth. The Linux suite reported
10,488 checks with the same 51 normalized baseline failures; the GL block
had 335 checks and no failures. The changed native sources passed ARMv7 and
AArch64 syntax checks. The Qt overlay rule test covered the saved-state,
resource, EGL and queue events.

The audio continuation fixtures measured zero sample error at three input
rates, using both repeated and alternating buffers. Callback clear,
pause/resume and destroy were checked at a resampling boundary. The Linux
`SO_REUSEPORT` loopback bind and synchronous resolver-handle regressions
passed; the Linux run reached 10,552 checks with the same 51 normalized
failures. The Java handle and callback tests
passed with the base and overlay parcels; they included stale handles and a
same-transport reconnect between polls. The native snapshot fixture exercised
100,000 concurrent publications. IPv4 and IPv6 masking, longest-prefix route
selection and the route value parcels passed with both parcel variants. The
overlay link fixture checked an initially unknown interface, positive and
withdrawn metadata, explicit defaults, no defaults inferred from addresses,
and callback-copy isolation. The Qt fixtures exercised nested ConnMan D-Bus
properties and IPv4/IPv6 kernel route parsing, including ambiguous defaults.
The new overlay rules passed, and the audio and native network sources
passed ARMv7 and AArch64 syntax checks.

The native network-selection run reached 10,602 checks with the same 51 normalized
baseline failures. A loopback-only nameserver supplied A, raw TXT and NXDOMAIN
responses. The fixture also exercised poll, one-shot edge-triggered delivery,
`FIONREAD`, short output buffers, cancellation and descriptor-number reuse.
It checked the new socket/process/DNS selectors against the active/default
handle, invalid handles, invalid and non-socket descriptors, and bad guest
outputs. Both Aurora ABI syntax checks and the test-overlay rules passed.

The DNS-SD JVM fixture ran using real loopback UDP in an isolated Linux
network namespace, in both dual-stack and IPv4-only socket modes. It checked
compressed-name parsing, malformed packets, TXT ownership and parcels,
discovery, resolution, legacy unicast, registration/goodbye, inactive/stale
networks, cancellation and reconnection. It does not exercise the guest
libcore or an Aurora device.

`WifiLinkTest` and `NetworkConnectivityTest` checked Wi-Fi identity and DHCP,
withdrawn metadata, cellular data state without validation and unchanged
network callbacks. `NetworkBroadcastTest` exercised the production dispatch
path with simulated snapshots and deterministic handlers, including sticky
values, unknown, validation-only changes, failover, SDK eligibility,
unregister, `NetworkInfo` parcel round-trip and independent receiver payloads.
`JobContentTest` exercised observer flags, owner identity, URI deduplication,
ancestor/descendant matching, Handler delivery and atomic rejection of mixed
shared-microG batches. It also checked the preserved single-URI shared route,
real file descriptors and pre-open cancellation. `WebViewScopeTest` checked
the native Aurora provider, startup and late configuration from different
guest scopes, invalid suffixes, and preservation of the live provider and
its selected suffix. Chromium startup itself was not tested.
`core\tests\guest-contacts\run.ps1` passed with a real SQLite engine and the
production provider, resolver, and contracts on a host JVM. It checked
separate read/write permission denials, batched inserts with back-references,
one post-commit notification, rollback without notification, seven-digit
phone lookup, rejection of unsafe mutation URIs, a real photo descriptor,
preservation of rows on reopen and refusal to reset a newer schema.
The graphics fixture checked subclass construction, constant state copying,
inflation at the current XML tag and themed dispatch in both graphics variants.
`AudioTrackPositionTest` uses the real Looper and Handler with a controlled
mixer position; it checks markers, elapsed periods, handler replacement,
reentrant pause, static-track resume and stop/reset. The existing Looper
regression passed. `InputEventsTest` exercised event metadata, modifiers,
virtual keyboard text, current and historical axes, batched and split
pointers, and raw-coordinate isolation in the existing touch path. The local
Parcel regressions checked type tags, repeat and scan code, pointer history,
raw coordinates, and isolation from edits by either writer or reader.
The native input fixture proved the producer can enter during Java array
allocation, verified the two timestamp words and both signed, fractional
wheel axes in a mixed input batch, checked allocation failure and re-ran
the native-text overflow cases. The native input transport passed ARMv7
and AArch64 syntax checks. The isolated Qt preview fixture exercised
portrait and landscape margins, simultaneous axes, unchanged touch grabs,
and validated IPC to the correct worker. The WebView QML smoke used a test
browser; the CEF adapter compiled against the SDK but did not run Chromium.
The preference fixture verified real file
replacement, concurrent reads, a stale queued apply after commit, edits made
during a write, and retry after rename failure. The Qt test-overlay rules
passed for the new diagnostics.

Against a fresh selection of 3,310 framework sources, JVM fixtures verified
BLE scan values and rejection paths, job completion and work-item delivery
through restored Parcels, and shared-preference durability. The Qt overlay
fixture verified that the BLE and job diagnostics reach the test overlay.

On the cached Linux x86_64 Android 9 root, the isolated DVM fixture exercised
two dependent feature APKs, a config APK, a hardlink alias, parent-first
duplicate resolution, rejection of the wrong parent, and base/feature class
identity. A real guest `JNI_OnLoad` found child and parent classes while the
library stayed in the app's ELF namespace. The JVM context fixture checked
the feature/config loader graph, context copies and the unchanged shared
route with a loader double. ARMv7 and AArch64 syntax and the Qt overlay rules
passed. This does not validate a complete split app lifecycle on Aurora.

The selected framework compiled against the host JVM for the Intent, text
widget, hidden UI, last-activity exit, and GL debug regressions. The lifecycle
fixtures check one trim per hide, continued delivery after a callback throws,
and with a controlled clock, replacement after 100 ms, exit at one second,
and immediate Back behavior. The GL fixture uses simulated driver interfaces;
it does not validate a proxy call in a running GPU context on Aurora.

The classifier fixture checked request snapshots, empty results, UTF-16
ranges and the entity configuration Parcel. Installer fixtures checked
open-handle counts, asynchronous blocked preapproval and closed-handle
rejection. Separate JVMs exercised real filesystem replacement and lock
contention, recovery after cache clearing, cleanup of sealed/expired sessions,
preservation of malformed records, and rejection of an invalid restored APK
through normal commit validation. The lock bridge was a host double; no
installation or delivery to Aurora's confirmation UI was attempted.

The host JVM regression checked strict selection of implicit email/message
intents, including a MIME type with no data, and rejection of explicit,
selector, data and dual-category variants. Aurora's gallery host regression checked allowed and rejected URI
forms, worker-thread dispatch, busy serialization, deferred delivery after
stop, and RuntimeManager reply handling; the Qt test-overlay rules also passed.
A guarded host-ELF fault regression checked both a 300-byte Gecko reason
ending at a page boundary and a short reason ending immediately before an
unreadable page. The NativeActivity wheel and hover run reported 10,657
checks; its 51 normalized failures matched the pre-existing baseline.

After Java-window `InputQueue` changes, the focused native input regression
reported **335 checks, 0 failures**. A broader host run reported 10,690 checks
and 52 failures; its normalized failure set had one additional missing-library
failure in the Gecko crash fixture because `libt_gecko_crash.so` was not
generated in that run. This is not a baseline-equivalent full-suite result.
ARMv7 and AArch64 syntax checks and Qt overlay rules passed, as did the
framework context JVM test. Window input on Aurora hardware was not exercised.

For physical mouse buttons, the focused Qt host regression passed for primary
click/move, overlapping left/right/middle state, forward-button release on
ungrab, and the NativeActivity touch fallback. The embedded-preview host test
passed, and the error-log regression passed under a D-Bus session. The broader
audio-preview suite reached its `Left edge grab failed` assertion under Qt's
`minimal` platform; it remains unverified on a supported display. The Java
`MotionEvent` factory regression and Aurora hardware path were not run.

The native Java-input queue regression filled the bounded queue with UI actions,
verified that those entries remained unchanged, and checked that a deferred mouse
state was appended after the queued UI batch drained. It also checked the latest
release coordinates, press-then-release ordering, and key repeat/meta/scan-code
packet fields.

The direct-preview physical-key regression passed for letter, navigation and
Tab key mappings, modifier conversion, repeated-down counts, scan-code retention,
focus-loss cleanup, Back press/release and ignored unknown keys. Held keys are
released when the preview loses focus, its window deactivates, or its
player/back-preview changes. Qt overlay rules include the one-time physical-key
forwarding diagnostic. The native Java-input queue regression checked the key
metadata packet, but the Java receiver sources could not be compiled here
because `javac` is unavailable. Device IDs, left/right modifier identity and
Aurora hardware behavior remain unverified.

Per-network DNS now comes from the unique active ConnMan service. The ConnMan
D-Bus parser, host link test, native link snapshot test, and test-overlay rule
passed. The focused `LinkPropertiesSnapshotTest` and `NetworkConnectivityTest`
also passed on JDK 17 using the host fixtures, together with
`NetworkRouteValuesTest`. `LinkProperties` now has its own Parcel layout for the
interface, MTU, addresses, routes and numeric DNS servers; the regression checks
a round-trip and that reading stops at the end of the snapshot. The actual
target ConnMan service and guest DNS behavior remain unverified on Aurora
hardware.

Java `Window.takeSurface` now attaches a full-window `SurfaceView` and forwards
creation, size/format, redraw and destruction callbacks, including callback
replacement and release. A host test using surface and decor doubles covers
portrait/landscape dimensions, callback reentrancy and stale events; the real
decor sources compile separately. This is only a prerequisite for Java
`NativeActivity`, not implementation of its lifecycle, input, or native bridge.
Actual Aurora GPU rendering, surface lifecycle and device behavior remain
unverified.

No product build, device deployment, or commit was performed. Remaining work
is to continue the feature-level review of the uncompleted areas above, verify
each candidate against Aurora behavior and ownership, and update this map as
gaps are either implemented, rejected as inapplicable, or confirmed already
present.
