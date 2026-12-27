#!/usr/bin/env python3
import contextlib
import importlib.util
import io
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock


path = Path(__file__).resolve().with_name("prebuilt-cache.py")
spec = importlib.util.spec_from_file_location("prebuilt_cache", path)
cache = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cache)
ffmpeg_spec = importlib.util.spec_from_file_location(
    "prepare_ffmpeg8", path.parents[1] / "prepare-ffmpeg8.py")
ffmpeg = importlib.util.module_from_spec(ffmpeg_spec)
ffmpeg_spec.loader.exec_module(ffmpeg)


class PrebuiltCacheTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)
        self.old_root, self.old_cache = cache.ROOT, cache.CACHE
        cache.ROOT = self.root
        cache.CACHE = self.root / "cache"
        self.old_cwd = Path.cwd()

    def tearDown(self):
        os.chdir(self.old_cwd)
        cache.ROOT, cache.CACHE = self.old_root, self.old_cache
        self.temp.cleanup()

    @unittest.skipUnless(os.name == "posix", "requires POSIX shell")
    def test_sqlite_launcher_preserves_other_compiler_launchers(self):
        wrapper = self.root / "wrapper"
        wrapper.write_text('#!/bin/sh\nprintf "wrapper\\n" >> "$CALLS"\nshift\nexec "$@"\n')
        wrapper.chmod(0o755)
        compiler = self.root / "compiler"
        compiler.write_text('#!/bin/sh\nprintf "compiler %s\\n" "$*" >> "$CALLS"\n')
        compiler.chmod(0o755)
        python = self.root / "python"
        python.write_text('#!/bin/sh\nprintf "sqlite %s\\n" "$*" >> "$CALLS"\n')
        python.chmod(0o755)
        calls = self.root / "calls"
        env = dict(os.environ, CALLS=str(calls))
        launcher = path.with_name("sqlite-cache-launcher.sh")

        def run(prefix, source):
            calls.write_text("")
            subprocess.run(["sh", str(launcher), str(python), "cache.py",
                            str(len(prefix)), *prefix, str(compiler), "-c", source],
                           env=env, check=True)
            return calls.read_text()

        ordinary = run([str(wrapper), "--option"], "core/src/example.c")
        self.assertIn("wrapper\ncompiler -c core/src/example.c", ordinary)
        sqlite = run([str(wrapper), "--option"], "core/src/sqlite/mg_sqlite3.c")
        self.assertEqual(sqlite, f"sqlite cache.py sqlite {compiler} -c core/src/sqlite/mg_sqlite3.c\n")
        self.assertEqual(run([], "core/src/example.c"), "compiler -c core/src/example.c\n")

    def test_sqlite_hit_invalidation_and_corruption(self):
        compiler = shutil.which("cc")
        self.assertIsNotNone(compiler)
        source = self.root / "mg_sqlite3.c"
        header = self.root / "value.h"
        source.write_text('#include "value.h"\nint value(void) { return VALUE; }\n')
        header.write_text("#define VALUE 1\n")

        def compile_in(name, extra=()):
            directory = self.root / name
            directory.mkdir(exist_ok=True)
            os.chdir(directory)
            args = [compiler, "-g", "-MD", "-MF", "sqlite.d", "-MT", "sqlite.o",
                    "-o", "sqlite.o", "-c", str(source)] + list(extra)
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                cache.sqlite(args)
            self.assertTrue((directory / "sqlite.d").exists())
            return output.getvalue(), cache.digest(directory / "sqlite.o")

        first, original = compile_in("first")
        second, restored = compile_in("second")
        self.assertIn("cache miss", first)
        self.assertIn("cache hit", second)
        self.assertEqual(original, restored)
        changed_flags, _ = compile_in("flags", ["-DUNUSED=1"])
        self.assertIn("cache miss", changed_flags)
        header.write_text("#define VALUE 2\n")
        changed_header, changed = compile_in("header")
        self.assertIn("cache miss", changed_header)
        self.assertNotEqual(original, changed)
        for entry in (cache.CACHE / "sqlite").iterdir():
            if entry.is_dir():
                (entry / "sqlite.o").write_bytes(b"corrupt")
        rebuilt, rebuilt_digest = compile_in("corrupt")
        self.assertIn("cache miss", rebuilt)
        self.assertEqual(changed, rebuilt_digest)

    def test_package_version_is_removed_from_sqlite_build_and_key(self):
        compiler = shutil.which("cc")
        self.assertIsNotNone(compiler)
        wrapper = self.root / "cc-wrapper"
        wrapper.write_text(
            '#!/bin/sh\n'
            'if [ "${RPM_PACKAGE_VERSION+x}" ] || [ "${RPM_PACKAGE_RELEASE+x}" ]; then\n'
            '  exit 73\n'
            'fi\n'
            'exec "' + compiler + '" "$@"\n')
        wrapper.chmod(0o755)
        source = self.root / "mg_sqlite3.c"
        source.write_text("int value(void) { return 1; }\n")

        def compile_with(version, release, cc, extra=()):
            with mock.patch.dict(os.environ, {"RPM_PACKAGE_VERSION": version,
                                              "RPM_PACKAGE_RELEASE": release}):
                result = io.StringIO()
                with contextlib.redirect_stdout(result):
                    cache.sqlite([str(cc), "-MD", "-MF", str(self.root / "sqlite.d"),
                                  "-MT", "sqlite.o", "-o", str(self.root / "sqlite.o"),
                                  "-c", str(source)] + list(extra))
                return result.getvalue()

        self.assertIn("cache miss", compile_with("0.4.0", "13", wrapper))
        self.assertIn("cache hit", compile_with("0.5.0", "14", wrapper))
        self.assertIn("cache miss", compile_with("0.5.0", "14", wrapper, ["-DPACKAGE_VERSION=14"]))
        other = self.root / "other-cc-wrapper"
        other.write_text(wrapper.read_text())
        other.chmod(0o755)
        self.assertIn("cache miss", compile_with("0.5.0", "14", other))

    def test_package_version_does_not_hide_other_environment_inputs(self):
        first = {"RPM_PACKAGE_VERSION": "1", "RPM_PACKAGE_RELEASE": "2",
                 "RPM_PACKAGE_NAME": "app", "CFLAGS": "-O2"}
        second = dict(first, RPM_PACKAGE_VERSION="3", RPM_PACKAGE_RELEASE="4")
        self.assertEqual(cache.library_environment(first), cache.library_environment(second))
        self.assertNotEqual(cache.library_environment(first),
                            cache.library_environment(dict(second, CFLAGS="-O0")))
        self.assertNotEqual(cache.library_environment(first),
                            cache.library_environment(dict(second, RPM_PACKAGE_NAME="other")))

    def test_ffmpeg_commands_use_package_independent_environment(self):
        archive = self.root / "source.tar.gz"
        archive.write_bytes(b"fixture")
        output = self.root / "out"
        seen = []

        def run(command, **kwargs):
            environment = kwargs["env"]
            self.assertNotIn("RPM_PACKAGE_VERSION", environment)
            self.assertNotIn("RPM_PACKAGE_RELEASE", environment)
            self.assertEqual(environment["RPM_PACKAGE_NAME"], "app")
            seen.append(Path(command[0]).name)
            if command[:2] == ["make", "install"]:
                prefix = Path(environment["DESTDIR"]) / "usr"
                for name in ("include/libavcodec/avcodec.h", "include/libavutil/avconfig.h",
                             "include/libavformat/avformat.h", "lib/libavformat-acl.so.62",
                             "lib/libavcodec-acl.so.62", "lib/libavutil-acl.so.60"):
                    file = prefix / name
                    file.parent.mkdir(parents=True, exist_ok=True)
                    file.write_bytes(b"fixture")

        def extract(_archive, source):
            (source / "COPYING.LGPLv2.1").write_text("license")

        args = ["prepare-ffmpeg8.py", "--arch=x86_64", "--cc=cc", "--ar=ar",
                "--ranlib=ranlib", "--nm=nm", "--strip=strip", "--output=" + str(output)]
        with mock.patch.dict(os.environ, {"RPM_PACKAGE_VERSION": "1",
                                         "RPM_PACKAGE_RELEASE": "2",
                                         "RPM_PACKAGE_NAME": "app"}), \
             mock.patch.object(sys, "argv", args), \
             mock.patch.object(ffmpeg, "ROOT", self.root), \
             mock.patch.object(ffmpeg, "ARCHIVE", archive), \
             mock.patch.object(ffmpeg, "SHA256", cache.digest(archive)), \
             mock.patch.object(ffmpeg, "extract_source", side_effect=extract), \
             mock.patch.object(ffmpeg.subprocess, "check_output", return_value="gcc"), \
             mock.patch.object(ffmpeg.subprocess, "run", side_effect=run):
            ffmpeg.main()
        self.assertEqual(seen, ["patch", "configure", "make", "make"])
        self.assertTrue((output / "ACL-FFMPEG8.txt").is_file())

    def test_ffmpeg_quick_key_ignores_package_version_not_build_inputs(self):
        archive = self.root / "source.tar.gz"
        archive.write_bytes(b"fixture")
        (self.root / ".git").mkdir()
        output = self.root / "out"

        def fake_toolchain(cc, tools, environment):
            return {"tools": [cc], "specs": "specs", "environment": environment,
                    "extra_specs": []}

        def quick(version, release, cc="cc", flags="-O2"):
            args = ["prepare-ffmpeg8.py", "--arch=x86_64", "--cc=" + cc, "--ar=ar",
                    "--ranlib=ranlib", "--nm=nm", "--strip=strip", "--output=" + str(output)]
            with mock.patch.dict(os.environ, {"RPM_PACKAGE_VERSION": version,
                                             "RPM_PACKAGE_RELEASE": release,
                                             "CFLAGS": flags}), \
                 mock.patch.object(sys, "argv", args), \
                 mock.patch.object(ffmpeg.subprocess, "check_output", return_value="gcc"), \
                 mock.patch.object(ffmpeg.cache, "toolchain", side_effect=fake_toolchain), \
                 mock.patch.object(ffmpeg, "search_directories", return_value=[]), \
                 mock.patch.object(ffmpeg, "directory_inventory", return_value="inventory"), \
                 mock.patch.object(ffmpeg, "output_is_current", return_value=True) as current:
                ffmpeg.main()
            return current.call_args.args[1]

        with mock.patch.object(ffmpeg, "ROOT", self.root), \
             mock.patch.object(ffmpeg, "ARCHIVE", archive), \
             mock.patch.object(ffmpeg, "SHA256", cache.digest(archive)):
            original = quick("0.4.0", "13")
            self.assertEqual(original, quick("0.5.0", "14"))
            self.assertNotEqual(original, quick("0.5.0", "14", cc="other-cc"))
            self.assertNotEqual(original, quick("0.5.0", "14", flags="-O0"))

    def test_fingerprint_detects_link_retarget(self):
        target1 = self.root / "a"
        target2 = self.root / "b"
        target1.write_bytes(b"same")
        target2.write_bytes(b"same")
        link = self.root / "link"
        link.symlink_to(target1.name)
        before = cache.fingerprint(link)
        link.unlink()
        intermediate = self.root / "intermediate"
        intermediate.symlink_to(target1.name)
        link.symlink_to(intermediate.name)
        nested_before = cache.fingerprint(link)
        self.assertNotEqual(before, nested_before)
        intermediate.unlink()
        intermediate.symlink_to(target2.name)
        self.assertNotEqual(nested_before, cache.fingerprint(link))
        target2.unlink()
        with self.assertRaises(ValueError):
            cache.fingerprint(link)

    def test_ffmpeg_dependencies_include_headers_and_link_inputs(self):
        work = self.root / "work"
        build = work / "build"
        build.mkdir(parents=True)
        header = self.root / "sysroot" / "test.h"
        header.parent.mkdir()
        header.write_text("#define TEST 1\n")
        library = self.root / "sysroot" / "libtest.so"
        library.write_bytes(b"library")
        (build / "object.o").write_bytes(b"object")
        (build / "object.d").write_text("object.o: " + str(header) + "\n")
        result = ffmpeg.dependencies(build, work, str(library) + "\n")
        self.assertEqual({item["path"] for item in result}, {str(header), str(library)})
        (build / "missing.o").write_bytes(b"object")
        with self.assertRaisesRegex(ValueError, "missing FFmpeg dependency file"):
            ffmpeg.dependencies(build, work, str(library) + "\n")
        (build / "missing.o").unlink()
        header.unlink()
        with self.assertRaises(ValueError):
            ffmpeg.dependencies(build, work, str(library) + "\n")

    def test_artifact_integrity(self):
        artifact = self.root / "artifact"
        artifact.write_bytes(b"valid")
        with cache.lock("ffmpeg"):
            cache.publish("ffmpeg", "key", {"ffmpeg.tar.gz": artifact}, {"base": "key"})
        entry = cache.CACHE / "ffmpeg" / "key"
        self.assertIsNotNone(cache.read_entry(entry))
        (entry / "ffmpeg.tar.gz").write_bytes(b"damaged")
        self.assertIsNone(cache.read_entry(entry))

    def test_ffmpeg_search_paths_and_namespace_changes(self):
        include = self.root / "include"
        lib = self.root / "lib"
        include.mkdir()
        lib.mkdir()
        flags = {"CFLAGS": "-I" + str(include), "LDFLAGS": "-L" + str(lib), "CPPFLAGS": ""}
        with mock.patch.dict(os.environ, flags):
            paths = ffmpeg.search_directories(shutil.which("cc"), "", "x86_64")
        self.assertIn(str(include), paths)
        self.assertIn(str(lib), paths)
        with mock.patch.dict(os.environ, {"CFLAGS": "-o" + str(self.root / "output")}):
            with self.assertRaisesRegex(ValueError, "unsupported flags"):
                ffmpeg.search_directories(shutil.which("cc"), "", "x86_64")
        roots = [str(include), str(lib)]
        before = ffmpeg.directory_inventory(roots)
        header = include / "close_range.h"
        header.write_text("#define TEST 1\n")
        with_header = ffmpeg.directory_inventory(roots)
        self.assertNotEqual(before, with_header)
        library = lib / "libtest.so"
        library.write_bytes(b"library")
        with_library = ffmpeg.directory_inventory(roots)
        self.assertNotEqual(with_header, with_library)
        link = include / "link"
        link.symlink_to(header.name)
        with_link = ffmpeg.directory_inventory(roots)
        self.assertNotEqual(with_library, with_link)
        link.unlink()
        link.symlink_to("../lib/libtest.so")
        self.assertNotEqual(with_link, ffmpeg.directory_inventory(roots))
        link.unlink()
        link.symlink_to("/")
        with self.assertRaisesRegex(ValueError, "filesystem root"):
            ffmpeg.directory_inventory(roots)

    def test_ffmpeg_output_state_requires_unchanged_inputs_and_artifacts(self):
        output = self.root / "out"
        output.mkdir()
        artifact = output / "library.so"
        artifact.write_bytes(b"library")
        header = self.root / "header.h"
        header.write_text("header")
        inputs = [cache.fingerprint(header)]
        secret = "unrelated-environment-secret"
        quick = cache.key({"namespace": "original", "environment": {"TOKEN": secret}})
        paths = [str(self.root / "search")]
        inventory = ffmpeg.directory_inventory(paths)
        ffmpeg.write_state(output, quick, inputs, "core", paths, inventory, [],
                           {"CFLAGS": cache.key("-O2")})
        self.assertNotIn(secret, (output / ffmpeg.STATE).read_text())
        self.assertTrue(ffmpeg.output_is_current(output, quick))
        self.assertTrue(ffmpeg.output_is_current(output, None, "core", {}))
        self.assertTrue(ffmpeg.output_is_current(output, None, "core", {"CFLAGS": "-O2"}))
        self.assertFalse(ffmpeg.output_is_current(output, None, "core", {"CFLAGS": "-O0"}))
        self.assertFalse(ffmpeg.output_is_current(output, cache.key({"namespace": "changed"})))
        self.assertFalse(ffmpeg.output_is_current(output, None, "changed", {}))
        (self.root / "search").mkdir()
        self.assertFalse(ffmpeg.output_is_current(output, None, "core", {}))
        artifact.write_bytes(b"corrupt")
        self.assertFalse(ffmpeg.output_is_current(output, quick))
        artifact.write_bytes(b"library")
        header.write_text("changed")
        self.assertFalse(ffmpeg.output_is_current(output, quick))


if __name__ == "__main__":
    unittest.main()
