package megler.test.demos;

import android.app.Activity;
import android.os.Bundle;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.util.Log;
import android.view.KeyEvent;
import android.view.ViewGroup;
import android.view.inputmethod.EditorInfo;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Four text fields, one of each kind a keyboard is told apart by: a line of text whose Enter is "Done", a number, a password, and
 * a note of several lines; and a box of one digit, as Viber's activation code is made of; a field set back after each change;
 * and a search box of several lines whose Enter is Search. Every change of a field's text and every editor action is a line of
 * the log, with line ends written as "|" so that a line of the log stays one.
 */
public class Typing extends Activity {
    private EditText name, number, secret, note, code, echo, query;
    private String echoed = "";

    /*
     * A field that keeps its cursor out of a word, as WhatsApp's MentionableEntry keeps it out of a mention: its
     * onSelectionChanged sets the selection again every time, to the very ends it was told when they are outside the word.
     * Android leaves a selection that does not move alone and tells the field once a change is whole, so this ends; Megler
     * told it of each end, and of the same ends again, until the stack ran out. It gives up after 50 calls, for the test.
     */
    static final class Guarded extends EditText {
        int calls;
        String seen = "";

        Guarded(android.content.Context c) {
            super(c);
        }

        private static int outside(int p) {
            return p > 6 && p < 11 ? 11 : p;               /* the word "@Anna", 6 to 11, as one */
        }

        @Override
        protected void onSelectionChanged(int start, int end) {
            super.onSelectionChanged(start, end);
            if (seen == null || getText() == null || ++calls > 50) return;     /* (a TextView's constructor may call it) */
            seen += " " + start + "," + end;
            setSelection(outside(start), outside(end));
        }
    }

    /* The cursor put in and out of the word: "selection calls=3 3,3 8,8 11,11 at 11,11" is Android's answer. */
    private void selectionTold() {
        Guarded g = new Guarded(this);
        g.setText("Hello @Anna, see you");
        g.calls = 0;
        g.seen = "";
        g.setSelection(3);
        g.setSelection(3);
        g.setSelection(8, 8);
        Log.i("DemoTest", "typing: selection calls=" + g.calls + g.seen + " at " + g.getSelectionStart() + "," + g.getSelectionEnd());
    }

    private static String place(android.view.View v) {
        int[] at = new int[2];
        v.getLocationOnScreen(at);
        return at[0] + "," + at[1] + "," + v.getWidth() + "x" + v.getHeight();
    }

    /*
     * A search box of several lines that keeps Enter its action, as apps make one: the IME_FLAG_NO_ENTER_ACTION a text view
     * of several lines puts into its input connection's EditorInfo is taken off again. Google Play's search box (54.3) has
     * lines and Search; Megler typed a line end there on Enter until 0.1.0.794.
     */
    static final class SearchBox extends EditText {
        SearchBox(android.content.Context c) {
            super(c);
        }

        @Override
        public android.view.inputmethod.InputConnection onCreateInputConnection(EditorInfo out) {
            android.view.inputmethod.InputConnection connection = super.onCreateInputConnection(out);
            out.imeOptions &= ~EditorInfo.IME_FLAG_NO_ENTER_ACTION;
            return connection;
        }
    }

    private EditText field(LinearLayout root, final String tag, int inputType, int imeOptions, int heightPx) {
        return field(root, new EditText(this), tag, inputType, imeOptions, heightPx);
    }

    private EditText field(LinearLayout root, final EditText e, final String tag, int inputType, int imeOptions, int heightPx) {
        e.setInputType(inputType);
        if (imeOptions != 0) e.setImeOptions(imeOptions);
        e.setTextColor(0xFF102030);
        e.setTextSize(18);
        e.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) {
            }

