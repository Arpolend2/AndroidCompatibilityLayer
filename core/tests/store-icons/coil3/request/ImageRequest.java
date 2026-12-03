package coil3.request;

import android.content.Context;
import java.util.Collections;
import java.util.Map;

public final class ImageRequest {
    private final Context context = new Context();
    private final Object data;
    private final Map<String, String> memoryCacheKeyExtras = Collections.emptyMap();
    public ImageRequest(Object data) { this.data = data; }
    public Object getData() { return data; }
}
