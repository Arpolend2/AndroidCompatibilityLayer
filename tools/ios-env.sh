# Sourced by the build scripts, inside WSL: the toolchain and the flags.
#
# Two kinds of C code go into Megler for iOS, built two ways (docs/IOS-ABI.md says why):
#
#   CORE_CFLAGS  the core: the same C that runs under qemu-arm and on the
#                phone, compiled to Android's own procedure call standard
#                (AAPCS: 64-bit values 8-aligned in structures, in even
#                register pairs, an 8-aligned stack) so that every structure
#                and call it shares with Android code is laid out as Android
#                lays it out. Thread-local variables are emulated
#                (__emutls_get_address, host/mg_host_darwin.c): iOS 6 has no
#                TLS of its own, and clang refuses __thread below iOS 9, which
#                is the only reason the triple says 9.0. r9 is never used
#                (-ffixed-r9): iOS lets any function clobber it, Android code
#                keeps a value of its own there across calls.
#   SYS_CFLAGS   the few files that call into iOS with what AAPCS and iOS's
#                own convention lay out differently (an off_t argument, a
#                struct stat), compiled as iOS expects: core/src/host/darwin/.

THEOS="${THEOS:-$HOME/theos}"
TC="$THEOS/toolchain/linux/iphone/bin"
SDK="${MEGLER_SDK:-$THEOS/sdks/iPhoneOS9.3.sdk}"
CC="$TC/clang"
LDID="$TC/ldid"

ARMV7="-mthumb -march=armv7-a -mfloat-abi=softfp -mfpu=neon"
COMMON_CFLAGS="-isysroot $SDK $ARMV7 -fPIC -fno-common -D_FORTIFY_SOURCE=0 -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers"

CORE_CFLAGS="-target armv7-apple-ios9.0 -mabi=aapcs -femulated-tls -ffixed-r9 \
  -fno-builtin-sin -fno-builtin-cos -fno-builtin-sinf -fno-builtin-cosf \
  -std=gnu11 $COMMON_CFLAGS -DMG_IOS=1 -include core/src/host/darwin/mg_ios_prefix.h"

SYS_CFLAGS="-target armv7-apple-ios6.0 -std=gnu11 $COMMON_CFLAGS -DMG_IOS=1"

# Assembly (host/darwin/*.S): no C prefix, iOS's triple.
ASM_FLAGS="-target armv7-apple-ios6.0 -isysroot $SDK $ARMV7"

# The final link: an iOS 6 executable, whatever the core's objects say.
LD_FLAGS="-target armv7-apple-ios6.0 -isysroot $SDK -Wl,-dead_strip"

# Compilers run at once: MEGLER_JOBS, as the other builds take it (6 unless said: the PC powers off under more).
JOBS="${MEGLER_JOBS:-6}"
