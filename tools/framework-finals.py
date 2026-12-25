#!/usr/bin/env python3
"""
What Megler's framework makes final that Android's does not: a class, or a method of a class Android leaves open, that an
app may extend or override. Megler's own runtime never checked it; ART refuses the app's class (LinkageError, "overrides
final method"): TikTok Lite's Handler, whose sendMessageAtTime Megler had final (2026-12-17).
    framework-finals.py DEXDUMP ANDROID_JAR FRAMEWORK.dex...
Prints each mismatch; exits 1 if there are any.
"""
import sys, re, struct, zipfile, subprocess
dexdump, sdkjar = sys.argv[1], sys.argv[2]; dexes = sys.argv[3:]
# Megler: class -> (class final?, {name+desc: final?})
meg = {}
for d in dexes:
    out = subprocess.run([dexdump, d], capture_output=True, text=True, errors='replace').stdout
    cls = None; section = None; mname = None
    for line in out.splitlines():
        m = re.match(r"\s*Class descriptor\s*:\s*'L(.*);'", line)
        if m: cls = m.group(1); meg[cls] = [False, {}]; section = None; continue
        if cls and re.match(r"\s*Access flags\s*:\s*0x([0-9a-f]+)", line) and section is None and not meg[cls][1]:
            pass
        if re.match(r"\s*(Direct|Virtual) methods", line): section = 'm'; continue
        if re.match(r"\s*(Static|Instance) fields", line): section = 'f'; continue
        if cls and section is None:
            m = re.match(r"\s*Access flags\s*:\s*0x([0-9a-f]+)", line)
            if m: meg[cls][0] = bool(int(m.group(1), 16) & 0x10)
        if section == 'm':
            m = re.match(r"\s*name\s*:\s*'(.*)'", line)
            if m: mname = m.group(1); continue
            m = re.match(r"\s*type\s*:\s*'(.*)'", line)
            if m and mname is not None: desc = m.group(1); continue
            m = re.match(r"\s*access\s*:\s*0x([0-9a-f]+)", line)
            if m and mname is not None:
                meg[cls][1][mname + desc] = int(m.group(1), 16); mname = None
# SDK
def parse(data):
    def u2(o): return struct.unpack('>H', data[o:o+2])[0]
    def u4(o): return struct.unpack('>I', data[o:o+4])[0]
    n = u2(8); pool = [None]*n; o = 10; i = 1
    while i < n:
        t = data[o]
        if t == 1: l = u2(o+1); pool[i] = data[o+3:o+3+l].decode('utf-8','replace'); o += 3+l
        elif t in (3,4): o += 5
        elif t in (5,6): o += 9; i += 1
        elif t in (7,8,16,19,20): pool[i] = ('ref', u2(o+1)); o += 3
        elif t in (9,10,11,12,17,18): o += 5
        elif t == 15: o += 4
        else: raise ValueError(t)
        i += 1
    acc = u2(o); this = pool[pool[u2(o+2)][1]]; o += 6
    o += 2 + 2*u2(o)
    for _ in range(2):
        cnt = u2(o); o += 2; items = {}
        for _ in range(cnt):
            a = u2(o); nm = pool[u2(o+2)]; ds = pool[u2(o+4)]; ac = u2(o+6); o += 8
            for _ in range(ac): o += 6 + u4(o+2)
            items[nm+ds] = a
        if _ == 0: pass
        last = items
    return this, acc, last
sdk = {}
with zipfile.ZipFile(sdkjar) as z:
    for n in z.namelist():
        if n.endswith('.class'):
            this, acc, methods = parse(z.read(n)); sdk[this] = (acc, methods)
cls_bad = []; m_bad = []
for c, (cf, ms) in meg.items():
    if c not in sdk: continue
    sacc, sms = sdk[c]
    if cf and not (sacc & 0x10): cls_bad.append(c)
    for k, a in ms.items():
        if not (sacc & 0x10) and k in sms and (a & 0x10) and not (sms[k] & 0x10) and not (sms[k] & 0x8) and not (sms[k] & 0x2):
            m_bad.append(c + '.' + k)
print('final classes in Megler, open in the SDK:', len(cls_bad)); [print('  C', c) for c in sorted(cls_bad)]
print('final methods in Megler, open in the SDK:', len(m_bad)); [print('  M', m) for m in sorted(m_bad)]
sys.exit(1 if cls_bad or m_bad else 0)
