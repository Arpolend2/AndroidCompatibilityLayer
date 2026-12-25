// Megler: the certificate authorities the user installed (issue #103), Android's "user" trust store, every app's.
//
// On Android 9 the user installs an authority's certificate through Settings (Security & location, Encryption & credentials,
// Install from storage) or an app's KeyChain.createInstallIntent(), both the certificate installer's screen; the KeyChain
// service writes it into the user's cacerts-added folder (/data/misc/user/0/cacerts-added), a file for each certificate named
// as the system's cacerts are (the subject's X509_NAME_hash_old, a dot, a number). Three things read that folder: the network
// security configuration's <certificates src="user"/> (android.security.net.config.UserCertificateSource), which an app
// targeting Android 6 (API 23) or lower has in its default configuration and a newer app only where its configuration says so;
// conscrypt's TrustedCertificateStore, whose user directory the process is given at its start (setDefaultUserDirectory), and
// which the "AndroidCAStore" KeyStore lists as "user:<file>" aliases; and Settings' Trusted credentials, through the KeyChain
// service (megler.PlatformInterfaces.KeyChains), whose User tab lists them and removes one.
//
// Here the folder is the same, in the folder every app of Megler's shares (megler.MicroG.SHARED): misc/user/0/cacerts-added,
// so an authority installed in one app (or in Android's Settings) is every app's from its next start, as on Android, where
// running apps hear KeyChain.ACTION_TRUST_STORE_CHANGED (the process that installs it takes it at once: install). Megler's
// screen of the certificate installer is megler.SystemScreens.InstallCertificate. Only certificate authorities' certificates
// are installed as trusted credentials (Android's installer installs a certificate without a key and not a CA's as nothing).
// Android's own list of the system's authorities turned off (cacerts-removed) is not kept: none is turned off here.
package megler;

