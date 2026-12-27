import ctypes
import hashlib
import os
import re
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[1] / "split-runtime-debug.cmake"
TOOLS = ("gcc", "g++", "cmake", "objcopy", "strip", "readelf", "addr2line", "nm", "make")


@unittest.skipUnless(all(shutil.which(tool) for tool in TOOLS), "ELF build tools required")
class SplitRuntimeDebugTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / "fixture.c"
        self.binary = self.root / "runtime"
        self.output = self.root / "packaged-runtime"
        self.debug_dir = self.root / "debug-symbols"

    def compile_fixture(self, value):
        self.source.write_text(
            "int answer(void) { return %d; }\nint main(void) { return answer(); }\n" % value
        )
        subprocess.run(["gcc", "-g", "-O0", str(self.source), "-o", str(self.binary)], check=True)

    def split(self, strip="strip"):
        return subprocess.run(
            ["cmake", "-DINPUT=" + str(self.binary), "-DOUTPUT=" + str(self.output),
             "-DDEBUG_DIR=" + str(self.debug_dir), "-DOBJCOPY=objcopy", "-DSTRIP=" + strip,
             "-P", str(SCRIPT)],
            text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE
        )

    def test_stripped_runtime_resolves_matching_symbols_and_preserves_old_builds(self):
        self.compile_fixture(1)
        original_hash = hashlib.sha256(self.binary.read_bytes()).hexdigest()
        result = self.split()
        self.assertEqual(result.returncode, 0, result.stderr)
        debug = self.debug_dir / ("runtime." + original_hash + ".debug")
        self.assertTrue(debug.is_file())
        sections = subprocess.check_output(["readelf", "-SW", str(self.output)], text=True)
        self.assertNotIn(".debug_info", sections)
        self.assertIn(".gnu_debuglink", sections)
        debug_sections = subprocess.check_output(
            ["readelf", "-SW", str(debug)], text=True, stderr=subprocess.DEVNULL
        )
        self.assertIn(".debug_info", debug_sections)
        shutil.copy(debug, self.root / debug.name)
        address = next(
            line.split()[0]
            for line in subprocess.check_output(["nm", str(self.output)], text=True).splitlines()
            if line.endswith(" T answer")
        )
        location = subprocess.check_output(
            ["addr2line", "-e", str(self.output), address], text=True
        ).strip()
        self.assertTrue(location.endswith("fixture.c:1"), location)
        self.assertEqual(self.split().returncode, 0)
        old_debug = debug.read_bytes()
        self.compile_fixture(2)
        self.assertEqual(self.split().returncode, 0)
        self.assertEqual(debug.read_bytes(), old_debug)
        self.assertEqual(len(list(self.debug_dir.glob("*.debug"))), 2)

    def test_failure_does_not_replace_existing_output(self):
        self.compile_fixture(1)
        self.output.write_bytes(b"existing output")
        result = self.split(strip=str(self.root / "missing-strip"))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Could not strip runtime debug symbols", result.stderr)
        self.assertEqual(self.output.read_bytes(), b"existing output")

    def test_shared_webview_bridge_load_and_failures(self):
        source_dir = SCRIPT.parents[2] / "aurora"
        fixture = self.root / "bridge.cpp"
        probe = self.root / "bridge-probe.cpp"
        good = self.root / "bridge.so"
        bad = self.root / "missing-entry.so"
        fixture.write_text('extern "C" int acl_webview_bridge_abi1() { return 42; }\n')
        subprocess.run(["g++", "-shared", "-fPIC", str(fixture), "-o", str(good)], check=True)
        good.chmod(0o644)
        fixture.write_text('extern "C" int unrelated() { return 0; }\n')
        subprocess.run(["g++", "-shared", "-fPIC", str(fixture), "-o", str(bad)], check=True)
        probe.write_text(
            '#include "native_runtime_load.h"\n'
            '#include <dlfcn.h>\n#include <iostream>\n'
            'int main(int argc, char **argv) { '
            'auto result = loadNativeWebViewBridge(argv[1]); '
            'if (!result.entry) { std::cerr << result.error; return 1; } '
            'auto f = reinterpret_cast<int (*)()>(result.entry); '
            'return f() == 42 && dlsym(RTLD_DEFAULT, "acl_webview_bridge_abi1") ? 0 : 2; }\n'
        )
        subprocess.run(["g++", "-std=c++11", "-I", str(source_dir), str(probe),
                        str(source_dir / "native_runtime_load.cpp"), "-ldl", "-o", str(self.binary)],
                       check=True)
        subprocess.run([str(self.binary), str(good)], check=True)
        for path, error in ((bad, "entry is unavailable"), (self.root / "absent.so", "could not be loaded")):
            result = subprocess.run([str(self.binary), str(path)], text=True, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(error, result.stderr)

    def test_cmake_build_and_install_use_split_payload(self):
        project = (SCRIPT.parents[2] / "CMakeLists.txt").read_text()
        start = project.index('set_target_properties(${APP_ID} acl-runtime PROPERTIES AUTOMOC OFF)')
        end = project.index('set_target_properties(${APP_ID} PROPERTIES CXX_STANDARD 17)', start)
        install_start = project.index('install(FILES "${ACL_RUNTIME_PACKAGE_FILE}"')
        install_end = project.index('set(ANDROID_ROOT', install_start)
        fixture_script = self.root / "tools" / "aurora" / SCRIPT.name
        fixture_script.parent.mkdir(parents=True)
        shutil.copy(SCRIPT, fixture_script)
        self.source.write_text(
            "#include <dlfcn.h>\n"
            "int main(void) { void *h = dlopen(\"libacl-runtime-abi1.so\", RTLD_NOW); "
            "if (!h) return 1; int (*f)(void) = dlsym(h, \"answer\"); "
            "int (*g)(void) = dlsym(h, \"helper\"); return !f || !g || f() != 42 || g() != 3; }\n"
        )
        (self.root / "common.c").write_text("int answer(void) { return 42; }\n")
        (self.root / "codec.c").write_text("int codec(void) { return 0; }\n")
        (self.root / "helper.c").write_text("int helper(void) { return 3; }\n")
        (self.root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.12)\n"
            "project(SymbolFixture LANGUAGES C CXX)\n"
            "set(APP_ID fixture)\n"
            "set(ACL_NATIVE_RUNTIME_ABI 1)\n"
            "add_library(Qt5::Quick INTERFACE IMPORTED)\n"
            "add_library(acl_runtime_objects OBJECT common.c)\n"
            "add_library(helper SHARED helper.c)\n"
            "target_link_libraries(acl_runtime_objects PUBLIC helper)\n"
            "add_library(acl_ffmpeg8 OBJECT codec.c)\n"
            "set_target_properties(acl_ffmpeg8 PROPERTIES POSITION_INDEPENDENT_CODE ON)\n"
            "add_custom_target(android_compatibility_layer_translations)\n"
            "add_executable(acl-runtime fixture.c)\n"
            "add_executable(acl-webview-runtime fixture.c)\n"
            "add_library(acl-webview-bridge SHARED helper.c)\n"
            "add_executable(${APP_ID} fixture.c)\n"
            + project[start:end]
            + project[install_start:install_end]
        )
        build = self.root / "build"
        stage = self.root / "stage"
        subprocess.run(["cmake", "-S", str(self.root), "-B", str(build),
                        "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_INSTALL_PREFIX=/usr"],
                       check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        subprocess.run(["cmake", "--build", str(build), "--target", "install"],
                       check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       env=dict(os.environ, DESTDIR=str(stage)))
        installed = stage / "usr" / "share" / "fixture" / "fixture.runtime"
        webview_installed = stage / "usr" / "share" / "fixture" / "fixture.webview-runtime"
        library = stage / "usr" / "share" / "common" / "ru.androidcompatibilitylayer" / "appmanager" / "native" / "libacl-runtime-abi1.so"
        bridge = library.parent / "libacl-webview-bridge.so"
        self.assertTrue(library.is_file())
        self.assertEqual(bridge.stat().st_mode & 0o777, 0o644)
        self.assertEqual(ctypes.CDLL(str(bridge)).helper(), 3)
        sections = subprocess.check_output(["readelf", "-SW", str(installed)], text=True)
        self.assertIn(".gnu_debuglink", sections)
        self.assertNotIn(".debug_info", sections)
        webview_sections = subprocess.check_output(["readelf", "-SW", str(webview_installed)], text=True)
        self.assertIn(".gnu_debuglink", webview_sections)
        self.assertNotIn(".debug_info", webview_sections)
        debug_files = list((build / "debug-symbols").glob("*.debug"))
        self.assertEqual(len(debug_files), 3)
        for debug_file in debug_files:
            self.assertIn(".debug_info", subprocess.check_output(
                ["readelf", "-SW", str(debug_file)], text=True, stderr=subprocess.DEVNULL))
        object_file = build / "CMakeFiles" / "acl_runtime_objects.dir" / "common.c.o"
        self.assertIn(".debug_info", subprocess.check_output(
            ["readelf", "-SW", str(object_file)], text=True))
        for executable in (build / "fixture", build / "fixture.runtime"):
            dynamic = subprocess.check_output(["readelf", "-d", str(executable)], text=True)
            self.assertNotIn("[libacl-runtime-abi1.so]", dynamic)
            self.assertNotIn(" T answer", subprocess.check_output(
                ["nm", "--defined-only", str(executable)], text=True))
            subprocess.run([str(executable)], check=True,
                           env=dict(os.environ, LD_LIBRARY_PATH=str(library.parent) + ":" + str(build)))
        cross = Path("/opt/cross/bin/aarch64-meego-linux-gnu-gcc")
        if cross.is_file():
            cross_build = self.root / "build-aarch64"
            subprocess.run(
                ["cmake", "-S", str(self.root), "-B", str(cross_build),
                 "-DCMAKE_C_COMPILER=" + str(cross),
                 "-DCMAKE_CXX_COMPILER=" + str(cross.with_name("aarch64-meego-linux-gnu-g++")),
                 "-DCMAKE_BUILD_TYPE=Release"],
                check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            subprocess.run(["cmake", "--build", str(cross_build), "--target", "fixture"],
                           check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            for name in ("fixture", "fixture.runtime"):
                executable = cross_build / name
                self.assertIn("AArch64", subprocess.check_output(
                    ["readelf", "-h", str(executable)], text=True))
                self.assertNotIn("[libacl-runtime-abi1.so]", subprocess.check_output(
                    ["readelf", "-d", str(executable)], text=True))

    def test_rpm_filters_only_private_library_provides(self):
        spec = (SCRIPT.parents[2] / "rpm" / "ru.androidcompatibilitylayer.appmanager.spec").read_text()
        pattern = next(line.split(None, 2)[2] for line in spec.splitlines()
                       if line.startswith("%global __provides_exclude "))
        for provide in ("libacl-webview-bridge-abi1.so()(64bit)", "libacl-runtime-abi3.so()(64bit)",
                        "libavcodec-acl.so.62()(64bit)"):
            self.assertRegex(provide, pattern)
        for provide in ("libaurorawebview.so()(64bit)", "libacl-webview-bridge-abi2.so()(64bit)"):
            self.assertIsNone(re.search(pattern, provide))

    @unittest.skipUnless(shutil.which("rpmbuild") and shutil.which("rpm"), "RPM build tools required")
    def test_rpm_dependency_generator_excludes_webview_bridge(self):
        project_spec = (SCRIPT.parents[2] / "rpm" / "ru.androidcompatibilitylayer.appmanager.spec").read_text()
        macro = next(line for line in project_spec.splitlines()
                     if line.startswith("%global __provides_exclude "))
        for directory in ("BUILD", "BUILDROOT", "RPMS", "SOURCES", "SPECS", "SRPMS"):
            (self.root / directory).mkdir()
        for version in (1, 2):
            name = "libacl-webview-bridge-abi%d.so" % version
            subprocess.run(["gcc", "-shared", "-fPIC", "-Wl,-soname," + name,
                            "-x", "c", "-", "-o", str(self.root / "SOURCES" / name)],
                           input="int fixture(void) { return 1; }\n", text=True, check=True)
        spec = self.root / "SPECS" / "fixture.spec"
        spec.write_text(
            macro + "\n"
            "Name: acl-bridge-fixture\nVersion: 1\nRelease: 1\n"
            "Summary: RPM dependency fixture\nLicense: MIT\n"
            "%description\nRPM dependency fixture\n"
            "%install\n"
            "mkdir -p %{buildroot}%{_datadir}/acl-fixture\n"
            "install -m 644 %{_sourcedir}/libacl-webview-bridge-abi*.so %{buildroot}%{_datadir}/acl-fixture/\n"
            "%files\n%{_datadir}/acl-fixture\n"
        )
        subprocess.run(["rpmbuild", "--define", "_topdir " + str(self.root), "-bb", str(spec)],
                       check=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        package = next((self.root / "RPMS").rglob("*.rpm"))
        provides = subprocess.check_output(["rpm", "-qp", "--provides", str(package)], text=True)
        self.assertNotIn("libacl-webview-bridge-abi1.so", provides)
        self.assertIn("libacl-webview-bridge-abi2.so", provides)

    def test_webview_hook_is_shared_between_launcher_and_library(self):
        header_dir = SCRIPT.parents[2] / "aurora"
        common = self.root / "common.cpp"
        launcher = self.root / "launcher.cpp"
        library = self.root / "libcommon.so"
        executable = self.root / "launcher"
        common.write_text(
            '#include "native_webview_gpu.h"\n'
            'extern "C" NativeWebViewGpuCheck *hook_slot() { return &nativeWebViewGpuCheck(); }\n'
            'extern "C" bool hook_available() { return nativeWebViewGpuCheck() != nullptr; }\n'
        )
        launcher.write_text(
            '#include "native_webview_gpu.h"\n'
            '#include <dlfcn.h>\n'
            'static bool probe(QObject *) { return true; }\n'
            'int main() { void *h = dlopen("libcommon.so", RTLD_NOW); if (!h) return 2; '
            'auto slot = reinterpret_cast<NativeWebViewGpuCheck *(*)()>(dlsym(h, "hook_slot")); '
            'auto check = reinterpret_cast<bool (*)()>(dlsym(h, "hook_available")); '
            'if (!slot || !check) return 3; *slot() = probe; return check() ? 0 : 1; }\n'
        )
        subprocess.run(["g++", "-fPIC", "-shared", "-I", str(header_dir), str(common),
                        "-o", str(library)], check=True)
        subprocess.run(["g++", "-I", str(header_dir), str(launcher),
                        "-ldl", "-o", str(executable)], check=True)
        subprocess.run([str(executable)], check=True,
                       env=dict(os.environ, LD_LIBRARY_PATH=str(self.root)))

    @unittest.skipUnless(Path("/usr/include/EGL/egl.h").is_file() and
                         Path("/usr/include/GLES2/gl2.h").is_file(), "EGL/GLES headers required")
    def test_gpu_interposer_covers_dynamically_loaded_runtime(self):
        header_dir = SCRIPT.parents[2] / "aurora"
        fake = self.root / "fake-egl.cpp"
        launcher = self.root / "gpu-launcher.cpp"
        driver = self.root / "gpu-driver.cpp"
        fake.write_text(
            '#include <EGL/egl.h>\n#include <GLES2/gl2.h>\n'
            'static int calls;\n'
            'static void draw(GLenum, GLint, GLsizei) { ++calls; }\n'
            'extern "C" int fake_calls() { return calls; }\n'
            'extern "C" __eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *)'
            ' { return reinterpret_cast<__eglMustCastToProperFunctionPointerType>(draw); }\n'
        )
        driver.write_text(
            '#include <EGL/egl.h>\n#include <GLES2/gl2.h>\n'
            '#include "native_gpu_metrics.h"\n'
            'extern "C" int render_frame() { auroraGpuFrameBegin(); '
            'auto draw = reinterpret_cast<void (*)(GLenum, GLint, GLsizei)>'
            '(eglGetProcAddress("glDrawArrays")); '
            'if (!draw) return 1; draw(0, 0, 1); '
            'return auroraGpuFrameEnd().draws == 1 ? 0 : 2; }\n'
        )
        launcher.write_text(
            '#include <dlfcn.h>\n'
            'extern "C" int fake_calls();\n'
            'int main() { void *h = dlopen("libcommon.so", RTLD_NOW | RTLD_GLOBAL); '
            'if (!h) return 3; auto f = reinterpret_cast<int (*)()>(dlsym(h, "render_frame")); '
            'return !f || f() != 0 || fake_calls() != 1; }\n'
        )
        subprocess.run(["g++", "-shared", "-fPIC", str(fake), "-o", str(self.root / "libfakeegl.so")],
                       check=True)
        subprocess.run(["g++", "-shared", "-fPIC", "-I", str(header_dir), str(driver),
                        "-L", str(self.root), "-lfakeegl", "-o", str(self.root / "libcommon.so")],
                       check=True)
        subprocess.run(["g++", "-rdynamic", "-I", str(header_dir), str(launcher),
                        str(header_dir / "native_gpu_metrics.cpp"), "-L", str(self.root),
                        "-lfakeegl", "-ldl", "-o", str(self.root / "gpu-launcher")], check=True)
        subprocess.run([str(self.root / "gpu-launcher")], check=True,
                       env=dict(os.environ, LD_LIBRARY_PATH=str(self.root)))


if __name__ == "__main__":
    unittest.main()
