// Megler: Android's, the certificates of <certificates src="user"/> (NetworkSecurityConfigProvider.java says why this package
// is here): the authorities the user installed, in the user's cacerts-added folder -- here that of the folder every app of
// Megler's shares (megler.UserCerts, issue #103). Until 0.1.0.885 it had none: there was no such folder or setting here.
package android.security.net.config;

/** The authorities the user added (megler.UserCerts.addedDirectory). */
public final class UserCertificateSource extends DirectoryCertificateSource {
    private static final class NoPreloadHolder {
        private static final UserCertificateSource INSTANCE = new UserCertificateSource();
    }

    private UserCertificateSource() {
        super(megler.UserCerts.addedDirectory());
    }

    public static UserCertificateSource getInstance() {
        return NoPreloadHolder.INSTANCE;
    }

    @Override protected boolean isCertMarkedAsRemoved(String caFile) {
        return false;
    }

    @Override public String toString() { return "user"; }
}
