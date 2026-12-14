package android.app;

import android.content.Intent;

public class Activity extends android.content.ContextWrapper {
    public Activity() { super(null); }
    public void meglerAttach(android.content.Context context, android.app.Application application, Intent intent,
            megler.Manifest.Component component, Activity caller, int request) { attachBaseContext(context); }
    public static final int RESULT_CANCELED = 0;
    public boolean isFinishing() { return false; }
    public boolean isDestroyed() { return false; }
    public void meglerActivityResult(int request, int code, Intent data) {}
    public int meglerResultCode() { return RESULT_CANCELED; }
    public Intent meglerResultData() { return null; }
}
