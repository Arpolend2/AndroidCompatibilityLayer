package megler.test.gmsstand;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.util.Log;

/** A receiver: a ping from the client is answered with a pong for the client's package. */
public class Ping extends BroadcastReceiver {
    @Override public void onReceive(Context context, Intent intent) {
        String client = intent.getStringExtra("client");
        Log.i(Api.TAG, "ping from " + client);
        if (client != null) context.sendBroadcast(new Intent("megler.test.gmsstand.PONG").setPackage(client).putExtra("n", intent.getIntExtra("n", -1) + 1));
    }
}
