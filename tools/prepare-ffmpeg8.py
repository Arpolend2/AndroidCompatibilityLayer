#!/usr/bin/env python3
"""Build the pinned private FFmpeg libraries for the Aurora media bridge."""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[1]
ARCHIVE = ROOT / "aurora" / "third_party" / "ffmpeg" / "ffmpeg-aurora-b545fc0.tar.gz"
PATCH = ROOT / "aurora" / "third_party" / "ffmpeg" / "droidmedia-copy.patch"
SHA256 = "84b49366a7a2a59857cb3fd46e01dfea31743fd2d61129e8f15a4ec649afb268"
MARKER = "AndroidCompatibilityLayer private FFmpeg 8\n"
STATE = ".acl-ffmpeg8-cache-state.json"
BUILD_ENVIRONMENT = ("CFLAGS", "CPPFLAGS", "LDFLAGS", "ASFLAGS", "SOURCE_DATE_EPOCH")
spec = importlib.util.spec_from_file_location("acl_prebuilt_cache", ROOT / "tools/aurora/prebuilt-cache.py")
cache = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cache)


def search_directories(cc, sysroot, arch, environment=None):
    environment = os.environ if environment is None else environment
    flags = shlex.split(environment.get("CPPFLAGS", "")) + shlex.split(environment.get("CFLAGS", ""))
    link_flags = shlex.split(environment.get("LDFLAGS", ""))
    output_options = ("-Map", "--Map", "--dependency-file")
    if any(flag.startswith(("@", "-fplugin", "-wrapper", "-save-temps", "-o",
                            "-MF", "-MT", "-MQ") + output_options) or
           flag in ("-c", "-E", "-S", "-M", "-MM", "-MD", "-MMD", "-MP", "-MG") or
           (flag.startswith("-Wl,") and any(
               part.startswith(output_options) for part in flag[4:].split(",")))
           for flag in flags + link_flags):
        raise ValueError("unsupported flags for dependency search")
    if sysroot:
        flags.append("--sysroot=" + sysroot)
    if arch == "arm":
        flags.extend(["-march=armv7-a", "-mfloat-abi=hard", "-mfpu=vfpv3-d16"])
    env = dict(environment, LC_ALL="C")

    def run(arguments, input_text=""):
        return subprocess.run([cc] + arguments, input=input_text, text=True,
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              env=env, cwd=str(ROOT), check=True)

    probe = run(flags + ["-E", "-x", "c", "-v", "-"])
    paths = []
    in_list = False
    for line in probe.stderr.splitlines():
        if line.startswith('#include "') or line.startswith("#include <"):
            in_list = True
        elif line.startswith("End of search list."):
            in_list = False
        elif in_list and line.startswith(" "):
            value = line.strip()
            suffix = " (framework directory)"
            paths.append(value[:-len(suffix)] if value.endswith(suffix) else value)
        match = re.match(r'ignoring nonexistent directory "([^"]+)"', line)
        if match:
            paths.append(match.group(1))
    if not paths or in_list:
        raise ValueError("compiler include search paths unavailable")

    search = run(flags + ["-print-search-dirs"]).stdout
    libraries = next((line[len("libraries: ="):] for line in search.splitlines()
                      if line.startswith("libraries: =")), None)
    if libraries is None:
        raise ValueError("compiler library search paths unavailable")
    paths.extend(libraries.split(os.pathsep))
    link_args = flags + link_flags + ["-x", "c", "-", "-o", "/dev/null"]
    link = run(link_args + ["-Wl,--verbose"], "int main(void) { return 0; }\n")
    defaults = re.findall(r'SEARCH_DIR\("([^"]+)"\)', link.stdout)
    if not defaults:
        raise ValueError("linker search paths unavailable")
    effective_sysroot = run(flags + ["-print-sysroot"]).stdout.strip()
    for path in defaults:
        if path.startswith("="):
            path = os.path.join(effective_sysroot or "/", path[2:] if path.startswith("=/") else path[1:])
        paths.append(path)
    dry_run = run(link_args + ["-###"], "int main(void) { return 0; }\n")
    linker = [line for line in dry_run.stderr.splitlines()
              if re.search(r'(^|\s|/)(collect2|ld)(\s|")', line)]
    if not linker:
        raise ValueError("linker command unavailable")
    arguments = shlex.split(linker[-1])
    index = 0
    path_options = ("-L", "--library-path", "-rpath", "--rpath", "-rpath-link", "--rpath-link")
    while index < len(arguments):
        arg = arguments[index]
        if arg.startswith(("@", "-T", "-Y")) or arg in ("--script", "--version-script"):
            raise ValueError("unsupported linker input: " + arg)
        if arg.startswith(("--script=", "--version-script=")):
            raise ValueError("unsupported linker input: " + arg)
        if arg in path_options:
            index += 1
            if index >= len(arguments):
                raise ValueError("missing linker search path")
            paths.extend(arguments[index].split(os.pathsep))
        elif arg.startswith("-L") and len(arg) > 2:
            paths.append(arg[2:])
        elif any(arg.startswith(option + "=") for option in path_options[1:]):
            paths.extend(arg.partition("=")[2].split(os.pathsep))
        index += 1
    for name in ("LD_LIBRARY_PATH", "LD_RUN_PATH"):
        if environment.get(name):
            paths.extend(environment[name].split(os.pathsep))
    if not all(path and os.path.isabs(path) for path in paths):
        raise ValueError("relative or empty dependency search path")
    return sorted(set(paths))


