package org.megler.droid;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/** Files, as the shell needs them. */
final class Files {
    private Files() {}

    static String readText(File f) {
        if (!f.isFile()) return "";
        try {
            InputStream in = new FileInputStream(f);
            try {
                return new String(readAll(in), "UTF-8");
            } finally {
                in.close();
            }
        } catch (IOException e) {
            return "";
        }
    }

    static JSONObject readJson(File f) {
        String t = readText(f);
        if (t.length() == 0) return new JSONObject();
        try {
            return new JSONObject(t);
        } catch (JSONException e) {
            return new JSONObject();
        }
    }

    /** Written whole or not at all: into a file beside it, then renamed over it. */
    static void writeText(File f, String text) throws IOException {
        writeBytes(f, text.getBytes("UTF-8"));
    }

    static void writeBytes(File f, byte[] data) throws IOException {
        File dir = f.getParentFile();
        if (dir != null) dir.mkdirs();
        File tmp = new File(f.getPath() + ".new");
        OutputStream out = new FileOutputStream(tmp);
        try {
            out.write(data);
        } finally {
            out.close();
        }
        if (!tmp.renameTo(f)) {
            f.delete();
            if (!tmp.renameTo(f)) throw new IOException("cannot write " + f);
        }
    }

    static byte[] readAll(InputStream in) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        copy(in, out);
        return out.toByteArray();
    }

    static long copy(InputStream in, OutputStream out) throws IOException {
        byte[] buf = new byte[256 * 1024];
        long total = 0;
        int n;
        while ((n = in.read(buf)) > 0) {
            out.write(buf, 0, n);
            total += n;
        }
        return total;
    }

    static void copyTo(InputStream in, File f) throws IOException {
        File dir = f.getParentFile();
        if (dir != null) dir.mkdirs();
        OutputStream out = new FileOutputStream(f);
        try {
            copy(in, out);
        } finally {
            out.close();
        }
    }

    static void deleteTree(File f) {
        File[] kids = f.listFiles();
        if (kids != null) for (File k : kids) deleteTree(k);
        f.delete();
    }

    /** The ZIP's files under `to` (nothing written outside it); how many. */
    static int unzip(InputStream in, File to) throws IOException {
        ZipInputStream zip = new ZipInputStream(in);
        String base = to.getCanonicalPath() + File.separator;
        int n = 0;
        ZipEntry e;
        while ((e = zip.getNextEntry()) != null) {
            File f = new File(to, e.getName());
            if (!f.getCanonicalPath().startsWith(base)) continue;
            if (e.isDirectory()) {
                f.mkdirs();
                continue;
            }
            copyTo(new NonClosing(zip), f);
            n++;
        }
        zip.close();
        return n;
    }

    /** A stream whose close leaves the one under it open (a ZIP's entry). */
    private static final class NonClosing extends InputStream {
        private final InputStream in;
        NonClosing(InputStream in) { this.in = in; }
        @Override public int read() throws IOException { return in.read(); }
        @Override public int read(byte[] b, int off, int len) throws IOException { return in.read(b, off, len); }
        @Override public void close() {}
    }
}
