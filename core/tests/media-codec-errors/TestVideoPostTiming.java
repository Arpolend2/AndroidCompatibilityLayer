import android.media.MediaCodec;
import java.lang.reflect.Constructor;
import java.lang.reflect.Method;

public class TestVideoPostTiming {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    public static void main(String[] args) throws Exception {
        Class<?> statsClass = Class.forName("android.media.MediaCodec$VideoPostStats");
        Constructor<?> constructor = statsClass.getDeclaredConstructor();
        constructor.setAccessible(true);
        Method timing = MediaCodec.class.getDeclaredMethod("videoPostTiming", statsClass, String.class, long.class, long.class);
        timing.setAccessible(true);
        Object surface = constructor.newInstance(), texture = constructor.newInstance();
        check(("ACL codec: video post: path=surface interval_ms=0 frames=1 post_us=1000 post_max_us=1000")
              .equals(timing.invoke(null, surface, "surface", 1000000000L, 1001000000L)), "first frame");
        check(timing.invoke(null, surface, "surface", 2000000000L, 2002000000L) == null, "bounded interval");
        check(("ACL codec: video post: path=surface interval_ms=3003 frames=2 post_us=5000 post_max_us=3000")
              .equals(timing.invoke(null, surface, "surface", 4001000000L, 4004000000L)), "aggregate");
        check(("ACL codec: video post: path=texture interval_ms=0 frames=1 post_us=500 post_max_us=500")
              .equals(timing.invoke(null, texture, "texture", 4000000000L, 4000500000L)), "independent path");
        check(timing.invoke(null, texture, "texture", 500L, 400L) == null, "invalid elapsed time");
        Class<?> stageClass = Class.forName("android.media.MediaCodec$VideoStageStats");
        Constructor<?> stageConstructor = stageClass.getDeclaredConstructor();
        stageConstructor.setAccessible(true);
        Method stageTiming = MediaCodec.class.getDeclaredMethod("videoStageTiming", stageClass,
            long.class, long.class, long.class, long.class, long.class);
        stageTiming.setAccessible(true);
        Object stages = stageConstructor.newInstance();
        check(("ACL codec: video stages: interval_ms=0 frames=1 lock_us=1 lock_max_us=1 clear_us=2 clear_max_us=2 draw_us=3 draw_max_us=3 post_us=4 post_max_us=4")
              .equals(stageTiming.invoke(null, stages, 0L, 1000L, 3000L, 6000L, 10000L)), "first stages");
        check(stageTiming.invoke(null, stages, 100L, 99L, 101L, 102L, 103L) == null, "invalid stages");
        check(stageTiming.invoke(null, stages, 1000000000L, 1000002000L, 1000003000L, 1000004000L, 1000006000L) == null, "stages bounded interval");
        check(("ACL codec: video stages: interval_ms=3000 frames=2 lock_us=5002 lock_max_us=5000 clear_us=1001 clear_max_us=1000 draw_us=2001 draw_max_us=2000 post_us=4002 post_max_us=4000")
              .equals(stageTiming.invoke(null, stages, 2988010000L, 2993010000L, 2994010000L, 2996010000L, 3000010000L)), "stages aggregation");
        Object slowPost = constructor.newInstance();
        check(("ACL codec: video post: path=surface interval_ms=0 frames=1 post_us=10000 post_max_us=10000")
              .equals(timing.invoke(null, slowPost, "surface", 0L, 10000000L)), "exact 10ms is not slow");
        check(("ACL codec: video post: path=surface interval_ms=3010 frames=1 post_us=10000 post_max_us=10000\n" +
               "ACL codec: video slow: path=surface interval_ms=3010 attempts=1 slow=1")
              .equals(timing.invoke(null, slowPost, "surface", 3010000000L, 3020000001L)), "over 10ms is slow");
        Object slowStages = stageConstructor.newInstance();
        String report = (String) stageTiming.invoke(null, slowStages, 0L, 10000000L, 20000001L, 30000001L, 40000002L);
        check(report.endsWith("\nACL codec: video stages slow: interval_ms=0 frames=1 lock=0 clear=1 draw=0 post=1"),
              "stage thresholds");
        check(stageTiming.invoke(null, slowStages, 1000000000L, 1000000000L, 1000000000L, 1000000000L, 1000000000L) == null,
              "slow stage reset interval");
        report = (String) stageTiming.invoke(null, slowStages, 3040000002L, 3040000002L, 3040000002L, 3040000002L, 3040000002L);
        check(!report.contains("video stages slow"), "slow stage counts reset");
        System.out.println("Video post timing: OK");
    }
}
