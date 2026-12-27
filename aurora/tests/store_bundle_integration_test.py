#!/usr/bin/env python3
"""Generate fixtures with aapt/smali, then test the built manager's bundle importer.

Generate: python3 store_bundle_integration_test.py --fixtures DIR --generate --framework framework-res.apk
Test:     python3 store_bundle_integration_test.py --fixtures DIR --manager path/to/manager
Merge:    python3 store_bundle_integration_test.py --fixtures DIR --commit-test path/to/install_request_real_test
"""
import argparse
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zipfile


def generate(root, framework):
    root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temporary:
        work = Path(temporary)
        smali = work / "smali"
        smali.mkdir()
        (smali / "Main.smali").write_text(
            ".class public Lorg/example/splitfixture/Main;\n"
            ".super Landroid/app/Activity;\n"
            ".method public constructor <init>()V\n"
            "    .registers 1\n"
            "    invoke-direct {p0}, Landroid/app/Activity;-><init>()V\n"
            "    return-void\n"
            ".end method\n", encoding="utf-8")
        subprocess.run(["smali", "assemble", str(smali), "-o", str(work / "classes.dex")], check=True)
        for name, package, version, split, config_for in (
            ("base", "org.example.splitfixture", 7, None, None),
            ("split", "org.example.splitfixture", 7, "config.en", None),
            ("wrong-version", "org.example.splitfixture", 8, "config.en", None),
            ("wrong-package", "org.example.otherfixture", 7, "config.en", None),
            ("missing-parent", "org.example.splitfixture", 7, "feature.config.en", "feature"),
        ):
            manifest = work / "AndroidManifest.xml"
            split_attribute = ' split="{}"'.format(split) if split else ""
            if config_for:
                split_attribute += ' configForSplit="{}"'.format(config_for)
            application = (
                '<application android:hasCode="false"/>'
                if split else
                '<application android:hasCode="true"><activity android:name=".Main" android:exported="true">'
                '<intent-filter><action android:name="android.intent.action.MAIN"/>'
                '<category android:name="android.intent.category.LAUNCHER"/></intent-filter>'
                '</activity></application>'
            )
            manifest.write_text(
                '<manifest xmlns:android="http://schemas.android.com/apk/res/android" '
                'package="{}" android:versionCode="{}"{}>{}</manifest>'.format(
                    package, version, split_attribute, application), encoding="utf-8")
            apk = root / (name + ".apk")
            subprocess.run(["aapt", "package", "-f", "-M", str(manifest), "-I", framework,
                            "-F", str(apk)], check=True)
            if not split:
                with zipfile.ZipFile(apk, "a") as archive:
                    archive.write(work / "classes.dex", "classes.dex")


