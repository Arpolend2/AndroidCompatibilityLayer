// Megler: a class of this framework's own, new (the original has no camera2). An open camera as android.hardware.camera2
// gives it to an app -- a CameraDevice, its capture sessions and their requests -- over megler.CameraNative (core/src/drivers/
// mg_java_camera.c): what CameraX, and so most apps that scan a code today, ask of a camera.
package android.hardware.camera2.impl;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ImageFormat;
import android.graphics.Paint;
import android.graphics.Rect;
import android.graphics.SurfaceTexture;
import android.hardware.camera2.CameraCaptureSession;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CameraMetadata;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.CaptureResult;
import android.hardware.camera2.TotalCaptureResult;
import android.hardware.camera2.params.InputConfiguration;
import android.hardware.camera2.params.OutputConfiguration;
import android.hardware.camera2.params.SessionConfiguration;
import android.media.ImageReader;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.util.Range;
import android.util.Size;
import android.view.Surface;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;
import java.util.Set;
import java.util.concurrent.Executor;

/**
 * One stream at a time, as a LEGACY camera has it: the camera streams at one size, and each picture goes to every surface of
 * the request it answers -- an ImageReader's as an image (NV21's bytes, given as YUV_420_888's three planes), a SurfaceView's
 * or a SurfaceTexture's as a picture turned upright, mirrored for a front camera, as the phone's compositor turns a camera's
 * buffers on Android. The size is an ImageReader's of the session when there is one (what an app analyses is what it asked
 * for, with no scaling), else the camera's nearest to 1280 x 720.
 *
 * A thread of the camera's own ("Camera2 N") waits for its pictures; each answers the next request queued by capture, or else
 * the repeating one. An ImageReader's image is copied there at once; the picture for a view or a SurfaceTexture is turned and
 * drawn on a thread of its own ("Camera2 N preview") from a copy, so that drawing it -- the slowest part on a phone -- holds
 * up neither the reader's images nor the next picture: a picture that comes while the preview is still drawing the one before
 * is not drawn, as a display shows only the latest. The callbacks go to the request's executor in order: onCaptureStarted, then onCaptureCompleted with a
 * TotalCaptureResult whose SENSOR_TIMESTAMP is the image's timestamp (CameraX pairs an image with its result by it), and for
 * the last of a capture's requests onCaptureSequenceCompleted. Focus follows CONTROL_AF_MODE and CONTROL_AF_TRIGGER and is
 * said in CONTROL_AF_STATE; exposure and white balance are the camera's, always CONVERGED; FLASH_MODE TORCH lights the torch.
 *
 * JPEG: an ImageReader receives a stream frame scaled to its requested size, turned by JPEG_ORIENTATION and encoded at
 * JPEG_QUALITY, with no Exif or thumbnail. Scaling cannot add sensor detail.
 *
 * Not here: reprocessing, constrained high-speed and custom sessions (refused, onConfigureFailed), manual
 * sensor control, regions, zoom (the crop region is said back, the picture is the whole).
 */
public final class MeglerCameraDevice extends CameraDevice {
    static final String TAG = "MeglerCamera2";

    private final String mId;
    private final int mIndex;
    private final int[] mInfo;
    private int[] mCaps;
    private Size[] mSizes;
    private final StateCallback mCallback;
    private final Executor mExecutor;
    private final Object mLock = new Object();
    private long mHandle;
    private boolean mClosed;
    private Session mSession;
    private Thread mThread;
    private Size mStreaming;            // the size the camera streams at, null while it does not
    private long mFrameNumber;
    private int mNextSequence;
    private boolean mTorch;
    // Focus, as CONTROL_AF_STATE says it.
    private int mAfState = CameraMetadata.CONTROL_AF_STATE_INACTIVE;
    private int mAfMode = -1;
    private boolean mAfScanning;
    // The preview's thread, and its two bitmaps, taking turns, as the old Camera's.
    private Preview mPreview;
    private final Bitmap[] mShown = new Bitmap[2];
    private int mNext;
    private final Paint mPaint = new Paint(Paint.FILTER_BITMAP_FLAG);
    private boolean mSaidSize;
    // What the camera's thread did, said in the log every ten seconds while it streams (Stats).
    private final Stats mStats = new Stats();

    private MeglerCameraDevice(int index, String id, StateCallback callback, Executor executor) {
        mIndex = index;
        mId = id;
        mCallback = callback;
        mExecutor = executor;
        mInfo = MeglerCameras.info(index);
    }

    /** An executor for a handler, or the calling thread's looper, or the main one, as Android takes a null handler. */
    public static Executor executorOf(Handler handler) {
        Handler h = handler != null ? handler : new Handler(Looper.myLooper() != null ? Looper.myLooper() : Looper.getMainLooper());
        return h::post;
    }

