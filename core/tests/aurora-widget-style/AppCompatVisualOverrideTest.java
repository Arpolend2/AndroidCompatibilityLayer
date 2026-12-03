package android.content.res;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.drawable.Drawable;
import android.widget.AbsSeekBar;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.RadioButton;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.ToggleButton;
import android.widget.CheckedTextView;
import android.widget.ProgressBar;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;

public final class AppCompatVisualOverrideTest {
    private static final class TestDrawable extends Drawable {
        int draws;
        @Override public void draw(Canvas canvas) { draws++; }
        @Override public int getIntrinsicWidth() { return 24; }
        @Override public int getIntrinsicHeight() { return 24; }
    }

    private static final class RecordingCanvas extends Canvas {
        int rounds, rectangles, circles, lines, color;
        int nativeCalls, nativeKind, nativeFlags;
        boolean acceptsNative;
        float nativeValue, nativeSecondary;
        float circleX, circleY, circleRadius, circleStroke;
        float minLineX = Float.POSITIVE_INFINITY, maxLineX = Float.NEGATIVE_INFINITY;
        @Override public boolean beginAuroraNativeFallback(int kind, float l, float t, float w, float h,
                                                           float value, float secondary, int flags, int color) {
            return drawAuroraNativeControl(kind, l, t, w, h, value, secondary, flags, color);
        }
        @Override public void endAuroraNativeFallback() {}
        @Override public boolean drawAuroraNativeControl(int kind, float l, float t, float w, float h,
                                                         float value, float secondary, int flags, int color) {
            if (!acceptsNative) return false;
            nativeCalls++;
            nativeKind = kind;
            nativeFlags = flags;
            nativeValue = value;
            nativeSecondary = secondary;
            return true;
        }
        @Override public void drawRoundRect(float l, float t, float r, float b, float rx, float ry, Paint p) {
            rounds++;
            color = p.getColor();
        }
        @Override public void drawRect(float l, float t, float r, float b, Paint p) {
            rectangles++;
            color = p.getColor();
        }
        @Override public void drawCircle(float x, float y, float radius, Paint p) {
            circles++;
            color = p.getColor();
            circleX = x; circleY = y; circleRadius = radius; circleStroke = p.getStrokeWidth();
        }
        @Override public void drawLine(float x1, float y1, float x2, float y2, Paint p) {
            lines++;
            minLineX = Math.min(minLineX, Math.min(x1, x2));
            maxLineX = Math.max(maxLineX, Math.max(x1, x2));
        }
    }

    private static final class AppButton extends Button { AppButton(Context c) { super(c); } }
    private static final class AppEditText extends EditText { AppEditText(Context c) { super(c); } }
    private static final class AppCheckBox extends CheckBox { AppCheckBox(Context c) { super(c); } }
    private static final class AppRadioButton extends RadioButton { AppRadioButton(Context c) { super(c); } }
    private static final class AppSeekBar extends SeekBar { AppSeekBar(Context c) { super(c); } }
    private static final class AppSpinner extends Spinner { AppSpinner(Context c) { super(c); } }
    private static final class AppSwitch extends Switch { AppSwitch(Context c) { super(c); } }
    private static final class AppImageButton extends ImageButton { AppImageButton(Context c) { super(c); } }
    private static final class AppToggleButton extends ToggleButton { AppToggleButton(Context c) { super(c); } }
    private static final class AppCheckedTextView extends CheckedTextView { AppCheckedTextView(Context c) { super(c); } }
    private static final class AppLinearProgress extends ProgressBar {
        AppLinearProgress(Context c) { super(c, null, android.R.attr.progressBarStyleHorizontal); }
    }
    private static final class AppOtherProgress extends ProgressBar {
        AppOtherProgress(Context c) { super(c); }
    }
    private static final class TestAdapter extends android.widget.BaseAdapter {
        private final android.view.View item;
        TestAdapter(Context context) {
            item = new android.view.View(context);
            item.setMinimumWidth(80);
            item.setMinimumHeight(20);
        }
        @Override public int getCount() { return 1; }
        @Override public Object getItem(int position) { return item; }
        @Override public long getItemId(int position) { return position; }
        @Override public android.view.View getView(int position, android.view.View convert, android.view.ViewGroup parent) { return item; }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static Context context() throws Exception {
        Class<?> resourcesClass = Class.forName("android.content.res.SwitchPlatformStyleTest$FakeResources");
        Constructor<?> resourcesConstructor = resourcesClass.getDeclaredConstructor();
        resourcesConstructor.setAccessible(true);
        Object resources = resourcesConstructor.newInstance();
        Class<?> contextClass = Class.forName("android.content.res.SwitchPlatformStyleTest$FakeContext");
        Constructor<?> contextConstructor = contextClass.getDeclaredConstructor(resourcesClass);
        contextConstructor.setAccessible(true);
        return (Context) contextConstructor.newInstance(resources);
    }

