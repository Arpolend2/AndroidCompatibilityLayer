"""Fast Visual Studio build check. Run from the repository root."""
import hashlib
import os
from pathlib import Path
import sys


def fingerprint(paths, settings=()):
    # File names matter too: deleting a source or a staged DLL invalidates the build.
    digest = hashlib.sha256(repr(settings).encode())
    def add(path):
        stat = os.stat(path)
        digest.update(repr((str(path), stat.st_size, stat.st_mtime_ns)).encode())

    def fail(error):
        raise error

    for path in paths:
        if os.path.isfile(path):
            add(path)
        elif os.path.isdir(path):
            for root, dirs, names in os.walk(path, onerror=fail):
                dirs[:] = sorted(set(dirs) - {"AppPackages", "__pycache__", ".git"})
                for name in sorted(names):
                    file = os.path.join(root, name)
                    # Shared counter written by build-appx.sh for every architecture.
                    if os.path.normpath(file) != os.path.normpath("app/Megler/build-number.txt"):
                        add(file)
    return digest.hexdigest()


def inputs(arch, config):
    yield from ("Megler.vcxproj", "app/Megler", "core", "tools")
    env = os.environ
    if arch == "x64":
        yield env.get("MEGLER_ARM64_RUNTIME_DLL") or "build/arm64-probe/Release/megler-arm64-runtime.dll"
        yield env.get("MEGLER_ANGLE_DESKTOP") or "build/angle/x64/dist"
        yield env.get("MEGLER_MESA_XBOX") or "build/mesa-xbox/dist"
        if config == "Xbox":
            yield "build/gapps/x86_64/GApps-x64-core.zip"
    else:
        yield env.get("MEGLER_MESA") or ("drivers/mesa-arm64" if arch == "arm64" else "drivers/mesa-arm32")
        yield env.get("MEGLER_ANGLE") or "build/angle/dist"
        yield env.get("MEGLER_ANGLE_MAPS") or "build/angle/maps"
        yield Path(env.get("MEGLER_GECKO") or "../gecko-w10m") / "tools"
    yield "build/android9/apps/android-settings.apk"


def main():
    mode, output, stage, arch, config, sdk = sys.argv[1:]
    stamp = Path(output, "vs", "build.state")
    pending = stamp.with_suffix(".pending")
    payload = [stage, Path(output, "link", "Megler.exe")]
    complete = payload[1].is_file() and all(Path(stage, name).is_file() for name in ("AppxManifest.xml", "Megler.exe"))
    if mode == "check":
        options = sorted((k, v) for k, v in os.environ.items()
                         if k.startswith("MEGLER_") or k in ("JAVA_HOME", "ANDROID_HOME", "ANDROID_SDK_ROOT"))
        source = fingerprint(inputs(arch, config), (arch, config, sdk, options))
        if complete and stamp.is_file() and stamp.read_bytes() == (source + fingerprint(payload)).encode():
            print("current")
            return
        stamp.parent.mkdir(parents=True, exist_ok=True)
        stamp.unlink(missing_ok=True)
        pending.write_bytes(source.encode())
    elif mode == "save" and complete:
        # Use the pre-build source snapshot so edits during compilation are not lost.
        pending.write_bytes(pending.read_bytes() + fingerprint(payload).encode())
        pending.replace(stamp)
    else:
        sys.exit("Megler: incomplete staged application")


if __name__ == "__main__":
    main()

