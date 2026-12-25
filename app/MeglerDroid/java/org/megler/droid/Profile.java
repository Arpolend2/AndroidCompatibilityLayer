package org.megler.droid;

import android.os.Build;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.List;

/**
 * How one app is run: what it is told of the phone (the Android it runs on, the device), how it is shown, what its runtime
 * does. A profile is the global one (profiles/default.json) with each app's own on top (apps/<package>/profile.json),
 * which keeps only what was set for that app: a setting it does not have follows the global one.
 *
 * The settings reach the core three ways (docs/ANDROID.md, "Profiles"): as its flags, files in the app's data folder's
 * flags/ (sdk-34, no-jit, memory-1024, device-midrange and any other flag of the core's); as system properties and Build's
 * fields, its props.txt; and as what the shell itself does (the surface's scale and density, the orientation, the bars,
 * the permissions).
 */
final class Profile {
    /** One setting: its key, what kind, its choices for a list, its default. */
    static final class Field {
        final String key, kind;
        final String[] choices;
        final Object fallback;

        Field(String key, String kind, String[] choices, Object fallback) {
            this.key = key;
            this.kind = kind;
            this.choices = choices;
            this.fallback = fallback;
        }
    }

    static final String LIST = "list", BOOL = "bool", INT = "int", TEXT = "text", LINES = "lines";

    /** Every setting, in the editor's order. */
    static final Field[] FIELDS = {
        // What the app is told.
        new Field("sdk", LIST, new String[] { "0", "34", "33", "31", "30", "29", "28", "26", "24", "23", "21" }, "0"),
        new Field("device", LIST, new String[] { "megler", "host", "midrange", "custom" }, "megler"),
        new Field("props", LINES, null, ""),
        new Field("locale", TEXT, null, ""),
        // How it is shown.
        new Field("scale", LIST, new String[] { "100", "90", "75", "67", "50" }, "100"),
        new Field("dpi", INT, null, 0),
        new Field("orientation", LIST, new String[] { "app", "portrait", "landscape", "sensor" }, "app"),
        new Field("fullscreen", BOOL, null, false),
        new Field("gles", LIST, new String[] { "host", "none" }, "host"),
        // Its runtime.
        new Field("jit", BOOL, null, true),
        new Field("memory", INT, null, 0),
        new Field("fastCores", BOOL, null, false),
        new Field("gms", LIST, new String[] { "google", "microg", "none" }, "google"),
        new Field("permissions", LIST, new String[] { "grant", "ask", "deny" }, "grant"),
        new Field("flags", LINES, null, ""),
    };

    static Field field(String key) {
        for (Field f : FIELDS) if (f.key.equals(key)) return f;
        return null;
    }

    final JSONObject own;      // this profile's own settings
    final JSONObject inherited; // the one under it (the global profile's), or empty
    final File file;

    private Profile(File file, JSONObject own, JSONObject inherited) {
        this.file = file;
        this.own = own;
        this.inherited = inherited;
    }

    static Profile global(File filesDir) {
        File f = new File(filesDir, "profiles/default.json");
        return new Profile(f, Files.readJson(f), new JSONObject());
    }

    static Profile forApp(File filesDir, String pkg) {
        Profile g = global(filesDir);
        File f = new File(filesDir, "apps/" + pkg + "/profile.json");
        return new Profile(f, Files.readJson(f), g.own);
    }

    boolean isSet(String key) { return own.has(key); }

    Object get(String key) {
        if (own.has(key)) return own.opt(key);
        if (inherited.has(key)) return inherited.opt(key);
        Field f = field(key);
        return f != null ? f.fallback : null;
    }

    String str(String key) {
        Object v = get(key);
        return v == null ? "" : String.valueOf(v);
    }

    int integer(String key) {
        Object v = get(key);
        if (v instanceof Number) return ((Number) v).intValue();
        try { return Integer.parseInt(String.valueOf(v).trim()); } catch (NumberFormatException e) { return 0; }
    }

    boolean bool(String key) {
        Object v = get(key);
        return v instanceof Boolean ? (Boolean) v : "true".equals(String.valueOf(v));
    }

