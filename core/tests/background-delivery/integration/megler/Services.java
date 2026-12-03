package megler;

import android.content.Context;
import android.content.Intent;
import android.content.ComponentName;

public final class Services {
    public static ComponentName startForBackgroundDelivery(Context context, Intent intent, Broadcasts.DeliveryCompletion completion) {
        Broadcasts.sendForBackgroundDelivery(context, intent, completion);
        return intent.getComponent();
    }
}
