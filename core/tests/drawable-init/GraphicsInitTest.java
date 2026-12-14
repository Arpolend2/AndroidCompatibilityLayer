import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PathMeasure;
import android.graphics.PorterDuff;
import android.graphics.Rect;
import android.graphics.Region;
import android.graphics.Shader;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.content.res.Resources;
import android.util.AttributeSet;
import android.view.Gravity;
import java.io.IOException;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

public final class GraphicsInitTest {
    private static final class Derived extends ColorDrawable {
        private final Paint initialized = new Paint();
        int calls;
        @Override public void setColor(int color) {
            if (initialized == null) throw new AssertionError("constructor called virtual setColor");
            super.setColor(color);
            calls++;
        }
    }

    private static void copies() {
        Paint brush = new Paint(Paint.ANTI_ALIAS_FLAG);
        brush.setColor(0xff102030);
        Paint copy = new Paint(brush) {
            @Override public void set(Paint value) { throw new AssertionError("Paint called set"); }
            @Override public void setFlags(int flags) { throw new AssertionError("Paint called setFlags"); }
        };
        if (!copy.isAntiAlias() || copy.getColor() != brush.getColor()) throw new AssertionError("Paint lost copy state");
        copy.reset();
        if (copy.isAntiAlias() || copy.getColor() != 0xff000000) throw new AssertionError("Paint reset lost defaults");

        Matrix scale = new Matrix();
        scale.setScale(2, 3);
        Matrix matrix = new Matrix(scale) {
            @Override public void set(Matrix value) { throw new AssertionError("Matrix called set"); }
        };
        float[] point = { 1, 2 };
        matrix.mapPoints(point);
        if (point[0] != 2 || point[1] != 6) throw new AssertionError("Matrix lost its transform");

        Path source = new Path();
        source.lineTo(3, 5);
        Path path = new Path(source) {
            @Override public void set(Path value) { throw new AssertionError("Path called set"); }
        };
        source.reset();
        if (path.isEmpty()) throw new AssertionError("Path did not copy commands");
        PathMeasure measure = new PathMeasure(null, false) {
            @Override public void setPath(Path value, boolean closed) { throw new AssertionError("PathMeasure called setPath"); }
        };
        if (measure.getLength() != 0) throw new AssertionError("empty PathMeasure reported length");
        Region region = new Region(new Rect(1, 2, 4, 6)) {
            @Override public boolean set(Rect value) { throw new AssertionError("Region called set"); }
            @Override public boolean set(int l, int t, int r, int b) { throw new AssertionError("Region called set coordinates"); }
        };
        if (!region.contains(1, 2) || region.contains(4, 3)) throw new AssertionError("Region lost its bounds");
    }

