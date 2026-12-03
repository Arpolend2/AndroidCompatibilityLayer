package android.app;

public final class PendingIntent {
    public static class CanceledException extends Exception {}
    private final Runnable delivery;
    public PendingIntent(Runnable delivery) { this.delivery = delivery; }
    public void send() throws CanceledException { delivery.run(); }
    public android.content.Intent meglerIntent() { return null; }
    public boolean meglerIsCanceled() { return false; }
    public boolean isBroadcast() { return true; }
    public void meglerConsumeOneShot() {}
    public long meglerAlarmRevision() { return 0; }
    public void meglerSetAlarmRevision(long revision) {}
}
