#!/usr/bin/env python3
"""
Checks the virtual x18's rewriting of an arm64-v8a library (core/src/arm64/mg_x18_arm64.c) word by word, against the file.

    MG_TESTS_LOAD_VIRTUAL_X18=1 MG_TESTS_LOAD_NO_INIT=1 MG_TESTS_LOAD_CODE_DUMP=<prefix> \
        qemu-aarch64 mg_tests --load <dir> <library>          (build/tests-arm64/mg_tests)
    python tools/x18-verify.py <library file> <prefix> [--trials N] [--only HEX,...] [--limit N] [--symbols]

The dump is the library as the loader left it before its constructors: <prefix>.image (its base to its end),
<prefix>.island0/1 (its islands), <prefix>.txt (their addresses, and where the pieces find the thread block).

What it checks:
  1. every instruction of the code sections that names x18 or w18 (capstone's reading, not the rewriter's) is changed
     in the image -- none is left touching the real x18;
  2. every changed word of the code sections is a branch into an island, or udf #0xa7 (a br x18 by trap), or a patch
     of the walk's own (svc, mrs of CTR_EL0 or TPIDR_EL0), and every word that names x18 among them is a site;
  3. each changed word that branches into an island is run under unicorn from that word -- the file's code with x18 a
     real register, and the image's with the real x18 a TEB-like value and x18 in the slot of the thread block -- from
     the same random registers, flags, vector registers and memory, until the image's run is back in the library's code;
     the file's run must get there too, in at most 24 instructions, and leave the same registers, flags, vectors,
     memory (at and above the final sp) and x18 (the slot's word), the real x18 untouched. br, blr and ret x18 are tried
     with x18 each target the piece names and one it does not (the trap, udf #0xa7, sends the thread to the slot's value
     as mg_patch_x18_fault does).

Exit status 0 when nothing differs. Needs capstone, unicorn 2, numpy, pyelftools.
"""
import argparse
import random
import struct
import sys
import time

import capstone
import numpy as np
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UcError, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_MEM_UNMAPPED, UC_HOOK_MEM_WRITE
from unicorn import UC_PROT_ALL
from unicorn import arm64_const as R

PAGE = 0x1000
SLOT = 13 * 8                      # MG_TCB_X18
UDF_BR18 = 0x000000A7
SCRATCH = 0x0000_5000_0000_0000    # registers' pointer-like values, memory made on demand
SCRATCH_SPAN = 1 << 24
STACK = 0x0000_6000_0000_0000      # sp at STACK, 64 KB each side
TCB = 0x0000_6100_0000_0000        # TPIDR_EL0 (and the thread block behind it)
TEB = 0x0000_6200_0000_0000        # the real x18 in the image's run
MAX_STEPS = 24


def u32s(b):
    return np.frombuffer(b, dtype='<u4')


class Lib:
    def __init__(self, path, prefix):
        self.elf = ELFFile(open(path, 'rb'))
        self.file = open(path, 'rb').read()
        meta = {}
        for line in open(prefix + '.txt'):
            k, *v = line.split()
            meta[k] = v
        self.base, self.span = int(meta['base'][0], 16), int(meta['base'][1], 16)
        self.where, self.offset = int(meta['tp'][0]), int(meta['tp'][1])
        self.image = bytearray(open(prefix + '.image', 'rb').read())
        self.islands = []
        for k in (0, 1):
            if 'island%d' % k in meta:
                at, n = int(meta['island%d' % k][0], 16), int(meta['island%d' % k][1], 16)
                self.islands.append((at, open('%s.island%d' % (prefix, k), 'rb').read()[:n]))
        self.code = []
        for s in self.elf.iter_sections():
            if s['sh_flags'] & 4 and s['sh_type'] == 'SHT_PROGBITS':
                self.code.append((s.name, s['sh_addr'], s['sh_size'], s['sh_offset']))
        # The file's code, where the image has the patched code: the image otherwise (data relocated alike).
        self.orig = bytearray(self.image)
        for name, va, size, off in self.code:
            self.orig[va:va + size] = self.file[off:off + size]
        self.syms = []
        for s in self.elf.iter_sections():
            if s['sh_type'] in ('SHT_DYNSYM', 'SHT_SYMTAB'):
                for y in s.iter_symbols():
                    if y['st_info']['type'] == 'STT_FUNC' and y['st_value']:
                        self.syms.append((y['st_value'], y['st_size'], y.name))
        self.syms.sort()

    def in_island(self, a):
        return any(at <= a < at + len(b) for at, b in self.islands)

    def island_word(self, a):
        for at, b in self.islands:
            if at <= a < at + len(b):
                return struct.unpack_from('<I', b, a - at)[0]
        return None

    def sym(self, va):
        import bisect
        i = bisect.bisect_right(self.syms, (va, 1 << 62, '')) - 1
        if i < 0:
            return '?'
        a, sz, n = self.syms[i]
        return '%s+0x%x%s' % (n, va - a, '' if va < a + sz else '(past its size)')


