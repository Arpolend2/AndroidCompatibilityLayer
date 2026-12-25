package android.content;

import android.content.res.AssetFileDescriptor;
import android.database.ContentObserver;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.ParcelFileDescriptor;
import android.os.UserHandle;
import java.io.FileNotFoundException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collection;
import java.util.Collections;
import java.util.HashMap;
import java.util.IdentityHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Objects;

/** Content by URI: the app's own providers (by authority), files, and the app's resources. */
public class ContentResolver {
    public static final String SCHEME_CONTENT = "content", SCHEME_FILE = "file", SCHEME_ANDROID_RESOURCE = "android.resource",
        CURSOR_ITEM_BASE_TYPE = "vnd.android.cursor.item", CURSOR_DIR_BASE_TYPE = "vnd.android.cursor.dir", ANY_CURSOR_ITEM_TYPE = "vnd.android.cursor.item/*",
        QUERY_ARG_SQL_SELECTION = "android:query-arg-sql-selection", QUERY_ARG_SQL_SELECTION_ARGS = "android:query-arg-sql-selection-args",
        QUERY_ARG_SQL_SORT_ORDER = "android:query-arg-sql-sort-order", EXTRA_SIZE = "android.content.extra.SIZE";
    public static final int NOTIFY_SYNC_TO_NETWORK = 1, NOTIFY_SKIP_NOTIFY_FOR_DESCENDANTS = 2, SYNC_OBSERVER_TYPE_SETTINGS = 1;
    private static final HashMap<String, ContentProvider> sProviders = new HashMap<>();
    private static final ArrayList<ObserverRegistration> sObservers = new ArrayList<>();
    private static final java.util.concurrent.atomic.AtomicBoolean REPORTED_OBSERVERS = new java.util.concurrent.atomic.AtomicBoolean();
    private static final java.util.concurrent.atomic.AtomicBoolean REPORTED_DESCRIPTOR = new java.util.concurrent.atomic.AtomicBoolean();
    private static final class ObserverRegistration {
        final String authority;
        final List<String> path;
        final boolean descendants;
        final ContentObserver observer;
        ObserverRegistration(Uri uri, boolean descendants, ContentObserver observer) {
            authority = uri.getAuthority();
            path = uri.getPathSegments();
            this.descendants = descendants;
            this.observer = observer;
        }
        boolean matches(String changedAuthority, List<String> changed, int flags) {
            if (!Objects.equals(authority, changedAuthority)) return false;
            for (int i = 0, n = Math.min(path.size(), changed.size()); i < n; i++)
                if (!path.get(i).equals(changed.get(i))) return false;
            if (path.size() < changed.size()) return descendants;
            return !descendants || (flags & NOTIFY_SKIP_NOTIFY_FOR_DESCENDANTS) == 0;
        }
    }
    private static ContentResolver sSelf;
    private final Context mContext;
    public ContentResolver(Context c) { mContext = c; }
    public static synchronized ContentResolver self() { if (sSelf == null) sSelf = new ContentResolver(null); return sSelf; }
    public static void register(String authorities, ContentProvider p) {
        if (authorities == null) return;
        synchronized (sProviders) { for (String a : authorities.split(";")) sProviders.put(a.trim(), p); }
    }
    private static ContentProvider provider(Uri u) { if (u == null || !SCHEME_CONTENT.equals(u.getScheme())) return null; return byAuthority(u.getAuthority()); }
    private static ContentProvider byAuthority(String a) {
        if (a != null && a.startsWith("com.google.")) {
            ContentProvider shared = megler.Services.sharedMicrogProvider(a);
            if (shared != null || megler.Services.sharedMicrogRequired()) return shared;
        }
        ContentProvider p; synchronized (sProviders) { p = sProviders.get(a); }
        /* A provider of the app's: as it is, or for Google Play services' hosted code one that names them as the caller (megler.Callers). */
        if (p != null) return megler.Callers.through(p);
        if ("settings".equals(a)) return megler.SettingsProvider.INSTANCE;
        if ("downloads".equals(a)) return megler.Downloads.INSTANCE;
        /* the phone's shared storage as Android's documents provider of it (megler.ExternalStorage: the trees of folders picked) */
        if (megler.ExternalStorage.AUTHORITY.equals(a)) return megler.ExternalStorage.provider();
        /* the photos, videos and sounds of the shared storage, MediaStore's (megler.MediaProvider) */
        if ("media".equals(a)) return megler.MediaProvider.INSTANCE;
        /* the phone's text messages and calls that came while the app ran (megler.Phone) */
        if ("sms".equals(a)) return megler.Phone.SMS;
        if ("call_log".equals(a)) return megler.Phone.CALL_LOG;
        /* the phone's contacts, as ContactsProvider2 keeps them for an app (megler.ContactsProvider) */
        if (megler.ContactsProvider.AUTHORITY.equals(a)) return megler.ContactsProvider.INSTANCE;
        return megler.GmsProviders.forAuthority(a);
    }
    public final ContentProviderClient acquireContentProviderClient(Uri u) { ContentProvider p = provider(u); return p == null ? null : new ContentProviderClient(p); }
    public final ContentProviderClient acquireContentProviderClient(String a) { ContentProvider p = byAuthority(a); return p == null ? null : new ContentProviderClient(p); }
    public final ContentProviderClient acquireUnstableContentProviderClient(Uri u) { return acquireContentProviderClient(u); }
    public final ContentProviderClient acquireUnstableContentProviderClient(String a) { return acquireContentProviderClient(a); }
    public final Cursor query(Uri u, String[] proj, String sel, String[] args, String sort) { ContentProvider p = provider(u); return p == null ? systemEmpty(u, proj) : p.query(u, proj, sel, args, sort); }
    /** The phone's own providers (media, contacts, calendar...): there is no such data here, so an empty answer, as a phone
     *  with none would give; an authority nobody has gives null, as on Android. */
    private static Cursor systemEmpty(Uri u, String[] proj) {
        String a = u == null ? null : u.getAuthority();
        if (a == null) return null;
        switch (a) {
        case "media": case "contacts": case "com.android.calendar": case "call_log": case "sms": case "mms":
        case "mms-sms": case "downloads": case "user_dictionary": case "com.android.externalstorage.documents": case "com.android.providers.media.documents":
        case "com.android.providers.downloads.documents": case "telephony": case "icc":
            return new android.database.MatrixCursor(proj != null ? proj : new String[] { "_id" });
        default: return null;
        }
    }
    public final Cursor query(Uri u, String[] proj, String sel, String[] args, String sort, android.os.CancellationSignal c) { return query(u, proj, sel, args, sort); }
    public final Cursor query(Uri u, String[] proj, Bundle args, android.os.CancellationSignal c) { ContentProvider p = provider(u); return p == null ? systemEmpty(u, proj) : p.query(u, proj, args, c); }
    public final String getType(Uri u) {
        ContentProvider p = provider(u);
        if (p != null) return p.getType(u);
        String path = u.getPath();
        return path == null ? null : java.net.URLConnection.guessContentTypeFromName(path);
    }
    public String[] getStreamTypes(Uri u, String filter) { return null; }
    public final Uri insert(Uri u, ContentValues v) { ContentProvider p = provider(u); return p == null ? null : p.insert(u, v); }
    public final Uri insert(Uri u, ContentValues v, Bundle extras) {
        ContentProvider p = megler.Services.isSharedMicrogAuthority(u) ? requireSharedProvider(u) : provider(u);
        return p == null ? null : p.insert(u, v, extras);
    }
    public final int update(Uri u, ContentValues v, String sel, String[] args) { ContentProvider p = provider(u); return p == null ? 0 : p.update(u, v, sel, args); }
    public final int delete(Uri u, String sel, String[] args) { ContentProvider p = provider(u); return p == null ? 0 : p.delete(u, sel, args); }
    public final int bulkInsert(Uri u, ContentValues[] v) {
        if (megler.Services.isSharedMicrogAuthority(u)) return requireSharedProvider(u).bulkInsert(u, v);
        if (u != null && megler.ContactsProvider.AUTHORITY.equals(u.getAuthority())) {
            ContentProvider p = provider(u);
            if (p instanceof megler.ContactsProvider) return p.bulkInsert(u, v);
        }
        int n = 0;
        for (ContentValues c : v) if (insert(u, c) != null) n++;
        return n;
    }
    private static ContentProvider requireSharedProvider(Uri uri) {
        ContentProvider provider = provider(uri);
        if (provider == null) throw new IllegalArgumentException("Unknown shared microG provider");
        return provider;
    }
    /*
     * A batch of operations, to the provider of the authority, as Android's: it was null whatever the batch, and Viber's
     * reset of its data built it of operations that were null too. An authority no provider here has -- the phone's
     * those of another app -- is answered as a provider of no rows answers: deletes and updates of nothing, an assertion
     * of none, an insert that fails (OperationApplicationException, which the caller must catch); Android names it unknown
     * with an IllegalArgumentException only where no app of the phone provides it.
     */
    public ContentProviderResult[] applyBatch(String authority, ArrayList<ContentProviderOperation> ops) throws android.os.RemoteException, OperationApplicationException {
        java.util.Objects.requireNonNull(authority, "authority");
        java.util.Objects.requireNonNull(ops, "operations");
        ContentProvider p = byAuthority(authority);
        return p != null ? p.applyBatch(authority, ops) : NO_ROWS.applyBatch(authority, ops);
    }
    private static final ContentProvider NO_ROWS = new ContentProvider() {
        @Override public boolean onCreate() { return true; }
        @Override public Cursor query(Uri u, String[] proj, String sel, String[] args, String sort) { return systemEmpty(u, proj); }
        @Override public String getType(Uri u) { return null; }
        @Override public Uri insert(Uri u, ContentValues v) { return null; }
        @Override public int delete(Uri u, String sel, String[] args) { return 0; }
        @Override public int update(Uri u, ContentValues v, String sel, String[] args) { return 0; }
    };
    public final Bundle call(Uri u, String method, String arg, Bundle extras) { ContentProvider p = provider(u); return p == null ? null : p.call(method, arg, extras); }
    public final Bundle call(String authority, String method, String arg, Bundle extras) {
        ContentProvider p;
        if (authority != null && authority.startsWith("com.google.")) {
            p = byAuthority(authority);
        } else {
            synchronized (sProviders) { p = sProviders.get(authority); }
            p = megler.Callers.through(p);
        }
        return p == null ? null : p.call(method, arg, extras);
    }
    public final java.io.InputStream openInputStream(Uri u) throws java.io.FileNotFoundException {
        if (u == null) throw new java.io.FileNotFoundException("null uri");
        String s = u.getScheme();
        if (SCHEME_FILE.equals(s) || s == null) {
            String path = u.getPath();
            if (path != null && path.startsWith("/android_asset/")) { try { return megler.ContextImpl.app().getAssets().open(path.substring(15)); } catch (java.io.IOException e) { throw new java.io.FileNotFoundException(path); } }
            return new java.io.FileInputStream(path);
        }
        if (SCHEME_ANDROID_RESOURCE.equals(s)) {
            java.util.List<String> seg = u.getPathSegments();
            android.content.res.Resources r = megler.ContextImpl.app().getResources();
            int id = seg.size() == 1 ? Integer.parseInt(seg.get(0)) : r.getIdentifier(seg.get(1), seg.get(0), u.getAuthority());
            return r.openRawResource(id);
        }
        ContentProvider p = provider(u);
        if (p != null) {
            android.content.res.AssetFileDescriptor fd = p.openAssetFile(u, "r");
            if (fd == null) throw new java.io.FileNotFoundException(u.toString());
            try { return fd.createInputStream(); } catch (java.io.IOException e) { throw new java.io.FileNotFoundException(e.toString()); }
        }
        throw new java.io.FileNotFoundException("No content provider: " + u);
    }
    public final java.io.OutputStream openOutputStream(Uri u) throws java.io.FileNotFoundException { return openOutputStream(u, "w"); }
    public final java.io.OutputStream openOutputStream(Uri u, String mode) throws java.io.FileNotFoundException {
        String s = u.getScheme();
        if (SCHEME_FILE.equals(s) || s == null) return new java.io.FileOutputStream(u.getPath(), mode.contains("a"));
        if (megler.Services.isSharedMicrogAuthority(u))
            return megler.Services.openSharedMicrogOutputStream(u, mode);
        ContentProvider p = provider(u);
        if (p != null) {
            // (Closing the stream closes the descriptor, as Android's AssetFileDescriptor.createOutputStream does: a provider
            // hears that what was written is done -- the media provider reads the file's size and headers then.)
            android.os.ParcelFileDescriptor pfd = p.openFile(u, mode);
            if (pfd != null) return new android.os.ParcelFileDescriptor.AutoCloseOutputStream(pfd);
        }
        throw new java.io.FileNotFoundException("No content provider: " + u);
    }
    public final android.os.ParcelFileDescriptor openFileDescriptor(Uri u, String mode) throws java.io.FileNotFoundException {
        if (SCHEME_FILE.equals(u.getScheme())) return android.os.ParcelFileDescriptor.open(new java.io.File(u.getPath()), android.os.ParcelFileDescriptor.parseMode(mode));
        ContentProvider p = provider(u);
        if (p != null) return p.openFile(u, mode);
        throw new java.io.FileNotFoundException("No content provider: " + u);
    }
    public final ParcelFileDescriptor openFileDescriptor(Uri u, String mode, CancellationSignal cancellation) throws FileNotFoundException {
        if (cancellation != null) cancellation.throwIfCanceled();
        return reportDescriptor(openFileDescriptor(u, mode));
    }
    public final android.content.res.AssetFileDescriptor openAssetFileDescriptor(Uri u, String mode) throws java.io.FileNotFoundException {
        ContentProvider p = provider(u);
        if (p != null) return p.openAssetFile(u, mode);
        android.os.ParcelFileDescriptor pfd = openFileDescriptor(u, mode);
        return new android.content.res.AssetFileDescriptor(pfd, 0, -1);
    }
    public final android.content.res.AssetFileDescriptor openTypedAssetFileDescriptor(Uri u, String mime, Bundle o) throws java.io.FileNotFoundException {
        ContentProvider p = provider(u);
        if (p != null) return p.openTypedAssetFile(u, mime, o);
        return openAssetFileDescriptor(u, "r");
    }
    public ParcelFileDescriptor openFile(Uri uri, String mode, CancellationSignal cancellation) throws FileNotFoundException {
        return openFileDescriptor(uri, mode, cancellation);
    }
    public AssetFileDescriptor openAssetFile(Uri uri, String mode, CancellationSignal cancellation) throws FileNotFoundException {
        return openAssetFileDescriptor(uri, mode, cancellation);
    }
    public AssetFileDescriptor openAssetFileDescriptor(Uri uri, String mode, CancellationSignal cancellation) throws FileNotFoundException {
        if (cancellation != null) cancellation.throwIfCanceled();
        return reportDescriptor(openAssetFileDescriptor(uri, mode));
    }
    public AssetFileDescriptor openTypedAssetFile(Uri uri, String mime, Bundle options, CancellationSignal cancellation) throws FileNotFoundException {
        return openTypedAssetFileDescriptor(uri, mime, options, cancellation);
    }
    public AssetFileDescriptor openTypedAssetFileDescriptor(Uri uri, String mime, Bundle options, CancellationSignal cancellation) throws FileNotFoundException {
        if (cancellation != null) cancellation.throwIfCanceled();
        return reportDescriptor(openTypedAssetFileDescriptor(uri, mime, options));
    }
    private static <T> T reportDescriptor(T descriptor) {
        if (descriptor != null && REPORTED_DESCRIPTOR.compareAndSet(false, true))
            android.util.Log.i("Megler", "ACL content: opened a cancellation-aware descriptor");
        return descriptor;
    }
    public final void registerContentObserver(Uri u, boolean descendants, ContentObserver o) {
        Objects.requireNonNull(u, "Observer URI");
        Objects.requireNonNull(o, "ContentObserver");
        if (megler.Services.registerSharedMicrogObserver(u, descendants, o)) return;
        meglerRegisterLocalObserver(u, descendants, o);
    }
    public final void meglerRegisterLocalObserver(Uri u, boolean descendants, ContentObserver o) {
        ObserverRegistration registration = new ObserverRegistration(u, descendants, Objects.requireNonNull(o, "ContentObserver"));
        synchronized (sObservers) { sObservers.add(registration); }
        android.provider.Settings.meglerObserving(u, descendants);
    }
    public final void unregisterContentObserver(ContentObserver o) {
        megler.Services.unregisterSharedMicrogObserver(o);
        meglerUnregisterLocalObserver(o);
    }
    public final void meglerUnregisterLocalObserver(ContentObserver o) {
        synchronized (sObservers) { for (int i = sObservers.size() - 1; i >= 0; i--) if (sObservers.get(i).observer == o) sObservers.remove(i); }
    }
    public void notifyChange(Uri u, ContentObserver observer) { notifyChange(u, observer, true); }
    public void notifyChange(Uri u, ContentObserver observer, boolean sync) {
        Objects.requireNonNull(u, "Changed URI");
        if (megler.Services.isSharedMicrogAuthority(u)) {
            megler.Services.notifySharedMicrogChange(u, observer);
            return;
        }
        notifyLocalChanges(Collections.singletonList(u), observer, Collections.emptyList(), sync ? NOTIFY_SYNC_TO_NETWORK : 0);
    }
    public void meglerNotifyLocalChange(Uri u, ContentObserver observer) {
        meglerNotifyLocalChangeExcluding(u, observer == null ? Collections.emptyList() : Collections.singletonList(observer));
    }
    public void meglerNotifyLocalChangeExcluding(Uri u, List<ContentObserver> excluded) {
        notifyLocalChanges(Collections.singletonList(u), null, excluded, 0);
    }
    private static void notifyLocalChanges(Collection<Uri> uris, ContentObserver origin, List<ContentObserver> excluded, int flags) {
        ArrayList<ObserverRegistration> registrations;
        synchronized (sObservers) { registrations = new ArrayList<>(sObservers); }
        boolean wantsSelf = origin != null && origin.deliverSelfNotifications();
        IdentityHashMap<ContentObserver, LinkedHashSet<Uri>> deliveries = new IdentityHashMap<>();
        ArrayList<ContentObserver> ordered = new ArrayList<>();
        for (Uri uri : uris) {
            String authority = uri.getAuthority();
            List<String> path = uri.getPathSegments();
            for (ObserverRegistration registration : registrations) {
                ContentObserver recipient = registration.observer;
                if ((!wantsSelf && recipient == origin) || excluded.contains(recipient) ||
                        !registration.matches(authority, path, flags)) continue;
                LinkedHashSet<Uri> selected = deliveries.get(recipient);
                if (selected == null) {
                    selected = new LinkedHashSet<>();
                    deliveries.put(recipient, selected);
                    ordered.add(recipient);
                }
                selected.add(uri);
            }
        }
        if (!ordered.isEmpty() && uris.size() > 1 && REPORTED_OBSERVERS.compareAndSet(false, true))
            android.util.Log.i("Megler", "ACL content: dispatched a batch of local observer changes");
        for (ContentObserver recipient : ordered)
            recipient.dispatchChange(recipient == origin, new ArrayList<>(deliveries.get(recipient)), flags);
    }
    public void notifyChange(Uri u, ContentObserver observer, int flags) {
        Objects.requireNonNull(u, "Changed URI");
        if (megler.Services.isSharedMicrogAuthority(u)) {
            if (flags != 0) throw new UnsupportedOperationException("Shared microG notification flags are unsupported.");
            megler.Services.notifySharedMicrogChange(u, observer);
        } else notifyLocalChanges(Collections.singletonList(u), observer, Collections.emptyList(), flags);
    }
    public void notifyChange(Uri u, ContentObserver observer, int flags, int user) {
        requireOwner(user);
        notifyOwnerChanges(Collections.singletonList(u), observer, flags);
    }
    public void notifyChange(Uri u, ContentObserver observer, boolean sync, int user) {
        notifyChange(u, observer, sync ? NOTIFY_SYNC_TO_NETWORK : 0, user);
    }
    public void notifyChange(Iterable<Uri> uris, ContentObserver observer, int flags) {
        notifyOwnerChanges(uris, observer, flags);
    }
    public void notifyChange(Collection<Uri> uris, ContentObserver observer, int flags) {
        notifyOwnerChanges(uris, observer, flags);
    }
    public void notifyChange(Uri[] uris, ContentObserver observer, int flags, int user) {
        requireOwner(user);
        notifyOwnerChanges(Arrays.asList(uris), observer, flags);
    }
    private static void notifyOwnerChanges(Iterable<Uri> uris, ContentObserver observer, int flags) {
        ArrayList<Uri> local = new ArrayList<>();
        for (Uri change : uris) {
            Objects.requireNonNull(change, "Changed URI");
            if (megler.Services.isSharedMicrogAuthority(change))
                throw new UnsupportedOperationException("Shared microG batch and user-scoped notifications are unsupported.");
            local.add(change);
        }
        notifyLocalChanges(local, observer, Collections.emptyList(), flags);
    }
    private static void requireOwner(int user) {
        if (user != 0 && user != UserHandle.USER_CURRENT && user != UserHandle.USER_CURRENT_OR_SELF)
            throw new IllegalArgumentException("Only the guest owner supports content notifications: " + user);
    }
    public void takePersistableUriPermission(Uri u, int flags) { megler.UriGrants.take(u, flags); }
    public void releasePersistableUriPermission(Uri u, int flags) { megler.UriGrants.release(u, flags); }
    public java.util.List<android.content.UriPermission> getPersistedUriPermissions() { return megler.UriGrants.list(); }
    // Syncs: the app's own sync adapters, run by megler.Syncs (the stubs said sync was off and could not be turned on: Gmail).
    public static void requestSync(android.accounts.Account a, String authority, Bundle extras) { megler.Syncs.request(a, authority, extras); }
    public static void requestSyncAsUser(android.accounts.Account a, String authority, int user, Bundle extras) { megler.Syncs.request(a, authority, extras); }
    public static void requestSync(android.content.SyncRequest r) {}
    public static void setSyncAutomatically(android.accounts.Account a, String authority, boolean sync) { megler.Syncs.setAutomatic(a, authority, sync); }
    public static void setSyncAutomaticallyAsUser(android.accounts.Account a, String authority, boolean sync, int user) { megler.Syncs.setAutomatic(a, authority, sync); }
    public static boolean getSyncAutomatically(android.accounts.Account a, String authority) { return megler.Syncs.automatic(a, authority); }
    public static boolean getSyncAutomaticallyAsUser(android.accounts.Account a, String authority, int user) { return megler.Syncs.automatic(a, authority); }
    public static boolean getMasterSyncAutomatically() { return megler.Syncs.master(); }
    public static boolean getMasterSyncAutomaticallyAsUser(int user) { return megler.Syncs.master(); }
    public static void setMasterSyncAutomatically(boolean sync) { megler.Syncs.setMaster(sync); }
    public static void setMasterSyncAutomaticallyAsUser(boolean sync, int user) { megler.Syncs.setMaster(sync); }
    public static int getIsSyncable(android.accounts.Account a, String authority) { return megler.Syncs.syncable(a, authority); }
    public static int getIsSyncableAsUser(android.accounts.Account a, String authority, int user) { return megler.Syncs.syncable(a, authority); }
    public static void setIsSyncable(android.accounts.Account a, String authority, int syncable) { megler.Syncs.setSyncable(a, authority, syncable); }
    public static void setIsSyncableAsUser(android.accounts.Account a, String authority, int syncable, int user) { megler.Syncs.setSyncable(a, authority, syncable); }
    public static boolean isSyncActive(android.accounts.Account a, String authority) { return megler.Syncs.active(a, authority); }
    public static boolean isSyncPending(android.accounts.Account a, String authority) { return megler.Syncs.pending(a, authority); }
    public static boolean isSyncPendingAsUser(android.accounts.Account a, String authority, int user) { return megler.Syncs.pending(a, authority); }
    public static void cancelSync(android.accounts.Account a, String authority) { megler.Syncs.cancel(a, authority); }
    public static void cancelSyncAsUser(android.accounts.Account a, String authority, int user) { megler.Syncs.cancel(a, authority); }
    public static void addPeriodicSync(android.accounts.Account a, String authority, Bundle extras, long seconds) { megler.Syncs.addPeriodic(a, authority, extras, seconds); }
    public static void removePeriodicSync(android.accounts.Account a, String authority, Bundle extras) { megler.Syncs.removePeriodic(a, authority); }
    public static Object addStatusChangeListener(int mask, android.content.SyncStatusObserver callback) { return megler.Syncs.addListener(mask, callback); }
    public static void removeStatusChangeListener(Object handle) { megler.Syncs.removeListener(handle); }
    public static android.content.SyncAdapterType[] getSyncAdapterTypes() { return megler.Syncs.types(); }
    public static android.content.SyncAdapterType[] getSyncAdapterTypesAsUser(int user) { return megler.Syncs.types(); }
    public void startSync(Uri u, Bundle extras) { requestSync(null, u != null ? u.getAuthority() : null, extras); }
    public final Uri canonicalize(Uri u) { return u; }
    public final Uri uncanonicalize(Uri u) { return u; }
    /*
     * As Android's: the provider asked for a picture of about that size (openTypedAssetFile with EXTRA_SIZE, a Point: the media
     * provider's thumbnail; any other provider's whole file), decoded subsampled to about that size (the larger of the two
     * ratios, as Android's), and an IOException where there is none. The whole file decoded at its full size was what it was: a gallery of thumbnails of
     * 13-megapixel photos, each 52 MB.
     */
    public android.graphics.Bitmap loadThumbnail(Uri u, android.util.Size s, android.os.CancellationSignal c) throws java.io.IOException {
        java.util.Objects.requireNonNull(u);
        java.util.Objects.requireNonNull(s);
        Bundle opts = new Bundle();
        opts.putParcelable(EXTRA_SIZE, new android.graphics.Point(s.getWidth(), s.getHeight()));
        android.content.res.AssetFileDescriptor afd = openTypedAssetFileDescriptor(u, "image/*", opts);
        if (afd == null) throw new java.io.FileNotFoundException("No thumbnail of " + u);
        byte[] data;
        try (java.io.InputStream in = afd.createInputStream()) {
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
            byte[] b = new byte[16384];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
            data = out.toByteArray();
        }
        if (c != null) c.throwIfCanceled();
        android.graphics.BitmapFactory.Options o = new android.graphics.BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        android.graphics.BitmapFactory.decodeByteArray(data, 0, data.length, o);
        int sample = s.getWidth() > 0 && s.getHeight() > 0 ? Math.max(o.outWidth / s.getWidth(), o.outHeight / s.getHeight()) : 1;
        o.inJustDecodeBounds = false;
        o.inSampleSize = sample > 1 ? sample : 1;
        android.graphics.Bitmap bitmap = android.graphics.BitmapFactory.decodeByteArray(data, 0, data.length, o);
        if (bitmap == null) throw new java.io.IOException("Failed to decode the thumbnail of " + u);
        return bitmap;
    }
    /* Its context's attribution source and tag, as Android's resolver has them from the context that made it. */
    public android.content.AttributionSource getAttributionSource() { return (mContext != null ? mContext : megler.ContextImpl.app()).getAttributionSource(); }
    public java.lang.String getAttributionTag() { return mContext != null ? mContext.getAttributionTag() : null; }
    // ---- generated by tools/compat/fillmembers.py: the platform's members this class does not write (signatures only)
    public static android.content.Intent ACTION_SYNC_CONN_STATUS_CHANGED;
    public static final int CONTENT_PROVIDER_PUBLISH_TIMEOUT_MILLIS = 0;
    public static final int CONTENT_PROVIDER_READY_TIMEOUT_MILLIS = 0;
    public static final java.lang.String CONTENT_SERVICE_NAME = "content";
    public static final boolean DEPRECATE_DATA_COLUMNS = true;
    public static final java.lang.String DEPRECATE_DATA_PREFIX = "/mnt/content/";
    public static final java.lang.String EXTRA_HONORED_ARGS = "android.content.extra.HONORED_ARGS";
    public static final java.lang.String EXTRA_REFRESH_SUPPORTED = "android.content.extra.REFRESH_SUPPORTED";
    public static final java.lang.String EXTRA_TOTAL_COUNT = "android.content.extra.TOTAL_COUNT";
    public static final java.lang.String MIME_TYPE_DEFAULT = "application/octet-stream";
    public static final int NOTIFY_DELETE = 16;
    public static final int NOTIFY_INSERT = 4;
    public static final int NOTIFY_NO_DELAY = 32768;
    public static final int NOTIFY_UPDATE = 8;
    public static final java.lang.String QUERY_ARG_GROUP_COLUMNS = "android:query-arg-group-columns";
    public static final java.lang.String QUERY_ARG_LIMIT = "android:query-arg-limit";
    public static final java.lang.String QUERY_ARG_OFFSET = "android:query-arg-offset";
    public static final java.lang.String QUERY_ARG_SORT_COLLATION = "android:query-arg-sort-collation";
    public static final java.lang.String QUERY_ARG_SORT_COLUMNS = "android:query-arg-sort-columns";
    public static final java.lang.String QUERY_ARG_SORT_DIRECTION = "android:query-arg-sort-direction";
    public static final java.lang.String QUERY_ARG_SORT_LOCALE = "android:query-arg-sort-locale";
    public static final java.lang.String QUERY_ARG_SQL_GROUP_BY = "android:query-arg-sql-group-by";
    public static final java.lang.String QUERY_ARG_SQL_HAVING = "android:query-arg-sql-having";
    public static final java.lang.String QUERY_ARG_SQL_LIMIT = "android:query-arg-sql-limit";
    public static final int QUERY_SORT_DIRECTION_ASCENDING = 0;
    public static final int QUERY_SORT_DIRECTION_DESCENDING = 1;
    public static final java.lang.String REMOTE_CALLBACK_ERROR = "error";
    public static final java.lang.String REMOTE_CALLBACK_RESULT = "result";
    public static final int SYNC_ERROR_AUTHENTICATION = 2;
    public static final int SYNC_ERROR_CONFLICT = 5;
    public static final int SYNC_ERROR_INTERNAL = 8;
    public static final int SYNC_ERROR_IO = 3;
    public static final int SYNC_ERROR_PARSE = 4;
    public static final int SYNC_ERROR_SYNC_ALREADY_IN_PROGRESS = 1;
    public static final int SYNC_ERROR_TOO_MANY_DELETIONS = 6;
    public static final int SYNC_ERROR_TOO_MANY_RETRIES = 7;
    public static final int SYNC_EXEMPTION_NONE = 0;
    public static final int SYNC_EXEMPTION_PROMOTE_BUCKET = 1;
    public static final int SYNC_EXEMPTION_PROMOTE_BUCKET_WITH_TEMP = 2;
    public static final java.lang.String SYNC_EXTRAS_ACCOUNT = "account";
    public static final java.lang.String SYNC_EXTRAS_DISALLOW_METERED = "allow_metered";
    public static final java.lang.String SYNC_EXTRAS_DISCARD_LOCAL_DELETIONS = "discard_deletions";
    public static final java.lang.String SYNC_EXTRAS_DO_NOT_RETRY = "do_not_retry";
    public static final java.lang.String SYNC_EXTRAS_EXPECTED_DOWNLOAD = "expected_download";
    public static final java.lang.String SYNC_EXTRAS_EXPECTED_UPLOAD = "expected_upload";
    public static final java.lang.String SYNC_EXTRAS_EXPEDITED = "expedited";
    public static final java.lang.String SYNC_EXTRAS_FORCE = "force";
    public static final java.lang.String SYNC_EXTRAS_IGNORE_BACKOFF = "ignore_backoff";
    public static final java.lang.String SYNC_EXTRAS_IGNORE_SETTINGS = "ignore_settings";
    public static final java.lang.String SYNC_EXTRAS_INITIALIZE = "initialize";
    public static final java.lang.String SYNC_EXTRAS_MANUAL = "force";
    public static final java.lang.String SYNC_EXTRAS_OVERRIDE_TOO_MANY_DELETIONS = "deletions_override";
    public static final java.lang.String SYNC_EXTRAS_PRIORITY = "sync_priority";
    public static final java.lang.String SYNC_EXTRAS_REQUIRE_CHARGING = "require_charging";
    public static final java.lang.String SYNC_EXTRAS_SCHEDULE_AS_EXPEDITED_JOB = "schedule_as_expedited_job";
    public static final java.lang.String SYNC_EXTRAS_UPLOAD = "upload";
    public static final int SYNC_OBSERVER_TYPE_ACTIVE = 4;
    public static final int SYNC_OBSERVER_TYPE_ALL = 2147483647;
    public static final int SYNC_OBSERVER_TYPE_PENDING = 2;
    public static final int SYNC_OBSERVER_TYPE_STATUS = 8;
    public static final java.lang.String SYNC_VIRTUAL_EXTRAS_EXEMPTION_FLAG = "v_exemption";
    public static void cancelSync(android.content.SyncRequest p0) {}
    public static android.os.Bundle createSqlQueryBundle(java.lang.String p0, java.lang.String[] p1) { return null; }
    public static android.os.Bundle createSqlQueryBundle(java.lang.String p0, java.lang.String[] p1, java.lang.String p2) { return null; }
    public static java.lang.String createSqlSortClause(android.os.Bundle p0) { return null; }
    public static android.net.Uri decodeFromFile(java.io.File p0) { return null; }
    public static java.io.File encodeToFile(android.net.Uri p0) { return null; }
    public static android.content.SyncInfo getCurrentSync() { return null; }
    public static java.util.List getCurrentSyncs() { return new java.util.ArrayList(); }
    public static java.util.List getCurrentSyncsAsUser(int p0) { return new java.util.ArrayList(); }
    public static java.util.List getPeriodicSyncs(android.accounts.Account p0, java.lang.String p1) { return new java.util.ArrayList(); }
    public static java.lang.String getSyncAdapterPackageAsUser(java.lang.String p0, java.lang.String p1, int p2) { return null; }
    public static java.lang.String[] getSyncAdapterPackagesForAuthorityAsUser(java.lang.String p0, int p1) { return null; }
    public static boolean hasInvalidScheduleAsEjExtras(android.os.Bundle p0) { return false; }
    public static android.os.Bundle includeSqlSelectionArgs(android.os.Bundle p0, java.lang.String p1, java.lang.String[] p2) { return null; }
    public static boolean invalidPeriodicExtras(android.os.Bundle p0) { return false; }
    public static void onDbCorruption(java.lang.String p0, java.lang.String p1, java.lang.Throwable p2) {}
    public static int syncErrorStringToInt(java.lang.String p0) { return 0; }
    public static java.lang.String syncErrorToString(int p0) { return null; }
    public static android.net.Uri translateDeprecatedDataPath(java.lang.String p0) { return null; }
    public static java.lang.String translateDeprecatedDataPath(android.net.Uri p0) { return null; }
    public static void validateSyncExtrasBundle(android.os.Bundle p0) {}
    public static android.content.ContentResolver wrap(android.content.ContentProvider p0) { return null; }
    public static android.content.ContentResolver wrap(android.content.ContentProviderClient p0) { return null; }
    public void cancelSync(android.net.Uri p0) {}
    public android.net.Uri canonicalizeOrElse(android.net.Uri p0) { return null; }
    public int checkUriPermission(android.net.Uri p0, int p1, int p2) { return 0; }
    public int delete(Uri u, Bundle extras) {
        ContentProvider p = megler.Services.isSharedMicrogAuthority(u) ? requireSharedProvider(u) : provider(u);
        return p == null ? 0 : p.delete(u, extras);
    }
    public android.os.Bundle getCache(android.net.Uri p0) { return null; }
    public java.util.List getOutgoingPersistedUriPermissions() { return new java.util.ArrayList(); }
    public java.util.List getOutgoingUriPermissions() { return new java.util.ArrayList(); }
    public java.lang.String getPackageName() { return null; }
    public android.content.ContentResolver.OpenResourceIdResult getResourceId(android.net.Uri p0) { return null; }
    public int getTargetSdkVersion() { return 0; }
    public android.graphics.drawable.Drawable getTypeDrawable(java.lang.String p0) { return null; }
    public android.content.ContentResolver.MimeTypeInfo getTypeInfo(java.lang.String p0) { return null; }
    public int getUserId() { return 0; }
    public void putCache(android.net.Uri p0, android.os.Bundle p1) {}
    public boolean refresh(android.net.Uri p0, android.os.Bundle p1, android.os.CancellationSignal p2) { return false; }
    public void registerContentObserver(Uri uri, boolean descendants, ContentObserver observer, int user) {
        requireOwner(user);
        Objects.requireNonNull(uri, "Observer URI");
        if (megler.Services.isSharedMicrogAuthority(uri))
            throw new UnsupportedOperationException("Shared microG user-scoped observers are unsupported.");
        meglerRegisterLocalObserver(uri, descendants, observer);
    }
    public void registerContentObserverAsUser(Uri uri, boolean descendants, ContentObserver observer, UserHandle user) {
        registerContentObserver(uri, descendants, observer, user.getIdentifier());
    }
    public int resolveUserId(android.net.Uri p0) { return 0; }
    public void takePersistableUriPermission(java.lang.String p0, android.net.Uri p1, int p2) {}
    public int update(Uri u, ContentValues values, Bundle extras) {
        ContentProvider p = megler.Services.isSharedMicrogAuthority(u) ? requireSharedProvider(u) : provider(u);
        return p == null ? 0 : p.update(u, values, extras);
    }
    // ---- end of generated members
    // ---- generated by tools/compat/genstubs.py: the platform's nested classes this class does not write
    public static final class MimeTypeInfo {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public MimeTypeInfo(android.graphics.drawable.Icon p0, java.lang.CharSequence p1, java.lang.CharSequence p2) {}
        public java.lang.CharSequence getContentDescription() { return (java.lang.CharSequence) meglerProps.get("ContentDescription"); }
        public android.graphics.drawable.Icon getIcon() { return (android.graphics.drawable.Icon) meglerProps.get("Icon"); }
        public java.lang.CharSequence getLabel() { return (java.lang.CharSequence) meglerProps.get("Label"); }
        MimeTypeInfo() { this((android.graphics.drawable.Icon) null, (java.lang.CharSequence) null, (java.lang.CharSequence) null); }
    }
    public static class OpenResourceIdResult {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public int id;
        public android.content.res.Resources r;
        public OpenResourceIdResult(android.content.ContentResolver p0) {}
        OpenResourceIdResult() { this((android.content.ContentResolver) null); }
    }
    // ---- end of generated nested classes
}