    void set(String key, Object value) {
        try {
            if (value == null) own.remove(key);
            else own.put(key, value);
        } catch (JSONException ignored) {
        }
    }

    void save() throws IOException {
        try {
            Files.writeText(file, own.toString(2));
        } catch (JSONException e) {
            throw new IOException(e.toString());
        }
    }

    // ----------------------------------------------------- into the core

    /** The flags of the core's this profile turns on (each a file in the data folder's flags/). */
    List<String> flags() {
        List<String> out = new ArrayList<String>();
        int sdk = integer("sdk");
        if (sdk > 0) out.add("sdk-" + sdk);
        if ("midrange".equals(str("device"))) out.add("device-midrange");
        if (!bool("jit")) out.add("no-jit");
        int mem = integer("memory");
        if (mem > 0) out.add("memory-" + mem);
        if (bool("fastCores")) out.add("fast-cores");
        // The phone's own OpenGL ES, taken as an EGL that is not ANGLE's (jni/droid_jni.c, host_gl).
        if (!"none".equals(str("gles"))) out.add("egl-default-display");
        for (String line : str("flags").split("\n")) {
            String f = line.trim();
            if (f.length() > 0 && !f.startsWith("#") && f.indexOf('/') < 0 && !f.startsWith(".")) out.add(f);
        }
        return out;
    }

    /** The system properties it sets (props.txt): the device it names, then its own lines. */
    String props() {
        StringBuilder b = new StringBuilder("# Written by Megler from the app's profile: profile.json\n");
        if ("host".equals(str("device"))) {
            // This phone's own identity, for an app that checks it is what it says.
            prop(b, "ro.product.model", Build.MODEL);
            prop(b, "ro.product.brand", Build.BRAND);
            prop(b, "ro.product.name", Build.PRODUCT);
            prop(b, "ro.product.device", Build.DEVICE);
            prop(b, "ro.product.board", Build.BOARD);
            prop(b, "ro.product.manufacturer", Build.MANUFACTURER);
            prop(b, "ro.hardware", Build.HARDWARE);
        }
        String locale = str("locale").trim();
        if (locale.length() > 0) {
            prop(b, "persist.sys.locale", locale);
            prop(b, "ro.product.locale", locale);
        }
        if ("custom".equals(str("device")) || str("props").length() > 0) {
            for (String line : str("props").split("\n")) {
                String l = line.trim();
                if (l.length() > 0 && l.indexOf('=') > 0) b.append(l).append('\n');
            }
        }
        return b.toString();
    }

    private static void prop(StringBuilder b, String name, String value) {
        if (value != null && value.length() > 0) b.append(name).append('=').append(value.replace('\n', ' ')).append('\n');
    }

    /**
     * Writes what the core reads of the profile into the app's data folder: its flags (those this shell put there last time
     * taken away first, the rest left as they are) and its props.txt.
     */
    void apply(File dataDir) throws IOException {
        File flagsDir = new File(dataDir, "flags");
        flagsDir.mkdirs();
        File mine = new File(flagsDir, ".profile");
        for (String old : Files.readText(mine).split("\n")) {
            if (old.trim().length() > 0) new File(flagsDir, old.trim()).delete();
        }
        StringBuilder list = new StringBuilder();
        for (String f : flags()) {
            File flag = new File(flagsDir, f);
            if (!flag.exists()) new FileOutputStream(flag).close();
            list.append(f).append('\n');
        }
        Files.writeText(mine, list.toString());
        Files.writeText(new File(dataDir, "props.txt"), props());
    }

    /** The settings as they come out for the app, its own and those it follows, for the log. */
    String describe() {
        JSONObject all = new JSONObject();
        try {
            for (Field f : FIELDS) all.put(f.key, get(f.key));
        } catch (JSONException ignored) {
        }
        return all.toString();
    }

    /** Copies another profile's own settings into this one's (the editor's "same as" another app). */
    void copyFrom(Profile other) {
        Iterator<String> keys = other.own.keys();
        while (keys.hasNext()) {
            String k = keys.next();
            set(k, other.own.opt(k));
        }
    }

    static JSONArray keys() {
        JSONArray a = new JSONArray();
        for (Field f : FIELDS) a.put(f.key);
        return a;
    }
}