def names_x18(cs, w, at):
    try:
        ins = next(cs.disasm(struct.pack('<I', w), at, 1))
    except StopIteration:
        return None
    if 'x18' in ins.op_str.replace('x180', '') or 'w18' in ins.op_str:
        # (op_str: "x18" or "w18" as a register, never a number: capstone prints immediates with '#'.)
        import re
        if re.search(r'(?<![#\w])[xw]18\b', ins.op_str):
            return ins
    return None


def quick18_mask(words):
    return (((words & 31) == 18) | (((words >> 5) & 31) == 18) | (((words >> 10) & 31) == 18) | (((words >> 16) & 31) == 18))


class Emu:
    """One unicorn with an image of the library at its base, the islands, and memory made on demand."""

    def __init__(self, lib, image, with_islands):
        self.lib = lib
        uc = self.uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        try:
            from unicorn.unicorn_const import UC_CTL_CPU_MODEL  # noqa
            uc.ctl_set_cpu_model(R.UC_CPU_ARM64_MAX)
        except Exception:
            pass
        size = (lib.span + PAGE - 1) & ~(PAGE - 1)
        uc.mem_map(lib.base, size, UC_PROT_ALL)
        uc.mem_write(lib.base, bytes(image[:size]))
        self.fixed = [(lib.base, lib.base + size)]
        if with_islands:
            for at, b in lib.islands:
                lo, hi = at & ~(PAGE - 1), (at + len(b) + PAGE - 1) & ~(PAGE - 1)
                if lo < lib.base + size and hi > lib.base:
                    raise SystemExit('an island inside the image: not expected')
                uc.mem_map(lo, hi - lo, UC_PROT_ALL)
                uc.mem_write(at, b)
                self.fixed.append((lo, hi))
        uc.mem_map(STACK - 0x10000, 0x20000, UC_PROT_ALL)
        uc.mem_map(TCB - 0x10000, 0x20000, UC_PROT_ALL)
        uc.reg_write(R.UC_ARM64_REG_CPACR_EL1, 0x300000)
        self.made = []
        self.made_set = set()
        self.writes = []
        uc.hook_add(UC_HOOK_MEM_UNMAPPED, self.on_unmapped)
        uc.hook_add(UC_HOOK_MEM_WRITE, self.on_write)
        uc.hook_add(UC_HOOK_CODE, self.on_code)
        self.stop_at = None
        self.steps = 0

    def on_unmapped(self, uc, access, address, size, value, data):
        if not (0x10000 <= address < (1 << 48) - 2 * PAGE):
            return False
        try:
            for page in sorted({address & ~(PAGE - 1), (address + size - 1) & ~(PAGE - 1)}):
                if page in self.made_set:
                    continue
                uc.mem_map(page, PAGE, UC_PROT_ALL)
                uc.mem_write(page, fill(page))
                self.made.append(page)
                self.made_set.add(page)
        except UcError as e:
            print('  (memory at %x not made: %s)' % (address, e))
            return False
        return True

    def on_write(self, uc, access, address, size, value, data):
        try:
            old = bytes(uc.mem_read(address, size))
        except UcError:
            old = None
        self.writes.append((address, size, old))

    def on_code(self, uc, address, size, data):
        self.steps += 1
        if self.mode == 'new':
            if self.steps > 1 and self.lib.base <= address < self.lib.base + self.lib.span:
                self.final_pc = address
                uc.emu_stop()
            elif self.steps > 400:
                self.final_pc = None
                uc.emu_stop()
        else:
            if self.steps > 1 and address == self.stop_at:
                self.final_pc = address
                uc.emu_stop()
            elif self.steps > MAX_STEPS:
                self.final_pc = None
                uc.emu_stop()

    def reset(self):
        uc = self.uc
        for address, size, old in reversed(self.writes):
            if old is not None and any(lo <= address < hi for lo, hi in self.fixed):
                uc.mem_write(address, old)
        self.writes = []
        for p in self.made:
            uc.mem_unmap(p, PAGE)
        self.made = []
        self.made_set = set()

    def run(self, start, state, x18_real, mode, stop_at=None):
        uc = self.uc
        self.mode = mode
        self.stop_at = stop_at
        self.steps = 0
        self.final_pc = None
        regs, nzcv, vecs, stack, tcb = state
        for i in range(31):
            uc.reg_write(R.UC_ARM64_REG_X0 + i if i < 29 else (R.UC_ARM64_REG_X29 if i == 29 else R.UC_ARM64_REG_X30), regs[i])
        uc.reg_write(R.UC_ARM64_REG_X18, x18_real)
        uc.reg_write(R.UC_ARM64_REG_SP, STACK)
        uc.reg_write(R.UC_ARM64_REG_NZCV, nzcv)
        for i in range(32):
            uc.reg_write(R.UC_ARM64_REG_Q0 + i, vecs[i])
        uc.mem_write(STACK - 0x10000, stack)
        uc.mem_write(TCB - 0x10000, tcb)
        uc.reg_write(R.UC_ARM64_REG_TPIDR_EL0, TCB)
        err = None
        pc = start
        for _ in range(4):
            try:
                uc.emu_start(pc, 0xFFFFFFFFFFFFFFFC)
                break
            except UcError as e:
                pc = uc.reg_read(R.UC_ARM64_REG_PC)
                w = None
                try:
                    w = struct.unpack('<I', uc.mem_read(pc, 4))[0]
                except UcError:
                    pass
                if mode == 'new' and w == UDF_BR18:
                    pc = self.read_slot()
                    if self.lib.base <= pc < self.lib.base + self.lib.span:
                        self.final_pc = pc
                        break
                    continue
                err = '%s at %x' % (e, pc)
                break
        out = self.snapshot()
        out['err'] = err
        out['pc'] = self.final_pc
        return out

    def thread_block(self):
        if self.lib.where == 0:
            return struct.unpack('<Q', self.uc.mem_read(TCB + self.lib.offset, 8))[0]
        return TCB

    def read_slot(self):
        return struct.unpack('<Q', self.uc.mem_read(self.thread_block() + SLOT, 8))[0]

    def snapshot(self):
        uc = self.uc
        s = {}
        s['x'] = [uc.reg_read(R.UC_ARM64_REG_X0 + i if i < 29 else (R.UC_ARM64_REG_X29 if i == 29 else R.UC_ARM64_REG_X30)) for i in range(31)]
        s['sp'] = uc.reg_read(R.UC_ARM64_REG_SP)
        s['nzcv'] = uc.reg_read(R.UC_ARM64_REG_NZCV) & 0xF0000000
        s['q'] = [uc.reg_read(R.UC_ARM64_REG_Q0 + i) for i in range(32)]
        s['slot'] = self.read_slot()
        mem = {}
        for address, size, old in self.writes:
            for a in range(address, address + size):
                try:
                    mem[a] = uc.mem_read(a, 1)[0]
                except UcError:
                    pass
        s['mem'] = mem
        return s


