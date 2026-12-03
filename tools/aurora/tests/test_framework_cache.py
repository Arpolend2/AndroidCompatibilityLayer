import importlib.util
from pathlib import Path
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
                     "list-stubs.py"):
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


if __name__ == "__main__":
    unittest.main()
