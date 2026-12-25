/*
 * How libxaac's files are compiled here (mg_xaac.h): included first by each mg_xaac_lib_*.c, which compiles one of
 * them, and by nothing else.
 *
 * Plain C on every processor, as Android builds it for x86 and x86_64: the C function table of
 * ixheaacd_function_selector_x86.c (plain C despite its name; the generic folder's table is behind the decoder's
 * functions and does not compile) and ixheaacd_qmf_dec_generic.c. Its ARM and ARM64 assembly is GNU's, which MSVC's
 * assembler (the phone's core) does not take; ixheaacd_qmf_dec_generic.c leaves itself out where the compiler says it
 * has NEON (`#if !__ARM_NEON__`, for that assembly to stand in), so that is taken back here: each file of the library is
 * a translation unit of its own, and none of them uses NEON.
 */
#ifndef MG_XAAC_CONFIG_H
#define MG_XAAC_CONFIG_H

/*
 * The channels libxaac's MPEG-D DRC decoder is built for (its MAX_CHANNEL_COUNT and EQ_CHANNEL_COUNT_MAX, 8 in libxaac;
 * the README in its folder lists Megler's changes): 2. Its memory is sized by them -- 17.9 MB a decoder for 8 on ARM,
 * 11.1 MB for 2 -- and DRC is only ever applied to USAC (xHE-AAC), the one stream whose configuration carries it, which
 * libxaac decodes with 2 channels at most (MAX_NUM_CHANNELS_USAC_LVL2). The DRC decoder refuses more channels than it is
 * built for (IA_DRC_DEC_CONFIG_PARAM_NUM_CHANNELS) before it has memory, and mg_xaac.c goes on without DRC then.
 */
#define MG_XAAC_DRC_CHANNELS 2

/* Somebody else's code, with warnings of its own at the levels this core is built at. */
#if defined(_MSC_VER) && !defined(__clang__)
#pragma warning(push, 0)
#pragma warning(disable : 4244 4267 4305 4146 4018 4389 4334 4554 4701 4703 4996)
#elif defined(__clang__)
#pragma clang diagnostic ignored "-Wunknown-warning-option"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wunused-but-set-variable"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#pragma clang diagnostic ignored "-Wtype-limits"
#pragma clang diagnostic ignored "-Wshift-negative-value"
#pragma clang diagnostic ignored "-Wparentheses"
#pragma clang diagnostic ignored "-Wmisleading-indentation"
#pragma clang diagnostic ignored "-Wunused-const-variable"
#pragma clang diagnostic ignored "-Wtautological-compare"
#pragma clang diagnostic ignored "-Wbuiltin-macro-redefined"
#pragma clang diagnostic ignored "-Wunused-but-set-parameter"
#pragma clang diagnostic ignored "-Warray-parameter"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#pragma GCC diagnostic ignored "-Wtype-limits"
#pragma GCC diagnostic ignored "-Wshift-negative-value"
#pragma GCC diagnostic ignored "-Wparentheses"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#pragma GCC diagnostic ignored "-Wmaybe-uninitialized"
#pragma GCC diagnostic ignored "-Wunused-const-variable"
#pragma GCC diagnostic ignored "-Wclobbered"
#pragma GCC diagnostic ignored "-Wunused-but-set-parameter"
#pragma GCC diagnostic ignored "-Waddress"
#pragma GCC diagnostic ignored "-Wdangling-pointer"
#pragma GCC diagnostic ignored "-Warray-parameter"
#pragma GCC diagnostic ignored "-Wstringop-overflow"
#endif

#ifdef __ARM_NEON__
#undef __ARM_NEON__
#endif

#endif
