import os
import pathlib
import shutil
import subprocess
import tempfile
import unittest


class BuildTestAppSelection(unittest.TestCase):
    def test_selected_app_and_fresh_outputs(self):
        source = pathlib.Path(__file__).resolve().parents[1] / "build-test-app.sh"
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)

            def put(path, content=""):
                target = root / path
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text(content, encoding="utf-8")
                return target

            script = put("tools/build-test-app.sh", source.read_text(encoding="utf-8"))
            put("tools/build-split-app.py")
            put("core/tests/app/hello/res/drawable/mark.png")
            put("sdk/build-tools/29.0.3/aapt2.exe")
            put("sdk/build-tools/29.0.3/lib/d8.jar")
            put("sdk/platforms/android-29/android.jar")
            put("jdk/bin/javac.exe")
            put("apps/alpha/built-by", "alpha builder\n")
            put("apps/beta/built-by", "beta builder\n")
            env = dict(os.environ, USERPROFILE=str(root), MEGLER_TEST_APPS=str(root / "apps"),
                       MEGLER_JDK=str(root / "jdk"), MEGLER_ANDROID_SDK=str(root / "sdk"),
                       MEGLER_JOBS="2")

            def run(*arguments):
                return subprocess.run(["bash", str(script), *arguments], env=env,
                                      capture_output=True, text=True, check=True).stdout

            output = run("alpha")
            self.assertIn("alpha builder", output)
            self.assertNotIn("beta builder", output)
            output = run("--force", "beta")
            self.assertIn("beta builder", output)
            self.assertNotIn("alpha builder", output)

            (root / "apps/alpha/built-by").unlink()
            put("apps/alpha/source.txt")
            apk = put("build/guest/java/alpha.apk")
            future = max(script.stat().st_mtime, (root / "apps/alpha/source.txt").stat().st_mtime) + 10
            os.utime(apk, (future, future))
            output = run("alpha")
            self.assertIn("alpha.apk is newer", output)
            self.assertNotIn("beta builder", output)


if __name__ == "__main__":
    unittest.main()
