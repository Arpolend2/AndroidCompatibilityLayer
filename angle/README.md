# Megler's changes to ANGLE

Megler's package uses gecko-w10m's ANGLE (`libEGL.dll`, `libGLESv2.dll`, built by
gecko-w10m as part of Firefox) with the changes here. Each is a patch against
ANGLE's tree as gecko-w10m has it (`engine/firefox/third_party/angle`), paths
relative to that tree. `tools/build-angle.py` applies them to copies of the
files they change, compiles again the objects of `libGLESv2.dll` that have
those files in them, with gecko-w10m's compiler and flags, and links
`libGLESv2.dll` into `build/angle/dist`; gecko-w10m's sources and its object
directory are left as they are. `tools/build-appx.sh` takes that ANGLE where it
is there. A patched header is found before the tree's by every object compiled,
and every object of gecko-w10m's whose dependencies name it (its
`.deps/<object>.pp`) is compiled again. A patch is a plain unified diff of
paths relative to ANGLE's tree (`--- a/src/...`, `+++ b/src/...`), without
git's `diff --git` and `index` lines: with them `git apply` takes the paths as
the repository's the copies are in, and skips every file.

- `0002-buffer11-constant-buffer-ranges-reused.patch` -- `Buffer11.cpp`. Where
  the driver has no constant buffer offsets (Direct3D 11.1's
  `ConstantBufferOffsetting`), ANGLE makes a Direct3D buffer of its own for each
  range of a uniform buffer an app binds (`glBindBufferRange`), keeps them by
  offset, and deletes the least recently used once they come to twice the
  buffer's size. An app that binds the next range of one large uniform buffer for
  each draw had a buffer made, and one deleted, for nearly every draw: in a race
  of Asphalt 9's, two thirds of its render thread was under
  `ResourceManager11::allocate<ID3D11Buffer>` and the driver's calls into the
  kernel, at one or two frames a second with the graphics processor idle. Once
  the ranges' buffers come to that size, the least recently used one, when large
  enough, is taken for the new offset instead, and written again (with
  `WRITE_DISCARD`, so the draws already made with it keep what they read); one
  used by the last 64 ranges asked for is never taken.

- `0003-platform-helpers-app-container.patch` -- `platform_helpers.cpp`, for the
  ANGLE of desktop Windows (`tools/build-angle.py --arch`, which defines
  `ANGLE_MEGLER_APP_CONTAINER`; the phone's build does not, and its code stays as
  it was). gecko-w10m's build compiles ANGLE's common code as the desktop's, not
  as UWP's, so its Windows version check called `VerifyVersionInfoW`, which
  WindowsApp.lib takes from `api-ms-win-core-kernel32-legacy-l1-1-1.dll`: the one
  import of the DLLs that neither Megler.exe has nor Direct3D, and that an Xbox
  may not have for an app. The check gives UWP's answer instead (Windows 10 or
  later, which every Megler of desktop Windows runs on). Since 0.1.0.680 the
  desktop DLLs are linked as Megler.exe is, with WindowsApp.lib, and import
  api-sets, `d3d11.dll`, `dxgi.dll` and `d3dcompiler_47.dll` alone: an Xbox has no
  `kernel32.dll` for an app, and ANGLE linked with `kernel32.lib` loaded for no app
  there (0.1.0.679, "ANGLE did not load").

