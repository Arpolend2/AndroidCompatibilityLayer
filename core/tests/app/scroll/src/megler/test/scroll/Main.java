package megler.test.scroll;

import android.app.Activity;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Outline;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.hardware.input.InputManager;
import android.os.Bundle;
import android.util.Log;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.view.ViewTreeObserver;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;

/**
 * A screen made as WhatsApp's first one is (com.whatsapp.registration.app.EULA, 2.26): a ScrollView over a column taller than
 * it, whose bottom row -- just below the ScrollView's own bottom edge, where the screen has to be scrolled to see it -- holds
 * two cards, each a frame clipped to its outline, raised, with a button in it, as androidx's CardView is (CardViewApi21Impl:
 * a rounded background, setClipToOutline, setElevation). Card A keeps the background it was made with, and has an outline
 * of its own 2 px inside it. Card B is given a plain colour once the screen is laid out, before its first frame, as WhatsApp
 * does from the ScrollView's global layout listener when its content is taller than it: CardView.setCardElevation(8),
 * View.setBackgroundColor -- which puts a new ColorDrawable there, its bounds empty until the card is drawn.
 *
 * Above them, two ImageViews with padding whose picture draws all over the view: one as LottieAnimationView is (an
 * AppCompatImageView, cropToPadding not set), whose padding the picture is drawn in, and one with cropToPadding.
 *
 * F12 scrolls the screen to the bottom, and the app says where the cards are then. F11 has it say where the ScrollView is
 * scrolled to and whether Shift was held: a keyboard's key with its meta state, and a mouse's wheel turned over the list
 * between two of them. And the top part says what a mouse hovering over it did (the first of each action). Pixels in
 * pixels: the test runs at 160 dpi.
 *
 * And the input devices as Android has them (issues #84, #91, #94): the devices that come and go (an InputManager listener),
 * every other key with its device, source, repeat count, meta state and whether it is a fallback (dispatchKeyEvent), a game
 * controller's axes (onGenericMotionEvent), and a mouse's presses over the top part, their buttons and the button pressed
 * (a touch listener and a generic one there).
 */
public class Main extends Activity {
    static final int PAGE = 0xFF0A1014, TOP = 0xFF2060C0, CARD_A = 0xFF604080, CARD_B_FIRST = 0xFF808080, CARD_B = 0xFF406080, BUTTON = 0xFF21C063,
        CORNER = 0xFFC02020, PICTURE = 0xFFE0A000;
    static final int VIEWPORT = 400, CARD = 56, BOTTOM_PADDING = 24, IMAGE = 120, IMAGE_PADDING = 30;
    private ScrollView scroll;
    private LinearLayout column;
    private FrameLayout cardA, cardB;
    private ImageView plain, cropped;
    private boolean shown;

    private static void say(String what) {
        Log.i("ScrollTest", what);
    }

    private static String place(View v) {
        int[] at = new int[2];
        v.getLocationOnScreen(at);
        return at[0] + "," + at[1] + "," + v.getWidth() + "x" + v.getHeight();
    }

