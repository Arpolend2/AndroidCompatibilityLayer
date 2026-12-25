"""Writes the sources of Megler's libc.so for one ABI: Android 9's libc as a library file of its own.

    python tools/libc-so.py ABI NDK_STUB OUT_DIR

ABI is armeabi-v7a, arm64-v8a, x86_64 or x86; NDK_STUB the NDK's libc.so for that ABI and API level 28 (its sysroot's
usr/lib/<triple>/28/libc.so, a stub with Android 9's exports and their versions); OUT_DIR gets libc.S and libc.map,
which tools/build-libc.sh assembles and links with the NDK's clang into libc.so.

Every function Android 9's libc exports is a stub of a few instructions in libc.so's text that jumps on through an entry
of libc.so's GOT, the import `__megler_<name>`, which Megler's loader binds to the core's implementation of the function
as it binds any import (ld/mg_ld.c). A stub is a jump, not a call: the return address, the stack and every argument
register are the caller's, as they would be in Android's own function, and only a register the ABI lets a call's veneer
change is used (r12 on ARM, x16 on ARM64, none on x86_64, whose jump is through memory; ecx on x86, which no
function of the C library takes an argument in -- ___tls_get_addr takes its own in eax).

The stubs an app hooks inline -- __openat and ___close, and a crash reporter's: those that set a signal's handler, send a
signal or end the process -- begin with a pad of nops a hook copies as it is (HOOKABLE), and
___close, which Android 9's libc.so has in its .symtab and does not export, is a local function of libc.so's too
(INTERNAL). open() and openat() and their kin, and close(), are not stubs but bionic's own code, in C, which goes on
through those two as bionic's does (tools/libc-calls.c, CALLS): an app's hook there sees every open and close.

Each export keeps its version (LIBC, LIBC_N, LIBC_O, LIBC_P, LIBC_DEPRECATED), as the version script libc.map gives it.
Android's data objects (environ, __sF, __progname, optind...) are not defined here: they stay the core's, and an import
of one is bound to the core's object as before (docs/ARCHITECTURE.md, "The system's libc.so").
"""
import struct
import sys


def elf_exports(path):
    """(name, type, version) of every defined dynamic symbol of a 32- or 64-bit little-endian ELF, through its sections."""
    d = open(path, "rb").read()
    is64 = d[4] == 2
    if is64:
        shoff = struct.unpack_from("<Q", d, 0x28)[0]
        shentsize, shnum = struct.unpack_from("<HH", d, 0x3a)
    else:
        shoff = struct.unpack_from("<I", d, 0x20)[0]
        shentsize, shnum = struct.unpack_from("<HH", d, 0x2e)
    secs = []
    for i in range(shnum):
        o = shoff + i * shentsize
        if is64:
            name, typ, flags, addr, off, size, link, info, align, entsize = struct.unpack_from("<IIQQQQIIQQ", d, o)
        else:
            name, typ, flags, addr, off, size, link, info, align, entsize = struct.unpack_from("<IIIIIIIIII", d, o)
        secs.append((typ, off, size, link, entsize))
    dynsym = next(s for s in secs if s[0] == 11)                 # SHT_DYNSYM
    strtab = secs[dynsym[3]]
    versym = next((s for s in secs if s[0] == 0x6fffffff), None)  # SHT_GNU_versym
    verdef = next((s for s in secs if s[0] == 0x6ffffffd), None)  # SHT_GNU_verdef

    def cstr(off):
        e = d.index(b"\0", strtab[1] + off)
        return d[strtab[1] + off:e].decode()

    versions = {}
    if verdef:
        o = verdef[1]
        while True:
            vd_version, vd_flags, vd_ndx, vd_cnt, vd_hash, vd_aux, vd_next = struct.unpack_from("<HHHHIII", d, o)
            vda_name = struct.unpack_from("<I", d, o + vd_aux)[0]
            versions[vd_ndx] = cstr(vda_name)
            if not vd_next:
                break
            o += vd_next
    out = []
    n = dynsym[2] // dynsym[4]
    for i in range(1, n):
        o = dynsym[1] + i * dynsym[4]
        if is64:
            st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from("<IBBHQQ", d, o)
        else:
            st_name, st_value, st_size, st_info, st_other, st_shndx = struct.unpack_from("<IIIBBH", d, o)
        if st_shndx == 0:
            continue
        typ = {1: "OBJECT", 2: "FUNC"}.get(st_info & 15, "OTHER")
        ver = versions.get(struct.unpack_from("<H", d, versym[1] + i * 2)[0] & 0x7fff, "LIBC") if versym else "LIBC"
        out.append((cstr(st_name), typ, ver))
    return out