    /** Opens a camera on a thread of its own (it takes a while), then says onOpened, or onError with the device all the same. */
    public static void open(int index, String id, StateCallback callback, Executor executor) {
        if (callback == null) throw new IllegalArgumentException("callback was null");
        MeglerCameraDevice d = new MeglerCameraDevice(index, id, callback, executor);
        Thread t = new Thread(() -> {
            long h = megler.CameraNative.open(index);
            int[] caps = h != 0 ? megler.CameraNative.caps(h) : null;
            MeglerCameras.rememberCaps(index, caps);
            synchronized (d.mLock) {
                d.mCaps = caps;
                d.mSizes = MeglerCameras.sizes(caps);
                d.mHandle = h;
                if (h == 0) d.mClosed = true;
            }
            if (h == 0) {
                Log.e(TAG, "camera " + id + " could not be opened");
                executor.execute(() -> callback.onError(d, StateCallback.ERROR_CAMERA_DISABLED));
            } else {
                Log.i(TAG, "camera " + id + " open");
                executor.execute(() -> callback.onOpened(d));
            }
        }, "Camera2 open " + id);
        t.setDaemon(true);
        t.start();
    }

    @Override public String getId() { return mId; }

    @Override public CaptureRequest.Builder createCaptureRequest(int template) {
        synchronized (mLock) {
            if (mClosed) throw new IllegalStateException("CameraDevice was already closed");
        }
        CaptureRequest.Builder b = new CaptureRequest.Builder(null, false, 0, null, null);
        boolean focus = MeglerCameras.focuses(mInfo, mCaps);
        Range<Integer>[] fps = MeglerCameras.fpsRanges(mCaps);
        Size largest = mSizes[0];
        b.set(CaptureRequest.CONTROL_CAPTURE_INTENT, template == TEMPLATE_STILL_CAPTURE ? CameraMetadata.CONTROL_CAPTURE_INTENT_STILL_CAPTURE
                                                     : template == TEMPLATE_RECORD ? CameraMetadata.CONTROL_CAPTURE_INTENT_VIDEO_RECORD
                                                     : CameraMetadata.CONTROL_CAPTURE_INTENT_PREVIEW);
        b.set(CaptureRequest.CONTROL_MODE, CameraMetadata.CONTROL_MODE_AUTO);
        b.set(CaptureRequest.CONTROL_AF_MODE, !focus ? CameraMetadata.CONTROL_AF_MODE_OFF
                                              : template == TEMPLATE_RECORD ? CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_VIDEO
                                              : CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_PICTURE);
        b.set(CaptureRequest.CONTROL_AF_TRIGGER, CameraMetadata.CONTROL_AF_TRIGGER_IDLE);
        b.set(CaptureRequest.CONTROL_AE_MODE, CameraMetadata.CONTROL_AE_MODE_ON);
        b.set(CaptureRequest.CONTROL_AE_PRECAPTURE_TRIGGER, CameraMetadata.CONTROL_AE_PRECAPTURE_TRIGGER_IDLE);
        b.set(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE, fps[0]);
        b.set(CaptureRequest.CONTROL_AWB_MODE, CameraMetadata.CONTROL_AWB_MODE_AUTO);
        b.set(CaptureRequest.FLASH_MODE, CameraMetadata.FLASH_MODE_OFF);
        b.set(CaptureRequest.SCALER_CROP_REGION, new Rect(0, 0, largest.getWidth(), largest.getHeight()));
        b.set(CaptureRequest.JPEG_QUALITY, (byte) 95);
        return b;
    }

    @Override public CaptureRequest.Builder createCaptureRequest(int template, Set physicalCameraIds) { return createCaptureRequest(template); }

    @Override public CaptureRequest.Builder createReprocessCaptureRequest(TotalCaptureResult result) {
        throw new IllegalArgumentException("this camera does not reprocess");
    }

    @Override public void createCaptureSession(SessionConfiguration config) {
        if (config == null) throw new IllegalArgumentException("Invalid session configuration");
        List<Surface> surfaces = new ArrayList<>();
        List<Size> deferred = new ArrayList<>();
        for (Object o : config.getOutputConfigurations()) {
            OutputConfiguration oc = (OutputConfiguration) o;
            for (Object s : oc.getSurfaces()) if (s != null) surfaces.add((Surface) s);
            if (oc.getSurfaces().isEmpty() && oc.getConfiguredSize() != null) deferred.add(oc.getConfiguredSize());
        }
        Executor e = config.getExecutor() != null ? config.getExecutor() : executorOf(null);
        session(surfaces, deferred, config.getStateCallback(), e, config.getSessionType() == SessionConfiguration.SESSION_REGULAR);
    }

    @Override public void createCaptureSession(List outputs, CameraCaptureSession.StateCallback callback, Handler handler) {
        List<Surface> surfaces = new ArrayList<>();
        if (outputs != null) for (Object s : outputs) if (s != null) surfaces.add((Surface) s);
        session(surfaces, new ArrayList<>(), callback, executorOf(handler), true);
    }

    @Override public void createCaptureSessionByOutputConfigurations(List outputs, CameraCaptureSession.StateCallback callback, Handler handler) {
        createCaptureSession(new SessionConfiguration(SessionConfiguration.SESSION_REGULAR, outputs, executorOf(handler), callback));
    }

    @Override public void createConstrainedHighSpeedCaptureSession(List outputs, CameraCaptureSession.StateCallback callback, Handler handler) {
        session(new ArrayList<>(), new ArrayList<>(), callback, executorOf(handler), false);
    }