    /**
     * A card as CardView makes one on Android 5 and later: a rounded background, clipped to its outline, raised; a button in it.
     * Under the button, a square of CORNER in its top left corner, which the outline cuts where it does not reach the corner.
     */
    private FrameLayout card(int colour) {
        FrameLayout card = new FrameLayout(this);
        GradientDrawable round = new GradientDrawable();
        round.setColor(colour);
        round.setCornerRadius(6);
        card.setBackground(round);
        card.setClipToOutline(true);
        card.setElevation(4);
        View corner = new View(this);
        corner.setBackgroundColor(CORNER);
        card.addView(corner, new FrameLayout.LayoutParams(20, 20));
        View button = new View(this);
        button.setBackgroundColor(BUTTON);
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT);
        lp.setMargins(12, 8, 12, 8);
        card.addView(button, lp);
        return card;
    }

    /** A picture of IMAGE - 2 * IMAGE_PADDING square that draws IMAGE_PADDING beyond its bounds on every side, as an animation may. */
    static final class Spilling extends Drawable {
        private final Paint paint = new Paint();

        @Override public void draw(Canvas c) {
            paint.setColor(PICTURE);
            android.graphics.Rect b = getBounds();
            c.drawRect(b.left - IMAGE_PADDING, b.top - IMAGE_PADDING, b.right + IMAGE_PADDING, b.bottom + IMAGE_PADDING, paint);
        }
        @Override public int getIntrinsicWidth() { return IMAGE - 2 * IMAGE_PADDING; }
        @Override public int getIntrinsicHeight() { return IMAGE - 2 * IMAGE_PADDING; }
        @Override public void setAlpha(int a) {}
        @Override public void setColorFilter(ColorFilter f) {}
        @Override public int getOpacity() { return PixelFormat.OPAQUE; }
    }

    private ImageView image(boolean crop) {
        ImageView v = new ImageView(this);
        v.setPadding(IMAGE_PADDING, IMAGE_PADDING, IMAGE_PADDING, IMAGE_PADDING);
        v.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        v.setCropToPadding(crop);
        v.setImageDrawable(new Spilling());
        return v;
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(PAGE);
        scroll = new ScrollView(this);
        column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setPadding(0, 0, 0, BOTTOM_PADDING);
        FrameLayout top = new FrameLayout(this);
        top.setBackgroundColor(TOP);
        plain = image(false);
        cropped = image(true);
        FrameLayout.LayoutParams at = new FrameLayout.LayoutParams(IMAGE, IMAGE);
        at.setMargins(20, 200, 0, 0);
        top.addView(plain, at);
        at = new FrameLayout.LayoutParams(IMAGE, IMAGE);
        at.setMargins(20 + IMAGE + 20, 200, 0, 0);
        top.addView(cropped, at);
        column.addView(top, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, VIEWPORT));
        final boolean[] hovered = new boolean[16];
        top.setOnHoverListener((v, e) -> {
            int a = e.getActionMasked();
            if (a < hovered.length && !hovered[a]) {
                hovered[a] = true;
                say("hover action=" + a + " mouse=" + (e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE));
            }
            return true;
        });
        final java.util.HashSet<String> touched = new java.util.HashSet<>();
        top.setOnTouchListener((v, e) -> {
            String line = "touch action=" + e.getActionMasked() + " mouse=" + e.isFromSource(InputDevice.SOURCE_MOUSE) + " tool=" + e.getToolType(0)
                + " buttons=" + e.getButtonState();
            if (touched.add(line)) say(line);
            return true;
        });
        top.setOnGenericMotionListener((v, e) -> {
            int a = e.getActionMasked();
            if (a == MotionEvent.ACTION_BUTTON_PRESS || a == MotionEvent.ACTION_BUTTON_RELEASE)
                say("button " + (a == MotionEvent.ACTION_BUTTON_PRESS ? "press" : "release") + " " + e.getActionButton() + " state=" + e.getButtonState()
                    + " mouse=" + e.isFromSource(InputDevice.SOURCE_MOUSE));
            return false;
        });
        LinearLayout row = new LinearLayout(this);
        cardA = card(CARD_A);
        cardB = card(CARD_B_FIRST);
        // Card A's outline 2 px inside its bounds, which the test sees cut its corner square: the outline is clipped to.
        cardA.setOutlineProvider(new ViewOutlineProvider() {
            @Override
            public void getOutline(View v, Outline o) {
                o.setRect(2, 2, v.getWidth() - 2, v.getHeight() - 2);
            }
        });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(0, CARD, 1);
        lp.setMargins(8, 0, 8, 0);
        row.addView(cardA, lp);
        lp = new LinearLayout.LayoutParams(0, CARD, 1);
        lp.setMargins(8, 0, 8, 0);
        row.addView(cardB, lp);
        column.addView(row, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        scroll.addView(column);
        root.addView(scroll, new FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, VIEWPORT));
        setContentView(root);
        InputManager im = (InputManager) getSystemService(INPUT_SERVICE);
        im.registerInputDeviceListener(new InputManager.InputDeviceListener() {
            @Override public void onInputDeviceAdded(int id) {
                InputDevice d = InputDevice.getDevice(id);
                say("device added id=" + id + " gamepad=" + d.supportsSource(InputDevice.SOURCE_GAMEPAD) + " joystick="
                    + d.supportsSource(InputDevice.SOURCE_JOYSTICK) + " name=" + d.getName() + " vendor=" + Integer.toHexString(d.getVendorId())
                    + " controller=" + d.getControllerNumber() + " x=" + (d.getMotionRange(MotionEvent.AXIS_X, InputDevice.SOURCE_JOYSTICK) != null)
                    + " hasA=" + d.hasKeys(KeyEvent.KEYCODE_BUTTON_A)[0]);
            }
            @Override public void onInputDeviceRemoved(int id) { say("device removed id=" + id + " listed=" + (InputDevice.getDevice(id) != null)); }
            @Override public void onInputDeviceChanged(int id) { say("device changed id=" + id); }
        }, null);
        // WhatsApp's way: once laid out, the content found taller than its ScrollView, the card at the bottom raised and given a
        // plain colour -- after the layout, before the first frame.
        scroll.getViewTreeObserver().addOnGlobalLayoutListener(new ViewTreeObserver.OnGlobalLayoutListener() {
            @Override
            public void onGlobalLayout() {
                scroll.getViewTreeObserver().removeOnGlobalLayoutListener(this);
                int over = column.getHeight() - scroll.getMeasuredHeight();
                if (over > 0) {
                    cardB.setElevation(8);
                    cardB.setBackgroundColor(CARD_B);
                }
                say("laid out over=" + over + " cardB=" + cardB.getBackground().getClass().getSimpleName() + " bounds=" + cardB.getBackground().getBounds().toShortString());
            }
        });
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (!focus || shown) return;
        shown = true;
        say("shown scroll=" + place(scroll) + " plain=" + place(plain) + " cropped=" + place(cropped) + " a=" + place(cardA) + " b=" + place(cardB));
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        if (keyCode == KeyEvent.KEYCODE_F12) {
            // To the bottom, as WhatsApp's screen went by itself on the phone (and by a finger's drag): the cards come into view.
            final int range = column.getHeight() - scroll.getHeight();
            scroll.scrollTo(0, range);
            scroll.post(() -> say("scrolled y=" + scroll.getScrollY() + " range=" + range + " a=" + place(cardA) + " b=" + place(cardB)));
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_F11) {
            say("key F11 shift=" + event.isShiftPressed() + " y=" + scroll.getScrollY());
            return true;
        }
        return super.onKeyDown(keyCode, event);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int c = e.getKeyCode();
        if (c != KeyEvent.KEYCODE_F11 && c != KeyEvent.KEYCODE_F12)
            say("key " + KeyEvent.keyCodeToString(c).substring(8) + " down=" + (e.getAction() == KeyEvent.ACTION_DOWN) + " repeat=" + e.getRepeatCount()
                + " longpress=" + e.isLongPress() + " device=" + e.getDeviceId() + " source=0x" + Integer.toHexString(e.getSource()) + " fallback="
                + ((e.getFlags() & KeyEvent.FLAG_FALLBACK) != 0) + " ctrl=" + e.hasModifiers(KeyEvent.META_CTRL_ON));
        return super.dispatchKeyEvent(e);
    }

    @Override
    public boolean onGenericMotionEvent(MotionEvent e) {
        if (e.isFromSource(InputDevice.SOURCE_JOYSTICK)) {
            say("joystick device=" + e.getDeviceId() + " x=" + e.getAxisValue(MotionEvent.AXIS_X) + " y=" + e.getAxisValue(MotionEvent.AXIS_Y)
                + " z=" + e.getAxisValue(MotionEvent.AXIS_Z) + " rz=" + e.getAxisValue(MotionEvent.AXIS_RZ) + " lt=" + e.getAxisValue(MotionEvent.AXIS_LTRIGGER)
                + " brake=" + e.getAxisValue(MotionEvent.AXIS_BRAKE) + " rt=" + e.getAxisValue(MotionEvent.AXIS_RTRIGGER) + " hatx="
                + e.getAxisValue(MotionEvent.AXIS_HAT_X) + " haty=" + e.getAxisValue(MotionEvent.AXIS_HAT_Y));
            return true;
        }
        return super.onGenericMotionEvent(e);
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        say("destroyed");
    }
}