# One function's stub, `%(n)s` its name: a jump through its import's GOT entry.
STUB = {
    "x86_64": "    .globl %(n)s\n    .type %(n)s, @function\n    .p2align 3\n%(n)s:\n    jmpq *__megler_%(n)s@GOTPCREL(%%rip)\n    .size %(n)s, . - %(n)s\n",
    "arm64-v8a": "    .globl %(n)s\n    .type %(n)s, %%function\n    .p2align 2\n%(n)s:\n    adrp x16, :got:__megler_%(n)s\n"
                 "    ldr x16, [x16, :got_lo12:__megler_%(n)s]\n    br x16\n    .size %(n)s, . - %(n)s\n",
    # Thumb-2: r12 is the GOT entry's distance from the word below, the pc added (the word's own address less 4 bytes
    # from the add), the entry read and jumped to in the state its bit 0 says.
    "armeabi-v7a": "    .globl %(n)s\n    .type %(n)s, %%function\n    .p2align 2\n    .thumb_func\n%(n)s:\n    ldr r12, 1f\n"
                   "0:  add r12, pc\n    ldr r12, [r12]\n    bx r12\n    .p2align 2\n1:  .long __megler_%(n)s(GOT_PREL) - ((0b + 4) - 1b)\n"
                   "    .size %(n)s, . - %(n)s\n",
    # x86: ecx the GOT's address (the thunk's), then the entry.
    "x86": "    .globl %(n)s\n    .type %(n)s, @function\n    .p2align 3\n%(n)s:\n    calll __megler_pc_ecx\n"
           "    addl $_GLOBAL_OFFSET_TABLE_, %%ecx\n    jmpl *__megler_%(n)s@GOT(%%ecx)\n    .size %(n)s, . - %(n)s\n",
}

# Functions an app hooks inline where it finds them in libc.so's .symtab: the start of their stubs a pad of nops a hook may
# copy into its trampoline as it is, the jump through the GOT after it (run in place, its pc-relative operands with it), as
# the core's own hookable entries are (core/src/bionic/mg_bionic.c, make_hookable_exports). AppGuard (Ark ReCode's
# protection, libAppGuard.so) reads /system/lib/libc.so's section headers, looks for __openat and ___close (or __open and
# __close) among the FUNCs of its SYMTAB, and hooks them at libc's base from maps plus their value. And the functions a
# crash reporter hooks: those that set a signal's handler (the core's own 32-bit ARM entries, make_hookable_exports), those
# that send one, and those that end the process. Facebook's libdexload finds sigaction, signal, kill, raise, pthread_kill,
# killpg, tgkill, _exit, execve and abort in libc.so's symbols, writes its trap over their first byte and calls the original
# through a copy of their first instruction -- which was the stub's jump through the GOT, relative to the pc: run from the
# copy it read 0x3100 bytes past the page the copy was in, and Facebook ended as it started (issue #69, 0.1.0.884 on x64).
HOOKABLE = {"__openat", "___close", "sigaction", "sigaction64", "signal", "bsd_signal", "sysv_signal", "kill", "killpg", "raise",
            "tgkill", "tkill", "pthread_kill", "abort", "exit", "_exit", "_Exit", "execve"}