    @Override public void createCustomCaptureSession(InputConfiguration input, List outputs, int mode, CameraCaptureSession.StateCallback callback, Handler handler) {
        session(new ArrayList<>(), new ArrayList<>(), callback, executorOf(handler), false);
    }

    @Override public void createReprocessableCaptureSession(InputConfiguration input, List outputs, CameraCaptureSession.StateCallback callback, Handler handler) {
        session(new ArrayList<>(), new ArrayList<>(), callback, executorOf(handler), false);
    }

    @Override public void createReprocessableCaptureSessionByConfigurations(InputConfiguration input, List outputs, CameraCaptureSession.StateCallback callback, Handler handler) {
        session(new ArrayList<>(), new ArrayList<>(), callback, executorOf(handler), false);
    }

    @Override public boolean isSessionConfigurationSupported(SessionConfiguration config) {
        return config != null && config.getSessionType() == SessionConfiguration.SESSION_REGULAR && config.getInputConfiguration() == null;
    }

    /** A new session, the last one closed (onClosed), and onConfigured then onReady; or onConfigureFailed when `ok` is not. */
    private void session(List<Surface> surfaces, List<Size> deferred, CameraCaptureSession.StateCallback callback, Executor executor, boolean ok) {
        Session last, s;
        synchronized (mLock) {
            if (mClosed) throw new IllegalStateException("CameraDevice was already closed");
            last = mSession;
            s = new Session(surfaces, deferred, callback, executor);
            if (ok) mSession = s;
            else mSession = null;
        }
        if (last != null) last.closeQuietly();
        if (callback == null) return;
        if (!ok) {
            Log.w(TAG, "camera " + mId + ": a session of a kind this camera does not make (reprocessing, high speed, custom)");
            executor.execute(() -> callback.onConfigureFailed(s));
            return;
        }
        Log.i(TAG, "camera " + mId + ": a session of " + surfaces.size() + " surfaces" + (deferred.isEmpty() ? "" : " and " + deferred.size() + " deferred"));
        executor.execute(() -> {
            callback.onConfigured(s);
            callback.onReady(s);
        });
    }

    @Override public void close() {
        Session s;
        Thread t;
        Preview p;
        long h;
        synchronized (mLock) {
            if (mClosed && mHandle == 0) return;
            mClosed = true;
            s = mSession;
            mSession = null;
            t = mThread;
            mThread = null;
            p = mPreview;
            mPreview = null;
            h = mHandle;
            mHandle = 0;
            mLock.notifyAll();
        }
        try {
            if (s != null) s.closeQuietly();
        } finally {
            if (p != null) p.requestStop();
            if (h != 0) {
                Thread closer = new Thread(() -> {
                    boolean interrupted = false;
                    for (Thread worker : new Thread[] { t, p }) {
                        if (worker == null) continue;
                        boolean warned = false;
                        while (worker.isAlive()) {
                            try {
                                worker.join(2000);
                                if (worker.isAlive() && !warned) {
                                    Log.w(TAG, "camera " + mId + ": waiting for " + worker.getName() + " before closing");
                                    warned = true;
                                }
                            } catch (InterruptedException e) {
                                interrupted = true;
                            }
                        }
                    }
                    if (mTorch) megler.CameraNative.torch(h, false);
                    megler.CameraNative.stop(h);
                    megler.CameraNative.close(h);
                    Log.i(TAG, "camera " + mId + " closed");
                    if (interrupted) Thread.currentThread().interrupt();
                    mExecutor.execute(() -> mCallback.onClosed(this));
                }, "Camera2 " + mId + " close");
                closer.setDaemon(true);
                closer.start();
            }
        }
    }

    // ---------------------------------------------------------------- the stream

    /** Prefer a YUV reader's size, then a JPEG reader's, then the camera size nearest to 1280 x 720. */
    private Size wantedSize(Session s) {
        Size want = null;
        for (Surface o : s.outputs) {
            ImageReader r = o.meglerImageReader;
            if (r == null || !takesYuv(r)) continue;
            if (want == null || (long) r.getWidth() * r.getHeight() > (long) want.getWidth() * want.getHeight()) want = new Size(r.getWidth(), r.getHeight());
        }
        if (want != null) return want;
        for (Surface o : s.outputs) {
            ImageReader r = o.meglerImageReader;
            if (r != null && r.getImageFormat() == ImageFormat.JPEG &&
                (want == null || (long) r.getWidth() * r.getHeight() > (long) want.getWidth() * want.getHeight()))
                want = new Size(r.getWidth(), r.getHeight());
        }
        if (want != null) return want;
        Size best = mSizes[0];
        for (Size z : mSizes) if (Math.abs(z.getWidth() * z.getHeight() - 1280 * 720) < Math.abs(best.getWidth() * best.getHeight() - 1280 * 720)) best = z;
        return best;
    }

