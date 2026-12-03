package megler;

import android.graphics.Bitmap;
import android.util.Log;
import coil3.BitmapImage;
import coil3.Image;
import coil3.request.ImageRequest;
import coil3.request.SuccessResult;
import com.aurora.gplayapi.data.models.Artwork;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

public final class AuroraStoreIconsTest {
    private static final Method GETTER;
    private static final Constructor<?> RESULT;
    static {
        try {
            GETTER = Artwork.class.getMethod("getUrl");
            RESULT = SuccessResult.class.getConstructor(Image.class, ImageRequest.class,
                    SuccessResult.DataSource.class, SuccessResult.MemoryKey.class, String.class,
                    Boolean.TYPE, Boolean.TYPE);
        } catch (ReflectiveOperationException failure) { throw new ExceptionInInitializerError(failure); }
    }
    private static void check(boolean condition, String message) {
        if (!condition) throw new AssertionError(message);
    }
    private static String url(int type, String value) throws Throwable {
        return (String) Hooks.call(GETTER, new Artwork(type, value));
    }
    private static SuccessResult result(Image image, Object data, SuccessResult.DataSource source) throws Throwable {
        SuccessResult result = new SuccessResult();
        ImageRequest request = new ImageRequest(data);
        SuccessResult.MemoryKey key = new SuccessResult.MemoryKey();
        Hooks.call(RESULT, result, image, request, source, key, "opaque-cache-key", true, true);
        check(result.getRequest() == request && result.getRequest().getData() == data, "request altered");
        check(result.getDataSource() == source && result.getMemoryCacheKey() == key &&
                result.getDiskCacheKey().equals("opaque-cache-key") &&
                result.isSampled() && result.isPlaceholderCached(), "metadata altered");
        return result;
    }
    private static BitmapImage icon() {
        int[] pixels = new int[64 * 64];
        for (int y = 12; y < 52; y++) for (int x = 24; x < 40; x++) pixels[y * 64 + x] = 0xff2868aa;
        Bitmap bitmap = Bitmap.createBitmap(pixels, 64, 64, Bitmap.Config.ARGB_8888);
        bitmap.setDensity(320);
        return new BitmapImage(bitmap, false);
    }

