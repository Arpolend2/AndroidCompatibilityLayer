package megler.test.clipboard;

import android.app.Activity;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.KeyEvent;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

/** Manual cross-app checks. Nothing reads or changes the clipboard on startup. */
public class Main extends Activity {
    private static final String SAMPLE = "Megler 中文 😀 109";
    private EditText target;
    private TextView status;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        root.setPadding(pad, pad, pad, pad);
        TextView source = new TextView(this);
        source.setTextSize(22);
        source.setText(SAMPLE);
        source.setTextIsSelectable(true);
        root.addView(source);

        Button copy = new Button(this);
        copy.setText("Ctrl+A / Ctrl+C");
        copy.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                source.requestFocus();
                shortcut(source, KeyEvent.KEYCODE_A);
                shortcut(source, KeyEvent.KEYCODE_C);
                status.setText("请在 Edge 中粘贴，检查上方文字。");
            }
        });
        root.addView(copy);

        target = new EditText(this);
        target.setHint("长按空白处粘贴");
        target.setSingleLine(true);
        root.addView(target);
        Button paste = new Button(this);
        paste.setText("Ctrl+V");
        paste.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                target.requestFocus();
                target.selectAll();
                shortcut(target, KeyEvent.KEYCODE_V);
                String result = target.getText().toString();
                status.setText(SAMPLE.equals(result) ? "内容一致，请再检查 Edge 双向复制。"
                        : "v".equals(result) ? "仅输入了 v" : "请与 Edge 中复制的文字对照。");
            }
        });
        root.addView(paste);
        status = new TextView(this);
        status.setText("长按上方文字，松开后选择复制。再从 Edge 复制不同的文字，长按空白处粘贴。");
        status.setTextSize(16);
        root.addView(status);
        EditText password = new EditText(this);
        password.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_VARIATION_PASSWORD);
        password.setText("sample");
        root.addView(password);
        TextView hint = new TextView(this);
        hint.setText("上方密码框长按时不应出现复制或剪切。");
        root.addView(hint);
        setContentView(root);
    }

    private static void shortcut(TextView view, int code) {
        long now = SystemClock.uptimeMillis();
        for (int action : new int[] {KeyEvent.ACTION_DOWN, KeyEvent.ACTION_UP}) {
            view.dispatchKeyEvent(new KeyEvent(now, now, action, code, 0,
                    KeyEvent.META_CTRL_ON | KeyEvent.META_CTRL_LEFT_ON));
        }
    }
}
