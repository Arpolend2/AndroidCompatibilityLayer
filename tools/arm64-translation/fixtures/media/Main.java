package megler.test.gl;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.SurfaceTexture;
import android.media.MediaCodec;
import android.media.MediaFormat;
import android.os.Bundle;
import android.util.Log;
import android.view.Surface;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;

public final class Main extends Activity {
    private static final String TAG = "MeglerArm64Media";

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        new Thread(() -> {
            try {
                decode();
                Log.i(TAG, "ARM64_CODEC_PIXEL_OK");
                prepareMediaFile();
                Log.i(TAG, "ARM64_MEDIA_FILE_OK");
            } catch (Exception failure) {
                Log.e(TAG, "ARM64 codec probe failed", failure);
            } finally {
                runOnUiThread(this::finish);
            }
        }, "MediaFixture").start();
    }

    private void prepareMediaFile() throws Exception {
        java.io.File file = java.io.File.createTempFile("megler-tone-", ".mp3", getCacheDir());
        try {
            try (InputStream input = getAssets().open("tone.mp3");
                 java.io.FileOutputStream output = new java.io.FileOutputStream(file)) {
                byte[] bytes = new byte[4096];
                for (int count; (count = input.read(bytes)) != -1;) output.write(bytes, 0, count);
            }
            android.media.MediaPlayer player = new android.media.MediaPlayer();
            try {
                player.setDataSource(file.getPath());
                player.prepare();
                if (player.getDuration() <= 0)
                    throw new IllegalStateException("Media Foundation reported no duration");
            } finally {
                player.release();
            }
        } finally {
            file.delete();
        }
    }

    private void decode() throws Exception {
        final ByteBuffer stream;
        try (InputStream in = getAssets().open("avc-small.mgau");
             ByteArrayOutputStream out = new ByteArrayOutputStream()) {
            byte[] scratch = new byte[1024];
            for (int count; (count = in.read(scratch)) != -1;) out.write(scratch, 0, count);
            stream = ByteBuffer.wrap(out.toByteArray()).order(ByteOrder.LITTLE_ENDIAN);
        }
        stream.position(40);
        final int width = stream.getInt(), height = stream.getInt();
        stream.getInt();
        stream.getInt();
        MediaFormat format = MediaFormat.createVideoFormat("video/avc", width, height);
        final List<byte[]> samples = new ArrayList<>();
        final List<Long> times = new ArrayList<>();
        for (int i = 0, records = stream.getInt(), config = 0; i < records; ++i) {
            int flags = stream.getInt(), size = stream.getInt();
            long time = stream.getLong();
            byte[] data = new byte[size];
            stream.get(data);
            if ((flags & MediaCodec.BUFFER_FLAG_CODEC_CONFIG) != 0)
                format.setByteBuffer("csd-" + config++, ByteBuffer.wrap(data));
            else {
                samples.add(data);
                times.add(time);
            }
        }

        SurfaceTexture texture = new SurfaceTexture(false);
        texture.setDefaultBufferSize(width, height);
        Surface surface = new Surface(texture);
        MediaCodec codec = MediaCodec.createDecoderByType("video/avc");
        try {
            codec.configure(format, surface, null, 0);
            codec.start();
            MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
            boolean ended = false;
            int frameCount = 0, next = 0;
            for (int attempt = 0; attempt < 60 && !ended; ++attempt) {
                if (next <= samples.size()) {
                    int input = codec.dequeueInputBuffer(10_000);
                    if (input >= 0) {
                        if (next == samples.size()) {
                            codec.queueInputBuffer(input, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                        } else {
                            byte[] data = samples.get(next);
                            ByteBuffer buffer = codec.getInputBuffer(input);
                            buffer.put(data);
                            codec.queueInputBuffer(input, 0, data.length, times.get(next), 0);
                        }
                        ++next;
                    }
                }
                int output = codec.dequeueOutputBuffer(info, 10_000);
                if (output >= 0) {
                    boolean picture = info.size > 0;
                    codec.releaseOutputBuffer(output, picture);
                    if (picture) ++frameCount;
                    ended = (info.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0;
                }
            }
            if (!ended || frameCount != samples.size())
                throw new IllegalStateException("Decoded " + frameCount + " of " + samples.size() + ", eos=" + ended);
            Bitmap bitmap = (Bitmap) texture.getClass().getMethod("meglerFront").invoke(texture);
            if (bitmap == null)
                throw new IllegalStateException("Decoded SurfaceTexture is empty");
            int pixel = bitmap.getPixel(width / 2, height / 2);
            int expected = ((298 * 8 * (samples.size() - 1)) + 128) >> 8;
            for (int shift = 0; shift < 24; shift += 8)
                if (Math.abs(((pixel >>> shift) & 255) - expected) > 10)
                    throw new IllegalStateException("Wrong decoded pixel " + Integer.toHexString(pixel));
        } finally {
            codec.release();
            surface.release();
            texture.release();
        }
    }
}

