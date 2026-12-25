/*
 * libt_text.so's code again, linked as a library for 16 KB pages is (tools/build-guest.sh: libt_text16k.so, -z
 * max-page-size=16384, its read-only data a segment of its own, as the NDK's libc++_shared.so has been since r27): its code
 * 16 KB past its read-only data, pages of no segment's between them. What core/tests/mg_tests.c (test_text_gap) checks with it
 * is t_text.c's.
 */
#include "t_text.c"
