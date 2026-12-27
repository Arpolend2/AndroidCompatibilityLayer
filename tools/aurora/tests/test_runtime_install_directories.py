import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]


@unittest.skipUnless(shutil.which("cmake"), "CMake required")
class RuntimeInstallDirectoryTests(unittest.TestCase):
    def test_unused_directories_are_omitted_and_other_apps_preserved(self):
        project = (ROOT / "CMakeLists.txt").read_text()
        ffmpeg_start = project.index('install(DIRECTORY "${FFMPEG8_OUTPUT}/lib/"')
        ffmpeg_end = project.index('install(FILES "${FFMPEG8_OUTPUT}/COPYING', ffmpeg_start)
        android_start = project.index('install(DIRECTORY "${ANDROID_ROOT}/"')
        first_install_code = project.index('install(CODE "', android_start)
        android_end = project.index('install(CODE "', first_install_code + 1)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "android/app/webview").mkdir(parents=True)
            (root / "android/app/webview/old.apk").write_text("unused")
            (root / "android/framework").mkdir()
            (root / "android/framework/example.dex").write_text("runtime")
            icu_files = ("lib/libicuuc.so", "lib-art/libicui18n.so.60", "usr/icu/icudt60l.dat")
            for name in icu_files:
                path = root / "android" / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text("guest ICU")
            (root / "ffmpeg/lib/pkgconfig").mkdir(parents=True)
            (root / "ffmpeg/lib/pkgconfig/libavcodec.pc").write_text("build metadata")
            (root / "ffmpeg/lib/libavcodec-acl.so.62").write_text("library")
            (root / "CMakeLists.txt").write_text(
                'cmake_minimum_required(VERSION 3.12)\nproject(RuntimeStage NONE)\n'
                'find_package(Python3 REQUIRED COMPONENTS Interpreter)\n'
                'set(ANDROID_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/android")\n'
                'set(FFMPEG8_OUTPUT "${CMAKE_CURRENT_SOURCE_DIR}/ffmpeg")\n'
                'set(SHARED_ANDROID_RUNTIME share/example/android-runtime)\n'
                'set(SHARED_FFMPEG8 share/example/ffmpeg8)\n'
                + project[ffmpeg_start:ffmpeg_end] + project[android_start:android_end])
            build = root / "build"
            subprocess.run(["cmake", "-S", str(root), "-B", str(build)],
                           check=True, stdout=subprocess.DEVNULL)
            for other_app in (False, True):
                if other_app:
                    (root / "android/app/other").mkdir()
                    (root / "android/app/other/example.apk").write_text("keep")
                stage = root / ("stage-other" if other_app else "stage-empty")
                subprocess.run(["cmake", "--install", str(build), "--prefix", "/usr"],
                               check=True, env=dict(os.environ, DESTDIR=str(stage)),
                               stdout=subprocess.DEVNULL)
                shared = stage / "usr/share/example"
                for name in icu_files:
                    self.assertTrue((shared / "android-runtime" / name).is_file())
                self.assertFalse((shared / "android-runtime/app/webview").exists())
                self.assertEqual((shared / "android-runtime/app").exists(), other_app)
                if other_app:
                    self.assertTrue((shared / "android-runtime/app/other/example.apk").is_file())
                self.assertFalse((shared / "ffmpeg8/pkgconfig").exists())
                self.assertTrue((shared / "ffmpeg8/libavcodec-acl.so.62").is_file())


if __name__ == "__main__":
    unittest.main()