    /** Streams at the session's size from now on, the thread started when it is not running; false when the camera refuses. */
    private boolean stream(Session s, CaptureRequest request) {
        Size want = wantedSize(s);
        int fps = 30;
        Object range = request.get(CaptureRequest.CONTROL_AE_TARGET_FPS_RANGE);
        if (range instanceof Range && ((Range) range).getUpper() instanceof Integer) fps = (Integer) ((Range) range).getUpper();
        synchronized (mLock) {
            if (mClosed || mHandle == 0) return false;
            if (want.equals(mStreaming)) return true;
            long h = mHandle;
            if (mStreaming != null) megler.CameraNative.stop(h);
            boolean ok = megler.CameraNative.start(h, want.getWidth(), want.getHeight(), fps);
            if (!ok) {
                // A size the camera has not, asked of an ImageReader: the nearest it has (the reader then gets nothing; said once).
                Size near = mSizes[0];
                for (Size z : mSizes)
                    if (Math.abs(z.getWidth() - want.getWidth()) + Math.abs(z.getHeight() - want.getHeight()) < Math.abs(near.getWidth() - want.getWidth()) + Math.abs(near.getHeight() - want.getHeight()))
                        near = z;
                Log.w(TAG, "camera " + mId + " does not stream at " + want + "; it streams at " + near + ", and a surface of " + want + " gets no pictures");
                ok = megler.CameraNative.start(h, near.getWidth(), near.getHeight(), fps);
                want = near;
            }
            mStreaming = ok ? want : null;
            if (ok && mThread == null) {
                mThread = new Thread(this::run, "Camera2 " + mId);
                mThread.setDaemon(true);
                mThread.start();
            }
            if (ok) Log.i(TAG, "camera " + mId + " streams at " + want + ", " + fps + " frames a second at most");
            return ok;
        }
    }

    private void run() {
        while (true) {
            long h;
            synchronized (mLock) {
                if (mClosed || mThread != Thread.currentThread()) break;
                h = mHandle;
            }
            int news = megler.CameraNative.waitNews(h, 100);
            mStats.maybeSay(h);
            if ((news & megler.CameraNative.NEWS_FOCUSED) != 0) focused(true);
            else if ((news & megler.CameraNative.NEWS_NOT_FOCUSED) != 0) focused(false);
            if ((news & megler.CameraNative.NEWS_FRAME) != 0) {
                try {
                    picture(h);
                } catch (RuntimeException e) {
                    Log.e(TAG, "camera " + mId + ": a picture could not be given out", e);
                }
            }
            if ((news & megler.CameraNative.NEWS_GONE) != 0) {
                Log.e(TAG, "camera " + mId + " stopped: it was taken away or is gone");
                mExecutor.execute(() -> mCallback.onDisconnected(this));
                break;
            }
        }
    }

    private void focused(boolean inFocus) {
        synchronized (mLock) {
            if (mAfScanning) {
                mAfScanning = false;
                mAfState = inFocus ? CameraMetadata.CONTROL_AF_STATE_FOCUSED_LOCKED : CameraMetadata.CONTROL_AF_STATE_NOT_FOCUSED_LOCKED;
            } else if (mAfMode == CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_PICTURE || mAfMode == CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_VIDEO) {
                mAfState = inFocus ? CameraMetadata.CONTROL_AF_STATE_PASSIVE_FOCUSED : CameraMetadata.CONTROL_AF_STATE_PASSIVE_UNFOCUSED;
            }
        }
    }

    /** A request's focus, torch and triggers given to the camera before its picture. */
    private void controls(long h, CaptureRequest r) {
        boolean focus = MeglerCameras.focuses(mInfo, mCaps), torchHere = MeglerCameras.hasTorch(mInfo, mCaps);
        Object mode = r.get(CaptureRequest.CONTROL_AF_MODE), trigger = r.get(CaptureRequest.CONTROL_AF_TRIGGER), flash = r.get(CaptureRequest.FLASH_MODE);
        int afMode = mode instanceof Integer ? (Integer) mode : CameraMetadata.CONTROL_AF_MODE_OFF;
        if (focus && afMode != mAfMode) {
            mAfMode = afMode;
            boolean continuous = afMode == CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_PICTURE || afMode == CameraMetadata.CONTROL_AF_MODE_CONTINUOUS_VIDEO;
            megler.CameraNative.focus(h, continuous ? megler.CameraNative.FOCUS_CONTINUOUS : megler.CameraNative.FOCUS_NONE);
            synchronized (mLock) {
                mAfState = continuous ? CameraMetadata.CONTROL_AF_STATE_PASSIVE_SCAN : CameraMetadata.CONTROL_AF_STATE_INACTIVE;
            }
        }
        if (focus && trigger instanceof Integer) {
            if ((Integer) trigger == CameraMetadata.CONTROL_AF_TRIGGER_START) {
                synchronized (mLock) {
                    mAfScanning = true;
                    mAfState = CameraMetadata.CONTROL_AF_STATE_ACTIVE_SCAN;
                }
                megler.CameraNative.focus(h, megler.CameraNative.FOCUS_ONCE);
            } else if ((Integer) trigger == CameraMetadata.CONTROL_AF_TRIGGER_CANCEL) {
                synchronized (mLock) {
                    mAfScanning = false;
                    mAfState = CameraMetadata.CONTROL_AF_STATE_INACTIVE;
                }
            }
        }
        boolean torch = torchHere && flash instanceof Integer && (Integer) flash == CameraMetadata.FLASH_MODE_TORCH;
        if (torch != mTorch) {
            mTorch = torch;
            megler.CameraNative.torch(h, torch);
        }
    }

