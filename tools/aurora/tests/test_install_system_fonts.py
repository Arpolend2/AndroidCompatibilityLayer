import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

from tools.aurora import install_system_fonts as fonts


@unittest.skipUnless(hasattr(os, "symlink") and os.name != "nt", "requires POSIX symlinks")
class InstallSystemFontsTest(unittest.TestCase):
    def populate(self, source):
        source.mkdir(parents=True)
        for name in fonts.FONT_LINKS:
            (source / name).write_bytes(b"Android font")

    def test_system_mapping_replaces_previously_staged_fonts(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, destination = root / "source", root / "stage"
            self.populate(source)
            destination.mkdir()
            (destination / "Roboto-Regular.ttf").write_bytes(b"old font")
            (destination / "Roboto-Bold.ttf").symlink_to("/old/font.ttf")
            fonts.install(source, destination)
            self.assertEqual({path.name for path in destination.iterdir()},
                             {".acl-system-font-links"})
            self.assertEqual(
                (destination / ".acl-system-font-links").read_text().splitlines(),
                [name + "\t" + fonts.FONT_LINKS[name] for name in sorted(fonts.FONT_LINKS)],
            )
            fonts.install(source, destination)
            self.assertEqual({path.name for path in destination.iterdir()},
                             {".acl-system-font-links"})

    def test_missing_source_is_an_error(self):
        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(ValueError, "font directory is missing"):
                fonts.install(Path(directory) / "missing", Path(directory) / "stage")
            source = Path(directory) / "incomplete"
            source.mkdir()
            with self.assertRaisesRegex(ValueError, "Missing Android font"):
                fonts.install(source, Path(directory) / "stage")
            source.rmdir()
            self.populate(source)
            (source / "other.ttf").write_bytes(b"unmapped font")
            with self.assertRaisesRegex(ValueError, "Unmapped Android font"):
                fonts.install(source, Path(directory) / "stage")

    def test_every_target_is_an_rpm_dependency(self):
        root = Path(__file__).resolve().parents[3]
        spec = (root / "rpm/ru.androidcompatibilitylayer.appmanager.spec").read_text()
        required = {line.split(None, 1)[1] for line in spec.splitlines()
                    if line.startswith("Requires:") and "/" in line}
        self.assertEqual(set(fonts.FONT_LINKS.values()), required)
        android_fonts = root / "aurora/android-runtime/fonts"
        self.assertEqual({path.name for path in android_fonts.iterdir()}, set(fonts.FONT_LINKS))

    @unittest.skipUnless(shutil.which("cmake"), "requires CMake")
    def test_cmake_install_uses_destdir(self):
        project = Path(__file__).resolve().parents[3]
        cmake = (project / "CMakeLists.txt").read_text()
        start = cmake.index('install(DIRECTORY "${ANDROID_ROOT}/"')
        end = cmake.index('install(FILES "${ACL_FRAMEWORK_RES}"', start)
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            script_dir = root / "tools/aurora"
            script_dir.mkdir(parents=True)
            shutil.copyfile(str(project / "tools/aurora/install_system_fonts.py"),
                            str(script_dir / "install_system_fonts.py"))
            self.populate(root / "android/fonts")
            (root / "android/etc").mkdir()
            (root / "android/etc/fonts.xml").write_text("font list")
            (root / "CMakeLists.txt").write_text(
                'cmake_minimum_required(VERSION 3.12)\nproject(FontStage NONE)\n'
                'find_package(Python3 REQUIRED COMPONENTS Interpreter)\n'
                'set(ANDROID_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/android")\n'
                'set(SHARED_ANDROID_RUNTIME share/example/android-runtime)\n' + cmake[start:end])
            build, stage = root / "build", root / "stage"
            subprocess.run(["cmake", "-S", str(root), "-B", str(build)],
                           check=True, stdout=subprocess.DEVNULL)
            env = dict(os.environ, DESTDIR=str(stage))
            subprocess.run(["cmake", "--install", str(build), "--prefix", "/usr"],
                           check=True, env=env, stdout=subprocess.DEVNULL)
            installed = stage / "usr/share/example/android-runtime/fonts"
            self.assertEqual({path.name for path in installed.iterdir()},
                             {".acl-system-font-links"})
            self.assertEqual((installed.parent / "etc/fonts.xml").read_text(), "font list")
            self.assertEqual((installed / ".acl-system-font-links").read_text().splitlines(),
                             [name + "\t" + fonts.FONT_LINKS[name] for name in sorted(fonts.FONT_LINKS)])


if __name__ == "__main__":
    unittest.main()