def test(root, manager, session):
    base = (root / "base.apk").read_bytes()
    split = (root / "split.apk").read_bytes()
    with zipfile.ZipFile(root / "split.apk") as archive:
        manifest = archive.read("AndroidManifest.xml")
    encoding = next(text for text in ("utf-8", "utf-16-le") if "config.en".encode(text) in manifest)
    large_splits = []
    for i in range(97):
        name = "part.{:04d}".format(i)
        with tempfile.SpooledTemporaryFile() as apk:
            with zipfile.ZipFile(apk, "w") as archive:
                archive.writestr("AndroidManifest.xml",
                                 manifest.replace("config.en".encode(encoding), name.encode(encoding)))
            apk.seek(0)
            large_splits.append((name + ".apk", apk.read()))
    cases = {
        "valid": [("base.apk", base), ("config.en.apk", split)],
        "base-only": [("base.apk", base)],
        "wrong-version": [("base.apk", base), ("config.en.apk", (root / "wrong-version.apk").read_bytes())],
        "wrong-package": [("base.apk", base), ("config.en.apk", (root / "wrong-package.apk").read_bytes())],
        "duplicate-split": [("base.apk", base), ("config.en.apk", split), ("other.apk", split)],
        "duplicate-base": [("base.apk", base), ("other.apk", base)],
        "traversal": [("base.apk", base), ("../config.en.apk", split)],
        "large-session": [("acl-session", b""), ("base.apk", base)] + large_splits[:96],
        "too-many": [("acl-session", b""), ("base.apk", base)] + large_splits,
        "inherit-session": [("acl-inherit", b""), ("config.en.apk", split)],
        "not-inherit": [("acl-session", b""), ("config.en.apk", split)],
        "inherit-wrong-version": [("acl-inherit", b""), ("config.en.apk", split),
                                  ("other.apk", (root / "wrong-version.apk").read_bytes())],
        "oversized": [("base.apk", base), ("config.en.apk", split)],
        "filtered": [("base.apk", base), ("config.en.apk", split)],
        "xapk-valid": [
            ("base.apk", base),
            ("config.en.apk", split),
            ("manifest.json", json.dumps({
                "package_name": "org.example.splitfixture",
                "expansions": [{
                    "file": "Android/obb/org.example.splitfixture/main.7.org.example.splitfixture.obb",
                    "install_path": "Android/obb/org.example.splitfixture/main.7.org.example.splitfixture.obb",
                }],
            }).encode("utf-8")),
            ("Android/obb/org.example.splitfixture/main.7.org.example.splitfixture.obb", b"fixture expansion"),
        ],
        "xapk-mapped": [
            ("base.apk", base),
            ("config.en.apk", split),
            ("manifest.json", json.dumps({
                "package_name": "org.example.splitfixture",
                "expansions": [
                    {"file": "assets/main.obb",
                     "install_path": "Android/obb/org.example.splitfixture/main.obb"},
                    {"file": "assets/data.bin",
                     "install_path": "Android/data/org.example.splitfixture/files/data.bin"},
                ],
            }).encode("utf-8")),
            ("assets/", b""),
            ("assets/main.obb", b"mapped obb"),
            ("assets/data.bin", b"mapped data"),
        ],
        "xapk-unreferenced": [
            ("base.apk", base),
            ("unused.obb", b"not declared"),
        ],
        "xapk-collision": [
            ("base.apk", base),
            ("manifest.json", json.dumps({
                "package_name": "org.example.splitfixture",
                "expansions": [
                    {"file": "first.obb",
                     "install_path": "Android/obb/org.example.splitfixture/main.obb"},
                    {"file": "second.obb",
                     "install_path": "Android/obb/org.example.splitfixture/main.obb"},
                ],
            }).encode("utf-8")),
            ("first.obb", b"first"),
            ("second.obb", b"second"),
        ],
        "xapk-traversal": [
            ("base.apk", base),
            ("Android/obb/org.example.splitfixture/../../escape.obb", b"not allowed"),
        ],
        "xapk-missing-expansion": [
            ("base.apk", base),
            ("manifest.json", json.dumps({
                "package_name": "org.example.splitfixture",
                "expansions": [{
                    "file": "Android/obb/org.example.splitfixture/missing.obb",
                    "install_path": "Android/obb/org.example.splitfixture/missing.obb",
                }],
            }).encode("utf-8")),
        ],
        "xapk-mismatched-package": [
            ("base.apk", base),
            ("config.en.apk", (root / "wrong-package.apk").read_bytes()),
        ],
        "corrupt": None,
    }
    if session:
        cases["java-session"] = None
    for name, entries in cases.items():
        with tempfile.TemporaryDirectory(prefix="store-bundle-test-") as temporary:
            work = Path(temporary)
            data = work / "data"
            data.mkdir()
            is_xapk = name.startswith("xapk-")
            source = work / ("input.xapk" if is_xapk else "input.apks")
            snapshot = work / ("copy.xapk" if is_xapk else "copy.apks")
            if name == "java-session":
                source.write_bytes(session.read_bytes())
            elif entries is None:
                source.write_bytes(b"not a zip")
            else:
                with zipfile.ZipFile(source, "w", zipfile.ZIP_STORED) as archive:
                    for filename, contents in entries:
                        archive.writestr(filename, contents)
            if name == "oversized":
                contents = bytearray(source.read_bytes())
                first = contents.index(b"PK\x01\x02")
                second = contents.index(b"PK\x01\x02", first + 4)
                struct.pack_into("<I", contents, second + 24, 512 * 1024 * 1024 + 1)
                source.write_bytes(contents)
            command = [manager, "--unpack-store-xapk" if is_xapk else "--unpack-store-bundle",
                       str(work), str(data), str(source),
                       str(snapshot), str(work / "base.apk"), str(work / "splits"),
                       "160", "ru" if name == "filtered" else "en"]
            result = subprocess.run(command, capture_output=True, text=True, timeout=60,
                                    env={**os.environ, "QT_QPA_PLATFORM": "minimal", "LC_ALL": "C"})
            if name in ("large-session", "inherit-session"):
                assert result.returncode == 0, (name, result.stdout, result.stderr)
                report = json.loads(result.stdout)
                assert report["ok"] and report["package"] == "org.example.splitfixture"
                assert report["inheritSplits"] == (name == "inherit-session")
                assert report["versionCode"] == 7
                assert not snapshot.exists()
                if name == "large-session":
                    assert (work / "base.apk").read_bytes() == base
                    assert len(report["splits"]) == 96
                    for filename, contents in large_splits[:96]:
                        assert (work / "splits" / ("split_" + filename)).read_bytes() == contents
                else:
                    assert not (work / "base.apk").exists()
                    assert (work / "splits" / "split_config.en.apk").read_bytes() == split
            elif name in ("valid", "base-only", "java-session", "xapk-valid", "xapk-mapped"):
                assert result.returncode == 0, (name, result.stdout, result.stderr)
                report = json.loads(result.stdout)
                assert report["ok"] and report["package"] == "org.example.splitfixture"
                assert len(report["splits"]) == (0 if name == "base-only" else 1)
                assert (work / "base.apk").read_bytes() == base
                if name != "base-only":
                    assert (work / "splits" / "split_config.en.apk").read_bytes() == split
                assert not snapshot.exists()
                if name == "xapk-valid":
                    obb = data / "apps" / "org.example.splitfixture" / "sdcard" / "Android" / "obb" / \
                        "org.example.splitfixture" / "main.7.org.example.splitfixture.obb"
                    assert obb.read_bytes() == b"fixture expansion"
                    assert len(report["expansions"]) == 1 and "to" in report["expansions"][0]
                if name == "xapk-mapped":
                    own = data / "apps" / "org.example.splitfixture" / "sdcard" / "Android"
                    assert (own / "obb" / "org.example.splitfixture" / "main.obb").read_bytes() == b"mapped obb"
                    assert (own / "data" / "org.example.splitfixture" / "files" / "data.bin").read_bytes() == b"mapped data"
                    assert len(report["expansions"]) == 2
            else:
                assert result.returncode != 0, (name, result.stdout, result.stderr)
                if name == "filtered":
                    assert "cannot retain every split" in result.stdout, (result.stdout, result.stderr)
            print("{}: OK".format(name))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--fixtures", type=Path, required=True)
    parser.add_argument("--generate", action="store_true")
    parser.add_argument("--framework")
    parser.add_argument("--manager")
    parser.add_argument("--commit-test", help="optional install_request_real_test executable")
    parser.add_argument("--session", type=Path, help="optional .apks produced by the Java session packer")
    args = parser.parse_args()
    if args.generate:
        if not args.framework:
            parser.error("--generate requires --framework")
        generate(args.fixtures, args.framework)
    if args.manager:
        test(args.fixtures, args.manager, args.session)
    if args.commit_test:
        subprocess.run([args.commit_test, str(args.fixtures / "base.apk"),
                        "org.example.splitfixture", str(args.fixtures)], check=True, timeout=60)
    if not args.generate and not args.manager and not args.commit_test:
        parser.error("specify --generate, --manager or --commit-test")
