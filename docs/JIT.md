# A JIT for the Dalvik interpreter

The plan for compiling an app's hot bytecode to Thumb-2, written before the code, and then to A64, x86-64 and x86 for the
PCs. What is built so far is said at the end; this file follows the work.

## Why

Java apps spend most of their time in the interpreter (`core/src/dvm/mg_dvm_interp_loop.h`). On the HP Elite x3 it runs
5 to 17 million Dalvik instructions a second (docs/JAVA.md, "the interpreter's benchmark"): every instruction is a
fetch, a `switch` (MSVC has no computed goto), loads and stores of the frame's registers in memory, and the loop's
bookkeeping. A plain loop of int arithmetic costs some 9 ns a turn on a Ryzen and 136 ns under qemu; the same loop as
machine code is a few cycles.

## What makes it simpler than a JIT usually is

- **The collector needs no safepoints.** It stops every other thread from outside (`mg_thread_suspend`, mg_dvm_gc.c),
  reads its registers and stacks and every frame's registers conservatively, and moves nothing. Compiled code may hold
  references in machine registers and never polls for the collector.
- **The frame stays the interpreter's.** Compiled code works on the frame's own registers (`f->regs`), loading and
  storing them as the interpreter does. At any instruction it can stop and hand the frame back: the interpreter goes on
  from that `pc` with nothing to rebuild. So what compiled code does not do -- a call, a return, an exception, an
  allocation, a class not yet initialised, anything rare -- it leaves to the interpreter by returning to it.
- **One thread at a time per frame**, and frames are never moved.

## The shape

- **What is compiled.** A method, whole, the first time its back-edge count passes a threshold (loops are what is hot;
  a method called often but without loops gains less and is left for later). Each instruction the compiler knows becomes
  a few of the processor's (Thumb-2's, A64's, x86's); each it does not becomes an exit: "go on in the interpreter at this
  pc". A method whose every instruction is an exit is not kept.
- **Entries.** The code can be entered at pc 0 and at every branch target (a loop's head): the interpreter, at a jump
  back (where it already looks at `g_dvm.slow`, SAFEPOINT), finds the method's code and jumps in at the target. Entering
  at a loop's head is on-stack replacement for free: the frame is the state.
- **Exits.** An exit stores the pc to go on at and returns. The interpreter reloads `pc` and continues its loop.
- **The calling convention.** `int code(mg_dvm_jit_ctx *ctx, const void *entry)`: the context holds the frame's
  registers, the address of `g_dvm.slow`, the pc to go on at, the thread, the frame, the code's table (below, "Kept
  between runs") and the last call's result; a callee-saved register holds the frame's registers throughout (r4 on
  Thumb-2, x19 on A64, rbx and ebx on x86-64 and x86), another the context (r5, x20, r12, esi), another the table (r6,
  x22, r14; x86 has none left and reads it from the context). Returns 0 (go on at `ctx->pc`), 1 (an exception pending,
  thrown at `ctx->pc`) or 2 (returned, the value in `ctx->result`).
- **Watching.** While `g_dvm.slow` is set (a trace, a step limit, the profile) nothing compiled runs: the watched loop
  never enters code, and compiled code checks the flag at each jump back and exits there.
- **Memory.** Code goes in executable pages of its own (the package has rescap:codeGeneration; the patcher writes code
  the same way), flushed with FlushInstructionCache on Windows and `__builtin___clear_cache` under Linux.
- **Turning it off.** The flag `no-jit` (a file in LocalState\flags) keeps everything interpreted; `trace-jit` says each
  method compiled, its size, and how often each of its exits is taken.

## The back ends

