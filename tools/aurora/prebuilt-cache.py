#!/usr/bin/env python3
"""Shared, conservative local cache for Aurora build inputs."""
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
CACHE = ROOT / ".prebuilt-cache"
VOLATILE_ENVIRONMENT = {"PWD", "OLDPWD", "SHLVL", "_", "HOSTNAME"}
PACKAGE_VERSION_ENVIRONMENT = {"RPM_PACKAGE_VERSION", "RPM_PACKAGE_RELEASE"}


def library_environment(environment=None):
    environment = os.environ if environment is None else environment
    return {name: value for name, value in environment.items()
            if name not in PACKAGE_VERSION_ENVIRONMENT}


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as stream:
        for data in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(data)
    return h.hexdigest()


def link_chain(path):
    path = Path(path)
    if not path.is_absolute():
        raise ValueError("non-absolute dependency: " + str(path))
    links = []
    current = Path(path.anchor)
    parts = list(path.parts[1:])
    while parts:
        part = parts.pop(0)
        if part == "..":
            current = current.parent
            continue
        candidate = current / part
        if candidate.is_symlink():
            target = os.readlink(candidate)
            links.append([str(candidate), target])
            if len(links) > 40:
                raise ValueError("too many dependency symlinks: " + str(path))
            target_path = Path(target)
            if target_path.is_absolute():
                current = Path(target_path.anchor)
                parts = list(target_path.parts[1:]) + parts
            else:
                parts = list(target_path.parts) + parts
        else:
            current = candidate
    return links


def fingerprint(path):
    path = Path(path)
    links = link_chain(path)
    if not path.is_file():
        raise ValueError("missing dependency: " + str(path))
    return {"path": str(path), "links": links, "sha256": digest(path)}