    /** A picture: the next queued request's, else the repeating one's, given to its surfaces, then its callbacks. */
    private void picture(long h) {
        Session s;
        Pending p;
        synchronized (mLock) {
            s = mSession;
            if (s == null || s.closed) return;
            p = s.queued.poll();
            if (p == null) p = s.repeating;
            if (p == null) return;
        }
        final long frame = ++mFrameNumber, timestamp = System.nanoTime();
        final Pending q = p;
        final Session ss = s;
        controls(h, p.request);
        if (p.callback != null) p.executor.execute(() -> q.callback.onCaptureStarted(ss, q.request, timestamp, frame));
        int size = megler.CameraNative.frameSize(h), fw = size >>> 16, fh = size & 0xffff;
        mStats.pictures++;
        List<Surface> views = null;
        for (Surface target : p.request.meglerTargets()) {
            if (target.meglerImageReader == null) {
                if (views == null) views = new ArrayList<>(2);
                views.add(target);
                continue;
            }
            try {
                if (!give(h, target, fw, fh, timestamp, p.request) && p.callback != null)
                    p.executor.execute(() -> q.callback.onCaptureBufferLost(ss, q.request, target, frame));
            } catch (RuntimeException e) {
                Log.e(TAG, "camera " + mId + ": a picture could not be given to a surface", e);
                if (p.callback != null) p.executor.execute(() -> q.callback.onCaptureBufferLost(ss, q.request, target, frame));
            }
        }
        if (views != null) preview(h, views);
        final TotalCaptureResult result = result(p, frame, timestamp);
        if (p.callback != null) {
            p.executor.execute(() -> q.callback.onCaptureCompleted(ss, q.request, result));
            if (p.last) p.executor.execute(() -> q.callback.onCaptureSequenceCompleted(ss, q.sequence, frame));
        }
        if (p.last && p != s.repeating) {
            boolean empty;
            synchronized (mLock) {
                empty = s.queued.isEmpty() && s.repeating == null;
            }
            if (empty && s.callback != null) s.executor.execute(() -> ss.callback.onReady(ss));
        }
    }

    private static boolean takesYuv(ImageReader r) { return r.getImageFormat() == ImageFormat.YUV_420_888 || r.getImageFormat() == ImageFormat.NV21; }

    /** Give a frame to one surface; false reports a lost output buffer to the request callback. */
    private boolean give(long h, Surface target, int fw, int fh, long timestamp, CaptureRequest request) {
        ImageReader reader = target.meglerImageReader;
        if (reader != null && reader.getImageFormat() == ImageFormat.JPEG) {
            return jpeg(h, reader, fw, fh, timestamp, request);
        }
        if (reader != null && takesYuv(reader)) {
            if (reader.getWidth() != fw || reader.getHeight() != fh) {
                if (!mSaidSize) Log.w(TAG, "camera " + mId + " streams at " + fw + "x" + fh + "; an ImageReader of " + reader.getWidth() + "x" + reader.getHeight() + " gets no pictures");
                mSaidSize = true;
                return false;
            }
            long t0 = System.nanoTime();
            java.nio.ByteBuffer data = reader.meglerDequeue();
            if (data == null) return false;
            boolean copied = false;
            try {
                copied = megler.CameraNative.copyFrameTo(h, data, ImageFormat.NV21) >= 0;
            } finally {
                if (!copied) reader.meglerCancel(data);
            }
            if (!copied) return false;
            reader.meglerQueue(data, timestamp);
            mStats.images++;
            mStats.imageNs += System.nanoTime() - t0;
            return true;
        }
        Log.w(TAG, "camera " + mId + ": unsupported ImageReader format");
        return false;
    }

    /**
     * The picture to the views and textures of a request, drawn on the preview's thread from a copy of it; none while that
     * thread still draws the picture before.
     */
    private void preview(long h, List<Surface> targets) {
        Preview p;
        synchronized (mLock) {
            if (mClosed) return;
            if (mPreview == null) {
                mPreview = new Preview(h);
                mPreview.start();
            }
            p = mPreview;
        }
        if (!p.idle()) {
            mStats.previewsSkipped++;
            return;
        }
        if (!megler.CameraNative.holdView(h)) return;
        p.hand(targets);
    }

    /** The preview's thread: each picture handed to it turned upright and posted to its surfaces. */
    private final class Preview extends Thread {
        private final long h;
        private List<Surface> mWork;
        private boolean mBusy, mEnd;

        Preview(long h) {
            super("Camera2 " + mId + " preview");
            this.h = h;
            setDaemon(true);
        }

        synchronized boolean idle() { return !mBusy && !mEnd; }

        synchronized void hand(List<Surface> targets) {
            mWork = targets;
            mBusy = true;
            notifyAll();
        }

        void requestStop() {
            synchronized (this) {
                mEnd = true;
                notifyAll();
            }
        }