# bionic's own functions that Android 9's libc.so has in its .symtab and not among its exports (local, as `static` in C
# would make them): ___close, the system call close() makes (SYSCALLS.TXT's `int ___close:close(int) all`), and on the
# 64-bit ABIs __openat, open()'s and openat()'s (`int __openat:openat(int, const char*, int, mode_t) all`), which the
# 32-bit ABIs' libc.so exports. AppGuard's search for ___close in the SYMTAB has no end: with no such name it went on past
# the table, through the string table, and ended in strcmp with a pointer it made of those bytes (0.1.0.844's core under
# qemu). An INTERNAL name that the ABI's libc.so exports is its export.
INTERNAL = ["___close", "__openat"]
# Exports that are functions of tools/libc-calls.c rather than stubs: bionic 9's open.cpp and close.cpp, which make their
# system calls through __openat and ___close. tools/build-libc.sh compiles it and links it with libc.S.
CALLS = {"open", "open64", "__open_2", "openat", "openat64", "__openat_2", "creat", "creat64", "close"}
# What each goes on to: the core's function of the system call's own name (its GOT entry's import), so that no name an app
# could not find on Android -- dlsym("___close") is NULL there -- becomes the core's.
TARGET = {"___close": "close", "__openat": "openat"}
PAD = {
    "x86_64": "    .rept 32\n    nop\n    .endr\n",
    "arm64-v8a": "    .rept 8\n    nop\n    .endr\n",
    "armeabi-v7a": "    .rept 16\n    nop\n    .endr\n",
    "x86": "    .rept 32\n    nop\n    .endr\n",
}


def stub_text(abi, name, local=False):
    """`name`'s stub: STUB's, padded at its start where it is HOOKABLE, hidden where it is INTERNAL, on to its TARGET."""
    s = STUB[abi] % {"n": name}
    if name in TARGET:
        s = s.replace("__megler_%s" % name, "__megler_%s" % TARGET[name])
    if local:
        # (Global and hidden: tools/libc-calls.c calls it, and the linker makes a hidden symbol local in the library -- in
        # its .symtab, not among its exports -- as bionic's own build has it.)
        s = s.replace("    .globl %s\n" % name, "    .globl %s\n    .hidden %s\n" % (name, name))
    if name in HOOKABLE:
        label = "%s:\n" % name
        s = s.replace(label, label + PAD[abi], 1)
    return s


HEAD = {
    "x86_64": "    .text\n",
    "arm64-v8a": "    .text\n",
    "armeabi-v7a": "    .syntax unified\n    .thumb\n    .text\n",
    "x86": "    .text\n    .p2align 4\n    .hidden __megler_pc_ecx\n    .type __megler_pc_ecx, @function\n__megler_pc_ecx:\n"
           "    movl (%esp), %ecx\n    retl\n    .size __megler_pc_ecx, . - __megler_pc_ecx\n",
}


# Megler's linker, /system/bin/linker (linker64 on the 64-bit ABIs): `python tools/libc-so.py ABI linker OUT_DIR` writes
# linker.S and linker.map, which tools/build-libc.sh links with tools/linker-calls.c. Android's linker is a file mapped from
# itself; its .symtab names its own functions with the prefix __dl_, and protection code finds them there and hooks them
# inline: AppGuard (Ark ReCode's) looks in maps for /linker, reads the file, and hooks do_dlopen (dlsym_impl and the
# linker's __openat, read and __mmap2 it looks for too). Here those functions are this file's, each where its .symtab says,
# hookable as libc.so's internals are (a pad of nops first), and each goes on to what the core does for it.
#
# The linker's internals that go straight to the core's function of the same work (local, hidden): (symbol, core import).
LINKER_SYSCALLS = {
    32: [("__dl___openat", "openat"), ("__dl_read", "read"), ("__dl___mmap2", "__mmap2")],
    64: [("__dl___openat", "openat"), ("__dl_read", "read"), ("__dl_mmap64", "mmap64")],
}
# Its internals that are tools/linker-calls.c's code (local, hidden): (symbol, the C function the entry jumps to).
LINKER_ENTRIES = [
    ("__dl__Z9do_dlopenPKciPK17android_dlextinfoPKv", "megler_linker_do_dlopen"),
    ("__dl__Z10dlsym_implPvPKcS1_PKv", "megler_linker_dlsym_impl"),
    # do_dlopen's failure guard (its sixth lambda, android::base::make_scope_guard's): run when a dlopen fails.
    ("__dl__ZZ9do_dlopenPKciPK17android_dlextinfoPKvENK3$_5clEv", "megler_linker_dlopen_failed"),
]
# Its exports, which libdl.so calls on Android 8 and later: tools/linker-calls.c's where the work goes through do_dlopen
# or dlsym_impl, else a jump to the core's function of that name.
LINKER_CALLS = ["__loader_dlopen", "__loader_android_dlopen_ext", "__loader_dlsym", "__loader_dlvsym"]
LINKER_EXPORTS = {
    32: ["__loader_dlclose", "__loader_dlerror", "__loader_dladdr", "__loader_dl_iterate_phdr", "__loader_dl_unwind_find_exidx",
         "__loader_android_get_application_target_sdk_version", "__loader_android_set_application_target_sdk_version",
         "__loader_android_get_exported_namespace", "__loader_android_update_LD_LIBRARY_PATH"],
    64: ["__loader_dlclose", "__loader_dlerror", "__loader_dladdr", "__loader_dl_iterate_phdr",
         "__loader_android_get_application_target_sdk_version", "__loader_android_set_application_target_sdk_version",
         "__loader_android_get_exported_namespace", "__loader_android_update_LD_LIBRARY_PATH"],
}
# The core's functions tools/linker-calls.c calls, each through a stub of its own (local, hidden, no pad): never through a
# PLT entry, which the loader would rewrite.
LINKER_CORE = ["__loader_android_dlopen_ext", "__loader_dlsym", "__loader_dlvsym"]
BRANCH = {"x86_64": "    jmp %s\n", "arm64-v8a": "    b %s\n", "armeabi-v7a": "    b.w %s\n", "x86": "    jmp %s\n"}


