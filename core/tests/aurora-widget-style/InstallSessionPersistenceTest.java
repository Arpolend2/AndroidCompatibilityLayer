package megler;

import android.app.Application;
import android.content.Context;
import android.content.Intent;
import android.content.IntentSender;
import android.content.pm.PackageInstaller;
import android.os.Handler;
import android.os.Looper;
import android.os.Message;
import android.os.MessageQueue;
import java.io.File;
import java.io.InputStream;
import java.io.OutputStream;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.Arrays;

public final class InstallSessionPersistenceTest {
    private static final String ARTIFACT = "feature.arm64";
    private static final String TARGET = "test.target";
    private static final byte[] CONTENT = { 12, 4, 17 };

    public static void main(String[] args) throws Exception {
        File data = new File(args[1]);
        Path marker = data.toPath().resolve("test-session");
        Looper.prepareMainLooper();
        Field app = AppRunner.class.getDeclaredField("sApp");
        app.setAccessible(true);
        app.set(null, new Application() {
            @Override public File getDataDir() { return data; }
            @Override public File getCacheDir() { return new File(data, "cache"); }
        });
        PackageInstaller installer = new PackageInstaller();
        Path store = data.toPath().resolve(".megler-sessions");
        switch (args[0]) {
        case "write":
            PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_INHERIT_EXISTING);
            params.setAppPackageName(TARGET);
            check(params.mode == PackageInstaller.SessionParams.MODE_INHERIT_EXISTING &&
                    params.copy().mode == params.mode, "lost mode in session parameters");
            int id = installer.createSession(params.copy());
            check(installer.getSessionInfo(id).getMode() == PackageInstaller.SessionParams.MODE_INHERIT_EXISTING,
                    "lost inherited-install mode");
            try (PackageInstaller.Session session = installer.openSession(id);
                 OutputStream out = session.openWrite(ARTIFACT, 0, CONTENT.length)) {
                out.write(CONTENT);
                try {
                    session.openWrite(ARTIFACT + ".apk", 0, 0).close();
                    throw new AssertionError("different names overwrite the same file");
                } catch (java.io.IOException expected) {}
            }
            long created = installer.getSessionInfo(id).getCreatedMillis();
            if (args.length > 2 && "legacy".equals(args[2])) {
                Path metadata = store.resolve("megler-session-" + id).resolve(".open-session");
                org.json.JSONObject state = new org.json.JSONObject(
                        new String(Files.readAllBytes(metadata), StandardCharsets.UTF_8));
                state.remove("inherit");
                Files.write(metadata, state.toString().getBytes(StandardCharsets.UTF_8));
            }
            Files.write(marker, Arrays.asList(Integer.toString(id), Long.toString(created)), StandardCharsets.UTF_8);
            if (args.length > 2 && !"legacy".equals(args[2])) {
                Path release = data.toPath().resolve("release");
                while (!Files.exists(release)) Thread.sleep(25);
            }
            break;
        case "busy":
            try {
                installer.getMySessions();
                throw new AssertionError("second runtime accessed the active store");
            } catch (IllegalStateException expected) {
                check(expected.getCause() instanceof java.io.IOException &&
                        expected.getCause().getMessage().contains("locked"), "unexpected failure opening busy store");
            }
            break;
        case "read":
            int savedId = Integer.parseInt(Files.readAllLines(marker, StandardCharsets.UTF_8).get(0));
            long savedTime = Long.parseLong(Files.readAllLines(marker, StandardCharsets.UTF_8).get(1));
            PackageInstaller.SessionInfo info = installer.getSessionInfo(savedId);
            int expectedMode = args.length > 2 && "legacy".equals(args[2])
                    ? PackageInstaller.SessionParams.MODE_FULL_INSTALL
                    : PackageInstaller.SessionParams.MODE_INHERIT_EXISTING;
            check(info != null && !info.isActive() && !info.isSealed() && info.getCreatedMillis() == savedTime
                    && savedTime > 0 && TARGET.equals(info.getAppPackageName())
                    && info.getMode() == expectedMode && info.mode == expectedMode,
                    "lost saved session metadata");
            check(installer.getMySessions().size() == 1, "unexpected sessions restored");
            try (PackageInstaller.Session session = installer.openSession(savedId)) {
                check(Arrays.equals(session.getNames(), new String[] { ARTIFACT }), "lost original artifact name");
                try (InputStream in = session.openRead(ARTIFACT)) {
                    check(in != null, "lost artifact stream");
                    byte[] content = new byte[CONTENT.length];
                    new java.io.DataInputStream(in).readFully(content);
                    check(Arrays.equals(content, CONTENT) && in.read() == -1, "lost artifact bytes");
                }
                check(session.openRead(".open-session") == null, "session metadata appeared as an artifact");
                Intent[] result = { null };
                session.commit(new IntentSender() {
                    @Override public void sendIntent(Context context, int code, Intent intent, OnFinished callback, Handler handler) {
                        result[0] = intent;
                    }
                });
                Method next = MessageQueue.class.getDeclaredMethod("next", boolean.class);
                next.setAccessible(true);
                Message message = (Message) next.invoke(Looper.myQueue(), false);
                message.getTarget().dispatchMessage(message);
                check(result[0] != null &&
                        result[0].getIntExtra(PackageInstaller.EXTRA_STATUS, 0) == PackageInstaller.STATUS_FAILURE_INCOMPATIBLE,
                        "restored invalid APK did not go through normal commit validation");
            }
            check(installer.getSessionInfo(savedId) == null, "finished session still listed");
            break;
        case "empty":
            check(installer.getMySessions().isEmpty(), "finished, abandoned, expired or malformed sessions were restored");
            check(Files.isRegularFile(store.resolve("megler-session-1/.open-session")),
                    "malformed metadata was destroyed");
            check(!Files.exists(store.resolve("megler-session-2")) && !Files.exists(store.resolve("megler-session-3")),
                    "expired or sealed session files survived the sweep");
            int abandoned = installer.createSession(new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL));
            installer.abandonSession(abandoned);
            break;
        default:
            throw new AssertionError("unsupported fixture phase " + args[0]);
        }
        System.out.println("INSTALL_SESSION_PERSISTENCE " + args[0] + " OK");
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
}
