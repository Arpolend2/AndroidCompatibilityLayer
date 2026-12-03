package megler;
public class Permissions {
    public static final int GRANTED = 0;
    public static boolean allowed;
    public static int check(String permission) {
        if (!"android.permission.RECORD_AUDIO".equals(permission)) throw new AssertionError(permission);
        return allowed ? GRANTED : -1;
    }
}
