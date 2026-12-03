import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationChannelGroup;
import android.app.NotificationManager;
import android.app.RemoteInput;
import android.content.ContextWrapper;
import megler.Manifest;
import megler.Native;
import megler.Permissions;

public final class NotificationBridgeTest {
    private static final class Manager extends NotificationManager {
        NotificationChannel channel;
        NotificationChannelGroup group;
        @Override public NotificationChannel getNotificationChannel(String id) { return channel; }
        @Override public NotificationChannelGroup getNotificationChannelGroup(String id) { return group; }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        Manager manager = new Manager();
        Notification n = new Notification.Builder(null, "messages")
                .setContentTitle("Title").setContentText("Body")
                .setVisibility(Notification.VISIBILITY_PUBLIC).build();
        manager.channel = new NotificationChannel("messages", "Messages", NotificationManager.IMPORTANCE_DEFAULT);
        Permissions.permission = -1;
        manager.notify("tag", 7, n);
        check(Native.calls == 0, "denied permission");
        Permissions.permission = 0;
        manager.channel = null;
        manager.notify("tag", 7, n);
        check(Native.calls == 0, "missing channel");
        manager.channel = new NotificationChannel("messages", "Messages", NotificationManager.IMPORTANCE_NONE);
        manager.notify("tag", 7, n);
        check(Native.calls == 0, "blocked channel");
        manager.channel = new NotificationChannel("messages", "Messages", NotificationManager.IMPORTANCE_DEFAULT);
        manager.group = new NotificationChannelGroup("group", "Group");
        manager.group.setBlocked(true);
        manager.notify("tag", 7, n);
        check(Native.calls == 0, "blocked group");
        check(Native.coverInvalidations == 4 && Native.active.isEmpty(),
              "blocked updates invalidate even without an in-process posted record");
        Native.coverInvalidations = 0;
        manager.group = null;
        manager.notify("tag", 7, n);
        check(Native.calls == 1 && Native.operation == 1 && Native.id == 7 &&
              "tag".equals(Native.tag) && "Title".equals(Native.title) && "Body".equals(Native.body) &&
              Native.visibility == Notification.VISIBILITY_PUBLIC,
              "notification delivered");
        Notification restricted = new Notification.Builder(null, "messages")
                .setVisibility(Notification.VISIBILITY_PRIVATE).build();
        Permissions.permission = -1;
        manager.notify("tag", 7, restricted);
        Permissions.permission = 0;
        manager.channel = null;
        manager.notify("tag", 7, restricted);
        manager.channel = new NotificationChannel("messages", "Messages", NotificationManager.IMPORTANCE_NONE);
        manager.notify("tag", 7, restricted);
        manager.channel = new NotificationChannel("messages", "Messages", NotificationManager.IMPORTANCE_DEFAULT);
        manager.group = new NotificationChannelGroup("group", "Group");
        manager.group.setBlocked(true);
        manager.notify("tag", 7, restricted);
        manager.group = null;
        check(Native.coverInvalidations == 4 && Native.invalidatedId == 7 &&
              "tag".equals(Native.invalidatedTag) && Native.calls == 1 &&
              Native.active.contains("tag:tag:7"), "blocked updates invalidate only cover data");
        Native.invalidateUnavailable = true;
        Permissions.permission = -1;
        int beforeWarnings = Native.warnings;
        manager.notify("tag", 7, restricted);
        Permissions.permission = 0;
        Native.invalidateUnavailable = false;
        check(Native.coverInvalidations == 5 && Native.warnings == beforeWarnings + 1 &&
              Native.calls == 1 && Native.active.contains("tag:tag:7"),
              "older host rejecting invalidation keeps notification and reports the failure");
        manager.cancel("tag", 7);
        check(Native.calls == 2 && Native.operation == 2, "cancel");
        manager.cancelAll();
        check(Native.calls == 3 && Native.operation == 3, "cancel all");
        NotificationManager foreign = new NotificationManager(new ContextWrapper(null) {
            @Override public String getPackageName() { return "org.example.other"; }
        });
        foreign.notify(7, n);
        foreign.cancelAll();
        check(Native.calls == 3 && Native.coverInvalidations == 5 && !foreign.areNotificationsEnabled(),
              "foreign package isolated");
        Manifest.targetSdk = 25;
        Permissions.state = 3;
        check(!manager.areNotificationsEnabled(), "legacy app denied");
        Permissions.state = 0;
        manager.channel = null;
        manager.notify(8, n);
        check(Native.calls == 4 && Native.id == 8, "legacy app without channel");
        Notification.Builder progress = new Notification.Builder(null, "messages")
                .setOnlyAlertOnce(true).setProgress(100, 25, false);
        manager.notify(9, progress.build());
        check(Native.calls == 5 && (Native.flags & Notification.FLAG_ONLY_ALERT_ONCE) != 0 &&
              Native.max == 100 && Native.progress == 25 && !Native.indeterminate,
              "progress metadata delivered");
        progress.setOnlyAlertOnce(false).setProgress(0, 0, true);
        manager.notify(9, progress.build());
        check(Native.calls == 6 && (Native.flags & Notification.FLAG_ONLY_ALERT_ONCE) == 0 &&
              Native.max == 0 && Native.indeterminate, "indeterminate progress and flag reset");
        progress.setProgress(0, 0, false);
        manager.notify(9, progress.build());
        check(Native.calls == 7 && Native.max == 0 && !Native.indeterminate, "progress cleared");

