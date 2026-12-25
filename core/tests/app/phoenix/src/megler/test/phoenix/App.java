package megler.test.phoenix;

import android.app.Application;
import android.util.Log;

/** The app's Application: says the process it is made in, as Viber's runs in ":phoenix" too. */
public class App extends Application {
    @Override
    public void onCreate() {
        super.onCreate();
        Log.i("PhoenixTest", "application made in " + getProcessName());
    }
}