def key(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def toolchain(cc, tools=(), flags=(), environment=None):
    environment = os.environ if environment is None else environment
    cc = os.path.abspath(shutil.which(cc, path=environment.get("PATH")) or cc)
    paths = [cc]
    for name in ("cc1", "collect2", "as", "ld"):
        value = subprocess.check_output([cc, "-print-prog-name=" + name], text=True,
                                        env=environment).strip()
        resolved = shutil.which(value, path=environment.get("PATH")) or value
        if not Path(resolved).is_file():
            raise ValueError("missing compiler tool: " + name)
        paths.append(str(Path(resolved).absolute()))
    for tool in tools:
        resolved = shutil.which(tool, path=environment.get("PATH")) or tool
        if not Path(resolved).is_file():
            raise ValueError("missing build tool: " + tool)
        paths.append(str(Path(resolved).absolute()))
    all_flags = list(flags)
    for name in ("CFLAGS", "CPPFLAGS", "LDFLAGS", "ASFLAGS"):
        all_flags.extend(shlex.split(environment.get(name, "")))
    specs = []
    for index, flag in enumerate(all_flags):
        if flag.startswith(("-specs=", "--specs=")):
            specs.append(flag.partition("=")[2])
        elif flag in ("-specs", "--specs"):
            if index + 1 >= len(all_flags):
                raise ValueError("missing compiler specs path")
            specs.append(all_flags[index + 1])
    return {
        "tools": [fingerprint(p) for p in paths],
        "extra_specs": [fingerprint(str(Path(p).absolute())) for p in specs],
        "specs": hashlib.sha256(subprocess.check_output([cc, "-dumpspecs"],
                                                       env=environment)).hexdigest(),
        "environment": {name: value for name, value in environment.items()
                        if name not in VOLATILE_ENVIRONMENT},
    }


def lock(component):
    directory = CACHE / component
    directory.mkdir(parents=True, exist_ok=True)
    handle = (directory / ".lock").open("a+")
    fcntl.flock(handle, fcntl.LOCK_EX)
    return handle


def publish(component, identifier, files, metadata):
    directory = CACHE / component
    temp = Path(tempfile.mkdtemp(prefix=".stage-", dir=str(directory)))
    try:
        for name, source in files.items():
            shutil.copyfile(source, temp / name)
        metadata = dict(metadata)
        metadata["artifacts"] = {name: digest(temp / name) for name in files}
        (temp / "metadata.json").write_text(json.dumps(metadata, sort_keys=True), encoding="utf-8")
        destination = directory / identifier
        if destination.exists():
            shutil.rmtree(destination)
        os.rename(temp, destination)
    finally:
        if temp.exists():
            shutil.rmtree(temp)


def read_entry(directory):
    try:
        metadata = json.loads((directory / "metadata.json").read_text(encoding="utf-8"))
        if not isinstance(metadata, dict) or not isinstance(metadata.get("artifacts"), dict):
            return None
        for name, expected in metadata["artifacts"].items():
            if Path(name).name != name or digest(directory / name) != expected:
                return None
        return metadata
    except (OSError, ValueError, KeyError, TypeError):
        return None


def sqlite(arguments):
    cc, *args = arguments
    environment = library_environment()
    original_cwd = Path.cwd()
    absolute = []
    output = depfile = dep_target = None
    i = 0
    while i < len(args):
        arg = args[i]
        if arg in ("-o", "-MF", "-MT", "-isystem", "-I", "-include", "-imacros",
                   "-iquote", "-idirafter", "-B", "-specs", "--specs", "--sysroot"):
            if i + 1 >= len(args):
                raise ValueError("missing argument for " + arg)
            value = args[i + 1]
            if arg != "-MT":
                value = os.path.abspath(str(original_cwd / value))
            absolute.extend((arg, value))
            if arg == "-o":
                output = value
            elif arg == "-MF":
                depfile = value
            elif arg == "-MT":
                dep_target = value
            i += 2
            continue
        if arg.startswith("-I") and len(arg) > 2:
            arg = "-I" + os.path.abspath(str(original_cwd / arg[2:]))
        elif arg.startswith(("-specs=", "--specs=", "--sysroot=")):
            name, value = arg.split("=", 1)
            arg = name + "=" + os.path.abspath(str(original_cwd / value))
        elif arg.startswith("-B") and len(arg) > 2:
            arg = "-B" + os.path.abspath(str(original_cwd / arg[2:]))
        elif not arg.startswith("-") and arg.endswith("mg_sqlite3.c"):
            arg = os.path.abspath(str(original_cwd / arg))
        absolute.append(arg)
        i += 1
    if not output:
        raise ValueError("SQLite compiler command lacks output")
    if not dep_target:
        dep_target = output
    if not depfile:
        depfile = output + ".d"
    filtered = []
    i = 0
    while i < len(absolute):
        if absolute[i] in ("-o", "-MF", "-MT"):
            i += 2
        elif absolute[i] in ("-MD", "-MMD", "-c"):
            i += 1
        else:
            filtered.append(absolute[i])
            i += 1
    # Preprocessing captures all headers and their effects, including missing
    # optional headers, before any cached object is accepted.
    preprocessed = subprocess.check_output([cc] + filtered + ["-E"], cwd=str(ROOT),
                                           env=environment)
    dependencies = subprocess.check_output([cc] + filtered + ["-M", "-MT", dep_target],
                                            cwd=str(ROOT), env=environment)
    tokens = shlex.split(dependencies.decode().replace("\\\n", " ").partition(":")[2])
    if not tokens:
        raise ValueError("SQLite compiler did not report dependencies")
    inputs = [fingerprint(str((ROOT / token).absolute())) for token in sorted(set(tokens))]
    stable_args = [arg.replace(str(original_cwd), "@BUILD@") for arg in filtered]
    identity = {
        "schema": 1, "compiler": toolchain(cc, flags=filtered, environment=environment),
        "arguments": stable_args,
        "source": hashlib.sha256(preprocessed).hexdigest(),
        "dependencies": inputs,
        "cache_script": digest(__file__),
    }
    identifier = key(identity)
    with lock("sqlite"):
        entry = CACHE / "sqlite" / identifier
        metadata = read_entry(entry)
        if (metadata and metadata.get("key") == identifier and
                set(metadata["artifacts"]) == {"sqlite.o"}):
            Path(depfile).write_bytes(dependencies)
            shutil.copyfile(entry / "sqlite.o", output)
            print("SQLite cache hit", identifier, flush=True)
            return
        print("SQLite cache miss", identifier, flush=True)
        subprocess.run([cc] + absolute, cwd=str(ROOT), env=environment, check=True)
        publish("sqlite", identifier, {"sqlite.o": output}, {"key": identifier})


if __name__ == "__main__":
    import sys
    if len(sys.argv) < 3 or sys.argv[1] != "sqlite":
        raise SystemExit("usage: prebuilt-cache.py sqlite compiler [arguments...]")
    if not (ROOT / ".git").exists():
        os.execvpe(sys.argv[2], sys.argv[2:], library_environment())
    sqlite(sys.argv[2:])