        @Override public void run() {
            while (true) {
                List<Surface> work;
                synchronized (this) {
                    while (mWork == null && !mEnd) {
                        try {
                            wait();
                        } catch (InterruptedException e) {
                            return;
                        }
                    }
                    if (mEnd) return;
                    work = mWork;
                    mWork = null;
                }
                int size = megler.CameraNative.viewSize(h);
                for (Surface target : work) {
                    try {
                        show(h, target, size >>> 16, size & 0xffff);
                    } catch (RuntimeException e) {
                        Log.e(TAG, "camera " + mId + ": a picture could not be shown", e);
                    }
                }
                synchronized (this) {
                    mBusy = false;
                }
            }
        }
    }

    /** One picture, held for the view, to a SurfaceView's or a SurfaceTexture's surface (or any other) turned upright. */
    private void show(long h, Surface target, int fw, int fh) {
        android.view.SurfaceView view = target.meglerView;
        SurfaceTexture texture = target.meglerTexture;
        // A SurfaceView whose window has not yet shown the last picture is not given another: the window would draw only the latest.
        if (view != null && !view.meglerFrameDrawn()) return;
        boolean front = mInfo[0] == 1;
        int orientation = ((mInfo[1] % 360) + 360) % 360, rot = front ? (360 - orientation) % 360 : orientation;
        if (fw <= 0 || fh <= 0) return;
        int bw = rot % 180 == 0 ? fw : fh, bh = rot % 180 == 0 ? fh : fw;
        Bitmap b = mShown[mNext];
        if (b == null || b.getWidth() != bw || b.getHeight() != bh) b = mShown[mNext] = Bitmap.createBitmap(bw, bh, Bitmap.Config.ARGB_8888);
        long t0 = System.nanoTime();
        if (!megler.CameraNative.renderView(h, b, rot, front)) return;
        long t1 = System.nanoTime();
        boolean posted = false;
        if (view != null) {
            posted = view.meglerPostBitmap(b);
        } else if (texture != null) {
            posted = texture.meglerPostBitmap(b);
        } else if (target.isValid()) {
            Canvas c = target.lockCanvas(null);
            if (c != null) {
                try {
                    c.drawBitmap(b, null, new Rect(0, 0, c.getWidth(), c.getHeight()), mPaint);
                } finally {
                    target.unlockCanvasAndPost(c);
                }
            }
        }
        if (posted) mNext ^= 1;
        mStats.drawn(t1 - t0, System.nanoTime() - t1);
    }

    /**
     * Encode on the camera thread to preserve request order and bound memory even for bursts or repeating JPEG requests.
     */
    private boolean jpeg(long h, ImageReader reader, int fw, int fh, long timestamp, CaptureRequest request) {
        Object o = request.get(CaptureRequest.JPEG_ORIENTATION), q = request.get(CaptureRequest.JPEG_QUALITY);
        int rot = o instanceof Integer ? (((Integer) o % 360) + 360) % 360 / 90 * 90 : 0;
        int quality = q instanceof Byte ? Math.max(1, Math.min(100, ((Byte) q) & 0xff)) : 95;
        if (fw <= 0 || fh <= 0) {
            Log.e(TAG, "camera " + mId + ": no frame for JPEG");
            return false;
        }
        boolean supported = false;
        for (Size size : mSizes)
            if (size.getWidth() == reader.getWidth() && size.getHeight() == reader.getHeight()) supported = true;
        if (!supported) {
            Log.e(TAG, "camera " + mId + ": unsupported JPEG size " + reader.getWidth() + "x" + reader.getHeight());
            return false;
        }
        Bitmap frame = Bitmap.createBitmap(rot % 180 == 0 ? fw : fh, rot % 180 == 0 ? fh : fw, Bitmap.Config.ARGB_8888);
        Bitmap scaled = null;
        try {
            if (!megler.CameraNative.render(h, frame, rot, false)) {
                Log.e(TAG, "camera " + mId + ": the still picture could not be taken from the frame");
                return false;
            }
            int width = rot % 180 == 0 ? reader.getWidth() : reader.getHeight();
            int height = rot % 180 == 0 ? reader.getHeight() : reader.getWidth();
            scaled = Bitmap.createScaledBitmap(frame, width, height, true);
            java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream(256 * 1024);
            if (!scaled.compress(Bitmap.CompressFormat.JPEG, quality, out)) {
                Log.e(TAG, "camera " + mId + ": JPEG encoding failed");
                return false;
            }
            if (!reader.meglerQueueJpeg(out.toByteArray(), timestamp)) {
                Log.w(TAG, "camera " + mId + ": JPEG reader could not accept the picture");
                return false;
            }
            return true;
        } finally {
            if (scaled != null && scaled != frame) scaled.recycle();
            frame.recycle();
        }
    }

    /**
     * What the camera's threads did, said every ten seconds while it streams: the pictures, the images given to readers and
     * how long each copy took, the previews drawn and how long drawing and posting took, and those not drawn because the one
     * before was still being drawn; with the core's count of pictures kept and of those dropped for coming too soon.
     */
    private final class Stats {
        long since, pictures, images, imageNs, previewsSkipped, lastKept, lastDropped;
        long previews, drawNs, postNs;              // the preview's thread's
        final long[] counts = new long[2];

