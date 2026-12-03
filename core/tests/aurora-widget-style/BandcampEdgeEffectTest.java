package android.widget;

import android.content.ContextWrapper;
import android.graphics.Canvas;
import android.graphics.Paint;

public final class BandcampEdgeEffectTest {
    private static final class TestContext extends ContextWrapper {
        private final String name;
        TestContext(String name) { super(null); this.name = name; }
        @Override public String getPackageName() { return name; }
    }

    private static final class TestCanvas extends Canvas {
        int ovals;
        @Override public void drawOval(float l, float t, float r, float b, Paint paint) { ovals++; }
    }

    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        TestCanvas canvas = new TestCanvas();
        EdgeEffect bandcamp = new EdgeEffect(new TestContext("com.bandcamp.android"));
        bandcamp.setSize(300, 600);
        check(Math.abs(bandcamp.onPullDistance(0.25f, 0.5f) - 0.25f) < 0.001f, "pull consumed");
        check(Math.abs(bandcamp.getDistance() - 0.25f) < 0.001f, "pull state retained");
        check(bandcamp.draw(canvas) && canvas.ovals == 0, "glow hidden without changing active state");
        bandcamp.onRelease();
        check(bandcamp.getDistance() == 0, "release resets distance");
        Thread.sleep(350);
        check(!bandcamp.draw(canvas) && bandcamp.isFinished(), "release finishes");
        bandcamp.onAbsorb(1000);
        check(bandcamp.draw(canvas) && canvas.ovals == 0, "absorbed glow hidden");

        EdgeEffect other = new EdgeEffect(new TestContext("other.package"));
        other.setSize(300, 600);
        other.onPull(0.25f);
        check(other.draw(canvas) && canvas.ovals == 1, "other apps keep glow");
        System.out.println("BandcampEdgeEffectTest passed");
    }
}
