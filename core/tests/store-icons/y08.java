import coil3.Image;
import coil3.request.SuccessResult.DataSource;
import coil3.request.SuccessResult.MemoryKey;

public final class y08 {
    private Image image;
    private nr3 request;
    private DataSource dataSource;
    private MemoryKey memoryCacheKey;
    private String diskCacheKey;
    private boolean isSampled, isPlaceholderCached;

    public y08() {}
    public y08(Image image, nr3 request, DataSource dataSource,
            MemoryKey memoryCacheKey, String diskCacheKey, boolean isSampled, boolean isPlaceholderCached) {
        initialize(image, request, dataSource, memoryCacheKey, diskCacheKey, isSampled, isPlaceholderCached);
    }
    public void initialize(Image image, nr3 request, DataSource dataSource,
            MemoryKey memoryCacheKey, String diskCacheKey, boolean isSampled, boolean isPlaceholderCached) {
        this.image = image; this.request = request; this.dataSource = dataSource;
        this.memoryCacheKey = memoryCacheKey; this.diskCacheKey = diskCacheKey;
        this.isSampled = isSampled; this.isPlaceholderCached = isPlaceholderCached;
    }
    public Image getImage() { return image; }
}