`core/src/dvm/mg_dvm_jit.c` is the front end, which every processor shares: the walk over a method's bytecode, which
instructions are compiled and which handed back, the decisions that need the runtime (a field resolved, a class
initialised, a call done in place or the quick way, a switch's table), branches and their targets, the code's memory and
its publishing. A back end writes each instruction's code (its `emit_*` functions) and the branches:
`mg_dvm_jit_thumb2.h` for 32-bit ARM, `mg_dvm_jit_a64.h` for ARM64, `mg_dvm_jit_x86.h` for x86-64 and x86 (`MG_DVM_JIT`
says where there is one). A branch takes as many of the back end's units as it says for its condition: halfwords, words,
or x86's bytes. The split changed nothing on the phone: the 3842 methods the ARM32 suites compile with the threshold at
1 came out byte for byte as before it (the pointers movw and movt load aside, which another build has elsewhere).

**A64** (desktop Windows on ARM64, and the arm64 tests under qemu-aarch64) follows AAPCS64: x19 holds the frame's
registers, x20 the context and x21 the slow flag's address, all three callee-saved; x29 and x30 make a frame record;
x0-x3 and x9-x11 hold values and d0, d1 floating point, nothing kept in them from one instruction to the next, and never
a reference in a vector register (the collector reads x0-x28, fp and lr of a thread it stops). x18 is never touched: it
is the TEB on Windows, and code that changes it crashes Windows' exception dispatch (GitHub issue #4). A register of the
frame is 64 bits there: an int is computed in a W register, whose write clears the upper half, and stored whole, so that
if-eq and if-eqz, which compare whole registers as the interpreter does (a reference is 64 bits), find it as the
interpreter keeps it; a long or a double is its two registers' low halves, each zero-extended. Java's semantics come
with the instructions: W and X arithmetic wraps; LSLV, LSRV and ASRV take the count modulo 32 or 64; SDIV gives
MIN_VALUE for MIN_VALUE / -1, and MSUB the remainder, 0; FCVTZS rounds toward zero, saturates and makes NaN 0, so that
d2i, f2i, d2l and f2l, and the conversions from a long, are an instruction each, where Thumb-2 calls the runtime for a
long's; cmpl and cmpg are FCMP, CSET and CSNEG (an unordered compare satisfies LT but not MI); cmp-long is CMP, CSET and
CSNEG; if-eqz and if-nez are CBZ and CBNZ. A divisor of zero is a CBZ to the exit, and the interpreter throws; a float's
or a double's remainder is fmod's, by a call. A64 compiles all that Thumb-2 does, and a long's division, remainder and
conversions in the code.

**x86-64** (`mg_dvm_jit_x86.h`: desktop Windows' core, an ELF of Android's ABI, and the linux64 tests; not MSVC's build
of the tests, whose convention is Windows') follows System V's convention, the core's, not Windows': rbx holds the
frame's registers, r12 the context, r13 the slow flag's address, rbp a frame pointer, and r14 is pushed only to keep rsp
16-byte aligned at the calls; rax, rcx, rdx and r11 hold values, xmm0 and xmm1 floating point (SSE2, never x87), nothing
kept in them from one instruction to the next and never a reference in an xmm (the collector reads rax to r15). Neither
fs nor gs is ever named: gs is Windows' TEB on x64, and the guest's own reads of fs are the patcher's. A frame's
register is 64 bits, as on A64: a 32-bit operation's write clears the upper half, and a long or a double is its two
registers' low halves. A branch is a Jcc or a JMP with a 32-bit offset (6 or 5 bytes: the back end's units are bytes).
x86's answers that are not Java's are mended in the code: CVTTSS2SI and CVTTSD2SI give the "integer indefinite"
(MIN_VALUE) for NaN and for what is out of range, and the code, finding MIN_VALUE (a compare with 1 overflows only for
it), makes it 0 for NaN, MAX_VALUE for what is too large, and leaves it for what is too small; IDIV faults on a divisor
of zero (an exit first, as everywhere) and on MIN_VALUE / -1, so a divisor of -1 is a negation and a remainder of 0.
Shifts by CL take the count modulo 32 or 64, as Java does; cmpl and cmpg are UCOMISS or UCOMISD, which say unordered by
PF; a float's or a double's remainder is fmod's, by a call.

**x86** (the same file's 32-bit mode: desktop Windows' x86 core, i386's cdecl with Android's 16-byte stack alignment at
calls) keeps ebx the frame's registers, esi the context, edi the slow flag's address and ebp a frame pointer, and 28
bytes below them where the calls' arguments are written (the stack then 16-byte aligned at each call). A register of the
frame is 32 bits, as on the phone, so a long is the 8 bytes of its two registers: add/adc, sub/sbb, the 64-bit product
from MUL and two IMULs, SHLD/SHRD and SHL/SAR/SHR with a count of 32 and more mended (they take five bits of it),
cmp-long by the high words signed and the low ones unsigned; a double is MOVSD's 8 bytes of the two registers, a float
MOVSS's 4. A long's conversions to and from float and double, which 32-bit x86 has no instruction for, are SSE2's from
the long's two words, their constants (powers of two) made in a register: long-to-double is the high word, signed, times
2^32 plus the low word, unsigned, both exact, so that the addition's rounding is the one Java makes; long-to-float makes
the magnitude a double exactly and rounds it once with CVTSD2SS -- from 2^53 on a double would round the magnitude
first, and that rounding could differ from Java's single one (2^60 + 2^36 + 1 is above the halfway point, its double on
it), so the bits under the float's rounding bit are first made one sticky bit; double- and float-to-long are CVTTSD2SI
where the value fits an int, else the magnitude's high word (CVTTSD2SI of it times 2^-32) and low word (what is left,
exact), negated where it was negative, with NaN 0 and 2^63 and beyond saturated. What SSE2 has nothing for -- a long's
division and remainder, a float's or a double's remainder -- is C: the division by a call that returns the long in
edx:eax, the remainder by a call that reads and writes the frame's registers itself, as i386's convention would return a
float in x87's st(0), which the code never touches.

## The first instructions

Moves and constants; int arithmetic and logic (`add`, `sub`, `mul`, `and`, `or`, `xor`, the shifts, their `/2addr`,
`/lit8` and `/lit16` forms; `div` and `rem` with the divisor checked, an exit when it is zero); comparisons and
branches (`if-*`, `if-*z`, `goto`); `array-length`, `aget` and `aput` of ints, bytes, chars, shorts and references
with the bounds checked (an exit when out of bounds or null, the interpreter then throws); `iget` and `iput` of a field
already resolved (an exit when the object is null); `sget` and `sput` of a class already initialised; long arithmetic
next. Calls stay exits at first: the interpreter does the call, and the code is entered again at the next jump back.

