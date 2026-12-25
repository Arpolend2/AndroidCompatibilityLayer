# Android's calling convention inside an iOS process

Megler for iOS runs an Android app's own 32-bit ARM code (`armeabi-v7a`)
directly on an iOS device's processor, as Megler does on Windows 10 Mobile.
iOS on 32-bit ARM (iOS 6 to 10) and Android agree on almost everything an ABI
says -- little-endian ILP32, ARMv7 with VFP and NEON, floating-point values
passed in integer registers -- and differ in four things. This is how each is
bridged.

## 1. 64-bit values

AAPCS, Android's procedure call standard, gives `long long` and `double` an
alignment of 8: in an argument list they go to an even pair of registers or an
8-aligned stack slot, in a structure to an 8-aligned offset. Apple's armv7
convention (clang calls it `apcs-gnu`) gives them 4: the next free register or
word, the next free offset.

```c
long long f(int a, long long b);   /* AAPCS: a r0, b r2:r3     iOS: a r0, b r1:r2 */
struct s { int a; long long b; };  /* AAPCS: b at 8, size 16   iOS: b at 4, size 12 */
```

The core (everything in `core/`) is built to AAPCS: `-mabi=aapcs`
(`tools/ios-env.sh`). Every structure it shares with Android code -- bionic's
`struct stat`, `jvalue`, `AMediaCodecBufferInfo` -- is then laid out as
Android lays it out, every call from or to Android code passes its arguments
where Android passes them, and a guest's `va_list` is read by the core's
`va_arg` as Android wrote it. The core is the same C that is tested under
qemu-arm with GCC's AAPCS, so its assumptions hold unchanged.

That moves the boundary to the core's own calls into iOS. Most are neutral
(32-bit arguments, pointers, structures without 64-bit members). Those that
are not go through `core/src/host/darwin/mg_darwin_sys.c`, the one C file built
the way iOS expects, whose functions take only 32-bit arguments (an `off_t`
as two halves) and whose shared structures put every 64-bit member at an
offset that is a multiple of 8: `mmap`, `pread`, `pwrite`, `lseek`,
`ftruncate`, `stat`, `statfs`, `readdir`, Mach memory entries.

The printf family is variadic, so no prototype can say where a `double` or a
`long long` passed to it is: `core/src/host/darwin/mg_ios_prefix.h` (included
first into every file of the core) sends `snprintf` and its relatives to the
core's own formatter, `core/src/host/mg_ios_format.c`. It parses the format,
fetches each argument with AAPCS's `va_arg`, and has iOS's `snprintf` make
each conversion from 32-bit words. A guest's printf goes the same way, which
is what a guest's `va_list` needs too. Wide strings (`%ls`, `%lc`) are made
UTF-8 there: iOS's printf would use the C locale and refuse anything that is
not ASCII.

`tools/ios-check-abi.sh` checks the boundary: it compiles every file of the
core to LLVM IR and, for every function the core declares and does not define
(iOS's), places the words of its arguments by both conventions; at a variadic
call, the arguments actually passed. A difference fails the check
(`tools/ios-check-abi.allowed` lists the reviewed exceptions, none so far).

## 2. r9

AAPCS makes r9 a register a function keeps for its caller; Android code keeps
values there across calls. iOS lets every function change it, and its
libraries do. So:

- The core is compiled with `-ffixed-r9`: it never uses r9 at all.
- Every address of a host function that Android code is handed -- an import
  bound to a bionic shim, the JNIEnv and JavaVM tables, OpenSL ES's
  interfaces, `dlsym` and `eglGetProcAddress` -- is an entry stub instead
  (`mg_host_entry`, `core/src/host/mg_host_darwin.c`). The 8192 stubs are
  static code in the program (`core/src/host/darwin/mg_ios_asm.S`): each loads
  its index and jumps to `mg_thunk_common`, which saves the caller's r9 and
  return address on a small stack of the thread's own (in its guest thread
  block, `core/src/ld/mg_tls.c`), calls the function with every register and
  stack argument as they were, and restores both on the way back. The stubs
  need no executable memory of their own and are covered by the program's
  signature.
- The core's few assembly routines that call C (`__aeabi_uldivmod`) save r9
  themselves (`core/src/arm/mg_stubs.S`).

A thread without a guest thread pointer is not running Android code; a stub
called there just jumps to the function.

## 3. The stack's alignment

AAPCS keeps `sp` a multiple of 8 at every call; iOS keeps it a multiple of 4.
Code built for AAPCS that runs on a stack aligned to 4 only reads a 64-bit
argument passed through `...` from the wrong word (va_arg rounds the
address, the caller rounded the offset) and faults where it stores NEON
registers with an alignment hint. The core keeps 8 internally, so the stack
is set right wherever iOS calls into it: `mg_call_aligned` (assembly) is
the start of every thread the core makes, of its signal handlers, and of the
shell's calls into the core. `mg_code_entry`, which every call from the core
into Android code passes through, logs a call made on a misaligned stack, so
that a path that was missed shows.

## 4. The thread pointer

bionic keeps its thread pointer in TPIDRURO and compiled code reads it
inline (`mrc p15, 0, rX, c13, c0, 3`). On iOS that register holds the
thread's TSD base, with the processor's number in its low two bits. The
guest's thread pointer is kept in a pthread key of its own; the loader
rewrites each read into a branch to `mrc; bic rX, rX, #3; ldr rX, [rX,
#key*4]; b back` (`core/src/arm/mg_patch.c`). The host layer checks that the
key's word really is where `pthread_getspecific` finds it before anything is
rewritten.

## Thread-local variables of the core

iOS 6 has no thread-local storage, and clang refuses `__thread` for an iOS
target below 9. The core's objects are therefore compiled for an iOS 9 triple
with `-femulated-tls`: each access calls `__emutls_get_address`, which the
host layer implements on a pthread key. The objects are still linked into an
iOS 6 program (`ld` says they were built for 9; that is all it means), but a
newer triple lets the compiler use functions iOS 6 lacks: `pow(10, x)`
becomes `__exp10` (the core has its own), `sin` and `cos` of one value become
`__sincos_stret` (`-fno-builtin-sin` and the like prevent it).
`tools/ios-check-imports.py` fails the build when the program imports a function
iOS 6 does not have.
