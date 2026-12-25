# Native scene prototype

## Accessibility semantics groundwork

The Android `View` implementation retains accessibility heading and pane-title
metadata and exposes an accessibility provider supplied by its delegate.
`AccessibilityNodeInfo` retains virtual-child references, bounds, collection
metadata and actions, and can dispatch an action to its source provider.
`RangeInfo` also retains its type, minimum, maximum, and current value,
including an indeterminate range. This preserves range semantics for future
Compose progress and slider bridges; it does not substitute their drawing.
The `Native scene semantics: View metadata available` overlay line means only
that a View supplied heading/pane metadata or a delegate supplied a provider;
it does not indicate that a Compose tree was traversed or rendered.

An isolated Java fixture covers virtual children, metadata copies, collection
roles and action dispatch. A separate JVM fixture exercises the actual overlaid
View and its delegate against compiled framework classes, with logging stubbed.
Neither test exercises a real Compose application. The partial View-to-scene
bridge and PageHeader substitution are described below; page reflow and inverse
touch mapping are not yet implemented.

## Text update optimization

When only a text command's position, horizontal scale or alignment changes,
the retained texture updates its target rectangle using cached font metrics.
Raster changes still use the image path, and failed content creation is retried.
The overlay reports text repositionings and image update attempts; attempts
can include cache hits. The metrics file also records intervals over 25 ms and
the maximum interval. Those intervals include idle time and are not GPU
completion times or definitive missed-frame counts.

An isolated Qt 5.15.13/Mesa host run moving 256 text commands measured
p50/p95/p99 CPU update times of 1856/2674/3289 microseconds before and
138/239/307 after. This is a synthetic segment benchmark, not device FPS.
Matrix-only movement does not use this fast path; its actual use in Bandcamp
requires measurement on the device.

For partial-replay investigation, the metrics file records the ordered command
counts of published composition frames as `scene_command_counts`, with up to
512 samples per reporting window and `scene_counts_dropped` for any overflow.
The overlay shows the number of published frames and the minimum and maximum
command counts. A changed count alone does not establish an incomplete frame.

The temporary `Segment IDs/5s` overlay counts created command nodes by whether
their RenderNode ID was present in the previous contents of the same QSG
segment, and individually removed command nodes by whether their ID is present
in its next contents. Segment-root destruction is excluded from removal
counts. Pooled nodes are counted only when physically created or destroyed:
admission to and reuse from the pool are not individual removals or creations,
so those ID counts no longer describe all identity changes. The metrics file
records the same four counters. An ID present in
both contents does not prove that an operation ordinal shifted: commands can
legitimately be added or removed. An absent ID does not prove that a
RenderNode was recreated: it can represent ordinary visibility changes or
movement between segments. These counts do not establish the cause of
flickering, and their collection has not been measured on the device.

This is an experimental screen-only renderer path, not a complete Android UI
migration. `frame_show()` sends the current display-list replay to
`PreviewGpuCanvasHost`; the host records supported operations in order and
submits one frame of commands to the Qt Quick scene. The preview page draws
Silica controls and text in that shared scene. `PreviewSurface` remains above
the visuals to forward touch and mouse input to Android. In scene mode its
transparent `QQuickPaintedItem` backing texture is requested at 1x1 instead of
the screen size. Host compilation passes, but the backing-size behavior has
not been checked on the Aurora device.

The standalone scene uses a context-only `PreviewGpuItem` to publish the
Qt Quick GLES context for the GPU canvas. It returns no scene graph nodes and
does not present a full-screen Android texture. The real `PreviewSurface`
context startup and the transparent context-only item were checked on Mesa
GLES 2 and 3. On an Aurora device, Bandcamp 1.0.9 and Store 1.0.1 opened
and the user confirmed visible application content; Store was only partially
drawn and touch did not work.
The embedded GPU worker sends ordered scene commands and exported texture
resources to the parent process, which composes them in its own Qt Quick scene.
The CPU-only worker retains its separate pixel transport. IPC tests use
synthetic frames; actual DMA-BUF import, synchronization and resource lifetime
on the device are not yet verified.

