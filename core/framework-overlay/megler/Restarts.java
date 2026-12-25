// Megler: an app's process that ends with an activity still to come, or with one of another of its processes on the screen,
// is started again for it, as Android starts a process anew for the activities its task still has.
//
// Why. Jake Wharton's ProcessPhoenix restarts an app so: triggerRebirth starts its activity ProcessPhoenix, declared in a
// process of its own (android:process=":phoenix"), with the intents to start again among its extras, and ends the main
// process (Runtime.exit). Android starts ":phoenix" for the activity, whose onCreate starts those intents and ends its own
// process; Android starts a fresh main process for them. Here the app's processes are class scopes of one native process
// (megler.Processes), and the main one's exit ended everything: Viber called triggerRebirth twenty seconds after every start
// (its SQLite had found a database of its malformed, and its error handler restarts the app to open it again) and closed on
// the user each time (0.1.0.758, a Lumia 950 XL).
//
// So the activity starts posted and not made yet are remembered (AppRunner.startOwn: posted, taken), and when the app's own
// process ends (megler.Processes.exiting, the core's JVM_Exit: Runtime.exit, System.exit, Runtime.halt and so
// Process.killProcess of the app's pid) with any of them still to come -- or with activities of another of its processes on
// the stack, whose process Android keeps -- their intents are written out (megler.Flat) into a file of the services' shared
// folder, intents/<package>/restart, the core is told (Native.restartAsked: megler_restart_asked), and the shell starts the
// app again, a new process, which takes them (take) and starts them in place of its launcher activity, the first of them
// naming the process the app runs as (megler.Processes.started). ProcessPhoenix's two steps are two such starts: the main
// process ends with ProcessPhoenix to come, the app runs as ":phoenix" for it, and ":phoenix" ends with the main intent to
// come, which the app's next start runs as its main process.
//
// An exit with nothing to come ends the app as before. A record older than a minute is not taken (the shell could not start
// the app again then, and the user's next start is the launcher's), and an app that has asked so ten times in a row, each
// within a minute of its start, ends the eleventh time, as it would only go round.
package megler;

import android.content.Intent;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.util.ArrayList;

public final class Restarts {
    private Restarts() {}
    private static final String TAG = "Megler";
    private static final int MAGIC = 0x4D675273, VERSION = 1;
    /* A record older than this is not taken: the app was not started again for it. */
    private static final long FRESH_MS = 60_000;
    /* Restarts in a row, each within a minute of the start before, that an app may ask for. */
    private static final int IN_A_ROW = 10;

    /** An activity start posted to the main thread (AppRunner.startOwn) and not made yet. */
    public static final class Pending {
        final Intent intent;
        final Manifest.Component component;
        Pending(Intent intent, Manifest.Component component) { this.intent = intent; this.component = component; }
    }

    private static final ArrayList<Pending> sPending = new ArrayList<>();

    /** AppRunner.startOwn: activity `c` is to be started with `i` from the main loop. */
    public static Pending posted(Intent i, Manifest.Component c) {
        Pending p = new Pending(new Intent(i), c);
        synchronized (sPending) { sPending.add(p); }
        return p;
    }

    /** The main loop has come to it: made now, or failed. */
    public static void taken(Pending p) {
        if (p == null) return;
        synchronized (sPending) { sPending.remove(p); }
    }

    /* This start: how many restarts in a row it is the last of (0: the user's, or another app's), and when it began. */
    private static int sInARow;
    private static final long STARTED = System.currentTimeMillis();

    /* The record's file: in the services' shared folder, where no code of the app's looks (megler.PhoneApps has its intents
       for other apps beside it). */
    private static File file() { return new File(new File(MicroG.SHARED + "/intents"), Native.packageName() + "/restart"); }

