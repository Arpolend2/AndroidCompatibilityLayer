// Build with Qt Core, Gui, Multimedia, Multimedia private headers and camera_host.moc.
#define AURORA_CAMERA_TEST
#include "../camera_host.cpp"

#include <QCoreApplication>
#include <QBuffer>
#include <QPointer>
#include <QCameraControl>
#include <QCameraLocksControl>
#include <QCameraImageCaptureControl>
#include <QCameraViewfinderSettingsControl2>
#include <QImageEncoderControl>
#include <QMediaService>
#include <private/qmediaserviceprovider_p.h>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <thread>

namespace {
struct Received {
    int pictures = 0;
    int stopped = 0;
    std::vector<uint8_t> data;
};

void MEGLER_CB receive(void *context, const megler_camera_frame *frame)
{
    Received *r = static_cast<Received *>(context);
    if (!frame) {
        ++r->stopped;
        return;
    }
    assert(frame->width == 2 && frame->height == 2);
    assert(frame->y_stride == 2 && frame->uv_stride == 2);
    r->data.assign(frame->y, frame->y + 4);
    r->data.insert(r->data.end(), frame->uv, frame->uv + 2);
    ++r->pictures;
}

struct BlockingCallback {
    std::mutex mutex;
    std::condition_variable cv;
    bool entered = false;
    bool released = false;
    int calls = 0;
    int stopped = 0;
};

void MEGLER_CB receiveBlocking(void *context, const megler_camera_frame *frame)
{
    BlockingCallback *state = static_cast<BlockingCallback *>(context);
    std::unique_lock<std::mutex> lock(state->mutex);
    ++state->calls;
    if (!frame) ++state->stopped;
    state->entered = true;
    state->cv.notify_all();
    state->cv.wait(lock, [state] { return state->released; });
}

void MEGLER_CB focusResult(void *context, bool focused)
{
    int *result = static_cast<int *>(context);
    *result += focused ? 1 : 10;
}

struct JpegOutput {
    QByteArray bytes;
    bool accept = true;
};

bool MEGLER_CB collectJpeg(void *context, const uint8_t *bytes, size_t size)
{
    JpegOutput *output = static_cast<JpegOutput *>(context);
    if (!output->accept) return false;
    output->bytes.append(reinterpret_cast<const char *>(bytes), static_cast<int>(size));
    return true;
}

class TestCameraControl : public QCameraControl {
public:
    QCamera::State currentState = QCamera::UnloadedState;
    QCamera::Status currentStatus = QCamera::UnloadedStatus;
    QCamera::CaptureModes mode = QCamera::CaptureViewfinder;
    int stops = 0;
    int unloads = 0;
    std::function<void()> onActive;
    QCamera::State state() const override { return currentState; }
    QCamera::Status status() const override { return currentStatus; }
    void setState(QCamera::State value) override {
        if (value == QCamera::LoadedState) ++stops;
        if (value == QCamera::UnloadedState) ++unloads;
        currentState = value;
        setStatus(value == QCamera::ActiveState ? QCamera::ActiveStatus :
                  value == QCamera::LoadedState ? QCamera::LoadedStatus : QCamera::UnloadedStatus);
        emit stateChanged(value);
        if (value == QCamera::ActiveState && onActive) onActive();
    }
    void setStatus(QCamera::Status value) {
        currentStatus = value;
        emit statusChanged(value);
    }
    QCamera::CaptureModes captureMode() const override { return mode; }
    void setCaptureMode(QCamera::CaptureModes value) override {
        mode = value;
        emit captureModeChanged(value);
    }
    bool isCaptureModeSupported(QCamera::CaptureModes) const override { return true; }
    bool canChangeProperty(PropertyChangeType, QCamera::Status) const override { return false; }
};

class TestLocksControl : public QCameraLocksControl {
public:
    QCamera::LockStatus current = QCamera::Unlocked;
    int searches = 0;
    QCamera::LockTypes supportedLocks() const override { return QCamera::LockFocus; }
    QCamera::LockStatus lockStatus(QCamera::LockType) const override { return current; }
    void searchAndLock(QCamera::LockTypes) override {
        ++searches;
        current = QCamera::Searching;
        emit lockStatusChanged(QCamera::LockFocus, current, QCamera::UserRequest);
        QTimer::singleShot(10, this, [this] {
            current = QCamera::Locked;
            emit lockStatusChanged(QCamera::LockFocus, current, QCamera::LockAcquired);
        });
    }
    void unlock(QCamera::LockTypes) override {
        current = QCamera::Unlocked;
        emit lockStatusChanged(QCamera::LockFocus, current, QCamera::UserRequest);
    }
};

class TestCaptureControl : public QCameraImageCaptureControl {
public:
    explicit TestCaptureControl(TestCameraControl *camera) : camera(camera) {}
    TestCameraControl *camera;
    bool ready = true;
    bool fail = false;
    bool disappear = false;
    int captures = 0;
    QSize imageSize = QSize(2, 2);
    bool isReadyForCapture() const override { return ready; }
    void setReady(bool value) {
        ready = value;
        emit readyForCaptureChanged(value);
    }
    QCameraImageCapture::DriveMode driveMode() const override { return QCameraImageCapture::SingleImageCapture; }
    void setDriveMode(QCameraImageCapture::DriveMode) override {}
    void cancelCapture() override {}
    int capture(const QString &path) override {
        ++captures;
        assert(ready && camera->status() == QCamera::ActiveStatus);
        assert(camera->captureMode().testFlag(QCamera::CaptureStillImage));
        const int id = captures;
        if (fail) {
            emit error(id, QCameraImageCapture::NotReadyError, QStringLiteral("not ready"));
        } else if (disappear) {
            QTimer::singleShot(0, this, [this] { camera->setStatus(QCamera::UnavailableStatus); });
        } else {
            QImage image(imageSize, QImage::Format_RGB32);
            image.fill(Qt::red);
            emit imageCaptured(id, image);
            QTimer::singleShot(0, this, [this, path, image, id] {
                assert(image.save(path, "JPEG"));
                emit imageSaved(id, path);
            });
        }
        return id;
    }
};

class TestViewfinderControl : public QCameraViewfinderSettingsControl2 {
public:
    QCameraViewfinderSettings settings;
    bool writable = true;
    QList<QCameraViewfinderSettings> supportedViewfinderSettings() const override { return {}; }
    QCameraViewfinderSettings viewfinderSettings() const override { return settings; }
    void setViewfinderSettings(const QCameraViewfinderSettings &value) override {
        if (writable) settings = value;
    }
};

class TestImageEncoder : public QImageEncoderControl {
public:
    TestImageEncoder(TestCaptureControl *capture, TestViewfinderControl *viewfinder)
        : capture(capture), viewfinder(viewfinder) {}
    TestCaptureControl *capture;
    TestViewfinderControl *viewfinder;
    QImageEncoderSettings settings;
    QStringList supportedImageCodecs() const override { return {QStringLiteral("jpeg")}; }
    QString imageCodecDescription(const QString &) const override { return QStringLiteral("JPEG"); }
    QList<QSize> supportedResolutions(const QImageEncoderSettings &, bool *continuous) const override {
        if (continuous) *continuous = false;
        return {QSize(2, 2)};
    }
    QImageEncoderSettings imageSettings() const override { return settings; }
    void setImageSettings(const QImageEncoderSettings &value) override {
        assert(capture->camera->state() == QCamera::UnloadedState);
        settings = value;
        capture->imageSize = value.resolution();
        viewfinder->settings.setResolution(value.resolution());
        capture->setReady(false);
        QTimer::singleShot(10, capture, [this] { capture->setReady(true); });
    }
};

class TestCameraService : public QMediaService {
public:
    TestCameraService() : QMediaService(nullptr), capture(&camera), encoder(&capture, &viewfinder) {}
    TestCameraControl camera;
    TestLocksControl locks;
    TestCaptureControl capture;
    TestViewfinderControl viewfinder;
    TestImageEncoder encoder;
    QMediaControl *requestControl(const char *name) override {
        if (!std::strcmp(name, QCameraControl_iid)) return &camera;
        if (!std::strcmp(name, QCameraLocksControl_iid)) return &locks;
        if (!std::strcmp(name, QCameraImageCaptureControl_iid)) return &capture;
        if (!std::strcmp(name, QImageEncoderControl_iid)) return &encoder;
        if (!std::strcmp(name, QCameraViewfinderSettingsControl2_iid)) return &viewfinder;
        return nullptr;
    }
    void releaseControl(QMediaControl *) override {}
};

class TestCameraProvider : public QMediaServiceProvider {
public:
    TestCameraService service;
    QMediaService *requestService(const QByteArray &, const QMediaServiceProviderHint &) override { return &service; }
    void releaseService(QMediaService *) override {}
};

void testNativeCaptureStates()
{
    TestCameraProvider provider;
    QMediaServiceProvider *previous = QMediaServiceProvider::defaultServiceProvider();
    QMediaServiceProvider::setDefaultServiceProvider(&provider);
    {
        QCamera device;
        QCameraImageCapture capture(&device);
        Surface surface;
        Received received;
        Camera camera;
        camera.device = &device;
        camera.surface = &surface;
        camera.imageCapture = &capture;
        camera.jpegCodec = QStringLiteral("jpeg");
        camera.pictureSizes.append(QSize(2, 2));
        camera.observedDefault = true;
        camera.caps.size_count = 1;
        camera.caps.sizes[0] = {2, 2, 30, 30};
        Worker worker;
        worker.addTestCamera(&camera);
        device.load();
        assert(worker.start(&camera, 2, 2, 30, receive, &received));
        assert(device.captureMode() == QCamera::CaptureStillImage);
        JpegOutput output;
        assert(worker.capture(&camera, 2, 2, 90, 0, collectJpeg, &output));
        assert(provider.service.camera.unloads == 1 && provider.service.camera.stops == 1);
        assert(!camera.configuringStill);
        assert(QImage::fromData(output.bytes, "JPEG").size() == QSize(2, 2));
        assert(device.status() == QCamera::ActiveStatus);

        device.searchAndLock(QCamera::LockFocus);
        assert(worker.waitForCapture(&camera, 200));
        assert(device.lockStatus() == QCamera::Locked);
        assert(worker.capture(&camera, 2, 2, 80, 0, collectJpeg, &output));
        assert(provider.service.locks.searches == 2 && device.lockStatus() == QCamera::Locked);
        device.unlock();
        assert(worker.capture(&camera, 2, 2, 90, 0, collectJpeg, &output));
        const int configuredUnloads = provider.service.camera.unloads;
        provider.service.capture.fail = true;
        assert(!worker.capture(&camera, 2, 2, 90, 0, collectJpeg, &output));
        provider.service.capture.fail = false;
        assert(worker.capture(&camera, 2, 2, 90, 0, collectJpeg, &output));
        assert(provider.service.camera.unloads == configuredUnloads);

        device.stop();
        device.setCaptureMode(QCamera::CaptureViewfinder);
        device.start();
        assert(worker.capture(&camera, 2, 2, 90, 0, collectJpeg, &output));
        assert(device.captureMode() == QCamera::CaptureStillImage);
        assert(device.status() == QCamera::ActiveStatus);

        device.stop();
        device.setCaptureMode(QCamera::CaptureStillImage);
        device.start();
        provider.service.capture.setReady(false);
        QTimer::singleShot(10, &device, [&] {
            provider.service.camera.setStatus(QCamera::StartingStatus);
            provider.service.capture.setReady(true);
            QTimer::singleShot(10, &device, [&] { provider.service.camera.setStatus(QCamera::ActiveStatus); });
        });
        assert(worker.waitForCapture(&camera, 200));
        provider.service.capture.setReady(false);
        assert(!worker.waitForCapture(&camera, 20));

        provider.service.capture.setReady(true);
        provider.service.capture.disappear = true;
        QElapsedTimer elapsed;
        elapsed.start();
        assert(!worker.capture(&camera, 2, 2, 90, 0, collectJpeg, &output));
        assert(elapsed.elapsed() < 1000);

        provider.service.camera.setStatus(QCamera::ActiveStatus);
        QTimer::singleShot(0, &device, [&] {
            emit provider.service.camera.error(QCamera::CameraError, QStringLiteral("device lost"));
        });
        const int capturesBeforeError = provider.service.capture.captures;
        elapsed.restart();
        provider.service.capture.setReady(false);
        assert(!worker.capture(&camera, 2, 2, 80, 0, collectJpeg, &output));
        assert(elapsed.elapsed() < 1000);
        assert(provider.service.capture.captures == capturesBeforeError);
        assert(!worker.waitFor(&device, QCamera::ActiveStatus, 20));
    }
    QMediaServiceProvider::setDefaultServiceProvider(previous);
}

void testDefaultViewfinderSettings()
{
    const QSize nativeSizes[] = {QSize(3840, 2160), QSize(2592, 1944)};
    const QSize stillSizes[] = {QSize(4224, 3136), QSize(2592, 1944)};
    for (int i = 0; i < 2; ++i) {
        TestCameraProvider provider;
        QMediaServiceProvider *previous = QMediaServiceProvider::defaultServiceProvider();
        QMediaServiceProvider::setDefaultServiceProvider(&provider);
        {
            QCamera device;
            QCameraImageCapture capture(&device);
            Surface surface;
            Received received;
            Camera camera;
            camera.device = &device;
            camera.surface = &surface;
            camera.imageCapture = &capture;
            camera.jpegCodec = QStringLiteral("jpeg");
            camera.pictureSizes.append(stillSizes[i]);
            if (nativeSizes[i] != stillSizes[i]) camera.pictureSizes.append(nativeSizes[i]);
            camera.observedDefault = true;
            camera.defaultViewfinder.setResolution(nativeSizes[i]);
            camera.defaultViewfinder.setPixelFormat(QVideoFrame::Format_NV12);
            camera.defaultViewfinder.setMinimumFrameRate(30);
            camera.defaultViewfinder.setMaximumFrameRate(30);
            const QSize preview = nativeSizes[i] / 2;
            camera.caps.size_count = 1;
            camera.caps.sizes[0] = {preview.width(), preview.height(), 30, 30};
            Worker worker;
            device.load();
            assert(worker.start(&camera, preview.width(), preview.height(), 30, receive, &received));
            assert(capture.encodingSettings().resolution() == nativeSizes[i]);
            assert(device.viewfinderSettings() == camera.defaultViewfinder);
            assert(worker.applyStillSettings(&camera, stillEncoding(camera.jpegCodec, stillSizes[i], 80)));
            assert(capture.encodingSettings().resolution() == stillSizes[i]);
            assert(device.viewfinderSettings() == camera.defaultViewfinder);
            assert(device.status() == QCamera::ActiveStatus);

            worker.stop(&camera);
            device.unload();
            provider.service.viewfinder.settings = QCameraViewfinderSettings();
            assert(worker.start(&camera, preview.width(), preview.height(), 30, receive, &received));
            assert(device.viewfinderSettings() == camera.defaultViewfinder);
            assert(capture.encodingSettings().resolution() == nativeSizes[i]);
            worker.stop(&camera);
        }
        QMediaServiceProvider::setDefaultServiceProvider(previous);
    }
}

void testReadOnlyViewfinderCapture()
{
    const QSize nativeSizes[] = {QSize(3840, 2160), QSize(2592, 1944)};
    const QSize stillSizes[] = {QSize(4224, 3136), QSize(2592, 1944)};
    for (int i = 0; i < 2; ++i) {
        TestCameraProvider provider;
        QMediaServiceProvider *previous = QMediaServiceProvider::defaultServiceProvider();
        QMediaServiceProvider::setDefaultServiceProvider(&provider);
        {
            QCamera device;
            QCameraImageCapture capture(&device);
            Surface surface;
            Camera camera;
            camera.device = &device;
            camera.surface = &surface;
            camera.imageCapture = &capture;
            camera.jpegCodec = QStringLiteral("jpeg");
            camera.observedDefault = true;
            camera.defaultViewfinder.setResolution(nativeSizes[i]);
            camera.defaultViewfinder.setPixelFormat(QVideoFrame::Format_NV12);
            camera.defaultViewfinder.setMinimumFrameRate(30);
            camera.defaultViewfinder.setMaximumFrameRate(30);
            camera.pictureSizes.append(stillSizes[i]);
            if (nativeSizes[i] != stillSizes[i]) camera.pictureSizes.append(nativeSizes[i]);
            const QSize preview = nativeSizes[i] / 2;
            camera.caps.size_count = 1;
            camera.caps.sizes[0] = {preview.width(), preview.height(), 30, 30};
            provider.service.viewfinder.settings = camera.defaultViewfinder;
            provider.service.viewfinder.writable = false;
            auto present = [&] {
                const QSize size = device.viewfinderSettings().resolution();
                QVideoFrame frame(size.width() * size.height() * 3 / 2, size,
                                  size.width(), QVideoFrame::Format_NV12);
                assert(frame.map(QAbstractVideoBuffer::WriteOnly));
                std::memset(frame.bits(), 0, frame.mappedBytes());
                frame.unmap();
                assert(surface.present(frame));
            };
            provider.service.camera.onActive = present;
            struct Preview {
                QSize size;
                int frames = 0;
                int stopped = 0;
            } received;
            received.size = preview;
            auto receivePreview = [](void *context, const megler_camera_frame *frame) {
                Preview *state = static_cast<Preview *>(context);
                if (!frame) { ++state->stopped; return; }
                assert(QSize(frame->width, frame->height) == state->size);
                ++state->frames;
            };
            Worker worker;
            worker.addTestCamera(&camera);
            device.load();
            assert(worker.start(&camera, preview.width(), preview.height(), 30, receivePreview, &received));
            assert(device.viewfinderSettings().resolution() == nativeSizes[i]);
            present();
            assert(received.frames == 1 && received.stopped == 0);
            QObject::connect(&capture, &QCameraImageCapture::imageSaved, &device,
                             [&](int, const QString &) {
                JpegOutput nested;
                assert(!worker.capture(&camera, stillSizes[i].width(), stillSizes[i].height(),
                                       90, 0, collectJpeg, &nested));
            });
            JpegOutput output;
            assert(worker.capture(&camera, stillSizes[i].width(), stillSizes[i].height(),
                                  90, 0, collectJpeg, &output));
            assert(QImage::fromData(output.bytes, "JPEG").size() == stillSizes[i]);
            assert(device.viewfinderSettings().resolution() == nativeSizes[i]);
            assert(!camera.capturing && !camera.configuringStill);
            present();
            assert(received.frames == 2 && received.stopped == 0);

            provider.service.capture.fail = true;
            JpegOutput failed;
            assert(!worker.capture(&camera, stillSizes[i].width(), stillSizes[i].height(),
                                   80, 0, collectJpeg, &failed));
            assert(failed.bytes.isEmpty());
            assert(device.viewfinderSettings().resolution() == nativeSizes[i]);
            present();
            assert(received.frames == 3 && received.stopped == 0);
            provider.service.capture.fail = false;
            JpegOutput retry;
            assert(worker.capture(&camera, stillSizes[i].width(), stillSizes[i].height(),
                                  90, 0, collectJpeg, &retry));
            assert(QImage::fromData(retry.bytes, "JPEG").size() == stillSizes[i]);
            present();
            assert(received.frames == 4 && received.stopped == 0);
            worker.stop(&camera);
        }
        QMediaServiceProvider::setDefaultServiceProvider(previous);
    }
}

void testStillCaptureHelpers()
{
    assert(validPictureSize(QSize(4032, 3024)));
    assert(!validPictureSize(QSize(0, 480)));
    assert(!validPictureSize(QSize(16385, 100)));
    assert(!validPictureSize(QSize(10001, 10000)));
    assert(normalizePictureSizes({}).isEmpty());
    const QList<QSize> sizes = normalizePictureSizes(
        { QSize(1920, 1080), QSize(4032, 3024), QSize(4032, 3024), QSize(0, 720), QSize(1280, 720) });
    assert(sizes.size() == 3 && sizes[0] == QSize(4032, 3024) &&
           sizes[1] == QSize(1920, 1080) && sizes[2] == QSize(1280, 720));

    const QByteArray source = QByteArray::fromHex("ffd8ffd9");
    const int rotations[] = { 0, 90, 180, 270 };
    const int orientations[] = { 1, 6, 3, 8 };
    for (int i = 0; i < 4; ++i) {
        QBuffer file;
        file.setData(source);
        assert(file.open(QIODevice::ReadOnly));
        JpegOutput output;
        assert(forwardJpeg(&file, rotations[i], collectJpeg, &output));
        assert(output.bytes.size() == source.size() + 36);
        assert(output.bytes.startsWith(QByteArray::fromHex("ffd8ffe10022")));
        assert(output.bytes.mid(6, 6) == QByteArray("Exif\0\0", 6));
        assert(static_cast<uint8_t>(output.bytes[30]) == orientations[i]);
        assert(output.bytes.endsWith(QByteArray::fromHex("ffd9")));
    }

    QBuffer invalid;
    invalid.setData(QByteArray::fromHex("ffd9ffd8"));
    assert(invalid.open(QIODevice::ReadOnly));
    JpegOutput output;
    assert(!forwardJpeg(&invalid, 0, collectJpeg, &output));
    QBuffer invalidRotation;
    invalidRotation.setData(source);
    assert(invalidRotation.open(QIODevice::ReadOnly));
    assert(!forwardJpeg(&invalidRotation, 45, collectJpeg, &output));
    QBuffer refused;
    refused.setData(source);
    assert(refused.open(QIODevice::ReadOnly));
    output.accept = false;
    assert(!forwardJpeg(&refused, 0, collectJpeg, &output));
}

}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testStillCaptureHelpers();
    testNativeCaptureStates();
    testDefaultViewfinderSettings();
    testReadOnlyViewfinderCapture();
    Surface surface;
    Received r;
    QVideoFrame frame(6, QSize(2, 2), 2, QVideoFrame::Format_NV21);
    assert(frame.map(QAbstractVideoBuffer::WriteOnly));
    const uint8_t bytes[] = {1, 2, 3, 4, 6, 5};
    std::memcpy(frame.bits(), bytes, sizeof(bytes));
    frame.unmap();
    surface.enable(receive, &r, 2, 2);
    assert(surface.present(frame));
    assert(r.pictures == 1);
    assert((r.data == std::vector<uint8_t>{1, 2, 3, 4, 5, 6}));
    surface.disable();
    assert(surface.present(frame));
    assert(r.pictures == 1);
    surface.enable(receive, &r, 4, 2);
    assert(!surface.present(frame));
    assert(r.stopped == 1);
    assert(surface.present(frame));
    assert(r.stopped == 1);

    ProbeStats stats;
    stats.observe(QSize(2, 2), 0);
    stats.observe(QSize(2, 2), 100000);
    assert(!stats.observedFps());
    megler_camera_caps observed = {};
    assert(!capsFromProbe(stats, &observed) && observed.size_count == 0);
    stats.observe(QSize(2, 2), 200000);
    assert(stats.observedFps() == 10);
    assert(capsFromProbe(stats, &observed));
    assert(observed.size_count == 1 && observed.sizes[0].width == 2 &&
           observed.sizes[0].height == 2 && observed.sizes[0].min_fps == 10 &&
           observed.sizes[0].max_fps == 10);
    stats.observe(QSize(4, 2), 300000);
    assert(!stats.observedFps() && stats.frames == 1 && stats.size == QSize(4, 2));
    stats.observe(QSize(4, 2), 200000);
    assert(!stats.observedFps() && stats.frames == 1);
    stats.observe(QSize(3, 2), 300000);
    stats.observe(QSize(3, 2), 400000);
    stats.observe(QSize(3, 2), 500000);
    assert(!capsFromProbe(stats, &observed));

    assert(outputFactor(QSize(1280, 720)) == 1 && outputFactor(QSize(1920, 1080)) == 1);
    assert(outputFactor(QSize(3840, 2160)) == 2 && outputFactor(QSize(2592, 1944)) == 2);
    assert(outputFactor(QSize(3842, 2160)) == 0 && outputFactor(QSize(4096, 3072)) == 0);
    assert(outputFactor(QSize(2590, 1944)) == 0 && outputFactor(QSize(0, 0)) == 0);
    QList<QCameraViewfinderSettings> settings;
    megler_camera_caps selected = {};
    collectCaps(&settings, &selected);
    assert(selected.size_count == 0);
    QCameraViewfinderSettings unknownRate;
    unknownRate.setResolution(640, 480);
    unknownRate.setPixelFormat(QVideoFrame::Format_NV12);
    settings.append(unknownRate);
    collectCaps(&settings, &selected);
    assert(selected.size_count == 0);
    assert(std::strcmp(settingRejection(unknownRate), "missing or invalid frame rate") == 0);
    QCameraViewfinderSettings planar;
    planar.setResolution(640, 480);
    planar.setPixelFormat(QVideoFrame::Format_YUV420P);
    planar.setMinimumFrameRate(15);
    planar.setMaximumFrameRate(30);
    settings.append(planar);
    collectCaps(&settings, &selected);
    assert(selected.size_count == 1 && selected.sizes[0].width == 640 &&
           selected.sizes[0].min_fps == 15 && selected.sizes[0].max_fps == 30);

    QVideoFrame planarFrame(6, QSize(2, 2), 2, QVideoFrame::Format_YUV420P);
    assert(planarFrame.map(QAbstractVideoBuffer::WriteOnly));
    const uint8_t planarBytes[] = {1, 2, 3, 4, 5, 6};
    std::memcpy(planarFrame.bits(), planarBytes, sizeof(planarBytes));
    planarFrame.unmap();
    surface.enable(receive, &r, 2, 2);
    assert(surface.present(planarFrame));
    assert((r.data == std::vector<uint8_t>{1, 2, 3, 4, 5, 6}));
    surface.disable();
    QVideoFrame yvFrame(6, QSize(2, 2), 2, QVideoFrame::Format_YV12);
    assert(yvFrame.map(QAbstractVideoBuffer::WriteOnly));
    std::memcpy(yvFrame.bits(), bytes, sizeof(bytes));
    yvFrame.unmap();
    surface.enable(receive, &r, 2, 2);
    assert(surface.present(yvFrame));
    assert((r.data == std::vector<uint8_t>{1, 2, 3, 4, 5, 6}));
    surface.disable();
    surface.beginProbe();
    assert(surface.present(planarFrame));
    QThread::msleep(110);
    assert(surface.present(planarFrame));
    QThread::msleep(110);
    assert(surface.present(planarFrame));
    ProbeStats receivedProbe = surface.probeState(nullptr);
    megler_camera_caps measured = {};
    assert(capsFromProbe(receivedProbe, &measured));
    assert(measured.sizes[0].width == 2 && measured.sizes[0].height == 2 &&
           measured.sizes[0].min_fps > 0);
    surface.endProbe();
    surface.beginProbe();
    QVideoFrame rgb(16, QSize(2, 2), 8, QVideoFrame::Format_RGB32);
    assert(!surface.present(rgb));
    QString probeError;
    assert(!surface.probeState(&probeError).frames && !probeError.isEmpty());
    surface.endProbe();

    BlockingCallback blocking;
    surface.enable(receiveBlocking, &blocking, 2, 2);
    std::thread producer([&] { assert(surface.present(frame)); });
    {
        std::unique_lock<std::mutex> lock(blocking.mutex);
        blocking.cv.wait(lock, [&] { return blocking.entered; });
    }
    std::thread stopper([&] { surface.disable(); });
    {
        std::lock_guard<std::mutex> lock(blocking.mutex);
        blocking.released = true;
        blocking.cv.notify_all();
    }
    producer.join();
    stopper.join();
    assert(surface.present(frame));
    assert(blocking.calls == 1);

    megler_camera_host host = auroraCameraHost();
    megler_camera_info infoResult = {};
    megler_camera_caps caps = {};
    int error = MEGLER_CAMERA_OK;
    assert(!host.info(host.user, -1, &infoResult));
    assert(!host.open(host.user, -1, &caps, &error));
    assert(error == MEGLER_CAMERA_FAILED && caps.why[0]);
    assert(!host.focus(host.user, nullptr, MEGLER_CAMERA_FOCUS_ONCE, nullptr, nullptr));
    assert(host.focus(host.user, nullptr, MEGLER_CAMERA_FOCUS_NONE, nullptr, nullptr));

    Worker *cameraWorker = static_cast<Worker *>(host.user);
    Camera *camera = nullptr;
    QPointer<QCamera> device;
    QPointer<Surface> cameraSurface;
    BlockingCallback pending;
    assert(cameraWorker->call([&] {
        camera = new Camera;
        camera->device = new QCamera;
        camera->surface = new Surface;
        camera->surface->enable(receiveBlocking, &pending, 2, 2);
        device = camera->device;
        cameraSurface = camera->surface;
        cameraWorker->addTestCamera(camera);
    }));
    int focused = 0;
    assert(!host.focus(host.user, camera, MEGLER_CAMERA_FOCUS_ONCE, focusResult, &focused));
    assert(cameraWorker->call([&] {
        camera->focusDone = focusResult;
        camera->focusCore = &focused;
        cameraWorker->testCompleteFocus(camera, true);
        cameraWorker->testCompleteFocus(camera, false);
    }));
    assert(focused == 1);
    assert(cameraWorker->call([&] {
        camera->focusDone = focusResult;
        camera->focusCore = &focused;
    }));
    assert(host.focus(host.user, camera, MEGLER_CAMERA_FOCUS_NONE, nullptr, nullptr));
    assert(cameraWorker->call([&] { cameraWorker->testCompleteFocus(camera, true); }));
    assert(focused == 1);
    Surface *surfacePointer = cameraSurface.data();
    std::thread delivering([&] { assert(surfacePointer->present(frame)); });
    {
        std::unique_lock<std::mutex> lock(pending.mutex);
        pending.cv.wait(lock, [&] { return pending.entered; });
    }

    std::mutex shutdownMutex;
    std::condition_variable shutdownCv;
    bool shutdownStarted = false, shutdownFinished = false;
    std::thread shutdown([&] {
        {
            std::lock_guard<std::mutex> lock(shutdownMutex);
            shutdownStarted = true;
            shutdownCv.notify_all();
        }
        auroraCameraShutdown();
        {
            std::lock_guard<std::mutex> lock(shutdownMutex);
            shutdownFinished = true;
            shutdownCv.notify_all();
        }
    });
    {
        std::unique_lock<std::mutex> lock(shutdownMutex);
        shutdownCv.wait(lock, [&] { return shutdownStarted; });
        assert(!shutdownCv.wait_for(lock, std::chrono::milliseconds(100), [&] { return shutdownFinished; }));
    }
    megler_camera_caps lateCaps = {};
    int lateError = MEGLER_CAMERA_OK;
    void *lateCamera = nullptr;
    std::thread lateOpen([&] { lateCamera = host.open(host.user, 0, &lateCaps, &lateError); });
    {
        std::lock_guard<std::mutex> lock(pending.mutex);
        pending.released = true;
        pending.cv.notify_all();
    }
    delivering.join();
    shutdown.join();
    lateOpen.join();
    assert(shutdownFinished && device.isNull() && cameraSurface.isNull());
    assert(pending.calls == 2 && pending.stopped == 1);
    assert(!lateCamera && lateError == MEGLER_CAMERA_FAILED &&
           std::strstr(lateCaps.why, "shut down"));
    assert(!cameraWorker->thread()->isRunning());
    assert(host.count(host.user) == 0);
    assert(!host.info(host.user, 0, &infoResult));
    std::memset(&caps, 0, sizeof(caps));
    error = MEGLER_CAMERA_OK;
    assert(!host.open(host.user, 0, &caps, &error));
    assert(error == MEGLER_CAMERA_FAILED && std::strstr(caps.why, "shut down"));
    assert(!host.start(host.user, camera, 2, 2, 30, receive, &r));
    host.stop(host.user, camera);
    host.close(host.user, camera);
    auroraCameraShutdown();
}
