package android.database;

import android.net.Uri;
import android.os.UserHandle;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;

public abstract class ContentObserver {
    private final android.os.Handler mHandler;
    public ContentObserver(android.os.Handler h) { mHandler = h; }
    public boolean deliverSelfNotifications() { return false; }
    public void onChange(boolean self) {}
    public void onChange(boolean self, Uri u) { onChange(self); }
    public void onChange(boolean self, Uri u, int flags) { onChange(self, u); }
    public void onChange(boolean self, Collection<Uri> uris, int flags) { for (Uri u : uris) onChange(self, u, flags); }
    public void onChange(boolean self, Collection<Uri> uris, int flags, UserHandle user) { onChange(self, uris, flags); }
    public void onChange(boolean self, Collection<Uri> uris, int flags, int userId) { onChange(self, uris, flags, UserHandle.of(userId)); }
    public final void dispatchChange(boolean self) { dispatchChange(self, null); }
    public final void dispatchChange(boolean self, Uri u) { dispatchChange(self, u, 0); }
    public void dispatchChange(boolean self, Uri u, int flags) { dispatchChange(self, Collections.singletonList(u), flags); }
    public void dispatchChange(boolean self, Collection<Uri> uris, int flags) { dispatchChange(self, uris, flags, 0); }
    public void dispatchChange(boolean self, Collection<Uri> uris, int flags, int userId) {
        if (mHandler == null) onChange(self, uris, flags, userId);
        else {
            ArrayList<Uri> pending = new ArrayList<>(uris);
            if (!mHandler.post(() -> onChange(self, pending, flags, userId)))
                android.util.Log.w("ContentObserver", "Observer's handler rejected a content notification");
        }
    }
}
