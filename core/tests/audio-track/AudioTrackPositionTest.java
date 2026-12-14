import android.media.AudioFormat;
import android.media.AudioTrack;
import android.os.Handler;
import android.os.Looper;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;
import megler.Audio;

public final class AudioTrackPositionTest {
    private static void require(boolean value, String detail) {
        if (!value) throw new AssertionError(detail);
    }
    private static void expect(LinkedBlockingQueue<String> events, String expected) throws Exception {
        String actual = events.poll(3, TimeUnit.SECONDS);
        require(expected.equals(actual), "expected " + expected + ", got " + actual);
    }
    private static void quiet(LinkedBlockingQueue<String> events) throws Exception {
        String actual = events.poll(120, TimeUnit.MILLISECONDS);
        require(actual == null, "unexpected callback: " + actual);
    }

    private static final class TestLooper extends Thread implements AutoCloseable {
        private final CountDownLatch ready = new CountDownLatch(1);
        Handler handler;
        TestLooper(String name) throws Exception {
            super(name);
            setDaemon(true);
            start();
            require(ready.await(3, TimeUnit.SECONDS), "looper did not start");
        }
        @Override public void run() {
            Looper.prepare();
            handler = new Handler(Looper.myLooper());
            ready.countDown();
            Looper.loop();
        }
        @Override public void close() throws InterruptedException {
            handler.getLooper().quit();
            join(3000);
            require(!isAlive(), "looper did not stop");
        }
    }

    private static final class Positions implements AudioTrack.OnPlaybackPositionUpdateListener {
        final LinkedBlockingQueue<String> events;
        boolean pause;
        Positions(LinkedBlockingQueue<String> events) { this.events = events; }
        @Override public void onMarkerReached(AudioTrack track) {
            events.add("marker:" + Thread.currentThread().getName());
        }
        @Override public void onPeriodicNotification(AudioTrack track) {
            if (pause) { pause = false; track.pause(); }
            events.add("period:" + Thread.currentThread().getName());
        }
    }

    public static void main(String[] args) throws Exception {
        try (TestLooper created = new TestLooper("track creator"); TestLooper explicit = new TestLooper("explicit handler")) {
            FutureTask<AudioTrack> make = new FutureTask<>(() ->
                    new AudioTrack(3, 48000, AudioFormat.CHANNEL_OUT_MONO, AudioFormat.ENCODING_PCM_16BIT, 4096, AudioTrack.MODE_STREAM));
            created.handler.post(make);
            AudioTrack track = make.get(3, TimeUnit.SECONDS);
            LinkedBlockingQueue<String> events = new LinkedBlockingQueue<>();
            track.setPlaybackPositionUpdateListener(new Positions(events));
            track.setNotificationMarkerPosition(35);
            track.setPositionNotificationPeriod(10);
            track.play();
            Audio.frames = 9;
            quiet(events);
            Audio.frames = 20;
            expect(events, "period:track creator");
            expect(events, "period:track creator");
            Audio.frames = 35;
            expect(events, "marker:track creator");
            expect(events, "period:track creator");
            quiet(events);

            Positions reentrant = new Positions(events);
            reentrant.pause = true;
            track.setPlaybackPositionUpdateListener(reentrant, explicit.handler);
            Audio.frames = 100;
            expect(events, "period:explicit handler");
            require(track.getPlayState() == AudioTrack.PLAYSTATE_PAUSED, "pause from listener did not take effect");
            quiet(events);
            track.play();
            Audio.frames = 110;
            expect(events, "period:explicit handler");
            track.stop();
            track.setPositionNotificationPeriod(0);
            track.setNotificationMarkerPosition(4);
            track.play();
            Audio.frames = 114;
            expect(events, "marker:explicit handler");
            quiet(events);
            track.setPlaybackPositionUpdateListener(null);
            track.setNotificationMarkerPosition(5);
            Audio.frames = 115;
            quiet(events);
            require(track.setPositionNotificationPeriod(-1) == AudioTrack.SUCCESS
                    && track.getPositionNotificationPeriod() == -1, "negative period should match Megler");
            track.release();
            require(track.setNotificationMarkerPosition(1) == AudioTrack.ERROR_INVALID_OPERATION
                    && track.setPositionNotificationPeriod(1) == AudioTrack.ERROR_INVALID_OPERATION, "closed track accepted notifications");

            Audio.frames = 0;
            AudioTrack sample = new AudioTrack(3, 48000, AudioFormat.CHANNEL_OUT_MONO,
                    AudioFormat.ENCODING_PCM_16BIT, 16, AudioTrack.MODE_STATIC);
            sample.write(new byte[16], 0, 16);
            sample.setPlaybackPositionUpdateListener(new Positions(events), explicit.handler);
            sample.setNotificationMarkerPosition(4);
            sample.play();
            sample.pause();
            require(!Audio.playing, "static track did not pause");
            sample.play();
            require(Audio.playing, "static track did not resume the mixer");
            Audio.frames = 4;
            expect(events, "marker:explicit handler");
            sample.release();
        }
        System.out.println("AudioTrack: marker, periods, handler affinity, pause in callback and stop/reset");
    }
}