            @Override
            public void afterTextChanged(Editable s) {
                Log.i("DemoTest", "typing: " + tag + "=\"" + s.toString().replace('\n', '|') + "\" cursor=" + e.getSelectionStart());
            }
        });
        e.setOnEditorActionListener(new TextView.OnEditorActionListener() {
            @Override
            public boolean onEditorAction(TextView v, int actionId, KeyEvent event) {
                Log.i("DemoTest", "typing: action " + tag + " " + actionId);
                return false;
            }
        });
        root.addView(e, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, heightPx));
        return e;
    }

    /*
     * The keyboard's coming and going as an inset animation (Android 11's WindowInsetsAnimation, which React Native's keyboard
     * controller moves its views by): what each call of the callback says -- prepared, started with its bounds, the frames of
     * its progress counted, ended.
     */
    static final class ImeCallback extends android.view.WindowInsetsAnimation.Callback {
        int steps;

        ImeCallback() {
            super(DISPATCH_MODE_CONTINUE_ON_SUBTREE);
        }

        @Override
        public void onPrepare(android.view.WindowInsetsAnimation a) {
            steps = 0;
            Log.i("DemoTest", "typing: ime prepare type=" + a.getTypeMask());
        }

        @Override
        public android.view.WindowInsetsAnimation.Bounds onStart(android.view.WindowInsetsAnimation a, android.view.WindowInsetsAnimation.Bounds b) {
            Log.i("DemoTest", "typing: ime start lower=" + b.getLowerBound().bottom + " upper=" + b.getUpperBound().bottom + " duration=" + a.getDurationMillis());
            return b;
        }

        @Override
        public android.view.WindowInsets onProgress(android.view.WindowInsets insets, java.util.List<android.view.WindowInsetsAnimation> running) {
            steps++;
            return insets;
        }

        @Override
        public void onEnd(android.view.WindowInsetsAnimation a) {
            Log.i("DemoTest", "typing: ime end type=" + a.getTypeMask() + " fraction=" + a.getFraction() + " steps=" + (steps >= 2 ? "several" : String.valueOf(steps)));
        }
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(0xFFF0F0F0);
        name = field(root, "name", InputType.TYPE_CLASS_TEXT, EditorInfo.IME_ACTION_DONE, 80);
        number = field(root, "number", InputType.TYPE_CLASS_NUMBER | InputType.TYPE_NUMBER_FLAG_DECIMAL, EditorInfo.IME_ACTION_NEXT, 80);
        secret = field(root, "secret", InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD, 0, 80);
        note = field(root, "note", InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES, 0, 200);
        // A box of one digit as Viber makes each of the four of its activation code (EnterCodeEditTextLayout): 40 x 40, a number
        // one character long, centred, its cursor hidden, and told setTextIsSelectable(false) -- which an EditText, not
        // selectable to begin with, takes as nothing on Android, and which left it neither focusable nor clickable here.
        code = field(root, "code", InputType.TYPE_CLASS_NUMBER, EditorInfo.IME_FLAG_NO_EXTRACT_UI, 40);
        code.setLayoutParams(new LinearLayout.LayoutParams(40, 40));
        code.setPadding(0, 0, 0, 0);
        code.setFilters(new android.text.InputFilter[] { new android.text.InputFilter.LengthFilter(1) });
        code.setGravity(android.view.Gravity.CENTER);
        code.setCursorVisible(false);
        code.setTextIsSelectable(false);
        // A field whose app sets its text back after each change, a turn of the message loop later, the cursor at its end, as
        // the Google app's Gemini field has its input controller do (RobinTextInputEditText: setText of the very text, then
        // setSelection). The keyboard is to be asked for it once more, not afresh, after each character (megler.InputMethods).
        echo = field(root, "echo", InputType.TYPE_CLASS_TEXT, 0, 60);
        final android.os.Handler later = new android.os.Handler();
        echo.addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) {
            }

            @Override
            public void afterTextChanged(Editable s) {
                final String now = s.toString();
                if (now.equals(echoed)) return;
                echoed = now;
                later.post(new Runnable() {
                    @Override
                    public void run() {
                        echo.setText(now);
                        echo.setSelection(now.length());
                        Log.i("DemoTest", "typing: echo set back \"" + now + "\" cursor=" + echo.getSelectionStart());
                    }
                });
            }
        });
        query = field(root, new SearchBox(this), "query", InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_MULTI_LINE, EditorInfo.IME_ACTION_SEARCH, 80);
        setContentView(root);
        // (Android 11's View.setWindowInsetsAnimationCallback, by reflection: the app is built against Android 10.)
        try {
            android.view.View.class.getMethod("setWindowInsetsAnimationCallback", android.view.WindowInsetsAnimation.Callback.class).invoke(root, new ImeCallback());
        } catch (Exception e) {
            Log.i("DemoTest", "typing: ime callback refused " + e);
        }
        selectionTold();
        Log.i("DemoTest", "typing: created");
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus) Log.i("DemoTest", "typing: layout name=" + place(name) + " number=" + place(number) + " secret=" + place(secret) + " note=" + place(note) + " code=" + place(code) + " echo=" + place(echo) + " query=" + place(query));
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        Log.i("DemoTest", "typing: destroyed name=\"" + name.getText() + "\"");
    }
}
