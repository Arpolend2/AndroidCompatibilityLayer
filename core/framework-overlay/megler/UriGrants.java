// Megler: a class of this framework's own, new. The URI permissions an app has taken to keep (ContentResolver's
// takePersistableUriPermission, releasePersistableUriPermission, getPersistedUriPermissions), kept for it from one run to
// the next as Android's activity manager keeps them: in a file of the app's data folder (megler-uri-permissions), a line a
// URI -- its read and write modes and when it was taken. Android keeps 512 at most for an app (the oldest go first).
//
// Why. They were kept nowhere: an app that had a folder of the phone's storage picked (ACTION_OPEN_DOCUMENT_TREE) and took
// the permission to keep it found it gone from getPersistedUriPermissions, and asked again at every start (issue #37).
package megler;

import android.content.Intent;
import android.content.UriPermission;
import android.net.Uri;
import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

public final class UriGrants {
    private UriGrants() {}
    private static final int MODES = Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION;
    /* Android's limit of persisted grants an app has (UriGrantsManagerService.MAX_PERSISTED_URI_GRANTS). */
    private static final int MOST = 512;

    /* The app's grants by URI: { modes, time taken }, oldest first; read from the file the first time. */
    private static LinkedHashMap<String, long[]> sGrants;

    private static File file() {
        return new File(ContextImpl.app().getApplicationInfo().dataDir, "megler-uri-permissions");
    }

    private static LinkedHashMap<String, long[]> grants() {
        if (sGrants != null) return sGrants;
        sGrants = new LinkedHashMap<>();
        File f = file();
        if (!f.isFile()) return sGrants;
        try (BufferedReader r = new BufferedReader(new InputStreamReader(new FileInputStream(f), StandardCharsets.UTF_8))) {
            for (String line; (line = r.readLine()) != null; ) {
                String[] p = line.split("\t", 3);
                if (p.length < 3) continue;
                try { sGrants.put(p[2], new long[] { Integer.parseInt(p[0]), Long.parseLong(p[1]) }); } catch (NumberFormatException e) {}
            }
        } catch (IOException e) {
            android.util.Log.w("Megler", "the app's kept URI permissions could not be read: " + e);
        }
        return sGrants;
    }

    private static void save() {
        File f = file(), next = new File(f.getPath() + ".new");
        try (Writer w = new OutputStreamWriter(new FileOutputStream(next), StandardCharsets.UTF_8)) {
            for (Map.Entry<String, long[]> e : sGrants.entrySet()) w.write(e.getValue()[0] + "\t" + e.getValue()[1] + "\t" + e.getKey() + "\n");
        } catch (IOException e) {
            android.util.Log.w("Megler", "the app's kept URI permissions could not be written: " + e);
            return;
        }
        if (!next.renameTo(f)) {
            f.delete();
            next.renameTo(f);
        }
    }

    /* As Android checks the flags: read, write or both, and nothing else. */
    private static int modes(int flags) {
        if ((flags & ~MODES) != 0 || (flags & MODES) == 0)
            throw new IllegalArgumentException("Requested flags 0x" + Integer.toHexString(flags) + ", but only 0x" + Integer.toHexString(MODES) + " are allowed");
        return flags & MODES;
    }

    /** ContentResolver.takePersistableUriPermission: the modes kept for the URI from now on, with the time they were taken. */
    public static synchronized void take(Uri uri, int flags) {
        if (uri == null) throw new NullPointerException("uri");
        int m = modes(flags);
        LinkedHashMap<String, long[]> g = grants();
        String key = uri.toString();
        long[] had = g.remove(key);
        g.put(key, new long[] { (had != null ? (int) had[0] : 0) | m, System.currentTimeMillis() });
        while (g.size() > MOST) g.remove(g.keySet().iterator().next());
        save();
    }

    /** ContentResolver.releasePersistableUriPermission: those modes no longer kept; the URI forgotten when it keeps none. */
    public static synchronized void release(Uri uri, int flags) {
        if (uri == null) throw new NullPointerException("uri");
        int m = modes(flags);
        LinkedHashMap<String, long[]> g = grants();
        long[] had = g.get(uri.toString());
        if (had == null) return;
        had[0] = (int) had[0] & ~m;
        if (had[0] == 0) g.remove(uri.toString());
        save();
    }

    /** ContentResolver.getPersistedUriPermissions: what the app keeps, oldest first. */
    public static synchronized List<UriPermission> list() {
        ArrayList<UriPermission> l = new ArrayList<>();
        for (Map.Entry<String, long[]> e : grants().entrySet()) l.add(new UriPermission(Uri.parse(e.getKey()), (int) e.getValue()[0], e.getValue()[1]));
        return l;
    }
}
