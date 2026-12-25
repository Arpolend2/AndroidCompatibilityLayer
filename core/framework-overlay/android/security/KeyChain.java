// Overlay: android.security.KeyChain, the generated stub (core/framework/gen-src) with its connection to the KeyChain service
// and its certificates.
//
// Why. bind and bindAsUser (hidden) answered null, and toCertificate null. Android's own Settings (AOSP 9) lists the
// authorities the phone trusts (Security & location, Encryption & credentials, Trusted credentials) through the KeyChain
// app's service: it binds to it, asks it for the aliases of the system's and the user's certificates and each one's bytes,
// and makes each a certificate with toCertificate. On null it ended. Megler has no KeyChain app: the connection's service
// is megler.PlatformInterfaces' (KeyChains: the Android root's etc/security/cacerts, which every app trusts, and the
// authorities the user installed, megler.UserCerts), and toCertificate and toCertificates read X.509 certificates as
// Android's do. createInstallIntent is Android's intent of the certificate installer, whose screen Megler shows
// (megler.SystemScreens.InstallCertificate; it answered null, issue #103). Everything else is the generated stub's.
package android.security;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public final class KeyChain {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    public static final java.lang.String ACCOUNT_TYPE = "com.android.keychain";
    public static final java.lang.String ACTION_KEYCHAIN_CHANGED = "android.security.action.KEYCHAIN_CHANGED";
    public static final java.lang.String ACTION_KEY_ACCESS_CHANGED = "android.security.action.KEY_ACCESS_CHANGED";
    public static final java.lang.String ACTION_STORAGE_CHANGED = "android.security.STORAGE_CHANGED";
    public static final java.lang.String ACTION_TRUST_STORE_CHANGED = "android.security.action.TRUST_STORE_CHANGED";
    public static final java.lang.String EXTRA_ALIAS = "alias";
    public static final java.lang.String EXTRA_AUTHENTICATION_POLICY = "android.security.extra.AUTHENTICATION_POLICY";
    public static final java.lang.String EXTRA_CERTIFICATE = "CERT";
    public static final java.lang.String EXTRA_ISSUERS = "issuers";
    public static final java.lang.String EXTRA_KEY_ACCESSIBLE = "android.security.extra.KEY_ACCESSIBLE";
    public static final java.lang.String EXTRA_KEY_ALIAS = "android.security.extra.KEY_ALIAS";
    public static final java.lang.String EXTRA_KEY_TYPES = "key_types";
    public static final java.lang.String EXTRA_NAME = "name";
    public static final java.lang.String EXTRA_PKCS12 = "PKCS12";
    public static final java.lang.String EXTRA_RESPONSE = "response";
    public static final java.lang.String EXTRA_SENDER = "sender";
    public static final java.lang.String EXTRA_URI = "uri";
    public static final java.lang.String GRANT_ALIAS_PREFIX = "ks2_keychain_grant_id:";
    public static final java.lang.String KEY_ALIAS_SELECTION_DENIED = "android:alias-selection-denied";
    public static final int KEY_ATTESTATION_CANNOT_ATTEST_IDS = 3;
    public static final int KEY_ATTESTATION_CANNOT_COLLECT_DATA = 2;
    public static final int KEY_ATTESTATION_FAILURE = 4;
    public static final int KEY_ATTESTATION_MISSING_CHALLENGE = 1;
    public static final int KEY_ATTESTATION_SUCCESS = 0;
    public static final int KEY_GEN_FAILURE = 7;
    public static final int KEY_GEN_INVALID_ALGORITHM_PARAMETERS = 4;
    public static final int KEY_GEN_MISSING_ALIAS = 1;
    public static final int KEY_GEN_NO_KEYSTORE_PROVIDER = 5;
    public static final int KEY_GEN_NO_SUCH_ALGORITHM = 3;
    public static final int KEY_GEN_STRONGBOX_UNAVAILABLE = 6;
    public static final int KEY_GEN_SUCCESS = 0;
    public static final int KEY_GEN_SUPERFLUOUS_ATTESTATION_CHALLENGE = 2;
    public static final java.lang.String LOG = "KeyChain";
    public KeyChain() {}
    public static android.security.KeyChain.KeyChainConnection bind(android.content.Context p0) { return bindAsUser(p0, android.os.Process.myUserHandle()); }
    public static android.security.KeyChain.KeyChainConnection bindAsUser(android.content.Context p0, android.os.Handler p1, android.os.UserHandle p2) { return bindAsUser(p0, p2); }
    public static android.security.KeyChain.KeyChainConnection bindAsUser(android.content.Context p0, android.os.UserHandle p1) {
        if (p0 == null) throw new NullPointerException("context == null");
        return new KeyChainConnection(p0, null, (android.security.IKeyChainService) megler.PlatformInterfaces.local("android.security.IKeyChainService"));
    }
    public static void choosePrivateKeyAlias(android.app.Activity p0, android.security.KeyChainAliasCallback p1, java.lang.String[] p2, java.security.Principal[] p3, android.net.Uri p4, java.lang.String p5) {}
    public static void choosePrivateKeyAlias(android.app.Activity p0, android.security.KeyChainAliasCallback p1, java.lang.String[] p2, java.security.Principal[] p3, java.lang.String p4, int p5, java.lang.String p6) {}
    /* As Android's: the certificate installer's screen (com.android.certinstaller's), which Megler shows itself
       (megler.SystemScreens.InstallCertificate): given EXTRA_CERTIFICATE, it installs that authority among the user's
       (megler.UserCerts) once the user says so; given nothing, it lets the user pick a certificate's file. */
    public static android.content.Intent createInstallIntent() {
        android.content.Intent i = new android.content.Intent(ACTION_INSTALL);
        i.setClassName("com.android.certinstaller", "com.android.certinstaller.CertInstallerMain");
        return i;
    }
    /* (KeyChain's hidden ACTION_INSTALL, the installer's action) */
    private static final String ACTION_INSTALL = "android.credentials.INSTALL";
    public static android.content.Intent createManageCredentialsIntent(android.security.AppUriAuthenticationPolicy p0) { return null; }
    public static java.security.cert.X509Certificate[] getCertificateChain(android.content.Context p0, java.lang.String p1) { return null; }
    public static android.security.AppUriAuthenticationPolicy getCredentialManagementAppPolicy(android.content.Context p0) { return null; }
    public static java.lang.String getGrantString(android.system.keystore2.KeyDescriptor p0) { return null; }
    public static java.security.KeyPair getKeyPair(android.content.Context p0, java.lang.String p1) { return null; }
    public static java.security.PrivateKey getPrivateKey(android.content.Context p0, java.lang.String p1) { return null; }
    public static java.lang.String getWifiKeyGrantAsUser(android.content.Context p0, android.os.UserHandle p1, java.lang.String p2) { return null; }
    public static boolean hasWifiKeyGrantAsUser(android.content.Context p0, android.os.UserHandle p1, java.lang.String p2) { return false; }
    public static boolean isBoundKeyAlgorithm(java.lang.String p0) { return false; }
    public static boolean isCredentialManagementApp(android.content.Context p0) { return false; }
    public static boolean isKeyAlgorithmSupported(java.lang.String p0) { return false; }
    public static boolean removeCredentialManagementApp(android.content.Context p0) { return false; }
    public static boolean setCredentialManagementApp(android.content.Context p0, java.lang.String p1, android.security.AppUriAuthenticationPolicy p2) { return false; }
    public static java.security.cert.X509Certificate toCertificate(byte[] p0) {
        if (p0 == null) throw new IllegalArgumentException("bytes == null");
        try {
            return (java.security.cert.X509Certificate) java.security.cert.CertificateFactory.getInstance("X.509").generateCertificate(new java.io.ByteArrayInputStream(p0));
        } catch (java.security.cert.CertificateException e) {
            throw new AssertionError(e);
        }
    }
    public static java.util.Collection toCertificates(byte[] p0) {
        if (p0 == null) throw new IllegalArgumentException("bytes == null");
        try {
            return java.security.cert.CertificateFactory.getInstance("X.509").generateCertificates(new java.io.ByteArrayInputStream(p0));
        } catch (java.security.cert.CertificateException e) {
            throw new AssertionError(e);
        }
    }
    public static class KeyChainConnection implements java.io.Closeable {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        protected KeyChainConnection(android.content.Context p0, android.content.ServiceConnection p1, android.security.IKeyChainService p2) { meglerProps.put("Service", p2); }
        public void close() {}
        public android.security.IKeyChainService getService() { return (android.security.IKeyChainService) meglerProps.get("Service"); }
        KeyChainConnection() { this((android.content.Context) null, (android.content.ServiceConnection) null, (android.security.IKeyChainService) null); }
    }
}
