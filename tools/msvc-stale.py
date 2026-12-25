"""Which of a folder's objects MSVC must compile again (tools/build-tests.sh win, an incremental build).

    python -I tools/msvc-stale.py <object folder> <flags> <source>... | @<file of sources, one a line>

Prints the sources whose object is to be compiled again, one a line, as they were given: those without an object, or
without the list of what it included (<object folder>/<source's name>.json, which cl writes with /sourceDependencies
<object folder>), or older than the source or than any file in that list, a header of the SDK's or the compiler's too;
and all of them when the flags -- the compiler, its options, INCLUDE, as the caller gives them in one string -- are not
the last compile's (<object folder>/flags.txt, written here). Their objects are deleted first, so that a source that no
longer compiles fails the link instead of leaving its old object to be linked; and so is every object of the folder
that no source given has, a source taken away.
"""
import json
import os
import sys


def main():
    if len(sys.argv) < 3:
        print(__doc__, file=sys.stderr)
        return 2
    folder, flags = sys.argv[1], sys.argv[2]
    sources = []
    for arg in sys.argv[3:]:
        if arg.startswith("@"):
            with open(arg[1:], encoding="utf-8") as f:
                sources += [line.strip().strip('"') for line in f if line.strip()]
        else:
            sources.append(arg)
    os.makedirs(folder, exist_ok=True)
    flags_file = os.path.join(folder, "flags.txt")
    try:
        with open(flags_file, encoding="utf-8") as f:
            same_flags = f.read() == flags
    except OSError:
        same_flags = False
    if not same_flags:
        with open(flags_file, "w", encoding="utf-8") as f:
            f.write(flags)

    times = {}

    def mtime(path):
        if path not in times:
            try:
                times[path] = os.stat(path).st_mtime_ns
            except OSError:
                times[path] = None
        return times[path]

    stems = set()
    stale = []
    for src in sources:
        name = os.path.basename(src)
        stem = os.path.splitext(name)[0]
        stems.add(stem.lower())
        obj = os.path.join(folder, stem + ".obj")
        deps = os.path.join(folder, name + ".json")
        again = not same_flags
        obj_time = None if again else mtime(obj)
        src_time = mtime(src)
        if obj_time is None or src_time is None or src_time > obj_time:
            again = True
        else:
            try:
                with open(deps, encoding="utf-8") as f:
                    includes = json.load(f)["Data"]["Includes"]
            except (OSError, ValueError, KeyError, TypeError):
                includes = None
            if includes is None:
                again = True
            else:
                for inc in includes:
                    t = mtime(inc)
                    if t is None or t > obj_time:
                        again = True
                        break
        if again:
            stale.append(src)
            for path in (obj, deps):
                try:
                    os.remove(path)
                except OSError:
                    pass
    # Objects of sources no longer given.
    for entry in os.listdir(folder):
        low = entry.lower()
        if low.endswith(".obj"):
            stem = os.path.splitext(low)[0]
        elif low.endswith(".json"):
            stem = os.path.splitext(os.path.splitext(low)[0])[0]
        else:
            continue
        if stem not in stems:
            os.remove(os.path.join(folder, entry))
    for src in stale:
        sys.stdout.buffer.write((src + "\n").encode("utf-8"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