def directory_inventory(paths):
    h = hashlib.sha256()

    def record(*values):
        h.update(json.dumps(values, ensure_ascii=True, separators=(",", ":")).encode())
        h.update(b"\n")

    def visit(path, label, parents):
        try:
            entry = path.lstat()
        except FileNotFoundError:
            record(label, "missing")
            return
        mode = stat.S_IFMT(entry.st_mode)
        record(label, mode, entry.st_size if stat.S_ISREG(mode) else None,
               entry.st_mtime_ns if not stat.S_ISDIR(mode) else None,
               os.readlink(path) if stat.S_ISLNK(mode) else None)
        if stat.S_ISLNK(mode):
            try:
                target = path.stat()
            except FileNotFoundError:
                record(label, "missing-target")
                return
            record(label, "target", stat.S_IFMT(target.st_mode), target.st_size,
                   target.st_mtime_ns)
        else:
            target = entry
        if stat.S_ISDIR(target.st_mode):
            if stat.S_ISLNK(mode) and path.resolve() == Path("/"):
                raise ValueError("refusing to inventory the filesystem root")
            identity = (target.st_dev, target.st_ino)
            if identity in parents:
                raise ValueError("directory symlink cycle: " + str(path))
            with os.scandir(path) as entries:
                children = sorted(entry.name for entry in entries)
            for name in children:
                visit(path / name, label + "/" + name, parents | {identity})
        elif not stat.S_ISREG(target.st_mode):
            raise ValueError("unsupported search path entry: " + str(path))

    canonical = []
    for value in paths:
        path = Path(value)
        resolved = path.resolve()
        if resolved == Path("/"):
            raise ValueError("refusing to inventory the filesystem root")
        record("root", value, str(resolved), cache.link_chain(path))
        canonical.append(resolved)
    roots = []
    for root in sorted(set(canonical), key=lambda p: (len(p.parts), str(p))):
        if not any(parent == root or parent in root.parents for parent in roots):
            roots.append(root)
    for root in roots:
        visit(root, str(root), set())
    return h.hexdigest()


def extract_source(archive, destination):
    with tarfile.open(archive, "r:gz") as source:
        for member in source:
            path = Path(member.name)
            if path.is_absolute() or ".." in path.parts or not (member.isfile() or member.isdir()):
                raise SystemExit("unsafe FFmpeg archive entry: " + member.name)
        source.extractall(destination)


def dependencies(build, work, trace):
    def in_work(path):
        try:
            path.resolve().relative_to(work)
            return True
        except ValueError:
            return False

    paths = set()
    depfiles = list(build.rglob("*.d"))
    if not depfiles:
        raise ValueError("FFmpeg did not generate dependency files")
    for obj in build.rglob("*.o"):
        if not obj.with_suffix(".d").is_file():
            raise ValueError("missing FFmpeg dependency file: " + str(obj))
    for depfile in depfiles:
        content = depfile.read_text(encoding="utf-8").replace("\\\n", " ")
        if ":" not in content:
            raise ValueError("invalid FFmpeg dependency file: " + str(depfile))
        for token in shlex.split(content.partition(":")[2]):
            path = Path(token)
            if not path.is_absolute():
                path = build / path
            if not path.exists():
                raise ValueError("missing FFmpeg dependency: " + str(path))
            if not in_work(path):
                paths.add(str(path.absolute()))
    for line in trace.splitlines():
        path = Path(line.strip())
        if path.is_absolute():
            if not path.exists():
                raise ValueError("missing FFmpeg linker input: " + str(path))
            if not in_work(path):
                paths.add(str(path.absolute()))
    if not paths:
        raise ValueError("FFmpeg system dependency list is empty")
    return [cache.fingerprint(path) for path in sorted(paths)]


