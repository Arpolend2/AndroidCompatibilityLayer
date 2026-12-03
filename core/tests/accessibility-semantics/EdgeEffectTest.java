package android.widget;

public final class EdgeEffectTest {
    private static void check(boolean value) {
        if (!value) throw new AssertionError("edge effect must remain inactive");
    }

    public static void main(String[] args) {
        EdgeEffect edge = new EdgeEffect(null);
        for (int[] size : new int[][] {{480, 800}, {800, 480}}) {
            edge.setSize(size[0], size[1]);
            edge.onPull(0.5f);
            check(edge.isFinished() && edge.getDistance() == 0 && !edge.draw(null));
            check(edge.onPullDistance(0.5f, 0.3f) == 0);
            edge.onAbsorb(8000);
            check(edge.isFinished() && edge.getDistance() == 0 && !edge.draw(null));
            edge.onRelease();
            edge.finish();
            check(edge.isFinished() && !edge.draw(null));
        }
        edge.setColor(0x804080c0);
        check(edge.getColor() == 0x804080c0);
        System.out.println("EdgeEffectTest passed");
    }
}
