// Overlay of the generated signatures: dynamic shortcuts belong to the running app process.
package android.content.pm;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public class ShortcutManager {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    public static final int FLAG_MATCH_CACHED = 8;
    public static final int FLAG_MATCH_DYNAMIC = 2;
    public static final int FLAG_MATCH_MANIFEST = 1;
    public static final int FLAG_MATCH_PINNED = 4;
    private final android.content.Context context;
    private final java.util.LinkedHashMap<String, ShortcutInfo> dynamic = new java.util.LinkedHashMap<>();
    public ShortcutManager(android.content.Context p0) { context = p0 != null ? p0 : megler.ContextImpl.app(); }
    public ShortcutManager(android.content.Context p0, android.content.pm.IShortcutService p1) { this(p0); }
    private java.util.LinkedHashMap<String, ShortcutInfo> checked(java.util.List list, boolean mandatory) {
        if (list == null) throw new NullPointerException("shortcuts");
        java.util.LinkedHashMap<String, ShortcutInfo> result = new java.util.LinkedHashMap<>();
        for (Object value : list) {
            if (!(value instanceof ShortcutInfo)) throw new IllegalArgumentException("Invalid shortcut");
            ShortcutInfo s = ((ShortcutInfo) value).clone(0);
            if (s.getId() == null || s.getId().isEmpty() || !context.getPackageName().equals(s.getPackage()))
                throw new IllegalArgumentException("Invalid shortcut id or package");
            if (mandatory && (s.getShortLabel() == null || s.getShortLabel().length() == 0 || s.getIntents() == null || s.getIntents().length == 0))
                throw new IllegalArgumentException("Shortcut requires a short label and intent");
            if (result.put(s.getId(), s) != null) throw new IllegalArgumentException("Duplicate shortcut id");
        }
        return result;
    }
    public synchronized boolean addDynamicShortcuts(java.util.List p0) {
        java.util.LinkedHashMap<String, ShortcutInfo> next = checked(p0, true);
        for (ShortcutInfo s : next.values()) s.meglerDynamic(true);
        dynamic.putAll(next);
        android.util.Log.i("Megler", "SHORTCUTS dynamic=" + dynamic.size());
        megler.Shortcuts.changed();
        return true;
    }
    public android.content.Intent createShortcutResultIntent(android.content.pm.ShortcutInfo p0) { return null; }
    public synchronized void disableShortcuts(java.util.List p0) { removeDynamicShortcuts(p0); }
    public void disableShortcuts(java.util.List p0, int p1) { disableShortcuts(p0); }
    public void disableShortcuts(java.util.List p0, java.lang.CharSequence p1) { disableShortcuts(p0); }
    public void disableShortcuts(java.util.List p0, java.lang.String p1) { disableShortcuts(p0); }
    public void enableShortcuts(java.util.List p0) {}
    public synchronized java.util.List getDynamicShortcuts() { java.util.ArrayList<ShortcutInfo> out = new java.util.ArrayList<>(); for (ShortcutInfo s : dynamic.values()) out.add(s.clone(0)); return out; }
    public int getIconMaxHeight() { return (meglerProps.get("IconMaxHeight") instanceof Integer ? (Integer) meglerProps.get("IconMaxHeight") : 0); }
    public int getIconMaxWidth() { return (meglerProps.get("IconMaxWidth") instanceof Integer ? (Integer) meglerProps.get("IconMaxWidth") : 0); }
    public java.util.List getManifestShortcuts() { return (meglerProps.get("ManifestShortcuts") != null ? (java.util.List) meglerProps.get("ManifestShortcuts") : new java.util.ArrayList()); }
    public int getMaxShortcutCountForActivity() { return 5; }
    public int getMaxShortcutCountPerActivity() { return 5; }
    public java.util.List getPinnedShortcuts() { return (meglerProps.get("PinnedShortcuts") != null ? (java.util.List) meglerProps.get("PinnedShortcuts") : new java.util.ArrayList()); }
    public long getRateLimitResetTime() { return (meglerProps.get("RateLimitResetTime") instanceof Long ? (Long) meglerProps.get("RateLimitResetTime") : 0L); }
    public int getRemainingCallCount() { return Integer.MAX_VALUE; }
    public java.util.List getShareTargets(android.content.IntentFilter p0) { return new java.util.ArrayList(); }
    public java.util.List getShortcuts(int p0) { return (p0 & FLAG_MATCH_DYNAMIC) != 0 ? getDynamicShortcuts() : new java.util.ArrayList(); }
    public boolean hasShareTargets(java.lang.String p0) { return false; }
    protected int injectMyUserId() { return 0; }
    public boolean isRateLimitingActive() { return (meglerProps.get("RateLimitingActive") instanceof Boolean ? (Boolean) meglerProps.get("RateLimitingActive") : false); }
    public boolean isRequestPinShortcutSupported() { return (meglerProps.get("RequestPinShortcutSupported") instanceof Boolean ? (Boolean) meglerProps.get("RequestPinShortcutSupported") : false); }
    public void onApplicationActive(java.lang.String p0, int p1) {}
    public void pushDynamicShortcut(android.content.pm.ShortcutInfo p0) { addDynamicShortcuts(java.util.Collections.singletonList(p0)); }
    public synchronized void removeAllDynamicShortcuts() { dynamic.clear(); android.util.Log.i("Megler", "SHORTCUTS dynamic=0"); megler.Shortcuts.changed(); }
    public synchronized void removeDynamicShortcuts(java.util.List p0) { if (p0 == null) throw new NullPointerException("ids"); for (Object id : p0) dynamic.remove(id); android.util.Log.i("Megler", "SHORTCUTS dynamic=" + dynamic.size()); megler.Shortcuts.changed(); }
    public void removeLongLivedShortcuts(java.util.List p0) { removeDynamicShortcuts(p0); }
    public void reportShortcutUsed(java.lang.String p0) {}
    public boolean requestPinShortcut(android.content.pm.ShortcutInfo p0, android.content.IntentSender p1) { return false; }
    public synchronized boolean setDynamicShortcuts(java.util.List p0) {
        java.util.LinkedHashMap<String, ShortcutInfo> next = checked(p0, true);
        for (ShortcutInfo s : next.values()) s.meglerDynamic(true);
        dynamic.clear(); dynamic.putAll(next);
        android.util.Log.i("Megler", "SHORTCUTS dynamic=" + dynamic.size());
        megler.Shortcuts.changed();
        return true;
    }
    public synchronized boolean updateShortcuts(java.util.List p0) {
        java.util.LinkedHashMap<String, ShortcutInfo> updates = checked(p0, false);
        for (ShortcutInfo update : updates.values()) {
            ShortcutInfo previous = dynamic.get(update.getId());
            if (previous != null) { previous.copyNonNullFieldsFrom(update); previous.meglerDynamic(true); }
        }
        android.util.Log.i("Megler", "SHORTCUTS dynamic=" + dynamic.size());
        megler.Shortcuts.changed();
        return true;
    }
    ShortcutManager() { this((android.content.Context) null); }
    public static final class ShareShortcutInfo implements android.os.Parcelable {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        public static android.os.Parcelable.Creator CREATOR;
        public ShareShortcutInfo(android.content.pm.ShortcutInfo p0, android.content.ComponentName p1) {}
        public int describeContents() { return 0; }
        public android.content.pm.ShortcutInfo getShortcutInfo() { return (android.content.pm.ShortcutInfo) meglerProps.get("ShortcutInfo"); }
        public android.content.ComponentName getTargetComponent() { return (android.content.ComponentName) meglerProps.get("TargetComponent"); }
        public void writeToParcel(android.os.Parcel p0, int p1) {}
        ShareShortcutInfo() { this((android.content.pm.ShortcutInfo) null, (android.content.ComponentName) null); }
    }
}