- `0004-gles1-feature-level-9.patch` -- `GLES1Renderer.cpp`, OpenGL ES 1 on a
  display of OpenGL ES 2 at most: Direct3D 11 at feature level 9_3, a Lumia
  650's Adreno 304 and most Lumias'. ANGLE draws version 1 itself, with an uber
  shader of ESSL 3.00 specialised by constants (uint loops and switches, flat
  varyings, array constructors, `gl_VertexID`), which such a display does not
  compile (at 9_3 the translator also holds it to ESSL 1.00's limits on
  indexing: "'vertexId' : Index expression can only contain const or loop
  symbols"). The first draw of version 1 was refused there, and the second ended
  the app: `initializeRendererProgram` had kept the failed state's entry with no
  program and asked it for its id (gl::Program::id on null -- Transit's Google
  Maps on a Lumia 650, 0.1.0.683; this PC's own ANGLE at 9_3 without the patch
  does the same at the second draw). Where the display makes OpenGL ES 2 at most
  (`Display::getMaxSupportedESVersion`), the shaders are ESSL 1.00 written for
  the state they draw in: every choice the uber shader makes from its constants
  -- lights, texture units and their environments and combiners, fog, alpha
  test, clip planes, point size, `glDrawTexOES` -- made in C++, the arithmetic
  the uber shader's line for line, so the pictures are the same at either level
  (`core/tests/mg_angle_windows.c`, on this PC's build of it: thirty scenes,
  every picture the same at 9_3 as at 12_1, pixel for pixel). ESSL 1.00 has no
  flat varyings (a flat shade model is drawn smooth) and 9_3 no framebuffer
  fetch (no logic op, as before), and no `gl_VertexID`: `glDrawTexOES` reads its
  rectangle's corners from the point size's attribute, a client array for that
  draw, the app's own given back after it. And on every display a state whose
  shaders do not compile or link is kept with no program: its draws are refused
  with `GL_INVALID_OPERATION` and its shaders and program let go of, never asked
  for an id; the shader manager is made once (it was made again, and leaked,
  after each failure). Megler's core finds out by drawing once whether the
  package's ANGLE has this (`ndk/mg_egl.c`, `es1_drawn_here`), and where it does
  not, makes version-1 contexts of version 2 there, as 0.1.0.684 did. The
  phone's package has it only where `tools/build-angle.py` has made Megler's own
  ANGLE (`build/angle/dist`); `tools/build-appx.sh` says which patches the ANGLE
  it stages has (`megler-patches.txt`, which `tools/build-angle.py` writes
  beside the DLLs).

- `0005-share-handles-feature-level-9.patch` -- `Renderer11.cpp`,
  `SwapChain11.cpp`. At Direct3D feature level 9_3 ANGLE gave a surface's
  texture no shared handle (`Renderer11::getShareHandleSupport`: such a device
  "doesn't support share handles on RGBA8 textures/swapchains"), so no frame of
  OpenGL ES could be a picture the shell keeps there: on a Lumia 650 every
  WebView was drawn in software (docs/JAVA.md, "At Direct3D feature level 9_3
  too"). Direct3D shares textures at 9_3 in one format: on this PC a device of
  9_3 makes a `B8G8R8A8_UNORM` texture shared, plainly and with a keyed mutex,
  and a second device of 9_3 or 11_1 opens it by its handle and reads what the
  first drew; `R8G8B8A8_UNORM` and the typeless formats it refuses
  (`E_INVALIDARG`) -- the runtime's rule for the level, which the win suite holds
  it to (`core/tests/mg_gfx_windows.cpp`, `check_texture_9_3`). So at 9_3 ANGLE
  has share handles, and a pbuffer's texture is made shared where it is
  `B8G8R8A8_UNORM` of one sample (the first configuration of 8888 EGL gives); a
  pbuffer of any other format is made unshared there, its handle null, as every
  one was, rather than not made at all. `core/tests/mg_angle_windows.c`
  (`gl1_shared`) draws into such a pbuffer at 9_3 and reads it back through its
  handle.

- `0006-no-dual-source-blending-below-10.patch` -- `renderer11_utils.cpp`.
  `GL_EXT_blend_func_extended` and a dual-source draw buffer are offered from
  feature level 10_0 on only, where Direct3D blends with a second source: on
  this PC a blend state of `ONE, INV_SRC1_COLOR` is made on a device of 11_1 and
  refused on one of 9_3 (`E_INVALIDARG`), and ANGLE's draws with it then do
  nothing. venetium-w10m (the owner's Chromium for these phones) found Skia
  blending its LCD text so at 9_3 on a Lumia 650, nothing with such text drawn.

- `0007-egl-image-level-zero.patch` -- `TextureStorage11.cpp`. At feature level
  9_3 (`zeroMaxLodWorkaround`) ANGLE asks a texture for its level-zero copy
  before it samples it, and an EGL image's storage answered that it could not
  be reached (`UNREACHABLE`): every draw sampling an image of a texture was
  refused, `GL_INVALID_OPERATION`. An image is one level already, the one asked
  for, and now answers so. The WebView's Chromium draws parts of a page from
  such images: on this PC at 9_3 without the patch its draws of them were
  refused (ANGLE's "Error 0x502 ...
  TextureStorage11_EGLImage::useLevelZeroWorkaroundTexture"), and the WebView
  test app's page drawn through a `RenderNode` lost its yellow bar; with it the
  page is whole. venetium-w10m met it with video frames. Not yet right at 9_3:
  an image of a 16x16 texture whose picture was copied into it
  (`glCopyTexImage2D`) is sampled empty there by OpenGL ES 1, where at this
  PC's own level it is drawn -- left for a change of its own (ANGLE keeps such
  a texture at 9_3 as two Direct3D textures, all its levels and level zero
  alone, and the image's is likely the one without the picture).

(An earlier `0001-buffer11-dynamic-writes.patch` took a static buffer written
after its draws as dynamic. It was made for a loading screen that ran at seven
frames a second, which turned out to be the shell composing the window from
frames read back, not ANGLE's buffers; with it and without it a race ran the
same, and it is gone.)

- `0008-cube-map-storage-of-its-levels.patch` -- `TextureD3D.cpp`. A cube map
  whose faces have level zero alone -- `glTexImage2D` or `glCompressedTexImage2D`
  of level 0 for each face, as Unity makes a reflection cube, its
  `GL_TEXTURE_MAX_LEVEL` 0 -- was given storage of a whole mipmap chain, of
  which one level is defined, and sampled through a view of that first level.
  On the HP Elite x3 the Adreno 530's Direct3D 11 driver hung on the first draw
  that read such a cube: `DXGI_ERROR_DEVICE_HUNG` some 2.5 s after it, every
  context lost, and Unity, its programs failing to link from then on, drew only
  what it had linked before (Subway Surfers' reflective trains, 0.1.0.888-891).
  The cube's format did not matter (BC1 by ANGLE's lossy ETC2 decode, RGBA8
  decoded from ETC2), and `zeroMaxLodWorkaround`, which samples such a texture
  from a copy of its level zero alone, avoided the hang -- but at 11_1 that
  workaround broke other textures (the menu's text gone, a character drawn with
  another texture). Now such a cube's storage is of its one level, as an app's
  own one-level `glTexStorage2D` cube is; a level defined later, or made by
  `glGenerateMipmap`, discards it for a whole chain, as a level beyond the
  storage always did (`redefineImage`). Cube maps only: 2D textures of one
  level drew as ever. `core/tests/mg_angle_windows.c` (`gl3_cube_levels`)
  reads each face of such a cube, then a level given after it was drawn and a
  level of a chain generated after it, on this PC's ANGLE.

- `0009-d3d-shader-cache.patch` -- `Shader.cpp`, `ShaderD3D.cpp`. ANGLE's front
  end can keep each shader it translates in the blob cache with its linked
  programs and load it from there when the same shader is compiled again
  (`cacheCompiledShader`, which `ndk/mg_egl.c` asks for on the app's display:
  every context of an app translated every shader again first, and Spotify's
  Rive renderer makes a context, and compiles its shaders, for each animated
  Wrapped card). Upstream turns it on for Vulkan alone: over Direct3D the
  front end kept only its own part of a shader, and `ShaderD3D::load` was
  `UNREACHABLE()`, which a release build skips -- a shader found in the cache
  had no Direct3D state, and the first program linked with it read through a
  null pointer (`CompiledShaderStateD3D::generateWorkarounds`, address 0x14 in
  `libGLESv2.dll`, the win suite's `--angle-windows` at its second context).
  Now `Shader::serialize` writes the Direct3D part after the front end's
  (`rx::SerializeShaderD3D`: which built-ins the HLSL uses, the registers of
  its uniforms, uniform blocks and images, what the translator tells only while
  it holds the compiled shader), under an identifier of its own ("MGD1", where
  upstream's is 0x12345678), and `ShaderD3D::load` reads it back, with its own
  magic, version and end mark; a part missing, short or of another layout is
  refused -- `Shader::loadBinaryImpl` then gives up the load, and the shader is
  translated from its source and kept anew. And the backend's options are
  added before the shader's key is made (`ShaderD3D::compile` before
  `Shader::setShaderKey`), so the key covers every option a shader is
  translated with -- Direct3D's workarounds (`angle-enable-<feature>`), the
  feature level's loop indexing -- and a shader translated with others is not
  loaded. `core/tests/mg_angle_windows.c` (`gl3_shader_cache`, the
  `shader-cache` modes of the win suite) compiles shaders with uniforms in
  several registers and two uniform blocks in one context, loads them in the
  next and at a start after, and with every entry of the cache damaged, and
  checks the pictures. `ndk/mg_egl.c` leaves out the shaders of an ANGLE
  without this patch (`blob_unloadable`: their identifier), and empties the
  app's cache when another `libGLESv2.dll` filled it (`blob_stamp_check`), as a
  patch that changes a translation would otherwise find the old ones there.

- `0010-vertex-buffers-alone-keep-the-input-layout.patch` -- `VertexArray11.cpp`,
  `VertexArray11.h`, `StateManager11.cpp`, `StateManager11.h`. Minecraft draws
  its world as some three thousand meshes a frame, each from buffers of its
  own in the same vertex formats: four `glVertexAttribPointer` calls naming the
  next mesh's buffers, its index buffer bound, a `glUniform4fv`, a
  `glDrawElements` (the flag `gl-census`). ANGLE took each draw's new buffers as
  any change of the attributes: it sorted them, looked the input layout up
  again (a hash of them), synced the program (the cached input layout's
  signature computed again, the shaders' executables looked up), synced the
  current values and set all sixteen vertex buffer slots -- a fifth of the
  game's GL thread on this PC. The input layout and the shaders depend on the
  attributes' formats, divisors, enabled state and storage, and on the program:
  a change of an attribute's buffer alone (`DIRTY_ATTRIB_POINTER_BUFFER`; of a
  binding's buffer, stride or offset), its storage type the same, now applies
  the vertex buffers that differ and keeps the rest (`StateManager11::
  invalidateVertexBuffersOnly`); any other change invalidates as before.
  Minecraft 1.14.60 in a world on this PC's x64 (the desktop tests' Java runner
  with ANGLE itself, unpaced, the same saved world each run): 103 frames a
  second before, 128 with it (9.7 and 7.8 ms a frame). `core/tests/
  mg_angle_windows.c` (`gl3_mesh_buffers`) draws eight meshes so -- a scissored
  clear (ANGLE's own draw), a mesh of float positions and one whose colour is
  the attribute's current value among them -- twice, and checks each one's
  colour. The flag `angle-no-buffers-alone` (`ndk/mg_egl.c`, the environment
  variable `MEGLER_ANGLE_NO_BUFFERS_ALONE` set before ANGLE loads) takes every
  change as before: to compare, or should an app draw wrong with it.

- `0011-uniforms-mapped-flag.patch` -- `ShaderExecutable11.cpp`,
  `StateManager11.cpp`. A shader's default uniform block is written whole at
  each draw after a uniform changed -- for each of Minecraft's meshes -- with
  `UpdateSubresource` of a default buffer. With the flag `angle-uniforms-mapped`
  (`MEGLER_ANGLE_UNIFORMS_MAPPED`) it is a dynamic buffer written with
  `Map(WRITE_DISCARD)`, Direct3D 11's way for constants that change every draw.
  On this PC's NVIDIA driver that made 3% fewer frames (124 against 128), so it
  is not the default; the phones' Qualcomm drivers are to be compared with it.
  The win suite runs `--angle-windows` with it too.

- `0012-context-mutex-srw-lock.patch` -- `ContextMutex.h`. Every call of
  OpenGL ES takes the context's lock and lets go of it (the share context
  lock, `ANGLE_ENABLE_SHARE_CONTEXT_LOCK`): a `std::mutex`, which the static C
  runtime's `_Mtx_lock` and `_Mtx_unlock` keep over a slim reader/writer lock a
  few calls deep, the owner's thread id and a count with it -- 4.6% of
  Minecraft's GL thread on this PC at 25 000 calls a frame. On Windows it is
  the slim reader/writer lock itself now, taken and let go of where the
  context's lock is (neither was recursive). Minecraft on x64: 129.6 frames a second, from 127.6. A header:
  every object that includes it is compiled again (`tools/build-angle.py`).

- `0013-default-uniforms-constant-buffer-ring.patch` -- `StateManager11.cpp`,
  `StateManager11.h`, `ShaderExecutable11.cpp`, `ShaderExecutable11.h`,
  `Renderer11.cpp`, `Renderer11.h`. On the Lumia 950 XL Qualcomm's Direct3D 11
  driver took each `UpdateSubresource` of a program's default uniform block --
  one a draw in Minecraft's world, a `glUniform4fv` for each chunk -- as a new
  copy of the buffer, locked and unlocked in the kernel (some 500 pairs a
  frame, 11.6 us each: some 10 ms of every frame); 0011's
  `Map(WRITE_DISCARD)` of dynamic buffers took the locks away (12 frames a
  second to 15) but the driver took fresh memory for many of its writes.
  Now, on a Qualcomm driver that binds constant buffers at an offset and maps
  a dynamic constant buffer with `WRITE_NO_OVERWRITE`
  (`D3D11_FEATURE_D3D11_OPTIONS`' `ConstantBufferOffsetting` and
  `MapNoOverwriteOnDynamicConstantBuffer`, the second a new member of
  `Renderer11DeviceCaps`; feature level 10_0 or above), the vertex and pixel
  shaders' default uniforms are written one after the
  other into one dynamic buffer of 4 MB used as a ring: each write at the next
  256 bytes, mapped with `WRITE_NO_OVERWRITE` (the draws already made read
  what is before it), `WRITE_DISCARD` only when the ring is full, which gives
  it new memory and begins it again; both stages' blocks in one map where both
  changed. Each block is bound at its place with `VSSetConstantBuffers1` /
  `PSSetConstantBuffers1` (16 constants or a multiple of them), and the slot's
  buffer, offset and size are kept, so a draw whose place differs binds again.
  A program whose uniforms did not change keeps its place while the ring's
  contents are the same: each `UniformStorage11` keeps the epoch of the ring's
  contents it was written in (a new one, unique in the process, at each
  discard) and its first constant. Binding is on the immediate context, where
  a new offset of the buffer bound is taken as it is (Microsoft's note of
  offsets kept on a re-bind of the same buffer is of the command lists the
  runtime emulates on a deferred context). The driver's own constants
  (`ShaderConstants11`) were already a dynamic buffer written only when they
  change, and stay so. The ring is for Qualcomm's drivers (the phones, and
  Windows on ARM's PCs): on this PC's NVIDIA driver it cost more than it saved
  -- the `Unmap` at each draw, the runtime's lock let go of in it --, the
  uniforms 9.7% of Minecraft's GL thread where `UpdateSubresource` took 3.8%,
  some 2.5% fewer frames; on another vendor's driver it is used where the flag
  `angle-uniform-ring` (`MEGLER_ANGLE_UNIFORM_RING`) asks for it. A program
  whose blocks do not fit (more than 4096 constants) keeps a buffer of its
  own, as does every program where the ring is not used: the flag
  `angle-no-uniform-ring` (`MEGLER_ANGLE_NO_UNIFORM_RING`), the phones of
  feature level 9_3, a device without the two capabilities, another vendor's
  driver.
  Such buffers are now dynamic ones written with `Map(WRITE_DISCARD)` on a
  Qualcomm driver of feature level 10_0 or above (as 0011's flag made them,
  which on the 950 XL was the faster), default ones written with
  `UpdateSubresource` elsewhere; the flag `angle-uniforms-mapped` still makes
  them dynamic anywhere. ANGLE says the way it took, with the two capabilities,
  the feature level and the vendor, in the environment variable
  `MEGLER_ANGLE_UNIFORMS_WAY` at its first draw, and `ndk/mg_egl.c` puts it in
  the log at a swap (`egl: ANGLE's uniforms: a buffer for each program,
  UpdateSubresource (the ring is for Qualcomm's drivers);
  ConstantBufferOffsetting 1, MapNoOverwriteOnDynamicConstantBuffer 1, feature
  level 12_1, vendor 0x10de` on this PC; `a ring of 4096 KB,
  WRITE_NO_OVERWRITE; ...` where it is used). `MEGLER_ANGLE_UNIFORM_RING_KB`
  sets the ring's size, for the tests. `core/tests/mg_angle_windows.c` (`gl3_uniform_ring`) draws columns of
  three programs whose pixel shaders' colours are set once, with nine
  thousand draws of uniforms between (more than the ring holds), and checks
  each column; the win suite runs `--angle-windows` with the ring asked for,
  of 4 MB and of 1 KB (a new ring every draw or two), and without the ring
  too.
