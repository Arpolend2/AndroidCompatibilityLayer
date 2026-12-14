package megler;

public final class Permissions {
    public static final int GRANTED = 0;
    public static boolean read, write;

    public static int check(String permission) {
        return "android.permission.READ_CONTACTS".equals(permission) && read ||
                "android.permission.WRITE_CONTACTS".equals(permission) && write ? GRANTED : -1;
    }
}
