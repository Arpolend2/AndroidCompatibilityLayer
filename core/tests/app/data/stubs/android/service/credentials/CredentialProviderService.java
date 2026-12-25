package android.service.credentials;

/** Compile-only (tools/build-test-app.sh, "stubs"): what the step credential-providers' provider extends of Android 14's class (android.jar 29 has none). */
public abstract class CredentialProviderService extends android.app.Service {
    public static final String SERVICE_INTERFACE = "android.service.credentials.CredentialProviderService";
    public static final String EXTRA_GET_CREDENTIAL_REQUEST = "android.service.credentials.extra.GET_CREDENTIAL_REQUEST";
    public static final String EXTRA_GET_CREDENTIAL_RESPONSE = "android.service.credentials.extra.GET_CREDENTIAL_RESPONSE";
    public abstract void onBeginGetCredential(BeginGetCredentialRequest request, android.os.CancellationSignal cancellationSignal,
                                              android.os.OutcomeReceiver<BeginGetCredentialResponse, android.credentials.GetCredentialException> callback);
    public abstract void onBeginCreateCredential(BeginCreateCredentialRequest request, android.os.CancellationSignal cancellationSignal,
                                                 android.os.OutcomeReceiver<BeginCreateCredentialResponse, android.credentials.CreateCredentialException> callback);
    public abstract void onClearCredentialState(ClearCredentialStateRequest request, android.os.CancellationSignal cancellationSignal,
                                                android.os.OutcomeReceiver<Void, android.credentials.ClearCredentialStateException> callback);
    public android.os.IBinder onBind(android.content.Intent intent) { return null; }
}
