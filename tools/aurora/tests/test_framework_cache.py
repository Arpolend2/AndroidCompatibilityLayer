import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest


SCRIPT = Path(__file__).resolve().parents[2] / "framework-cache.py"
spec = importlib.util.spec_from_file_location("framework_cache", SCRIPT)
cache = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cache)


class FrameworkCacheTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.cache = self.root / "cache"
        self.output = self.root / "output"
        self.work = self.root / "work"
        self.output.mkdir()
        self.work.mkdir()
        for name, value in (("megler-framework.dex", b"dex"),
                            ("megler-framework-classes2.dex", b"part"),
                            ("megler-stubs.txt", b"stubs")):
            (self.work / name).write_bytes(value)

    def tearDown(self):
        self.tmp.cleanup()

    def test_bundle_integrity_and_clean_comparison(self):
        entry = cache.publish(self.cache, "key", self.work)
        self.assertTrue(cache.valid(entry, "key"))
        cache.install(entry, self.output)
        for name in cache.artifacts(self.work):
            self.assertEqual((self.work / name).read_bytes(), (self.output / name).read_bytes())
        self.assertEqual(cache.publish(self.cache, "key", self.work), entry)
        (self.work / "megler-framework.dex").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "differs"):
            cache.publish(self.cache, "key", self.work)
        (entry / "megler-framework-classes2.dex").write_bytes(b"corrupt")
        self.assertFalse(cache.valid(entry, "key"))

    def test_incomplete_parts_rejected(self):
        (self.work / "megler-framework-classes2.dex").rename(
            self.work / "megler-framework-classes3.dex")
        with self.assertRaisesRegex(ValueError, "Non-contiguous"):
            cache.publish(self.cache, "key", self.work)

    def test_identity_changes_with_sources_and_toolchain(self):
        for name in ("core/framework/src", "core/framework/gen-src",
                     "core/framework/stubs", "core/framework-overlay", "jdk", "tools"):
            (self.root / name).mkdir(parents=True)
        for name in ("build-framework.sh", "framework-sources.py", "framework-cache.py",
                     "list-stubs.py", "framework-finals.py"):
            (self.root / "tools" / name).write_text(name)
        jdk = self.root / "jdk"
        (jdk / "compiler").write_text("one")
        d8 = self.root / "d8.jar"
        android = self.root / "android.jar"
        d8.write_text("d8")
        android.write_text("android")
        source = self.root / "core/framework-overlay/Example.java"
        source.write_text("first")
        key = cache.identity(self.root, jdk, d8, android)
        source.write_text("second")
        self.assertNotEqual(key, cache.identity(self.root, jdk, d8, android))
        source.unlink()
        self.assertNotEqual(key, cache.identity(self.root, jdk, d8, android))
        (jdk / "compiler").write_text("two")
        self.assertNotEqual(key, cache.identity(self.root, jdk, d8, android))

    def test_identity_tracks_final_check_inputs(self):
        for name in ("core/framework/src", "core/framework/gen-src",
                     "core/framework/stubs", "core/framework-overlay", "jdk", "tools"):
            (self.root / name).mkdir(parents=True)
        for name in ("build-framework.sh", "framework-sources.py", "framework-cache.py",
                     "list-stubs.py", "framework-finals.py"):
            (self.root / "tools" / name).write_text(name)
        d8, android = self.root / "d8.jar", self.root / "android.jar"
        d8.write_text("d8")
        android.write_text("android")
        tool, sdk = self.root / "dexdump", self.root / "sdk.jar"
        args = (self.root, self.root / "jdk", d8, android, tool, sdk)
        missing = cache.identity(*args)
        tool.write_text("first tool")
        self.assertNotEqual(missing, cache.identity(*args))
        sdk.write_text("first sdk")
        ready = cache.identity(*args)
        sdk.write_text("second sdk")
        self.assertNotEqual(ready, cache.identity(*args))
        sdk.write_text("first sdk")
        tool.write_text("second tool")
        self.assertNotEqual(ready, cache.identity(*args))
        tool.write_text("first tool")
        (self.root / "tools/framework-finals.py").write_text("changed")
        self.assertNotEqual(ready, cache.identity(*args))

    @unittest.skipIf(os.name == "nt" or not shutil.which("bash"), "requires a POSIX host")
    def test_build_checks_staged_bundle_before_install(self):
        project = self.root / "project"
        sdk, jdk, commands = self.root / "sdk", self.root / "jdk", self.root / "commands"
        for directory in ("core/framework/src", "core/framework/gen-src", "core/framework/stubs",
                          "core/framework-overlay", "tools"):
            (project / directory).mkdir(parents=True)
        for directory in (sdk / "build-tools/29.0.3/lib", sdk / "platforms/android-29",
                          jdk / "bin", commands):
            directory.mkdir(parents=True)
        (sdk / "build-tools/29.0.3/lib/d8.jar").write_text("d8")
        (sdk / "platforms/android-29/android.jar").write_text("sdk")
        shutil.copyfile(SCRIPT, project / "tools/framework-cache.py")
        shutil.copyfile(SCRIPT.parent / "build-framework.sh", project / "tools/build-framework.sh")
        (project / "tools/framework-sources.py").write_text(
            "import pathlib,sys\np=pathlib.Path(sys.argv[3])\n"
            "[(p/n).write_text('') for n in ('stubs.arg','sources.arg','sources.txt')]\n")
        (project / "tools/list-stubs.py").write_text(
            "import pathlib,sys\npathlib.Path(sys.argv[-1]).write_text('stubs')\n")
        (project / "tools/framework-finals.py").write_text(
            "import os,pathlib,sys\n"
            "if os.environ.get('CHANGE_FINAL_SDK'): pathlib.Path(sys.argv[2]).write_text('changed')\n"
            "sys.exit(1 if os.environ.get('FAIL_FINAL_CHECK') else 0)\n")

        def executable(path, text):
            path.write_text("#!/bin/sh\nset -eu\n" + text + "\n")
            path.chmod(0o755)

        executable(commands / "cygpath", 'printf "%s\\n" "$2"')
        executable(commands / "python", 'exec "%s" "$@"' % sys.executable)
        executable(jdk / "bin/javac", "exit 0")
        executable(jdk / "bin/jar", 'touch "$2"')
        executable(jdk / "bin/java",
                   'while [ "$1" != "--output" ]; do shift; done\n'
                   'mkdir -p "$2"\nprintf dex > "$2/classes.dex"')
        executable(sdk / "build-tools/29.0.3/dexdump", "exit 0")
        env = dict(os.environ, PATH=str(commands) + os.pathsep + os.environ["PATH"],
                   MEGLER_JDK=str(jdk), MEGLER_ANDROID_SDK=str(sdk),
                   MEGLER_BUILD_TOOLS_VERSION="29.0.3", MEGLER_ANDROID_PLATFORM="android-29",
                   MEGLER_PYTHON=sys.executable)
        script = project / "tools/build-framework.sh"

        def run(*args, **extra):
            return subprocess.run(["bash", str(script), *args], env=dict(env, **extra),
                                  text=True, capture_output=True)

        changed = run("--force", CHANGE_FINAL_SDK="1")
        self.assertNotEqual(changed.returncode, 0, changed.stdout + changed.stderr)
        self.assertIn("changed during final-method check", changed.stderr)
        output = project / "build/framework/megler-framework.dex"
        self.assertFalse(output.exists())
        built = run("--force")
        self.assertEqual(built.returncode, 0, built.stdout + built.stderr)
        output.write_bytes(b"previous")
        rejected = run(FAIL_FINAL_CHECK="1")
        self.assertNotEqual(rejected.returncode, 0, rejected.stdout + rejected.stderr)
        self.assertEqual(output.read_bytes(), b"previous")
        restored = run()
        self.assertEqual(restored.returncode, 0, restored.stdout + restored.stderr)
        self.assertEqual(output.read_bytes(), b"dex")


if __name__ == "__main__":
    unittest.main()
