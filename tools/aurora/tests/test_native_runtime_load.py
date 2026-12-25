import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]
AURORA = ROOT / "aurora"


@unittest.skipUnless(shutil.which("g++") and os.name == "posix", "POSIX C++ compiler required")
class NativeRuntimeLoadTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.marker = self.root / "marker"
        self.library = self.root / "runtime.so"
        fixture = self.root / "library.cpp"
        fixture.write_text('extern "C" int acl_runtime_entry_abi1() { return 42; }\n')
        subprocess.run(["g++", "-shared", "-fPIC", str(fixture), "-o", str(self.library)], check=True)
        harness = self.root / "harness.cpp"
        harness.write_text(
            '#include "native_runtime_load.h"\n'
            '#include <cstdio>\n'
            'int main(int argc, char **argv) {\n'
            '  if (argc != 4) return 99;\n'
            '  auto r = loadNativeRuntime(argv[1], argv[2], "1", argv[3]);\n'
            '  if (!r.entry) { std::puts(r.error.c_str()); return 1; }\n'
            '  return reinterpret_cast<int (*)()>(r.entry)() == 42 ? 0 : 2;\n'
            '}\n')
        self.harness = self.root / "harness"
        subprocess.run(["g++", "-std=c++11", "-I", str(AURORA), str(harness),
                        str(AURORA / "native_runtime_load.cpp"), "-ldl", "-o", str(self.harness)],
                       check=True)

    def invoke(self, entry="acl_runtime_entry_abi1"):
        return subprocess.run([str(self.harness), str(self.marker), str(self.library), entry],
                              text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def test_correct_marker_and_entry(self):
        self.marker.write_text("1\n")
        self.assertEqual(self.invoke().returncode, 0)

    def test_missing_invalid_and_oversized_markers(self):
        self.assertIn("marker is unavailable", self.invoke().stdout)
        for marker in ("", "2\n", "1 \n", "1\njunk", "1" * 33):
            with self.subTest(marker=marker):
                self.marker.write_text(marker)
                result = self.invoke()
                self.assertEqual(result.returncode, 1)
                self.assertIn("marker", result.stdout)

    def test_missing_library_and_wrong_entry(self):
        self.marker.write_text("1\n")
        self.library.unlink()
        self.assertIn("could not be loaded", self.invoke().stdout)
        fixture = self.root / "wrong.cpp"
        fixture.write_text('extern "C" int acl_runtime_entry_abi2() { return 42; }\n')
        subprocess.run(["g++", "-shared", "-fPIC", str(fixture), "-o", str(self.library)], check=True)
        result = self.invoke()
        self.assertEqual(result.returncode, 1)
        self.assertIn("entry is unavailable", result.stdout)


@unittest.skipUnless(shutil.which("gcc") and os.name == "posix", "POSIX C compiler required")
class LauncherStaticTlsTests(unittest.TestCase):
    def test_large_dynamically_loaded_tls_uses_launcher_slots(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            library = root / "library.c"
            library.write_text(
                '#include <stdint.h>\n'
                'extern __thread uintptr_t acl_guest_scratch __attribute__((tls_model("initial-exec")));\n'
                'extern __thread void *acl_guest_tp __attribute__((tls_model("initial-exec")));\n'
                'extern __thread uintptr_t acl_guest_guard __attribute__((tls_model("initial-exec")));\n'
                '__thread char large_runtime_tls[32768];\n'
                'int check(uintptr_t n) {\n'
                '  if (acl_guest_scratch || acl_guest_tp || acl_guest_guard) return 1;\n'
                '  acl_guest_scratch = n; acl_guest_tp = (void *)n; acl_guest_guard = n + 1;\n'
                '  large_runtime_tls[0] = 7;\n'
                '  return acl_guest_scratch != n || acl_guest_tp != (void *)n || '
                'acl_guest_guard != n + 1 || large_runtime_tls[0] != 7;\n'
                '}\n')
            harness = root / "harness.c"
            harness.write_text(
                '#include <dlfcn.h>\n#include <pthread.h>\n#include <stdint.h>\n#include <stdio.h>\n'
                'static int (*check)(uintptr_t);\n'
                'static void *run(void *arg) { return (void *)(uintptr_t)check((uintptr_t)arg); }\n'
                'int main(int argc, char **argv) {\n'
                '  if (argc != 2) return 9;\n'
                '  void *lib = dlopen(argv[1], RTLD_NOW | RTLD_GLOBAL);\n'
                '  if (!lib) { puts(dlerror()); return 1; }\n'
                '  check = dlsym(lib, "check");\n'
                '  if (!check || check(41)) return 2;\n'
                '  pthread_t t; void *result;\n'
                '  if (pthread_create(&t, 0, run, (void *)73) || pthread_join(t, &result)) return 3;\n'
                '  return result ? 4 : 0;\n'
                '}\n')
            so = root / "library.so"
            exe = root / "harness"
            subprocess.run(["gcc", "-shared", "-fPIC", str(library), "-o", str(so)], check=True)
            subprocess.run(["gcc", "-Wl,--export-dynamic", str(harness),
                            str(AURORA / "native_runtime_tls.c"), "-ldl", "-pthread",
                            "-o", str(exe)], check=True)
            result = subprocess.run([str(exe), str(so)], text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


@unittest.skipUnless(shutil.which("g++") and os.name == "posix", "POSIX C++ compiler required")
class SharedPackageRootTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.app_root = self.root / "app"
        self.common_root = self.root / "common"
        self.mount_info = self.root / "mountinfo"
        self.mount_info.write_text("")
        self.app_id = "ru.androidcompatibilitylayer.appmanager"
        self.key = "a" * 64
        self.metadata = self.app_root / self.app_id / "current" / "aurora.pkg"
        self.metadata.parent.mkdir(parents=True)
        self.write_metadata()
        self.native = self.common_root / self.key / "appmanager" / "native"
        self.native.mkdir(parents=True)
        (self.native / ".native-abi").write_text("1\n")
        source = self.root / "library.cpp"
        source.write_text('extern "C" int acl_runtime_entry_abi1() { return 42; }\n')
        subprocess.run(["g++", "-shared", "-fPIC", str(source),
                        "-o", str(self.native / "libacl-runtime-abi1.so")], check=True)
        harness = self.root / "harness.cpp"
        harness.write_text(
            '#include "shared_package_root.h"\n'
            '#include "native_runtime_load.h"\n'
            '#include <cstdio>\n'
            'int main(int argc, char **argv) {\n'
            '  if (argc != 5) return 99;\n'
            '  std::string error;\n'
            '  std::ifstream mounts(argv[4]);\n'
            '  auto root = SharedPackageRoot::forPackage(argv[1], argv[2], argv[3], &error, &mounts);\n'
            '  if (root.empty()) { std::puts(error.c_str()); return 1; }\n'
            '  auto marker = root + "/native/.native-abi";\n'
            '  auto library = root + "/native/libacl-runtime-abi1.so";\n'
            '  auto result = loadNativeRuntime(marker.c_str(), library.c_str(), "1", '
            '                                  "acl_runtime_entry_abi1");\n'
            '  if (!result.entry) { std::puts(result.error.c_str()); return 2; }\n'
            '  return reinterpret_cast<int (*)()>(result.entry)() == 42 ? 0 : 3;\n'
            '}\n')
        self.harness = self.root / "harness"
        subprocess.run(["g++", "-std=c++11", "-I", str(AURORA), str(harness),
                        str(AURORA / "native_runtime_load.cpp"), "-ldl", "-o", str(self.harness)],
                       check=True)

    def write_metadata(self, app_id=None, key=None, extra="", appname="appmanager"):
        app_id = self.app_id if app_id is None else app_id
        key = self.key if key is None else key
        self.metadata.write_text(
            "[general]\nid={}\nversion=0.4.2-8\norgname=ru.androidcompatibilitylayer\n"
            "appname={}\n[certificate]\nid={}\nsubgroup=regular\n{}".format(
                app_id, appname, key, extra))

    def invoke(self, app_id=None):
        return subprocess.run(
            [str(self.harness), app_id or self.app_id, str(self.app_root), str(self.common_root),
             str(self.mount_info)],
            text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def test_loads_only_the_running_packages_certificate_directory(self):
        self.assertEqual(self.invoke().returncode, 0)
        self.write_metadata(key="b" * 64)
        result = self.invoke()
        self.assertEqual(result.returncode, 2)
        self.assertIn("marker is unavailable", result.stdout)

    def test_standalone_with_same_certificate_uses_shared_manager_runtime(self):
        appname = "Android123456789012345678901234"
        self.app_id = "ru.androidcompatibilitylayer." + appname
        self.metadata = self.app_root / self.app_id / "current" / "aurora.pkg"
        self.metadata.parent.mkdir(parents=True)
        self.write_metadata(appname=appname)
        self.assertEqual(self.invoke().returncode, 0)

    def test_scoped_mount_uses_projected_root_only_for_the_same_certificate(self):
        projected = self.common_root / "appmanager" / "native"
        projected.parent.mkdir(parents=True)
        shutil.move(str(self.native), str(projected))
        def mount(source):
            self.mount_info.write_text("5878 5660 253:0 {} {} ro - ext4 /dev/root rw\n".format(
                source, self.common_root))
        mount(self.common_root / self.key)
        self.assertEqual(self.invoke().returncode, 0)
        mount(self.common_root / ("b" * 64))
        result = self.invoke()
        self.assertEqual(result.returncode, 2)
        self.assertIn("marker is unavailable", result.stdout)
        mount(self.common_root)
        self.assertEqual(self.invoke().returncode, 2)

    def test_rejects_missing_mismatched_and_invalid_metadata(self):
        for app_id, key, extra in [
            ("ru.androidcompatibilitylayer.other", self.key, ""),
            (self.app_id, "../" + self.key, ""),
            (self.app_id, self.key.upper(), ""),
            (self.app_id, self.key, "id=" + self.key + "\n"),
        ]:
            with self.subTest(app_id=app_id, key=key, extra=extra):
                self.write_metadata(app_id, key, extra)
                self.assertEqual(self.invoke().returncode, 1)
        self.metadata.write_text("x" * 8193)
        self.assertEqual(self.invoke().returncode, 1)
        self.metadata.unlink()
        self.assertIn("metadata is unavailable", self.invoke().stdout)
        self.assertEqual(self.invoke("../appmanager").returncode, 1)


if __name__ == "__main__":
    unittest.main()
