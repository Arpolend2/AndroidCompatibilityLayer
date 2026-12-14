package megler;

public final class Native {
    public static long bytes = 256L << 20;
    public static long memoryInUse() { return bytes; }
    public static long uptimeNanos() { return System.nanoTime(); }
}
