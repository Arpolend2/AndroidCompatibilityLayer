package megler;

import android.graphics.Bitmap;
import android.util.Log;
import java.lang.ref.ReferenceQueue;
import java.lang.ref.WeakReference;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Member;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.WeakHashMap;

final class AuroraStoreIcons {
    private static final boolean ENABLED = false;
    private static final int MAX_TAGS = 4096;
    private static final int MAX_BITMAPS = 64;
    private static final ReferenceQueue<String> expired = new ReferenceQueue<>();
    private static final LinkedHashMap<UrlIdentity, Boolean> urls = new LinkedHashMap<>();
    private static final Object bitmapLock = new Object();
    private static final WeakHashMap<Bitmap, CachedBitmap> bitmaps = new WeakHashMap<>();
    private static final WeakHashMap<Bitmap, Boolean> outputs = new WeakHashMap<>();
    private static volatile boolean active;
    private static boolean renderedLogged, skippedLogged, whiteBackingLogged, opacityLevelsLogged, whiteZoomLogged,
            gradientLogged, independentComponentsLogged;

    private final boolean artwork;
    private final Schema schema;
    private Method original;

    private AuroraStoreIcons(boolean artwork, Schema schema) {
        this.artwork = artwork;
        this.schema = schema;
    }

    private static final class UrlIdentity extends WeakReference<String> {
        private final int hash;
        UrlIdentity(String value, boolean stored) {
            super(value, stored ? expired : null);
            hash = System.identityHashCode(value);
        }
        @Override public int hashCode() { return hash; }
        @Override public boolean equals(Object other) {
            if (this == other) return true;
            String value = get();
            return value != null && other instanceof UrlIdentity &&
                    value == ((UrlIdentity) other).get();
        }
    }

    private static final class CachedBitmap {
        final int generation;
        final WeakReference<Bitmap> output;
        CachedBitmap(int generation, Bitmap output) {
            this.generation = generation;
            this.output = new WeakReference<>(output);
        }
    }

    private static final class Schema {
        final Method url;
        final Field type, data, bitmap, shareable;
        final Constructor<?> success, bitmapImage;

        Schema(ClassLoader loader, Class<?> model, String resultName, String wrapperName)
                throws ReflectiveOperationException {
            url = model.getDeclaredMethod("getUrl");
            type = field(model, "type", Integer.TYPE);
            if (Modifier.isStatic(url.getModifiers()) || url.getReturnType() != String.class)
                throw new NoSuchMethodException("Artwork URL");
            Class<?> result = Class.forName(resultName, false, loader);
            Field request = result.getDeclaredField("request");
            Class<?> requestClass = request.getType();
            data = field(requestClass, "data", Object.class);
            field(requestClass, "context", android.content.Context.class);
            field(requestClass, "memoryCacheKeyExtras", Map.class);
            Field image = result.getDeclaredField("image");
            field(result, "isSampled", Boolean.TYPE);
            field(result, "isPlaceholderCached", Boolean.TYPE);
            field(result, "diskCacheKey", String.class);
            Class<?> source = result.getDeclaredField("dataSource").getType();
            if (!source.isEnum() || Modifier.isStatic(request.getModifiers()) ||
                    Modifier.isStatic(image.getModifiers()))
                throw new NoSuchFieldException("Coil result structure");
            success = result.getDeclaredConstructor(image.getType(), requestClass, source,
                    result.getDeclaredField("memoryCacheKey").getType(), String.class,
                    Boolean.TYPE, Boolean.TYPE);
            Class<?> wrapper = Class.forName(wrapperName, false, loader);
            if (!image.getType().isAssignableFrom(wrapper))
                throw new NoSuchFieldException("Coil bitmap image");
            bitmap = field(wrapper, "bitmap", Bitmap.class);
            shareable = field(wrapper, "shareable", Boolean.TYPE);
            Constructor<?> constructor;
            try {
                constructor = wrapper.getDeclaredConstructor(Bitmap.class, Boolean.TYPE);
            } catch (NoSuchMethodException absent) {
                constructor = wrapper.getDeclaredConstructor(Bitmap.class);
            }
            bitmapImage = constructor;
            bitmapImage.setAccessible(true);
            success.setAccessible(true);
            url.setAccessible(true);
        }
    }

