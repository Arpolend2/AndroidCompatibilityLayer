import struct
import re
import tempfile
import unittest
import zipfile
from pathlib import Path

from tools.aurora import replace_framework_icons as icons


class ReplaceFrameworkIconsTest(unittest.TestCase):
    def test_platform_mappings_follow_java(self):
        root = Path(__file__).resolve().parents[3]
        result = icons.mappings(
            root / "core/framework-overlay/android/content/res/AuroraThemeIcons.java",
            root / "core/framework-overlay/megler/SystemThemeIcons.java",
        )
        self.assertEqual(result["ic_menu_search"], "icon-m-search")
        self.assertEqual(result["ic_menu_add"], "icon-m-add")
        self.assertEqual(result["ic_menu_copy"], "icon-m-copy")
        self.assertNotIn("ic_launcher", result)
        host = (root / "aurora/preview_theme_icon.cpp").read_text(encoding="utf-8")
        allowed = set(re.findall(r'"(icon-[\w-]+)"', host.split("themeIconNames[]", 1)[1].split("};", 1)[0]))
        self.assertEqual(set(result.values()) - allowed, set())

    def test_replaces_only_exact_non_ninepatch_png(self):
        png = b"\x89PNG\r\n\x1a\n" + struct.pack(">I", 13) + b"IHDR" + struct.pack(">II", 48, 64)
        with tempfile.TemporaryDirectory() as directory:
            src, dst = Path(directory) / "in.apk", Path(directory) / "out.apk"
            original = {
                "res/drawable-xhdpi-v4/ic_menu_search.png": png,
                "res/drawable-xhdpi-v4/ic_menu_search.9.png": png,
                "res/drawable-xhdpi-v4/unmapped.png": png,
                "resources.arsc": b"resource-table",
                "res/drawable-nodpi-v4/default_wallpaper.png": png,
                "res/drawable-sw720dp-nodpi-v13/default_wallpaper.png": png,
            }
            with zipfile.ZipFile(src, "w") as archive:
                for name, data in original.items():
                    archive.writestr(name, data)
            count, old, new = icons.rewrite(src, dst, {"ic_menu_search": "icon-m-search"})
            self.assertEqual((count, old), (1, len(png)))
            with zipfile.ZipFile(dst) as archive:
                self.assertEqual(archive.testzip(), None)
                self.assertEqual(archive.read("res/drawable-xhdpi-v4/ic_menu_search.png"),
                                 icons.MARKER + b"icon-m-search:48:64\n")
                for name in list(original)[1:4]:
                    self.assertEqual(archive.read(name), original[name])
                self.assertNotIn("res/drawable-nodpi-v4/default_wallpaper.png", archive.namelist())
                self.assertNotIn("res/drawable-sw720dp-nodpi-v13/default_wallpaper.png", archive.namelist())
            self.assertGreater(new, 0)

    def test_invalid_mapped_png_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            src, dst = Path(directory) / "in.apk", Path(directory) / "out.apk"
            with zipfile.ZipFile(src, "w") as archive:
                archive.writestr("res/drawable-xhdpi-v4/ic_menu_search.png", b"not a PNG")
            with self.assertRaisesRegex(ValueError, "Invalid PNG"):
                icons.rewrite(src, dst, {"ic_menu_search": "icon-m-search"})


if __name__ == "__main__":
    unittest.main()
