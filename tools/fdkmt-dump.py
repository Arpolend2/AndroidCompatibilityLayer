r"""Reads the command buffers Mesa's D3DKMT core dumps (drivers/mesa-arm32/src/src/fdkmt/fd_kmt.c): the bring-up journal's
fdkmt-submit-<n>.bin (the first submits on a GPU never verified, written before the kernel had them), a hung GPU's
fdkmt_hang_<n>.bin (FDKMT_DUMP_HANG=1) and FDKMT_DUMP_SUBMITS' fdkmt_sub.bin -- blocks of
{ u32 'IBDP', u32 fence, u64 GPU address, u32 dwords, u32 level (1 an IB1, 2 an IB2 it calls), dwords... } and a list of
the buffers alive, { u32 'BOLS', u32 n, n x { u64 GPU address, u64 size } }.

    python tools/fdkmt-dump.py FILE [--gen 4|5] [--registers DIR] [--raw]

Each IB as PM4 packets: type 0 and type 3 for an a3xx or a4xx (the Adreno 430's), type 4 and type 7 for an a5xx (the
generation is guessed from the first IB's packets where --gen does not say it), with the register and opcode names of
Mesa's freedreno XML (src/freedreno/registers/adreno: a4xx.xml or a5xx.xml, adreno_pm4.xml) from a Mesa clone
(MEGLER_MESA_WORK\third_party\mesa, build\mesa by default; --registers names another); and each GPU address a packet
holds that falls in no buffer alive is marked, as a fault would be.
"""
import argparse
import os
import struct
import sys
import xml.etree.ElementTree as ET


def tag(e):
    return e.tag.split("}")[-1]


def takes(var, gen):
    """Whether an XML value's variants ("A4XX", "A3XX-A4XX", "A5XX-") take in generation `gen`."""
    if not var:
        return True
    for part in var.split(","):
        part = part.strip()
        lo, dash, hi = part.partition("-")
        if not lo.startswith("A") or not lo.endswith("XX"):
            return True
        g = lambda x: int(x[1:-2])
        if not dash and g(lo) == gen:
            return True
        if dash and g(lo) <= gen and (not hi or gen <= g(hi)):
            return True
    return False


class Names:
    def __init__(self, folder, gen):
        self.regs, self.ops = {}, {}
        if not folder or not os.path.isdir(folder):
            return
        xml = os.path.join(folder, "a%dxx.xml" % gen)
        if os.path.exists(xml):
            root = ET.parse(xml).getroot()
            for d in root.iter():
                if tag(d) == "domain" and d.get("name") == "A%dXX" % gen:
                    self.walk(d, 0)
        pm4 = os.path.join(folder, "adreno_pm4.xml")
        if os.path.exists(pm4):
            for e in ET.parse(pm4).getroot().iter():
                if tag(e) == "enum" and e.get("name") == "adreno_pm4_type3_packets":
                    for v in e:
                        if tag(v) == "value" and takes(v.get("variants"), gen):
                            self.ops.setdefault(int(v.get("value"), 0), v.get("name"))

    def walk(self, node, base):
        for e in node:
            t = tag(e)
            if t in ("reg32", "reg64"):
                off = base + int(e.get("offset"), 0)
                self.regs.setdefault(off, e.get("name"))
                if t == "reg64":
                    self.regs.setdefault(off + 1, e.get("name") + "_HI")
            elif t == "array":
                off = base + int(e.get("offset"), 0)
                stride = int(e.get("stride", "1"), 0)
                for i in range(int(e.get("length", "1"), 0)):
                    for r in e:
                        if tag(r) in ("reg32", "reg64"):
                            n = "%s[%d]%s" % (e.get("name"), i, "" if r.get("name") in ("REG", None) else "." + r.get("name"))
                            self.regs.setdefault(off + i * stride + int(r.get("offset"), 0), n)

    def reg(self, off):
        return self.regs.get(off, "REG_0x%04x" % off)

    def op(self, op):
        return self.ops.get(op, "OP_0x%02x" % op)


def read(path):
    data = open(path, "rb").read()
    ibs, bos = [], []
    at = 0
    while at + 8 <= len(data):
        magic = struct.unpack_from("<I", data, at)[0]
        if magic == 0x50444249 and at + 24 <= len(data):
            _, fence, lo, hi, dw, level = struct.unpack_from("<6I", data, at)
            at += 24
            ibs.append(dict(fence=fence, iova=lo | hi << 32, level=level,
                            words=struct.unpack_from("<%dI" % dw, data, at) if at + dw * 4 <= len(data) else ()))
            at += dw * 4
        elif magic == 0x534C4F42:
            n = struct.unpack_from("<I", data, at + 4)[0]
            at += 8
            for _ in range(n):
                if at + 16 > len(data):
                    break
                bos.append(struct.unpack_from("<QQ", data, at))
                at += 16
        else:
            print("(%s: an unknown block at %d: the file ends there for this reader)" % (path, at))
            break
    return ibs, bos