def restore_archive(archive, output):
    with tempfile.TemporaryDirectory(prefix="acl-ffmpeg-restore-", dir=str(output.parent)) as temp:
        stage = Path(temp) / "tree"
        stage.mkdir()
        with tarfile.open(archive, "r:gz") as source:
            for member in source:
                path = Path(member.name)
                if path.is_absolute() or ".." in path.parts:
                    raise ValueError("unsafe cached FFmpeg path: " + member.name)
                if member.issym():
                    target = Path(member.linkname)
                    if target.is_absolute() or ".." in target.parts:
                        raise ValueError("unsafe cached FFmpeg symlink: " + member.linkname)
                elif not (member.isfile() or member.isdir()):
                    raise ValueError("unsafe cached FFmpeg entry: " + member.name)
            source.extractall(stage)
        if output.exists():
            shutil.rmtree(output)
        shutil.copytree(stage, output, symlinks=True)


def output_digest(output):
    entries = []
    for path in sorted(output.rglob("*")):
        name = str(path.relative_to(output))
        if name == STATE:
            continue
        if path.is_symlink():
            entries.append([name, "link", os.readlink(path)])
        elif path.is_file():
            entries.append([name, "file", cache.digest(path)])
        elif path.is_dir():
            entries.append([name, "directory"])
        else:
            raise ValueError("invalid FFmpeg output: " + str(path))
    return cache.key(entries)


def current_dependencies(inputs):
    return [cache.fingerprint(item["path"]) for item in inputs]


def output_is_current(output, quick, core=None, environment=None):
    try:
        state = json.loads((output / STATE).read_text(encoding="utf-8"))
        inputs = state["dependencies"]
        if not (isinstance(inputs, list) and inputs and current_dependencies(inputs) == inputs and
                state["output"] == output_digest(output)):
            return False
        if core is None:
            return state["quick"] == quick
        extras = state["extra_specs"]
        build_environment = state["build_environment"]
        return (state["core"] == core and isinstance(extras, list) and
                isinstance(build_environment, dict) and
                all(name not in environment or
                    build_environment.get(name) == cache.key(environment[name])
                    for name in BUILD_ENVIRONMENT) and
                current_dependencies(extras) == extras and
                directory_inventory(state["search_paths"]) == state["search_inventory"])
    except (OSError, ValueError, RuntimeError, KeyError, TypeError):
        return False


