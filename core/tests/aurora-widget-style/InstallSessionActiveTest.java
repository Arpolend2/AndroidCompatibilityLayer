package megler;

import android.app.Application;
import android.content.Context;
import android.content.Intent;
import android.content.IntentSender;
import android.content.pm.PackageInstaller;
import android.icu.util.ULocale;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.os.MessageQueue;
import java.io.File;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.nio.file.Files;

public final class InstallSessionActiveTest {
    public static void main(String[] args) throws Exception {
        Looper.prepareMainLooper();
        File cache = Files.createTempDirectory("guest-install-sessions").toFile();
        Field app = AppRunner.class.getDeclaredField("sApp");
        app.setAccessible(true);
        app.set(null, new Application() {
            @Override public File getCacheDir() { return cache; }
            @Override public File getDataDir() { return cache; }
        });
        PackageInstaller installer = new PackageInstaller();
        int id = installer.createSession(new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL));
        try {
            if (installer.getSessionInfo(id).getMode() != PackageInstaller.SessionParams.MODE_FULL_INSTALL)
                throw new AssertionError("full-install mode was not retained");
            check(installer, id, false);
            try (PackageInstaller.Session first = installer.openSession(id);
                 PackageInstaller.Session second = installer.openSession(id)) {
                check(installer, id, true);
                first.close();
                first.close();
                check(installer, id, true);
            }
            check(installer, id, false);
            checkPreapprovalUnavailable(installer, id);
            installer.abandonSession(id);
            if (installer.getSessionInfo(id) != null) throw new AssertionError("abandoned session is still listed");
            try {
                installer.openSession(id);
                throw new AssertionError("abandoned session reopened");
            } catch (SecurityException expected) {}
        } finally {
            installer.abandonSession(id);
        }
    }

    private static void checkPreapprovalUnavailable(PackageInstaller installer, int id) throws Exception {
        if (installer.isPreapprovalAvailable()) throw new AssertionError("reported an unsupported approval capability");
        Constructor<ULocale> constructor = ULocale.class.getDeclaredConstructor();
        constructor.setAccessible(true);
        ULocale locale = constructor.newInstance();
        PackageInstaller.PreapprovalDetails details = new PackageInstaller.PreapprovalDetails.Builder()
                .setLabel("Test").setLocale(locale).setPackageName("test.target").build();
        if (details.getLocale() != locale) throw new AssertionError("lost preapproval label locale");
        Intent[] result = { null };
        IntentSender receiver = new IntentSender() {
            @Override public void sendIntent(Context context, int code, Intent intent, OnFinished callback, Handler handler) {
                result[0] = intent;
            }
        };
        PackageInstaller.Session session = installer.openSession(id);
        try (PackageInstaller.Session handle = session) { handle.requestUserPreapproval(details, receiver); }
        try {
            session.requestUserPreapproval(details, receiver);
            throw new AssertionError("closed session handle requested preapproval");
        } catch (IllegalStateException expected) {}
        if (result[0] != null) throw new AssertionError("preapproval result was not queued");
        Method next = MessageQueue.class.getDeclaredMethod("next", boolean.class);
        next.setAccessible(true);
        Message message = (Message) next.invoke(Looper.myQueue(), false);
        message.getTarget().dispatchMessage(message);
        if (result[0] == null || result[0].getIntExtra(PackageInstaller.EXTRA_STATUS, 0) != PackageInstaller.STATUS_FAILURE_BLOCKED ||
            !result[0].getBooleanExtra(PackageInstaller.EXTRA_PRE_APPROVAL, false) ||
            result[0].getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1) != id ||
            !"test.target".equals(result[0].getStringExtra(PackageInstaller.EXTRA_PACKAGE_NAME)))
            throw new AssertionError("wrong preapproval failure result");
        PackageInstaller.SessionInfo info = installer.getSessionInfo(id);
        if (info == null || info.isSealed() || info.isActive()) throw new AssertionError("preapproval failure consumed the session");
    }

    private static void check(PackageInstaller manager, int id, boolean active) {
        PackageInstaller.SessionInfo info = manager.getSessionInfo(id);
        if (info == null || info.active != active || info.isActive() != active)
            throw new AssertionError("session active snapshot should be " + active);
    }
}
