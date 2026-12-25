# libxaac (the decoder)

Ittiam's libxaac, the xHE-AAC (USAC), AAC-LD/ELD and AAC LC/HE-AAC decoder with its MPEG-D DRC decoder, as Android
ships it in `external/libxaac`. Licensed under the Apache License 2.0: [LICENSE](LICENSE), with its [NOTICE](NOTICE)
(Copyright (C) 2018 The Android Open Source Project; originally developed and contributed by Ittiam Systems).

- From: https://android.googlesource.com/platform/external/libxaac, tag `android-14.0.0_r75` (commit
  e2fa8514f5a14014f21f935f9227b28bcde34447; libxaac v0.1.10 by its METADATA).
- Taken: the decoder alone, its files unchanged but for Megler's changes below, the folders made one: `common/*.c, *.h`, `decoder/*.c, *.h`,
  `decoder/drc_src/*.c, *.h`, `decoder/generic/ixheaacd_qmf_dec_generic.c` and
  `decoder/x86/ixheaacd_function_selector_x86.c` (the plain C function table Android builds for x86 and x86_64; the
  generic folder's is out of date with the decoder), with LICENSE and NOTICE. Not taken: the encoder, the ARM and ARM64
  assembly and their function tables, the tests, the fuzzers, the docs.
- Built into Megler's core on every processor by `core/src/xaac/mg_xaac_lib_*.c`, one per C file here, and used by
  `core/src/xaac/mg_xaac.c` (see `core/src/xaac/mg_xaac.h`). The build scripts name this folder as an include path.

To take a newer tag: replace the files the same way, keep the list of C files in step with `core/src/xaac` (each
`mg_xaac_lib_<name>.c` holds two lines: `#include "mg_xaac_config.h"` and
`#include "../../third_party/libxaac/<name>.c"`), change the tag above, and make
Megler's changes again.

## Megler's changes

Each is marked `Megler:` where it is (`git grep -n Megler: core/third_party/libxaac`), and only the DRC decoder (impd_*)
has any:

- The persistent memory the DRC decoder carves at INIT_PROCESS for the stream (interpolation buffers, an EQ set, band
  and delay buffers: `impd_init_drc_decode_post_config`, `impd_init_parametric_drc_lim`) is carved only where it fits
  (`IMPD_MG_MEM_FITS` in impd_drc_common.h; impd_drc_init passes the memory's end with its cursor). One that does not
  fit fails INIT_PROCESS with IA_DRC_DEC_API_FATAL_MEM_ALLOC; libxaac wrote past the memory instead, whose
  PERSIST_MEM_SIZE is an estimate (three DRC sets of 16 gain elements each, an EQ set and their band buffers go past
  its share).
- Its channels: MAX_CHANNEL_COUNT (impd_drc_common.h) and EQ_CHANNEL_COUNT_MAX (impd_drc_eq.h) are
  MG_XAAC_DRC_CHANNELS where that is defined, 2 by `core/src/xaac/mg_xaac_config.h`, 8 as in libxaac elsewhere. Its
  memory is sized by them; DRC is applied to USAC alone, which libxaac decodes with 2 channels at most.
- The stream's part of the persistent memory as the app asks: IA_DRC_DEC_CONFIG_PARAM_MG_STREAM_MEM (bytes, set before
  IA_CMD_TYPE_INIT_API_POST_CONFIG_PARAMS; 0, as by default, libxaac's estimate PERSIST_STREAM_MEM_SIZE, the part of
  PERSIST_MEM_SIZE it names), and what INIT_PROCESS used of it: IA_DRC_DEC_CONFIG_PARAM_MG_STREAM_USED
  (impd_drc_config_params.h, impd_drc_api.c, impd_drc_init.c, two fields of ia_drc_config_struct). The estimate is
  6.8 MB on ARM for 2 channels; a stereo xHE-AAC stream with one DRC set uses 66 KB.