    /**
     * The app's own process ends (megler.Processes.exiting), `status` its exit's: true when it is to be started again, its
     * intents written and the core told; false when it simply ends. Any thread.
     */
    static boolean atExit(int status) {
        String ending = Processes.own();
        ArrayList<Intent> again = new ArrayList<>();
        ArrayList<String> classes = new ArrayList<>();
        // The activities of another process on the stack, from the bottom: that process lives on, on Android. The app's own
        // (its manifest's), not those of Google Play services, another package or Megler's screens shown over it.
        try {
            for (int k = 0; k < AppRunner.stackSize(); k++) {
                android.app.Activity a = AppRunner.activityAt(k);
                Manifest.Component c = a.meglerInfo();
                if (c == null || Manifest.activity(c.name) != c || a.isFinishing() || ending.equals(Manifest.processOf(c)) || a.getIntent() == null) continue;
                again.add(new Intent(a.getIntent()));
                classes.add(c.name);
            }
        } catch (RuntimeException e) {
            // (another thread's exit while the main thread changes the stack: what was read is what goes)
        }
        // Then those still to come, in the order they were asked for, of any process: Android had them on the stack already.
        synchronized (sPending) {
            for (Pending p : sPending) {
                again.add(p.intent);
                classes.add(p.component.name);
            }
        }
        if (again.isEmpty()) return false;
        boolean quick = System.currentTimeMillis() - STARTED < FRESH_MS;
        if (quick && sInARow >= IN_A_ROW) {
            android.util.Log.w(TAG, "the app's process " + ending + " ends with " + classes.get(classes.size() - 1) + " to come, and it has been started"
                + " again for that " + sInARow + " times in a row, each within a minute of its start: it ends");
            return false;
        }
        try {
            ByteArrayOutputStream bytes = new ByteArrayOutputStream(512);
            DataOutputStream out = new DataOutputStream(bytes);
            out.writeInt(MAGIC);
            out.writeInt(VERSION);
            out.writeLong(System.currentTimeMillis());
            out.writeInt(quick ? sInARow + 1 : 1);
            out.writeUTF(ending);
            out.writeInt(again.size());
            for (int k = 0; k < again.size(); k++) {
                byte[] flat = Flat.intent(again.get(k));
                out.writeUTF(classes.get(k));
                out.writeInt(flat.length);
                out.write(flat);
            }
            out.flush();
            File f = file(), tmp = new File(f.getPath() + ".new");
            f.getParentFile().mkdirs();
            try (FileOutputStream o = new FileOutputStream(tmp)) { o.write(bytes.toByteArray()); }
            if (!tmp.renameTo(f)) {
                tmp.delete();
                throw new java.io.IOException("the record could not be put in place");
            }
        } catch (Exception e) {
            android.util.Log.w(TAG, "the app's process " + ending + " ends with " + classes.get(0) + " to come; it cannot be started again for it: " + e);
            return false;
        }
        StringBuilder list = new StringBuilder();
        for (String c : classes) list.append(list.length() == 0 ? "" : ", ").append(c);
        android.util.Log.i(TAG, "the app's process " + ending + " ends (exit " + status + ") with " + list + " to come: the app is started again for "
            + (classes.size() == 1 ? "it" : "them") + ", a new process, as Android starts one for the activities its task still has");
        Native.restartAsked(classes.get(0));
        return true;
    }

    /** What the app is started again for (take). */
    public static final class Again {
        /** The first activity's component, which names the process the app runs as. */
        public final Manifest.Component first;
        /** The process that ended, and how many restarts in a row this start is the last of. */
        public final String ended;
        public final int inARow;
        final ArrayList<byte[]> intents = new ArrayList<>();
        final ArrayList<String> classes = new ArrayList<>();
        Again(Manifest.Component first, String ended, int inARow) { this.first = first; this.ended = ended; this.inARow = inARow; }

        /** The intents, made by class loader `l`'s classes, in order; those that cannot be read are left out. */
        public ArrayList<Intent> intents(ClassLoader l) {
            ArrayList<Intent> out = new ArrayList<>();
            for (int k = 0; k < intents.size(); k++) {
                Intent i = Flat.intent(intents.get(k), l);
                if (i == null) continue;
                if (i.getComponent() == null) i.setComponent(new android.content.ComponentName(Native.packageName(), classes.get(k)));
                out.add(i);
            }
            return out;
        }
    }

    /**
     * megler.AppRunner.run, before any of the app's code: the record of the process that ended for this start, read and deleted;
     * null when there is none, when it is older than a minute, or when its first activity is not the manifest's.
     */
    public static Again take() {
        File f = file();
        if (!f.isFile()) return null;
        byte[] bytes;
        try {
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            try (FileInputStream in = new FileInputStream(f)) {
                byte[] part = new byte[8192];
                for (int n; (n = in.read(part)) > 0; ) b.write(part, 0, n);
            }
            bytes = b.toByteArray();
        } catch (Exception e) {
            android.util.Log.w(TAG, "the record of the app's restart cannot be read: " + e);
            f.delete();
            return null;
        } finally {
            f.delete();
        }
        try {
            DataInputStream in = new DataInputStream(new java.io.ByteArrayInputStream(bytes));
            if (in.readInt() != MAGIC || in.readInt() != VERSION) return null;
            long written = in.readLong();
            int inARow = in.readInt();
            String ended = in.readUTF();
            long age = System.currentTimeMillis() - written;
            Again a = null;
            for (int n = in.readInt(), k = 0; k < n; k++) {
                String cls = in.readUTF();
                byte[] flat = new byte[in.readInt()];
                in.readFully(flat);
                Manifest.Component c = Manifest.activity(cls);
                if (c == null) continue;
                if (a == null) a = new Again(c, ended, inARow);
                a.intents.add(flat);
                a.classes.add(cls);
            }
            if (a == null) return null;
            if (age < 0 || age > FRESH_MS) {
                android.util.Log.i(TAG, "the app's process " + ended + " asked " + (age / 1000) + " s ago to be started again for " + a.first.name
                    + ": too long ago, the app starts as it would");
                return null;
            }
            sInARow = inARow;
            android.util.Log.i(TAG, "the app is started again for " + a.first.name + (a.classes.size() > 1 ? " and " + (a.classes.size() - 1) + " more" : "")
                + ", which its process " + ended + " started as it ended" + (inARow > 1 ? " (" + inARow + " starts in a row)" : ""));
            return a;
        } catch (Exception e) {
            android.util.Log.w(TAG, "the record of the app's restart cannot be read: " + e);
            return null;
        }
    }
}