def write_state(output, quick, inputs, core, paths, inventory, extra_specs, build_environment):
    state = {"quick": quick, "dependencies": inputs, "output": output_digest(output),
             "core": core, "search_paths": paths, "search_inventory": inventory,
             "extra_specs": extra_specs, "build_environment": build_environment}
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=str(output),
                                     prefix=".acl-state-", delete=False) as handle:
        name = handle.name
        try:
            json.dump(state, handle, sort_keys=True)
            handle.close()
            os.replace(name, output / STATE)
        finally:
            if os.path.exists(name):
                os.unlink(name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arch", choices=("aarch64", "arm", "x86_64"), required=True)
    parser.add_argument("--cc", required=True)
    parser.add_argument("--ar", required=True)
    parser.add_argument("--ranlib", required=True)
    parser.add_argument("--nm", required=True)
    parser.add_argument("--strip", required=True)
    parser.add_argument("--sysroot", default="")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=2)
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")

    output = args.output.resolve()
    # Build tools may pre-create the output directory for the marker file.
    if output.exists() and not (output.is_dir() and not any(output.iterdir())):
        marker = output / "ACL-FFMPEG8.txt"
        if not marker.is_file() or marker.read_text(encoding="ascii") != MARKER:
            raise SystemExit("refusing to replace unrecognised output: " + str(output))
    digest = hashlib.sha256(ARCHIVE.read_bytes()).hexdigest()
    if digest != SHA256:
        raise SystemExit("FFmpeg source archive SHA-256 mismatch: " + digest)
    installing = bool(os.environ.get("DESTDIR"))
    environment = cache.library_environment()
    environment.pop("DESTDIR", None)
    build_environment = {name: cache.key(environment[name]) for name in BUILD_ENVIRONMENT
                         if name in environment}
    compiler_version = subprocess.check_output([args.cc, "--version"], text=True,
                                               env=environment).lower()
    use_cache = (ROOT / ".git").exists() and "clang" not in compiler_version
    quick = None
    if use_cache:
        try:
            toolchain = cache.toolchain(
                args.cc, (args.ar, args.ranlib, args.nm, args.strip, "make", "patch",
                          "sh", sys.executable), environment=environment)
            common = {
                "schema": 3, "arch": args.arch, "sysroot": args.sysroot,
                "tools": toolchain["tools"], "specs": toolchain["specs"],
                "archive": digest, "patch": cache.digest(PATCH),
                "script": cache.digest(__file__), "cache_script": cache.digest(cache.__file__),
            }
            core = cache.key(common)
            if installing and (output / STATE).exists():
                if output_is_current(output, None, core, environment):
                    print("FFmpeg build current for install", flush=True)
                    return
                raise SystemExit("FFmpeg inputs changed before install; rebuild before installing")
            paths = search_directories(args.cc, args.sysroot, args.arch, environment)
            inventory = directory_inventory(paths)
            quick = cache.key({
                "common": common, "compiler": toolchain,
                "search_paths": paths, "search_inventory": inventory,
            })
        except (OSError, ValueError, RuntimeError, subprocess.CalledProcessError) as error:
            print("FFmpeg cache unavailable:", error, flush=True)
            use_cache = False
        if use_cache and output_is_current(output, quick):
            print("FFmpeg build current", flush=True)
            return
    elif (ROOT / ".git").exists():
        print("FFmpeg cache unavailable for Clang; building normally", flush=True)

    with tempfile.TemporaryDirectory(prefix="acl-ffmpeg8-") as temp:
        work = Path(temp)
        source = work / "source"
        source.mkdir()
        extract_source(ARCHIVE, source)
        subprocess.run(["patch", "--batch", "--forward", "-p1", "-i", str(PATCH)],
                       cwd=source, env=environment, check=True)
        build = work / "build"
        build.mkdir()
        stage = work / "stage"
        prefix = stage / "usr"
        environment.setdefault("SOURCE_DATE_EPOCH", "1794731289")
        environment["CFLAGS"] = (environment.get("CFLAGS", "") +
                                 " -ffile-prefix-map=" + str(work) + "=/usr/src/acl-ffmpeg8")
        if use_cache:
            environment["LDFLAGS"] = environment.get("LDFLAGS", "") + " -Wl,-t"
        command = [
            str(source / "configure"), "--prefix=/usr",
            "--build-suffix=-acl", "--enable-cross-compile", "--target-os=linux",
            "--arch=" + args.arch, "--cc=" + args.cc, "--ar=" + args.ar,
            "--ranlib=" + args.ranlib, "--nm=" + args.nm, "--strip=" + args.strip,
            "--disable-doc", "--disable-debug", "--disable-programs", "--disable-autodetect",
            "--disable-network", "--disable-static", "--enable-shared",
            "--disable-everything", "--disable-avdevice",
            "--disable-avfilter", "--disable-swresample", "--disable-swscale",
            "--disable-x86asm", "--enable-droidmedia",
            "--enable-decoder=h264,hevc,aac,h264_droidmedia,hevc_droidmedia",
            "--enable-demuxer=mov,matroska,mpegts,mp3,aac",
            "--enable-parser=h264,hevc,aac,mpegaudio", "--enable-protocol=file",
        ]
        if args.sysroot:
            command.append("--sysroot=" + args.sysroot)
        if args.arch == "arm":
            flags = "-march=armv7-a -mfloat-abi=hard -mfpu=vfpv3-d16"
            command.extend(["--disable-neon", "--extra-cflags=" + flags,
                            "--extra-ldflags=" + flags])
        subprocess.run(command, cwd=build, env=environment, check=True)
        base = None
        held_lock = None
        if use_cache:
            config = build / "ffbuild/config.mak"
            original_config = config.read_text(encoding="utf-8")
            if "-MMD -MF" not in original_config:
                raise SystemExit("FFmpeg compiler does not provide complete dependency tracking")
            config.write_text(original_config.replace("-MMD -MF", "-MD -MF"), encoding="utf-8")
            identity = {
                "quick": quick,
                "configure": {
                    str(path.relative_to(build)): hashlib.sha256(
                        path.read_bytes().replace(str(work).encode(), b"@WORK@")).hexdigest()
                    for path in sorted(build.rglob("*"))
                    if path.is_file() and not path.is_symlink()
                    and str(path.relative_to(build)) != "ffbuild/config.log"
                },
            }
            base = cache.key(identity)
            held_lock = cache.lock("ffmpeg")
            for entry in sorted((cache.CACHE / "ffmpeg").iterdir()):
                if not entry.is_dir() or len(entry.name) != 64:
                    continue
                metadata = cache.read_entry(entry)
                if (not metadata or metadata.get("base") != base or
                        set(metadata["artifacts"]) != {"ffmpeg.tar.gz"} or
                        not isinstance(metadata.get("dependencies"), list) or
                        not metadata["dependencies"]):
                    continue
                try:
                    current = current_dependencies(metadata["dependencies"])
                    identifier = cache.key({"base": base, "dependencies": current})
                except (OSError, ValueError, KeyError, TypeError) as error:
                    print("FFmpeg cache invalid:", error, flush=True)
                    continue
                if current != metadata["dependencies"] or identifier != entry.name:
                    continue
                output.parent.mkdir(parents=True, exist_ok=True)
                try:
                    restore_archive(entry / "ffmpeg.tar.gz", output)
                except (OSError, ValueError, tarfile.TarError) as error:
                    print("FFmpeg cache invalid:", error, flush=True)
                    continue
                print("FFmpeg cache hit", identifier, flush=True)
                write_state(output, quick, current, core, paths, inventory,
                            toolchain["extra_specs"], build_environment)
                held_lock.close()
                return
            print("FFmpeg cache miss", base, flush=True)
        trace = []
        if use_cache:
            process = subprocess.Popen(["make", "-j" + str(args.jobs)], cwd=build, env=environment,
                                       stdout=subprocess.PIPE, text=True)
            for line in process.stdout:
                print(line, end="", flush=True)
                trace.append(line)
            if process.wait():
                raise subprocess.CalledProcessError(process.returncode, process.args)
        else:
            subprocess.run(["make", "-j" + str(args.jobs)], cwd=build, env=environment, check=True)
        environment["DESTDIR"] = str(stage)
        subprocess.run(["make", "install"], cwd=build, env=environment, check=True)
        for path in ("include/libavcodec/avcodec.h", "include/libavutil/avconfig.h",
                     "include/libavformat/avformat.h", "lib/libavformat-acl.so.62",
                     "lib/libavcodec-acl.so.62", "lib/libavutil-acl.so.60"):
            if not (prefix / path).is_file():
                raise SystemExit("FFmpeg build did not produce " + path)
        shutil.copyfile(source / "COPYING.LGPLv2.1", prefix / "COPYING.LGPLv2.1")
        (prefix / "ACL-FFMPEG8.txt").write_text(MARKER, encoding="ascii")
        if use_cache:
            try:
                inputs = dependencies(build, work, "".join(trace))
                if directory_inventory(paths) != inventory:
                    raise ValueError("dependency search paths changed during FFmpeg build")
                identifier = cache.key({"base": base, "dependencies": inputs})
                archive = work / "ffmpeg.tar.gz"
                with tarfile.open(archive, "w:gz") as target:
                    target.add(prefix, arcname=".")
                cache.publish("ffmpeg", identifier, {"ffmpeg.tar.gz": archive},
                              {"base": base, "dependencies": inputs})
                print("FFmpeg cache stored", identifier, flush=True)
            except (OSError, ValueError, RuntimeError) as error:
                print("FFmpeg cache not stored:", error, flush=True)
                inputs = None
            held_lock.close()
        output.parent.mkdir(parents=True, exist_ok=True)
        if output.exists():
            shutil.rmtree(output)
        shutil.copytree(prefix, output, symlinks=True)
        if use_cache and inputs:
            write_state(output, quick, inputs, core, paths, inventory, toolchain["extra_specs"],
                        build_environment)


if __name__ == "__main__":
    main()
