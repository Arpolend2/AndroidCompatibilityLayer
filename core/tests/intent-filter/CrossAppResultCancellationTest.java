package megler;

import android.app.Activity;
import java.io.File;
import java.nio.file.Files;

public final class CrossAppResultCancellationTest {
    public static void main(String[] args) throws Exception {
        File shared = Files.createTempDirectory("acl-crossapp-results-").toFile();
        System.setProperty("acl.crossapp.results", shared.getPath());
        Activity caller = new Activity();
        File note = new File(shared, "results/example.other/example.other.Main.caller");
        if (!AppResults.await(caller, 7, "example.other", "example.other.Main") || !note.isFile())
            throw new AssertionError("result request was not recorded");
        if (AppResults.await(caller, 8, "example.other", "example.other.Other"))
            throw new AssertionError("pending request was overwritten");
        AppResults.cancelAwait();
        if (note.exists()) throw new AssertionError("rejected launch left a caller note");
        if (!AppResults.await(caller, 9, "example.other", "example.other.Main"))
            throw new AssertionError("canceled request remained pending");
        AppResults.cancelAwait();
        if (!note.getParentFile().delete() || !note.getParentFile().getParentFile().delete() || !shared.delete())
            throw new AssertionError("fixture cleanup");
        System.out.println("CrossAppResultCancellationTest: PASS");
    }
}
