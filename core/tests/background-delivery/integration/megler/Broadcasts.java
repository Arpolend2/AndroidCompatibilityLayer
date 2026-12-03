package megler;

import android.content.Context;
import android.content.Intent;

public final class Broadcasts {
    public interface DeliveryCompletion { void finished(boolean success); }
    public static boolean success = true;
    public static Runnable receiver;
    public static void sendForBackgroundDelivery(Context context, Intent intent, DeliveryCompletion completion) {
        if (receiver != null) receiver.run();
        completion.finished(success);
    }
}
