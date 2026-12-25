package megler;

import android.accounts.Account;
import java.io.File;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.concurrent.TimeUnit;

public class AccountsMergeTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }
    public static void main(String[] args) throws Exception {
        check(!new File(MicroG.SHARED).exists(), "shared account storage must not exist in test");
        if (args.length == 2) {
            System.setProperty("fixture.dataDir", args[0]);
            for (int i = 0; i < 10; i++)
                check(Accounts.add(new Account(args[1] + i, "fixture"), "password", null), "add " + args[1] + i);
            return;
        }
        File root = Files.createTempDirectory("accounts-merge").toFile();
        File folder = new File(root, "accounts");
        File data = new File(folder, "accounts.json");
        File next = new File(folder, "accounts.json.new");
        File lock = new File(folder, "accounts.lock");
        File marker = new File(folder, "google-signed-out");
        try {
            System.setProperty("fixture.dataDir", root.getAbsolutePath());
            Syncs.reenter = true;
            Account first = new Account("first", "fixture");
            check(Accounts.add(first, "old", null), "initial add");
            check("yes".equals(Accounts.userData(first, "reentered")), "notification may reenter after lock release");
            Syncs.reenter = false;
            ArrayList<Process> children = new ArrayList<>();
            String java = System.getProperty("java.home") + File.separator + "bin" + File.separator + "java";
            for (int i = 0; i < 4; i++) {
                children.add(new ProcessBuilder(java, "-cp", System.getProperty("java.class.path"),
                        AccountsMergeTest.class.getName(), root.getAbsolutePath(), "child" + i + "-")
                        .inheritIO().start());
            }
            for (Process child : children)
                check(child.waitFor(30, TimeUnit.SECONDS) && child.exitValue() == 0, "concurrent writer");
            check(Accounts.accounts("fixture").length == 41, "all concurrent writes persisted");
            check(Accounts.add(new Account("google", "com.google"), "password", null), "add sign-out fixture");
            check(marker.createNewFile(), "create sign-out marker");
            check(next.mkdir(), "block sign-out write");
            boolean signOutFailed = false;
            try { Accounts.accounts("com.google"); }
            catch (IllegalStateException expected) { signOutFailed = true; }
            check(signOutFailed && marker.exists(), "failed sign-out is reported and retried");
            check(Accounts.accounts("com.google").length == 0 && !marker.exists(), "sign-out marker applied");
            check(Accounts.accounts("fixture").length == 41, "sign-out preserves other accounts");
            System.setProperty("fixture.lockFailure", "true");
            boolean lockFailed = false;
            try { Accounts.setPassword(first, "bad"); }
            catch (IllegalStateException expected) { lockFailed = true; }
            finally { System.clearProperty("fixture.lockFailure"); }
            check(lockFailed && "old".equals(Accounts.password(first)), "lock failure rejects changes");
            check(next.mkdir(), "block write");
            boolean failed = false;
            try { Accounts.setPassword(first, "new"); }
            catch (IllegalStateException expected) { failed = true; }
            check(failed && "old".equals(Accounts.password(first)), "failed write rolls back");
            Files.write(data.toPath(), "{".getBytes(StandardCharsets.UTF_8));
            check(!Accounts.add(new Account("lost", "fixture"), null, null), "malformed data rejects write");
            check("{".equals(new String(Files.readAllBytes(data.toPath()), StandardCharsets.UTF_8)), "bad data preserved");
            Files.write(data.toPath(), "{\"accounts\":42}".getBytes(StandardCharsets.UTF_8));
            check(!Accounts.add(new Account("lost", "fixture"), null, null), "invalid account list rejects write");
            check("{\"accounts\":42}".equals(new String(Files.readAllBytes(data.toPath()), StandardCharsets.UTF_8)),
                    "invalid account list preserved");
            String invalidData = "{\"accounts\":[{\"name\":\"saved\",\"type\":\"fixture\",\"data\":42}]}";
            Files.write(data.toPath(), invalidData.getBytes(StandardCharsets.UTF_8));
            check(!Accounts.add(new Account("lost", "fixture"), null, null), "invalid account data rejects write");
            check(invalidData.equals(new String(Files.readAllBytes(data.toPath()), StandardCharsets.UTF_8)),
                    "invalid account data preserved");
            String invalidTokens = "{\"accounts\":[{\"name\":\"saved\",\"type\":\"fixture\",\"tokens\":42}]}";
            Files.write(data.toPath(), invalidTokens.getBytes(StandardCharsets.UTF_8));
            check(!Accounts.add(new Account("lost", "fixture"), null, null), "invalid account tokens reject write");
            check(invalidTokens.equals(new String(Files.readAllBytes(data.toPath()), StandardCharsets.UTF_8)),
                    "invalid account tokens preserved");
            System.out.println("Accounts merge checks passed");
        } finally {
            Files.deleteIfExists(next.toPath());
            Files.deleteIfExists(data.toPath());
            Files.deleteIfExists(marker.toPath());
            Files.deleteIfExists(lock.toPath());
            Files.deleteIfExists(folder.toPath());
            Files.deleteIfExists(root.toPath());
        }
    }
}
