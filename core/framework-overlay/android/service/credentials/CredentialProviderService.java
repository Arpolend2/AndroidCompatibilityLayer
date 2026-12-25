// Overlay of core/framework/gen-src/android/service/credentials/CredentialProviderService.java (tools/build-framework.sh): the
// original's onBind is a signature's null. Android's gives the system's Credential Manager the provider's
// ICredentialProviderService, through which it asks onBeginGetCredential and onBeginCreateCredential; here that manager is
// Megler's, in the app's process (megler.Credentials), and the provider it asks is Google Play services' hosted there (their
// PasswordAndPasskeyService, GoogleIdService, RemoteService). Its binding -- Megler's own category, one of the two actions
// of a credential provider -- is given the service itself (megler.Credentials.bound); any other binding gets none, as
// before: an app binding a provider's service with its own intent gets nothing of it on Android either.
package android.service.credentials;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public abstract class CredentialProviderService extends android.app.Service {
    public static final java.lang.String EXTRA_AUTOFILL_ID = "android.service.credentials.extra.AUTOFILL_ID";
    public static final java.lang.String EXTRA_BEGIN_GET_CREDENTIAL_REQUEST = "android.service.credentials.extra.BEGIN_GET_CREDENTIAL_REQUEST";
    public static final java.lang.String EXTRA_BEGIN_GET_CREDENTIAL_RESPONSE = "android.service.credentials.extra.BEGIN_GET_CREDENTIAL_RESPONSE";
    public static final java.lang.String EXTRA_CREATE_CREDENTIAL_EXCEPTION = "android.service.credentials.extra.CREATE_CREDENTIAL_EXCEPTION";
    public static final java.lang.String EXTRA_CREATE_CREDENTIAL_REQUEST = "android.service.credentials.extra.CREATE_CREDENTIAL_REQUEST";
    public static final java.lang.String EXTRA_CREATE_CREDENTIAL_RESPONSE = "android.service.credentials.extra.CREATE_CREDENTIAL_RESPONSE";
    public static final java.lang.String EXTRA_GET_CREDENTIAL_EXCEPTION = "android.service.credentials.extra.GET_CREDENTIAL_EXCEPTION";
    public static final java.lang.String EXTRA_GET_CREDENTIAL_REQUEST = "android.service.credentials.extra.GET_CREDENTIAL_REQUEST";
    public static final java.lang.String EXTRA_GET_CREDENTIAL_RESPONSE = "android.service.credentials.extra.GET_CREDENTIAL_RESPONSE";
    public static final java.lang.String SERVICE_INTERFACE = "android.service.credentials.CredentialProviderService";
    public static final java.lang.String SERVICE_META_DATA = "android.credentials.provider";
    public static final java.lang.String SYSTEM_SERVICE_INTERFACE = "android.service.credentials.system.CredentialProviderService";
    public static final java.lang.String TEST_SYSTEM_PROVIDER_META_DATA_KEY = "android.credentials.testsystemprovider";
    public CredentialProviderService() { super(); }
    public abstract void onBeginCreateCredential(android.service.credentials.BeginCreateCredentialRequest request, android.os.CancellationSignal cancellationSignal, android.os.OutcomeReceiver callback);
    public abstract void onBeginGetCredential(android.service.credentials.BeginGetCredentialRequest request, android.os.CancellationSignal cancellationSignal, android.os.OutcomeReceiver callback);
    @Override public android.os.IBinder onBind(android.content.Intent intent) { return megler.Credentials.bound(this, intent); }
    public abstract void onClearCredentialState(android.service.credentials.ClearCredentialStateRequest request, android.os.CancellationSignal cancellationSignal, android.os.OutcomeReceiver callback);
}
