package megler.test.hosts;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.media.MediaRecorder;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.util.Log;
import android.view.WindowManager;
import android.widget.TextView;

/**
 * One step after another, each said in the log (HostsTest), on a timeline the run's script knows (tools/ios-play.sh):
 *   0 s   the permissions asked: the microphone, the location, the camera
 *   3 s   the microphone heard for a second (AudioRecord, 16 kHz mono): how many samples, how loud
 *   6 s   the screen asked upright, brightness 0.2, kept on
 *   12 s  the screen asked on its side, brightness as the phone has it
 *   18 s  the picker of files (ACTION_GET_CONTENT, any type): what came back
 *   then, each once the one before has its answer: a photo of the camera (ACTION_IMAGE_CAPTURE), a folder
 *         (ACTION_OPEN_DOCUMENT_TREE), the uninstall of package `uninstall` from the intent's extras (default
 *         megler.test.hello): what came back of each
 */
public class Main extends Activity {
    static final String T = "HostsTest";
    private final Handler h = new Handler();
    private TextView text;
    private final StringBuilder lines = new StringBuilder();

    private void say(String s) {
        Log.i(T, s);
        lines.append(s).append('\n');
        text.setText(lines);
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        text = new TextView(this);
        text.setTextSize(20);
        setContentView(text);
        if (state != null) {
            say("made again (a configuration change)");
            return;
        }
        say("permissions: asked");
        requestPermissions(new String[] {android.Manifest.permission.RECORD_AUDIO, android.Manifest.permission.ACCESS_FINE_LOCATION,
                                         android.Manifest.permission.CAMERA}, 1);
        h.postDelayed(this::microphone, 3000);
        h.postDelayed(() -> screen(true), 6000);
        h.postDelayed(() -> screen(false), 12000);
        h.postDelayed(this::pick, 18000);
    }

    @Override
    public void onConfigurationChanged(android.content.res.Configuration c) {
        super.onConfigurationChanged(c);
        say("screen: now " + c.screenWidthDp + "x" + c.screenHeightDp + " dp, " + (c.orientation == android.content.res.Configuration.ORIENTATION_PORTRAIT ? "upright" : "on its side")
            + ", rotation " + getWindowManager().getDefaultDisplay().getRotation());
    }

    @Override
    public void onRequestPermissionsResult(int code, String[] names, int[] results) {
        StringBuilder s = new StringBuilder("permissions:");
        for (int i = 0; i < names.length; i++)
            s.append(' ').append(names[i].substring(names[i].lastIndexOf('.') + 1)).append('=')
             .append(results[i] == PackageManager.PERMISSION_GRANTED ? "granted" : "denied");
        say(s.toString());
    }

    private void microphone() {
        new Thread(() -> {
            AudioRecord r = new AudioRecord(MediaRecorder.AudioSource.MIC, 16000, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, 32000);
            short[] s = new short[16000];
            int got = 0, nonzero = 0;
            long sum = 0;
            r.startRecording();
            while (got < s.length) {
                int n = r.read(s, got, s.length - got);
                if (n <= 0) break;
                got += n;
            }
            r.stop();
            r.release();
            for (int i = 0; i < got; i++) {
                if (s[i] != 0) nonzero++;
                sum += (long) s[i] * s[i];
            }
            final String line = "microphone: " + got + " samples in a second, " + nonzero + " not silent, loudness (rms) "
                                + (got > 0 ? (int) Math.sqrt((double) sum / got) : 0);
            runOnUiThread(() -> say(line));
        }).start();
    }

    private void screen(boolean upright) {
        WindowManager.LayoutParams p = getWindow().getAttributes();
        p.screenBrightness = upright ? 0.2f : WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE;
        getWindow().setAttributes(p);
        if (upright) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        setRequestedOrientation(upright ? ActivityInfo.SCREEN_ORIENTATION_PORTRAIT : ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE);
        say("screen: asked " + (upright ? "upright, brightness 0.2, kept on" : "on its side, the phone's brightness, not kept on"));
    }

    private void pick() {
        Intent i = new Intent(Intent.ACTION_GET_CONTENT).setType("*/*").addCategory(Intent.CATEGORY_OPENABLE);
        say("picker: asked");
        startActivityForResult(i, 2);
    }

    private void camera() {
        say("camera: asked");
        startActivityForResult(new Intent(android.provider.MediaStore.ACTION_IMAGE_CAPTURE), 4);
    }

    private void folder() {
        say("folder: asked");
        startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE), 5);
    }

    private void uninstall() {
        String pkg = getIntent().getStringExtra("uninstall");
        if (pkg == null) pkg = "megler.test.hello";
        say("uninstall: " + pkg + " asked");
        Intent i = new Intent(Intent.ACTION_DELETE, Uri.parse("package:" + pkg)).putExtra(Intent.EXTRA_RETURN_RESULT, true);
        startActivityForResult(i, 3);
    }

    @Override
    protected void onActivityResult(int code, int result, Intent data) {
        if (code == 2) {
            Uri u = data != null ? data.getData() : null;
            String read = "";
            if (u != null) {
                try (java.io.InputStream in = getContentResolver().openInputStream(u)) {
                    byte[] b = new byte[1 << 16];
                    int n, total = 0;
                    while ((n = in.read(b)) > 0) total += n;
                    read = ", " + total + " bytes read";
                } catch (Exception e) {
                    read = ", not read: " + e;
                }
            }
            say("picker: result " + result + (u != null ? " " + u : " (nothing)") + read);
            h.postDelayed(this::camera, 2000);
        } else if (code == 4) {
            android.graphics.Bitmap thumb = data != null && data.getExtras() != null ? (android.graphics.Bitmap) data.getExtras().get("data") : null;
            Uri u = data != null ? data.getData() : null;
            say("camera: result " + result + (thumb != null ? ", a picture of " + thumb.getWidth() + "x" + thumb.getHeight() : "") + (u != null ? " " + u : ""));
            h.postDelayed(this::folder, 2000);
        } else if (code == 5) {
            Uri u = data != null ? data.getData() : null;
            String listed = "";
            if (u != null) {
                try {
                    Uri children = android.provider.DocumentsContract.buildChildDocumentsUriUsingTree(u, android.provider.DocumentsContract.getTreeDocumentId(u));
                    try (android.database.Cursor c = getContentResolver().query(children, null, null, null, null)) {
                        listed = ", " + (c != null ? c.getCount() : -1) + " entries in it";
                    }
                } catch (Exception e) {
                    listed = ", not listed: " + e;
                }
            }
            say("folder: result " + result + (u != null ? " " + u : " (nothing)") + listed);
            h.postDelayed(this::uninstall, 2000);
        } else if (code == 3) {
            say("uninstall: result " + result);
        }
    }
}
