// Overlay of the generated android.security.keystore.KeyInfo, whose constructor kept nothing: what the key store says of a key
// (megler.KeyStoreProvider's KeyFactory and SecretKeyFactory make it) is kept and given back, as Android's is.
package android.security.keystore;

/**
 * What Android's key store says of one of its keys: KeyFactory.getKeySpec(privateKey, KeyInfo.class) and
 * SecretKeyFactory.getKeySpec(secretKey, KeyInfo.class) of the provider "AndroidKeyStore".
 */
public class KeyInfo implements java.security.spec.KeySpec {
    private final String mKeystoreAlias;
    private final boolean mInsideSecureHardware;
    private final int mOrigin, mKeySize;
    private final java.util.Date mKeyValidityStart, mKeyValidityForOriginationEnd, mKeyValidityForConsumptionEnd;
    private final int mPurposes;
    private final String[] mEncryptionPaddings, mSignaturePaddings, mDigests, mBlockModes;
    private final boolean mUserAuthenticationRequired;
    private final int mUserAuthenticationValidityDurationSeconds, mUserAuthenticationType;
    private final boolean mUserAuthenticationRequirementEnforcedBySecureHardware, mUserAuthenticationValidWhileOnBody, mUnlockedDeviceRequired,
            mTrustedUserPresenceRequired, mInvalidatedByBiometricEnrollment, mUserConfirmationRequired;
    private final int mSecurityLevel, mRemainingUsageCount;

    public KeyInfo(String keystoreAlias, boolean insideSecureHardware, int origin, int keySize, java.util.Date keyValidityStart,
            java.util.Date keyValidityForOriginationEnd, java.util.Date keyValidityForConsumptionEnd, int purposes, String[] encryptionPaddings,
            String[] signaturePaddings, String[] digests, String[] blockModes, boolean userAuthenticationRequired,
            int userAuthenticationValidityDurationSeconds, int userAuthenticationType, boolean userAuthenticationRequirementEnforcedBySecureHardware,
            boolean userAuthenticationValidWhileOnBody, boolean unlockedDeviceRequired, boolean trustedUserPresenceRequired,
            boolean invalidatedByBiometricEnrollment, boolean userConfirmationRequired, int securityLevel, int remainingUsageCount) {
        mKeystoreAlias = keystoreAlias;
        mInsideSecureHardware = insideSecureHardware;
        mOrigin = origin;
        mKeySize = keySize;
        mKeyValidityStart = copy(keyValidityStart);
        mKeyValidityForOriginationEnd = copy(keyValidityForOriginationEnd);
        mKeyValidityForConsumptionEnd = copy(keyValidityForConsumptionEnd);
        mPurposes = purposes;
        mEncryptionPaddings = copy(encryptionPaddings);
        mSignaturePaddings = copy(signaturePaddings);
        mDigests = copy(digests);
        mBlockModes = copy(blockModes);
        mUserAuthenticationRequired = userAuthenticationRequired;
        mUserAuthenticationValidityDurationSeconds = userAuthenticationValidityDurationSeconds;
        mUserAuthenticationType = userAuthenticationType;
        mUserAuthenticationRequirementEnforcedBySecureHardware = userAuthenticationRequirementEnforcedBySecureHardware;
        mUserAuthenticationValidWhileOnBody = userAuthenticationValidWhileOnBody;
        mUnlockedDeviceRequired = unlockedDeviceRequired;
        mTrustedUserPresenceRequired = trustedUserPresenceRequired;
        mInvalidatedByBiometricEnrollment = invalidatedByBiometricEnrollment;
        mUserConfirmationRequired = userConfirmationRequired;
        mSecurityLevel = securityLevel;
        mRemainingUsageCount = remainingUsageCount;
    }

    private static java.util.Date copy(java.util.Date d) { return d == null ? null : new java.util.Date(d.getTime()); }
    private static String[] copy(String[] a) { return a == null ? new String[0] : a.clone(); }

    public String getKeystoreAlias() { return mKeystoreAlias; }
    public boolean isInsideSecureHardware() { return mInsideSecureHardware; }
    public int getOrigin() { return mOrigin; }
    public int getKeySize() { return mKeySize; }
    public java.util.Date getKeyValidityStart() { return copy(mKeyValidityStart); }
    public java.util.Date getKeyValidityForConsumptionEnd() { return copy(mKeyValidityForConsumptionEnd); }
    public java.util.Date getKeyValidityForOriginationEnd() { return copy(mKeyValidityForOriginationEnd); }
    public int getPurposes() { return mPurposes; }
    public String[] getBlockModes() { return copy(mBlockModes); }
    public String[] getEncryptionPaddings() { return copy(mEncryptionPaddings); }
    public String[] getSignaturePaddings() { return copy(mSignaturePaddings); }
    public String[] getDigests() { return copy(mDigests); }
    public boolean isUserAuthenticationRequired() { return mUserAuthenticationRequired; }
    public int getUserAuthenticationValidityDurationSeconds() { return mUserAuthenticationValidityDurationSeconds; }
    public int getUserAuthenticationType() { return mUserAuthenticationType; }
    public boolean isUserAuthenticationRequirementEnforcedBySecureHardware() { return mUserAuthenticationRequirementEnforcedBySecureHardware; }
    public boolean isUserAuthenticationValidWhileOnBody() { return mUserAuthenticationValidWhileOnBody; }
    public boolean isUnlockedDeviceRequired() { return mUnlockedDeviceRequired; }
    public boolean isTrustedUserPresenceRequired() { return mTrustedUserPresenceRequired; }
    public boolean isInvalidatedByBiometricEnrollment() { return mInvalidatedByBiometricEnrollment; }
    public boolean isUserConfirmationRequired() { return mUserConfirmationRequired; }
    public int getSecurityLevel() { return mSecurityLevel; }
    public int getRemainingUsageCount() { return mRemainingUsageCount; }
}