    public static void main(String[] args) throws Throwable {
        String mode = args.length == 0 ? "normal" : args[0];
        ClassLoader loader = AuroraStoreIconsTest.class.getClassLoader();
        if (mode.equals("package")) Native.name = "other.app";
        if (mode.equals("missing")) loader = new ClassLoader(loader) {
            @Override protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
                if (name.equals("coil3.BitmapImage") || name.equals("rh0") || name.equals("jj0"))
                    throw new ClassNotFoundException(name);
                return super.loadClass(name, resolve);
            }
        };
        if (mode.equals("obfuscated")) loader = new ClassLoader(loader) {
            @Override protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
                if (name.equals("coil3.request.SuccessResult") || name.equals("coil3.BitmapImage"))
                    throw new ClassNotFoundException(name);
                return super.loadClass(name, resolve);
            }
        };
        if (mode.equals("current")) loader = new ClassLoader(loader) {
            @Override protected Class<?> loadClass(String name, boolean resolve) throws ClassNotFoundException {
                if (name.equals("com.aurora.gplayapi.data.models.Artwork") ||
                        name.equals("coil3.request.SuccessResult") ||
                        name.equals("coil3.BitmapImage") || name.equals("rh0"))
                    throw new ClassNotFoundException(name);
                return super.loadClass(name, resolve);
            }
        };
        if (mode.equals("rejected")) Hooks.rejected = "getUrl";
        AuroraStoreIcons.install(loader);
        check(Hooks.installed.isEmpty(), "disabled Store icon hook was installed");
        String disabledUrl = new String("disabled");
        BitmapImage disabledIcon = icon();
        check(url(4, disabledUrl) == disabledUrl, "disabled Store icon hook modified URL");
        check(result(disabledIcon, disabledUrl, SuccessResult.DataSource.NETWORK).getImage() == disabledIcon,
                "disabled Store icon hook changed the image");
        AuroraStoreIcons.install(loader, true);
        BitmapImage original = icon();
        if (mode.equals("obfuscated") || mode.equals("current")) {
            check(Hooks.installed.size() == 2, "R8 hooks absent");
            boolean current = mode.equals("current");
            Class<?> request = Class.forName(current ? "nr3" : "jp3"),
                    result = Class.forName(current ? "y08" : "cv7"),
                    wrapper = Class.forName(current ? "jj0" : "rh0");
            Constructor<?> constructor = result.getConstructor(Image.class, request,
                    SuccessResult.DataSource.class, SuccessResult.MemoryKey.class, String.class,
                    Boolean.TYPE, Boolean.TYPE);
            Method getter = current ? com.aurora.gplayapi.model.Artwork.class.getMethod("getUrl") : GETTER;
            Bitmap bitmap = original.getBitmap();
            Object image = wrapper.getConstructor(Bitmap.class).newInstance(bitmap);
            String plain = "same";
            for (boolean marked : new boolean[]{true, false}) {
                Object artwork = current ? new com.aurora.gplayapi.model.Artwork(marked ? 4 : 1, plain)
                        : new Artwork(marked ? 4 : 1, plain);
                Object data = request.getConstructor(Object.class).newInstance(Hooks.call(getter, artwork));
                Object value = result.getConstructor().newInstance();
                Hooks.call(constructor, value, image, data, SuccessResult.DataSource.MEMORY_CACHE,
                        null, null, false, false);
                Object changed = result.getMethod("getImage").invoke(value);
                Bitmap output = (Bitmap) wrapper.getMethod("c").invoke(changed);
                check((output != bitmap) == marked, "R8 provenance substitution");
                check(output.getWidth() == 64 && output.getDensity() == 320, "R8 bitmap metadata");
            }
            System.out.println("Store icon " + mode + " R8 structure test passed");
            return;
        }
        if (!mode.equals("normal")) {
            check(Hooks.installed.isEmpty(), "partial hooks retained");
            check(url(4, "same").equals("same"), "URL changed while inactive");
            check(result(original, "same", SuccessResult.DataSource.NETWORK).getImage() == original, "inactive image changed");
            check(!Log.output.toString().contains("Store icon style: ready"), "partial install reported ready");
            System.out.println("Store icon " + mode + " test passed");
            return;
        }
        check(Hooks.installed.size() == 2, "hook installation incomplete");
        String common = "https://example.invalid/same-image";
        String marked = url(4, common);
        check(marked != common && marked.equals(common), "URL identity/content");
        check(url(1, common) == common && url(2, common) == common && url(5, common) == common,
                "non-icon artwork marked");
        check(result(original, common, SuccessResult.DataSource.NETWORK).getImage() == original, "equal URL incorrectly matched");
        int[] before = original.getBitmap().pixels();
        BitmapImage styled = (BitmapImage) result(original, marked, SuccessResult.DataSource.NETWORK).getImage();
        check(Log.output.toString().contains("Store icon style: opacity levels applied"),
                "opacity levels marker absent");
        check(!Log.output.toString().contains("Store icon style: white elements removed"),
                "white backing marker emitted for transparent icon");
        check(!Log.output.toString().contains("Store icon style: white backing zoomed"),
                "white backing zoom marker emitted for transparent icon");
        check(!Log.output.toString().contains("Store icon style: gradient grouped"),
                "gradient marker emitted for a solid icon");
        check(!Log.output.toString().contains("Store icon style: independent components"),
                "independent components marker emitted for one element");
        check(styled != original && styled.getBitmap() != original.getBitmap(), "source bitmap reused");
        check(!Arrays.equals(before, styled.getBitmap().pixels()), "icon not styled");
        check(Arrays.equals(before, original.getBitmap().pixels()), "Coil cache source modified");
        check(styled.getBitmap().getWidth() == 64 && styled.getBitmap().getHeight() == 64 &&
                styled.getBitmap().getDensity() == 320 && !styled.isShareable(), "bitmap metadata");
        int[] whitePixels = new int[64 * 64];
        Arrays.fill(whitePixels, 0xffffffff);
        for (int y = 16; y < 48; y++) for (int x = 16; x < 48; x++) whitePixels[y * 64 + x] = 0xff2868aa;
        BitmapImage whiteIcon = new BitmapImage(
                Bitmap.createBitmap(whitePixels, 64, 64, Bitmap.Config.ARGB_8888), false);
        result(whiteIcon, marked, SuccessResult.DataSource.NETWORK);
        result(whiteIcon, marked, SuccessResult.DataSource.NETWORK);
        String backingMarker = "Store icon style: white elements removed";
        String logs = Log.output.toString();
        check(logs.indexOf(backingMarker) >= 0 && logs.indexOf(backingMarker) == logs.lastIndexOf(backingMarker),
                "white backing marker absent or repeated");
        check(logs.contains("Store icon style: white backing zoomed"), "white backing zoom marker absent");
        int[] gradient = new int[64 * 64];
        for (int y = 8; y < 56; y++) for (int x = 5; x < 58; x++) {
            int offset = (x - 5) * 3;
            gradient[y * 64 + x] = 0xff000000 | ((30 + offset) << 16) | (30 << 8) | (200 - offset);
        }
        BitmapImage gradientIcon = new BitmapImage(
                Bitmap.createBitmap(gradient, 64, 64, Bitmap.Config.ARGB_8888), false);
        result(gradientIcon, marked, SuccessResult.DataSource.NETWORK);
        result(gradientIcon, marked, SuccessResult.DataSource.NETWORK);
        String gradientMarker = "Store icon style: gradient grouped";
        logs = Log.output.toString();
        check(logs.indexOf(gradientMarker) >= 0 && logs.indexOf(gradientMarker) == logs.lastIndexOf(gradientMarker),
                "gradient marker absent or repeated");
        int[] separate = new int[64 * 64];
        for (int y = 12; y < 52; y++) for (int x = 8; x < 24; x++)
            separate[y * 64 + x] = 0xff2868aa;
        for (int y = 12; y < 52; y++) for (int x = 40; x < 56; x++)
            separate[y * 64 + x] = 0xffc84040;
        BitmapImage separateIcon = new BitmapImage(
                Bitmap.createBitmap(separate, 64, 64, Bitmap.Config.ARGB_8888), false);
        result(separateIcon, marked, SuccessResult.DataSource.NETWORK);
        result(separateIcon, marked, SuccessResult.DataSource.NETWORK);
        String independentMarker = "Store icon style: independent components";
        logs = Log.output.toString();
        check(logs.indexOf(independentMarker) >= 0 && logs.indexOf(independentMarker) == logs.lastIndexOf(independentMarker),
                "independent components marker absent or repeated");
        for (SuccessResult.DataSource source : SuccessResult.DataSource.values()) {
            BitmapImage cached = (BitmapImage) result(original, marked, source).getImage();
            check(cached.getBitmap() == styled.getBitmap(), "decoded bitmap restyled per hit");
            check(result(original, new String(marked), source).getImage() == original, "equal cache URL contaminated");
        }
        BitmapImage repeated = (BitmapImage) result(styled, marked, SuccessResult.DataSource.MEMORY_CACHE).getImage();
        check(repeated.getBitmap() == styled.getBitmap(), "success result copy styled twice");
        original.getBitmap().setPixel(32, 32, 0xffeeeeee);
        BitmapImage regenerated = (BitmapImage) result(original, marked, SuccessResult.DataSource.MEMORY_CACHE).getImage();
        check(regenerated.getBitmap() != styled.getBitmap(), "mutable bitmap cache not invalidated");
        for (int i = 0; i < 70; i++) result(icon(), marked, SuccessResult.DataSource.NETWORK);
        BitmapImage afterEviction = (BitmapImage) result(styled, marked, SuccessResult.DataSource.MEMORY_CACHE).getImage();
        check(afterEviction.getBitmap() == styled.getBitmap(), "old output styled twice after cache eviction");
        BitmapImage unreadable = icon();
        unreadable.getBitmap().unreadable = true;
        check(result(unreadable, marked, SuccessResult.DataSource.DISK).getImage() == unreadable, "failure did not retain original");
        BitmapImage oversized = new BitmapImage(Bitmap.createBitmap(new int[513], 513, 1, Bitmap.Config.ARGB_8888), true);
        check(result(oversized, marked, SuccessResult.DataSource.NETWORK).getImage() == oversized, "oversized bitmap styled");
        Image nonBitmap = new Image() {};
        check(result(nonBitmap, marked, SuccessResult.DataSource.NETWORK).getImage() == nonBitmap, "non-bitmap image changed");
        Artwork throwing = new Artwork(4, common);
        throwing.reject = true;
        try {
            Hooks.call(GETTER, throwing);
            throw new AssertionError("getter exception lost");
        } catch (IllegalStateException expected) { check(expected.getMessage().equals("original getter failure"), "getter cause changed"); }
        SuccessResult.reject = true;
        try {
            result(original, marked, SuccessResult.DataSource.NETWORK);
            throw new AssertionError("constructor exception lost");
        } catch (IllegalArgumentException expected) {
            check(expected.getMessage().equals("original constructor failure"), "constructor cause changed");
        } finally { SuccessResult.reject = false; }
        AtomicReference<Throwable> failure = new AtomicReference<>();
        BitmapImage shared = icon();
        shared.getBitmap().pixelReadStarted = new CountDownLatch(2);
        shared.getBitmap().continuePixelRead = new CountDownLatch(1);
        AtomicReference<Bitmap> firstConcurrent = new AtomicReference<>();
        AtomicReference<Bitmap> secondConcurrent = new AtomicReference<>();
        Thread first = new Thread(() -> {
            try {
                firstConcurrent.set(((BitmapImage) result(shared, marked,
                        SuccessResult.DataSource.NETWORK).getImage()).getBitmap());
            } catch (Throwable problem) { failure.compareAndSet(null, problem); }
        });
        Thread second = new Thread(() -> {
            try {
                secondConcurrent.set(((BitmapImage) result(shared, marked,
                        SuccessResult.DataSource.NETWORK).getImage()).getBitmap());
            } catch (Throwable problem) { failure.compareAndSet(null, problem); }
        });
        first.start();
        second.start();
        boolean concurrentReads = shared.getBitmap().pixelReadStarted.await(3, TimeUnit.SECONDS);
        AtomicReference<String> taggedDuringRender = new AtomicReference<>();
        Thread marker = new Thread(() -> {
            try { taggedDuringRender.set(url(4, common)); }
            catch (Throwable problem) { failure.compareAndSet(null, problem); }
        });
        marker.start();
        marker.join(3000);
        boolean markerFinished = !marker.isAlive();
        shared.getBitmap().continuePixelRead.countDown();
        first.join(5000);
        second.join(5000);
        marker.join(5000);
        if (failure.get() != null) throw new AssertionError("parallel rendering", failure.get());
        check(concurrentReads, "bitmap reads were serialized");
        check(markerFinished && taggedDuringRender.get() != null, "URL marking blocked on rendering");
        check(firstConcurrent.get() != null && firstConcurrent.get() == secondConcurrent.get(),
                "parallel results did not reuse the published cached bitmap");

        BitmapImage changing = icon();
        changing.getBitmap().pixelReadStarted = new CountDownLatch(1);
        changing.getBitmap().continuePixelRead = new CountDownLatch(1);
        AtomicReference<Bitmap> inFlight = new AtomicReference<>();
        Thread renderer = new Thread(() -> {
            try {
                inFlight.set(((BitmapImage) result(changing, marked,
                        SuccessResult.DataSource.NETWORK).getImage()).getBitmap());
            } catch (Throwable problem) { failure.compareAndSet(null, problem); }
        });
        renderer.start();
        boolean readStarted = changing.getBitmap().pixelReadStarted.await(3, TimeUnit.SECONDS);
        changing.getBitmap().setPixel(32, 32, 0xffeeeeee);
        changing.getBitmap().continuePixelRead.countDown();
        renderer.join(5000);
        if (failure.get() != null) throw new AssertionError("changing bitmap", failure.get());
        check(readStarted && inFlight.get() != null, "bitmap render did not finish");
        Bitmap changed = ((BitmapImage) result(changing, marked,
                SuccessResult.DataSource.NETWORK).getImage()).getBitmap();
        check(changed != inFlight.get(), "bitmap changed during render was cached under its new generation");

        ArrayList<Thread> threads = new ArrayList<>();
        for (int n = 0; n < 8; n++) {
            Thread thread = new Thread(() -> {
                try {
                    for (int i = 0; i < 50; i++) {
                        String tagged = url(4, common);
                        check(result(original, tagged, SuccessResult.DataSource.MEMORY_CACHE).getImage() != original, "concurrent icon lost");
                        check(result(original, url(1, common), SuccessResult.DataSource.MEMORY_CACHE).getImage() == original, "concurrent screenshot styled");
                    }
                } catch (Throwable problem) { failure.compareAndSet(null, problem); }
            });
            threads.add(thread); thread.start();
        }
        for (Thread thread : threads) thread.join();
        if (failure.get() != null) throw new AssertionError("concurrent requests", failure.get());
        check(Log.output.toString().contains("Store icon style: rendered") &&
                Log.output.toString().contains("Store icon style: original retained"), "diagnostics absent");
        check(!Log.output.toString().contains(common) && !Log.output.toString().contains("opaque-cache-key"), "URL/cache key leaked");
        System.out.println("Store icon provenance, cache, concurrency and failure tests passed");
    }
}