    private static void drawBackground(android.view.View view, Canvas canvas) throws Exception {
        Method draw = android.view.View.class.getDeclaredMethod("drawBackground", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(view, canvas);
    }

    private static void draw(Class<?> owner, Object view, Canvas canvas) throws Exception {
        Method draw = owner.getDeclaredMethod("onDraw", Canvas.class);
        draw.setAccessible(true);
        draw.invoke(view, canvas);
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Context context = context();
        TestDrawable background = new TestDrawable();
        AppButton button = new AppButton(context);
        button.setBackground(background);
        button.getBackground();
        button.setBackgroundTintList(ColorStateList.valueOf(0xff0000ff));
        button.layout(0, 0, 120, 40);
        int[] clicks = { 0 };
        button.setOnClickListener(v -> clicks[0]++);
        check(button.performClick() && clicks[0] == 1
                && Button.class.getName().contentEquals(button.getAccessibilityClassName()),
                "button click and accessibility");
        RecordingCanvas canvas = new RecordingCanvas();
        canvas.acceptsNative = true;
        drawBackground(button, canvas);
        check(canvas.nativeCalls == 1 && canvas.nativeKind == megler.Gfx.CONTROL_BUTTON
                && (canvas.nativeFlags & megler.Gfx.CONTROL_ENABLED) != 0 && background.draws == 0,
                "tinted button subclass uses a native monochrome button");
        button.setPressed(true);
        drawBackground(button, canvas);
        check(canvas.nativeCalls == 2 && (canvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0
                && button.getWidth() == 120 && button.getHeight() == 40,
                "button press and geometry");
        button.setPressed(false);
        button.setFocusableInTouchMode(true);
        check(button.requestFocus(), "button focus");
        drawBackground(button, canvas);
        check(canvas.nativeCalls == 3 && (canvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0,
                "focused button highlight");
        button.clearFocus();
        button.setEnabled(false);
        button.setPressed(true);
        drawBackground(button, canvas);
        check(canvas.nativeCalls == 4 && (canvas.nativeFlags & megler.Gfx.CONTROL_ENABLED) == 0,
                "disabled button state");
        RecordingCanvas unavailable = new RecordingCanvas();
        drawBackground(button, unavailable);
        check(background.draws == 1, "unavailable native control keeps the original background");

        TestDrawable fieldBackground = new TestDrawable();
        AppEditText field = new AppEditText(context);
        field.setBackground(fieldBackground);
        field.getBackground();
        field.setText("text");
        field.setSelection(2);
        field.layout(0, 0, 120, 40);
        canvas = new RecordingCanvas();
        drawBackground(field, canvas);
        check(canvas.rectangles == 1 && fieldBackground.draws == 0
                && "text".contentEquals(field.getText()) && field.getSelectionStart() == 2,
                "text field override preserves editing");
        field.setError("error");
        drawBackground(field, canvas);
        check(fieldBackground.draws == 1, "error field keeps its feedback");

        AppCheckBox checkbox = new AppCheckBox(context);
        TestDrawable indicator = new TestDrawable();
        checkbox.setButtonDrawable(indicator);
        checkbox.getButtonDrawable();
        checkbox.setButtonTintList(ColorStateList.valueOf(0xff00ff00));
        checkbox.layout(0, 0, 24, 40);
        int[] callbacks = { 0 };
        checkbox.setOnCheckedChangeListener((control, checked) -> callbacks[0]++);
        checkbox.setChecked(true);
        canvas = new RecordingCanvas();
        draw(CompoundButton.class, checkbox, canvas);
        check(canvas.circles == 1 && canvas.lines == 2 && indicator.draws == 0
                && checkbox.isChecked() && callbacks[0] == 1, "checkbox styling and callback");
        checkbox.setChecked(false);
        checkbox.setEnabled(false);
        canvas = new RecordingCanvas();
        draw(CompoundButton.class, checkbox, canvas);
        check(canvas.circles == 1 && canvas.lines == 0 && (canvas.color >>> 24) < 255,
                "unchecked disabled checkbox");

        AppCheckBox geometryCheckbox = new AppCheckBox(context);
        geometryCheckbox.setButtonDrawable(new TestDrawable());
        geometryCheckbox.layout(0, 0, 120, 48);
        geometryCheckbox.setPadding(88, 0, 0, 0);
        canvas = new RecordingCanvas();
        draw(CompoundButton.class, geometryCheckbox, canvas);
        check(canvas.circleX == 104 && canvas.circleRadius + canvas.circleStroke / 2 == 16
                && geometryCheckbox.getCompoundPaddingLeft() == 120,
                "checkbox reserves a 32dp indicator slot");
        geometryCheckbox.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        geometryCheckbox.setPadding(0, 0, 88, 0);
        canvas = new RecordingCanvas();
        draw(CompoundButton.class, geometryCheckbox, canvas);
        check(canvas.circleX == 16 && geometryCheckbox.getCompoundPaddingRight() == 120,
                "RTL checkbox mirrors its indicator and reserved slot");

        AppRadioButton radio = new AppRadioButton(context);
        TestDrawable radioIndicator = new TestDrawable();
        radio.setButtonDrawable(radioIndicator);
        radio.layout(0, 0, 24, 120);
        radio.setChecked(true);
        canvas = new RecordingCanvas();
        draw(CompoundButton.class, radio, canvas);
        check(canvas.circles == 2 && radioIndicator.draws == 0 && radio.isChecked(),
                "radio styling in portrait");
        AppRadioButton geometryRadio = new AppRadioButton(context);
        geometryRadio.setButtonDrawable(new TestDrawable());
        geometryRadio.layout(0, 0, 120, 48);
        geometryRadio.setPadding(88, 0, 0, 0);
        canvas = new RecordingCanvas();
        draw(CompoundButton.class, geometryRadio, canvas);
        check(canvas.circleX == 104 && canvas.circleRadius + canvas.circleStroke / 2 == 16,
                "radio uses the same 32dp choice geometry");

        AppSeekBar seek = new AppSeekBar(context);
        TestDrawable thumb = new TestDrawable(), progress = new TestDrawable();
        seek.setThumb(thumb);
        seek.setProgressDrawable(progress);
        seek.setThumbTintList(ColorStateList.valueOf(0xff00ff00));
        seek.layout(0, 0, 120, 40);
        int[] changes = { 0 };
        seek.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar s, int p, boolean user) { changes[0]++; }
            public void onStartTrackingTouch(SeekBar s) {}
            public void onStopTrackingTouch(SeekBar s) {}
        });
        seek.setProgress(50);
        canvas = new RecordingCanvas();
        draw(AbsSeekBar.class, seek, canvas);
        check(canvas.circles == 1 && canvas.rounds >= 1 && thumb.draws == 0 && progress.draws == 0
                && seek.getProgress() == 50 && changes[0] == 1, "seekbar styling and callback");
        seek.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        draw(AbsSeekBar.class, seek, new RecordingCanvas());
        check(thumb.draws == 1 && progress.draws == 1, "RTL seekbar uses existing drawing");

        AppSeekBar geometrySeek = new AppSeekBar(context);
        geometrySeek.setThumb(new TestDrawable());
        geometrySeek.setProgressDrawable(new TestDrawable());
        int unspecified = android.view.View.MeasureSpec.makeMeasureSpec(0, android.view.View.MeasureSpec.UNSPECIFIED);
        geometrySeek.measure(unspecified, unspecified);
        check(geometrySeek.getMeasuredHeight() == 48, "styled slider requests 48dp touch height");
        geometrySeek.setPadding(8, 4, 12, 8);
        geometrySeek.layout(0, 0, 120, 48);
        canvas = new RecordingCanvas();
        draw(AbsSeekBar.class, geometrySeek, canvas);
        check(canvas.circleX == 26 && canvas.circleY == 22
                && canvas.circleRadius + canvas.circleStroke / 2 == 18,
                "slider uses a 36dp Silica thumb within padded landscape bounds");
        geometrySeek.onTouchEvent(android.view.MotionEvent.obtain(0, 0,
                android.view.MotionEvent.ACTION_DOWN, 26, 22, 0));
        check(geometrySeek.getProgress() == 0, "thumb center at start maps to minimum");
        geometrySeek.onTouchEvent(android.view.MotionEvent.obtain(0, 1,
                android.view.MotionEvent.ACTION_MOVE, 58, 22, 0));
        check(geometrySeek.getProgress() == 50, "thumb center at midpoint maps to midpoint");
        canvas = new RecordingCanvas();
        draw(AbsSeekBar.class, geometrySeek, canvas);
        check(canvas.circleX == 58, "drawn thumb follows touch position");
        geometrySeek.onTouchEvent(android.view.MotionEvent.obtain(0, 2,
                android.view.MotionEvent.ACTION_UP, 90, 22, 0));
        check(geometrySeek.getProgress() == 100, "thumb center at end maps to maximum");
        geometrySeek.layout(0, 0, 120, 20);
        canvas = new RecordingCanvas();
        draw(AbsSeekBar.class, geometrySeek, canvas);
        check(canvas.circleRadius + canvas.circleStroke / 2 == 4,
                "explicitly constrained height keeps thumb inside padded bounds");
        int exact20 = android.view.View.MeasureSpec.makeMeasureSpec(20, android.view.View.MeasureSpec.EXACTLY);
        geometrySeek.measure(unspecified, exact20);
        check(geometrySeek.getMeasuredHeight() == 20
                && SeekBar.class.getName().contentEquals(geometrySeek.getAccessibilityClassName()),
                "parent height constraint and accessibility class remain intact");
        Context denseContext = context();
        denseContext.getResources().getDisplayMetrics().density = 2;
        AppSeekBar denseSeek = new AppSeekBar(denseContext);
        denseSeek.setThumb(new TestDrawable());
        denseSeek.setProgressDrawable(new TestDrawable());
        denseSeek.measure(unspecified, unspecified);
        check(denseSeek.getMeasuredHeight() == 96, "slider touch height scales with density");
        denseSeek.layout(0, 0, 80, 240);
        canvas = new RecordingCanvas();
        draw(AbsSeekBar.class, denseSeek, canvas);
        check(canvas.circleRadius + canvas.circleStroke / 2 == 36
                && canvas.circleX == 36 && canvas.circleY == 120,
                "36dp thumb scales and remains contained in portrait");

        AppSpinner spinner = new AppSpinner(context);
        TestDrawable spinnerBackground = new TestDrawable();
        spinner.setBackground(spinnerBackground);
        spinner.getBackground();
        spinner.setPadding(0, 0, 24, 0);
        spinner.layout(0, 0, 120, 40);
        canvas = new RecordingCanvas();
        drawBackground(spinner, canvas);
        check(canvas.lines == 2 && spinnerBackground.draws == 0, "spinner subclass indicator");
        spinner.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        canvas = new RecordingCanvas();
        drawBackground(spinner, canvas);
        check(spinnerBackground.draws == 0 && canvas.lines == 2, "RTL spinner uses mirrored indicator");

        AppSpinner geometrySpinner = new AppSpinner(context);
        geometrySpinner.setAdapter(new TestAdapter(context));
        int exact100 = android.view.View.MeasureSpec.makeMeasureSpec(100, android.view.View.MeasureSpec.EXACTLY);
        geometrySpinner.measure(exact100, unspecified);
        check(geometrySpinner.getMeasuredHeight() == 48, "spinner gets a 48dp touch height");
        geometrySpinner.layout(0, 0, 100, 48);
        canvas = new RecordingCanvas();
        drawBackground(geometrySpinner, canvas);
        check(geometrySpinner.getSelectedView().getRight() <= 76 && canvas.minLineX >= 76,
                "spinner reserves space between selected content and indicator");
        geometrySpinner.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        geometrySpinner.measure(exact100, unspecified);
        geometrySpinner.layout(0, 0, 100, 48);
        canvas = new RecordingCanvas();
        drawBackground(geometrySpinner, canvas);
        check(geometrySpinner.getSelectedView().getLeft() >= 24 && canvas.maxLineX <= 24,
                "RTL spinner mirrors both content and indicator slot");
        int exact20Spinner = android.view.View.MeasureSpec.makeMeasureSpec(20, android.view.View.MeasureSpec.EXACTLY);
        geometrySpinner.measure(exact100, exact20Spinner);
        check(geometrySpinner.getMeasuredHeight() == 20, "spinner respects exact parent height");

        AppImageButton imageButton = new AppImageButton(context);
        TestDrawable imageBackground = new TestDrawable(), image = new TestDrawable();
        imageButton.setBackground(imageBackground);
        imageButton.setBackgroundTintList(ColorStateList.valueOf(0xff00ff00));
        imageButton.setImageDrawable(image);
        imageButton.setImageTintList(ColorStateList.valueOf(0xff0000ff));
        imageButton.setScaleType(ImageView.ScaleType.FIT_XY);
        imageButton.measure(unspecified, unspecified);
        check(imageButton.getMeasuredWidth() >= 48 && imageButton.getMeasuredHeight() >= 48,
                "image button gets a 48dp square touch area");
        int exact30 = android.view.View.MeasureSpec.makeMeasureSpec(30, android.view.View.MeasureSpec.EXACTLY);
        int exact20Image = android.view.View.MeasureSpec.makeMeasureSpec(20, android.view.View.MeasureSpec.EXACTLY);
        imageButton.measure(exact30, exact20Image);
        check(imageButton.getMeasuredWidth() == 30 && imageButton.getMeasuredHeight() == 20,
                "image button respects parent constraints");
        imageButton.layout(0, 0, 40, 100);
        canvas = new RecordingCanvas();
        canvas.acceptsNative = true;
        drawBackground(imageButton, canvas);
        draw(ImageView.class, imageButton, canvas);
        check(canvas.nativeCalls == 1 && canvas.nativeKind == megler.Gfx.CONTROL_BUTTON
                && imageBackground.draws == 0 && image.draws == 1
                && imageButton.getDrawable() == image && image.meglerTintList() != null
                && imageButton.getWidth() == 40 && imageButton.getHeight() == 100,
                "image button override keeps image and geometry");
        imageButton.setPressed(true);
        drawBackground(imageButton, canvas);
        check(canvas.nativeCalls == 2 && (canvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0,
                "image button press highlight");
        imageButton.setPressed(false);
        imageButton.setSelected(true);
        drawBackground(imageButton, canvas);
        check(canvas.nativeCalls == 3 && (canvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0,
                "selected image button highlight");

        AppToggleButton toggle = new AppToggleButton(context);
        TestDrawable toggleBackground = new TestDrawable();
        toggle.setBackground(toggleBackground);
        toggle.setBackgroundTintList(ColorStateList.valueOf(0xff00ff00));
        toggle.setTextOn("Yes"); toggle.setTextOff("No");
        toggle.layout(0, 0, 120, 40);
        int[] toggleChanges = { 0 };
        toggle.setOnCheckedChangeListener((control, checked) -> toggleChanges[0]++);
        toggle.setChecked(true);
        canvas = new RecordingCanvas();
        canvas.acceptsNative = true;
        drawBackground(toggle, canvas);
        check(canvas.nativeCalls == 1 && canvas.nativeKind == megler.Gfx.CONTROL_BUTTON
                && (canvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0
                && toggleBackground.draws == 0 && toggle.isChecked()
                && "Yes".contentEquals(toggle.getText()) && toggleChanges[0] == 1,
                "toggle override preserves checked state and callback");
        toggle.setEnabled(false);
        drawBackground(toggle, canvas);
        check(canvas.nativeCalls == 2 && (canvas.nativeFlags & megler.Gfx.CONTROL_ENABLED) == 0,
                "disabled toggle state reaches native control");

        AppCheckedTextView choice = new AppCheckedTextView(context);
        TestDrawable mark = new TestDrawable();
        choice.setCheckMarkDrawable(mark);
        choice.setCheckMarkTintList(ColorStateList.valueOf(0xff00ff00));
        choice.layout(0, 0, 100, 40);
        choice.setPadding(76, 0, 0, 0);
        choice.setChecked(true);
        canvas = new RecordingCanvas();
        draw(CheckedTextView.class, choice, canvas);
        check(canvas.lines == 2 && mark.draws == 0 && choice.isChecked()
                && choice.getCheckMarkDrawable() == mark, "checked text override keeps state and drawable");
        choice.setChecked(false);
        choice.setEnabled(false);
        canvas = new RecordingCanvas();
        draw(CheckedTextView.class, choice, canvas);
        check(canvas.lines == 2 && !choice.isChecked(), "unchecked disabled checked text");

        AppSwitch appSwitch = new AppSwitch(context);
        TestDrawable thumbSwitch = new TestDrawable(), trackSwitch = new TestDrawable();
        appSwitch.setThumbDrawable(thumbSwitch); appSwitch.setTrackDrawable(trackSwitch);
        appSwitch.setThumbTintList(ColorStateList.valueOf(0xff00ff00));
        Field width = Switch.class.getDeclaredField("mSwitchWidth");
        Field height = Switch.class.getDeclaredField("mSwitchHeight");
        width.setAccessible(true); height.setAccessible(true);
        width.setInt(appSwitch, 48); height.setInt(appSwitch, 24);
        appSwitch.layout(0, 0, 48, 48);
        appSwitch.setPadding(48, 0, 0, 0);
        int[] switchChanges = { 0 };
        appSwitch.setOnCheckedChangeListener((control, checked) -> switchChanges[0]++);
        appSwitch.setChecked(true);
        canvas = new RecordingCanvas();
        draw(Switch.class, appSwitch, canvas);
        check(canvas.circles == 1 && canvas.lines == 2 && thumbSwitch.draws == 0 && trackSwitch.draws == 0
                && canvas.circleRadius == 16 && appSwitch.isChecked() && switchChanges[0] == 1,
                "switch uses a 32dp indicator and preserves state and callback");
        Field dragging = Switch.class.getDeclaredField("mDragging");
        dragging.setAccessible(true); dragging.setBoolean(appSwitch, true);
        draw(Switch.class, appSwitch, new RecordingCanvas());
        check(thumbSwitch.draws == 1 && trackSwitch.draws == 1, "dragging keeps positional switch feedback");
        dragging.setBoolean(appSwitch, false);
        appSwitch.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        appSwitch.setPadding(0, 0, 48, 0);
        canvas = new RecordingCanvas();
        draw(Switch.class, appSwitch, canvas);
        check(thumbSwitch.draws == 1 && trackSwitch.draws == 1 && canvas.circles == 1 && canvas.circleX == 24,
                "RTL switch uses styled indicator");
        appSwitch.setChecked(false);
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 0,
                android.view.MotionEvent.ACTION_DOWN, 42, 24, 0));
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 1,
                android.view.MotionEvent.ACTION_MOVE, 4, 24, 0));
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 2,
                android.view.MotionEvent.ACTION_UP, 4, 24, 0));
        check(appSwitch.isChecked() && Switch.class.getName().contentEquals(appSwitch.getAccessibilityClassName()),
                "RTL switch dragging toward the left checks it");
        appSwitch.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_LTR);
        appSwitch.setPadding(20, 0, 0, 0);
        appSwitch.layout(0, 0, 20, 20);
        appSwitch.setChecked(false);
        canvas = new RecordingCanvas();
        draw(Switch.class, appSwitch, canvas);
        check(canvas.circleX == 10 && canvas.circleRadius + canvas.circleStroke / 2 == 10,
                "constrained switch keeps its indicator inside the actual view");
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 0,
                android.view.MotionEvent.ACTION_DOWN, 1, 10, 0));
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 1,
                android.view.MotionEvent.ACTION_MOVE, 19, 10, 0));
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 2,
                android.view.MotionEvent.ACTION_UP, 19, 10, 0));
        check(appSwitch.isChecked(), "constrained switch uses its visible width for dragging");
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 3,
                android.view.MotionEvent.ACTION_DOWN, 19, 10, 0));
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 4,
                android.view.MotionEvent.ACTION_MOVE, 1, 10, 0));
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 5,
                android.view.MotionEvent.ACTION_CANCEL, 1, 10, 0));
        check(appSwitch.isChecked(), "cancelled drag preserves the switch state");
        appSwitch.setEnabled(false);
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 6,
                android.view.MotionEvent.ACTION_DOWN, 19, 10, 0));
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 7,
                android.view.MotionEvent.ACTION_MOVE, 1, 10, 0));
        appSwitch.onTouchEvent(android.view.MotionEvent.obtain(0, 8,
                android.view.MotionEvent.ACTION_UP, 1, 10, 0));
        check(appSwitch.isChecked(), "disabled switch cannot be changed by dragging");

        AppLinearProgress linear = new AppLinearProgress(context);
        TestDrawable linearDrawable = new TestDrawable();
        linear.setProgressDrawable(linearDrawable);
        linear.setProgressTintList(ColorStateList.valueOf(0xff00ff00));
        linear.setIndeterminate(false);
        linear.setProgress(25); linear.setSecondaryProgress(75);
        linear.layout(0, 0, 100, 20);
        canvas = new RecordingCanvas();
        draw(ProgressBar.class, linear, canvas);
        check(canvas.rounds == 3 && linearDrawable.draws == 0
                && linear.getProgress() == 25 && linear.getSecondaryProgress() == 75,
                "linear progress override keeps progress values");
        linear.setLayoutDirection(android.view.View.LAYOUT_DIRECTION_RTL);
        draw(ProgressBar.class, linear, new RecordingCanvas());
        check(linearDrawable.draws == 1, "RTL linear progress keeps original drawing");
        AppOtherProgress other = new AppOtherProgress(context);
        TestDrawable otherDrawable = new TestDrawable();
        other.setProgressDrawable(otherDrawable); other.setIndeterminate(false);
        other.layout(0, 0, 40, 40);
        draw(ProgressBar.class, other, new RecordingCanvas());
        check(otherDrawable.draws == 1, "unknown progress shapes keep original drawing");
        ProgressBar busy = new ProgressBar(context);
        busy.layout(0, 0, 48, 48);
        canvas = new RecordingCanvas();
        canvas.acceptsNative = true;
        draw(ProgressBar.class, busy, canvas);
        check(canvas.nativeCalls == 1 && canvas.nativeKind == megler.Gfx.CONTROL_WIDGET_BUSY
                && canvas.circles == 10, "platform busy records native control and local fallback");
        busy.setIndeterminateDrawable(new TestDrawable());
        canvas = new RecordingCanvas();
        canvas.acceptsNative = true;
        draw(ProgressBar.class, busy, canvas);
        check(canvas.nativeCalls == 0, "custom indeterminate drawable is retained");
        ProgressBar horizontal = new ProgressBar(context, null, android.R.attr.progressBarStyleHorizontal);
        horizontal.setIndeterminate(false);
        horizontal.setProgress(25);
        horizontal.setSecondaryProgress(75);
        horizontal.layout(0, 0, 100, 20);
        canvas = new RecordingCanvas();
        canvas.acceptsNative = true;
        draw(ProgressBar.class, horizontal, canvas);
        check(canvas.nativeCalls == 1 && canvas.nativeKind == megler.Gfx.CONTROL_WIDGET_PROGRESS
                && canvas.rounds == 3 && canvas.nativeValue == 0.25f && canvas.nativeSecondary == 0.75f
                && (canvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) == 0,
                "platform progress records values with original drawing");
        horizontal.setIndeterminate(true);
        canvas = new RecordingCanvas();
        canvas.acceptsNative = true;
        draw(ProgressBar.class, horizontal, canvas);
        check(canvas.nativeKind == megler.Gfx.CONTROL_WIDGET_PROGRESS
                && (canvas.nativeFlags & megler.Gfx.CONTROL_ACTIVE) != 0,
                "horizontal indeterminate progress records native animation");
        canvas = new RecordingCanvas();
        canvas.acceptsNative = true;
        draw(ProgressBar.class, other, canvas);
        check(canvas.nativeCalls == 0, "unknown subclass is not reinterpreted as a platform widget");
        System.out.println("AppCompatVisualOverrideTest passed");
    }
}
