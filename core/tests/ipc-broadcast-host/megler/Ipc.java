package megler;

import android.content.Intent;

public final class Ipc {
    public static boolean target;
    public static int delivered;
    public static boolean hasClientTarget(Intent intent) { return target; }
    public static boolean deliverToClient(Intent intent, String permission, String also, boolean holdsAlso) {
        delivered++;
        return true;
    }
}
