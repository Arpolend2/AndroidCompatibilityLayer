# Mesa (freedreno over D3DKMT) for Windows 10 Mobile, ARM32

Mesa's freedreno on Windows 10 Mobile is the work of LV: the
D3DKMT core and the patches in `src/` are theirs; Megler builds them, with its own patches `megler-0025` to
`megler-0028` and `megler-0030` to `megler-0032` on top -- for ARM32 here, and the same for ARM64 in `../mesa-arm64`
(Windows 10 Mobile's arm64 builds: the Lumia 950 and 950 XL).

OpenGL ES and EGL for the phone's Adreno GPU, beside ANGLE. **Tested only on the Snapdragon 820 (the HP Elite x3's
Adreno 530) so far; other processors will follow** -- Settings says so where Mesa is chosen. Windows 10 Mobile's
package (`tools/build-appx.sh arm`, not `--rt`) carries both, and each app chooses at its start (Settings, **Graphics**;
`docs/ARCHITECTURE.md`, "Mesa's freedreno, chosen per app"). `MEGLER_MESA` names another folder of these DLLs;
`MEGLER_GLES=mesa` makes Mesa the choice where none is set, `MEGLER_GLES=angle` leaves Mesa out.

| File | In the package as | What |
|---|---|---|
| `libEGL.dll` | `libEGL_mesa.dll` | EGL 1.5; extensions include `EGL_ANGLE_surface_d3d_texture_2d_share_handle`, `EGL_ANGLE_d3d_share_handle_client_buffer`, `EGL_ANGLE_query_surface_pointer`, `EGL_KHR_fence_sync` |
| `libGLESv2.dll` | `libGLESv2_mesa.dll` | OpenGL ES 2/3 entry points |
| `libgallium_wgl.dll` | `libgallium_wgl.dll` | the driver: Mesa's gallium freedreno, its kernel interface over D3DKMT |

The first two are renamed in the package because ANGLE's `libEGL.dll` and `libGLESv2.dll` are at its root too: Windows takes
a DLL asked for by name for any module of that name already loaded, and ANGLE's `libEGL.dll` imports `libGLESv2.dll` by
name. Both of Mesa's import `libgallium_wgl.dll` alone (besides `KERNEL32.dll` and API sets), which Windows finds beside
them; nothing in them looks for their own names. An app's own package carries the three only while the app goes by Mesa
(`app/Megler/shell/Graphics.h`).

## Their source, and building them

