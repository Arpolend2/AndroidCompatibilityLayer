package megler;

public final class StandaloneBackgroundDelivery {
    public static long earliest = Long.MIN_VALUE;
    public static Runnable beforeChange;
    static void alarmsChanged(long deadline) {
        if (beforeChange != null) beforeChange.run();
        earliest = deadline;
    }
}