    private static Class<?> find(ClassLoader loader, String canonical, String alternative)
            throws ClassNotFoundException {
        try {
            return Class.forName(canonical, false, loader);
        } catch (ClassNotFoundException absent) {
            return Class.forName(alternative, false, loader);
        }
    }

    private static Schema schema(ClassLoader loader) throws ReflectiveOperationException {
        Class<?> model = find(loader, "com.aurora.gplayapi.data.models.Artwork",
                "com.aurora.gplayapi.model.Artwork");
        ReflectiveOperationException failure = null;
        for (String[] names : new String[][]{
                {"coil3.request.SuccessResult", "coil3.BitmapImage"},
                {"cv7", "rh0"},
                {"y08", "jj0"}}) {
            try {
                return new Schema(loader, model, names[0], names[1]);
            } catch (ReflectiveOperationException incompatible) {
                failure = incompatible;
            }
        }
        throw failure;
    }

    private static Field field(Class<?> owner, String name, Class<?> type)
            throws ReflectiveOperationException {
        Field field = owner.getDeclaredField(name);
        if (field.getType() != type || Modifier.isStatic(field.getModifiers()))
            throw new NoSuchFieldException(name);
        field.setAccessible(true);
        return field;
    }

    static void install(ClassLoader loader) {
        install(loader, ENABLED);
    }

    static synchronized void install(ClassLoader loader, boolean enabled) {
        if (!enabled) return;
        if (!"com.aurora.store".equals(Native.packageName()) || active) return;
        Member resultHook = null, urlHook = null;
        try {
            Schema schema = schema(loader);
            Method callback = AuroraStoreIcons.class.getDeclaredMethod("callback", Object[].class);
            AuroraStoreIcons result = new AuroraStoreIcons(false, schema);
            resultHook = schema.success;
            result.original = Hooks.hook0(result, resultHook, callback);
            if (result.original == null) throw new IllegalStateException("result hook");
            result.original.setAccessible(true);
            AuroraStoreIcons getter = new AuroraStoreIcons(true, schema);
            urlHook = schema.url;
            getter.original = Hooks.hook0(getter, urlHook, callback);
            if (getter.original == null) throw new IllegalStateException("URL hook");
            getter.original.setAccessible(true);
            active = true;
            Log.i("Megler", "Store icon style: ready");
        } catch (ReflectiveOperationException | RuntimeException | LinkageError failure) {
            active = false;
            if (urlHook != null && !Hooks.unhook0(urlHook))
                Log.e("Megler", "Store icon style: URL hook cleanup failed");
            if (resultHook != null && !Hooks.unhook0(resultHook))
                Log.e("Megler", "Store icon style: result hook cleanup failed");
            Log.w("Megler", "Store icon style: unavailable (" + failure.getClass().getSimpleName() + ")");
        }
    }

    Object callback(Object[] arguments) throws Throwable {
        Object receiver = arguments[0];
        Object[] parameters = new Object[arguments.length - 1];
        System.arraycopy(arguments, 1, parameters, 0, parameters.length);
        boolean changed = false;
        if (!artwork && active) {
            try {
                Object data = schema.data.get(parameters[1]);
                if (data instanceof String && tagged((String) data) &&
                        schema.bitmap.getDeclaringClass().isInstance(parameters[0])) {
                    Object image = parameters[0];
                    Bitmap source = (Bitmap) schema.bitmap.get(image);
                    Bitmap styled = styled(source);
                    boolean shareable = schema.shareable.getBoolean(image);
                    // A private output wrapper, never the bitmap or wrapper held by Coil's cache.
                    parameters[0] = schema.bitmapImage.getParameterTypes().length == 2 ?
                            schema.bitmapImage.newInstance(styled, shareable) :
                            schema.bitmapImage.newInstance(styled);
                    changed = true;
                }
            } catch (ReflectiveOperationException | RuntimeException | LinkageError | OutOfMemoryError failure) {
                skipped(failure.getClass().getSimpleName());
            }
        }
        Object result;
        try {
            result = original.invoke(receiver, parameters);
        } catch (InvocationTargetException failure) {
            throw failure.getCause();
        }
        if (changed) rendered();
        if (artwork && active && result instanceof String) {
            try {
                if (schema.type.getInt(receiver) == 4) {
                    // Preserve URL content, but carry provenance by this particular String's identity.
                    String tagged = new String((String) result);
                    tag(tagged);
                    return tagged;
                }
            } catch (ReflectiveOperationException | RuntimeException | OutOfMemoryError failure) {
                skipped(failure.getClass().getSimpleName());
            }
        }
        return result;
    }