def named_stub(abi, name, target, local, pad):
    """A stub `name` jumping through the GOT entry of the core's `target`; hidden where `local`, padded where `pad`."""
    s = STUB[abi] % {"n": name}
    s = s.replace("__megler_%s" % name, "__megler_%s" % target)
    if local:
        s = s.replace("    .globl %s\n" % name, "    .globl %s\n    .hidden %s\n" % (name, name))
    if pad:
        s = s.replace("%s:\n" % name, "%s:\n%s" % (name, PAD[abi]), 1)
    return s


def entry_text(abi, name, target, hidden=True):
    """A hookable entry `name` (hidden, or exported): the pad, then a jump to the C code's `target`."""
    kind = "%function" if abi in ("arm64-v8a", "armeabi-v7a") else "@function"
    thumb = "    .thumb_func\n" if abi == "armeabi-v7a" else ""
    q = '"%s"' % name if "$" in name else name          # (a lambda's name has a '$', which the assembler takes quoted)
    vis = "    .hidden %s\n" % q if hidden else ""
    return ("    .globl %s\n%s    .type %s, %s\n    .p2align 2\n%s%s:\n%s%s    .size %s, . - %s\n" %
            (q, vis, q, kind, thumb, q, PAD[abi], BRANCH[abi] % target, q, q))


def linker_main(abi, out):
    bits = 64 if abi in ("arm64-v8a", "x86_64") else 32
    with open(out + "/linker.S", "w", newline="\n") as f:
        f.write("/* Made by tools/libc-so.py: Megler's linker (%s). */\n" % abi)
        f.write(HEAD[abi])
        for name, target in LINKER_SYSCALLS[bits]:
            f.write(named_stub(abi, name, target, True, True))
        for name, target in LINKER_ENTRIES:
            f.write(entry_text(abi, name, target))
        for name in LINKER_EXPORTS[bits]:
            f.write(named_stub(abi, name, name, False, False))
        for name in LINKER_CORE:
            f.write(named_stub(abi, "megler_core_" + name, name, True, False))
        f.write("    .p2align 12\n")
        f.write('    .section .note.GNU-stack, "", %progbits\n')
    with open(out + "/linker.map", "w", newline="\n") as f:
        f.write("{\n  global:\n")
        for name in sorted(LINKER_CALLS + LINKER_EXPORTS[bits]):
            f.write("    %s;\n" % name)
        f.write("  local:\n    *;\n};\n")
    print("linker for %s: %d internals, %d exports" % (abi, len(LINKER_SYSCALLS[bits]) + len(LINKER_ENTRIES),
                                                       len(LINKER_CALLS) + len(LINKER_EXPORTS[bits])))


