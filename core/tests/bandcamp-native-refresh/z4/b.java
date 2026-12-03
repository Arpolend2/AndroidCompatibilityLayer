package z4;

public final class b extends android.graphics.drawable.Drawable implements android.graphics.drawable.Animatable {
    public boolean running;
    public int draws;
    private int alpha = 255;
    @Override public void draw(android.graphics.Canvas canvas) { draws++; }
    @Override public void setAlpha(int value) { alpha = value; }
    @Override public int getAlpha() { return alpha; }
    @Override public void start() { running = true; }
    @Override public void stop() { running = false; }
    @Override public boolean isRunning() { return running; }
}