    private static void reap() {
        UrlIdentity key;
        while ((key = (UrlIdentity) expired.poll()) != null) urls.remove(key);
    }

    private static synchronized void tag(String value) {
        reap();
        if (urls.size() >= MAX_TAGS) {
            urls.remove(urls.keySet().iterator().next());
            skipped("tag capacity");
        }
        urls.put(new UrlIdentity(value, true), Boolean.TRUE);
    }

    private static synchronized boolean tagged(String value) {
        reap();
        return urls.containsKey(new UrlIdentity(value, false));
    }

    private static Bitmap styled(Bitmap source) {
        if (source == null || source.isRecycled()) throw new IllegalArgumentException("bitmap");
        int generation;
        synchronized (bitmapLock) {
            if (outputs.containsKey(source)) return source;
            generation = source.getGenerationId();
            Bitmap cached = cached(source, generation);
            if (cached != null) return cached;
        }
        int width = source.getWidth(), height = source.getHeight();
        if (width <= 0 || height <= 0 || width > 512 || height > 512)
            throw new IllegalArgumentException("icon dimensions");
        int[] pixels = new int[width * height];
        source.getPixels(pixels, 0, width, 0, 0, width, height);
        int[] rendered = AuroraIconPixels.render(pixels, width, height, AuroraStoreIcons::whiteBackingRemoved,
                AuroraStoreIcons::whiteBackingZoomed, AuroraStoreIcons::gradientDetected,
                AuroraStoreIcons::independentComponents);
        Bitmap output = Bitmap.createBitmap(rendered, width, height, Bitmap.Config.ARGB_8888);
        output.setDensity(source.getDensity());
        opacityLevelsApplied();
        synchronized (bitmapLock) {
            Bitmap cached = cached(source, generation);
            if (cached != null && source.getGenerationId() == generation) return cached;
            if (source.getGenerationId() == generation) {
                if (bitmaps.size() >= MAX_BITMAPS) bitmaps.clear();
                bitmaps.put(source, new CachedBitmap(generation, output));
            }
            outputs.put(output, Boolean.TRUE);
        }
        return output;
    }

    private static Bitmap cached(Bitmap source, int generation) {
        CachedBitmap cached = bitmaps.get(source);
        Bitmap output = cached == null || cached.generation != generation ? null : cached.output.get();
        return output == null || output.isRecycled() ? null : output;
    }

    private static synchronized void rendered() {
        if (!renderedLogged) {
            renderedLogged = true;
            Log.i("Megler", "Store icon style: rendered");
        }
    }

    private static synchronized void whiteBackingRemoved() {
        if (!whiteBackingLogged) {
            whiteBackingLogged = true;
            Log.i("Megler", "Store icon style: white elements removed");
        }
    }

    private static synchronized void opacityLevelsApplied() {
        if (!opacityLevelsLogged) {
            opacityLevelsLogged = true;
            Log.i("Megler", "Store icon style: opacity levels applied");
        }
    }

    private static synchronized void whiteBackingZoomed() {
        if (!whiteZoomLogged) {
            whiteZoomLogged = true;
            Log.i("Megler", "Store icon style: white backing zoomed");
        }
    }

    private static synchronized void gradientDetected() {
        if (!gradientLogged) {
            gradientLogged = true;
            Log.i("Megler", "Store icon style: gradient grouped");
        }
    }

    private static synchronized void independentComponents() {
        if (!independentComponentsLogged) {
            independentComponentsLogged = true;
            Log.i("Megler", "Store icon style: independent components");
        }
    }

    private static synchronized void skipped(String reason) {
        if (skippedLogged) return;
        skippedLogged = true;
        Log.w("Megler", "Store icon style: original retained (" + reason + ")");
    }
}
