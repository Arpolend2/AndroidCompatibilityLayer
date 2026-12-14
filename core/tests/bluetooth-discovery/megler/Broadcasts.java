package megler;

import android.content.Context;
import android.content.Intent;
import java.util.ArrayList;

public final class Broadcasts {
    public static final ArrayList<Intent> events = new ArrayList<>();
    public static void send(Context context, Intent intent) { events.add(intent); }
}