Recognized SwipeRefreshLayout indicators are suppressed on the Android side,
including when the Aurora indicator cannot be rendered. Its gesture and refresh
callback remain Android-owned; touch is also mirrored to the Aurora delegate
in the composition process. The offscreen delegate and its embedded behavior
have not yet been verified on the device, and a missing indicator is possible.
Native-scene touch dispatch accepts a submitted scene of the current
viewport size without requiring a legacy bitmap frame; it rejects stale scene
dimensions during resize. The first forwarded touch is reported in the test
overlay. These input changes have not yet been verified on the device.

The current vertical slice renders solid rectangles, rounded rectangles,
ellipses, filled/stroked vector paths, text with Aurora's theme font,
source-over bitmap draws, and semantic markers for buttons, switches, radio
buttons, check boxes, progress bars, sliders, text fields, combo boxes, and
list highlights. Paths with move/line/quadratic/cubic/close verbs become
QSG triangle geometry; fill rule, color/alpha, affine transform, opacity,
stroke width/cap/join, and miter limit are retained. The typed scene also
triangulates non-rectangular clipping paths, including holes, into QSG clip
nodes. These stencil clip edges are not antialiased. Native controls with such
clips retain their Android fallback, and text
uses the QSG text fallback rather than a rectangularly clipped Silica Label.
The first queued complex clip is reported in the test overlay; it does not
confirm GPU rendering.
Repeated clip preparation and triangulation use bounded caches. Mesh-cache
entries have a 64 KiB per-segment and 4 MiB process-wide accounted budget;
when full, the scene triangulates normally instead. These limits do not include
the canvas cache, existing QSG geometry, temporary allocations or GPU memory.
Host tests cover reuse and eviction, but device performance is not yet verified.
The path triangulation uses QtGui's
private `qTriangulate` API, which must be present in the target SDK. Bitmap
draws preserve source crop, scaling/sampling, alpha, affine transforms,
opacity, and rectangular clipping. QSG textures are shared per bitmap
ID/version or EGL frame identity within a window. Bitmap `SRC_IN` color
and `SRC_ATOP` color filters use a bounded cache of tinted premultiplied images; `DST` is the
identity filter. Other bitmap color filters remain unsupported. The first
queued `SRC_IN` tint is reported in the test overlay. This filter path has
only been verified by host tests, not on the device. The QML controls are visual
representations; Android still owns control state, focus, callbacks, and input
behavior. Text uses the Aurora font rather than the Android typeface, so glyph
metrics and appearance can differ.

