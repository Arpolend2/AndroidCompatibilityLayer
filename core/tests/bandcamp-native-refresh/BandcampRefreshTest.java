import android.content.ContextWrapper;
import android.graphics.Canvas;
import androidx.swiperefreshlayout.widget.SwipeRefreshLayout;

public final class BandcampRefreshTest {
    private static final class TestContext extends ContextWrapper {
        private final String packageName;
        TestContext(String packageName) { super(null); this.packageName = packageName; }
        @Override public String getPackageName() { return packageName; }
    }

    private static final class TestCanvas extends Canvas {
        boolean accepts = true;
        int markers, ends, lastFlags;
        float lastAlpha;
        @Override public boolean beginAuroraNativeFallback(int kind, float l, float t, float w, float h,
                                                           float value, float secondary, int flags, int color) {
            if (!accepts) return false;
            if (kind != 10 || w != 40 || h != 40) throw new AssertionError("incorrect marker");
            markers++;
            lastFlags = flags;
            lastAlpha = secondary;
            return true;
        }
        @Override public void endAuroraNativeFallback() { ends++; }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        TestContext context = new TestContext("com.bandcamp.android");
        z4.a indicator = new z4.a(context);
        z4.b drawable = new z4.b();
        indicator.setImageDrawable(drawable);
        indicator.layout(0, 0, 40, 40);
        SwipeRefreshLayout parent = new SwipeRefreshLayout(context);
        parent.addView(indicator);
        TestCanvas canvas = new TestCanvas();
        indicator.setVisibility(android.view.View.GONE);
        indicator.draw(canvas);
        check(canvas.markers == 0 && canvas.ends == 0, "hidden indicator does not create marker");
        indicator.setVisibility(android.view.View.VISIBLE);
        drawable.setAlpha(128);
        int draws = drawable.draws;
        indicator.draw(canvas);
        check(drawable.draws == draws + 1 && canvas.markers == 1 && canvas.ends == 1 &&
              (canvas.lastFlags & megler.Gfx.CONTROL_ACTIVE) == 0 &&
              Math.abs(canvas.lastAlpha - 128f / 255f) < 0.0001f, "pull records fallback and alpha");
        drawable.start();
        indicator.draw(canvas);
        check(drawable.draws == draws + 2 && canvas.markers == 2 && canvas.ends == 2 &&
              (canvas.lastFlags & megler.Gfx.CONTROL_ACTIVE) != 0, "refresh records active fallback");
        canvas.accepts = false;
        indicator.draw(canvas);
        check(drawable.draws == draws + 3 && canvas.markers == 2 && canvas.ends == 2, "unavailable recording keeps Android drawable");
        canvas.accepts = true;
        drawable.stop();
        indicator.setVisibility(android.view.View.GONE);
        indicator.draw(canvas);
        check(canvas.markers == 2 && canvas.ends == 2, "cancelled refresh does not create marker");
        TestContext otherContext = new TestContext("other.package");
        z4.a other = new z4.a(otherContext);
        z4.b otherDrawable = new z4.b();
        other.setImageDrawable(otherDrawable);
        other.layout(0, 0, 40, 40);
        new SwipeRefreshLayout(otherContext).addView(other);
        otherDrawable.start();
        other.draw(canvas);
        check(otherDrawable.draws == 1 && canvas.markers == 2, "other packages keep original");
        z4.a orphan = new z4.a(context);
        z4.b orphanDrawable = new z4.b();
        orphan.setImageDrawable(orphanDrawable);
        orphan.layout(0, 0, 40, 40);
        orphanDrawable.start();
        orphan.draw(canvas);
        check(orphanDrawable.draws == 1 && canvas.markers == 2, "missing parent keeps original");
        System.out.println("BandcampRefreshTest passed");
    }
}