        synchronized void drawn(long draw, long post) {
            previews++;
            drawNs += draw;
            postNs += post;
        }

        void maybeSay(long h) {
            long now = System.nanoTime();
            if (since == 0) since = now;
            if (now - since < 10_000_000_000L) return;
            megler.CameraNative.counts(h, counts);
            long kept = counts[0] - lastKept, dropped = counts[1] - lastDropped, shown, draw, post;
            synchronized (this) {
                shown = previews;
                draw = drawNs;
                post = postNs;
                previews = drawNs = postNs = 0;
            }
            if (pictures > 0 || kept > 0)
                Log.i(TAG, String.format(java.util.Locale.ROOT,
                        "camera %s, %.1f s: %d pictures from the core (it kept %d, dropped %d that came sooner than asked for); %d images to readers (%.1f ms each to copy); %d previews drawn (%.1f ms each to turn, %.1f to post), %d pictures not drawn while the one before was",
                        mId, (now - since) / 1e9, pictures, kept, dropped, images, images > 0 ? imageNs / 1e6 / images : 0.0, shown,
                        shown > 0 ? draw / 1e6 / shown : 0.0, shown > 0 ? post / 1e6 / shown : 0.0, previewsSkipped));
            lastKept = counts[0];
            lastDropped = counts[1];
            since = now;
            pictures = images = imageNs = previewsSkipped = 0;
        }
    }

    /** The result of a picture: the request's values said back, and the picture's own. */
    private TotalCaptureResult result(Pending p, long frame, long timestamp) {
        TotalCaptureResult r = new TotalCaptureResult((CameraMetadataNative) null, 0);
        for (Object k : p.request.getKeys()) {
            CaptureRequest.Key key = (CaptureRequest.Key) k;
            r.meglerSet(new CaptureResult.Key(key.getName(), Object.class), p.request.get(key));
        }
        int afState;
        synchronized (mLock) {
            afState = MeglerCameras.focuses(mInfo, mCaps) ? mAfState : CameraMetadata.CONTROL_AF_STATE_INACTIVE;
        }
        r.meglerSet(CaptureResult.SENSOR_TIMESTAMP, timestamp);
        r.meglerSet(CaptureResult.CONTROL_AF_STATE, afState);
        r.meglerSet(CaptureResult.CONTROL_AE_STATE, CameraMetadata.CONTROL_AE_STATE_CONVERGED);
        r.meglerSet(CaptureResult.CONTROL_AWB_STATE, CameraMetadata.CONTROL_AWB_STATE_CONVERGED);
        r.meglerSet(CaptureResult.FLASH_STATE, MeglerCameras.hasTorch(mInfo, mCaps) ? (mTorch ? CameraMetadata.FLASH_STATE_FIRED : CameraMetadata.FLASH_STATE_READY)
                                                                               : CameraMetadata.FLASH_STATE_UNAVAILABLE);
        r.meglerSet(CaptureResult.LENS_STATE, CameraMetadata.LENS_STATE_STATIONARY);
        r.meglerSet(CaptureResult.SENSOR_FRAME_DURATION, 33333333L);
        r.meglerSet(CaptureResult.SENSOR_EXPOSURE_TIME, 16666666L);
        r.meglerSet(CaptureResult.SENSOR_SENSITIVITY, 100);
        r.meglerSet(CaptureResult.REQUEST_PIPELINE_DEPTH, (byte) 3);
        r.meglerSet(CaptureResult.STATISTICS_FACE_DETECT_MODE, CameraMetadata.STATISTICS_FACE_DETECT_MODE_OFF);
        r.meglerFrom(mId, p.request, frame, p.sequence);
        return r;
    }

    // ---------------------------------------------------------------- the session

    /** A request waiting for its picture: its callback and executor, its sequence, and whether it ends the sequence. */
    private static final class Pending {
        final CaptureRequest request;
        final CameraCaptureSession.CaptureCallback callback;
        final Executor executor;
        final int sequence;
        final boolean last;

        Pending(CaptureRequest request, CameraCaptureSession.CaptureCallback callback, Executor executor, int sequence, boolean last) {
            this.request = request;
            this.callback = callback;
            this.executor = executor;
            this.sequence = sequence;
            this.last = last;
        }
    }

    final class Session extends CameraCaptureSession {
        final List<Surface> outputs;
        final List<Size> deferred;
        final CameraCaptureSession.StateCallback callback;
        final Executor executor;
        final ArrayDeque<Pending> queued = new ArrayDeque<>();
        Pending repeating;
        boolean closed;

        Session(List<Surface> outputs, List<Size> deferred, CameraCaptureSession.StateCallback callback, Executor executor) {
            this.outputs = outputs;
            this.deferred = deferred;
            this.callback = callback;
            this.executor = executor;
        }

        private void check(CaptureRequest request) {
            if (request == null) throw new IllegalArgumentException("request must not be null");
            synchronized (mLock) {
                if (closed || mClosed) throw new IllegalStateException("Session has been closed; further changes are illegal.");
            }
        }