# Megler's libart.so, /system/lib/libart.so (lib64 on the 64-bit ABIs): `python tools/libc-so.py ABI art OUT_DIR` writes
# art.S and art.map, which tools/build-libc.sh links with tools/libart-calls.cpp. Android's libart.so is the runtime: the
# JNI functions are its code and their tables its data, and protection code reads it as a file mapped where maps says --
# AppGuard (Ark ReCode's) finds art::DexFileLoader::OpenCommon, art::ArtDexFileLoader::Open, art::Runtime::instance_ and
# art::Runtime::IsVerificationEnabled among its dynamic symbols, calls abort() where one is missing, hooks the first two and
# reads the code of the last. Here (docs/ARCHITECTURE.md, "The system's libart.so"):
#
#   - a stub for each slot of the JNIEnv table (240) and the JavaVM table (8): the pad of nops a hook copies as it is,
#     then a jump through the core's table of its functions (one GOT entry, __megler_jni_env_core / __megler_jni_vm_core,
#     and the slot's word in it), in the middle of 192 KB of the library's code as before (jni/mg_jni.c: a hook asks
#     mprotect for a window around a function, lined up on as much as 64 KB);
#   - the two tables, in the library's RELRO as ART's (megler_art_env_table, megler_art_vm_table), each slot the stub's,
#     which the core points every JNIEnv and the JavaVM at once the library is loaded;
#   - ART's entry points as hookable entries (the pad, then a jump to tools/libart-calls.cpp's code), under Android 9's
#     names (ART_ENTRIES);
#   - Runtime::instance_, pointing at a Runtime object in the library's .bss, and Runtime::IsVerificationEnabled, written
#     here as ART's compiler writes it, reading verify_ where the object has it (RUNTIME_VERIFY).
ART_ENTRIES = [
    ("_ZN3art13DexFileLoader10OpenCommonEPKhjS2_jRKNSt3__112basic_stringIcNS3_11char_traitsIcEENS3_9allocatorIcEEEEjPKNS_"
     "10OatDexFileEbbPS9_NS3_10unique_ptrINS_16DexFileContainerENS3_14default_deleteISH_EEEEPNS0_12VerifyResultE",
     "megler_art_open_common"),
    ("_ZNK3art16ArtDexFileLoader4OpenEPKhjRKNSt3__112basic_stringIcNS3_11char_traitsIcEENS3_9allocatorIcEEEEjPKNS_10OatDexFileEbbPS9_",
     "megler_art_loader_open"),
]
# Where Runtime::verify_ is in the Runtime object (a byte, verifier::VerifyMode): an offset of Android 9's Runtime's order,
# past its first half kilobyte of fields. RUNTIME_SIZE: the object's size, of the same order as Android 9's.
RUNTIME_VERIFY = 0x2F8
RUNTIME_SIZE = 0x800
# Runtime::IsVerificationEnabled(): verify_ == kEnable || verify_ == kSoftFail, as ART 9 compiles it.
VERIFY_CODE = {
    "armeabi-v7a": "    ldrb.w r0, [r0, #%(v)d]\n    subs r0, #1\n    cmp r0, #1\n    ite ls\n    movls r0, #1\n    movhi r0, #0\n    bx lr\n",
    "arm64-v8a": "    ldrb w8, [x0, #%(v)d]\n    sub w8, w8, #1\n    cmp w8, #2\n    cset w0, lo\n    ret\n",
    "x86_64": "    movb %(v)d(%%rdi), %%al\n    decb %%al\n    cmpb $2, %%al\n    setb %%al\n    retq\n",
    "x86": "    movl 4(%%esp), %%eax\n    movb %(v)d(%%eax), %%al\n    decb %%al\n    cmpb $2, %%al\n    setb %%al\n    retl\n",
}
# The JNI stubs: a jump through slot `i` of the core's table whose address the GOT entry of __megler_<table> holds.
JNI_STUB = {
    "x86_64": "    movq __megler_%(t)s@GOTPCREL(%%rip), %%r11\n    jmpq *%(off)d(%%r11)\n",
    "arm64-v8a": "    adrp x16, :got:__megler_%(t)s\n    ldr x16, [x16, :got_lo12:__megler_%(t)s]\n    ldr x16, [x16, #%(off)d]\n    br x16\n",
    "armeabi-v7a": "    ldr r12, 1f\n0:  add r12, pc\n    ldr r12, [r12]\n    ldr.w r12, [r12, #%(off)d]\n    bx r12\n    .p2align 2\n"
                   "1:  .long __megler_%(t)s(GOT_PREL) - ((0b + 4) - 1b)\n",
    "x86": "    calll __megler_pc_ecx\n    addl $_GLOBAL_OFFSET_TABLE_, %%ecx\n    movl __megler_%(t)s@GOT(%%ecx), %%ecx\n    jmpl *%(off)d(%%ecx)\n",
}
JNI_ENV_SLOTS, JNI_VM_SLOTS = 240, 8