## How it is tested

The libcore and DVM tests run under qemu-arm, which executes the Thumb-2 the JIT writes. They are run with the
threshold at 0, so that every method with a loop is compiled at its first jump back, and must pass as they do
interpreted. With `QEMU_CPU=cortex-a9` (and `WSLENV=QEMU_CPU`, which hands it to WSL) qemu plays a Surface RT's
processor, which has no SDIV: the tests then take the JIT's division by a call. The benchmark (`tools/dvm-bench.sh
arm`) gives the speed under qemu, interpreted and compiled; the phone's Self-test gives the phone's.

The arm64 tests run the A64 the same way under qemu-aarch64 (`tools/build-tests.sh arm64`; MEGLER_JIT_THRESHOLD reaches
the program when WSLENV names it): the core's and Android's libcore, with the JIT's own threshold, with it at 1 and with
it at 0 (off), and `MEGLER_JIT_THRESHOLD=0 tools/dvm-bench.sh arm64` beside `tools/dvm-bench.sh arm64`. What only an
ARM64 machine says is said under "Where it stands".

x86-64 runs here natively: `tools/build-tests.sh linux64` (WSL's gcc, System V, as the core's ELF has it) and
`tools/build-desktop.sh x64 tests` (the core's ELF and Windows' host, as the package has them; `-- --dvm-android <root>`
for libcore), with MEGLER_JIT_THRESHOLD in the environment at the JIT's own, 1 and 0; `tools/dvm-bench.sh x64` the same
two ways. x86 runs here too, by WOW64: `tools/build-desktop.sh x86 tests` and `tools/dvm-bench.sh x86`.

Every arithmetic instruction is checked compiled as well as interpreted: tools/dvm-ops.py gives each of `t.Ops`' methods
a twin that does its instruction in the second turn of a loop, which the JIT compiles at the first jump back, and
`test_ops_jit` (mg_dvm_tests.c) runs the 2095 cases through the twins -- Java's answers worked out in Python: shifts by
32, 33, 63, 64 and negative counts, MIN_VALUE / -1 and % -1, NaN and out-of-range conversions to int and long, a long's
conversions at the edges of its words and of a double's precision (a long-to-float rounded once, as Java rounds it), a
float's remainder, cmpl and cmpg of NaN, cmp-long's edges, divisors of zero -- and checks that each twin's loop was
compiled whole, so that none ran interpreted unnoticed. `t.Jit` adds what the twins do not reach: ints made in compiled
code compared whole with if-ne and if-nez, in the code and in the interpreter after a hand-back, and returned to an
interpreted caller (upperHalves, upperCaller); a frame of 300 registers, past A64's register pairs' reach and past
move/16's 255 (bigFrame); a negative index (readDown) and a null object (fieldOfNull) met by compiled loops. Its loops
of calls are compiled whatever the processor (the measure of dear calls set to 0 for them, `g_dvm_jit_call_work`); the
measure itself is seen last, by a loop of a synchronized method's calls (mostlyCalls), compiled except on x86 and
x86-64.

## Where it stands

`core/src/dvm/mg_dvm_jit.c` compiles: moves and constants (`const-wide` and `const-string` of a string already made
included); int arithmetic and logic in every form (division and remainder with the divisor checked, by SDIV, or by a
call of the runtime's on a processor without it, a Surface RT's Cortex-A9; the shifts' counts masked); long arithmetic
(add, sub, mul, and, or, xor, the three shifts by any count, neg, not, `int-to-long`, `long-to-int`, `cmp-long`);
float and double arithmetic in VFP (add, sub, mul, div, neg, `cmpl` and `cmpg`, the
conversions between int, float and double, toward zero and saturated as Java says); and by calls of small functions of
the runtime's, a long's division and remainder (the divisor checked), a float's and a double's remainder, a long's
conversions to and from them; `if-*`, `if-*z`, `goto`, `packed-switch` and `sparse-switch` of up to 64
keys; `array-length`, `aget` and `aput` of ints, bytes, chars, shorts, booleans, floats, longs and doubles and `aget-object`; `iget` and `iput`
of every width of a field resolved by then, `sget` and `sput` of a class initialised by then; calls of every kind with
their `move-result`; the returns; and through `mg_dvm_jit_op` (mg_dvm_interp.c) `new-instance`, `new-array`, `const-class`, the
monitors, `aput-object` with its store check, `check-cast` and `instance-of` -- these two in the code itself when the
object is null or of the very class named. A call goes through `mg_dvm_jit_invoke` (mg_dvm_interp.c), which finds the method as the
interpreter's do_invoke does and does it as it would -- an intrinsic or a trivial body in place, a native method called,
bytecode run to its return -- in the callee's own compiled code when it has some at its start, else in a loop of the
interpreter's on the host's stack; an exception it ends with sends the frame back to the interpreter, pending, at the
invoke; where the host's stack has too little left for another loop (deep recursion through compiled code) the call is the
interpreter's, without one. A call of a trivial method (empty, a constant, a getter, a setter, a static getter: the
interpreter's "trivial methods") is done in the code itself, after a check that the object's class has that very method
in its slot (not for a final method or class, which nothing overrides); an override, a null object, an object without the
field go by `mg_dvm_jit_invoke`. So do the intrinsics that are a few instructions: String.length, isEmpty and charAt (a
null string or an index out of bounds by the call, which throws), Math.min, max and abs of ints, Math.sqrt.

Any other call is tried the quick way first (`fast_invoke`; `mg_dvm_jit_fast` in mg_dvm_interp.c): the method resolved
when the caller is compiled and the arguments' registers packed into a word, so that nothing of the invoke is decoded or
looked up again; a static or direct call, or a virtual one of a method nothing overrides, names the method itself, and its
code having a start for such calls is asked in the code before any C is called; a virtual call finds its method by the
object's class's vtable, an interface call by the class's cache. The method's code says, when it is published, whether a
call of it needs nothing more than a frame pushed and its start run (its code's `fast`: no handlers, not synchronized, no
intrinsic). What is not so -- a null object, a method not compiled at its start, instructions watched, the profile or the
call trace on, too little of the host's stack or of the frame stack's segment left -- goes the general way, nothing having
happened. Under qemu-arm a call went from 117-138 ns to 99-125 ns, HashMap.get from 2060 to about 1700, Integer.valueOf
from 740 to about 600; the flag no-fast-calls leaves every call to the general way. The log's line of the JIT counts the
calls each way.

An app that hooks methods (Xposed's XposedBridge: docs/JAVA.md, "Methods an app hooks") must not have a hooked method's
body done in place. A call of a method hooked by then is not compiled in place, nor tried the quick way when it names the
method itself, and the quick way declines a hooked method; and once the app has hooked anything (`mg_dvm_jit_hooks_on`)
every call compiled in place first loads its method's mark and goes the general way, which calls the hook, when it is set:
five instructions more, only in such an app. The code compiled before the first hook, whose calls in place do not look, is
forgotten then (the JIT keeps the list of the methods it published): its methods are interpreted until they are hot again.
It is never freed, as a thread may be inside it, and goes on there until it hands the frame back or returns. `test_hooks`
(mg_dvm_tests_hooks.c) compiles loops that call a getter in place before the first hook and after it, and hooks the getter
under the code that does it: built without the look or without the forgetting, six of its checks fail (a loop of 2000
calls saw its hook once, at its turn in the interpreter).

A method is compiled when the jumps back it takes and four times the calls of it made by then reach 1000 (a method without
loops after 250 calls, since 2026-11-29: below, "Better code"). Its code is entered at the
head of a loop compiled whole -- a loop that hands back at every turn costs more than it saves -- and at its start, for
its calls, when the code there does some work before it hands anything back (four instructions in a row, or a return):
the interpreter's call (do_invoke) and the compiled one (`mg_dvm_jit_invoke`) go in there, and a compiled return ends the
call with no loop of the interpreter's.

On x86 and x86-64 a loop compiled whole is entered only where its calls let it gain. A call compiled code makes of a
method whose body runs in an interpreter loop of its own -- one with handlers, whose exceptions the interpreter's loop
decides about (a synchronized method among them where its body can throw: a compiler gives back its monitor in a
catch-all), or one the JIT refused or compiled without a start -- has `mg_dvm_jit_invoke` start that loop on the host's
stack, where the interpreter's own call goes on in the loop it is in. The benchmark's loop around a call of a method
that throws (refused: the throw is an exit before four instructions) was 14% slower compiled than interpreted on x86 and
31% on x86-64, the least of three alternating runs each (558 to 634 ns a turn, 446 to 587). So such a call wants 8 other
instructions in the loop beside it (`MG_DVM_JIT_CALL_WORK`; `dear_call` and `worth_entering` in mg_dvm_jit.c), as far as
the call names its method (static, direct, a virtual one of a method nothing overrides): that loop is interpreted again,
565 and 460 ns. Every other call leaves the loop as it is: a native method's too, also made through `mg_dvm_jit_invoke`,
whose loop (Math.sin's) was no faster with its call counted so, rather slower (on x86-64 67 to 75 ns a turn against 59
to 72). The ARM processors keep every loop: under qemu-aarch64 the exception's was not slower, and their speed is the
phones' to say.

Code goes on pages of an arena of the process's: code under half a page on the page being filled, with other methods',
which is made executable once the next does not fit or 200 ms after its first (the method interpreted meanwhile), larger
code on pages of its own. The data app's 536 methods are 377 KB of code: 2.2 MB of pages each on its own, some 480 KB
shared.

Under qemu-arm (ns a turn, interpreted then compiled): int arithmetic 141 to 5, iget and iput 217 to 15, sget and sput 119
to 4, aget and aput of an int[256] 228 to 17, String.indexOf 81 to 3, String.charAt 256 to 97, String.hashCode 187 to 94,
System.arraycopy 225 to 145, Math.min, max, abs 385 to 272; nothing slower. The tests (`t.Jit`, mg_dvm_tests.c) run every
compiled instruction and hand-back, calls of each kind with their results, a callee's exception caught in the loop,
recursion 3000 deep through compiled calls, long arithmetic against C, and both switches; the whole main suite passes with
every loop compiled (MEGLER_JIT_THRESHOLD=1).

A64 (`mg_dvm_jit_a64.h`) compiles all of that too, and a long's division, remainder and conversions in the code. The
arm64 suites pass under qemu-aarch64 at the JIT's own threshold, with every loop compiled (MEGLER_JIT_THRESHOLD=1) and
with the JIT off (0): 7635 checks, and 7789 on Android's libcore, none failed; with the conversions' edge cases and the
measure of calls' test, 7846 and 8000 at the JIT's own threshold and at 1, none failed. Under qemu-aarch64 (ns a turn,
interpreted then compiled; `tools/dvm-bench.sh arm64`): int arithmetic 221 to 6.4, long and double arithmetic 377 to 27,
iget and iput 413 to 19, sget and sput 215 to 4.9, aget and aput of an int[256] 395 to 24, String.charAt 320 to 9.6,
String.indexOf 139 to 3.7, Math.min, max, abs 632 to 12, invoke-static 284 to 113, HashMap.get 4706 to 1924,
Integer.valueOf 1346 to 627; an exception thrown and caught 362 to 385, within qemu's noise. What only an ARM64 machine
running Windows can say: that the code lives with Windows' x18 and its exception dispatch (nothing in it names x18 --
its registers are x0-x3, x9-x11, x16, x19-x21, x29 and x30 -- and a fault under it reaches the core's vectored handler,
which needs no unwind information, of which the code's frames have none, as the core's ELF's have none), pages made
executable by VirtualProtect and FlushInstructionCache on a processor with real caches (qemu keeps none to flush), ARM's
weaker ordering of memory between threads (qemu on an x86 PC is stronger), and its speed.

x86-64 (`mg_dvm_jit_x86.h`) compiles all that A64 does. linux64's suites pass at the JIT's own threshold, at 1 and at 0:
7666 checks, and 7820 on Android's libcore, none failed (its bundle tests' 25 known failures alike at each); with the
conversions' edge cases and the measure of calls, 7877 and 8031 at the JIT's own threshold and at 1, none failed.
Desktop x64's pass every Dalvik check at the JIT's own threshold and at 1: 7879 checks, and 8033 on libcore (7668 and
7822 at 0 too before the measure of calls); their 23 or 24 failures, the same with the JIT off, are the guest signals'
and the threads' stops, which Easy Anti-Cheat, running on this PC, disturbs. On this PC's x64 (ns a turn, interpreted
then compiled, the least of three alternating runs): int arithmetic 19.1 to 1.5, long and double arithmetic 30.9 to 8.0,
iget and iput 29.7 to 3.7, sget and sput 14.5 to 1.2, aget and aput 29.2 to 4.5, String.charAt 25.4 to 2.2,
String.indexOf 11.0 to 0.9, Math.min, max, abs 48.5 to 3.0, invoke-static 24.5 to 16.1, a synchronized static method
46.5 to 36.1, HashMap.get 389 to 253, Integer.valueOf 130 to 82, an exception made, thrown and caught 597 to 557 (548 to
591 in the first single run, 446 to 587 in alternating ones before the measure of calls); an exception thrown and caught
27.0 to 28.0, within the runs' spread (27.0 to 31.4 against 28.0 to 30.7).

x86 (the same back end's 32-bit mode) compiles all that A64 does, a long's conversions in the code too; a long's
division and remainder are calls of C there. Desktop x86's suites (WOW64) pass every Dalvik check at the JIT's own
threshold and at 1: 7866 checks, and 8020 on libcore (7655 and 7809 at 0 too before the conversions were the code's);
the failures besides, none of the runtime's, are timing checks and, in one run of four, the guest signals' and the
threads' stops that x64's always show. On this PC (ns a turn, interpreted then compiled, the least of three alternating
runs, as one item's runs differ by 5 to 10% here): int arithmetic 18.7 to 1.4, long and double arithmetic 29.9 to 10.3
(25 to 22 while its long-to-double was a call of C), iget and iput 30.5 to 3.8, sget and sput 16.7 to 1.1, aget and aput
31.9 to 4.4, String.charAt 26.4 to 2.0, String.indexOf 10.2 to 0.8, Math.min, max, abs 49.0 to 3.6, ArrayList's iterator
119 to 51, invoke-static 25.5 to 20.1, a final method 34.3 to 19.8, System.arraycopy 24.8 to 19.3, Math.sin 101 to 94,
HashMap.get 409 to 309, Integer.valueOf 142 to 108; an exception made, thrown and caught 621 to 643, and a synchronized
static method 51 to 53, within the runs' spread (621 to 698 interpreted against 643 to 659; 51 to 79 against 53 to 61)
-- the exception's 14% slower before the measure of calls. Single runs had first put a final method's call, a
synchronized static method's, Math.sin and System.arraycopy slower compiled too (27 to 30, 43 to 54, 83 to 97, 22 to 26
ns): alternating runs do not.

## Kept between runs

Every start began interpreted, the framework's code too, in every app: a method was compiled once its jumps back and calls
passed the threshold, and the next start did it all again. Since 2026-11-29 what a run compiles is kept in files, and the
next run takes a method's code from them at its first call or jump back (`core/src/dvm/mg_dvm_jit_cache.c`).

**The code holds no address of the process.** What compiled code reaches beyond the frame -- the runtime's functions it
calls, a method, a class, a string, a static field's slot, a field's slot number -- it loads from a table of its own,
whose entries are records of what they name (`mg_dvm_jit_ref`): a runtime function by its number; a string, a type or a
field by its index in the method's DEX file; a call by its pc, whose method, kind and in-place plan are worked out again
from the bytecode. The JIT fills the table as it compiles; a later run fills it again from the records (`bind_ref`), as
its runtime has them. So the same bytes run in any process, wherever they are mapped, and nothing of the code is patched:
the runtime's entry points, its method and class structures and its strings are all the table's, the code's branches are
relative to it, Thumb's bit is the entry's address's, and x18 is never named. The table costs nothing on Thumb-2, whose `movw`
and `movt` of a pointer became one load, and A64's four instructions of a pointer one load.

**What cannot be had yet, the code steps around.** A string not made yet, a static field's class not initialised, a call's
method not resolved, a field not resolved, an in-place call whose method has not been called yet (its shape not known):
the entry holds 0 (or ~0 for a slot), and the code hands the frame back there (`const-string`, `sget`, `iget`: the slot
check fails), or goes the general way (`mg_dvm_jit_invoke`: a quick call's method 0, an in-place call's method, slot or
static address). The interpreter then does what it does, resolving and initialising as Android would; the table's
missing entries are looked for again after 2, 4, 8... entries into the code (`mg_dvm_jit_rebind`), and given up after
some million. What a later run has otherwise -- a field of another slot, a call of another kind, an in-place call whose
plan's hash differs (another shape, a hook since, a class no longer final) -- stays so for good, and the code goes the
interpreter's or the general way there. The code is thus never wrong for the run it is in, only slower where the run
differs: the interpreter's own answers stand behind every entry.

**The framework's file and the app's.** The code of the boot class path's and Megler's framework's methods (the DEX files
added before `mg_dvm_app_follows`) is the same in every app. It is kept in `<storage_dir>/jit-cache/framework-<isa>-<build>.jit`:
the shared storage's folder, which on a phone is the publisher's folder every app's package of Megler shares, so that
one app's runs fill it for all and every app maps the same file -- a view of it, read and run (`mg_file_map_code`), is
the file's pages, shared by every process that maps it and charged to none. Without such a folder (the main package,
the tests) it is the app's data folder. The build's key in the name keeps two builds side by side apart; another build's
file is removed once nothing has written it for three days. The app's own code (its DEX files, and those it loads
itself) is kept in `<data_dir>/apps/<package>/jit-cache/app-<isa>.jit`, beside its private folder and out of its sight;
Clear Cache empties it. Where Windows refuses a file's view that runs, code taken from the file is copied to the JIT's
pages as compiled code is.

**Nothing stale or foreign is trusted.** A file's header names the format, the instruction set, the processor's features
and the flags that change the code (SDIV on 32-bit ARM, `no-fast-calls`), and the build that wrote it: the core's own
image's identity (a phone's `Megler.exe` header's time stamp, size and checksum; an ELF's GNU build ID), with the layout of
the runtime's structures the code reads; another build's file is refused whole. A CRC-32 covers the header and both
tables, and each method has its own over its record, its entries, its table's records and its code, checked as it is
taken, with its DEX file's identity (SHA-1, checksum, size: another version of the file is another file) and a CRC-32 of
its bytecode. Anything that differs: refused, said in the log, and the method is interpreted and compiled as before.
A method's code must also be as the back end compiles it (`mg_dvm_jit_code_looks_compiled`): its way in first, and no 64
bytes of zeros anywhere, which no back end emits. 0.1.0.850's phones had files whose methods' code was zeros under a sum made
over the zeros, so whole to every check: run, it began without the way in -- none of the code's registers set -- and slid
through the zeros to the end of the file's view or into another method's code, the same fault at every start (Settings,
the Play Store, WhatsApp, LocalSend, ByeByeDPI, MAX; compatibility reports #69-#112). Such a record is refused as it is
taken ("its code is not as compiled code is"), left out when the file is written again, and code of this run that is not so
is not written: the log says which method, where its code was and whence (compiled, or taken from which cache), to find
what left zeros there.

What left them: the file's view itself. A rename over a file that is mapped but open nowhere succeeds on Windows
(MoveFileEx's REPLACE_EXISTING), and the file replaced is deleted under the view; its pages, once Windows has taken them
out of memory, are read again as zeros or as whatever the freed clusters hold since. Every write of a cache is such a
rename, by the process that maps the file and, for the framework's, by every other app. An app in the background past its
memory limit (the Play Store, #86) or suspended for 39 minutes (ARQ, #98) then ran its taken code into those bytes -- every
thread back in its loop faulted at the end of the view -- and a write after had them under sums made over them, which every
start after ran (cause A). So `mg_file_map_code` keeps a handle of the file open as long as the view (the rename over it
is refused, and `mg_path_rename` puts the file aside, where it stays whole); and a write checks taken code that runs in a
view against its record there before it writes it (`view_code_wrong`): code that is not what was taken is left out, said
("is not what was taken"), and the code of every method forgotten, to be taken again where its record is still whole or
compiled. The tests change a file under its view in place and look for both.

**Written** half a minute after the start, then every two minutes while methods are compiled, as the app goes to the
background, as it is suspended (`megler_settle_files`) and as it ends: each time what this run compiled or took, and what
else the file had that runs since have not been without for eight writes, up to 8 MB for the framework's and 6 MB for an
app's, this run's and the youngest first. A file is written whole beside the old one, made durable and renamed over it,
so that a run ended meanwhile leaves the old file or none, never half of one. And a file that three starts in a row did not
run far with (twenty seconds, a write, or a clean end) is not taken again -- its code could be what ended them -- but
removed and made anew (`<file>.starts` counts them).

**The flag `no-jit-cache`** neither reads nor writes the files, to compare. `trace-jit` says each method taken. The log says:

- at the start, each file read: `jit: the framework's cache <path>: N methods' Thumb-2 code (K KB) for D DEX files, written
  S s ago, run where its view of the file has it` -- or why it is not taken;
- at the app's first frame: `jit: the app's first frame came T ms after its start; by then N methods' code was taken from
  the JIT's caches (F of the framework's, A of the app's; X ms taking them) and C methods were compiled (Y ms compiling)`;
