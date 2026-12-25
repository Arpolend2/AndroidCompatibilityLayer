package megler;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import android.content.ContextWrapper;
import android.view.View;

public final class ViewRootTraceViewsTest {
    private static final class CountingView extends View {
        int visits;
        CountingView() { super(new ContextWrapper(null)); }
        @Override public int getVisibility() { visits++; return super.getVisibility(); }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Field requested = ViewRoot.class.getDeclaredField("sDump");
        requested.setAccessible(true);

        Native.traceViewsFlag = false;
        Native.diagnosticCapture = true;
        requested.set(null, null);
        check(!ViewRoot.traceViews(), "capture alone does not enable tracing");

        Native.traceViewsFlag = true;
        Native.diagnosticCapture = false;
        requested.set(null, null);
        check(!ViewRoot.traceViews(), "disabled capture suppresses tracing");
        Method dump = ViewRoot.class.getDeclaredMethod("dump", View.class, int.class);
        dump.setAccessible(true);
        CountingView view = new CountingView();
        int visits = view.visits;
        dump.invoke(null, view, 0);
        check(view.visits == visits, "disabled capture does not traverse the view");
        Native.diagnosticCapture = true;
        check(ViewRoot.traceViews(), "enabling capture starts tracing without a restart");
        dump.invoke(null, view, 0);
        check(view.visits > visits, "enabled capture visits the view");
        Native.diagnosticCapture = false;
        check(!ViewRoot.traceViews(), "pausing or disabling capture stops tracing");
        visits = view.visits;
        dump.invoke(null, view, 0);
        check(view.visits == visits, "disabling capture stops traversal immediately");
        Native.diagnosticCapture = true;
        check(ViewRoot.traceViews(), "resuming capture restarts tracing");
        System.out.println("ViewRootTraceViewsTest passed");
    }
}
