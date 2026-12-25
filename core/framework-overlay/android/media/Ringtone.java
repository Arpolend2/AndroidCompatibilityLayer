// Overlay: android.media.Ringtone, the generated stub (core/framework/gen-src) with Android's static getTitle.
//
// Why. The stub's getTitle(Context, Uri, boolean, boolean) answered null for every sound. Android's own Settings (AOSP 9)
// shows each default sound's name under it in Sound (Phone ringtone, Default notification sound, Default alarm sound:
// settings' RingtonePreferenceControllerBase) by it, and the rows had no second line. Android's never answers null: "None"
// for no sound (Megler has none: RingtoneManager.getActualDefaultRingtoneUri is null), "Default (<the sound's name>)" for
// a default sound's settings address when asked to follow it, the media provider's title for a sound of its, the address's
// last part for one of another provider, else "Unknown" -- the words framework-res's, as Android's. Everything else is the
// generated stub's, unchanged.
package android.media;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public class Ringtone {
    private final java.util.HashMap<String, Object> meglerProps = new java.util.HashMap<>();
    public Ringtone(android.content.Context p0, boolean p1) {}
    private static final java.lang.String[] MEDIA_COLUMNS = { "_id", "_data", "title" };
    private static final java.lang.String MEDIA_SELECTION = "mime_type LIKE 'audio/%' OR mime_type IN ('application/ogg', 'application/x-flac')";
    public static java.lang.String getTitle(android.content.Context p0, android.net.Uri p1, boolean p2, boolean p3) {
        java.lang.String title = null;
        if (p1 == null) {
            title = frameworkString(p0, "ringtone_silent");
        } else {
            java.lang.String authority = p1.getAuthority();
            /* (A user's address, "10@media": its authority after the user, as ContentProvider.getAuthorityWithoutUserId.) */
            if (authority != null && authority.lastIndexOf('@') >= 0) authority = authority.substring(authority.lastIndexOf('@') + 1);
            if (android.provider.Settings.AUTHORITY.equals(authority)) {
                if (p2) {
                    android.net.Uri actual = RingtoneManager.getActualDefaultRingtoneUri(p0, RingtoneManager.getDefaultType(p1));
                    title = frameworkString(p0, "ringtone_default_with_actual", getTitle(p0, actual, false, p3));
                }
            } else {
                android.database.Cursor cursor = null;
                try {
                    if (android.provider.MediaStore.AUTHORITY.equals(authority)) {
                        cursor = p0.getContentResolver().query(p1, MEDIA_COLUMNS, p3 ? null : MEDIA_SELECTION, null, null);
                        if (cursor != null && cursor.getCount() == 1 && cursor.moveToFirst()) return cursor.getString(2);
                    }
                } catch (java.lang.RuntimeException e) {
                    /* (Android takes a SecurityException so: no title from the provider.) */
                } finally {
                    if (cursor != null) cursor.close();
                }
                if (cursor == null) title = p1.getLastPathSegment();
            }
        }
        if (title == null) title = frameworkString(p0, "ringtone_unknown");
        return title != null ? title : "";
    }
    /* A string of framework-res's by its name (com.android.internal.R.string's), formatted with `args`; null without one. */
    private static java.lang.String frameworkString(android.content.Context context, java.lang.String name, java.lang.Object... args) {
        int id = android.content.res.Resources.getSystem().getIdentifier(name, "string", "android");
        if (id == 0 || context == null) return null;
        try {
            return args.length == 0 ? context.getString(id) : context.getString(id, args);
        } catch (android.content.res.Resources.NotFoundException e) {
            return null;
        }
    }
    public boolean createLocalMediaPlayer() { return false; }
    protected void finalize() {}
    public android.media.AudioAttributes getAudioAttributes() { return (android.media.AudioAttributes) meglerProps.get("AudioAttributes"); }
    public int getStreamType() { return (meglerProps.get("StreamType") instanceof Integer ? (Integer) meglerProps.get("StreamType") : 0); }
    public java.lang.String getTitle(android.content.Context p0) { return null; }
    public android.net.Uri getUri() { return (android.net.Uri) meglerProps.get("Uri"); }
    public android.os.VibrationEffect getVibrationEffect() { return (android.os.VibrationEffect) meglerProps.get("VibrationEffect"); }
    public float getVolume() { return (meglerProps.get("Volume") instanceof Float ? (Float) meglerProps.get("Volume") : 0f); }
    public boolean hasHapticChannels() { return false; }
    public boolean hasLocalPlayer() { return false; }
    public boolean isHapticGeneratorEnabled() { return (meglerProps.get("HapticGeneratorEnabled") instanceof Boolean ? (Boolean) meglerProps.get("HapticGeneratorEnabled") : false); }
    public boolean isLooping() { return (meglerProps.get("Looping") instanceof Boolean ? (Boolean) meglerProps.get("Looping") : false); }
    public boolean isPlaying() { return (meglerProps.get("Playing") instanceof Boolean ? (Boolean) meglerProps.get("Playing") : false); }
    public void play() {}
    public boolean preferBuiltinDevice(boolean p0) { return false; }
    public void setAudioAttributes(android.media.AudioAttributes p0) { meglerProps.put("AudioAttributes", p0); }
    public void setAudioAttributesField(android.media.AudioAttributes p0) { meglerProps.put("AudioAttributesField", p0); }
    public boolean setHapticGeneratorEnabled(boolean p0) { return false; }
    public void setLooping(boolean p0) { meglerProps.put("Looping", Boolean.valueOf(p0)); }
    public void setStreamType(int p0) { meglerProps.put("StreamType", Integer.valueOf(p0)); }
    public void setUri(android.net.Uri p0) { meglerProps.put("Uri", p0); }
    public void setUri(android.net.Uri p0, android.media.VolumeShaper.Configuration p1) {}
    public void setVolume(float p0) { meglerProps.put("Volume", Float.valueOf(p0)); }
    public void setVolumeShaperConfig(android.media.VolumeShaper.Configuration p0) { meglerProps.put("VolumeShaperConfig", p0); }
    public void stop() {}
    Ringtone() { this((android.content.Context) null, (boolean) false); }
}