import java.io.File;
import java.io.FileOutputStream;
import java.security.MessageDigest;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public final class UserCerts {
    private UserCerts() {}

    /** The user's folder of Android's (/data/misc/user/0): the one every app shares, else the app's own where there is none. */
    public static File userDirectory() {
        File shared = new File(MicroG.SHARED);
        return new File(shared.isDirectory() ? shared : new File(Native.dataDir()), "misc/user/0");
    }

    /** The folder of the user's authorities, as Android's cacerts-added. */
    public static File addedDirectory() { return new File(userDirectory(), "cacerts-added"); }

    /**
     * At the process's start, before any TLS (megler.AppRunner, as Android's ActivityThread.handleBindApplication): conscrypt's
     * TrustedCertificateStore is given the user's folder, so the "AndroidCAStore" KeyStore lists the user's authorities as
     * "user:" aliases. Where conscrypt's classes are not there (the runtime's stand-in), nothing.
     */
    public static void bind() {
        try {
            Class.forName("com.android.org.conscrypt.TrustedCertificateStore").getMethod("setDefaultUserDirectory", File.class).invoke(null, userDirectory());
        } catch (Throwable t) {
            // (no conscrypt: no AndroidCAStore either)
        }
    }

    /** The file names of the user's authorities, sorted ("a1b2c3d4.0"...): their aliases without "user:". */
    public static List<String> names() {
        String[] names = addedDirectory().list();
        ArrayList<String> out = new ArrayList<>();
        if (names == null) return out;
        Arrays.sort(names);
        for (String n : names) if (valid(n)) out.add(n);
        return out;
    }

    /* A name of Android's: eight hex digits, a dot, a number. */
    static boolean valid(String n) {
        if (n == null || n.length() < 10 || n.charAt(8) != '.') return false;
        for (int i = 0; i < n.length(); i++) {
            char c = n.charAt(i);
            if (i == 8) continue;
            if (i < 8 ? Character.digit(c, 16) < 0 : (c < '0' || c > '9')) return false;
        }
        return true;
    }

    /** The certificate of that file name ("user:" alias without the prefix), or null. */
    public static X509Certificate read(String name) {
        if (!valid(name)) return null;
        File f = new File(addedDirectory(), name);
        if (!f.isFile()) return null;
        try (java.io.InputStream in = new java.io.BufferedInputStream(new java.io.FileInputStream(f))) {
            return (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(in);
        } catch (Exception e) {
            android.util.Log.w("Megler", "certificates: the user's authority " + name + " could not be read: " + e);
            return null;
        }
    }

    /** Whether the certificate is a certificate authority's (its basic constraints say CA), as Android's installer installs. */
    public static boolean isAuthority(X509Certificate c) { return c != null && c.getBasicConstraints() >= 0; }

    /**
     * The certificate installed among the user's authorities: its file name ("user:" alias without the prefix), that of the same
     * certificate already there, or null where it is not an authority's or could not be written. The trust of this process is
     * told at once; other processes take it at their next start.
     */
    public static synchronized String install(X509Certificate c) {
        if (!isAuthority(c)) return null;
        File dir = addedDirectory();
        if (!dir.isDirectory() && !dir.mkdirs()) {
            android.util.Log.w("Megler", "certificates: " + dir + " could not be made");
            return null;
        }
        try {
            byte[] der = c.getEncoded();
            String hash = hash(c);
            for (int n = 0; ; n++) {
                String name = hash + "." + n;
                File f = new File(dir, name);
                if (f.exists()) {
                    X509Certificate there = read(name);
                    if (there != null && Arrays.equals(there.getEncoded(), der)) return name;
                    continue;
                }
                File tmp = new File(dir, name + ".tmp");
                try (FileOutputStream out = new FileOutputStream(tmp)) {
                    out.write(der);
                }
                if (!tmp.renameTo(f)) {
                    tmp.delete();
                    return null;
                }
                android.util.Log.i("Megler", "certificates: the user installed the authority " + c.getSubjectX500Principal().getName() + " (user:" + name
                    + "): trusted by apps that trust the user's authorities");
                changed();
                return name;
            }
        } catch (Exception e) {
            android.util.Log.w("Megler", "certificates: the authority could not be installed: " + e);
            return null;
        }
    }

    /** That authority of the user's removed (its file name, or its "user:" alias); false where there was none. */
    public static synchronized boolean remove(String name) {
        if (name != null && name.startsWith("user:")) name = name.substring(5);
        if (!valid(name)) return false;
        File f = new File(addedDirectory(), name);
        if (!f.isFile() || !f.delete()) return false;
        android.util.Log.i("Megler", "certificates: the user's authority user:" + name + " removed");
        changed();
        return true;
    }

    /* The trust of this process told the store changed, as Android's ActivityThread is (KeyChain.ACTION_TRUST_STORE_CHANGED). */
    private static void changed() {
        try {
            android.security.net.config.ApplicationConfig config = android.security.net.config.ApplicationConfig.getDefaultInstance();
            if (config != null) config.handleTrustStorageUpdate();
        } catch (Throwable t) {
            android.util.Log.w("Megler", "certificates: the trust of this process could not be told: " + t);
        }
    }

    /** X509_NAME_hash_old of the certificate's subject, as Android's cacerts files are named. */
    static String hash(X509Certificate c) throws java.security.NoSuchAlgorithmException {
        byte[] md = MessageDigest.getInstance("MD5").digest(c.getSubjectX500Principal().getEncoded());
        int h = (md[0] & 0xff) | ((md[1] & 0xff) << 8) | ((md[2] & 0xff) << 16) | ((md[3] & 0xff) << 24);
        String hex = Integer.toHexString(h);
        return "00000000".substring(hex.length()) + hex;
    }

    /** The certificates in these bytes: DER, or PEM with one or more. Empty where there are none. */
    public static List<X509Certificate> parse(byte[] bytes) {
        ArrayList<X509Certificate> out = new ArrayList<>();
        if (bytes == null || bytes.length == 0) return out;
        try {
            for (java.security.cert.Certificate c : CertificateFactory.getInstance("X.509").generateCertificates(new java.io.ByteArrayInputStream(bytes)))
                if (c instanceof X509Certificate) out.add((X509Certificate) c);
        } catch (Exception e) {
            android.util.Log.w("Megler", "certificates: no certificate could be read: " + e);
        }
        return out;
    }
}
