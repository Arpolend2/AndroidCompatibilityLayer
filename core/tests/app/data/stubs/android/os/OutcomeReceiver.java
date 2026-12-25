package android.os;

/** Compile-only (tools/build-test-app.sh, "stubs"): Android 12's interface, which the step credential-providers' provider answers through (android.jar 29 has none). */
public interface OutcomeReceiver<R, E extends Throwable> {
    void onResult(R result);
    default void onError(E error) {}
}