        Manifest.targetSdk = 28;
        manager.channel = new NotificationChannel("downloads", "Downloads", NotificationManager.IMPORTANCE_MIN);
        manager.channel.setSound(null, null);
        Notification.Builder download = new Notification.Builder(null, "downloads")
                .setContentTitle("Downloading").setOngoing(true);
        manager.notify(10, download.build());
        check(Native.calls == 8 && Native.importance == NotificationManager.IMPORTANCE_MIN &&
              Native.silent && (Native.flags & Notification.FLAG_ONGOING_EVENT) != 0,
              "quiet ongoing channel without progress");
        manager.channel = new NotificationChannel("alerts", "Alerts", NotificationManager.IMPORTANCE_HIGH);
        manager.channel.setLockscreenVisibility(Notification.VISIBILITY_SECRET);
        manager.notify(10, download.setOngoing(false).build());
        check(Native.calls == 9 && Native.importance == NotificationManager.IMPORTANCE_HIGH &&
              !Native.silent && (Native.flags & Notification.FLAG_ONGOING_EVENT) == 0 &&
              Native.visibility == Notification.VISIBILITY_SECRET,
              "channel importance and sound override");
        manager.channel = null;
        Manifest.targetSdk = 25;
        Notification legacy = new Notification.Builder(null)
                .setPriority(Notification.PRIORITY_HIGH).setDefaults(Notification.DEFAULT_SOUND).build();
        manager.notify(11, legacy);
        check(Native.calls == 10 && Native.importance == NotificationManager.IMPORTANCE_HIGH &&
              !Native.silent, "legacy high priority and default sound");
        legacy = new Notification.Builder(null).setPriority(Notification.PRIORITY_MIN).build();
        manager.notify(11, legacy);
        check(Native.calls == 11 && Native.importance == NotificationManager.IMPORTANCE_MIN &&
              Native.silent, "legacy silent minimum priority");
        Notification.Action action = new Notification.Action.Builder(1, "Reply", null)
                .addRemoteInput(new RemoteInput.Builder("reply").build())
                .setAuthenticationRequired(true).setSemanticAction(Notification.Action.SEMANTIC_ACTION_REPLY)
                .setContextual(true).setAllowGeneratedReplies(false).build();
        Notification.Action copy = new Notification.Action.Builder(action).build();
        Notification.Builder actions = new Notification.Builder(null).addAction(2, "Archive", null).addAction(copy);
        Notification built = actions.setVisibility(Notification.VISIBILITY_SECRET).build();
        check(built.visibility == Notification.VISIBILITY_SECRET && built.actions.length == 2 &&
              "Archive".contentEquals(built.actions[0].title) && built.actions[1] == copy &&
              copy.isAuthenticationRequired() && copy.isContextual() && !copy.getAllowGeneratedReplies() &&
              copy.getSemanticAction() == Notification.Action.SEMANTIC_ACTION_REPLY &&
              copy.getRemoteInputs() != null && copy.getRemoteInputs().length == 1,
              "notification actions retain security and input metadata");
        Notification.Action[] replacement = { action };
        actions.setActions(replacement);
        replacement[0] = null;
        check(built.actions.length == 1 && built.actions[0] == action, "action replacement copies array");
        actions.setActions((Notification.Action[]) null);
        check(built.actions == null, "actions cleared");

        int warningsBeforeFallback = Native.warnings;
        Native.visibleUnavailable = true;
        Native.classifiedUnavailable = true;
        manager.notify(12, legacy);
        manager.notify(12, legacy);
        check(Native.calls == 13 && Native.legacyCalls == 2 && Native.warnings == warningsBeforeFallback + 2,
              "older runtime falls back with one warning");
        int invalidationsBeforeFallback = Native.coverInvalidations;
        Permissions.state = 3;
        manager.notify(12, legacy);
        check(Native.coverInvalidations == invalidationsBeforeFallback,
              "older runtime without cover metadata does not receive unknown operation");
    }
}