- in the JIT's ten-second line: how many methods of the run were compiled and how many taken, and the time each took;
- each write: `jit: its caches written (why) in X ms: the framework's N methods (K KB) to <path>; the app's ...`.

**Tests.** `test_jit_cache` (mg_dvm_tests.c; arm, arm64, x64 and linux64, on the built-in java.lang and on libcore):
`t.Jit`'s loops compiled, written, all code forgotten and the file read again -- the next run -- and the same thirteen
methods' answers from code taken from it, nothing compiled anew, run in the file's view and copied to the JIT's pages; the
file written again from code taken from it and taken again; then refused whole as another build's, with its tables
damaged, and after three starts that did not get far (and removed); method by method with its code damaged; and nothing
of it taken where its DEX files are another version. Across processes, under qemu-arm: the Java test app `hello` runs a
second time on the data folder its first run left (`again`, tools/build-tests.sh), takes what the first compiled from the
caches, and passes the same checks with it.

**Measured** under qemu-arm (2026-11-30, two rounds each, a start on a data folder another start left, against one with
the flag `no-jit-cache`): `hello` took 177 methods' code from the framework's cache in 2.2 ms and compiled none before its
first frame, where without the cache it compiled 144 in 12.8 ms; its first frame came at 976-981 ms against 989-1008. `demos`
took 308 in 3.0 ms and compiled none, against 130 compiled in 11.5 ms; 919-920 ms against 941-962. Compiling is a few
percent of a start under qemu, so the first frame moves by about as much; what the cache gives besides is the methods
compiled from their first call, where a start without it interprets each until its threshold. A phone's log says the same
in its first-frame line.

