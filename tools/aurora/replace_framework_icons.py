#!/usr/bin/env python3
"""Replace mapped framework PNGs with references to Aurora theme icons."""
import argparse
import os
import re
import struct
import tempfile
import zipfile
from pathlib import Path

MARKER = b"ACL-THEME-ICON-1:"


def mappings(icons_java, names_java):
    icons = Path(icons_java).read_text(encoding="utf-8")
    names = Path(names_java).read_text(encoding="utf-8")
    theme_names = dict(re.findall(r'(\w+)\s*=\s*"(icon-[\w-]+)"', names))
    platform = icons.split("static String iconFor(", 1)[1].split(
        "        switch (name) {", 2
    )
    if len(platform) != 3:
        raise ValueError("Platform icon mapping structure changed")
    platform = platform[0] + platform[1]
    tokens = re.findall(
        r'case (?:android\.R\.drawable\.(\w+)|"(\w+)"):|return SystemThemeIcons\.(\w+);',
        platform,
    )
    pending = []
    result = {}
    for public, private, theme in tokens:
        drawable = public or private
        if drawable:
            pending.append(drawable)
        else:
            if theme not in theme_names or not pending:
                raise ValueError("Invalid system icon mapping: " + theme)
            for name in pending:
                if name in result and result[name] != theme_names[theme]:
                    raise ValueError("Conflicting system icon mapping: " + name)
                result[name] = theme_names[theme]
            pending.clear()
    if pending or not result:
        raise ValueError("Incomplete system icon mappings")
    return result


def rewrite(source, destination, icon_map):
    count = 0
    original_bytes = 0
    marker_bytes = 0
    with zipfile.ZipFile(source) as src, zipfile.ZipFile(destination, "w") as dst:
        dst.comment = src.comment
        for info in src.infolist():
            path = info.filename
            if (path.startswith("res/drawable-") and
                    path.rsplit("/", 1)[-1] == "default_wallpaper.png"):
                continue
            data = src.read(info)
            name = Path(path).name
            if path.startswith("res/drawable-") and name.endswith(".png") and not name.endswith(".9.png"):
                icon = icon_map.get(name[:-4])
                if icon:
                    if len(data) < 24 or data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
                        raise ValueError("Invalid PNG: " + path)
                    width, height = struct.unpack(">II", data[16:24])
                    if not (0 < width <= 1024 and 0 < height <= 1024):
                        raise ValueError("Invalid icon dimensions: " + path)
                    original_bytes += len(data)
                    data = MARKER + f"{icon}:{width}:{height}\n".encode("ascii")
                    marker_bytes += len(data)
                    info.compress_type = zipfile.ZIP_DEFLATED
                    count += 1
            dst.writestr(info, data)
    if not count:
        raise ValueError("No matching framework icons in " + str(source))
    return count, original_bytes, marker_bytes


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source")
    parser.add_argument("destination")
    parser.add_argument("icons_java")
    parser.add_argument("names_java")
    args = parser.parse_args()
    destination = Path(args.destination)
    with tempfile.TemporaryDirectory(prefix=".acl-icons-", dir=str(destination.parent)) as temporary:
        candidate = Path(temporary) / "framework-res.apk"
        count, old, new = rewrite(args.source, candidate, mappings(args.icons_java, args.names_java))
        os.replace(candidate, destination)
    print(f"Framework icons: replaced {count} PNGs ({old} bytes) with {new} bytes of references")


if __name__ == "__main__":
    main()
