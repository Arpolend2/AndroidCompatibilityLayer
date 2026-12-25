#!/usr/bin/env python3
"""Finds calls from the core into iOS that the two calling conventions lay out differently.

    python3 tools/ios-check-abi.py IR_DIR [ALLOWED_FILE]

The core is compiled to Android's convention (AAPCS), iOS's libraries to
Apple's (docs/IOS-ABI.md). They place a 64-bit argument differently: AAPCS in an
even pair of registers or an 8-aligned stack slot, Apple's armv7 convention in
the next free words. A call from the core to an iOS function whose arguments
land differently passes it garbage, silently.

IR_DIR holds the LLVM IR of every file of the core compiled to AAPCS
(tools/ios-check-abi.sh makes it). Every function the IR declares but no file
of the core defines is iOS's (or the APCS side of host/darwin, which is
neutral by construction and passes). For each, the words of its arguments are
placed by both rules and compared. A variadic function is checked at every
call, with the arguments actually passed. An argument passed by value as a
structure (byval) is flagged too.

A function listed in ALLOWED_FILE (a name per line, '#' comments) is said but
does not fail the check. Exit status 1 when anything else is found.
"""
import os
import re
import sys

DEFINE = re.compile(r'^define\b[^@]*@("?[^"(\s]+"?)\((.*)\)')
DECLARE = re.compile(r'^declare\b[^@]*@("?[^"(\s]+"?)\((.*)\)')
CALL = re.compile(r'\bcall\b[^@]*?\(([^()]*?\.\.\.)\)\*?\s*@("?[^"(\s]+"?)\((.*)\)')


def split_params(s):
    """Top-level comma split of an IR parameter list."""
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch in '({[<':
            depth += 1
        elif ch in ')}]>':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur.strip())
            cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def words_of(param):
    """(words, wide) of one IR parameter: wide when it is a 64-bit scalar. None for one that cannot be judged."""
    p = param.strip()
    if p == '...':
        return None
    if 'byval' in p:
        return ('byval', False)
    t = p.split()[0] if p else ''
    m = re.match(r'\[(\d+) x (i32|i64)\]', p)
    if m:
        # An aggregate passed directly (clang coerces small structs, and AAPCS's va_list, to arrays): its words.
        n = int(m.group(1))
        return (2 * n, True) if m.group(2) == 'i64' else (n, False)
    if t in ('i64', 'double'):
        return (2, True)
    if t in ('i1', 'i8', 'i16', 'i32', 'float') or t.endswith('*') or t == 'ptr':
        return (1, False)
    if t.startswith('[') or t.startswith('{') or t.startswith('%') or t.startswith('<'):
        return ('aggregate', False)
    return (1, False)


def place(params, aapcs):
    """Where each argument's words go: a tuple per argument of ('r', n) and ('s', offset) items."""
    ncrn, nsaa, out = 0, 0, []
    for words, wide in params:
        where = []
        if aapcs and wide:
            if ncrn % 2:
                ncrn += 1
            if ncrn + words > 4:
                ncrn = 4
                nsaa = (nsaa + 7) & ~7
        for _ in range(words):
            if ncrn < 4:
                where.append(('r', ncrn))
                ncrn += 1
            else:
                where.append(('s', nsaa))
                nsaa += 4
        out.append(tuple(where))
    return out


def judge(params):
    """None when both conventions agree, else a reason."""
    shaped = []
    for p in params:
        w = words_of(p)
        if w is None:
            continue
        if w[0] == 'byval':
            return 'a structure passed by value'
        if w[0] == 'aggregate':
            return 'an aggregate passed by value (%s)' % p
        shaped.append(w)
    if place(shaped, True) != place(shaped, False):
        return 'a 64-bit argument lands in different words'
    return None


def main():
    ir_dir = sys.argv[1]
    allowed = set()
    if len(sys.argv) > 2 and os.path.exists(sys.argv[2]):
        for line in open(sys.argv[2], encoding='utf-8'):
            line = line.split('#', 1)[0].strip()
            if line:
                allowed.add(line)
    defined, declared, variadic_calls = set(), {}, []
    for name in sorted(os.listdir(ir_dir)):
        if not name.endswith('.ll'):
            continue
        src = name[:-3]
        for line in open(os.path.join(ir_dir, name), encoding='utf-8', errors='replace'):
            m = DEFINE.match(line)
            if m:
                defined.add(m.group(1).strip('"'))
                continue
            m = DECLARE.match(line)
            if m:
                declared.setdefault(m.group(1).strip('"'), (m.group(2), src))
                continue
            if 'call ' in line and '...' in line:
                m = CALL.search(line)
                if m:
                    variadic_calls.append((m.group(2).strip('"'), m.group(3), src))
    found, said = [], 0
    for fn, (params, src) in sorted(declared.items()):
        if fn in defined or fn.startswith('llvm.'):
            continue
        reason = judge(split_params(params))
        if reason:
            found.append((fn, reason, '(%s)' % params, src))
    for fn, args, src in variadic_calls:
        if fn in defined or fn.startswith('llvm.'):
            continue
        reason = judge(split_params(args))
        if reason:
            found.append((fn, reason + ' in a call through ...', '(%s)' % args[:160], src))
    failed = False
    seen = set()
    for fn, reason, sig, src in found:
        key = (fn, reason)
        if key in seen:
            continue
        seen.add(key)
        mark = 'allowed' if fn in allowed else 'MISMATCH'
        failed |= fn not in allowed
        said += 1
        print('%s: %s: %s %s  [%s]' % (mark, fn, reason, sig, src))
    print('check-abi: %d functions of iOS called from the core; %d said, %s' % (
        len([f for f in declared if f not in defined and not f.startswith('llvm.')]), said, 'FAILED' if failed else 'ok'))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