The current source submits typed commands directly. Contiguous graphics are
rendered by persistent C++ QSG segments between QML Silica controls and text
labels, retaining command nodes using the display-list occurrence path and
operation sub-index. Eligible single-line text runs use Silica `Label`, with
Android's text, color, position, baseline, clipping, opacity and affine
transform retained. Text requiring the previous path or a failed label
creation falls back to the QSG text rasterizer. Font metrics can still differ
from Android's. Labels are visual only: Android retains input and focus.
View display lists can mark a platform or AppCompat toolbar's actual title,
or an accessibility heading, with the View identity and bounds. These markers
travel with the drawing operations and transforms of the same scene frame.
The same scope mechanism identifies platform/AppCompat toolbars, Material bottom
navigation and Bandcamp's `Switcher` without position-based guessing. Descendant
commands retain the enclosing panel identity even inside a nested text scope.
When an eligible panel has a recorded background and its Aurora `AppBar`
delegate is ready, that background is replaced by the theme's panel background.
Recognized panel text and icons use theme colors only while that same delegate
is ready; other artwork and page backgrounds are unchanged. Simple panel ripples
with known input ownership use a Silica `BackgroundItem` press highlight while
Android retains the input. If the panel delegate is unavailable, the recorded
Android background and colors remain. `Native scene: Aurora AppBar panel active`
reports a ready delegate, not successful device rendering or complete coverage.
Separate overlay markers report themed panel text and icons and a ready panel
press-highlight delegate; they do not prove that the user tapped a control.
Synthetic host rendering covers both orientations and the delegate-failure path;
device theme and interaction remain unverified.
Separately, a fully visible platform action bar, app-owned Android Toolbar, or
recognizable AndroidX/legacy AppCompat Toolbar with supported buttons can use
an interactive Aurora `AppBar` overlay. Its native gesture and buttons dispatch
to the current Android actions through an independent request channel. Once the
native host confirms readiness, the platform or AppCompat toolbar is omitted
from drawing and display-list updates, while its layout and actions remain
available. If the native host fails or the toolbar becomes ineligible, Android
drawing resumes. Animated, transformed or translucent toolbars and their
ancestors use the Android fallback. Native popup menus remain above the bar.
Closing a native popup explicitly reopens the Aurora bar as well as restoring its
input, so a collapsed native control does not leave a suppressed Android toolbar
blank. Native button and pulley actions carry their gesture coordinates through
the AppBar channel; accepted actions publish them to the existing one-shot menu anchor
tracker, including popups posted to the next main-thread turn. Pulley coordinates
are mapped from Aurora's rotated gesture area into the page before reversing the
aspect-fit screen transform. Aurora only exposes the last horizontal release
coordinate and its vertical activation coordinate, not the full release point.
Action drawables recognized by the shared icon mapping use the corresponding
Aurora theme icon directly, including their RTL mirroring and opacity. Unknown
drawables retain the existing transport; no icon is inferred from button labels.
Simple logos and action buttons are supported; unsupported custom views, unavailable
hosts or failed icons retain the Android bar and its gesture fallback. A simple
single-row Compose Material 3 top bar can use the same bridge when its three
known layout IDs and accessible actions are recognizable. Icon buttons use
their accessibility descriptions as text; unlabelled or complex content,
overlap, unsupported Compose internals and ambiguous panels retain the Android
bar. Material 2, obfuscated internals and two-row bars are not guaranteed to be
recognized. The Compose bridge is covered by synthetic host fixtures, not a real
Compose application or device gesture. Unlike the View-based bars, its
original Compose node is still drawn underneath the overlay; selective Compose
draw suppression is not yet implemented. Native readiness and actions are
reported in the diagnostic overlay; these messages do not establish device
gesture behavior.
Compose popup windows replaced by native menus do not draw or update their
display lists. A Compose dialog or menu whose source window is made fully
transparent likewise skips both operations, and they resume when its alpha is
restored. A list popup already showing its Android fallback stays on that
fallback through updates rather than opening a second native popup over it.
Other Android dialog bridges do not yet suppress their source windows.
Button and editable-text View scopes also carry a frame-local occurrence ID
shared by their own native control and text commands; repeated drawings of the
same View get distinct occurrences. `Native scene: control text ownership linked`
reports a matched scope, not that its native background has loaded. The consumer
must separately establish that the specific native control is ready before
changing text colors; editable or ambiguously styled text is not recolored here.
An eligible single-run toolbar title uses Silica `PageHeader` within the
original View bounds and uses the theme highlight color only when its panel
background is ready; otherwise it preserves the Android text color. A section heading
uses the theme heading font. A partially clipped title, a title with multiple
runs, or one too large for its View retains its original Label. The overlay
reports `Native scene: semantic PageHeader ready` when a title actually fits.
This does not reflow the page, alter Android hit-testing, expose a complete
semantic tree, or yet provide Compose semantics. The Bandcamp 3.3.6 APK has
an unobfuscated `getTitleTextView` accessor despite obfuscated fields. Its
offline home screen was rendered through the current scene pipeline on a host;
it uses an image logo rather than a title, so that capture does not exercise
PageHeader. Synthetic PageHeader frames were also rendered in both orientations.
AppCompat title recognition, device theme colors and device behavior remain
unverified.
Geometry is reused when only color or transforms change; fallback text runs
are rasterized into cached textures. Controls and labels are updated only when
their data changes. Replay still happens for every submitted frame. Duplicate command
identities are reported and all occurrences remain visible, although correct
identity generation is required for stable reuse.
Detached command-node wrappers are reused within their original segment, with
a shared process-wide limit of 256 wrappers. The pool releases bitmap, text,
EGL and complex-clip content on admission; it may retain small filled-rectangle
geometry (at most 12 vertices). The limit does not account for driver memory.
The temporary `Scene pool/5s` overlay and metrics file report wrapper reuse and
matching rectangle-geometry reuse separately. Created/removed node counters
track physical allocation and destruction, which may be delayed until segment
destruction; reuse does not mean all drawing content avoided reconstruction.
Host GLES pixel and lifecycle tests do not establish device FPS or DMA-BUF
behavior.
Canvas drawing and graphics-layer filters preserve application colors rather
than applying a global accent tint. Material foreground, normal-control and
outline system roles use neutral palettes; accent roles remain accent-based.
Framework EdgeEffect suppresses glow and stretch visuals without retaining
pull distance or scheduling animation frames. Custom application-drawn effects
are not covered.
Exact, untinted and unfiltered `ColorDrawable` backgrounds, selected solid
states of exact `StateListDrawable`s, and simple solid `GradientDrawable`
rectangles (including uniformly rounded ones) use a Silica `Button` marker.
Other backgrounds retain their Android rendering so
custom imagery is not discarded. Android retains text, input and callbacks.
Bitmap/offscreen replay and host rejection use the recorded Android background;
if the QML button or its loader cannot be created, the typed scene reconstructs
the original color, bounds, clip, transform and opacity. The Bandcamp refresh
drawable is currently kept in Android form because its arbitrary drawing cannot
yet be reconstructed safely after a QML failure; its gesture and callback are
unchanged.
For eligible platform EditText backgrounds, the visual underline is replaced
by a Silica `TextField`; Android still draws and edits the text, cursor and
selection and owns focus and the keyboard. If the delegate is unavailable,
the original recorded underline is restored. Custom EditText subclasses keep
their Android backgrounds. Actual text input and these new visual paths have
not yet been verified on the device.
Silica supplies the control styling and theme colors rather than reproducing
Android decoration. Android press state drives the Button's `down` property,
and Android focus changes the TextField background's theme color without
giving the QML editor keyboard focus. The real Silica `TextBase` uses the
editor's `activeFocus` for its thicker animated focus line; the visual-only
field does not show that animation. See the Aurora 5.2.1
[Button](https://developer.auroraos.ru/doc/5.2.1/software_development/reference/interface_and_interaction/silica/silica-types/button)
and [design guidance](https://developer.auroraos.ru/doc/5.2.1/software_development/reference/interface_and_interaction/silica/aurora_os_application_pitfalls).
Application action icons are mapped by resource name: known `ic_*`,
`ic_action_*` and `ic_media_*` names, plus Material and AppCompat library names
after removing prefixes such as `baseline_`, `outline_`, `mtrl_ic_` and
`abc_ic_ab_` and suffixes such as `_24dp`, `_white` and `_material`, select the
matching system theme icon. White variants stay white unless Android supplies a
tint. Generic aliases such as `ic_pencil`, `ic_plus` and `ic_comment` apply to all
applications; there are no package-specific icon tables. Disabled variants,
stateful or auto-mirrored images other than verified AppCompat menu vectors or
recognized simple monochrome vectors, unknown drawables and missing system icons
retain their original Android appearance and geometry.
These mappings are not yet verified on a device.
System icon mappings are currently selected at runtime by resource ID or
known name; they are not generated by image matching during RPM creation.

When the exact mappings miss, a bounded local recognizer analyzes immutable
resource names and simple vector contours on one low-priority daemon worker.
It accepts complete action names inside icon-family naming conventions, such as
`yt_outline_experimental_search_vd_theme_24` or
`quantum_ic_more_vert_white_24`, without a table for either application. Unknown
words are not discarded from the action name. Branding, animation frames,
ambiguous actions and unsupported selection variants stay original. Filled
favorite/bookmark variants use their distinct selected theme icons.
The same known AppCompat path hashes also recognize renamed vectors: inflation
retains at most 4096 characters for a single unnamed, untransformed black/white
path in a 24x24 viewport, without gradients, strokes, clipping or trimming.
Conflicting name and contour matches are rejected. Stateful path colors remain
unsupported; stateful tint and RTL mirroring are preserved for recognized simple
monochrome vectors, whether matched by name or by contour.

The worker does not access live resources, drawables, APK files or image pixels,
and does not perform drawing or change views. A cache miss returns the original
drawable immediately; the decision applies on a subsequent resource load, not
by changing an icon already on screen. The queue holds at most 32 pending jobs;
overload keeps the original and permits a later retry, never caller-thread
analysis. An in-memory LRU cache holds at most 256 positive or negative decisions
keyed by the actual name/contour, not a resource ID. No resource objects are
retained and no decisions are persisted to disk; a new process starts with an
empty cache and changed contours have different keys. The worker exits after
two idle seconds. Exact mappings and existing AppBar role
recognition retain their current paths. Background recognition has not yet been
verified on a device.

Icon-sized drawables left unchanged (8–256 px, aspect ratio at most 2:1, not
`ic_launcher*`) are appended once per resource and reason (`unmapped`,
`mirrored` or `stateful`) to `acl_unmapped_icons.tsv` in the application's data
folder. A background thread writes the file, which is limited to 1000 lines and
persists between launches. Each tab-separated line holds the package/resource
name, reason, normalized name, size in pixels and drawable kind. Unverified
framework resources are not recorded. The collected names are input for adding
mappings; they do not change drawing. This is a historical record: an initial
`unmapped` observation can precede a successful background decision.
Scene bitmap draws materialize a GPU-backed source before copying its pixels
into the command; the legacy direct canvas-copy shortcut is not valid for a
scene-only destination. Previously that shortcut reported success while
omitting the image. This is a possible cause of disappearing elements during
scrolling, but the fix has not yet been verified on the device. Source bitmap
readback can also affect frame time and needs measurement there.

The first difference clip previously used the scene canvas's zero-sized pixel
backing instead of the current scene dimensions, so even subtracting an
off-screen rectangle could discard all subsequent commands. This is fixed in
the prototype and covered by host tests; its relationship to the remaining
device flicker has not been established.

The test overlay samples scene command-node counts every five seconds:
created and removed since the preceding report, and currently hidden because
the node has no content, empty clip or zero opacity. Counts aggregate graphics
segments, including destruction of entire segments; they do not detect
occlusion, off-screen nodes or hidden QML controls.
Additional churn counters classify created and removed commands as root-list,
RenderNode or other identity, separately count repeated RenderNode occurrences,
and report duplicate command keys within a segment. Segment item and QSG root
lifetimes are counted independently; removed-with-root counts are a subset of
removals when a QSG root is destroyed. Empty published frames are counted at
publication, even when the per-frame command-count sample limit is reached;
they do not necessarily imply an empty screen. These counters do not identify
why an identity changed or prove that churn causes flicker.

Command keys use a RenderNode's lifetime ID and its traversal occurrence in
the current frame, then operation ordinals within its display list. Inserting
a parent operation no longer changes child keys. Repeated uses of the same
RenderNode remain unique but cannot retain a particular occurrence's
identity if identical uses are inserted, removed or reordered before it.
Non-node display-list paths still use operation ordinals. Changing keys is a
reuse optimization, not proof of a flicker fix.
The report also counts newly created nodes without content, current nodes
without content, swaps observed with such nodes, and bitmap pixel-copy,
text-raster and GPU-texture cache misses. These do not identify occlusion or
unsupported drawing that never reaches a node.
Unsupported warnings show a fixed, privacy-safe category on the same overlay
line; bitmap color-filter categories include the supported mode name when
known. Beside each `StandaloneDiagnostic-...txt`, a bounded
`StandaloneDiagnostic-...txt.scene-counts` file contains cumulative
per-category occurrence counts, updated even when detailed capture is
disabled. Occurrences count replay attempts, including rejected frames, not
distinct frames or confirmed visible defects; unknown reasons are recorded only
as `other`. The detailed file is not changed while capture is disabled and
resumes its existing behavior when capture is re-enabled.
Partial CLEAR and SRC with a non-rectangular clip remain unsupported and now
leave earlier commands intact rather than clearing the entire scene based
only on the clip's bounding rectangle.

Typed-scene CLEAR commands are applied only where a shown under-view
SurfaceView layer intersects the clear region. A clear outside those layers is
ignored so it cannot erase Android content to reveal the empty Aurora window.
This is a conservative layer-region rule, not a per-SurfaceView association or
full SurfaceControl hierarchy; multiple overlapping surfaces and their exact
clear ownership still need device verification.

Bitmap and text nodes whose content creation failed are retried on the next
scene update even if their commands have not changed. The default viewport
clip is mapped back into command-local coordinates so it does not incorrectly
clip translated content as it scrolls into view. The containing QML scene
still clips to the viewport. These fixes have not been verified on the device.

The earlier implementation retained its commands in a Qt list model. A
synthetic Qt 5.6 minimal-platform benchmark
using 14 mixed commands and 100 single-command changes measured model
publication at 11.758 ms/update before and 0.129 ms/update after, with the
first delegate recreated 100 and 0 times respectively. This is a host-only
measurement, not a device frame-time or end-to-end rendering comparison.
On the Aurora device, active-scroll samples from Bandcamp 1.0.11 versus
1.0.13 give event-weighted mean publication times of 1055.3 and 77.1 ms per
update, and swap intervals of 742.9 and 88.4 ms (approximately 1.3 and
11.3 swaps/s). These are separate runs with manually performed scrolling, not
an identical workload. The intervals are not GPU completion times, and the
instrumented recording excludes View display-list updates before screen
recording. Overlapping stages cannot be summed into complete frame costs.
The user reported a noticeable improvement but remaining stutter. These
device numbers describe the earlier QML-based implementation, not the current
typed-segment source. Publication below 5 ms and sustained 30 FPS have not
been demonstrated for the new path. The diagnostics also measure
`update_ms` per segment update; those samples do not represent total GPU time
and cannot be summed with overlapping sync/render stages.
On the Qt 5.6 minimal-platform host, 100 synthetic updates of a 14-command
scene changing one opacity measured 0.125 ms/update for the earlier list model
and 0.045 ms/update for typed composition. This small host-only comparison
does not render a frame and does not establish device performance.

Bandcamp 1.0.12 crashed when a retained bitmap node changed texture:
Qt 5.6's `QSGSimpleTextureNode::setTexture()` does not accept a null pointer.
The replacement texture is now installed before the old shared reference is
released. A GLES host render checks replacement of shared bitmap textures and
an EGL-to-bitmap transition; the user confirmed that 1.0.13 did not crash
during the measured scroll.

Host validation used the Aurora Qt 5.6.3 build image. The test loads the
current QML composition, instantiates every mapped control, verifies retained
items and affine transform application, and checks aspect-fit geometry in
portrait (540x960) and landscape (960x540). Shared input mapping,
the native layer's touch/mouse passthrough, the existing preview's
portrait/landscape policies, GPU layer ordering, and the Qt 5.6.3 bitmap/EGL
scene test target build pass. A no-context host test verifies that the real
`draw_path` callback submits ordered path data and paint to the shared scene.
The first successful path per scene canvas logs its queueing to the diagnostic
overlay. The path item also passes geometry tests and a pixel-level Qt Quick render on
GLES 2.0 with Qt 5.15.13/Mesa llvmpipe. A separate GPU-rendered screenshot
test on Qt 5.15.13 with Mesa llvmpipe verifies bitmap crop/orientation/alpha
and captured EGL-frame orientation on GLES 3.2 and GLES 2.0; these are
software-rendered host checks, not Aurora-device verification. Qt 5.6 Silica
does not export public `RadioButton` or `CheckBox` types; both markers
currently use its private `Sailfish.Silica.private.CheckBox` component, so
their visual distinction remains incomplete and depends on a private API.
AndroidX `SwitchCompat` (and Material switches that inherit its drawing) also
emits the switch marker, through an `onDraw` hook installed at app start; the
marker is visual only and input stays with the Android view.
Material `LinearProgressIndicator`/`CircularProgressIndicator` reuse the widget
BusyIndicator (18) and ProgressBar (19) markers and add a ProgressCircle marker
(20, value in [0, 1], secondary 0) mapped to a square Silica `ProgressCircle`
centred in the marker rectangle; the Silica scene test checks it in portrait
and landscape, and the host rejects out-of-range values.
Compose draw modifiers with matching accessibility bounds can also emit
existing Silica control markers for check boxes, radio buttons, switches,
sliders, and determinate or indeterminate progress indicators. The bridge
requires an exact standard accessibility class and a fully visible, unlabelled
draw scope whose size matches its semantics bounds; unsupported, clipped,
merged-label, or unknown nodes keep their Compose drawing. It wraps only the
individual draw modifier, leaving Compose state, accessibility actions and
Android input in control. RangeInfo values are retained by the framework
accessibility bridge. This is host-tested against synthetic semantic cases;
real Compose layouts, their draw-node structure and device rendering remain
unverified. Buttons and text fields are not substituted.
Native EGL/video frames can enter the ordered scene via the existing
`drawTexture` path when EGLImage capture/import succeeds; the host screenshot
test exercises a synthetic EGL frame, not the applications' actual media
paths. Filled shapes in the typed scene can use a two-stop clamped linear
gradient with source-over blending, without a color filter or shadow. The
shader's local matrix, unpremultiplied stop colors, paint alpha and inherited
opacity are applied by the scene material. Degenerate or singular gradients,
and shapes whose gradient positions exceed the conservative mediump range,
remain unsupported. A host Qt 5.15/Mesa GLES test covers pixel colors,
transforms, clipping, opacity and draw order; this is not device verification.
The first queued bitmap `SRC_ATOP` tint is also reported in the test overlay;
the message indicates submission, not confirmed presentation. Its filter color
is the source and the bitmap pixel is the destination. This uses Qt Gui's
public `QPainter::CompositionMode_SourceAtop`, on an individual cached bitmap,
not a full-screen Android bitmap fallback. See the Aurora 5.2.1
[C++ API list](https://developer.auroraos.ru/doc/5.2.1/software_development/reference/cpp_api),
[Qt 5.6 composition modes](https://doc.qt.io/archives/qt-5.6/qpainter.html#CompositionMode-enum)
and [Android PorterDuffColorFilter](https://developer.android.com/reference/android/graphics/PorterDuffColorFilter).
The implementation does not prove pixel-perfect Skia equivalence for all
sampling or color-space cases, and has not been verified on an Aurora device.
The host callback test compares transparent, translucent and opaque source and
filter alpha against the CPU stand-in within 2/255, for both scene formats.
A separate Qt 5.15.13/Mesa llvmpipe scene test draws the Qt 5.6.3 callback's
filtered bitmap with transform, complex clip, opacity and an overlaid shape. Seven
sampled pixels differed by at most 1/255 per channel on GLES 2.0 and 3.2;
these are synthetic host results, not device performance or visual parity.

Unsupported operations are omitted rather than sent through the old
full-frame presentation path. Path shaders, color filters, shadows, and
non-source-over blends; other bitmap color filters, shadows, and non-source-over
blends; flipped or invalid source/destination rectangles, bitmap edge
antialiasing, path edge antialiasing/Skia raster parity,
other shaders, blurred layers, and canvas copies remain unsupported or
ignored. Each unsupported operation is reported in the diagnostic log and
summarized in the test overlay.

The overlay additionally reports `Scene signals: affected/frames; top; +N
types` for roughly five-second windows of successfully submitted scene
frames. Each code in `top` is a fixed, privacy-safe category and its count is
the number of frames in that window where it was observed, not the number of
calls or missing pixels. At most three categories are shown, ranked by frame
count; `+N types` counts additional categories. Some signals describe an
approximation (for example `font` or `bitmap_aa`), and `clip_path` may be
followed by a usable rectangular clip. A zero count does not establish that
the screen is correct. If no frames are submitted, the last overlay line
remains historical rather than describing the current screen.

When all scene callbacks are available, the screen target is a scene-only
bitmap descriptor with no CPU pixel allocation; its full ordered display list
is submitted to the shared scene. If callback setup or scene-target creation
fails, the framework retains its full-size bitmap fallback. The logical
screen-bitmap/Canvas objects still exist, offscreen bitmaps and caches still
use pixel backing, and application pixel-read/screenshot paths are not
generally migrated. This conditional screen path therefore does not establish
that every full-screen backing path or per-view texture has been removed, and
the complete architecture target remains unfinished.

Landscape and portrait use aspect-fit scene scaling and the same mapping for
input. Bandcamp 1.0.8 was launched on an Aurora device but failed before
Android startup because the scene did not publish its GLES context. Store
1.0.0 could not be launched because its desktop ApplicationName still named
Bandcamp. The later visible device screens do not establish complete drawing,
input functionality, or broad Compose native-control coverage; the Bandcamp
performance comparison above does not establish Store performance. The Store APK copied for analysis had SHA-256
`8de3fee45516ceff15564606adc63e1032c9460c49521aa0c2fee9065d0424a1`,
package `com.aurora.store`, version `4.8.5` (versionCode `77`). It was
inspected statically only; the Store Compose/Coil UI is not converted or
validated by this View-oriented prototype.

The installed diagnostic packages remain separate from the main ACL.