def art_name(name, bits):
    """`name` as the ABI mangles it: size_t is `j` (unsigned int) on the 32-bit ABIs, `m` (unsigned long) on the 64-bit ones."""
    if bits == 64:
        name = name.replace("EPKhjS2_j", "EPKhmS2_m").replace("4OpenEPKhj", "4OpenEPKhm")
    return name


def jni_stub_text(abi, name, table, index):
    kind = "%function" if abi in ("arm64-v8a", "armeabi-v7a") else "@function"
    thumb = "    .thumb_func\n" if abi == "armeabi-v7a" else ""
    word = 8 if abi in ("arm64-v8a", "x86_64") else 4
    body = JNI_STUB[abi] % {"t": table, "off": index * word}
    return ("    .globl %s\n    .hidden %s\n    .type %s, %s\n    .p2align 3\n%s%s:\n%s%s    .size %s, . - %s\n" %
            (name, name, name, kind, thumb, name, PAD[abi], body, name, name))


def art_main(abi, out):
    bits = 64 if abi in ("arm64-v8a", "x86_64") else 32
    word = ".quad" if bits == 64 else ".long"
    kind = "%function" if abi in ("arm64-v8a", "armeabi-v7a") else "@function"
    thumb = "    .thumb_func\n" if abi == "armeabi-v7a" else ""
    with open(out + "/art.S", "w", newline="\n") as f:
        f.write("/* Made by tools/libc-so.py: Megler's libart.so (%s). */\n" % abi)
        f.write(HEAD[abi])
        # 64 KB of the library's code before the stubs and after them: a hook's window around a JNI function is the library's.
        f.write("    .p2align 12\n    .space 65536\n")
        for i in range(JNI_ENV_SLOTS):
            f.write(jni_stub_text(abi, "megler_jni_env_%d" % i, "jni_env_core", i))
        for i in range(JNI_VM_SLOTS):
            f.write(jni_stub_text(abi, "megler_jni_vm_%d" % i, "jni_vm_core", i))
        f.write("    .p2align 12\n    .space 65536\n")
        for name, target in ART_ENTRIES:
            f.write(entry_text(abi, art_name(name, bits), target, hidden=False))
        f.write("    .globl _ZNK3art7Runtime21IsVerificationEnabledEv\n    .type _ZNK3art7Runtime21IsVerificationEnabledEv, %s\n"
                "    .p2align 3\n%s_ZNK3art7Runtime21IsVerificationEnabledEv:\n%s"
                "    .size _ZNK3art7Runtime21IsVerificationEnabledEv, . - _ZNK3art7Runtime21IsVerificationEnabledEv\n" %
                (kind, thumb, VERIFY_CODE[abi] % {"v": RUNTIME_VERIFY}))
        for name in ("art_open_common",):
            f.write(named_stub(abi, "megler_core_" + name, name, True, False))
        f.write("    .p2align 12\n")
        # The tables, in the RELRO: the stubs' addresses (on 32-bit ARM with their Thumb bit, as a pointer to one has it).
        f.write('    .section .data.rel.ro, "aw"\n    .p2align 3\n')
        for table, count, prefix in (("megler_art_env_table", JNI_ENV_SLOTS, "megler_jni_env_"),
                                     ("megler_art_vm_table", JNI_VM_SLOTS, "megler_jni_vm_")):
            f.write("    .globl %s\n    .hidden %s\n    .type %s, %%object\n%s:\n" % (table, table, table, table))
            for i in range(count):
                f.write("    %s %s%d\n" % (word, prefix, i))
            f.write("    .size %s, . - %s\n" % (table, table))
        # Runtime::instance_ and the Runtime object it points at.
        f.write("    .data\n    .p2align 3\n    .globl _ZN3art7Runtime9instance_E\n    .type _ZN3art7Runtime9instance_E, %%object\n"
                "_ZN3art7Runtime9instance_E:\n    %s megler_art_runtime\n    .size _ZN3art7Runtime9instance_E, %d\n" % (word, bits // 8))
        f.write("    .bss\n    .p2align 4\n    .globl megler_art_runtime\n    .hidden megler_art_runtime\n"
                "    .type megler_art_runtime, %%object\nmegler_art_runtime:\n    .space %d\n    .size megler_art_runtime, %d\n" %
                (RUNTIME_SIZE, RUNTIME_SIZE))
        f.write('    .section .note.GNU-stack, "", %progbits\n')
    with open(out + "/art.map", "w", newline="\n") as f:
        f.write("{\n  global:\n")
        for name in sorted([art_name(n, bits) for n, t in ART_ENTRIES] + ["_ZNK3art7Runtime21IsVerificationEnabledEv", "_ZN3art7Runtime9instance_E"]):
            f.write("    %s;\n" % name)
        f.write("  local:\n    *;\n};\n")
    print("libart.so for %s: %d JNI stubs, %d of ART's entry points" % (abi, JNI_ENV_SLOTS + JNI_VM_SLOTS, len(ART_ENTRIES) + 2))


def main():
    if sys.argv[2] == "art":
        art_main(sys.argv[1], sys.argv[3])
        return
    if sys.argv[2] == "linker":
        linker_main(sys.argv[1], sys.argv[3])
        return
    abi, stub, out = sys.argv[1], sys.argv[2], sys.argv[3]
    exports = elf_exports(stub)
    funcs = sorted({n for n, t, v in exports if t == "FUNC"})
    by_version = {}
    for n, t, v in exports:
        if t == "FUNC":
            by_version.setdefault(v, set()).add(n)
    with open(out + "/libc.S", "w", newline="\n") as f:
        f.write("/* Made by tools/libc-so.py from the NDK's libc.so of API level 28 (%s): %d functions. */\n" % (abi, len(funcs)))
        f.write(HEAD[abi])
        for n in funcs:
            if n not in CALLS:
                f.write(stub_text(abi, n))
        for n in INTERNAL:
            if n not in funcs:
                f.write(stub_text(abi, n, local=True))
        # The code to the end of its last page: the linker pads an executable segment's last page with traps in the file,
        # which the loader, reading a segment's own bytes and zeroing the rest of its pages, would not have in memory.
        # Padded here, they are the segment's, and its pages in memory are the file's whole.
        f.write("    .p2align 12\n")
        f.write('    .section .note.GNU-stack, "", %progbits\n')
    order = ["LIBC", "LIBC_N", "LIBC_O", "LIBC_P", "LIBC_DEPRECATED"]
    order += sorted(v for v in by_version if v not in order)
    with open(out + "/libc.map", "w", newline="\n") as f:
        prev = None
        for v in order:
            names = sorted(by_version.get(v, ()))
            if not names and v != "LIBC":
                continue
            f.write("%s {\n  global:\n" % v)
            for n in names:
                f.write("    %s;\n" % n)
            if v == "LIBC":
                f.write("  local:\n    *;\n")
            f.write("}%s;\n" % (" " + prev if prev else ""))
            prev = v
    print("libc.so for %s: %d functions in %d versions (%s); %d data objects left to the core" % (
        abi, len(funcs), len([v for v in order if by_version.get(v)]), ", ".join(v for v in order if by_version.get(v)),
        len([1 for n, t, v in exports if t == "OBJECT"])))


main()
