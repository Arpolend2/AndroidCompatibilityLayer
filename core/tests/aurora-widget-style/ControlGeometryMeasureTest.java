package android.content.res;

import android.content.Context;
import android.view.MotionEvent;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.RadioButton;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.ToggleButton;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;

public final class ControlGeometryMeasureTest {
    private static final class AppButton extends Button { AppButton(Context context) { super(context); } }
    private static final class AppEditText extends EditText { AppEditText(Context context) { super(context); } }

    private static Context context(float density) throws Exception {
        Class<?> resourcesClass = Class.forName("android.content.res.SwitchPlatformStyleTest$FakeResources");
        Constructor<?> resourcesConstructor = resourcesClass.getDeclaredConstructor();
        resourcesConstructor.setAccessible(true);
        Resources resources = (Resources) resourcesConstructor.newInstance();
        resources.getDisplayMetrics().density = density;
        Class<?> contextClass = Class.forName("android.content.res.SwitchPlatformStyleTest$FakeContext");
        Constructor<?> contextConstructor = contextClass.getDeclaredConstructor(resourcesClass);
        contextConstructor.setAccessible(true);
        return (Context) contextConstructor.newInstance(resources);
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static int spec(int size, int mode) { return View.MeasureSpec.makeMeasureSpec(size, mode); }

    private static void checkHeight(TextView control, int expected, String name) {
        control.setText("OK");
        int width = spec(120, View.MeasureSpec.EXACTLY);
        control.measure(width, spec(0, View.MeasureSpec.UNSPECIFIED));
        check(control.getMeasuredHeight() == expected, name + " minimum height");
        control.measure(width, spec(40, View.MeasureSpec.AT_MOST));
        check(control.getMeasuredHeight() == 40, name + " respects maximum height");
        control.measure(width, spec(20, View.MeasureSpec.EXACTLY));
        check(control.getMeasuredHeight() == 20, name + " respects exact height");
    }

    public static void main(String[] args) throws Exception {
        android.os.Looper.prepareMainLooper();
        Context context = context(1);
        Button button = new Button(context);
        checkHeight(button, 48, "button");
        checkHeight(new AppButton(context), 48, "button subclass");
        checkHeight(new ToggleButton(context), 48, "toggle");
        checkHeight(new CheckBox(context), 48, "checkbox");
        checkHeight(new RadioButton(context), 48, "radio");
        checkHeight(new Switch(context), 48, "switch");
        checkHeight(new EditText(context), 48, "edit text");
        checkHeight(new AppEditText(context), 48, "edit text subclass");

        button.setText("one\ntwo\nthree\nfour");
        button.measure(spec(120, View.MeasureSpec.EXACTLY), spec(0, View.MeasureSpec.UNSPECIFIED));
        check(button.getMeasuredHeight() >= 64, "content taller than the minimum is not clipped");
        Button dense = new Button(context(2));
        dense.setText("OK");
        dense.measure(spec(240, View.MeasureSpec.EXACTLY), spec(0, View.MeasureSpec.UNSPECIFIED));
        check(dense.getMeasuredHeight() == 96, "minimum height scales with density");

        Button clickable = new Button(context);
        clickable.setText("OK");
        int[] clicks = { 0 };
        clickable.setOnClickListener(v -> clicks[0]++);
        clickable.measure(spec(120, View.MeasureSpec.EXACTLY), spec(0, View.MeasureSpec.UNSPECIFIED));
        clickable.layout(0, 0, 120, clickable.getMeasuredHeight());
        check(clickable.dispatchTouchEvent(MotionEvent.obtain(0, 0, MotionEvent.ACTION_DOWN, 60, 47, 0))
                && clickable.isPressed(), "expanded area accepts touch down");
        clickable.dispatchTouchEvent(MotionEvent.obtain(0, 1, MotionEvent.ACTION_UP, 60, 47, 0));
        boolean[] flushed = { false };
        new android.os.Handler(android.os.Looper.myLooper()).post(() -> flushed[0] = true);
        Method next = android.os.MessageQueue.class.getDeclaredMethod("next", boolean.class);
        next.setAccessible(true);
        while (!flushed[0]) {
            android.os.Message message = (android.os.Message) next.invoke(android.os.Looper.myQueue(), false);
            message.getTarget().dispatchMessage(message);
        }
        check(clicks[0] == 1, "expanded area accepts clicks");
        System.out.println("ControlGeometryMeasureTest passed");
    }
}