## Better code

Chosen by what perf-1129 measured on the users' 0.1.0.758 logs and the test apps under qemu (2026-11-29).

**Loops kept whole where something is not had yet.** A compiled method was entered only at the heads of loops compiled
whole, and a const-string of a string not made when the loop was compiled, an iget or iput of a field not resolved then,
an sget or sput of a field not resolved or of a class not initialised then, were each a hand-back: the loop stayed
interpreted for good (perf found such loops in `Trie2_16.get` and `StringFactory.newStringFromBytes`, among others). With
the table they are compiled: the string's, the static field's and the call's entries are 0 until had, and the code hands
the frame back there, or goes the general way; an iget or iput of a field not resolved reads the field's slot from the
table as well (`JIT_SLOT_ANY`: ~0 until had, so that the slot check hands back), and its offset is worked out from it in
the code. A call of a method not resolved, or of a static method of a class not initialised, is compiled the quick way
for the kind its opcode says (`late_kind`), going the general way -- which resolves and initialises -- until the entry is
had. The interpreter does the instruction once; the next entries into the code have it (`mg_dvm_jit_rebind`). `t.Jit.lateNames`
meets a string, a class, its constructor, fields of three widths and an object's, static fields, a static and a virtual
method only after it is compiled, and is entered compiled at its loop's head.

