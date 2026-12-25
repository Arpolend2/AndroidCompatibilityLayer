#!/bin/bash
# The structures of megler.h, which the shell (built the way iOS expects) and the core (built to AAPCS) hand each other,
# laid out by both conventions and compared, inside WSL:
#   bash tools/ios-check-api-layout.sh
# A structure whose fields fall at other offsets, or whose size differs, under the two is said and fails the check: the
# shell would read the core's 64-bit member from the wrong place. (docs/IOS-ABI.md, "1. 64-bit values".)
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
. tools/ios-env.sh
T="${MEGLER_IOS_BUILD:-$HOME/megler-ios-build}/layout"
mkdir -p "$T"
printf '#include "megler.h"\n' > "$T/api.c"
for s in $(grep -o 'typedef struct megler_[a-z_0-9]* {' core/include/megler.h | awk '{print $3}'); do
  printf 'struct %s *keep_%s;\nint size_%s = sizeof(struct %s);\n' "$s" "$s" "$s" "$s" >> "$T/api.c"
done
"$CC" -target armv7-apple-ios6.0 -isysroot "$SDK" -Icore/include -fsyntax-only -Xclang -fdump-record-layouts "$T/api.c" > "$T/apple.txt" 2>/dev/null
"$CC" -target armv7-apple-ios9.0 -mabi=aapcs -isysroot "$SDK" -Icore/include -fsyntax-only -Xclang -fdump-record-layouts "$T/api.c" > "$T/aapcs.txt" 2>/dev/null
python3 - "$T/apple.txt" "$T/aapcs.txt" <<'EOF'
import re, sys

def layouts(path):
    out, name, lines = {}, None, []
    for line in open(path):
        if line.startswith('*** Dumping AST Record Layout'):
            if name: out[name] = lines
            name, lines = None, []
            continue
        m = re.match(r'\s+0 \| (struct|union) (\S+)', line)
        if m and name is None:
            name = m.group(2)
        lines.append(line.rstrip())
    if name: out[name] = lines
    return out

a, b = layouts(sys.argv[1]), layouts(sys.argv[2])
def placed(lines):
    # The fields' offsets and the size; the structure's own alignment alone does not change what a pointer to it finds.
    return [re.sub(r', align=\d+', '', l) for l in lines]

bad = [n for n in sorted(a) if n.startswith('megler_') and n in b and placed(a[n]) != placed(b[n])]
for n in bad:
    print('check-api-layout: %s is laid out differently by the two conventions' % n)
    for x, y in zip(a[n], b[n]):
        if x != y:
            print('    iOS:   %s\n    AAPCS: %s' % (x.strip(), y.strip()))
print('check-api-layout: %d structures of megler.h compared: %s' % (len([n for n in a if n.startswith('megler_')]), 'FAILED' if bad else 'ok'))
sys.exit(1 if bad else 0)
EOF