        private void active(CaptureRequest request) {
            if (stream(this, request) && callback != null) executor.execute(() -> callback.onActive(this));
        }

        private int queue(List requests, CaptureCallback cb, Executor e) {
            if (requests == null || requests.isEmpty()) throw new IllegalArgumentException("Requests must have at least one element");
            for (Object r : requests) check((CaptureRequest) r);
            int sequence;
            synchronized (mLock) {
                sequence = mNextSequence++;
                for (int i = 0; i < requests.size(); i++) queued.add(new Pending((CaptureRequest) requests.get(i), cb, e, sequence, i == requests.size() - 1));
            }
            active((CaptureRequest) requests.get(0));
            return sequence;
        }

        private int repeat(List requests, CaptureCallback cb, Executor e) {
            if (requests == null || requests.isEmpty()) throw new IllegalArgumentException("Requests must have at least one element");
            CaptureRequest r = (CaptureRequest) requests.get(0);
            check(r);
            Pending last;
            int sequence;
            synchronized (mLock) {
                sequence = mNextSequence++;
                last = repeating;
                repeating = new Pending(r, cb, e, sequence, false);
            }
            ended(last);
            active(r);
            return sequence;
        }

        /** A repeating request replaced or stopped: its sequence ends at the last picture it had. */
        private void ended(Pending last) {
            if (last == null || last.callback == null) return;
            final long frame = mFrameNumber;
            last.executor.execute(() -> {
                if (frame > 0) last.callback.onCaptureSequenceCompleted(this, last.sequence, frame);
                else last.callback.onCaptureSequenceAborted(this, last.sequence);
            });
        }

        @Override public int capture(CaptureRequest request, CaptureCallback cb, Handler handler) {
            List<CaptureRequest> l = new ArrayList<>();
            l.add(request);
            return queue(l, cb, executorOf(handler));
        }
        @Override public int captureBurst(List requests, CaptureCallback cb, Handler handler) { return queue(requests, cb, executorOf(handler)); }
        @Override public int captureSingleRequest(CaptureRequest request, Executor e, CaptureCallback cb) {
            List<CaptureRequest> l = new ArrayList<>();
            l.add(request);
            return queue(l, cb, e);
        }
        @Override public int captureBurstRequests(List requests, Executor e, CaptureCallback cb) { return queue(requests, cb, e); }
        @Override public int setRepeatingRequest(CaptureRequest request, CaptureCallback cb, Handler handler) {
            List<CaptureRequest> l = new ArrayList<>();
            l.add(request);
            return repeat(l, cb, executorOf(handler));
        }
        @Override public int setSingleRepeatingRequest(CaptureRequest request, Executor e, CaptureCallback cb) {
            List<CaptureRequest> l = new ArrayList<>();
            l.add(request);
            return repeat(l, cb, e);
        }
        @Override public int setRepeatingBurst(List requests, CaptureCallback cb, Handler handler) { return repeat(requests, cb, executorOf(handler)); }
        @Override public int setRepeatingBurstRequests(List requests, Executor e, CaptureCallback cb) { return repeat(requests, cb, e); }

        @Override public void stopRepeating() {
            Pending last;
            synchronized (mLock) {
                if (closed) throw new IllegalStateException("Session has been closed; further changes are illegal.");
                last = repeating;
                repeating = null;
            }
            ended(last);
            if (callback != null) executor.execute(() -> callback.onReady(this));
        }

        @Override public void abortCaptures() {
            List<Pending> dropped;
            synchronized (mLock) {
                if (closed) throw new IllegalStateException("Session has been closed; further changes are illegal.");
                dropped = new ArrayList<>(queued);
                queued.clear();
            }
            for (Pending p : dropped)
                if (p.last && p.callback != null) p.executor.execute(() -> p.callback.onCaptureSequenceAborted(this, p.sequence));
            if (callback != null) executor.execute(() -> callback.onReady(this));
        }

        @Override public void close() {
            synchronized (mLock) {
                if (mSession == this) mSession = null;
            }
            closeQuietly();
        }

        void closeQuietly() {
            Pending last;
            synchronized (mLock) {
                if (closed) return;
                closed = true;
                last = repeating;
                repeating = null;
                queued.clear();
            }
            ended(last);
            if (callback != null) executor.execute(() -> callback.onClosed(this));
        }

        @Override public CameraDevice getDevice() { return MeglerCameraDevice.this; }
        @Override public Surface getInputSurface() { return null; }
        @Override public boolean isReprocessable() { return false; }
        @Override public void prepare(Surface surface) { if (callback != null) executor.execute(() -> callback.onSurfacePrepared(this, surface)); }
        @Override public void prepare(int maxCount, Surface surface) { prepare(surface); }
        @Override public void finalizeOutputConfigurations(List outputs) {
            if (outputs == null) return;
            synchronized (mLock) {
                for (Object o : outputs)
                    for (Object s : ((OutputConfiguration) o).getSurfaces()) if (s != null && !this.outputs.contains(s)) this.outputs.add((Surface) s);
            }
        }
        @Override public void tearDown(Surface surface) {}
    }
}
