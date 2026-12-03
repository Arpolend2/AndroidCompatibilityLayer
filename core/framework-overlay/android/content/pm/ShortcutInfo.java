// Overlay of the generated signatures: retain publisher data for in-process shortcuts.
package android.content.pm;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public final class ShortcutInfo implements android.os.Parcelable {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    public static final int CLONE_REMOVE_FOR_APP_PREDICTION = 9;
    public static final int CLONE_REMOVE_FOR_CREATOR = 9;
    public static final int CLONE_REMOVE_FOR_LAUNCHER = 27;
    public static final int CLONE_REMOVE_FOR_LAUNCHER_APPROVAL = 26;
    public static final int CLONE_REMOVE_NON_KEY_INFO = 4;
    public static final int CLONE_REMOVE_PERSON = 16;
    public static final int CLONE_REMOVE_RES_NAMES = 8;
    public static android.os.Parcelable.Creator CREATOR;
    public static final int DISABLED_REASON_APP_CHANGED = 2;
    public static final int DISABLED_REASON_BACKUP_NOT_SUPPORTED = 101;
    public static final int DISABLED_REASON_BY_APP = 1;
    public static final int DISABLED_REASON_NOT_DISABLED = 0;
    public static final int DISABLED_REASON_OTHER_RESTORE_ISSUE = 103;
    public static final int DISABLED_REASON_SIGNATURE_MISMATCH = 102;
    public static final int DISABLED_REASON_UNKNOWN = 3;
    public static final int DISABLED_REASON_VERSION_LOWER = 100;
    public static final int FLAG_ADAPTIVE_BITMAP = 512;
    public static final int FLAG_CACHED_ALL = 1610629120;
    public static final int FLAG_CACHED_BUBBLES = 1073741824;
    public static final int FLAG_CACHED_NOTIFICATIONS = 16384;
    public static final int FLAG_CACHED_PEOPLE_TILE = 536870912;
    public static final int FLAG_DISABLED = 64;
    public static final int FLAG_DYNAMIC = 1;
    public static final int FLAG_HAS_ICON_FILE = 8;
    public static final int FLAG_HAS_ICON_RES = 4;
    public static final int FLAG_HAS_ICON_URI = 32768;
    public static final int FLAG_ICON_FILE_PENDING_SAVE = 2048;
    public static final int FLAG_IMMUTABLE = 256;
    public static final int FLAG_KEY_FIELDS_ONLY = 16;
    public static final int FLAG_LONG_LIVED = 8192;
    public static final int FLAG_MANIFEST = 32;
    public static final int FLAG_PINNED = 2;
    public static final int FLAG_RETURNED_BY_SERVICE = 1024;
    public static final int FLAG_SHADOW = 4096;
    public static final int FLAG_STRINGS_RESOLVED = 128;
    public static final int MAX_ID_LENGTH = 1000;
    public static final int RANK_CHANGED_BIT = -2147483648;
    public static final int RANK_NOT_SET = 2147483647;
    public static final java.lang.String SHORTCUT_CATEGORY_CONVERSATION = "android.shortcut.conversation";
    public static final int SURFACE_LAUNCHER = 1;
    public static final int VERSION_CODE_UNKNOWN = -1;
    public ShortcutInfo(int p0, java.lang.String p1, java.lang.String p2, android.content.ComponentName p3, android.graphics.drawable.Icon p4, java.lang.CharSequence p5, int p6, java.lang.String p7, java.lang.CharSequence p8, int p9, java.lang.String p10, java.lang.CharSequence p11, int p12, java.lang.String p13, java.util.Set p14, android.content.Intent[] p15, int p16, android.os.PersistableBundle p17, long p18, int p19, int p20, java.lang.String p21, java.lang.String p22, java.lang.String p23, int p24, android.app.Person[] p25, android.content.LocusId p26, java.lang.String p27, java.util.Map p28) {}
    public static android.content.pm.ShortcutInfo createFromGenericDocument(int p0, android.app.appsearch.GenericDocument p1) { return new ShortcutInfo(); }
    public static android.content.pm.ShortcutInfo createFromGenericDocument(android.content.Context p0, android.app.appsearch.GenericDocument p1) { return new ShortcutInfo(); }
    public static java.lang.String getDisabledReasonDebugString(int p0) { return null; }
    public static java.lang.String getDisabledReasonForRestoreIssue(android.content.Context p0, int p1) { return null; }
    public static java.lang.IllegalArgumentException getInvalidIconException() { return null; }
    public static java.lang.String getResourceEntryName(java.lang.String p0) { return null; }
    public static java.lang.String getResourcePackageName(java.lang.String p0) { return null; }
    public static java.lang.String getResourceTypeAndEntryName(java.lang.String p0) { return null; }
    public static java.lang.String getResourceTypeName(java.lang.String p0) { return null; }
    public static boolean isDisabledForRestoreIssue(int p0) { return false; }
    public static int lookUpResourceId(android.content.res.Resources p0, java.lang.String p1, java.lang.String p2, java.lang.String p3) { return 0; }
    public static java.lang.String lookUpResourceName(android.content.res.Resources p0, int p1, boolean p2, java.lang.String p3) { return null; }
    public static android.content.Intent setIntentExtras(android.content.Intent p0, android.os.PersistableBundle p1) { return null; }
    public static android.graphics.drawable.Icon validateIcon(android.graphics.drawable.Icon p0) { return null; }
    public void addFlags(int p0) {}
    public void clearFlags(int p0) {}
    public void clearIcon() {}
    public void clearIconPendingSave() {}
    public void clearImplicitRankAndRankChangedFlag() {}
    public android.content.pm.ShortcutInfo clone(int p0) { ShortcutInfo x = new ShortcutInfo(); x.meglerProps.putAll(meglerProps); IntentCopy.copyInto(x.meglerProps); return x; }
    public void copyNonNullFieldsFrom(android.content.pm.ShortcutInfo p0) { meglerProps.putAll(p0.meglerProps); IntentCopy.copyInto(meglerProps); }
    public int describeContents() { return 0; }
    public void enforceMandatoryFields(boolean p0) {}
    public void ensureUpdatableWith(android.content.pm.ShortcutInfo p0, boolean p1) {}
    public android.content.ComponentName getActivity() { return (android.content.ComponentName) meglerProps.get("Activity"); }
    public java.lang.String getBitmapPath() { return (java.lang.String) meglerProps.get("BitmapPath"); }
    public java.util.List getCapabilities() { return (meglerProps.get("Capabilities") != null ? (java.util.List) meglerProps.get("Capabilities") : new java.util.ArrayList()); }
    public java.util.Map getCapabilityBindingsInternal() { return (meglerProps.get("CapabilityBindingsInternal") != null ? (java.util.Map) meglerProps.get("CapabilityBindingsInternal") : new java.util.HashMap()); }
    public java.util.List getCapabilityParams(android.content.pm.Capability p0) { return new java.util.ArrayList(); }
    public java.util.Set getCategories() { return (meglerProps.get("Categories") != null ? (java.util.Set) meglerProps.get("Categories") : new java.util.HashSet()); }
    public java.lang.CharSequence getDisabledMessage() { return (java.lang.CharSequence) meglerProps.get("DisabledMessage"); }
    public java.lang.String getDisabledMessageResName() { return (java.lang.String) meglerProps.get("DisabledMessageResName"); }
    public int getDisabledMessageResourceId() { return (meglerProps.get("DisabledMessageResourceId") instanceof Integer ? (Integer) meglerProps.get("DisabledMessageResourceId") : 0); }
    public int getDisabledReason() { return (meglerProps.get("DisabledReason") instanceof Integer ? (Integer) meglerProps.get("DisabledReason") : 0); }
    public int getExcludedFromSurfaces() { return (meglerProps.get("ExcludedFromSurfaces") instanceof Integer ? (Integer) meglerProps.get("ExcludedFromSurfaces") : 0); }
    public android.os.PersistableBundle getExtras() { return (android.os.PersistableBundle) meglerProps.get("Extras"); }
    public int getFlags() { return (meglerProps.get("Flags") instanceof Integer ? (Integer) meglerProps.get("Flags") : 0); }
    public android.graphics.drawable.Icon getIcon() { return (android.graphics.drawable.Icon) meglerProps.get("Icon"); }
    public java.lang.String getIconResName() { return (java.lang.String) meglerProps.get("IconResName"); }
    public int getIconResourceId() { return (meglerProps.get("IconResourceId") instanceof Integer ? (Integer) meglerProps.get("IconResourceId") : 0); }
    public java.lang.String getIconUri() { return (java.lang.String) meglerProps.get("IconUri"); }
    public java.lang.String getId() { return (java.lang.String) meglerProps.get("Id"); }
    public int getImplicitRank() { return (meglerProps.get("ImplicitRank") instanceof Integer ? (Integer) meglerProps.get("ImplicitRank") : 0); }
    public android.content.Intent getIntent() { android.content.Intent[] a = getIntents(); return a == null || a.length == 0 ? null : a[a.length - 1]; }
    public android.os.PersistableBundle[] getIntentPersistableExtrases() { return (android.os.PersistableBundle[]) meglerProps.get("IntentPersistableExtrases"); }
    public android.content.Intent[] getIntents() { return IntentCopy.copy((android.content.Intent[]) meglerProps.get("Intents")); }
    public android.content.Intent[] getIntentsNoExtras() { return (android.content.Intent[]) meglerProps.get("IntentsNoExtras"); }
    public java.lang.CharSequence getLabel() { return (java.lang.CharSequence) meglerProps.get("Label"); }
    public long getLastChangedTimestamp() { return (meglerProps.get("LastChangedTimestamp") instanceof Long ? (Long) meglerProps.get("LastChangedTimestamp") : 0L); }
    public android.content.LocusId getLocusId() { return (android.content.LocusId) meglerProps.get("LocusId"); }
    public java.lang.CharSequence getLongLabel() { return (java.lang.CharSequence) meglerProps.get("LongLabel"); }
    public int getLongLabelResourceId() { return (meglerProps.get("LongLabelResId") instanceof Integer ? (Integer) meglerProps.get("LongLabelResId") : 0); }
    public java.lang.String getPackage() { return (java.lang.String) meglerProps.get("Package"); }
    public android.app.Person[] getPersons() { return (android.app.Person[]) meglerProps.get("Persons"); }
    public int getRank() { return (meglerProps.get("Rank") instanceof Integer ? (Integer) meglerProps.get("Rank") : 0); }
    public java.lang.CharSequence getShortLabel() { return (java.lang.CharSequence) meglerProps.get("ShortLabel"); }
    public int getShortLabelResourceId() { return (meglerProps.get("ShortLabelResId") instanceof Integer ? (Integer) meglerProps.get("ShortLabelResId") : 0); }
    public java.lang.String getStartingThemeResName() { return (java.lang.String) meglerProps.get("StartingThemeResName"); }
    public java.lang.CharSequence getText() { return (java.lang.CharSequence) meglerProps.get("Text"); }
    public int getTextResId() { return (meglerProps.get("TextResId") instanceof Integer ? (Integer) meglerProps.get("TextResId") : 0); }
    public java.lang.String getTextResName() { return (java.lang.String) meglerProps.get("TextResName"); }
    public java.lang.CharSequence getTitle() { return (java.lang.CharSequence) meglerProps.get("Title"); }
    public int getTitleResId() { return (meglerProps.get("TitleResId") instanceof Integer ? (Integer) meglerProps.get("TitleResId") : 0); }
    public java.lang.String getTitleResName() { return (java.lang.String) meglerProps.get("TitleResName"); }
    public android.os.UserHandle getUserHandle() { return (android.os.UserHandle) meglerProps.get("UserHandle"); }
    public int getUserId() { return (meglerProps.get("UserId") instanceof Integer ? (Integer) meglerProps.get("UserId") : 0); }
    public boolean hasAdaptiveBitmap() { return false; }
    public boolean hasAnyResources() { return false; }
    public boolean hasFlags(int p0) { return false; }
    public boolean hasIconFile() { return false; }
    public boolean hasIconResource() { return false; }
    public boolean hasIconUri() { return false; }
    public boolean hasKeyFieldsOnly() { return false; }
    public boolean hasRank() { return false; }
    public boolean hasStringResources() { return false; }
    public boolean hasStringResourcesResolved() { return false; }
    public boolean isAlive() { return (meglerProps.get("Alive") instanceof Boolean ? (Boolean) meglerProps.get("Alive") : false); }
    public boolean isCached() { return (meglerProps.get("Cached") instanceof Boolean ? (Boolean) meglerProps.get("Cached") : false); }
    public boolean isDeclaredInManifest() { return Boolean.TRUE.equals(meglerProps.get("DeclaredInManifest")); }
    public boolean isDynamic() { return Boolean.TRUE.equals(meglerProps.get("Dynamic")); }
    public boolean isDynamicVisible() { return (meglerProps.get("DynamicVisible") instanceof Boolean ? (Boolean) meglerProps.get("DynamicVisible") : false); }
    public boolean isEnabled() { return !Boolean.FALSE.equals(meglerProps.get("Enabled")); }
    public boolean isExcludedFromSurfaces(int p0) { return (getExcludedFromSurfaces() & p0) != 0; }
    public boolean isFloating() { return (meglerProps.get("Floating") instanceof Boolean ? (Boolean) meglerProps.get("Floating") : false); }
    public boolean isIconPendingSave() { return (meglerProps.get("IconPendingSave") instanceof Boolean ? (Boolean) meglerProps.get("IconPendingSave") : false); }
    public boolean isImmutable() { return (meglerProps.get("Immutable") instanceof Boolean ? (Boolean) meglerProps.get("Immutable") : false); }
    public boolean isLongLived() { return (meglerProps.get("LongLived") instanceof Boolean ? (Boolean) meglerProps.get("LongLived") : false); }
    public boolean isManifestShortcut() { return isDeclaredInManifest(); }
    public boolean isManifestVisible() { return (meglerProps.get("ManifestVisible") instanceof Boolean ? (Boolean) meglerProps.get("ManifestVisible") : false); }
    public boolean isNonManifestVisible() { return (meglerProps.get("NonManifestVisible") instanceof Boolean ? (Boolean) meglerProps.get("NonManifestVisible") : false); }
    public boolean isOriginallyFromManifest() { return (meglerProps.get("OriginallyFromManifest") instanceof Boolean ? (Boolean) meglerProps.get("OriginallyFromManifest") : false); }
    public boolean isPinned() { return (meglerProps.get("Pinned") instanceof Boolean ? (Boolean) meglerProps.get("Pinned") : false); }
    public boolean isPinnedVisible() { return (meglerProps.get("PinnedVisible") instanceof Boolean ? (Boolean) meglerProps.get("PinnedVisible") : false); }
    public boolean isRankChanged() { return (meglerProps.get("RankChanged") instanceof Boolean ? (Boolean) meglerProps.get("RankChanged") : false); }
    public boolean isReturnedByServer() { return (meglerProps.get("ReturnedByServer") instanceof Boolean ? (Boolean) meglerProps.get("ReturnedByServer") : false); }
    public boolean isVisibleToPublisher() { return (meglerProps.get("VisibleToPublisher") instanceof Boolean ? (Boolean) meglerProps.get("VisibleToPublisher") : false); }
    public void lookupAndFillInResourceIds(android.content.res.Resources p0) {}
    public void lookupAndFillInResourceNames(android.content.res.Resources p0) {}
    public void replaceFlags(int p0) {}
    public void resolveResourceStrings(android.content.res.Resources p0) {}
    public void setActivity(android.content.ComponentName p0) { meglerProps.put("Activity", p0); }
    public void setBitmapPath(java.lang.String p0) { meglerProps.put("BitmapPath", p0); }
    public void setCached(int p0) { meglerProps.put("Cached", Integer.valueOf(p0)); }
    public void setCategories(java.util.Set p0) { meglerProps.put("Categories", p0); }
    public void setDisabledMessage(java.lang.String p0) { meglerProps.put("DisabledMessage", p0); }
    public void setDisabledMessageResId(int p0) { meglerProps.put("DisabledMessageResId", Integer.valueOf(p0)); }
    public void setDisabledMessageResName(java.lang.String p0) { meglerProps.put("DisabledMessageResName", p0); }
    public void setDisabledReason(int p0) { meglerProps.put("DisabledReason", Integer.valueOf(p0)); }
    public void setIconPendingSave() {}
    public void setIconResName(java.lang.String p0) { meglerProps.put("IconResName", p0); }
    public void setIconResourceId(int p0) { meglerProps.put("IconResourceId", Integer.valueOf(p0)); }
    public void setIconUri(java.lang.String p0) { meglerProps.put("IconUri", p0); }
    public void setImplicitRank(int p0) { meglerProps.put("ImplicitRank", Integer.valueOf(p0)); }
    public void setIntents(android.content.Intent[] p0) { meglerProps.put("Intents", IntentCopy.copy(p0)); }
    public void setLongLived() {}
    public void setRank(int p0) { meglerProps.put("Rank", Integer.valueOf(p0)); }
    public void setRankChanged() {}
    public void setReturnedByServer() {}
    public void setTextResName(java.lang.String p0) { meglerProps.put("TextResName", p0); }
    public void setTimestamp(long p0) { meglerProps.put("Timestamp", Long.valueOf(p0)); }
    public void setTitleResName(java.lang.String p0) { meglerProps.put("TitleResName", p0); }
    public java.lang.String toDumpString(java.lang.String p0) { return null; }
    public java.lang.String toInsecureString() { return null; }
    public java.lang.String toSimpleString() { return null; }
    public void updateTimestamp() {}
    public boolean usesQuota() { return false; }
    public void writeToParcel(android.os.Parcel p0, int p1) {}
    ShortcutInfo() { this((int) 0, (java.lang.String) null, (java.lang.String) null, (android.content.ComponentName) null, (android.graphics.drawable.Icon) null, (java.lang.CharSequence) null, (int) 0, (java.lang.String) null, (java.lang.CharSequence) null, (int) 0, (java.lang.String) null, (java.lang.CharSequence) null, (int) 0, (java.lang.String) null, (java.util.Set) null, (android.content.Intent[]) null, (int) 0, (android.os.PersistableBundle) null, (long) 0L, (int) 0, (int) 0, (java.lang.String) null, (java.lang.String) null, (java.lang.String) null, (int) 0, (android.app.Person[]) null, (android.content.LocusId) null, (java.lang.String) null, (java.util.Map) null); }
    void meglerDynamic(boolean enabled) { meglerProps.put("Dynamic", Boolean.TRUE); meglerProps.put("Enabled", Boolean.valueOf(enabled)); }
    private static final class IntentCopy {
        static android.content.Intent[] copy(android.content.Intent[] source) {
            if (source == null) return null;
            android.content.Intent[] result = new android.content.Intent[source.length];
            for (int i = 0; i < source.length; i++) {
                if (source[i] == null || source[i].getSelector() != null) throw new IllegalArgumentException("Invalid shortcut intent");
                result[i] = new android.content.Intent(source[i]);
            }
            return result;
        }
        static void copyInto(java.util.Map<String, Object> props) {
            if (props.containsKey("Intents")) props.put("Intents", copy((android.content.Intent[]) props.get("Intents")));
        }
    }
    public static class Builder {
        private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
        private final android.content.Context context;
        public Builder(android.content.Context p0) { if (p0 == null) throw new NullPointerException("context"); context = p0; meglerProps.put("Package", p0.getPackageName()); }
        public Builder(android.content.Context p0, java.lang.String p1) { this(p0); setId(p1); }
        public android.content.pm.ShortcutInfo.Builder addCapabilityBinding(android.content.pm.Capability p0, android.content.pm.CapabilityParams p1) { return this; }
        public android.content.pm.ShortcutInfo build() { android.content.pm.ShortcutInfo x = new android.content.pm.ShortcutInfo(); x.meglerProps.putAll(meglerProps); IntentCopy.copyInto(x.meglerProps); return x; }
        public android.content.pm.ShortcutInfo.Builder setActivity(android.content.ComponentName p0) { meglerProps.put("Activity", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setCategories(java.util.Set p0) { meglerProps.put("Categories", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setDisabledMessage(java.lang.CharSequence p0) { meglerProps.put("DisabledMessage", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setDisabledMessageResId(int p0) { meglerProps.put("DisabledMessageResId", Integer.valueOf(p0)); return this; }
        public android.content.pm.ShortcutInfo.Builder setExcludedFromSurfaces(int p0) { meglerProps.put("ExcludedFromSurfaces", Integer.valueOf(p0)); return this; }
        public android.content.pm.ShortcutInfo.Builder setExtras(android.os.PersistableBundle p0) { meglerProps.put("Extras", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setIcon(android.graphics.drawable.Icon p0) { meglerProps.put("Icon", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setId(java.lang.String p0) { meglerProps.put("Id", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setIntent(android.content.Intent p0) { return setIntents(new android.content.Intent[] { p0 }); }
        public android.content.pm.ShortcutInfo.Builder setIntents(android.content.Intent[] p0) { meglerProps.put("Intents", IntentCopy.copy(p0)); return this; }
        public android.content.pm.ShortcutInfo.Builder setLocusId(android.content.LocusId p0) { meglerProps.put("LocusId", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setLongLabel(java.lang.CharSequence p0) { meglerProps.put("LongLabel", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setLongLabelResId(int p0) { meglerProps.put("LongLabelResId", Integer.valueOf(p0)); return setLongLabel(context.getResources().getText(p0)); }
        public android.content.pm.ShortcutInfo.Builder setLongLived(boolean p0) { meglerProps.put("LongLived", Boolean.valueOf(p0)); return this; }
        public android.content.pm.ShortcutInfo.Builder setPerson(android.app.Person p0) { meglerProps.put("Person", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setPersons(android.app.Person[] p0) { meglerProps.put("Persons", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setRank(int p0) { meglerProps.put("Rank", Integer.valueOf(p0)); return this; }
        public android.content.pm.ShortcutInfo.Builder setShortLabel(java.lang.CharSequence p0) { meglerProps.put("ShortLabel", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setShortLabelResId(int p0) { meglerProps.put("ShortLabelResId", Integer.valueOf(p0)); return setShortLabel(context.getResources().getText(p0)); }
        public android.content.pm.ShortcutInfo.Builder setStartingTheme(int p0) { meglerProps.put("StartingTheme", Integer.valueOf(p0)); return this; }
        public android.content.pm.ShortcutInfo.Builder setText(java.lang.CharSequence p0) { meglerProps.put("Text", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setTextResId(int p0) { meglerProps.put("TextResId", Integer.valueOf(p0)); return this; }
        public android.content.pm.ShortcutInfo.Builder setTitle(java.lang.CharSequence p0) { meglerProps.put("Title", p0); return this; }
        public android.content.pm.ShortcutInfo.Builder setTitleResId(int p0) { meglerProps.put("TitleResId", Integer.valueOf(p0)); return this; }
        Builder() { this((android.content.Context) null); }
    }
}
