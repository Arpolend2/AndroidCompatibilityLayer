import coil3.Image;
import coil3.request.SuccessResult.DataSource;
import coil3.request.SuccessResult.MemoryKey;

public final class cv7 {
    private Image image;
    private jp3 request;
    private DataSource dataSource;
    private MemoryKey memoryCacheKey;
    private String diskCacheKey;
    private boolean isSampled, isPlaceholderCached;

    public cv7() {}
    public cv7(Image image, jp3 request, DataSource dataSource,
            MemoryKey memoryCacheKey, String diskCacheKey, boolean isSampled, boolean isPlaceholderCached) {
        initialize(image, request, dataSource, memoryCacheKey, diskCacheKey, isSampled, isPlaceholderCached);
    }
    public void initialize(Image image, jp3 request, DataSource dataSource,
            MemoryKey memoryCacheKey, String diskCacheKey, boolean isSampled, boolean isPlaceholderCached) {
        this.image = image; this.request = request; this.dataSource = dataSource;
        this.memoryCacheKey = memoryCacheKey; this.diskCacheKey = diskCacheKey;
        this.isSampled = isSampled; this.isPlaceholderCached = isPlaceholderCached;
    }
    public Image getImage() { return image; }
}
