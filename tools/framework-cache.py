#!/usr/bin/env python3
"""Content-addressed cache for complete framework DEX and stub bundles."""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def identity(root, jdk, d8, android, *final_inputs):
    h = hashlib.sha256()
    paths = []
    for label, directory in (
        ("src", root / "core/framework/src"),
        ("gen-src", root / "core/framework/gen-src"),
        ("stubs", root / "core/framework/stubs"),
        ("overlay", root / "core/framework-overlay"),
        ("jdk", jdk),
    ):
        if not directory.is_dir():
            raise ValueError("Missing input directory: " + str(directory))
        paths.extend((label + "/" + p.relative_to(directory).as_posix(), p)
                     for p in directory.rglob("*") if p.is_file())
    paths.extend((str(p.relative_to(root)), p) for p in (
        root / "tools/build-framework.sh", root / "tools/framework-sources.py",
        root / "tools/framework-cache.py", root / "tools/list-stubs.py",
        root / "tools/framework-finals.py"))
    python_exe = Path(sys.executable)
    if os.name == "nt" and (Path(sys.prefix) / "python.exe").is_file():
        python_exe = Path(sys.prefix) / "python.exe"
    paths.extend((("d8.jar", d8), ("android.jar", android), ("python", python_exe)))
    for name, path in sorted(paths, key=lambda item: item[0]):
        h.update(name.encode("utf-8") + b"\0")
        h.update(digest(path).encode("ascii") + b"\0")
    for index, path in enumerate(final_inputs):
        h.update(("final-input-%d" % index).encode("ascii") + b"\0")
        h.update((digest(path) if path.is_file() else "missing").encode("ascii") + b"\0")
    for name in ("JAVA_TOOL_OPTIONS", "JDK_JAVA_OPTIONS", "JDK_JAVAC_OPTIONS",
                 "_JAVA_OPTIONS", "CLASSPATH", "PYTHONPATH", "PYTHONHOME", "MEGLER_PYTHON"):
        h.update(name.encode("ascii") + b"=" + os.environ.get(name, "").encode("utf-8") + b"\0")
    h.update(sys.version.encode("utf-8"))
    return h.hexdigest()


def artifacts(directory):
    main = "megler-framework.dex"
    parts = sorted(directory.glob("megler-framework-classes*.dex"),
                   key=lambda p: p.name)
    numbers = sorted(int(re.fullmatch(r"megler-framework-classes([0-9]+)\.dex", p.name).group(1))
                     for p in parts)
    if numbers != list(range(2, len(numbers) + 2)):
        raise ValueError("Non-contiguous framework DEX parts")
    names = [main] + [p.name for p in parts] + ["megler-stubs.txt"]
    if not all((directory / name).is_file() for name in names):
        raise ValueError("Incomplete framework DEX and stubs bundle")
    return names


def valid(entry, key):
    try:
        metadata = json.loads((entry / "manifest.json").read_text(encoding="utf-8"))
        names = artifacts(entry)
        return (metadata["key"] == key and set(metadata["files"]) == set(names)
                and all(digest(entry / n) == metadata["files"][n] for n in names))
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        return False


def install(entry, output):
    names = artifacts(entry)
    for name in names:
        fd, tmp = tempfile.mkstemp(prefix=".framework-", dir=str(output))
        os.close(fd)
        try:
            shutil.copyfile(entry / name, tmp)
            os.replace(tmp, output / name)
        finally:
            if os.path.exists(tmp):
                os.unlink(tmp)
    for old in output.glob("megler-framework-classes*.dex"):
        if old.name not in names:
            old.unlink()


def publish(cache, key, work):
    cache.mkdir(parents=True, exist_ok=True)
    entry = cache / key
    names = artifacts(work)
    if entry.exists():
        if not valid(entry, key):
            raise ValueError("Corrupt framework cache entry: " + str(entry))
        if any(digest(work / name) != digest(entry / name) for name in names) or set(names) != set(artifacts(entry)):
            raise ValueError("Clean framework output differs from cached output")
        return entry
    stage = Path(tempfile.mkdtemp(prefix=".stage-", dir=str(cache)))
    try:
        for name in names:
            shutil.copyfile(work / name, stage / name)
        metadata = {"key": key, "files": {name: digest(stage / name) for name in names}}
        (stage / "manifest.json").write_text(json.dumps(metadata, sort_keys=True), encoding="utf-8")
        os.rename(stage, entry)
    finally:
        if stage.exists():
            shutil.rmtree(stage)
    return entry


def main():
    command = sys.argv[1]
    if command == "key":
        print(identity(*(Path(p) for p in sys.argv[2:])))
    elif command == "restore":
        cache, key, output = Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
        entry = cache / key
        if not entry.exists():
            print("framework cache miss", file=sys.stderr)
            return 1
        if not valid(entry, key):
            raise ValueError("Corrupt framework cache entry: " + str(entry))
        install(entry, output)
        print("framework cache hit")
    elif command == "publish":
        cache, key, work, output = Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4]), Path(sys.argv[5])
        install(publish(cache, key, work), output)
    elif command == "install":
        install(Path(sys.argv[2]), Path(sys.argv[3]))
    else:
        raise ValueError("Unknown framework cache command")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as error:
        print("framework cache error: " + str(error), file=sys.stderr)
        sys.exit(2)