def fill(page):
    """A page of memory made on demand: words that are themselves pointers into the scratch window, the same each time."""
    rnd = random.Random(page)
    return b''.join(struct.pack('<Q', SCRATCH + (rnd.getrandbits(24) & ~7)) for _ in range(PAGE // 8))


def make_state(rnd, x18, lib):
    regs = []
    for i in range(31):
        k = rnd.random()
        if k < 0.85:
            regs.append(SCRATCH + (rnd.getrandbits(24) & ~7))
        elif k < 0.95:
            regs.append(rnd.getrandbits(6))
        else:
            regs.append(rnd.getrandbits(64))
    nzcv = rnd.getrandbits(4) << 28
    vecs = [rnd.getrandbits(128) for _ in range(32)]
    stack = rnd.randbytes(0x20000)
    tcb = bytearray(rnd.randbytes(0x20000))
    # The thread block: TPIDR_EL0 itself (where 1), or a word at TPIDR_EL0 + offset pointing at it (where 0).
    block = TCB + 0x8000 if lib.where == 0 else TCB
    if lib.where == 0:
        struct.pack_into('<Q', tcb, 0x10000 + lib.offset, block)
    struct.pack_into('<Q', tcb, block - (TCB - 0x10000) + SLOT, x18)
    return regs, nzcv, vecs, stack, bytes(tcb)


def compare(a, b, x18_was):
    d = []
    if a['err'] or b['err']:
        return ['fault: file %s, image %s' % (a['err'], b['err'])] if bool(a['err']) != bool(b['err']) else None
    if a['pc'] != b['pc']:
        return ['pc: file %s, image %s' % (hex(a['pc']) if a['pc'] else None, hex(b['pc']) if b['pc'] else None)]
    for i in range(31):
        if i == 18:
            continue
        if a['x'][i] != b['x'][i]:
            d.append('x%d: file %x, image %x' % (i, a['x'][i], b['x'][i]))
    if a['x'][18] != b['slot']:
        d.append('x18: file %x, image slot %x' % (a['x'][18], b['slot']))
    if b['x'][18] != TEB:
        d.append('real x18 changed: %x' % b['x'][18])
    if a['sp'] != b['sp']:
        d.append('sp: file %x, image %x' % (a['sp'], b['sp']))
    if a['nzcv'] != b['nzcv']:
        d.append('nzcv: file %x, image %x' % (a['nzcv'], b['nzcv']))
    for i in range(32):
        if a['q'][i] != b['q'][i]:
            d.append('q%d differs' % i)
    floor = a['sp']
    keys = set(a['mem']) | set(b['mem'])
    bad = []
    for k in sorted(keys):
        if TCB - 0x10000 <= k < TCB + 0x10000:
            continue
        if STACK - 0x10000 <= k < floor:
            continue
        if a['mem'].get(k) != b['mem'].get(k):
            bad.append(k)
    if bad:
        d.append('memory differs at %d bytes from %x' % (len(bad), bad[0]))
    return d


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('library')
    ap.add_argument('prefix')
    ap.add_argument('--trials', type=int, default=4)
    ap.add_argument('--only', default='')
    ap.add_argument('--limit', type=int, default=0)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--show', type=int, default=40)
    ap.add_argument('--faults', action='store_true', help='say the trials that faulted in both runs')
    args = ap.parse_args()
    lib = Lib(args.library, args.prefix)
    cs = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    t0 = time.time()
    problems = 0
    sites = []          # changed words that branch into an island
    traps = []
    other = []
    missed = []
    for name, va, size, off in lib.code:
        fw = u32s(bytes(lib.orig[va:va + size - size % 4]))
        iw = u32s(bytes(lib.image[va:va + size - size % 4]))
        changed = np.nonzero(fw != iw)[0]
        cand = np.nonzero(quick18_mask(fw))[0]
        changed_set = set(changed.tolist())
        n18 = 0
        for i in cand.tolist():
            at = va + 4 * i
            ins = names_x18(cs, int(fw[i]), at)
            if ins is None:
                continue
            n18 += 1
            if i not in changed_set:
                missed.append((at, '%s %s' % (ins.mnemonic, ins.op_str)))
        for i in changed.tolist():
            at = va + 4 * i
            w, f = int(iw[i]), int(fw[i])
            if (w & 0xFC000000) == 0x14000000:
                to = lib.base + at + (((w & 0x03FFFFFF) ^ 0x02000000) - 0x02000000) * 4
                if lib.in_island(to):
                    sites.append((at, f, to))
                    continue
            if w == UDF_BR18:
                traps.append((at, f))
                continue
            other.append((at, f, w))
        print('%s: %d words name x18 (capstone), %d changed: %d branches into an island, %d traps, %d others' %
              (name, n18, len(changed), sum(1 for s in sites if va <= s[0] < va + size), sum(1 for t in traps if va <= t[0] < va + size),
               sum(1 for o in other if va <= o[0] < va + size)))
    for at, text in missed[:args.show]:
        print('  NOT REWRITTEN +%x %s  (%s)' % (at, text, lib.sym(at)))
    problems += len(missed)
    def is_walks(f):
        return f == 0xD4000001 or (f & ~31) in (0xD53B0020, 0xD53BD040, 0xD51BD040)
    odd = [o for o in other if not is_walks(o[1])]
    for at, f, w in odd[:args.show]:
        print('  CHANGED, NOT A BRANCH TO AN ISLAND +%x %08x -> %08x  (%s)' % (at, f, w, lib.sym(at)))
    problems += len(odd)
    only = set(int(x, 16) for x in args.only.split(',') if x)
    # (The walk's own patch of an access of TPIDR_EL0 is not the virtual x18's: where the guest's thread pointer is not
    #  TPIDR_EL0 itself -- the POSIX host's tests -- it reads the guest's block, which these runs do not model.)
    tp_own = [s for s in sites if (s[1] & ~31) in (0xD53BD040, 0xD51BD040)]
    sites = [s for s in sites if (s[1] & ~31) not in (0xD53BD040, 0xD51BD040)]
    print('%d accesses of TPIDR_EL0 the walk patched, not run' % len(tp_own))
    todo = [s for s in sites if not only or s[0] in only]
    if args.limit:
        todo = todo[:args.limit]
    print('running %d pieces, %d trials each ...' % (len(todo), args.trials))
    old = Emu(lib, lib.orig, False)
    new = Emu(lib, lib.image, True)
    rnd = random.Random(args.seed)
    bad_sites = 0
    inconclusive = 0
    shown = 0
    for n, (at, f, to) in enumerate(todo):
        start = lib.base + at
        ins = next(cs.disasm(struct.pack('<I', f), start, 1), None)
        text = '%s %s' % (ins.mnemonic, ins.op_str) if ins else '%08x' % f
        # Values for x18: zero, pointer-like, any; for an indirect branch the targets its piece names, and one it does not.
        values = [SCRATCH + (rnd.getrandbits(24) & ~7), SCRATCH + (rnd.getrandbits(24) & ~7), rnd.getrandbits(64)]
        if (f & 0x7E000000) in (0x34000000, 0x36000000) and (f & 31) == 18:
            values[0] = 0                                   # (cbz, cbnz, tbz, tbnz of x18: both ways)
        indirect = (f & 0xFFFFFC1F) in (0xD61F0000, 0xD63F0000, 0xD65F0000) and ((f >> 5) & 31) == 18
        if indirect:
            values = []
            a = to
            while lib.in_island(a) and len(values) < 8:
                w = lib.island_word(a)
                if (w & 0xFC000000) == 0x14000000:
                    t = a + (((w & 0x03FFFFFF) ^ 0x02000000) - 0x02000000) * 4
                    if lib.base <= t < lib.base + lib.span and t not in values:
                        values.append(t)
                    if w == 0x14000000 or len(values) > 6:
                        pass
                if w == 0xD61F0200 or (len(values) and a - to > 4 * 300):
                    break
                a += 4
            values = values[:6] + [start + 0x40]
        while len(values) < args.trials:
            values.append(SCRATCH + (rnd.getrandbits(24) & ~7) if rnd.random() < 0.5 else rnd.getrandbits(64))
        diffs = None
        values = values[:max(args.trials, len(values) if indirect else 0)]
        tries = 0
        while values and tries < 4 * len(values) + 8:
            tries += 1
            x18 = values[0]
            state = make_state(rnd, x18, lib)
            b = new.run(start, state, TEB, 'new')
            if b['pc'] is None and not b['err']:
                diffs = ['the image never came back to the library (400 steps)']
                new.reset()
                break
            a = old.run(start, state, x18, 'old', stop_at=b['pc'])
            d = compare(a, b, x18)
            old.reset()
            new.reset()
            if d is None:
                inconclusive += 1
                if args.faults and shown < args.show:
                    shown += 1
                    print('  (both faulted) +%x %s: file %s, image %s' % (at, text, a['err'], b['err']))
                if not indirect:
                    values[0] = SCRATCH + (rnd.getrandbits(24) & ~7)
                continue
            values.pop(0)
            if d:
                diffs = ['x18 %x: ' % x18 + '; '.join(d[:6])]
                break
        if diffs:
            bad_sites += 1
            if shown < args.show:
                shown += 1
                print('  DIFFERS +%x %s  (%s): %s' % (at, text, lib.sym(at), diffs[0]))
        if n and n % 2000 == 0:
            print('  ... %d pieces, %d differ, %.0f s' % (n, bad_sites, time.time() - t0), flush=True)
    problems += bad_sites
    print('pieces run: %d, differing: %d, trials that faulted in both (not counted): %d; words left naming x18: %d; other changes: %d; %.0f s' %
          (len(todo), bad_sites, inconclusive, len(missed), len(odd), time.time() - t0))
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
