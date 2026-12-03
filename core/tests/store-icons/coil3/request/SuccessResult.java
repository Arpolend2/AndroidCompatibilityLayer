package coil3.request;

import coil3.Image;

public final class SuccessResult {
    public enum DataSource { NETWORK, DISK, MEMORY_CACHE }
    public static final class MemoryKey {}
    private Image image;
    private ImageRequest request;
    private DataSource dataSource;
    private MemoryKey memoryCacheKey;
    private String diskCacheKey;
    private boolean isSampled, isPlaceholderCached;
    public static boolean reject;

    public SuccessResult() {}
    public SuccessResult(Image image, ImageRequest request, DataSource dataSource,
            MemoryKey memoryCacheKey, String diskCacheKey, boolean isSampled, boolean isPlaceholderCached) {
        initialize(image, request, dataSource, memoryCacheKey, diskCacheKey, isSampled, isPlaceholderCached);
    }
    public void initialize(Image image, ImageRequest request, DataSource dataSource,
            MemoryKey memoryCacheKey, String diskCacheKey, boolean isSampled, boolean isPlaceholderCached) {
        if (reject) throw new IllegalArgumentException("original constructor failure");
        this.image = image; this.request = request; this.dataSource = dataSource;
        this.memoryCacheKey = memoryCacheKey; this.diskCacheKey = diskCacheKey;
        this.isSampled = isSampled; this.isPlaceholderCached = isPlaceholderCached;
    }
    public Image getImage() { return image; }
    public ImageRequest getRequest() { return request; }
    public DataSource getDataSource() { return dataSource; }
    public MemoryKey getMemoryCacheKey() { return memoryCacheKey; }
    public String getDiskCacheKey() { return diskCacheKey; }
    public boolean isSampled() { return isSampled; }
    public boolean isPlaceholderCached() { return isPlaceholderCached; }
}