**Cold hand-backs inside loops.** A `throw`, or a handler's `move-exception`, is reached only with an exception, and a
turn that reaches one goes on in the interpreter: such a hand-back no longer keeps its loop from being entered compiled
(`whole_loops`; `handback` 2). perf found `Choreographer.doFrame`, `MessageQueue.enqueue`, `ManifestDigester.<init>`
and `Hashtable.put` interpreted for good for one of those on a path no turn took. `t.Jit.coldThrow`.

**A frame's compiled start from C.** A method called from C -- `mg_dvm_invoke` (JNI's Call*Method, reflection, the
runtime's own calls), and compiled code's general call of a method with handlers, which runs it in an interpreter loop
of its own so that its handlers are the interpreter's -- began interpreted at pc 0 and went into its code only at its
first jump back: without a loop, never; and such a call counted for nothing toward compiling it, so that a method called
only from C (StringFactory's, for every `new String` on libcore) was never compiled. The plain loop now tries a fresh
entry frame's compiled start first, and counts the call, as a call made in the loop does (`JIT_BACK(0)`); what the code
hands back with an exception pending is the loop's to catch. (`mg_dvm_jit_invoke` goes into a callee's code itself only
where it has some, so that each call is counted once.) perf
found `Choreographer.doFrame` (every frame of every app, 6.8 to 10.5% of Temple Run's bytecode while it played),
`ConcurrentHashMap.get`, `HashMap.hash`, `DirectByteBuffer.get` so. `t.Jit.minusOne` called from C runs no instruction
interpreted; `t.Jit.callsHandled`'s two hundred calls of a method with a handler from a compiled loop interpret fewer
than two hundred.

**new String in compiled code.** `mg_dvm_jit_invoke` left `new String(...)` to the interpreter (its result replaces
the object new-instance made, in every register that holds it), and the method went on interpreted from there:
`ResTable$StringPool.get`, 5% of TikTok Lite's bytecode. It now does that itself, and the code goes on, reading the
registers again; and libcore's constructors' `StringFactory` methods are kept by signature (`mg_dvm_string_init`), not
looked up by a name made anew each time. `t.Jit.newStrings`' hundred turns of `new String(char[])` run compiled.

**Calls count four.** perf found most of what a start interprets to be methods without loops on their way to the
threshold by calls (`BufferedInputStream.read` at 491 of 1000, `View.drawFromParent` at 493, `Choreographer.doFrame` at
930). A call now counts four jumps back (`DVM_JIT_CALL_WEIGHT`): such a method is compiled after 250 calls, a loop as
before. Never at its very first call, though, however low the threshold (`MEGLER_JIT_THRESHOLD=1`, the tests): compiled
before it had run once, none of its calls was resolved, so none was done in place and every one went the general way
until the table had it (`t.Jit.inlined`, called from C, lost its nine in-place calls so); it is compiled at its first
jump back or its next call.

**Natives and intrinsics the direct way.** A quarter of the calls compiled code made on the users' phones went the
general way (perf-1129), and among them every call of a native method or of an intrinsic the quick way does not take:
`String.equals` and `hashCode`, `System.arraycopy`, `Math.floor`, each decoding its invoke, looking its method up and
weighing its kind again at every call. A call site that names such a method itself -- static (its class initialised),
private, or one nothing overrides (final, or of a final class such as String) -- now calls `mg_dvm_jit_direct`, which
takes the arguments from the registers the call site packed and does the intrinsic or calls the native at once
(`invoke_native`, as the general way does). Its table entry is the method (`JIT_REF_FAST` with `JIT_FAST_NATIVE`), so
that a later run takes it again only where the call is still of such a method. A virtual or interface call the quick way
whose object's class has a native method or an intrinsic for it (`Throwable.fillInStackTrace` on the built-in java.lang)
goes the same way once it is looked up. A hooked method or a stub, an intrinsic
that leaves the call to the method, a null object, instructions watched, too little of the stack: the general way, as
before. Counted with the quick way's calls (`calls_fast`). `t.Jit.directCalls`' 300 turns call all four that way.

**Methods with handlers the quick way.** A DEX file has no synchronized bytecode method as such: a `synchronized` method
or block is a monitor-enter, a monitor-exit and a catch-all handler that gives the monitor back, so every one has
handlers -- `Hashtable.put`, `BufferedInputStream.read`, `MessageQueue.enqueue`, `Choreographer.doFrame` (perf-1129).
Compiled code called them the general way only, which ran them in an interpreter loop of their own. Their code's start is
now the quick way's too (`fast`), and where their code throws (a call that threw, a runtime operation's exception) it
hands the frame to the interpreter's loop with the exception pending at that pc (`t->throw_at`), which catches it there
by the method's handlers or passes it on out of the frame, as where code the loop entered threw. `t.Jit.callsThrowing`
calls `throwsHandled` the quick way: an ArithmeticException it catches itself, a NullPointerException its caller's
handler catches. (x86's measure of calls, `dear_call`, still counts a call of such a method as dear, as it was measured
the general way.)

**Why a call went the general way.** The JIT's line in the log (`java: the JIT: ...`, every ten seconds) splits the calls
the quick way left to the general way by why (`g_dvm_calls_declined_why`): a null object, a callee not compiled at its
start (not hot yet, refused, no entry there), its look-up by the object's class (an interface's method not in the class's
cache of sixteen, a vtable's range), other. A phone's log says so which of the rest of perf's seventh item -- inline caches,
or the callees' warming up -- would pay.

Next: what the phone's logs say is handed back most. The processor's profile (docs/PERFORMANCE.md) says it: every 20 s
the share of bytecode's time interpreted and compiled, the methods sampled most each way, and for those interpreted most
why (`mg_dvm_jit_explain`: not hot yet, refused, compiled but entered at none of the loops it runs, and the instructions it
hands back by opcode, from a walk of its bytecode as the JIT would compile it now); the JIT counts its compiles and their
time in its census (`compiles`, `compile_ns`, `compile_longest_ns`; and `take_ns`, the caches'), and a thread compiling
or taking code from the caches says so (DVM_DOING_JIT).
