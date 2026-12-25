package megler.test.ipchost;

import android.app.Activity;
import android.os.Bundle;
import android.widget.TextView;

/** Nothing but a window: the process waits for the client's channel (the flag ipc-host-scan). */
public class Main extends Activity {
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        TextView text = new TextView(this);
        text.setText("IPC host");
        setContentView(text);
        android.util.Log.i("IpcHost", "up, pid " + android.os.Process.myPid() + ", uid " + android.os.Process.myUid());
    }
}
