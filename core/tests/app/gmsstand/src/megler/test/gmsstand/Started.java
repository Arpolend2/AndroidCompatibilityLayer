package megler.test.gmsstand;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;
import android.util.Log;

/** A started service: it answers its client with a broadcast for the client's package ("megler.test.gmsstand.STARTED"). */
public class Started extends Service {
    @Override public int onStartCommand(Intent intent, int flags, int id) {
        String client = intent == null ? null : intent.getStringExtra("client");
        Log.i(Api.TAG, "started for " + client);
        if (client != null) sendBroadcast(new Intent("megler.test.gmsstand.STARTED").setPackage(client).putExtra("token", Api.TOKEN));
        stopSelf(id);
        return START_NOT_STICKY;
    }
    @Override public IBinder onBind(Intent intent) { return null; }
}
