package android.view;

public class SurfaceControlTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) {
        SurfaceView first = new SurfaceView(), second = new SurfaceView();
        SurfaceControl rootA = new SurfaceControl(), rootB = new SurfaceControl();
        rootA.meglerView = first;
        rootB.meglerView = second;
        SurfaceControl parent = new SurfaceControl.Builder().setParent(rootA).build();
        SurfaceControl child = new SurfaceControl.Builder().setParent(parent).build();
        Surface surface = new Surface(child);
        check(surface.meglerView == first && surface.isValid(), "initial child association");
        surface.unlockCanvasAndPost(null);
        check(first.posts == 1, "initial producer");

        SurfaceControl.Transaction transaction = new SurfaceControl.Transaction();
        transaction.reparent(parent, rootB);
        check(surface.meglerView == first, "reparent waits for apply");
        transaction.apply();
        check(surface.meglerView == second, "descendant follows parent");
        surface.unlockCanvasAndPost(null);
        check(second.posts == 1, "new producer");
        second.valid = false;
        check(!surface.isValid(), "new producer validity");
        second.valid = true;

        SurfaceControl.Transaction changes = new SurfaceControl.Transaction().reparent(parent, null);
        transaction.merge(changes);
        changes.apply();
        check(surface.meglerView == second, "merge consumes source");
        transaction.apply(true);
        check(surface.meglerView == null, "detach propagates");
        transaction.reparent(parent, rootA);
        transaction.clear();
        transaction.apply();
        check(surface.meglerView == null, "clear discards reparent");
        transaction.reparent(parent, rootA);
        transaction.close();
        transaction.apply();
        check(surface.meglerView == null, "close discards reparent");
        transaction.reparent(parent, rootA).apply();
        check(surface.meglerView == first, "reattach propagates");

        Surface textureSurface = new Surface(new android.graphics.SurfaceTexture(1));
        textureSurface.copyFrom(child);
        check(textureSurface.meglerTexture == null && textureSurface.meglerView == first,
                "copyFrom replaces texture producer");
        surface.copyFrom(rootB);
        transaction.reparent(parent, rootB).apply();
        check(surface.meglerView == second, "copyFrom switches association");
        transaction.reparent(parent, rootA).apply();
        check(surface.meglerView == second, "old control no longer updates copied surface");

        boolean rejected = false;
        try { transaction.reparent(parent, child).apply(); }
        catch (IllegalArgumentException expected) { rejected = true; }
        check(rejected, "parent cycle rejected");
        check(child.meglerView == first, "cycle leaves tree unchanged");
        first.surface.release();
        check(!first.surface.isValid(), "release");
        first.surface.meglerRevive();
        check(first.surface.isValid(), "surface recreation");
        System.out.println("SurfaceControl host tests passed");
    }
}