Built here, from the source beside them in `src/`, by `tools\build-mesa-arm32.cmd` (`... install` puts them in this
folder; its head lists the tools and the variables that name them). `src/` is the OpenGLES-For-Windows-Phone project of
LV, who sent the first build of these DLLs (pull request #34), as its author published it
(`OpenGLES_Snap820-WP.zip`, 2026-11-21; its patches 0025 to 0035 and the core's changes with them in `mesa.zip`,
2026-11-25; 0036 to 0063 and the core of 2026-11-29 in `mesa (2).zip`), in its own layout, with Megler's changes
(`megler-0025` to `megler-0028` and `megler-0030` to `megler-0032`, below):

- `src/src/fdkmt`: the D3DKMT core, through which Mesa's freedreno does everything it would ask a Linux kernel driver
  for. It finds the first hardware adapter, takes the SoC from the name of its user-mode driver (`qcdx11um8996.dll`:
  8996, an Adreno 530; `gpu_table.c`), and makes a device, a virtual 3D context, a paging queue and a monitored fence;
  buffers are allocations in the Qualcomm kernel driver's private-data format (`kmd_qcom.c`), made resident, mapped for
  the GPU and locked for the CPU; command buffers are submitted by their GPU address and waited for on the fence. It
  calls the D3DKMT functions of `gdi32.dll`, which it loads. Its `probe/` and `tools/mkalloc.py` are for bringing it to
  another GPU, not part of the DLLs.
- `src/tools/mesa-build`: 63 patches to Mesa 26.2.7 -- freedreno's `d3dkmt` backend over that core, a winsys and a
  WGL/EGL front end for a CoreWindow without GDI (`STW_COREWINDOW`), pbuffers drawn into Direct3D 11 shared textures
  with ANGLE's share-handle EGL extensions (what Megler draws through), fixes for the a5xx (guardband, stream-out,
  depth/stencil tiled in sysmem rendering, sysmem rendering by default), for `util_queue` and for EGL's display, and a
  backtrace on a crash -- with the meson cross file and the project's own build script. Patches 0025 to 0035 (LV's of
  2026-11-25) made Asphalt 9 fit a 32-bit process and the kernel driver's allocations: memory counted on a
  `fdkmt mem:` line (0025, 0026, 0028); NIR released once compiled and GLSL shader objects' NIR kept serialized between
  links (0027, 0029; `IR3_RELEASE_NIR=0`, `MESA_GLSL_RELEASE_NIR=0`); a BO that cannot be had is out of memory, not a
  crash (0030); small BOs, rings and shader binaries suballocated from 4 MiB heap blocks, with a5xx's fences checked by
  the kernel's monitored fence, and texture and shader blocks mapped only while used (0031, 0032, 0034;
  `FD_D3DKMT_HEAP=0`, `FD_D3DKMT_IMAGE_HEAP=0`, `FD_D3DKMT_MAP_IDLE_MB`, `FD_D3DKMT_UNMAP_TEX=0`); no binning-pass work
  while rendering is in sysmem (0033); glthread for WGL and EGL and a5xx's program state from a cache (0035;
  `mesa_glthread=false`, `FD_D3DKMT_PROG_CACHE=0`). The core has what they ask of it: the memory statistics,
  `fd_kmt_bo_unmap`, `fd_kmt_fence_signaled`, and its allocation as LV made it -- a failure logged with its stage and
  the kernel's video memory budget, the cached buffers given back and asked once more, a cached or reused buffer kept
  without a CPU view. Patches 0036 to 0063 (LV's of 2026-11-26 to 29) brought Asphalt 9 to 30-50 frames a second on
  their phone: GMEM rendering by default, always with hardware binning on Windows, the tiles kept out of the CCU caches
  and a pass that cannot be binned sent to sysmem (0036, 0038, 0057; `FD_D3DKMT_GMEM=0`, or the file `fd_sysmem.on` in
  the app's `%TEMP%`, 0062, has sysmem); a5xx's autotune, GMEM or sysmem for each render target by its samples passed,
  for blend and logicop passes, with a prediction for cleared ones (0045, 0046, 0051, 0055, 0056, 0058; `FD5_AUTOTUNE=0`,
  `fd5_clear_predict_off.on`); `u_threaded_context` for a5xx, constant buffer 0 uploaded by the frontend (0050, 0052,
  0059, 0060; `FD5_TC=0`, `fd_tc_off.on`); no wait for the GPU on a context switch or in `eglClientWaitSyncKHR` (0040);
  a shader cache on Windows, a file a key under `MESA_SHADER_CACHE_DIR`, keyed by a hash of the compiler's sources made
  at build time (0037, 0047); a heap of Mesa's own for its malloc, with its own `_msize`, `_expand` and `_recalloc`, and
  malloc counting off (0039, 0041, 0042, 0049; `FD_MESA_HEAP=0`); NIR let go of for variants from the disk cache, batch
  counters and shader timings in the memory line (0043, 0044, 0048); no batch leaked through a replaced fence, no early
  ufence trusted (0053, 0054); wide targets in sysmem, tried and reverted (0061, 0063). Their core of 2026-11-29 destroys
  allocations on a thread of its own, evicts cached ones idle for 3 s (`FDKMT_CACHE_AGE_MS`), makes four spare 4 MB
  blocks ahead (`FDKMT_SPARE_BLOCKS`, `FDKMT_SPARE_MB`), has the GPU wait for residency before the next submit rather
  than the CPU at once (`FDKMT_ASYNC_RESIDENT=0`), times the GPU's busy share, and with `FDKMT_DUMP_HANG=1` dumps the
  command buffers of a fence waited for over 900 ms.
- `src/tools/mesa-build/megler-*.patch`, Megler's own on top of them, and changes of Megler's to the core's `fd_kmt.c`:
  `megler-0025` and the core: the crash handlers and the driver's log files -- the core's `fdkmt.log` and its memory
  line among them -- only when asked for ("When they run", below). `megler-0026`: a buffer the backend cannot allocate
  is asked for once more with Mesa's buffer caches emptied (what else it did at 24 patches -- the failure the caller's
  to handle, `GL_OUT_OF_MEMORY`, not a crash -- the project's 0030 does now). The core: what of the kernel's fails is
  said on stderr always, with its status, a failed allocation with the video memory budget.
  `megler-0027`: a texture opened from another device by its share handle -- a window surface's Direct3D 11 texture --
  is one the kernel gives the CPU no view of (`Lock2`: 0xc000000d), so it is never asked for one: Mesa reads and writes
  it through a staging copy at once (`glReadPixels` of a window surface asked the kernel at every read back, and failed).
  `megler-0028`: the Direct3D 11 texture Mesa makes for a shared pbuffer (a window surface's, which the shell composes)
  has its height rounded up to 32 rows, the pbuffer keeping its own: A5xx works on a linear surface in blocks and
  `fd5_layout` gives Mesa's own rows to spare for it, an imported allocation had none, and Asphalt 9's windows of 888x499
  and 1142x642 hung the GPU at their first frame (the device lost, every frame after flickering). The shell takes the
  frame from the texture's first rows.
  (`megler-0029`, Megler's port of Mesa's database kind of shader cache to Windows, gave way to LV's 0037 and 0047,
  which touch the same lines: Megler puts that cache in the app's data folder, `mesa-cache`, and as it evicts nothing,
  empties the folder at an app's start once it holds more than 256 MB (`core/src/ndk/mg_egl.c`,
  `mg_egl_mesa_cache_bound`); the flag `mesa-env-MESA_SHADER_CACHE_DISABLE=true` turns it off.)
  `megler-0030`: a4xx imports a linear allocation whose pitch is a multiple of 64 bytes, as LV's 0024 has a5xx do; it
  asked 128 (gmem_align_w, 32 pixels), and an Adreno 430 refused every shared texture of a width not a multiple of 32.
  `megler-0031` and the core: a lost device is a reset Mesa reports (`FD_GLOBAL_FAULTS`, the core's `fd_kmt_faults`), a
  refused submit's fence is written by the CPU so that what it used is free again, and the core refuses every submit of a
  lost device at once, having said so once (`fdkmt: device lost for good (...)`, whatever its one report before said,
  which Megler reads). Both below, "A lost device, and the Adreno 430"; both in these DLLs (not yet run on an
  Adreno 430).
  `megler-0032`: an a4xx renders every batch in sysmem unless `FD_D3DKMT_GMEM=1` asks for GMEM (the flag `mesa-gmem`).
  LV's 0036 made GMEM the default for every GPU for the a5xx, which LV's patches have bin in hardware in every GMEM pass
  on the Qualcomm KMD (0036, 0057: a GMEM pass without binning hung the GPU at random there); Mesa's a4xx bins only when
  a pass has more than two bins, so its small passes are GMEM without binning, and the only Adreno 430 that ran Mesa hung
  on its first submit (below, "A lost device, and the Adreno 430"). Set where the screen learns the GPU, before
  `ir3_screen_init`. Not tried on an Adreno 430 yet: the flag `mesa-probe` (`docs/ARCHITECTURE.md`) draws with the default
  and, on another start, with `mesa-gmem`.
  The core's allocation (`fd_kmt.c`, `kmt_bo_alloc_i`): a buffer that finds no room even after the cached ones are given
  back asks Megler for one of the reserves of addresses it keeps (the function `FDKMT_RESERVE_FN` names, its address in
  hexadecimal, which Megler sets before the DLLs load: `core/src/ndk/mg_egl.c`, `mg_egl_mesa_reserve_for`; docs/JAVA.md,
  "Addresses kept in reserve") and, where one was given back, asks the kernel once more ("fdkmt: alloc retry OK: ... in the
  addresses Megler kept in reserve", else "alloc FAIL reserve"): the Qualcomm KMD's buffers are ranges of the process's
  addresses, and Asphalt 9's 32 MB buffer found none in a 32-bit process with 250 MB free in pieces (0.1.0.840). Without
  the variable (LV's own runs) nothing changes. The DLLs here have it (libgallium_wgl.dll linked again with
  the core: its other objects are those of the build before).
  The core says each kind of failure 20 times, then every 1000th with its count. And the core submits each submit's
  command buffers as one: freedreno's growable primary ring comes in pieces, which the core gave the kernel one
  `D3DKMTSubmitCommand` each, and the kernel's scheduler ran the compositor's work between them, in the middle of a GMEM
  pass, which hung the GPU (`src/ISSUES.md`, 1); they are copied into one buffer of the core's and submitted together
  (`FDKMT_SPLIT_SUBMITS=1`: apart, as before). A refused submit says once what the kernel says of the device. And the
  GPU's busy share (LV's of 2026-11-29) is timed only with the statistics, where `MESA_LOG_DIR` is
  (`FDKMT_GPU_BUSY=1` always): its thread woke at every fence otherwise.
- Mesa is not here: its tag `mesa-26.2.7` (commit `b69adc2a`), cloned by the script. The project's patches applied as
  their author committed them make exactly its Mesa commit `f15763f75e8f73b50d98de59a7a63007b841e701` (tree `473c97e6`;
  the first 24 its commit of 2026-11-21, `e963b78b`; the first 35 its `87a4da5c` of 2026-11-25), and Megler's on it the
  tree `3222f198`, both of which the script checks; the DLLs name that last commit ("Mesa 26.2.7 (git-584dd4ff3e)":
  committed by the script at the patches' own times, the same on every build). Since the 63, as LV's own build does, Mesa
  is built with `NDEBUG` (`-Db_ndebug=true`: no assertions, no GLSL/NIR validation after each pass).

These were built with VS 2017 15.9's MSVC 14.16.27023 headers and C runtime, linked in (they import `KERNEL32.dll`,
API sets and `d3d11.dll` alone), SDK 10.0.16299 (and `d3dkmthk.h`, `d3dkmdt.h`, `d3dukmdt.h` of 10.0.19041), LLVM
23.1.3 (llvm-mingw 20261006's clang and lld, as `clang-cl` and `lld-link`), meson 1.12.1, ninja 1.13.2, Python 3.14 with
mako 1.4.3, PyYAML 6.0.3 and packaging 26.1, and win_flex_bison 2.5.25; ARM32 (Thumb-2) for Windows 10 Mobile 1709. LLVM
22.1.8 cannot build them, meson 1.12.0 cannot set the build up (the script says why). Built again (twice, in two work
folders, from nothing), they differ in the link time and the PDB's path and identity alone.

LV's own DLLs sent with the 63 (in their Megler tree, `megler-w10m-src.zip`): `libgallium_wgl.dll` of 2026-11-29 22:09,
which names the same Mesa commit as the project's 63 patches ("git-f15763f75e"), and `libEGL.dll` and `libGLESv2.dll` of
2026-11-26 23:51. Section sizes against these: `libgallium_wgl.dll`'s `.text` 2752 bytes larger, `.rdata` 704, `.pdata`
8 and `.reloc` 176 -- Megler's six patches and its changes to the core (one-command submits, the lost device, failures
on stderr, statistics only where asked), the rest of the same size; `libGLESv2.dll`'s sections all of the same size but
`.rdata`, 24 bytes larger (the PDB's path, longer here); `libEGL.dll`'s `.text` 32548 bytes smaller and `.rdata` 14688,
as LV's was built before their build took `NDEBUG` (2026-11-28; its `.text` is exactly that of Megler's build of the 35,
which had assertions). The functions were not compared.

At 24 patches: pull request #34's DLLs, the project's own build, export and import the same. Every function of its `libEGL.dll` and
`libGLESv2.dll` is the same byte for byte but for the addresses in it, and so is every one of `libgallium_wgl.dll`'s
29110 but two in `freedreno_gmem.c`: #34's carried a test the published source does not have (`gmem_stateobj_init` read
`FD_NBINS`, `<x>x<y>`, to raise the number of GMEM bins; GMEM rendering is off by default) and so an assertion's line
number 10 lines later in `fd_gmem_render_tiles`. It was linked while its tree's commit was still the 23rd patch's, which
its version string named (`git-bf917323ed`). The rest differs only in what names the build: the PDB's path, the link
time, and the separator before the name of a header in the paths assertion messages carry (`src/compiler/nir\nir.h` in
theirs, made by LLVM's own Windows build; `src/compiler/nir/nir.h` in these), which also changes which equal strings the
linker merges.

`megler-0025` changes no more than it says. Against the same build without it, functions paired by name through both
builds' PDBs: `libGLESv2.dll` is the same but for the link time; `libEGL.dll`'s functions are all the same, and one
message names `MESA_LOG_DIR` for `%TEMP%`; of `libgallium_wgl.dll`'s 29110, `wgl_screen_create`, `share_log`,
`fd_wgl_timing` and the core's functions that kept statistics differ, `wgl_create_framebuffer` reads its static
`use_freedreno` one byte further on (beside the new `crash_handlers`), and the rest only moved.

`megler-0026` (as it was at 24 patches) and the core's change with it, against the build with `megler-0025` alone: `libEGL.dll`'s and
`libGLESv2.dll`'s functions are all the same; of `libgallium_wgl.dll`'s, `bo_new`, the `fd_bo_new` that every file
including `freedreno_drmif.h` carries, `realloc_bo`, `fd_invalidate_resource`, `fd_resource_transfer_map`,
`fd_resource_create_with_modifiers` and the core's allocation, freeing, import and map differ, two functions of the
core's are new; 170 others pass another line number to an assertion's message (`fd_bo_get_iova`'s, inlined nearly
everywhere, one line further on in `freedreno_drmif.h`, and those of `freedreno_bo.c` and `freedreno_resource.c`); the
rest only moved.

## When they run

Unasked, they touch nothing of the process's but what drawing needs and write no file of their own: the project's
diagnosis, which it had always on, is something to ask for (`megler-0025`), by the process's environment before the
DLLs load -- their C runtime, linked into each, reads it as it starts:

- `MESA_CRASH_HANDLERS=1`: the first screen (EGL's first `eglInitialize` on it) installs, once a process, a vectored
  exception handler for the whole process and first in line, which writes a backtrace to its own stderr for every
  exception but a C++ throw, a debug print and a thread name, and passes it on (`wgl_screen_create`, patches 6 and 15);
  and its C runtime's handlers for an invalid parameter and SIGABRT, and assertions told on stderr. Megler's own
  exception handler then runs after it, for every guest fault, hardware breakpoint and thread stop Megler takes so.
- `MESA_LOG_DIR=<folder>`: the driver's own log files go there -- `fdkmt.log`, the core's counts and times of its
  allocations, submits and waits, a line every 2 seconds, and every 10 seconds (`FDKMT_MEMSTATS_S`) its `fdkmt mem:`
  line of the memory its buffers, the heap (walked, `FDKMT_HEAPWALK=0` not), Mesa's malloc and its shaders and programs
  hold, from a thread of the core's that runs only then; `fd_egl_share.log`, the shared pbuffers it could not make
  (told to `OutputDebugString` and stderr in any case); `fd_wgl.log`, the presents of the CoreWindow swap chain, which
  Megler does not use.

In Megler both are asked for by an app's flag `mesa-diag` (a file of that name in `LocalState\flags`, or in
`Pictures\Megler\diag\<package>\flags` over USB): the log files then go into the app's package's `LocalState`, beside
`megler.log`, and its log copies take them (Save All Logs, `Pictures\Megler\diag`); `docs/ARCHITECTURE.md`, "Mesa's
freedreno, chosen per app". GMEM (tiled) rendering is the default since the project's 0036 -- 0017 had left it off, as
it hung the GPU in some runs: the core's split submits, fixed (`src/ISSUES.md`, 1), and a GMEM pass without hardware
binning, which 0036 never makes on Windows. An app's flag `mesa-sysmem` sets `FD_D3DKMT_GMEM=0`: every batch in system
memory; `mesa-gmem` sets `FD_D3DKMT_GMEM=1`, the default now.

What they say of their errors on stderr -- Mesa's log (`MESA_LOG_LEVEL`: Megler asks for warnings and errors), the
D3DKMT core's failures with their NTSTATUS (said always since Megler's change to `fd_kmt.c`), EGL's warnings -- is in
Megler's log in any case, each line as `mesa: <line>`: Megler gives the DLLs a pipe as their stderr as they load.

Other environment variables (`src/BUILD.md`, `src/src/fdkmt/README.md`, the patches) switch on more: `FDKMT_DEBUG`,
`FDKMT_DUMP_HANG` and `FDKMT_DUMP_FAIL` (command buffers into `%TEMP%`; a hang's into `MESA_LOG_DIR` where it is set:
the flag `mesa-diag` asks for both, and its log copies take `fdkmt_hang_1.bin` and `fdkmt_hang_2.bin`),
`FDKMT_SPLIT_SUBMITS`, `FD_D3DKMT_GMEM`,
`FD_D3DKMT_CACHED`, `FD_MAX_BATCH_DRAWS`, those of patches 0025 to 0063 and the core (above; LV's switches also take
files of their names in the app's `%TEMP%`, `fd_tc_off.on` and the like), Mesa's own `FD_MESA_DEBUG`,
`IR3_SHADER_DEBUG`, `mesa_glthread`, ... (printing a shader as text
makes a temporary file in `%TEMP%`, Mesa's way on Windows, and removes it).

SHA-256 (with `megler-0032`, "Mesa 26.2.7 (git-584dd4ff3e)"; libgallium_wgl.dll built again, from nothing, with the core
that keeps the bring-up journal and runs the self-test on a GPU it was never verified on, below; libEGL.dll and
libGLESv2.dll those of the build before, their sources unchanged since):

```
bd4988eb2e0003c4bbeefc8c936c3e3e0e6d3522bb2bc89083e5ac0a126c7a82  libEGL.dll
8b5c99b9a143cbd2c266667150e0af93ce85b98963fddc7356fc0d49a80ac5b3  libGLESv2.dll
0e07f48f7840f4e860c536a5d28d82bd3a0d5c6b0ebbb10a4c303e31359fc7df  libgallium_wgl.dll
```

Licences: `LICENSES/`, whose `README.md` says which code in the DLLs is under which; the package carries it beside them,
as `mesa-licenses\` (`tools/build-appx.sh`, `stage_mesa`), and so does an app's own package while it carries Mesa. Mesa is MIT for nearly all of it
(Mesa's own word: `LICENSES/license.rst`, its `docs/license.rst`); Khronos' headers are Apache-2.0, C11 threads for
Win32 BSL-1.0, xxHash and SoftFloat BSD, and the texts are those of Mesa's `licenses/` folder or of the files themselves.
The patches' new files are MIT by their SPDX tags; the D3DKMT core (`src/src/fdkmt`) carries no licence notice.

How Megler uses it: `core/src/ndk/mg_egl.c` (`mesa_load`: Mesa taken where the app asks for it and its display
initializes, else ANGLE; the display, and Mesa's extension functions through its `eglGetProcAddress`),
`core/src/drivers/mg_java_gl.c` (window surfaces as shared textures in turn, with fences; on Mesa a view's at the view's
size, the part the app asked for shown), `core/src/ndk/mg_egl.c` again (a NativeActivity's window as three pbuffers in
turn, `mesa_ring`), `app/Megler/player/GfxHost.cpp` (the shell composes them, draws the ring's textures as they are and
puts a lone frame straight into the swap chain; Mesa's rows come top first, `megler_gles`).

## A lost device, and the Adreno 430

A user's Lumia 950 XL (RM-1118: Snapdragon 810, Adreno 430, a4xx; Windows 10 Mobile 15254, Megler 0.1.0.826) ran Royal
Revolt 2 on Mesa (the app's Graphics). The same game on ANGLE ran until the user left it. On Mesa, three things, of which
the first two are this port's on a GPU it was never tried on (`src/src/fdkmt/gpu_table.c`: 8994 `verified = false`; its
KMD ABI, `kmd_qcom.c`, was checked on `qcdxkm8996.sys` alone; `src/ISSUES.md`, 3):

1. **The GPU hung on the game's first frame.** Its first submit (138 dwords, at 20:53:50.90) never finished: the swap's
   `glFinish` waited 2604 ms, the kernel reset the device, and the next submit was refused with `0xc01e0200`; the core's
   report then: execution state 3 (hung), the page fault state empty, `fence done 18446744073709551615 of 1 submitted`.
   Why is not known: no dump of that command buffer was asked for. It is not the 2x2 textures below (the first of them
   came 0.9 s after the hung submit), nor `megler-0028` (the window's 960x540 surface, a 960x544 texture: a pitch of 3840,
   a multiple of 64 and 128 alike). Where LV may look: the 8994 KMD's private data for allocations and submits (taken
   as 8996's), what of a4xx's state the KMD does not keep between contexts (the a5xx's GMEM hang was that kind), the
   8994 row's GMEM base and size (`0x100000`, 1.5 MB: a5xx's base), a4xx's 32-bit GPU addresses against where the KMD
   maps buffers.
2. **No 2x2 shared texture on a4xx.** Google Play services in the app's process (MlBenchmarkInstaller, NnApiDriverManager)
   probe the GPU with a 2x2 pbuffer, which `fd_egl_share` makes a D3D11 shared texture of: `resource_from_handle 2x2
   b8g8r8a8_unorm pitch 64` was refused four times, the probes told `EGL_BAD_ALLOC`. LV's 0024 lets a5xx import a
   64-byte pitch; a4xx still asked for `gmem_align_w` (32) pixels, 128 bytes. `megler-0030` lets a4xx take 64 too (its
   pitch registers are in units of 16 and 32 bytes, its texture pitch in bytes).
3. **The lost device ate the process.** The game drew on at 55 frames a second into the lost device, every submit
   refused, and grew 100 MB every 10 s to 1.4 GB (`addresses by kind`: 15, then 39, 63 ... 240 allocations of 4 MiB, the
   BO heap's blocks) until it had no addresses left. A refused submit never runs, so the CP never wrote its fence into
   `pipe->control`, and every BO it used stayed busy for ever; Mesa's d3dkmt backend reported no faults, so the app was
   told nothing. Megler now finds the loss in what Mesa says on stderr, lets each thread's context go so that nothing
   more is submitted, tells the app as Android does and ends it 10 s later (`docs/ARCHITECTURE.md`, "A lost device
   ends the drawing"); `megler-0031` and the core make Mesa itself report it (`FD_GLOBAL_FAULTS`), let go of what a
   refused submit used, and stop asking the kernel. A device lost cannot be had again in the process: Mesa's WGL screen,
   and with it the core's one D3DKMT device, lives as long as the process (`stw_init_screen`), and every buffer is that
   device's. Recovering would take a new screen -- every context, texture and program made again -- which an app that
   handles `EGL_CONTEXT_LOST` would then do; not done.

What a 950 XL can tell more, Graphics = Mesa for the game: the flag `mesa-diag` (the core's `fdkmt.log`,
`fd_egl_share.log` and a hung GPU's command buffers, `fdkmt_hang_1.bin` -- the core's `IBDP` blocks of `dump_hang`, for
LV's PM4 tools -- in the log copies, Save All Logs) and, through the Device Portal, `mesa-env-FDKMT_DEBUG=1` (each
shared texture's KMD private data, `import privdata`, whose dword 4 gives the 8994 KMD's real pitch: `([4] - 0x40) /
height` on 8996). The test app `core/tests/app/gmem` on Mesa says whether any frame at all draws on the Adreno 430. LV's
own checks of a new GPU (`src/src/fdkmt/README.md`: kmtquery, kmtctx, kmtalloc, fdkmt_probe, fdtest, egltest) are
console programs: on a phone with a shell (interop unlocked).

## The Snapdragon 810 restarts the phone: the bring-up journal and the self-test

Megler 0.1.0.908 (ARM64) on the owner's Lumia 950 XL -- Windows 10 Mobile 15254 arm64 ("chimera") with the WOA
project's desktop driver for the 8994 (`qcdx11arm64um8994.dll`, kernel driver 1067) -- ran Minecraft 1.14.60 with
Graphics = Mesa, and the whole phone restarted at its first frames. Not the app: the end of `megler.log` (42427 bytes
after 02:40:15.667) and of `megler-boot.txt` came back as zeros, and so did the 13 entries Mesa's shader cache wrote at
02:40:19.4-19.5 -- written, given their length, never put on the disk, which is what a system that stops at once leaves
and a process that dies does not. So Mesa loaded, its display initialized and the app's first shaders compiled; the
phone went down within seconds of the first draws' submits. Microsoft's own ARM32 driver on the same GPU hung at Royal
Revolt 2's first submit and reset the device (above): the same first submits, on chimera's driver a stopped system.

Not the allocations: Microsoft's `qcdxkm8994.sys` (the 950 XL's 10586 image, RM-1116) checks the allocation private data
exactly as `kmd_qcom.c` writes it -- at least 0x130 bytes, `[0]` 0x130, `0x130 + ([0xE] - 1) * 0x4C` in all, the CRC of
polynomial 0x04C11DB7 seeded 1 over every dword with `[1]`, `[8..0xD]` and `[0x2E..0x31]` taken as 0 (its
`DxgkDdiCreateAllocation`, at 0x57BCC4 of that file); one Qualcomm driver carries the Adreno 3xx, 4xx and 5xx paths. What
of Mesa's a4xx command stream the 8994 drivers refuse could not be told without the phone. So the core now finds out on
the phone, in a way a restart cannot erase, and a GPU that fails is given ANGLE:

- **The journal** (`fd_kmt.c`, "the bring-up journal"). For a GPU the core was never verified on (`gpu_table.c`,
  `verified = false`: the 8994 and the 8992) each step is written to the file `FDKMT_STEPS_FILE` names, write-through
  and flushed before the next step: the adapters, the Direct3D 11 driver's name and the SoC read from it, WDDM's version,
  the segments, the GPU MMU's address bits, node 0, the device, context, paging queue and fence, the first 24
  allocations with their GPU addresses (and a shared texture's import with the kernel driver's private data), the
  self-test, and the first 10 submits -- each one said, and the first 6 dumped with their command buffers (IB1 and the
  IB2s it calls, `IBDP` blocks and the buffers alive, as `dump_hang` writes them) into `fdkmt-submit-<n>.bin` beside it,
  before the kernel has them -- then how far the GPU's fence came, a fence not reached with the device's state. It ends
  with `ok:` (the first 10 submits ran), `failed:` (the self-test, a submit refused, a lost device) or `closed:`.
  `FDKMT_STEPS=1` keeps it for any GPU, `=0` for none; the Snapdragon 820's verified row writes nothing.
- **The self-test** (`kmt_selftest`): the open's last step on an unverified GPU (`FDKMT_SELFTEST=1` any, `=0` none) is
  LV's `fdkmt_probe` -- 4 NOPs, then CP_MEM_WRITE of 0xC0FFEE01 into a buffer (type-3 packets and a 32-bit address on an
  a3xx or a4xx, type 7 on an a5xx), each submitted as Mesa's are and waited for 3 s. A GPU that does not run them makes
  the open fail, and with it EGL's display: Megler draws the app with ANGLE (`mesa: fdkmt: self-test ...` in its log).
- **Below 4 GB on an a3xx or a4xx.** Their command streams carry 32-bit GPU addresses (Mesa writes them so, the GPU has
  no more), so the core maps their buffers with `MapGpuVirtualAddress`'s `MaximumAddress` at 4 GB - 1, and refuses an
  address above it; an a5xx's are mapped where the kernel likes, as before.
- **Megler reads the journal at the app's next start** (`core/src/ndk/mg_egl.c`, `mesa_journal`): one that did not end
  well -- no `ok:` or `closed:`, or a `failed:` -- goes line by line into the log (`egl: the start before's journal:
  ...`), and the app draws with ANGLE (`egl: Mesa's freedreno was asked for, ANGLE instead: the start before on Mesa
  ended while its graphics processor was being brought up ...`) at every start until the flag `mesa-retry`, or another
  package of the app (an update), tries Mesa again; a journal that ended well is kept as `fdkmt-steps.prev.txt`. The log
  copies take `fdkmt-steps.txt`,
  `fdkmt-steps.prev.txt` and `fdkmt-submit-1.bin` to `-6.bin` (Save All Logs, `Pictures\Megler\diag`), and the probe's
  (`mesa-probe.txt`, `fdkmt-steps-probe.txt`). `tools/fdkmt-dump.py` prints those dumps as PM4 packets, an a4xx's type 0
  and type 3 with a4xx.xml's register names, and marks an IB2 called at an address no buffer holds.
- **The probe's files on the disk at once.** `mesa-probe` (`core/src/host/mg_kmt_probe.c`) appends each line to
  `mesa-probe.txt` and flushes it, and its step marker too; its Mesa step keeps the journal as `fdkmt-steps-probe.txt`.

What the next run on the 950 XL tells: the journal's last line is the step the phone stopped at. If the self-test's
`4 NOPs (type 2)` or `CP_MEM_WRITE (type 3)` is last, the core's way of submitting is what that driver does not take
(the submit's or the context's private data, `kmd_qcom.c`); if they pass and a submit of Mesa's is last, its
`fdkmt-submit-<n>.bin` holds the a4xx packets the GPU stopped on (`python tools/fdkmt-dump.py`).
