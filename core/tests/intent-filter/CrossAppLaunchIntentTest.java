package megler;

import android.content.ComponentName;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;
import java.io.File;
import java.nio.file.Files;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Map;

public final class CrossAppLaunchIntentTest {
    public static final class Note implements Parcelable {
        final String text;
        final Bundle extras;
        Note(String text, Bundle extras) { this.text = text; this.extras = extras; }
        public int describeContents() { return 0; }
        public void writeToParcel(Parcel out, int flags) { out.writeString(text); out.writeBundle(extras); }
        public static final Creator<Note> CREATOR = new Creator<Note>() {
            public Note createFromParcel(Parcel in) { return new Note(in.readString(), in.readBundle()); }
            public Note[] newArray(int count) { return new Note[count]; }
        };
    }

    public static final class TargetActivity extends android.app.Activity {
        public int meglerResultCode() { return -1; }
        public Intent meglerResultData() { return fixture(); }
    }

    private static final class Caller extends android.app.Activity {
        boolean received;
        public void meglerActivityResult(int request, int code, Intent data) {
            check(request == 7 && code == -1, "result request and code");
            verify(data);
            received = true;
        }
    }

    private static void check(boolean value, String description) {
        if (!value) throw new AssertionError(description);
    }

    private static Intent fixture() {
        Bundle nested = new Bundle();
        nested.putParcelable("uri", Uri.parse("content://example/nested"));
        Intent i = new Intent(Intent.ACTION_SEND_MULTIPLE)
            .setComponent(new ComponentName("example.other", "example.other.Alias"))
            .setDataAndType(Uri.parse("content://example/item"), "text/plain")
            .setIdentifier("request-id").addCategory(Intent.CATEGORY_DEFAULT)
            .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_GRANT_READ_URI_PERMISSION);
        i.setSelector(new Intent(Intent.ACTION_VIEW).setData(Uri.parse("https://example.test")));
        i.setClipData(ClipData.newRawUri("files", Uri.parse("content://example/clip")));
        i.putExtra("text", "hello");
        i.putExtra("count", 42);
        i.putExtra("large", new byte[70000]);
        i.putExtra("numbers", new int[] {1, 2, 3});
        i.putExtra("nested", nested);
        i.putExtra("note", new Note("parcelable", nested));
        i.putParcelableArrayListExtra(Intent.EXTRA_STREAM, new ArrayList<>(Arrays.asList(
            Uri.parse("content://example/one"), null, Uri.parse("content://example/two"))));
        return i;
    }

    private static void verify(Intent i) {
        check(i != null && Intent.ACTION_SEND_MULTIPLE.equals(i.getAction()), "action");
        check("content://example/item".equals(i.getDataString()) && "text/plain".equals(i.getType()), "data and type");
        check("request-id".equals(i.getIdentifier()) && i.hasCategory(Intent.CATEGORY_DEFAULT), "identifier and category");
        check((i.getFlags() & Intent.FLAG_GRANT_READ_URI_PERMISSION) != 0, "flags");
        check(i.getSelector() != null && Intent.ACTION_VIEW.equals(i.getSelector().getAction()), "selector");
        check(i.getClipData() != null && "content://example/clip".equals(i.getClipData().getItemAt(0).getUri().toString()), "ClipData");
        check("hello".equals(i.getStringExtra("text")) && i.getIntExtra("count", 0) == 42, "scalars");
        check(i.getByteArrayExtra("large").length == 70000, "payload larger than the removed 64 KiB restriction");
        check(Arrays.equals(i.getIntArrayExtra("numbers"), new int[] {1, 2, 3}), "array");
        check("content://example/nested".equals(((Uri) i.getBundleExtra("nested").getParcelable("uri")).toString()), "Bundle");
        Note note = i.getParcelableExtra("note");
        check(note != null && "parcelable".equals(note.text) &&
            "content://example/nested".equals(((Uri) note.extras.getParcelable("uri")).toString()), "Parcelable object table");
        ArrayList<Uri> streams = i.getParcelableArrayListExtra(Intent.EXTRA_STREAM);
        check(streams.size() == 3 && streams.get(1) == null &&
            "content://example/two".equals(streams.get(2).toString()), "URI list");
    }

    public static void main(String[] args) throws Exception {
        boolean reader = args.length == 2 && "read".equals(args[0]);
        boolean missing = args.length == 2 && "missing".equals(args[0]);
        File shared = new File(reader || missing ? args[1] : args[0]);
        System.setProperty("acl.crossapp.results", shared.getPath());
        if (missing) {
            Native.apps = "example.other\texample.other.Main\tOther\t1\t1\n";
            boolean rejected = false;
            try {
                PhoneApps.start(new Intent().setComponent(new ComponentName("example.other", "example.other.Main")));
            } catch (android.content.ActivityNotFoundException expected) { rejected = true; }
            check(rejected && Native.launchedPackage == null, "unwritten intent does not launch");
            return;
        }
        Intent confirmation = new Intent().putExtra(PlaySplits.CONFIRM_EXTRA, "/data/megler-play-splits/../outside");
        check(PlaySplits.confirmation(null, getLoader()) == null, "null confirmation preserved");
        check(PlaySplits.confirmation(confirmation, getLoader()) == confirmation, "confirmation unchanged outside Play Store");
        Native.currentPackage = "com.android.vending";
        check(PlaySplits.confirmation(confirmation, getLoader()) == confirmation, "unsafe confirmation path rejected");
        check(PlaySplits.confirming(confirmation), "confirmation request recognized");
        check(!PlaySplits.confirming(new Intent()), "ordinary request is not confirmation");
        Native.currentPackage = "example.caller";
        String cls = TargetActivity.class.getName();
        File requestFile = new File(shared, "request");
        if (reader) {
            Native.currentPackage = "example.other";
            Manifest.read();
            Manifest.Component alias = new Manifest.Component();
            alias.name = "example.other.Alias";
            alias.kind = "activity-alias";
            alias.parentActivity = cls;
            alias.exported = true;
            Manifest.activities.add(alias);
            String request = new String(Files.readAllBytes(requestFile.toPath()), StandardCharsets.UTF_8);
            Object[] asked = PhoneApps.asked(request, CrossAppLaunchIntentTest.class.getClassLoader());
            check(cls.equals(asked[0]), "alias resolved to the target class");
            Intent i = (Intent) asked[1];
            verify(i);
            check("example.other".equals(i.getComponent().getPackageName()) && alias.name.equals(i.getComponent().getClassName()) &&
                i.getPackage() == null, "alias component belongs to receiver");
            File payload = new File(shared, "intents/example.other/" + request.substring(request.indexOf('~') + 1));
            check(!payload.exists(), "consumed file removed");
            Object[] plain = PhoneApps.asked(cls + "~../outside", CrossAppLaunchIntentTest.class.getClassLoader());
            check(((Intent) plain[1]).getExtras() == null, "invalid token is not used as a file path");
            AppResults.requested(alias.name);
            AppResults.finished(new TargetActivity());
            check("example.caller".equals(Native.launchedPackage) && Native.launchedActivity == null, "result brings caller back");
            return;
        }
        Native.apps = "example.other\texample.other.Main\tOther\t1\t1\n";
        Native.activities = "{\"activities\":[{\"name\":\"example.other.Alias\",\"target\":\"" + cls +
            "\",\"enabled\":true,\"exported\":true,\"filters\":[{\"actions\":[\"" + Intent.ACTION_SEND_MULTIPLE +
            "\"],\"categories\":[\"" + Intent.CATEGORY_DEFAULT + "\"],\"types\":[\"text/plain\"],\"autoVerify\":true}]}]}";
        check(PhoneApps.activities(PhoneApps.find("example.other")).get(0).filters().get(0).autoVerify,
                "autoVerify survives exported activity metadata");
        Intent original = fixture();
        Intent copy = new Intent(original);
        check(copy.getSelector() != original.getSelector() && copy.getSelector() != null, "selector copied independently");
        copy.getSelector().setAction("example.changed");
        check(Intent.ACTION_VIEW.equals(original.getSelector().getAction()), "copy leaves original selector unchanged");
        check(PhoneApps.start(fixture().setComponent(null).setPackage("example.other")), "implicit alias launch");
        String implicitRequest = Native.launchedActivity;
        File implicitFile = new File(shared, "intents/example.other/" + implicitRequest.substring(implicitRequest.indexOf('~') + 1));
        Intent implicitSent = Flat.intent(Files.readAllBytes(implicitFile.toPath()), CrossAppLaunchIntentTest.class.getClassLoader());
        check("example.other.Alias".equals(implicitSent.getComponent().getClassName()), "implicit alias is written as component");
        check(implicitFile.delete(), "implicit fixture consumed");
        Intent main = new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER).setPackage("example.other");
        check(PhoneApps.start(main) && Native.launchedActivity == null, "plain package launch preserved");
        File stale = new File(shared, "intents/example.other/dead");
        check((stale.getParentFile().isDirectory() || stale.getParentFile().mkdirs()) &&
            stale.createNewFile() && stale.setLastModified(1), "stale fixture");
        Caller caller = new Caller();
        check(AppResults.await(caller, 7, "example.other", cls), "result request recorded");
        check(PhoneApps.start(fixture()), "file launch submitted");
        check(!stale.exists() && Native.launchedActivity.startsWith(cls + "~"), "expired files swept and request forwarded");
        Files.write(requestFile.toPath(), Native.launchedActivity.getBytes(StandardCharsets.UTF_8));
        Process process = new ProcessBuilder(new File(System.getProperty("java.home"), "bin/java").getPath(),
            "-cp", System.getProperty("java.class.path"), CrossAppLaunchIntentTest.class.getName(), "read", shared.getPath())
            .inheritIO().start();
        check(process.waitFor() == 0, "receiver JVM");
        AppResults.resumed();
        check(caller.received, "full result returned to waiting caller");
        Native.acceptLaunch = false;
        boolean rejected = false;
        try { PhoneApps.start(main); } catch (android.content.ActivityNotFoundException expected) { rejected = true; }
        check(rejected, "shell refusal is not reported as success");
        Map<String, Object> confirmable = confirmable();
        Class<?> followClass = Class.forName("megler.PlaySplits$Follow");
        java.lang.reflect.Constructor<?> follow = followClass.getDeclaredConstructors()[0];
        follow.setAccessible(true);
        File events = new File(shared, "events");
        Files.write(events.toPath(), "{}\n{}\n".getBytes(StandardCharsets.UTF_8));
        Object pending = follow.newInstance("example.caller", "module", events, 123, false, false);
        java.lang.reflect.Field position = followClass.getDeclaredField("at");
        position.setAccessible(true);
        position.setInt(pending, 1);
        confirmable.put("confirmation", pending);
        Intent confirmLaunch = new Intent(fixture()).putExtra(PlaySplits.CONFIRM_EXTRA, "/unused/confirmation");
        rejected = false;
        try { PhoneApps.start(confirmLaunch); } catch (android.content.ActivityNotFoundException expected) { rejected = true; }
        check(rejected && confirmable.get("confirmation") == pending, "failed confirmation launch remains retryable");
        android.os.Looper.prepareMainLooper();
        Native.acceptLaunch = true;
        check(PhoneApps.start(confirmLaunch), "confirmation launch succeeds on retry");
        java.lang.reflect.Field followedField = PlaySplits.class.getDeclaredField("sFollowed");
        followedField.setAccessible(true);
        Object resumed = ((Map<?, ?>) followedField.get(null)).get(123);
        check(!confirmable.containsKey("confirmation") && resumed != null && position.getInt(resumed) == 1,
            "confirmation resumes at the first unread event");
        Process unavailable = new ProcessBuilder(new File(System.getProperty("java.home"), "bin/java").getPath(),
            "-cp", System.getProperty("java.class.path"), CrossAppLaunchIntentTest.class.getName(),
            "missing", new File(shared, "missing-shared").getPath()).inheritIO().start();
        check(unavailable.waitFor() == 0, "intent write failure rejected");
        System.out.println("CrossAppLaunchIntentTest: PASS (two JVMs, files and full result)");
    }

    private static ClassLoader getLoader() { return CrossAppLaunchIntentTest.class.getClassLoader(); }

    @SuppressWarnings("unchecked")
    private static Map<String, Object> confirmable() throws Exception {
        java.lang.reflect.Field field = PlaySplits.class.getDeclaredField("sConfirmable");
        field.setAccessible(true);
        return (Map<String, Object>) field.get(null);
    }
}