    private static void drawableContainers(Drawable child) {
        Canvas canvas = new Canvas((Bitmap) null) {
            @Override public void setBitmap(Bitmap bitmap) { throw new AssertionError("Canvas called setBitmap"); }
        };
        canvas.meglerRelease();
        int[] colors = { 0xff112233, 0xff445566 };
        GradientDrawable gradient = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, colors) {
            @Override public void setColors(int[] color) { throw new AssertionError("GradientDrawable called setColors"); }
            @Override public void invalidateSelf() { throw new AssertionError("GradientDrawable invalidated during initialization"); }
        };
        if (!java.util.Arrays.equals(colors, gradient.getColors())) throw new AssertionError("GradientDrawable lost colors");
        LayerDrawable layers = new LayerDrawable(new Drawable[] { child }) {
            @Override public int addLayer(Drawable drawable) { throw new AssertionError("LayerDrawable called addLayer"); }
        };
        if (layers.getNumberOfLayers() != 1 || layers.getDrawable(0) != child || child.getCallback() != layers)
            throw new AssertionError("LayerDrawable lost its child or callback");
    }

    private static void drawableState() throws Exception {
        java.lang.reflect.Constructor<Bitmap> ctor =
                Bitmap.class.getDeclaredConstructor(long.class, int.class, int.class, Bitmap.Config.class, boolean.class);
        ctor.setAccessible(true);
        Bitmap bitmap = ctor.newInstance(0L, 6, 8, Bitmap.Config.ARGB_8888, false);
        bitmap.setDensity(160);
        BitmapDrawable source = new BitmapDrawable(null, bitmap);
        source.setGravity(Gravity.BOTTOM);
        source.setTargetDensity(320);
        source.setAlpha(77);
        source.setTileModeXY(Shader.TileMode.REPEAT, Shader.TileMode.MIRROR);
        source.setFilterBitmap(false);
        source.setAntiAlias(true);
        source.setTint(0xff202030);
        source.setTintMode(PorterDuff.Mode.SCREEN);
        Drawable.ConstantState state = source.getConstantState();
        source.setAlpha(10);
        source.setGravity(Gravity.TOP);
        BitmapDrawable copy = (BitmapDrawable) state.newDrawable();
        if (copy.getBitmap() != bitmap || copy.getIntrinsicHeight() != 16 || copy.getGravity() != Gravity.BOTTOM
                || copy.getAlpha() != 77 || copy.getTileModeX() != Shader.TileMode.REPEAT || copy.getTileModeY() != Shader.TileMode.MIRROR
                || copy.isFilterBitmap() || !copy.hasAntiAlias() || !copy.getPaint().isDither()
                || copy.meglerTintList().getDefaultColor() != 0xff202030 || copy.meglerTintMode() != PorterDuff.Mode.SCREEN)
            throw new AssertionError("BitmapDrawable failed to snapshot its drawing state");

        GradientDrawable gradient = new GradientDrawable();
        gradient.setTint(0xff304050);
        gradient.setTintMode(PorterDuff.Mode.MULTIPLY);
        state = gradient.getConstantState();
        gradient.setTint(0);
        Drawable other = state.newDrawable();
        if (other.meglerTintList().getDefaultColor() != 0xff304050 || other.meglerTintMode() != PorterDuff.Mode.MULTIPLY)
            throw new AssertionError("GradientDrawable failed to snapshot tint");
    }

    private static void inflationDispatch() throws Exception {
        int[] calls = new int[2];
        ColorDrawable drawable = new ColorDrawable() {
            @Override public void inflate(Resources r, XmlPullParser p, AttributeSet a) throws XmlPullParserException, IOException {
                calls[0]++;
                super.inflate(r, p, a);
            }
            @Override public void inflate(Resources r, XmlPullParser p, AttributeSet a, Resources.Theme t) throws XmlPullParserException, IOException {
                calls[1]++;
                super.inflate(r, p, a, t);
            }
        };
        drawable.inflate(null, null, null);
        drawable.inflate(null, null, null, null);
        if (calls[0] != 1 || calls[1] != 2) throw new AssertionError("Drawable inflation dispatched in the wrong direction");
    }

    public static final class XmlDrawable extends ColorDrawable {}

    private static void innerXml() throws Exception {
        int[] event = { XmlPullParser.START_TAG };
        XmlPullParser parser = (XmlPullParser) java.lang.reflect.Proxy.newProxyInstance(
                GraphicsInitTest.class.getClassLoader(), new Class<?>[] { XmlPullParser.class, AttributeSet.class },
                (proxy, method, args) -> {
                    switch (method.getName()) {
                        case "getEventType": return event[0];
                        case "getDepth": return 2;
                        case "getName": return "drawable";
                        case "getPositionDescription": return "test child";
                        case "getLineNumber": case "getColumnNumber": return 1;
                        case "getAttributeValue": return XmlDrawable.class.getName();
                        case "next":
                            if (event[0] != XmlPullParser.START_TAG) throw new AssertionError("advanced past child");
                            return event[0] = XmlPullParser.END_TAG;
                        default: throw new AssertionError(method.getName());
                    }
                });
        if (!(Drawable.createFromXmlInner(null, parser, (AttributeSet) parser) instanceof XmlDrawable)
                || parser.getEventType() != XmlPullParser.END_TAG)
            throw new AssertionError("inner inflate skipped or failed to consume the current tag");
        try {
            Drawable.createFromXmlInner(null, parser, (AttributeSet) parser, null);
            throw new AssertionError("inner inflate accepted an end tag");
        } catch (XmlPullParserException expected) {}
        if (Drawable.parseTintMode(15, PorterDuff.Mode.SRC_IN) != PorterDuff.Mode.SCREEN
                || Drawable.parseTintMode(-1, PorterDuff.Mode.SRC_IN) != PorterDuff.Mode.SRC_IN)
            throw new AssertionError("drawable tint mode mapping");
    }

    public static void main(String[] args) throws Exception {
        Derived drawable = new Derived();
        if (drawable.getColor() != 0 || drawable.calls != 0) throw new AssertionError("wrong default state");
        drawable.setColor(0xff102030);
        if (drawable.getColor() != 0xff102030 || drawable.calls != 1
                || new ColorDrawable(0x80112233).getAlpha() != 0x80)
            throw new AssertionError("explicit colors changed");
        copies();
        drawableContainers(drawable);
        drawableState();
        inflationDispatch();
        innerXml();
        System.out.println("Graphics constructor dispatch, drawable state copies and themed inflation dispatch passed");
    }
}
