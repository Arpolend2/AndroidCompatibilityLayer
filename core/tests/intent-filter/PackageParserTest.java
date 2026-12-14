package megler;

import android.content.Intent;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.content.pm.PackageParser;
import java.io.File;
import java.lang.reflect.Field;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Arrays;

public final class PackageParserTest {
    private interface Parse {
        void run() throws Exception;
    }

    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static void rejected(int error, Parse parse) throws Exception {
        try {
            parse.run();
        } catch (PackageParser.PackageParserException e) {
            check(e.error == error, "unexpected parse error: " + e);
            return;
        }
        throw new AssertionError("parse should have failed: " + error);
    }

    private static void split(Path file, String pkg, String name, int major) throws Exception {
        ActivityIntentMatchTest.writeApk(file, ActivityIntentMatchTest.binaryManifest(new String[][] {
            {"manifest", "package", pkg, "split", name, "versionCode", "7", "versionCodeMajor", "" + major},
            {"uses-split", "name", "feature"},
            {"application"}
        }, 1));
    }

    public static void main(String[] args) throws Exception {
        Field self = ApplicationInfo.class.getDeclaredField("sSelf");
        self.setAccessible(true);
        self.set(null, new ApplicationInfo());
        Path dir = Paths.get(args[0]);
        Path base = dir.resolve("renamed.apk");
        Path first = dir.resolve("z.apk"), second = dir.resolve("a.apk");
        ActivityIntentMatchTest.writeApk(base, ActivityIntentMatchTest.binaryManifest(new String[][] {
            {"manifest", "package", "example.reader", "versionCode", "7", "versionCodeMajor", "2"},
            {"application"}, {"activity", "name", ".Reader"},
            {"intent-filter", "priority", "-3"}, {"action", "name", Intent.ACTION_VIEW}
        }, 4));
        split(first, "example.reader", "alpha", 2);
        split(second, "example.reader", "beta", 2);
        File cluster = dir.toFile();
        PackageParser parser = new PackageParser();
        int flags = PackageParser.PARSE_MUST_BE_APK;
        PackageParser.Package full = parser.parsePackage(cluster, flags, false);
        check(full.baseCodePath.equals(base.toString()), "base found by its manifest, not its filename");
        check(full.activities.size() == 1, "base activity parsed");
        PackageParser.Activity activity = full.activities.get(0);
        check(activity.info.applicationInfo == full.applicationInfo
                && "example.reader.Reader".equals(activity.className) && activity.intents.size() == 1
                && activity.intents.get(0).hasAction(Intent.ACTION_VIEW)
                && activity.intents.get(0).getPriority() == -3, "activity name and filter parsed");
        PackageParser.PackageLite lite = PackageParser.parsePackageLite(cluster, flags);
        check(lite.getLongVersionCode() == (2L << 32) + 7, "major and minor versions");
        check(Arrays.equals(lite.splitNames, new String[] {"alpha", "beta"})
                && first.toString().equals(lite.splitCodePaths[0])
                && "feature".equals(lite.usesSplitNames[1]), "split names, paths and dependencies");
        check("alpha".equals(PackageParser.parseApkLite(first.toFile(), flags).splitName), "single split lite");
        rejected(PackageManager.INSTALL_PARSE_FAILED_NO_CERTIFICATES, () ->
                PackageParser.parseApkLite(base.toFile(), flags | PackageParser.PARSE_COLLECT_CERTIFICATES));
        split(second, "example.reader", "beta", 3);
        rejected(PackageManager.INSTALL_PARSE_FAILED_BAD_MANIFEST, () -> PackageParser.parsePackageLite(cluster, flags));
        split(second, "other.reader", "beta", 2);
        rejected(PackageManager.INSTALL_PARSE_FAILED_BAD_MANIFEST, () -> PackageParser.parsePackageLite(cluster, flags));
        split(second, "example.reader", "alpha", 2);
        rejected(PackageManager.INSTALL_PARSE_FAILED_BAD_MANIFEST, () -> PackageParser.parsePackageLite(cluster, flags));
        Files.delete(second);
        Files.delete(base);
        rejected(PackageManager.INSTALL_PARSE_FAILED_BAD_MANIFEST, () -> PackageParser.parsePackageLite(cluster, flags));
    }
}
