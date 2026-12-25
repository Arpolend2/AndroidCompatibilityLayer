# Mesa (freedreno over D3DKMT) for Windows 10 Mobile, ARM64

The same OpenGL ES and EGL as `../mesa-arm32` -- Mesa's freedreno over the D3DKMT core, LV's work, with LV's 63 patches
and Megler's on them (`../mesa-arm32/src`, and `../mesa-arm32/README.md` for what each is) -- built for ARM64, for the
ARM64 package (`tools/build-appx.sh arm64`), which is Megler on Windows 10 Mobile's arm64 builds (the Lumia 950 and
950 XL on 15254) and on ARM64 PCs. The shell offers Mesa on a phone alone (`app/Megler/shell/AppPackage.cpp`,
`mesaChoosable`): the D3DKMT core knows the phones' Snapdragons (`gpu_table.c`: 8996, 8994, 8992), not a PC's.

| File | In the package as | What |
|---|---|---|
| `libEGL.dll` | `libEGL_mesa.dll` | EGL 1.5 |
| `libGLESv2.dll` | `libGLESv2_mesa.dll` | OpenGL ES 2/3 entry points |
| `libgallium_wgl.dll` | `libgallium_wgl.dll` | the driver: Mesa's gallium freedreno, its kernel interface over D3DKMT |

Their licences are `../mesa-arm32/LICENSES` (the same source), which the package carries beside them as
`mesa-licenses\`.

## Building them

`tools\build-mesa-arm32.cmd arm64` (`... arm64 install` puts them here), from the same clone and the same patches as the
ARM32 build, checked by the same tree:

- clang-cl for `aarch64-pc-windows-msvc`, ARMv8.0 alone (`-march=armv8-a`: the Snapdragon 808 and 810 have no LSE atomics
  and no pointer authentication), with `../mesa-arm32/src/tools/mesa-build/arm64-clang-cl.ini`, Megler's cross file beside
  the project's ARM32 one;
- VS 2017's MSVC 14.16 ARM64 headers and C runtime, linked in (`/MT`), SDK 10.0.16299's ARM64 libraries
  (`vcvarsall x64_arm64`; VS 2017's Build Tools have no ARM64 libraries, its Enterprise has);
- the D3DKMT core in `<work>\build\fdkmt-arm64`, Mesa in `<work>\build\mesa-arm64`; the rest of the tools as for ARM32.

The core needed nothing for 64 bits: every structure it hands D3DKMT is the SDK's, and its private data (`kmd_qcom.c`,
0x130 bytes for an allocation, none for a submit) has no pointer in it -- whether the arm64 builds of Qualcomm's kernel
drivers take the same is what the flag `mesa-probe` finds out on the phone (`docs/ARCHITECTURE.md`, "Mesa's freedreno,
chosen per app"). Compiled with `-Wshorten-64-to-32 -Wpointer-to-int-cast` it says nothing of a pointer or a size cut
short; Mesa's d3dkmt backend passes a shared texture's handle as the 32-bit KMT handle it is, both ways.

What was checked of these DLLs on the PC (none of them has run on a phone yet):

- they import `KERNEL32.dll`, `api-ms-win-core-synch-l1-2-0.dll`, `api-ms-win-core-winrt-l1-1-0.dll`,
  `api-ms-win-core-winrt-string-l1-1-0.dll`, `d3d11.dll` and each other alone, and every function by name is in SDK
  10.0.15063's ARM64 libraries, which the ARM64 package's Megler.exe links against for Windows 10 Mobile 15254;
- `tools/arm64-unwind-1703.py` finds nothing to change in them -- no packed unwind entry with CR == 2, no `pac_sign_lr`,
  no `mrs` of `CurrentEL` (15254's unwinder and kernel refuse those; MSVC 14.44's C runtime has them, 14.16's has not) --
  and `tools/build-appx.sh arm64` runs it on them as on Megler.exe and ANGLE;
- no LSE atomic (`ldadd`, `cas`, `swp`...) and no pointer authentication in their code; their `mrs` read FPCR and FPSR,
  and three words of data after functions that a disassembler takes for `mrs`.

SHA-256 (the tree of `megler-0032`, "Mesa 26.2.7 (git-584dd4ff3e)", as `../mesa-arm32`'s; libgallium_wgl.dll built again,
from nothing, with the D3DKMT core that keeps the bring-up journal and runs the self-test on a GPU it was never verified
on -- the Lumia 950 XL's Adreno 430 under chimera's WOA driver, which restarted the phone at Minecraft's first frames on
the DLL before: `../mesa-arm32/README.md`, "The Snapdragon 810 restarts the phone"; libEGL.dll and libGLESv2.dll those of
the build before, their sources unchanged). Checked as above: the same imports as the DLL before, nothing for
`tools/arm64-unwind-1703.py` to change, no LSE atomic, no pointer authentication, no `CurrentEL`.

```
257315e4ebb3d8c023748662dadc6d43006283c8497045cde4a6cd3fe7856a53  libEGL.dll
63730f8f2389bf141a0e01bf02d7153414c86fa1ef0e0f6c1504605b62d5b678  libGLESv2.dll
0f913350b80934b5d50d14de3367bf233147ac47c1f5016d0a32b7933c0a37d1  libgallium_wgl.dll
```
