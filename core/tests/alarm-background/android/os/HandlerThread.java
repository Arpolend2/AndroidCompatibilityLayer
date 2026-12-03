package android.os;

public final class HandlerThread {
    public HandlerThread(String name) {}
    public void setDaemon(boolean daemon) {}
    public void start() {}
    public Looper getLooper() { return Looper.TIMER; }
}
