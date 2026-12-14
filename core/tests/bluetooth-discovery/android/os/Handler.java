package android.os;

import java.util.ArrayList;

public final class Handler {
    public static final ArrayList<Runnable> delayed = new ArrayList<>();
    public Handler(Looper looper) {}
    public boolean postDelayed(Runnable runnable, long delay) { delayed.add(runnable); return true; }
}
