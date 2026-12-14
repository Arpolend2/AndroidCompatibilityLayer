package megler;

import android.content.Intent;
import android.net.Uri;
import android.os.PatternMatcher;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Collections;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

public final class ActivityIntentMatchTest {
    private static void expect(Manifest.Component component, String uri, String type, boolean accepted) {
        Intent intent = new Intent(Intent.ACTION_VIEW);
        intent.setDataAndType(uri == null ? null : Uri.parse(uri), type);
        intent.addCategory(Intent.CATEGORY_BROWSABLE);
        Manifest.Component result = Manifest.resolveIn(Collections.singletonList(component), intent);
        if ((result == component) != accepted) throw new AssertionError(uri + " (" + type + "): " + result);
    }

    private static void expectInstalled(Manifest.Filter filter, String uri, boolean accepted) {
        Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(uri));
        intent.addCategory(Intent.CATEGORY_BROWSABLE);
        PhoneApps.Activity activity = new PhoneApps.Activity("example.Reader", null, null, 0,
                true, true, Collections.singletonList(filter));
        if (activity.takes(intent) != accepted) throw new AssertionError("Unexpected installed-app match: " + uri);
    }

    private static byte[] archiveManifest() {
        return archiveManifest("example", null, ".Reader");
    }

    private static byte[] archiveManifest(String pkg, String split, String activity) {
        return archiveManifest(pkg, split, activity, split != null);
    }

    private static byte[] archiveManifest(String pkg, String split, String activity, boolean launcher) {
        String[][] elements = {
            split == null ? new String[] {"manifest", "package", pkg}
                          : new String[] {"manifest", "package", pkg, "split", split},
            {"application"}, {"activity", "name", activity, "screenOrientation", "0"},
            {"intent-filter", "priority", "-3", "autoVerify", "true"},
            {"action", "name", launcher ? Intent.ACTION_MAIN : Intent.ACTION_VIEW},
            {"category", "name", launcher ? Intent.CATEGORY_LAUNCHER : Intent.CATEGORY_BROWSABLE},
            {"data", "scheme", "https", "host", "example.org", "port", "8443", "pathPrefix", "/articles/"},
            {"data", "host", "example.net"},
            {"data", "scheme", "reader", "sspPrefix", "article:"}
        };
        return binaryManifest(elements, 4);
    }

    static byte[] binaryManifest(String[][] elements, int openTags) {
        String namespace = "http://schemas.android.com/apk/res/android";
        List<String> strings = new ArrayList<>();
        strings.add(namespace);
        for (String[] element : elements)
            for (String part : element) if (!strings.contains(part)) strings.add(part);
        int dataOffset = 28 + 4 * strings.size();
        int poolSize = dataOffset;
        int resourceMapSize = 8 + 4 * strings.size();
        int total = 8 + resourceMapSize;
        for (String str : strings) poolSize += 3 + str.length();
        poolSize = (poolSize + 3) & ~3;
        for (String[] element : elements) total += 36 + 20 * (element.length / 2) + 24;
        ByteBuffer b = ByteBuffer.allocate(total + poolSize).order(ByteOrder.LITTLE_ENDIAN);
        b.putShort((short) 3).putShort((short) 8).putInt(b.capacity());
        b.putShort((short) 1).putShort((short) 28).putInt(poolSize);
        b.putInt(strings.size()).putInt(0).putInt(0x100).putInt(dataOffset).putInt(0);
        int offset = 0;
        for (String s : strings) { b.putInt(offset); offset += 3 + s.length(); }
        for (String s : strings)
            b.put((byte) s.length()).put((byte) s.length()).put(s.getBytes(StandardCharsets.US_ASCII)).put((byte) 0);
        b.position(8 + poolSize);
        b.putShort((short) 0x0180).putShort((short) 8).putInt(resourceMapSize);
        for (String s : strings) b.putInt(attributeId(s));
        for (int i = 0; i < elements.length; i++) {
            String[] element = elements[i];
            int count = element.length / 2, tag = strings.indexOf(element[0]);
            b.putShort((short) 0x0102).putShort((short) 16).putInt(36 + 20 * count).putInt(1).putInt(-1);
            b.putInt(-1).putInt(tag).putShort((short) 20).putShort((short) 20).putShort((short) count);
            b.putShort((short) 0).putShort((short) 0).putShort((short) 0);
            for (int j = 1; j < element.length; j += 2) {
                String key = element[j], text = element[j + 1];
                int type = "priority".equals(key) || "port".equals(key) || "screenOrientation".equals(key)
                        || "versionCode".equals(key) || "versionCodeMajor".equals(key)
                        ? 0x10 : "autoVerify".equals(key) ? 0x12 : 3;
                int value = type == 3 ? strings.indexOf(text) : type == 0x12 ? 1 : Integer.parseInt(text);
                b.putInt("package".equals(key) || "split".equals(key) ? -1 : 0)
                        .putInt(strings.indexOf(key)).putInt(-1).putShort((short) 8);
                b.put((byte) 0).put((byte) type).putInt(value);
            }
            if (i >= openTags) endTag(b, tag);
        }
        for (int i = openTags - 1; i >= 0; i--) endTag(b, strings.indexOf(elements[i][0]));
        return b.array();
    }

            private static int attributeId(String name) {
                switch (name) {
                    case "name": return 0x01010003;
                    case "priority": return 0x0101001c;
                    case "screenOrientation": return 0x0101001e;
                    case "scheme": return 0x01010027;
                    case "host": return 0x01010028;
                    case "port": return 0x01010029;
                    case "pathPrefix": return 0x0101002b;
                    case "sspPrefix": return 0x010103e4;
                    case "autoVerify": return 0x010104ee;
                    default: return 0;
                }
            }

    private static void endTag(ByteBuffer b, int tag) {
        b.putShort((short) 0x0103).putShort((short) 16).putInt(24).putInt(1).putInt(-1).putInt(-1).putInt(tag);
    }

    static void writeApk(java.nio.file.Path file, byte[] manifest) throws Exception {
        try (ZipOutputStream zip = new ZipOutputStream(Files.newOutputStream(file))) {
            zip.putNextEntry(new ZipEntry("AndroidManifest.xml"));
            zip.write(manifest);
        }
    }

    public static void main(String[] args) throws Exception {
        if (args.length == 2 && "write-apk".equals(args[0])) {
            writeApk(Paths.get(args[1]), archiveManifest());
            return;
        }
        if (args.length == 2 && "write-splits".equals(args[0])) {
            java.nio.file.Path root = Paths.get(args[1]);
            java.nio.file.Path splits = Files.createDirectories(root.resolve("splits"));
            writeApk(root.resolve("base.apk"), archiveManifest());
            writeApk(root.resolve("base-launcher.apk"), archiveManifest("example", null, ".Main", true));
            writeApk(splits.resolve("split_feature.apk"), archiveManifest("example", "feature", ".Feature"));
            writeApk(splits.resolve("split_foreign.apk"), archiveManifest("foreign", "foreign", ".Foreign"));
            writeApk(splits.resolve("split_not_a_split.apk"), archiveManifest("example", null, ".NotASplit"));
            return;
        }
        if (args.length == 2 && "check-split-json".equals(args[0])) {
            String text = new String(Files.readAllBytes(Paths.get(args[1])), StandardCharsets.UTF_8);
            org.json.JSONObject description = new org.json.JSONObject(text);
            org.json.JSONArray activities = description.getJSONArray("activities");
            if (!"example".equals(description.getString("package")) || activities.length() != 2
                    || !"example.Reader".equals(activities.getJSONObject(0).getString("name"))
                    || !"example.Feature".equals(activities.getJSONObject(1).getString("name")))
                throw new AssertionError("Split metadata must append only the feature's activity to the base");
            return;
        }
        if (args.length == 2 && "check-json".equals(args[0])) {
            String text = new String(Files.readAllBytes(Paths.get(args[1])), StandardCharsets.UTF_8);
            org.json.JSONObject filterJson = new org.json.JSONObject(text).getJSONArray("activities")
                    .getJSONObject(0).getJSONArray("filters").getJSONObject(0);
            if (!filterJson.getBoolean("autoVerify")) throw new AssertionError("autoVerify not serialized");
            Manifest.Filter fromJson = PhoneApps.readFilter(filterJson);
            if (fromJson.priority != -3 || fromJson.ports.size() != 2 || !"8443".equals(fromJson.ports.get(0))
                    || fromJson.ports.get(1) != null)
                throw new AssertionError("Host and port arrays must stay aligned");
            expectInstalled(fromJson, "https://example.org:8443/articles/42", true);
            expectInstalled(fromJson, "https://example.org:443/articles/42", false);
            expectInstalled(fromJson, "https://example.net:443/articles/42", true);
            expectInstalled(fromJson, "https://example.net:443/account", false);
            expectInstalled(fromJson, "reader:article:42", true);
            expectInstalled(fromJson, "reader:account:42", false);
            filterJson.remove("ports");
            filterJson.remove("paths");
            filterJson.remove("ssps");
            expectInstalled(PhoneApps.readFilter(filterJson), "https://example.org:443/account", true);
            filterJson.put("incompleteData", true);
            expectInstalled(PhoneApps.readFilter(filterJson), "https://example.org:443/account", false);
            return;
        }
        Manifest.Component component = new Manifest.Component();
        component.name = "example.Reader";
        Manifest.Filter filter = new Manifest.Filter();
        component.filters.add(filter);
        filter.actions.add(Intent.ACTION_VIEW);
        filter.categories.add(Intent.CATEGORY_BROWSABLE);
        filter.schemes.add("https");
        filter.hosts.add("*.example.org");
        filter.ports.add("8443");
        filter.paths.add(new PatternMatcher("/articles/", PatternMatcher.PATTERN_PREFIX));
        filter.mimeTypes.add("text/*");
        expect(component, "https://Docs.Example.Org:8443/articles/42", "text/html", true);
        expect(component, "https://docs.example.org/articles/42", "text/html", false);
        expect(component, "https://docs.example.org:8443/account", "text/html", false);
        expect(component, "https://docs.example.org:8443/articles/42", "image/png", false);
        expect(component, "https://docs.example.org:8443/articles/42", null, false);

        filter.schemes.clear();
        filter.schemes.add("reader");
        filter.ssps.add(new PatternMatcher("article:", PatternMatcher.PATTERN_PREFIX));
        expect(component, "reader:article:42", "text/plain", true);
        expect(component, "reader:account:42", "text/plain", false);
        expect(component, "reader://docs.example.org:8443/articles/42", "text/plain", true);

        filter.schemes.clear();
        expect(component, "file:///document", "text/*", true);
        expect(component, null, "*/*", true);
        expect(component, "https://docs.example.org/document", "text/plain", false);
        expect(component, null, null, false);

        List<Manifest.Component> archive = Manifest.activitiesIn(archiveManifest(), "fixture", "example");
        if (archive.size() != 1 || !"example.Reader".equals(archive.get(0).name))
            throw new AssertionError("The archived binary manifest must produce its activity");
        expect(archive.get(0), "https://example.org:8443/articles/42", null, true);
        expect(archive.get(0), "https://example.org:443/articles/42", null, false);
        expect(archive.get(0), "https://example.org:8443/account", null, false);
        List<Manifest.Component> feature = Manifest.splitComponents(
                archiveManifest("example", "feature", ".Feature"), "example", 42, "example:task", null);
        if (feature.size() != 1) throw new AssertionError("Expected one split activity, got " + feature.size());
        Manifest.Component launch = feature.get(0);
        if (!"example.Feature".equals(launch.name) || launch.screenOrientation != 0 || launch.theme != 42
                || !"example:task".equals(launch.taskAffinity) || !"feature".equals(launch.splitName)
                || !launch.filters.get(0).categories.contains(Intent.CATEGORY_LAUNCHER))
            throw new AssertionError("Unexpected launch metadata: " + launch.name + ", orientation="
                    + launch.screenOrientation + ", theme=" + launch.theme + ", affinity=" + launch.taskAffinity
                    + ", categories=" + launch.filters.get(0).categories);
        if (!Manifest.splitComponents(archiveManifest("foreign", "feature", ".Foreign"), "example", 42, null, null).isEmpty()
                || !Manifest.splitComponents(archiveManifest(), "example", 42, null, null).isEmpty())
            throw new AssertionError("An unrelated manifest must not add components");
        checkSplitComponents();
    }

    private static void checkSplitComponents() {
        List<Manifest.Component> serviceParts = Manifest.splitComponents(binaryManifest(new String[][] {
            {"manifest", "package", "example", "split", "worker"}, {"application"},
            {"service", "name", ".Sync", "process", ":worker"}, {"intent-filter"},
            {"action", "name", "example.SYNC"}
        }, 4), "example", 0, "example", "example.PERMISSION");
        if (serviceParts.size() != 1) throw new AssertionError("Expected one split service");
        Manifest.Component service = serviceParts.get(0);
        if (!"service".equals(service.kind) || !"example.Sync".equals(service.name)
                || !"worker".equals(service.splitName) || !":worker".equals(service.process)
                || !service.exported || !"example.PERMISSION".equals(service.permission)
                || !Manifest.matches(service.filters.get(0), new Intent("example.SYNC")))
            throw new AssertionError("Unexpected split service");

        List<Manifest.Component> others = Manifest.splitComponents(binaryManifest(new String[][] {
            {"manifest", "package", "example", "split", "data"}, {"application"},
            {"receiver", "name", ".Refresh", "permission", "example.REFRESH"},
            {"provider", "name", ".Store", "authorities", "example.store", "readPermission", "example.READ"}
        }, 2), "example", 0, "example", "example.PERMISSION");
        if (others.size() != 2 || !"receiver".equals(others.get(0).kind)
                || !"example.REFRESH".equals(others.get(0).permission) || others.get(0).exported
                || !"provider".equals(others.get(1).kind) || !"example.store".equals(others.get(1).authorities)
                || !"example.READ".equals(others.get(1).readPermission) || !"data".equals(others.get(1).splitName))
            throw new AssertionError("Unexpected split receiver or provider");
    }
}