def guess_gen(ibs):
    for ib in ibs:
        for w in ib["words"][:64]:
            if w >> 28 in (4, 7):
                return 5
            if w >> 30 in (0, 3) and w:
                return 4
    return 4


def in_bo(bos, addr):
    return any(base <= addr < base + size for base, size in bos)


def decode(ib, gen, names, bos, raw):
    w = ib["words"]
    out = []
    i = 0
    if raw:
        for k in range(0, len(w), 8):
            out.append("  %5d  " % k + " ".join("%08x" % x for x in w[k:k + 8]))
        return out
    while i < len(w):
        h = w[i]
        if gen >= 5:
            if h >> 28 == 4:
                cnt, reg = h & 0x7F, (h >> 8) & 0x3FFFF
                for k, v in enumerate(w[i + 1:i + 1 + cnt]):
                    out.append("  %5d  %s = 0x%08x" % (i + 1 + k, names.reg(reg + k), v))
                i += 1 + cnt
            elif h >> 28 == 7:
                cnt, op = h & 0x3FFF, (h >> 16) & 0x7F
                vals = w[i + 1:i + 1 + cnt]
                out.append("  %5d  %s (%d): %s%s" % (i, names.op(op), cnt, " ".join("%08x" % v for v in vals[:24]),
                                                    " ..." if cnt > 24 else ""))
                i += 1 + cnt
            else:
                out.append("  %5d  ?? 0x%08x" % (i, h))
                i += 1
            continue
        kind = h >> 30
        if kind == 0:
            cnt, reg = ((h >> 16) & 0x3FFF) + 1, h & 0x7FFF
            for k, v in enumerate(w[i + 1:i + 1 + cnt]):
                out.append("  %5d  %s = 0x%08x" % (i + 1 + k, names.reg(reg + k), v))
            i += 1 + cnt
        elif kind == 3:
            cnt, op = ((h >> 16) & 0x3FFF) + 1, (h >> 8) & 0xFF
            vals = w[i + 1:i + 1 + cnt]
            note = ""
            if op in (0x3F, 0x37) and vals:
                note = "   <- calls 0x%08x, %d dwords%s" % (vals[0], vals[1] & 0xFFFFF if len(vals) > 1 else 0,
                                                            "" if in_bo(bos, vals[0]) else " -- IN NO BUFFER ALIVE")
            out.append("  %5d  %s (%d): %s%s%s" % (i, names.op(op), cnt, " ".join("%08x" % v for v in vals[:24]),
                                                  " ..." if cnt > 24 else "", note))
            i += 1 + cnt
        elif kind == 2:
            out.append("  %5d  NOP (type 2)" % i)
            i += 1
        else:
            out.append("  %5d  type 1: 0x%08x" % (i, h))
            i += 3
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("file")
    ap.add_argument("--gen", type=int, choices=(3, 4, 5))
    ap.add_argument("--registers")
    ap.add_argument("--raw", action="store_true")
    a = ap.parse_args()
    ibs, bos = read(a.file)
    gen = a.gen or guess_gen(ibs)
    folder = a.registers
    if not folder:
        work = os.environ.get("MEGLER_MESA_WORK") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "mesa")
        folder = os.path.join(work, "third_party", "mesa", "src", "freedreno", "registers", "adreno")
    names = Names(folder, gen)
    print("%s: %d IBs, %d buffers alive; an a%dxx's packets%s" % (a.file, len(ibs), len(bos), gen,
                                                                "" if names.regs else " (no register names: --registers)"))
    for ib in ibs:
        print("IB%d of fence %d at 0x%x, %d dwords%s" % (ib["level"], ib["fence"], ib["iova"], len(ib["words"]),
                                                       "" if in_bo(bos, ib["iova"]) or not bos else " (in no buffer alive)"))
        for line in decode(ib, gen, names, bos, a.raw):
            print(line)
    if bos:
        print("buffers alive:")
        for base, size in bos:
            print("  0x%010x .. 0x%010x  %d KB%s" % (base, base + size, size // 1024, "  ABOVE 4 GB" if base >> 32 else ""))


if __name__ == "__main__":
    sys.exit(main())
