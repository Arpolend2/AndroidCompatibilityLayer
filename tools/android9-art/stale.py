"""Which objects of an ART module are to be compiled again (tools/android9-art.sh).

Reads "<source> <object>" lines on stdin; prints those whose object is missing or older than its source or than any file
its dependency file (<object>.d, the compiler's -MMD) names: a patched header (tools/android9-art/patch-art.py) reaches
every file that includes it.
"""
import os
import sys

def newest_dep(obj):
    d = obj[:-2] + '.d' if obj.endswith('.o') else obj + '.d'
    try:
        text = open(d, encoding='utf-8', errors='replace').read()
    except OSError:
        return None
    text = text.replace('\\\n', ' ').replace('\\\r\n', ' ')
    _, _, deps = text.partition(':')
    newest = 0.0
    for dep in deps.split():
        try:
            newest = max(newest, os.path.getmtime(dep))
        except OSError:
            return float('inf')  # a dependency gone: compile again
    return newest

cache = {}
for line in sys.stdin:
    parts = line.split()
    if len(parts) != 2:
        continue
    src, obj = parts
    try:
        t_obj = os.path.getmtime(obj)
    except OSError:
        print(src, obj)
        continue
    if os.path.getmtime(src) > t_obj:
        print(src, obj)
        continue
    dep = newest_dep(obj)
    if dep is None or dep > t_obj:
        print(src, obj)
