#include "../preview_gpu_canvas.h"
#include "../native_scene_unsupported.h"
#include "../preview_gpu_metrics.h"
#include "../preview_video_bitmap_metrics.h"
#include "../preview_gpu_pixels.h"
#include "../preview_gpu_snapshot.h"
#include "../preview_frame.h"
#include "../preview_scene_segment.h"
#include "../../core/src/mg_core.h"
#include "../../core/src/drivers/mg_java_gfx.h"
#include "../../core/src/drivers/mg_java.h"
#include "../../core/tests/mg_gfx_standin.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPainter>
#include <QRegion>
#include <QQuickWindow>
#include <QThread>
#include <QVariantMap>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <functional>
#include <mutex>
#include <thread>

namespace {
std::atomic<int> metricReports{0};
std::atomic<bool> metricReportOnWorker{false};
QThread *metricCaller = nullptr;
QMutex metricReportMutex;
QString lastMetricReport;
int sceneFilterWarnings = 0;
QStringList unsupportedDiagnostics;

void captureUnsupportedDiagnostic(QtMsgType, const QMessageLogContext &, const QString &message)
{
    if (message.startsWith(QLatin1String("Native scene signals:")) ||
        message.startsWith(QLatin1String("Native scene omits unsupported operation:")))
        unsupportedDiagnostics.append(message);
}

void captureSceneFilterWarning(QtMsgType, const QMessageLogContext &, const QString &message)
{
    if (message == QLatin1String("Native scene omits unsupported operation: bitmap filter SRC_OUT"))
        ++sceneFilterWarnings;
}

void captureMetric(QtMsgType, const QMessageLogContext &, const QString &message)
{
    if (message.startsWith(QLatin1String("GPU Canvas performance: "))) {
        metricReportOnWorker.store(QThread::currentThread() != metricCaller);
        QMutexLocker lock(&metricReportMutex);
        lastMetricReport = message;
        metricReports.fetch_add(1);
    }
}

struct PresentedTexture {
    uint32_t texture = 0;
    int width = 0;
    int height = 0;
    int presents = 0;
    int releases = 0;
    std::function<void()> onPresent;
};

struct PresentedPixels {
    QByteArray pixels;
    int calls = 0;
    bool accept = true;
};

struct RejectedGpuFrame {
    PresentedPixels cpu;
    int gpuCalls = 0;
};

bool MEGLER_CB rejectGpuFrame(void *user, uint32_t, int, int)
{
    ++static_cast<RejectedGpuFrame *>(user)->gpuCalls;
    return false;
}

bool MEGLER_CB presentPixels(void *user, const void *pixels, int width, int height, int stride)
{
    PresentedPixels *result = static_cast<PresentedPixels *>(user);
    ++result->calls;
    if (!result->accept)
        return false;
    result->pixels = QByteArray(static_cast<const char *>(pixels), stride * height);
    return width > 0;
}

bool MEGLER_CB presentFallbackPixels(void *user, const void *pixels, int width, int height, int stride)
{
    return presentPixels(&static_cast<RejectedGpuFrame *>(user)->cpu, pixels, width, height, stride);
}

bool MEGLER_CB releaseFallbackTexture(void *, uint32_t)
{
    return true;
}

bool MEGLER_CB present(void *user, uint32_t texture, int width, int height)
{
    PresentedTexture *result = static_cast<PresentedTexture *>(user);
    result->texture = texture;
    result->width = width;
    result->height = height;
    ++result->presents;
    if (result->onPresent)
        result->onPresent();
    return texture != 0;
}

bool MEGLER_CB release(void *user, uint32_t)
{
    ++static_cast<PresentedTexture *>(user)->releases;
    return true;
}

bool expect(bool condition, const char *message)
{
    if (!condition)
        std::fprintf(stderr, "FAIL: %s\n", message);
    return condition;
}

bool isBgra(const QByteArray &pixels, int width, int x, int y, uchar b, uchar g, uchar r, uchar a)
{
    const uchar *pixel = reinterpret_cast<const uchar *>(pixels.constData()) + (y * width + x) * 4;
    return pixel[0] == b && pixel[1] == g && pixel[2] == r && pixel[3] == a;
}

bool rejectedGpuUsesCpu(QOpenGLContext *context)
{
    RejectedGpuFrame result;
    PreviewGpuCanvasHost gpu;
    if (!gpu.prepareRemotePresentationWithCpuFallback(context, rejectGpuFrame,
                                                        releaseFallbackTexture, presentFallbackPixels,
                                                        &result))
        return false;
    megler_gfx_host host = *mg_gfx_standin();
    gpu.install(&host);
    const int width = 8, height = 8, stride = width * 4;
    QByteArray pixels(stride * height, '\0');
    void *canvas = host.canvas_new(host.user, pixels.data(), width, height, stride);
    if (!canvas) return false;
    host.draw_color(host.user, canvas, 0xffff0000u, MEGLER_GFX_BLEND_SRC);
    const bool presented = host.present(host.user, canvas, 0, 0, width, height);
    const bool ok = presented && result.gpuCalls == 1 && result.cpu.calls == 1 &&
                    result.cpu.pixels.size() == stride * height &&
                    isBgra(result.cpu.pixels, width, 4, 4, 0, 0, 255, 255);
    host.canvas_free(host.user, canvas);
    return ok;
}

bool pixelsMatch(const QByteArray &left, const QByteArray &right, int tolerance)
{
    if (left.size() != right.size())
        return false;
    for (int i = 0; i < left.size(); ++i) {
        const int difference = qAbs(static_cast<int>(static_cast<uchar>(left.at(i))) -
                                    static_cast<int>(static_cast<uchar>(right.at(i))));
        if (difference > tolerance)
            return false;
    }
    return true;
}

int pixelsMaxDifference(const QByteArray &left, const QByteArray &right)
{
    if (left.size() != right.size())
        return 256;
    int maximum = 0;
    for (int i = 0; i < left.size(); ++i)
        maximum = qMax(maximum, qAbs(static_cast<int>(static_cast<uchar>(left.at(i))) -
                                     static_cast<int>(static_cast<uchar>(right.at(i)))));
    return maximum;
}

bool readbackPixelLayout()
{
    for (const int width : {1, 4, 7, 17}) {
        const int height = 3;
        const int stride = width * 4 + 5;
        QByteArray rgba(width * height * 4 + 1, '\0');
        for (int i = 1; i < rgba.size(); ++i)
            rgba[i] = char((i * 13 + 19) & 255);
        QByteArray bgra(stride * height + 2, '\x5a');
        copyReadbackRgbaToBgra(reinterpret_cast<const uint8_t *>(rgba.constData() + 1),
                              reinterpret_cast<uint8_t *>(bgra.data() + 1), width, height, stride);
        QByteArray expected = bgra;
        expected.fill('\x5a');
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const int src = 1 + ((height - 1 - y) * width + x) * 4;
                const int dst = 1 + y * stride + x * 4;
                expected[dst] = rgba.at(src + 2);
                expected[dst + 1] = rgba.at(src + 1);
                expected[dst + 2] = rgba.at(src);
                expected[dst + 3] = rgba.at(src + 3);
            }
        }
        if (bgra != expected) return false;
    }
    return true;
}

bool texturePixel(QOpenGLFunctions *gl, GLuint texture, uchar r, uchar g, uchar b, uchar a)
{
    GLuint framebuffer = 0;
    gl->glGenFramebuffers(1, &framebuffer);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    const bool complete = gl->glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    uchar pixel[4] = {};
    if (complete)
        gl->glReadPixels(32, 32, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    const GLenum error = gl->glGetError();
    gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);
    gl->glDeleteFramebuffers(1, &framebuffer);
    return complete && error == GL_NO_ERROR &&
           pixel[0] == r && pixel[1] == g && pixel[2] == b && pixel[3] == a;
}

bool sceneSnapshotComposition(QOpenGLContext *context, QSurface *surface,
                              const PreviewSceneFrame &red, const PreviewSceneFrame &green,
                              const PreviewSceneFrame &decoded)
{
    context->doneCurrent();
    bool ok = true;
    {
        QQuickWindow window;
        window.setColor(Qt::black);
        window.resize(32, 32);
        PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
        window.show();
        const auto checkFrame = [&](const PreviewSceneFrame &commands, const QColor &expected,
                                    const QColor &topLeft, const QColor &bottomLeft,
                                    const QColor &bottomRight) {
            PreviewSceneFrame scaled = commands;
            QElapsedTimer timer;
            timer.start();
            QColor actual, top, bottom, right, origin;
            QSize frameSize;
            QSize drawnSize;
            const auto closeColor = [](const QColor &a, const QColor &b) {
                // RGB565 windows quantize an 8-bit color channel by up to 8.
                return qAbs(a.red() - b.red()) <= 8 &&
                       qAbs(a.green() - b.green()) <= 8 &&
                       qAbs(a.blue() - b.blue()) <= 8;
            };
            while (timer.elapsed() < 5000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
                const QSize size = window.size();
                if (!size.isEmpty() && size != drawnSize) {
                    drawnSize = size;
                    segment->setSize(QSizeF(size));
                    scaled[0].rect = QRectF(QPointF(0, 0), QSizeF(size));
                    scaled[0].clip = scaled[0].rect;
                    segment->setCommands(scaled);
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
                }
                const QImage frame = window.grabWindow();
                if (!frame.isNull()) {
                    frameSize = frame.size();
                    actual = frame.pixelColor(frame.width() / 2, frame.height() / 2);
                    top = frame.pixelColor(frame.width() / 8, frame.height() / 8);
                    bottom = frame.pixelColor(frame.width() / 8, frame.height() * 7 / 8);
                    right = frame.pixelColor(frame.width() * 7 / 8, frame.height() * 7 / 8);
                    origin = frame.pixelColor(1, 1);
                    if (closeColor(actual, expected) && closeColor(top, topLeft) &&
                        closeColor(bottom, bottomLeft) && closeColor(right, bottomRight))
                        return true;
                }
                QThread::msleep(10);
            }
            std::fprintf(stderr, "Snapshot window=%dx%d frame=%dx%d exposed=%d origin=%d,%d,%d "
                         "composition center=%d,%d,%d top=%d,%d,%d bottom=%d,%d,%d right=%d,%d,%d; "
                         "expected center=%d,%d,%d top=%d,%d,%d bottom=%d,%d,%d right=%d,%d,%d\n",
                         window.width(), window.height(), frameSize.width(), frameSize.height(), window.isExposed(),
                         origin.red(), origin.green(), origin.blue(),
                         actual.red(), actual.green(), actual.blue(),
                         top.red(), top.green(), top.blue(), bottom.red(), bottom.green(), bottom.blue(),
                         right.red(), right.green(), right.blue(),
                         expected.red(), expected.green(), expected.blue(),
                         topLeft.red(), topLeft.green(), topLeft.blue(),
                         bottomLeft.red(), bottomLeft.green(), bottomLeft.blue(),
                         bottomRight.red(), bottomRight.green(), bottomRight.blue());
            return false;
        };
        ok = expect(red.size() == 1 && green.size() == 1 && decoded.size() == 1,
                    "GPU snapshot scene commands are available");
        if (ok) {
            ok = expect(checkFrame(red, Qt::red, Qt::blue, Qt::yellow, Qt::red),
                        "QSG renders original GPU snapshot with correct orientation") && ok;
            PreviewSceneFrame tinted = red;
            tinted[0].style = PreviewSceneCommand::EglSrcIn;
            tinted[0].color = QColor(17, 85, 204);
            ok = expect(checkFrame(tinted, tinted[0].color, tinted[0].color, tinted[0].color, tinted[0].color),
                        "QSG applies SRC_IN to a real GPU bitmap snapshot") && ok;
            tinted[0].style = PreviewSceneCommand::EglSrcAtop;
            tinted[0].color = QColor(0, 0, 255, 128);
            ok = expect(checkFrame(tinted, QColor(127, 0, 128), Qt::blue, QColor(127, 127, 128),
                                   QColor(127, 0, 128)),
                        "QSG applies SRC_ATOP to a real GPU bitmap snapshot") && ok;
            ok = expect(checkFrame(green, Qt::green, Qt::green, Qt::green, Qt::green),
                        "QSG renders updated GPU snapshot") && ok;
            ok = expect(checkFrame(decoded, Qt::cyan, Qt::magenta, Qt::white, QColor(100, 20, 45)),
                        "QSG renders decoded bitmap drawn into a GPU snapshot") && ok;
            PreviewSceneFrame cropped = decoded;
            cropped[0].sourceRect = QRectF(0, 0, 1, 1);
            ok = expect(checkFrame(cropped, Qt::magenta, Qt::magenta, Qt::magenta, Qt::magenta),
                        "QSG samples the top of a cropped GPU bitmap") && ok;
            cropped[0].sourceRect = QRectF(0, 3, 1, 1);
            ok = expect(checkFrame(cropped, Qt::white, Qt::white, Qt::white, Qt::white),
                        "QSG samples the bottom of a cropped GPU bitmap") && ok;
            ok = expect(checkFrame(red, Qt::red, Qt::blue, Qt::yellow, Qt::red),
                        "QSG renders retained immutable GPU snapshot") && ok;
        }
    }
    return expect(context->makeCurrent(surface), "restore GPU test context") && ok;
}

bool nativeEglTexture(QOpenGLContext *shareContext, bool remote, bool standalone = false,
                      bool checkSceneComposition = false)
{
    QSurface *consumerSurface = shareContext->surface();
    PresentedPixels output;
    PresentedTexture remoteOutput;
    PreviewGpuCanvasHost gpu;
    if (!expect(standalone
                    ? gpu.prepare(shareContext, present, release, &remoteOutput)
                    : remote
                    ? gpu.prepareRemotePresentation(shareContext, present, release, &remoteOutput)
                    : gpu.prepareCpuPresentation(shareContext, presentPixels, &output),
                "prepare native EGL texture capture"))
        return false;
    const bool nativeReady = (remote || standalone) ? gpu.nativeEglDisplay() != nullptr : gpu.enableNativeEglTextures();
    if (!nativeReady) {
        megler_gfx_host disabled = *mg_gfx_standin();
        gpu.install(&disabled);
        if (checkSceneComposition || qgetenv("ACL_TEST_EXPECT_WEBVIEW_GPU") == QByteArrayLiteral("1"))
            return expect(false, "native EGL texture capture is required for this test");
        std::fprintf(stderr, "SKIP: native EGL texture integration is unavailable on this display\n");
        return expect(!disabled.texture_egl_frame,
                      "unsupported native EGL display does not advertise texture capture");
    }
    megler_gfx_host host = *mg_gfx_standin();
    gpu.install(&host);
    if (!expect(host.texture_egl_frame && host.draw_texture,
                "native EGL registration advertises both WebView GPU callbacks"))
        return false;
    bool sceneSnapshotOk = expect(host.bitmap_scene_snapshot && host.bitmap_scene_snapshot_free &&
                                  host.draw_bitmap_scene_snapshot &&
                                  host.bitmap_scene_snapshot_readback,
                                  "native EGL registration advertises GPU scene snapshot callbacks");
    const uint32_t sceneBitmapId = 0x7f000003u;
    QByteArray sceneBitmapPixels(4 * 4 * 4, '\0');
    void *sceneBitmapCanvas = host.canvas_new_bitmap(host.user, sceneBitmapPixels.data(), 4, 4,
                                                      4 * 4, sceneBitmapId);
    sceneSnapshotOk = expect(sceneBitmapCanvas != nullptr, "create GPU bitmap for scene snapshot") &&
        sceneSnapshotOk;
    void *sceneSnapshot = nullptr;
    const auto snapshotFrame = [](void *snapshot) {
        return snapshot ? static_cast<PreviewSceneEglFramePtr *>(snapshot)->get() : nullptr;
    };
    // Device UI-thread callbacks run after the host released its context.
    const auto releasedSnapshot = [&]() {
        shareContext->doneCurrent();
        void *snapshot = host.bitmap_scene_snapshot(host.user, sceneBitmapId, 4, 4);
        shareContext->makeCurrent(consumerSurface);
        return snapshot;
    };
    if (sceneBitmapCanvas) {
        host.draw_color(host.user, sceneBitmapCanvas, 0xffff0000u, MEGLER_GFX_BLEND_SRC);
        megler_gfx_paint corner = {};
        corner.blend = MEGLER_GFX_BLEND_SRC;
        corner.filter_mode = -1;
        corner.color = 0xff0000ffu;
        host.draw_rect(host.user, sceneBitmapCanvas, 0, 0, 1, 1, &corner, nullptr);
        corner.color = 0xffffff00u;
        host.draw_rect(host.user, sceneBitmapCanvas, 0, 3, 1, 4, &corner, nullptr);
        host.flush(host.user, sceneBitmapCanvas);
        sceneSnapshot = releasedSnapshot();
        sceneSnapshotOk = expect(sceneSnapshot != nullptr,
                                 "copy current GPU bitmap without readback or a current context") &&
            sceneSnapshotOk;
        void *repeatedSnapshot = sceneSnapshot ? releasedSnapshot() : nullptr;
        sceneSnapshotOk = expect(repeatedSnapshot &&
                                 snapshotFrame(repeatedSnapshot) == snapshotFrame(sceneSnapshot),
                                 "unchanged GPU bitmap reuses its scene snapshot image") &&
            sceneSnapshotOk;
        if (repeatedSnapshot)
            host.bitmap_scene_snapshot_free(host.user, repeatedSnapshot);
        if (sceneSnapshot) {
            QByteArray snapshotPixels(4 * 4 * 4, '\0');
            sceneSnapshotOk = expect(host.bitmap_scene_snapshot_readback(host.user, sceneSnapshot,
                                      snapshotPixels.data(), 4, 4, 4 * 4) &&
                                     isBgra(snapshotPixels, 4, 1, 1, 0, 0, 255, 255),
                                     "GPU scene snapshot preserves bitmap pixels") &&
                sceneSnapshotOk;
        }
    }
    PreviewSceneFrame snapshotCommands;
    PreviewSceneFrame originalSnapshotCommands;
    gpu.setNativeTypedSceneFrameCallback([&](const PreviewSceneFrame &frame, int, int) {
        snapshotCommands = frame;
        return true;
    });
    void *sceneCanvas = host.canvas_new_scene(host.user, 8, 8);
    if (sceneCanvas && sceneSnapshot) {
        const uint64_t identity[] = {7, 8, 9};
        const float src[] = {0, 0, 4, 4};
        const float dst[] = {1, 1, 7, 7};
        megler_gfx_paint paint = {};
        paint.color = 0xffffffffu;
        paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
        paint.filter_mode = -1;
        host.begin_scene_frame(host.user, sceneCanvas, 8, 8);
        host.scene_operation_identity(host.user, sceneCanvas, identity, 3);
        sceneSnapshotOk = expect(host.draw_bitmap_scene_snapshot(host.user, sceneCanvas, sceneSnapshot,
                                      4, 4, src, dst, &paint) &&
                                 host.present_scene_frame(host.user, sceneCanvas, 8, 8) &&
                                 snapshotCommands.size() == 1 &&
                                 snapshotCommands[0].type == PreviewSceneCommand::EglTexture &&
                                 snapshotCommands[0].image.isNull() &&
                                 snapshotCommands[0].eglFrame.get() != nullptr,
                                 "scene reuses the immutable GPU image without CPU pixels") &&
            sceneSnapshotOk;
        originalSnapshotCommands = snapshotCommands;
        for (int mode : {MEGLER_GFX_BLEND_SRC_IN, MEGLER_GFX_BLEND_SRC_ATOP}) {
            host.begin_scene_frame(host.user, sceneCanvas, 8, 8);
            host.scene_operation_identity(host.user, sceneCanvas, identity, 3);
            paint.filter_mode = mode;
            paint.filter_color = 0x804080c0u;
            sceneSnapshotOk = expect(host.draw_bitmap_scene_snapshot(host.user, sceneCanvas, sceneSnapshot,
                                          4, 4, src, dst, &paint) &&
                                     host.present_scene_frame(host.user, sceneCanvas, 8, 8) &&
                                     snapshotCommands.size() == 1 &&
                                     snapshotCommands[0].style == (mode == MEGLER_GFX_BLEND_SRC_IN
                                         ? PreviewSceneCommand::EglSrcIn : PreviewSceneCommand::EglSrcAtop) &&
                                     snapshotCommands[0].color == QColor::fromRgba(paint.filter_color) &&
                                     snapshotCommands[0].image.isNull(),
                                     "filtered GPU snapshot remains an EGL scene command") &&
                sceneSnapshotOk;
        }
        host.begin_scene_frame(host.user, sceneCanvas, 8, 8);
        host.scene_operation_identity(host.user, sceneCanvas, identity, 3);
        paint.filter_mode = MEGLER_GFX_BLEND_XOR;
        sceneSnapshotOk = expect(host.draw_bitmap_scene_snapshot(host.user, sceneCanvas, sceneSnapshot,
                                      4, 4, src, dst, &paint) &&
                                 host.present_scene_frame(host.user, sceneCanvas, 8, 8),
                                 "unsupported GPU bitmap operation is explicitly consumed without CPU fallback") &&
            sceneSnapshotOk;
    } else {
        sceneSnapshotOk = expect(false, "create scene canvas for GPU bitmap snapshot") && sceneSnapshotOk;
    }
    if (sceneBitmapCanvas && sceneSnapshot) {
        host.draw_color(host.user, sceneBitmapCanvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
        host.flush(host.user, sceneBitmapCanvas);
        void *redrawnSnapshot = releasedSnapshot();
        QByteArray oldPixels(4 * 4 * 4, '\0');
        QByteArray newPixels(4 * 4 * 4, '\0');
        sceneSnapshotOk = expect(redrawnSnapshot &&
                                 snapshotFrame(redrawnSnapshot) != snapshotFrame(sceneSnapshot) &&
                                 host.bitmap_scene_snapshot_readback(host.user, redrawnSnapshot,
                                     newPixels.data(), 4, 4, 4 * 4) &&
                                 isBgra(newPixels, 4, 1, 1, 0, 255, 0, 255) &&
                                 host.bitmap_scene_snapshot_readback(host.user, sceneSnapshot,
                                     oldPixels.data(), 4, 4, 4 * 4) &&
                                 isBgra(oldPixels, 4, 1, 1, 0, 0, 255, 255),
                                 "redrawn GPU bitmap gets a new snapshot and the old one stays immutable") &&
            sceneSnapshotOk;
        if (checkSceneComposition && redrawnSnapshot && originalSnapshotCommands.size() == 1) {
            PreviewSceneFrame updated = originalSnapshotCommands;
            updated[0].eglFrame = *static_cast<PreviewSceneEglFramePtr *>(redrawnSnapshot);
            QImage source(4, 4, QImage::Format_ARGB32_Premultiplied);
            source.fill(Qt::cyan);
            source.setPixelColor(0, 0, Qt::magenta);
            source.setPixelColor(0, 3, Qt::white);
            source.setPixelColor(3, 3, QColor(200, 40, 90, 128));
            const uint32_t sourceId = 0x7f000004u;
            megler_gfx_image image = {source.constBits(), 4, 4, source.bytesPerLine(), sourceId, 1};
            const float full[] = {0, 0, 4, 4};
            megler_gfx_paint paint = {};
            paint.color = 0xffffffffu;
            paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
            paint.filter_mode = -1;
            host.draw_color(host.user, sceneBitmapCanvas, 0, MEGLER_GFX_BLEND_CLEAR);
            host.draw_bitmap(host.user, sceneBitmapCanvas, &image, full, full, &paint);
            host.flush(host.user, sceneBitmapCanvas);
            void *decodedSnapshot = releasedSnapshot();
            sceneSnapshotOk = expect(decodedSnapshot != nullptr,
                                     "snapshot GPU bitmap containing decoded image") && sceneSnapshotOk;
            if (decodedSnapshot) {
                PreviewSceneFrame decoded = originalSnapshotCommands;
                decoded[0].eglFrame = *static_cast<PreviewSceneEglFramePtr *>(decodedSnapshot);
                sceneSnapshotOk = sceneSnapshotComposition(shareContext, consumerSurface,
                                                           originalSnapshotCommands, updated, decoded) &&
                    sceneSnapshotOk;
                host.bitmap_scene_snapshot_free(host.user, decodedSnapshot);
            }
            host.bitmap_gone(host.user, sourceId);
        }
        if (redrawnSnapshot)
            host.bitmap_scene_snapshot_free(host.user, redrawnSnapshot);
    }
    if (sceneSnapshot)
        host.bitmap_scene_snapshot_free(host.user, sceneSnapshot);
    if (sceneCanvas)
        host.canvas_free(host.user, sceneCanvas);
    if (sceneBitmapCanvas) {
        host.canvas_free(host.user, sceneBitmapCanvas);
        host.bitmap_gone(host.user, sceneBitmapId);
    }
    EGLDisplay display = static_cast<EGLDisplay>(gpu.nativeEglDisplay());
    EGLint configAttrs[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, standalone ? 0x40 : EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE
    };
    const EGLint surfaceAttrs[] = { EGL_WIDTH, 8, EGL_HEIGHT, 8, EGL_NONE };
    const EGLint contextAttrs[] = { EGL_CONTEXT_CLIENT_VERSION, standalone ? 3 : 2, EGL_NONE };
    EGLConfig config = nullptr;
    EGLint count = 0;
    bool choseConfig = display != EGL_NO_DISPLAY &&
        eglChooseConfig(display, configAttrs, &config, 1, &count) && count == 1;
    bool hostSurface = false;
    if (!choseConfig && host.egl_surface_configs && host.egl_surface_new && host.egl_surface_free) {
        count = host.egl_surface_configs(host.user, display, 2, &config, 1);
        choseConfig = count == 1;
        hostSurface = choseConfig;
    }
    if (!choseConfig)
        std::fprintf(stderr, "EGL config count=%d error=0x%x\n", count, eglGetError());
    if (!expect(choseConfig, "choose native EGL test configuration"))
        return false;
    if (hostSurface) {
        void *invalidToken = reinterpret_cast<void *>(1);
        if (!expect(host.egl_surface_configs(host.user, EGL_NO_DISPLAY, 2, &config, 1) == 0 &&
                    !host.egl_surface_new(host.user, display, config, 0, 8, &invalidToken) &&
                    invalidToken == nullptr, "reject invalid host surface requests"))
            return false;
    }
    EGLContext producer = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttrs);
    void *token = nullptr;
    EGLSurface surface = hostSurface
        ? static_cast<EGLSurface>(host.egl_surface_new(host.user, display, config, 8, 8, &token))
        : eglCreatePbufferSurface(display, config, surfaceAttrs);
    QByteArray callbackPixels(64 * 64 * 4, '\0');
    void *callbackCanvas = nullptr;
    if (standalone) {
        mg_java_gfx_set_host(&host);
        callbackCanvas = host.canvas_new_bitmap(host.user, callbackPixels.data(), 64, 64, 64 * 4, 456);
        if (!expect(callbackCanvas != nullptr, "create Canvas before a raw EGL context switch"))
            return false;
    } else {
        shareContext->doneCurrent();
    }
    if (!expect(producer != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE &&
                eglMakeCurrent(display, surface, surface, producer), "create native EGL producer"))
        return false;
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 4, 8, 4);
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    const bool rejected = host.texture_egl_frame &&
        host.texture_egl_frame(host.user, 123, display, surface, 7, 8) == 0 &&
        eglGetCurrentContext() == producer;
    const bool captured = host.texture_egl_frame &&
        host.texture_egl_frame(host.user, 123, display, surface, 8, 8) == 1 &&
        eglGetCurrentContext() == producer && eglGetCurrentSurface(EGL_DRAW) == surface;
    bool callbacksOk = true;
    if (standalone) {
        GLuint unpackBuffer = 0;
        glGenBuffers(1, &unpackBuffer);
        glBindBuffer(0x88EC, unpackBuffer); // GL_PIXEL_UNPACK_BUFFER
        glBufferData(0x88EC, 16, nullptr, GL_STATIC_DRAW);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 8);
        glPixelStorei(0x0CF2, 128); // GL_UNPACK_ROW_LENGTH
        glPixelStorei(0x0CF3, 2); // GL_UNPACK_SKIP_ROWS
        glPixelStorei(0x0CF4, 3); // GL_UNPACK_SKIP_PIXELS
        for (int i = 0; i < callbackPixels.size(); i += 4) {
            callbackPixels[i + 1] = char(255);
            callbackPixels[i + 3] = char(255);
        }
        host.bitmap_changed(host.user, 456);
        const bool uploaded = host.present(host.user, callbackCanvas, 0, 0, 64, 64);
        const GLuint callbackTexture = remoteOutput.texture;
        const bool producerRestored = eglGetCurrentContext() == producer &&
            eglGetCurrentSurface(EGL_DRAW) == surface && eglGetCurrentSurface(EGL_READ) == surface;
        eglMakeCurrent(display, surface, surface, producer);
        GLint buffer = 0, alignment = 0, rowLength = 0, skipRows = 0, skipPixels = 0;
        glGetIntegerv(0x88EF, &buffer); // GL_PIXEL_UNPACK_BUFFER_BINDING
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
        glGetIntegerv(0x0CF2, &rowLength);
        glGetIntegerv(0x0CF3, &skipRows);
        glGetIntegerv(0x0CF4, &skipPixels);
        const bool statePreserved = GLuint(buffer) == unpackBuffer && alignment == 8 &&
            rowLength == 128 && skipRows == 2 && skipPixels == 3 && glGetError() == GL_NO_ERROR;
        glBindBuffer(0x88EC, 0);
        glDeleteBuffers(1, &unpackBuffer);
        const bool pixelsOk = shareContext->makeCurrent(consumerSurface) &&
            uploaded && texturePixel(shareContext->functions(), callbackTexture, 0, 255, 0, 255);
        eglMakeCurrent(display, surface, surface, producer);
        host.canvas_free(host.user, callbackCanvas);
        host.bitmap_gone(host.user, 456);
        const bool cleanupRestored = eglGetCurrentContext() == producer;
        mg_java_gfx_set_host(nullptr);
        callbacksOk = expect(uploaded && pixelsOk, "Canvas upload uses its own share group after raw GLES3 switch") &&
            expect(producerRestored && cleanupRestored, "Canvas callbacks restore the guest EGL context and surfaces") &&
            expect(statePreserved, "Canvas callbacks leave guest GLES3 unpack state untouched");
    }
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (token) host.egl_surface_free(host.user, token);
    else eglDestroySurface(display, surface);
    eglDestroyContext(display, producer);
    if (!expect(rejected && captured, "reject invalid frame and restore producer context"))
        return false;
    QByteArray pixels(32 * 16 * 4, '\0');
    void *canvas = host.canvas_new(host.user, pixels.data(), 32, 16, 32 * 4);
    if (!expect(canvas != nullptr, "create native EGL destination canvas"))
        return false;
    host.clip_rect(host.user, canvas, 8, 0, 16, 16, MEGLER_GFX_CLIP_INTERSECT);
    host.draw_texture(host.user, canvas, 123, 4, 0, 20, 16, 255);
    host.flush(host.user, canvas);
    const bool imageOk = expect(isBgra(pixels, 32, 10, 2, 0, 0, 255, 255) &&
                                isBgra(pixels, 32, 10, 13, 0, 255, 0, 255) &&
                                isBgra(pixels, 32, 6, 2, 0, 0, 0, 0) &&
                                isBgra(pixels, 32, 18, 2, 0, 0, 0, 0),
                                "native EGL draw preserves orientation, scaling and clip");
    QByteArray portrait(16 * 32 * 4, '\0');
    void *fallback = host.canvas_new(host.user, portrait.data(), 16, 32, 16 * 4);
    bool fallbackOk = expect(fallback != nullptr, "create portrait fallback canvas");
    if (fallback) {
        const float matrix[] = {1, 0, 0.5f, 0, 1, 0.5f};
        host.set_matrix(host.user, fallback, matrix);
        host.draw_texture(host.user, fallback, 123, 0, 0, 8, 16, 128);
        host.flush(host.user, fallback);
        fallbackOk = expect(isBgra(portrait, 16, 3, 3, 0, 0, 128, 128) &&
                            isBgra(portrait, 16, 3, 13, 0, 128, 0, 128) &&
                            isBgra(portrait, 16, 12, 3, 0, 0, 0, 0),
                            "transformed portrait fallback preserves alpha and orientation") && fallbackOk;
        host.canvas_free(host.user, fallback);
    }
    QByteArray landscape(2000 * 1200 * 4, '\0');
    void *login = host.canvas_new(host.user, landscape.data(), 2000, 1200, 2000 * 4);
    bool landscapeOk = expect(login != nullptr, "create landscape login canvas");
    if (login) {
        host.clip_rect(host.user, login, 0, 168, 2000, 1116, MEGLER_GFX_CLIP_INTERSECT);
        host.draw_texture(host.user, login, 123, 0, 168, 2000, 1116, 255);
        host.flush(host.user, login);
        landscapeOk = expect(isBgra(landscape, 2000, 1000, 300, 0, 0, 255, 255) &&
                             isBgra(landscape, 2000, 1000, 1000, 0, 255, 0, 255) &&
                             isBgra(landscape, 2000, 1000, 100, 0, 0, 0, 0) &&
                             isBgra(landscape, 2000, 1000, 1150, 0, 0, 0, 0),
                             "2000x1200 login GPU texture preserves page orientation and chrome bounds");
        host.canvas_free(host.user, login);
    }
    const bool released = host.texture_egl_frame(host.user, 123, nullptr, nullptr, 0, 0) == 1;
    host.draw_color(host.user, canvas, 0, MEGLER_GFX_BLEND_SRC);
    host.draw_texture(host.user, canvas, 123, 4, 0, 20, 16, 255);
    host.flush(host.user, canvas);
    const bool gone = expect(isBgra(pixels, 32, 10, 2, 0, 0, 0, 0),
                             "released native EGL texture no longer draws");
    host.canvas_free(host.user, canvas);
    if (host.release_thread)
        host.release_thread(host.user);
    return sceneSnapshotOk && callbacksOk && imageOk && fallbackOk && landscapeOk && gone &&
        expect(released, "release native EGL texture");
}

int nativeSceneUnsupportedOnly()
{
    NativeSceneUnsupported counts;
    counts.begin(0);
    counts.record(QStringLiteral("non-rectangular clip"));
    counts.record(QStringLiteral("non-rectangular clip"));
    counts.record(QStringLiteral("Android typeface mapping (Aurora theme font used)"));
    counts.record(QStringLiteral("shader"));
    counts.record(QStringLiteral("bitmap edge antialiasing is ignored"));
    bool ok = expect(counts.finish(1, true).isEmpty(), "do not report before the window ends");
    counts.begin(1000000000LL);
    counts.record(QStringLiteral("text shader"));
    ok = expect(counts.finish(1000000001LL, false).isEmpty(), "discard rejected frames") && ok;
    counts.begin(2000000000LL);
    counts.record(QStringLiteral("non-rectangular clip"));
    counts.record(QStringLiteral("Android typeface mapping (Aurora theme font used)"));
    counts.finish(2000000001LL, true);
    counts.begin(5000000000LL);
    const QString report = counts.finish(5000000001LL, true);
    ok = expect(report == QLatin1String("Native scene signals: frames=3 affected=2 "
                                       "top=clip:2,font:2,bitmap_aa:1 more=1") &&
                NativeSceneUnsupported::summaryPattern().match(report).hasMatch(),
                "count each reason once per accepted frame and rank by frequency") && ok;
    counts.begin(10000000002LL);
    counts.record(QStringLiteral("PRIVATE unknown reason"));
    const QString unknown = counts.finish(10000000003LL, true);
    ok = expect(unknown == QLatin1String("Native scene signals: frames=1 affected=1 top=other:1 more=0") &&
                !unknown.contains(QStringLiteral("PRIVATE")),
                "unknown reasons cannot enter diagnostic output") && ok;
    counts.begin(15000000004LL);
    ok = expect(counts.finish(15000000005LL, true) ==
                QLatin1String("Native scene signals: frames=1 affected=0 top=none more=0"),
                "new interval excludes earlier signals") && ok;

    PreviewGpuCanvasHost gpu;
    megler_gfx_host host = *mg_gfx_standin();
    gpu.install(&host);
    gpu.setNativeTypedSceneFrameCallback([](const PreviewSceneFrame &, int, int) { return true; });
    void *canvas = host.canvas_new_scene(host.user, 20, 20);
    if (!expect(canvas != nullptr, "scene signal integration canvas"))
        return 1;
    megler_gfx_paint paint = {};
    paint.color = 0xffffffffu;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = -1;
    const uint32_t shaderColors[] = {0xffff0000u, 0xff0000ffu};
    void *shader = host.shader_radial(host.user, 0, 0, 10, shaderColors, nullptr, 2,
                                     MEGLER_GFX_TILE_CLAMP);
    if (!expect(shader != nullptr, "unsupported shader setup"))
        return 1;
    unsupportedDiagnostics.clear();
    const QtMessageHandler previous = qInstallMessageHandler(captureUnsupportedDiagnostic);
    host.begin_scene_frame(host.user, canvas, 20, 20);
    host.draw_rect(host.user, canvas, 0, 0, 4, 4, &paint, shader);
    host.draw_rect(host.user, canvas, 0, 0, 4, 4, &paint, shader);
    host.present_scene_frame(host.user, canvas, 20, 20);
    QThread::msleep(5100);
    host.begin_scene_frame(host.user, canvas, 20, 20);
    host.draw_rect(host.user, canvas, 0, 0, 4, 4, &paint, shader);
    host.present_scene_frame(host.user, canvas, 20, 20);
    qInstallMessageHandler(previous);
    ok = expect(unsupportedDiagnostics.size() == 3 &&
                unsupportedDiagnostics[0] == QLatin1String("Native scene omits unsupported operation: shader radial") &&
                unsupportedDiagnostics[1] == QLatin1String("Native scene omits unsupported operation: shader") &&
                unsupportedDiagnostics[2] ==
                QLatin1String("Native scene signals: frames=2 affected=2 top=shader:2,shader_radial:2 more=0"),
                "deduplicated shader warnings identify the type in every affected frame") && ok;
    ok = expect(NativeSceneUnsupported::occurrenceReport().contains(QStringLiteral("shader=3\n")) &&
                NativeSceneUnsupported::occurrenceReport().contains(QStringLiteral("shader_radial=3\n")),
                "count all unsupported occurrences independently of warning deduplication") && ok;
    host.canvas_free(host.user, canvas);
    host.shader_free(host.user, shader);
    return ok ? 0 : 1;
}

int nativeSceneBitmapShaderOnly(bool requestStencil)
{
    PreviewGpuCanvasHost gpu;
    megler_gfx_host host = *mg_gfx_standin();
    gpu.install(&host);
    PreviewSceneFrame submitted;
    gpu.setNativeTypedSceneFrameCallback([&](const PreviewSceneFrame &frame, int, int) {
        submitted = frame;
        return true;
    });
    void *canvas = host.canvas_new_scene(host.user, 32, 32);
    QImage image(8, 8, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::red);
    megler_gfx_image source = {image.constBits(), 8, 8, image.bytesPerLine(), 123, 1};
    void *shader = host.shader_bitmap(host.user, &source, MEGLER_GFX_TILE_CLAMP);
    if (!expect(canvas && shader, "bitmap shader scene setup"))
        return 1;
    megler_gfx_paint paint = {};
    paint.color = 0x80ffffffu;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = -1;
    paint.style = MEGLER_GFX_FILL;
    const float matrix[] = {2, 0, 4, 0, 2, 6};
    host.shader_matrix(host.user, shader, matrix);
    host.begin_scene_frame(host.user, canvas, 32, 32);
    host.clip_rect(host.user, canvas, 5, 7, 16, 18, MEGLER_GFX_CLIP_INTERSECT);
    host.draw_rect(host.user, canvas, 6, 8, 14, 16, &paint, shader);
    bool ok = expect(host.present_scene_frame(host.user, canvas, 32, 32) &&
                     submitted.size() == 1 &&
                     submitted[0].type == PreviewSceneCommand::Bitmap &&
                     submitted[0].sourceRect == QRectF(1, 1, 4, 4) &&
                     submitted[0].clip == QRectF(5, 7, 11, 11) &&
                     qAbs(submitted[0].opacity - 128.0 / 255.0) < 0.00001,
                     "bitmap shader preserves source transform, clip and opacity");

    host.begin_scene_frame(host.user, canvas, 32, 32);
    unsupportedDiagnostics.clear();
    const QtMessageHandler previous = qInstallMessageHandler(captureUnsupportedDiagnostic);
    host.draw_rect(host.user, canvas, 0, 0, 30, 30, &paint, shader);
    host.present_scene_frame(host.user, canvas, 32, 32);
    qInstallMessageHandler(previous);
    ok = expect(submitted.isEmpty() && unsupportedDiagnostics.contains(
                    QStringLiteral("Native scene omits unsupported operation: shader")),
                "bitmap shader outside its image remains explicitly unsupported") && ok;

    host.canvas_free(host.user, canvas);
    canvas = host.canvas_new_scene(host.user, 32, 32);
    if (!expect(canvas != nullptr, "create unclipped bitmap shader scene")) {
        host.shader_free(host.user, shader);
        return 1;
    }
    const float identity[] = {1, 0, 0, 0, 1, 0};
    host.shader_matrix(host.user, shader, identity);
    host.begin_scene_frame(host.user, canvas, 32, 32);
    host.draw_oval(host.user, canvas, 0, 0, 8, 8, &paint, shader);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 32) &&
                submitted.size() == 1 && submitted[0].type == PreviewSceneCommand::Bitmap &&
                submitted[0].clipPath.contains(QPointF(4, 4)) &&
                !submitted[0].clipPath.contains(QPointF(0, 0)),
                "bitmap shader uses an elliptical GPU clip") && ok;
    host.shader_free(host.user, shader);
    host.canvas_free(host.user, canvas);
    image.fill(Qt::blue);

    if (submitted.size() == 1) {
        QQuickWindow window;
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGLES);
        format.setVersion(2, 0);
        if (requestStencil)
            format.setStencilBufferSize(8);
        window.setFormat(format);
        window.setColor(Qt::black);
        window.resize(32, 32);
        std::atomic<int> stencilBits{-1};
        QObject::connect(&window, &QQuickWindow::beforeRendering, &window, [&]() {
            GLint bits = -1;
            glGetIntegerv(GL_STENCIL_BITS, &bits);
            stencilBits.store(bits);
        }, Qt::DirectConnection);
        PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
        window.show();
        QElapsedTimer timer;
        timer.start();
        bool rendered = false;
        QSize drawnSize;
        QColor center, corner;
        while (timer.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            const QSize size = window.size();
            if (!size.isEmpty() && size != drawnSize) {
                drawnSize = size;
                segment->setSize(QSizeF(size));
                PreviewSceneFrame scaled = submitted;
                scaled[0].matrix = QTransform::fromScale(size.width() / 8.0, size.height() / 8.0);
                segment->setCommands(scaled);
                QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            }
            const QImage frame = window.grabWindow();
            if (!frame.isNull()) {
                center = frame.pixelColor(frame.width() / 2, frame.height() / 2);
                corner = frame.pixelColor(frame.width() / 32, frame.height() / 32);
                if (qAbs(center.red() - 128) <= 8 && center.green() <= 8 &&
                    center.blue() <= 8 && corner.red() <= 8 && corner.green() <= 8 &&
                    corner.blue() <= 8 && window.openglContext() &&
                    window.openglContext()->isOpenGLES()) {
                    rendered = true;
                    break;
                }
            }
            QThread::msleep(10);
        }
        if (!rendered)
            std::fprintf(stderr, "bitmap shader stencil=%d format=%d size=%dx%d "
                         "center=%d,%d,%d corner=%d,%d,%d\n",
                         stencilBits.load(), window.format().stencilBufferSize(),
                         window.width(), window.height(),
                         center.red(), center.green(), center.blue(),
                         corner.red(), corner.green(), corner.blue());
        ok = expect(rendered, "QSG renders retained bitmap shader with elliptical clip") && ok;
    }
    return ok ? 0 : 1;
}

int nativeSceneLinearGradientOnly()
{
    PreviewGpuCanvasHost gpu;
    megler_gfx_host host = *mg_gfx_standin();
    gpu.install(&host);
    PreviewSceneFrame submitted;
    gpu.setNativeTypedSceneFrameCallback([&](const PreviewSceneFrame &frame, int, int) {
        submitted = frame;
        return true;
    });
    void *canvas = host.canvas_new_scene(host.user, 32, 24);
    const uint32_t colors[] = {0x80ff0000u, 0xff0000ffu, 0xffffffffu};
    if (!expect(host.shader_linear(host.user, 0, 0, 10, 0, nullptr, nullptr, 2,
                                   MEGLER_GFX_TILE_CLAMP) == nullptr,
                "linear shader rejects null colors"))
        return 1;
    void *shader = host.shader_linear(host.user, 0, 0, 10, 0, colors, nullptr, 2, MEGLER_GFX_TILE_CLAMP);
    if (!expect(canvas && shader, "linear gradient scene setup"))
        return 1;
    const float matrix[] = {2, 0, 10, 0, 2, 0};
    host.shader_matrix(host.user, shader, matrix);
    megler_gfx_paint paint = {};
    paint.color = 0x80ffffffu;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = -1;
    paint.style = MEGLER_GFX_FILL;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    const uint64_t identity[] = {1, 2, 3};
    host.scene_operation_identity(host.user, canvas, identity, 3);
    host.clip_rect(host.user, canvas, 3, 4, 20, 18, MEGLER_GFX_CLIP_INTERSECT);
    host.draw_rect(host.user, canvas, 0, 0, 30, 20, &paint, shader);
    bool ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 1,
                     "clamped two-stop shader submits ordered scene command");
    host.shader_free(host.user, shader);
    if (submitted.size() == 1) {
        const PreviewSceneCommand command = submitted[0];
        ok = expect(command.linearGradient.enabled &&
                    qAbs(command.linearGradient.equation.x() - 0.05f) < 0.00001f &&
                    qAbs(command.linearGradient.equation.z() + 0.5f) < 0.00001f &&
                    command.linearGradient.first == QColor::fromRgba(colors[0]) &&
                    command.linearGradient.last == QColor::fromRgba(colors[1]) &&
                    qAbs(command.linearGradient.paintAlpha - 128.0 / 255.0) < 0.00001 &&
                    command.clip == QRectF(3, 4, 17, 14),
                    "snapshot shader transform, stops, alpha and clip after shader free") && ok;
    }

    for (int tile : {MEGLER_GFX_TILE_REPEAT, MEGLER_GFX_TILE_MIRROR}) {
        shader = host.shader_linear(host.user, 0, 0, 10, 0, colors, nullptr, 2, tile);
        host.begin_scene_frame(host.user, canvas, 32, 24);
        host.draw_rect(host.user, canvas, 0, 0, 30, 10, &paint, shader);
        host.present_scene_frame(host.user, canvas, 32, 24);
        ok = expect(submitted.size() == 1 && submitted[0].linearGradient.enabled &&
                    submitted[0].linearGradient.tile == tile,
                    "tiled linear gradient preserves tile mode in scene command") && ok;
        host.shader_free(host.user, shader);
    }
    host.canvas_free(host.user, canvas);

    auto rejectShader = [&](void *candidate, const megler_gfx_paint &candidatePaint,
                            float right, const char *description) {
        void *testCanvas = host.canvas_new_scene(host.user, 32, 24);
        if (!candidate || !testCanvas) {
            if (candidate)
                host.shader_free(host.user, candidate);
            if (testCanvas)
                host.canvas_free(host.user, testCanvas);
            return expect(false, description);
        }
        host.begin_scene_frame(host.user, testCanvas, 32, 24);
        unsupportedDiagnostics.clear();
        const QtMessageHandler oldHandler = qInstallMessageHandler(captureUnsupportedDiagnostic);
        host.draw_rect(host.user, testCanvas, 0, 0, right, 10, &candidatePaint, candidate);
        host.present_scene_frame(host.user, testCanvas, 32, 24);
        qInstallMessageHandler(oldHandler);
        const bool rejected = expect(submitted.isEmpty() && unsupportedDiagnostics.contains(
                                         QStringLiteral("Native scene omits unsupported operation: shader")),
                                     description);
        host.shader_free(host.user, candidate);
        host.canvas_free(host.user, testCanvas);
        return rejected;
    };
    ok = rejectShader(host.shader_linear(host.user, 0, 0, 10, 0, colors, nullptr, 3,
                                         MEGLER_GFX_TILE_CLAMP),
                      paint, 10, "three-stop gradients remain unsupported") && ok;
    ok = rejectShader(host.shader_radial(host.user, 0, 0, 10, colors, nullptr, 2,
                                         MEGLER_GFX_TILE_CLAMP),
                      paint, 10, "radial gradients remain unsupported") && ok;
    const float insetStops[] = {0.25f, 0.75f};
    ok = rejectShader(host.shader_linear(host.user, 0, 0, 10, 0, colors, insetStops, 2,
                                         MEGLER_GFX_TILE_REPEAT),
                      paint, 10, "tiled gradients with inset stops remain unsupported") && ok;
    shader = host.shader_linear(host.user, 0, 0, 10, 0, colors, nullptr, 2, MEGLER_GFX_TILE_CLAMP);
    const float singular[] = {0, 0, 0, 0, 0, 0};
    host.shader_matrix(host.user, shader, singular);
    ok = rejectShader(shader, paint, 10, "singular shader matrices remain unsupported") && ok;
    ok = rejectShader(host.shader_linear(host.user, 0, 0, 1, 0, colors, nullptr, 2,
                                         MEGLER_GFX_TILE_CLAMP),
                      paint, 32, "gradients outside the safe varying range remain unsupported") && ok;
    return ok ? 0 : 1;
}

int nativeScenePathCommandOnly()
{
    PreviewGpuCanvasHost gpuCanvas;
    megler_gfx_host host = *mg_gfx_standin();
    gpuCanvas.install(&host);

    QVariantList commands;
    int submittedWidth = 0;
    int submittedHeight = 0;
    gpuCanvas.setNativeSceneFrameCallback([&](const QVariantList &frame, int width, int height) {
        commands = frame;
        submittedWidth = width;
        submittedHeight = height;
        return true;
    });

    void *canvas = host.canvas_new_scene(host.user, 32, 32);
    if (!expect(canvas != nullptr, "scene-only path command canvas allocation"))
        return 1;
    host.begin_scene_frame(host.user, canvas, 32, 32);
    const float path[] = {
        MEGLER_GFX_PATH_MOVE, 1, 1,
        MEGLER_GFX_PATH_LINE, 8, 1,
        MEGLER_GFX_PATH_LINE, 4, 8,
        MEGLER_GFX_PATH_CLOSE
    };
    megler_gfx_paint paint = {};
    paint.color = 0xffffcc00u;
    paint.style = MEGLER_GFX_FILL;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = -1;
    host.draw_path(host.user, canvas, path, sizeof(path) / sizeof(path[0]),
                   MEGLER_GFX_WINDING, &paint, nullptr);
    const bool submitted = host.present_scene_frame(host.user, canvas, 32, 32);
    const QVariantMap command = commands.size() == 1 ? commands.first().toMap() : QVariantMap();
    const bool ok = expect(submitted && submittedWidth == 32 && submittedHeight == 32 &&
                           command.value(QStringLiteral("type")).toString() == QLatin1String("path") &&
                           command.value(QStringLiteral("pathData")).toList().size() == 10 &&
                           command.value(QStringLiteral("fillRule")).toInt() == MEGLER_GFX_WINDING &&
                           command.value(QStringLiteral("color")).value<QColor>() == QColor::fromRgba(paint.color),
                           "scene path draw operation is submitted with its geometry and paint");
    host.canvas_free(host.user, canvas);
    return ok ? 0 : 1;
}

int nativeSceneDeferredRectClipOnly()
{
    PreviewGpuCanvasHost gpu;
    megler_gfx_host host = *mg_gfx_standin();
    gpu.install(&host);
    PreviewSceneFrame submitted;
    gpu.setNativeTypedSceneFrameCallback([&](const PreviewSceneFrame &frame, int, int) {
        submitted = frame;
        return true;
    });

    void *canvas = host.canvas_new_scene(host.user, 32, 32);
    if (!expect(canvas != nullptr, "deferred clip test canvas allocation"))
        return 1;
    host.begin_scene_frame(host.user, canvas, 32, 32);
    const uint64_t identity[] = {7};
    host.scene_operation_identity(host.user, canvas, identity, 1);
    const float triangle[] = {
        MEGLER_GFX_PATH_MOVE, 0, 0,
        MEGLER_GFX_PATH_LINE, 20, 0,
        MEGLER_GFX_PATH_LINE, 10, 20,
        MEGLER_GFX_PATH_CLOSE
    };
    const float translated[] = {1, 0, 3, 0, 1, 4};
    megler_gfx_paint paint = {};
    paint.color = 0xff00ff00u;
    paint.style = MEGLER_GFX_FILL;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = -1;

    host.clip_path(host.user, canvas, triangle, sizeof(triangle) / sizeof(triangle[0]),
                   MEGLER_GFX_WINDING, MEGLER_GFX_CLIP_INTERSECT);
    host.clip_rect(host.user, canvas, 2, 3, 14, 15, MEGLER_GFX_CLIP_INTERSECT);
    host.save(host.user, canvas);
    host.clip_rect(host.user, canvas, 5, 6, 10, 12, MEGLER_GFX_CLIP_INTERSECT);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    host.restore(host.user, canvas);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    host.set_matrix(host.user, canvas, translated);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    const bool presented = host.present_scene_frame(host.user, canvas, 32, 32);

    const bool matches = presented && submitted.size() == 3 &&
                           submitted[0].clip == QRectF(5, 6, 5, 6) &&
                           submitted[0].clipPath.contains(QPointF(15, 2)) &&
                           !submitted[0].clipPath.contains(QPointF(19, 19)) &&
                           submitted[1].clip == QRectF(2, 3, 12, 12) &&
                           submitted[1].clipPath.contains(QPointF(15, 2)) &&
                           !submitted[1].clipPath.contains(QPointF(19, 19)) &&
                           submitted[2].clip == QRectF(-1, -1, 12, 12) &&
                           submitted[2].clipPath.contains(QPointF(5, 4)) &&
                           !submitted[2].clipPath.contains(QPointF(15, 0));
    const bool ok = expect(matches,
                           "deferred rectangle clips preserve nested, saved and transformed clip semantics");
    host.canvas_free(host.user, canvas);
    return ok ? 0 : 1;
}

int nativeSceneBitmapFilterOnly(bool typed)
{
    PreviewGpuCanvasHost gpu;
    const megler_gfx_host *cpu = mg_gfx_standin();
    megler_gfx_host host = *cpu;
    gpu.install(&host);
    PreviewSceneFrame typedFrame;
    QVariantList variantFrame;
    if (typed) {
        gpu.setNativeTypedSceneFrameCallback([&](const PreviewSceneFrame &frame, int, int) {
            typedFrame = frame;
            return true;
        });
    } else {
        gpu.setNativeSceneFrameCallback([&](const QVariantList &frame, int, int) {
            variantFrame = frame;
            return true;
        });
    }

    QImage source(3, 1, QImage::Format_ARGB32_Premultiplied);
    source.setPixelColor(0, 0, QColor(200, 30, 70, 255));
    source.setPixelColor(1, 0, QColor(15, 110, 220, 128));
    source.setPixelColor(2, 0, QColor(90, 50, 20, 0));
    megler_gfx_image image = {source.constBits(), 3, 1, source.bytesPerLine(), 8321, 1};
    const float src[] = {0, 0, 3, 1};
    const float dst[] = {0, 0, 3, 1};
    megler_gfx_paint paint = {};
    paint.color = 0x80ffffffu;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
    paint.filter_color = 0x8040c020u;

    void *canvas = host.canvas_new_scene(host.user, 20, 20);
    if (!expect(canvas != nullptr, "scene bitmap filter canvas"))
        return 1;
    host.begin_scene_frame(host.user, canvas, 20, 20);
    const uint64_t identity[] = {5, 6};
    host.scene_operation_identity(host.user, canvas, identity, 2);
    const float matrix[] = {1, 0, 4, 0, 1, 5};
    host.set_matrix(host.user, canvas, matrix);
    host.clip_rect(host.user, canvas, 0, 0, 3, 1, MEGLER_GFX_CLIP_INTERSECT);
    host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
    host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
    paint.filter_mode = MEGLER_GFX_BLEND_DST;
    host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
    paint.filter_mode = MEGLER_GFX_BLEND_SRC_OUT;
    sceneFilterWarnings = 0;
    const QtMessageHandler previousHandler = qInstallMessageHandler(captureSceneFilterWarning);
    host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
    qInstallMessageHandler(previousHandler);
    bool ok = expect(sceneFilterWarnings == 1, "unsupported filter remains diagnosed");
    paint.filter_mode = MEGLER_GFX_BLEND_MODULATE;
    unsupportedDiagnostics.clear();
    const QtMessageHandler previousDiagnostic = qInstallMessageHandler(captureUnsupportedDiagnostic);
    host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
    qInstallMessageHandler(previousDiagnostic);
    ok = expect(unsupportedDiagnostics.contains(
                    QStringLiteral("Native scene omits unsupported operation: bitmap filter MULTIPLY")) &&
                NativeSceneUnsupported::occurrenceReport().contains(QStringLiteral("bitmap_filter_multiply=")),
                "unsupported MULTIPLY bitmap filter uses its fixed category") && ok;
    ok = expect(host.present_scene_frame(host.user, canvas, 20, 20),
                "filtered scene frame submitted") && ok;
    const int count = typed ? typedFrame.size() : variantFrame.size();
    ok = expect(count == 3, "SRC_IN and identity filters queued; unsupported filter omitted") && ok;
    if (count == 3) {
        const QImage tinted = typed ? typedFrame[0].image :
            variantFrame[0].toMap().value(QStringLiteral("image")).value<QImage>();
        const QImage again = typed ? typedFrame[1].image :
            variantFrame[1].toMap().value(QStringLiteral("image")).value<QImage>();
        const QImage unchanged = typed ? typedFrame[2].image :
            variantFrame[2].toMap().value(QStringLiteral("image")).value<QImage>();
        const qreal opacity = typed ? typedFrame[0].opacity :
            variantFrame[0].toMap().value(QStringLiteral("opacity")).toReal();
        ok = expect(tinted.cacheKey() == again.cacheKey() && unchanged == source &&
                    qAbs(opacity - 128.0 / 255.0) < 0.001,
                    "tint cache, identity filter, and paint alpha") && ok;
        if (typed) {
            ok = expect(typedFrame[0].identity == (QVector<quint64>() << 5 << 6) &&
                        typedFrame[0].subIndex == 0 && typedFrame[1].subIndex == 1 &&
                        typedFrame[0].matrix.dx() == 4 && typedFrame[0].matrix.dy() == 5 &&
                        typedFrame[0].clip == QRectF(0, 0, 3, 1) &&
                        typedFrame[0].sourceRect == QRectF(0, 0, 3, 1),
                        "tinted command preserves order, identity, transform and clip") && ok;
        } else {
            const QVariantMap command = variantFrame[0].toMap();
            ok = expect(command.value(QStringLiteral("matrix")).toList().at(4).toReal() == 4 &&
                        command.value(QStringLiteral("clip")).toList().at(2).toReal() == 3 &&
                        command.value(QStringLiteral("sourceRect")).toRectF() == QRectF(0, 0, 3, 1),
                        "variant tinted command preserves transform and clip") && ok;
        }

        QByteArray reference(3 * 4, '\0');
        void *cpuCanvas = cpu->canvas_new(cpu->user, reference.data(), 3, 1, 12);
        paint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
        cpu->draw_bitmap(cpu->user, cpuCanvas, &image, src, dst, &paint);
        cpu->canvas_free(cpu->user, cpuCanvas);
        QImage rendered(3, 1, QImage::Format_ARGB32_Premultiplied);
        rendered.fill(Qt::transparent);
        QPainter painter(&rendered);
        painter.setOpacity(opacity);
        painter.drawImage(0, 0, tinted);
        painter.end();
        const QByteArray actual(reinterpret_cast<const char *>(rendered.constBits()), 12);
        ok = expect(pixelsMatch(actual, reference, 2),
                    "SRC_IN tint matches CPU reference including transparent and translucent pixels") && ok;

        QByteArray sceneReference(20 * 20 * 4, '\0');
        cpuCanvas = cpu->canvas_new(cpu->user, sceneReference.data(), 20, 20, 80);
        cpu->draw_color(cpu->user, cpuCanvas, 0xff102030u, MEGLER_GFX_BLEND_SRC);
        cpu->set_matrix(cpu->user, cpuCanvas, matrix);
        cpu->clip_rect(cpu->user, cpuCanvas, 0, 0, 3, 1, MEGLER_GFX_CLIP_INTERSECT);
        cpu->draw_bitmap(cpu->user, cpuCanvas, &image, src, dst, &paint);
        cpu->draw_bitmap(cpu->user, cpuCanvas, &image, src, dst, &paint);
        paint.filter_mode = MEGLER_GFX_BLEND_DST;
        cpu->draw_bitmap(cpu->user, cpuCanvas, &image, src, dst, &paint);
        cpu->canvas_free(cpu->user, cpuCanvas);
        QImage composite(20, 20, QImage::Format_ARGB32_Premultiplied);
        composite.fill(QColor(16, 32, 48));
        QPainter compositePainter(&composite);
        compositePainter.translate(4, 5);
        compositePainter.setClipRect(QRectF(0, 0, 3, 1));
        compositePainter.setOpacity(opacity);
        compositePainter.drawImage(0, 0, tinted);
        compositePainter.drawImage(0, 0, again);
        compositePainter.drawImage(0, 0, unchanged);
        compositePainter.end();
        const QByteArray sceneActual(reinterpret_cast<const char *>(composite.constBits()), 20 * 20 * 4);
        ok = expect(pixelsMatch(sceneActual, sceneReference, 3),
                    "ordered filtered bitmaps retain clipping and transform in composition") && ok;

        host.begin_scene_frame(host.user, canvas, 20, 20);
        source.fill(Qt::blue);
        image.pixels = source.constBits();
        image.version = 2;
        host.bitmap_changed(host.user, image.id);
        paint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
        paint.filter_color = 0xffdd3311u;
        host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
        host.present_scene_frame(host.user, canvas, 20, 20);
        const QImage updated = typed ? typedFrame[0].image :
            variantFrame[0].toMap().value(QStringLiteral("image")).value<QImage>();
        ok = expect(updated.cacheKey() != tinted.cacheKey() &&
                    updated.pixelColor(0, 0) == QColor(221, 51, 17),
                    "new bitmap version and tint invalidate cached pixels") && ok;
        host.begin_scene_frame(host.user, canvas, 20, 20);
        paint.filter_color = 0xff224466u;
        host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
        host.present_scene_frame(host.user, canvas, 20, 20);
        const QImage recolored = typed ? typedFrame[0].image :
            variantFrame[0].toMap().value(QStringLiteral("image")).value<QImage>();
        ok = expect(recolored.cacheKey() != updated.cacheKey() &&
                    recolored.pixelColor(0, 0) == QColor(34, 68, 102),
                    "a new tint invalidates cached pixels without a bitmap version change") && ok;
    }
    host.canvas_free(host.user, canvas);

    source.setPixelColor(0, 0, QColor(200, 30, 70, 255));
    source.setPixelColor(1, 0, QColor(15, 110, 220, 128));
    source.setPixelColor(2, 0, QColor(0, 0, 0, 0));
    image.pixels = source.constBits();
    image.version = 3;
    host.bitmap_changed(host.user, image.id);
    canvas = host.canvas_new_scene(host.user, 20, 20);
    if (!expect(canvas != nullptr, "SRC_ATOP scene canvas"))
        return 1;
    for (const uint32_t filter : {0x0040c020u, 0x8040c020u, 0xff40c020u}) {
        paint.color = 0x80ffffffu;
        paint.filter_mode = MEGLER_GFX_BLEND_SRC_ATOP;
        paint.filter_color = filter;
        host.begin_scene_frame(host.user, canvas, 20, 20);
        host.scene_operation_identity(host.user, canvas, identity, 2);
        host.set_matrix(host.user, canvas, matrix);
        host.clip_rect(host.user, canvas, 0, 0, 3, 1, MEGLER_GFX_CLIP_INTERSECT);
        host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
        host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
        paint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
        host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
        const bool sent = host.present_scene_frame(host.user, canvas, 20, 20);
        const int count = typed ? typedFrame.size() : variantFrame.size();
        if (!expect(sent && count == 3, "SRC_ATOP, cache reuse and SRC_IN commands submitted")) {
            ok = false;
            continue;
        }
        const QImage atop = typed ? typedFrame[0].image :
            variantFrame[0].toMap().value(QStringLiteral("image")).value<QImage>();
        const QByteArray fixturePath = qgetenv("ACL_SRC_ATOP_FIXTURE");
        if (typed && filter == 0x8040c020u && !fixturePath.isEmpty())
            ok = expect(atop.save(QString::fromLocal8Bit(fixturePath)),
                        "write SRC_ATOP GLES test fixture") && ok;
        const QImage again = typed ? typedFrame[1].image :
            variantFrame[1].toMap().value(QStringLiteral("image")).value<QImage>();
        const QImage in = typed ? typedFrame[2].image :
            variantFrame[2].toMap().value(QStringLiteral("image")).value<QImage>();
        const qreal opacity = typed ? typedFrame[0].opacity :
            variantFrame[0].toMap().value(QStringLiteral("opacity")).toReal();
        ok = expect(atop.cacheKey() == again.cacheKey() && atop.cacheKey() != in.cacheKey() &&
                    qAbs(opacity - 128.0 / 255.0) < 0.001,
                    "SRC_ATOP cache distinguishes mode and preserves paint opacity") && ok;
        if (typed)
            ok = expect(typedFrame[0].identity == (QVector<quint64>() << 5 << 6) &&
                        typedFrame[0].subIndex == 0 && typedFrame[1].subIndex == 1 &&
                        typedFrame[0].matrix.dx() == 4 && typedFrame[0].matrix.dy() == 5 &&
                        typedFrame[0].clip == QRectF(0, 0, 3, 1) &&
                        typedFrame[0].sourceRect == QRectF(0, 0, 3, 1),
                        "SRC_ATOP retains order, identity, transform and clipping") && ok;
        QByteArray reference(12, '\0');
        void *cpuCanvas = cpu->canvas_new(cpu->user, reference.data(), 3, 1, 12);
        paint.filter_mode = MEGLER_GFX_BLEND_SRC_ATOP;
        cpu->draw_bitmap(cpu->user, cpuCanvas, &image, src, dst, &paint);
        cpu->canvas_free(cpu->user, cpuCanvas);
        QImage rendered(3, 1, QImage::Format_ARGB32_Premultiplied);
        rendered.fill(Qt::transparent);
        QPainter painter(&rendered);
        painter.setOpacity(opacity);
        painter.drawImage(0, 0, atop);
        painter.end();
        const QByteArray actual(reinterpret_cast<const char *>(rendered.constBits()), 12);
        ok = expect(pixelsMatch(actual, reference, 2),
                    "SRC_ATOP matches CPU reference at transparent and translucent pixels") && ok;
    }
    host.canvas_free(host.user, canvas);
    return ok ? 0 : 1;
}

int nativeTypedSceneCommandOnly()
{
    PreviewGpuCanvasHost gpuCanvas;
    megler_gfx_host host = *mg_gfx_standin();
    gpuCanvas.install(&host);
    PreviewSceneFrame submitted;
    int submittedWidth = 0;
    int submittedHeight = 0;
    gpuCanvas.setNativeTypedSceneFrameCallback([&](const PreviewSceneFrame &frame, int width, int height) {
        submitted = frame;
        submittedWidth = width;
        submittedHeight = height;
        return true;
    });
    void *canvas = host.canvas_new_scene(host.user, 32, 24);
    if (!expect(canvas && host.scene_operation_identity, "typed scene host callbacks"))
        return 1;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    const uint64_t firstPath[] = {11, 22, 33};
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    const float matrix[] = {1, 0, 4, 0, 1, 5};
    host.set_matrix(host.user, canvas, matrix);
    megler_gfx_paint paint = {};
    paint.color = 0xff00ff00u;
    paint.style = MEGLER_GFX_FILL;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = -1;
    paint.text_size = 12;
    paint.text_scale_x = 1;
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    host.draw_round_rect(host.user, canvas, 1, 2, 8, 9, 2, 3, &paint, nullptr);
    const uint64_t secondPath[] = {11, 22, 44};
    host.scene_operation_identity(host.user, canvas, secondPath, 3);
    QImage bitmap(2, 2, QImage::Format_ARGB32_Premultiplied);
    bitmap.fill(Qt::red);
    megler_gfx_image image = {bitmap.constBits(), 2, 2, bitmap.bytesPerLine(), 0, 7};
    const float src[] = {0, 0, 2, 2};
    const float dst[] = {2, 3, 10, 11};
    bool ok = expect(!host.draw_canvas(host.user, canvas, nullptr, src, dst, &paint),
                     "scene canvas copy reports unsupported instead of dropping the image");
    host.draw_bitmap(host.user, canvas, &image, src, dst, &paint);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON,
                             2, 3, 10, 8, 0, 0, MEGLER_GFX_CONTROL_ENABLED, 0xff00ff00u);
    const uint16_t text[] = {'o', 'k'};
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    const float path[] = {MEGLER_GFX_PATH_MOVE, 1, 1, MEGLER_GFX_PATH_LINE, 5, 1,
                          MEGLER_GFX_PATH_LINE, 3, 5, MEGLER_GFX_PATH_CLOSE};
    host.draw_path(host.user, canvas, path, sizeof(path) / sizeof(path[0]),
                   MEGLER_GFX_WINDING, &paint, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) &&
                submittedWidth == 32 && submittedHeight == 24 && submitted.size() == 6,
                "typed frame submits all ordered commands") && ok;
    if (submitted.size() == 6) {
        ok = expect(submitted[0].type == PreviewSceneCommand::Rectangle &&
                    submitted[0].identity == (QVector<quint64>() << 11 << 22 << 33) &&
                    submitted[0].subIndex == 0 && submitted[1].subIndex == 1 &&
                    submitted[1].type == PreviewSceneCommand::RoundRectangle &&
                    submitted[0].matrix.dx() == 4 && submitted[0].matrix.dy() == 5 &&
                    submitted[0].clip == QRectF(-4, -5, 32, 24) &&
                    submitted[2].type == PreviewSceneCommand::Bitmap &&
                    submitted[2].bitmapVersion == 7 &&
                    submitted[2].image.pixelColor(0, 0) == QColor(Qt::red) &&
                    submitted[2].identity == (QVector<quint64>() << 11 << 22 << 44) &&
                    submitted[2].subIndex == 0 &&
                    submitted[3].type == PreviewSceneCommand::Control &&
                    submitted[4].type == PreviewSceneCommand::Text &&
                    submitted[4].text == QLatin1String("ok") &&
                    submitted[5].type == PreviewSceneCommand::Path &&
                    submitted[5].pathData.size() == 10,
                    "typed commands retain payload, operation identity and sub-index") && ok;
    }
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_PAGE_TITLE, 23);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             2, 3, 10, 8, 0, 0, MEGLER_GFX_SEMANTIC_SECTION_TITLE, 24);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_END,
                             2, 3, 10, 8, 0, 0, MEGLER_GFX_SEMANTIC_SECTION_TITLE, 24);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_END,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_PAGE_TITLE, 23);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 4 &&
                submitted[0].semanticRole == MEGLER_GFX_SEMANTIC_PAGE_TITLE &&
                submitted[0].semanticViewId == 23 && submitted[0].semanticBounds == QRectF(1, 2, 20, 10) &&
                submitted[1].semanticRole == MEGLER_GFX_SEMANTIC_SECTION_TITLE &&
                submitted[1].semanticViewId == 24 &&
                submitted[0].semanticOccurrence != 0 &&
                submitted[1].semanticOccurrence != submitted[0].semanticOccurrence &&
                submitted[2].semanticOccurrence == submitted[0].semanticOccurrence &&
                submitted[2].semanticRole == MEGLER_GFX_SEMANTIC_PAGE_TITLE &&
                submitted[3].semanticRole == 0,
                "semantic scopes follow the ordered commands, including nested views") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_BUTTON_TEXT, 25);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_CONTROL_ENABLED, 0);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_END,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_BUTTON_TEXT, 25);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_BUTTON_TEXT, 25);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_END,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_BUTTON_TEXT, 25);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 3 &&
                submitted[0].type == PreviewSceneCommand::Control &&
                submitted[0].semanticRole == MEGLER_GFX_SEMANTIC_BUTTON_TEXT &&
                submitted[0].semanticViewId == 25 &&
                submitted[0].semanticOccurrence == submitted[1].semanticOccurrence &&
                submitted[2].semanticViewId == 25 &&
                submitted[2].semanticOccurrence != submitted[0].semanticOccurrence,
                "control and text share a view occurrence; repeated draws remain distinct") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             0, 0, 30, 20, 0, 0, MEGLER_GFX_SEMANTIC_TOP_PANEL, 30);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_BUTTON_TEXT, 31);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_END,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_BUTTON_TEXT, 31);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_END,
                             0, 0, 30, 20, 0, 0, MEGLER_GFX_SEMANTIC_TOP_PANEL, 30);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 2 &&
                submitted[0].semanticRole == MEGLER_GFX_SEMANTIC_BUTTON_TEXT &&
                submitted[0].panelRole == MEGLER_GFX_SEMANTIC_TOP_PANEL &&
                submitted[0].panelViewId == 30 && submitted[0].panelOccurrence != 0 &&
                submitted[1].panelRole == 0,
                "nested content retains its panel identity without leaking past the panel") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             0, 0, 30, 20, 0, 0, MEGLER_GFX_SEMANTIC_BOTTOM_PANEL, 32);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 1 &&
                submitted[0].panelRole == 0 && submitted[0].panelOccurrence == 0,
                "unbalanced scope clears panel identity") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_PAGE_TITLE, 23);
    const float textMatrix[] = {1, 0, 7, 0, 1, 9};
    host.set_matrix(host.user, canvas, textMatrix);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_END,
                             1, 2, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_PAGE_TITLE, 23);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 1 &&
                submitted[0].semanticBounds == QRectF(-2, -2, 20, 10) &&
                submitted[0].matrix.dx() == 7 && submitted[0].matrix.dy() == 9,
                "semantic bounds follow the text command's coordinate system") && ok;
    host.set_matrix(host.user, canvas, matrix);
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.draw_native_control(host.user, canvas, MEGLER_GFX_SEMANTIC_BEGIN,
                             0, 0, 20, 10, 0, 0, MEGLER_GFX_SEMANTIC_PAGE_TITLE, 23);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 1 &&
                submitted[0].semanticRole == 0, "unbalanced scope discards frame semantics") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 1 &&
                submitted[0].semanticRole == 0, "semantic scopes do not leak across frames") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    ok = expect(host.begin_native_control_fallback && host.end_native_control_fallback &&
                host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                   1, 2, 10, 10, 0, 0.5,
                                                   MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_ACTIVE, 0),
                "busy control can retain recorded fallback") && ok;
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    host.end_native_control_fallback(host.user, canvas);
    host.draw_rect(host.user, canvas, 9, 2, 12, 9, &paint, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 4 &&
                submitted[0].type == PreviewSceneCommand::Control && submitted[0].hasRecordedFallback &&
                submitted[0].controlSecondary == 0.5f &&
                submitted[0].matrix.dx() == 4 && submitted[0].matrix.dy() == 5 &&
                submitted[1].type == PreviewSceneCommand::Rectangle &&
                submitted[2].type == PreviewSceneCommand::FallbackEnd &&
                submitted[3].type == PreviewSceneCommand::Rectangle,
                "busy marker, original drawing and following graphics retain their order") && ok;
    for (int kind : {MEGLER_GFX_CONTROL_SWITCH, MEGLER_GFX_CONTROL_RADIO,
                     MEGLER_GFX_CONTROL_CHECKBOX, MEGLER_GFX_CONTROL_SLIDER,
                     MEGLER_GFX_CONTROL_WIDGET_BUSY, MEGLER_GFX_CONTROL_WIDGET_PROGRESS,
                     MEGLER_GFX_CONTROL_WIDGET_PROGRESS_CIRCLE}) {
        host.begin_scene_frame(host.user, canvas, 32, 24);
        const float value = kind == MEGLER_GFX_CONTROL_WIDGET_BUSY ? 24
                          : kind == MEGLER_GFX_CONTROL_WIDGET_PROGRESS ? 0.25f
                          : kind == MEGLER_GFX_CONTROL_WIDGET_PROGRESS_CIRCLE ? 0.6f
                          : kind == MEGLER_GFX_CONTROL_SWITCH || kind == MEGLER_GFX_CONTROL_CHECKBOX ? 1
                          : kind == MEGLER_GFX_CONTROL_RADIO ? 1
                          : kind == MEGLER_GFX_CONTROL_SLIDER ? 0.65f : 0;
        const float secondary = kind == MEGLER_GFX_CONTROL_WIDGET_BUSY ? 1
                              : kind == MEGLER_GFX_CONTROL_WIDGET_PROGRESS ? 0.75f : 0;
        const int flags = MEGLER_GFX_CONTROL_ENABLED |
            ((kind == MEGLER_GFX_CONTROL_SWITCH || kind == MEGLER_GFX_CONTROL_RADIO ||
              kind == MEGLER_GFX_CONTROL_CHECKBOX) && value > 0 ? MEGLER_GFX_CONTROL_CHECKED : 0);
        ok = expect(host.begin_native_control_fallback(host.user, canvas, kind,
                                                       1, 2, 20, 10, value, secondary,
                                                       flags, 0),
                    "native control captures its Android drawing") && ok;
        host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
        host.end_native_control_fallback(host.user, canvas);
        ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 3 &&
                    submitted[0].controlKind == kind && submitted[0].controlValue == value &&
                    submitted[0].controlSecondary == secondary && submitted[0].controlFlags == flags &&
                    submitted[0].hasRecordedFallback &&
                    submitted[1].type == PreviewSceneCommand::Rectangle &&
                    submitted[2].type == PreviewSceneCommand::FallbackEnd,
                    "native control retains its values and ordered fallback") && ok;
    }
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_SWITCH,
                                                   2, 2, 10, 6, 1, 0,
                                                   MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_FALLBACK_SCENE, 0),
                "scene fallback begins") && ok;
    host.draw_rect(host.user, canvas, 0, 0, 20, 10, &paint, nullptr);
    host.draw_rect(host.user, canvas, 3, 3, 8, 7, &paint, nullptr);
    host.draw_rect(host.user, canvas, 0, 0, 20, 10, &paint, nullptr);
    host.end_native_control_fallback(host.user, canvas);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 5 &&
                submitted[0].type == PreviewSceneCommand::Rectangle &&
                submitted[1].type == PreviewSceneCommand::Control &&
                submitted[1].controlFlags == MEGLER_GFX_CONTROL_ENABLED && submitted[1].hasRecordedFallback &&
                submitted[2].rect == QRectF(3, 3, 5, 4) && submitted[3].rect == QRectF(0, 0, 20, 10) &&
                submitted[4].type == PreviewSceneCommand::FallbackEnd,
                "scene fallback keeps only leading covering background under the native control") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_CHECKBOX,
                                                   2, 2, 10, 6, 0, 0,
                                                   MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_FALLBACK_SCENE, 0),
                "scene fallback with text begins") && ok;
    host.draw_text(host.user, canvas, text, 2, 3, 6, &paint, nullptr, nullptr);
    host.end_native_control_fallback(host.user, canvas);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() >= 2 &&
                submitted[0].type == PreviewSceneCommand::Control && submitted[0].hasRecordedFallback &&
                submitted.last().type == PreviewSceneCommand::FallbackEnd,
                "scene fallback replaces the control whatever the app drew inside it") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.draw_rect(host.user, canvas, 0, 0, 20, 10, &paint, nullptr);
    ok = expect(host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_CHECKBOX,
                                                   2, 2, 10, 6, 0, 0,
                                                   MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_FALLBACK_SCENE, 0),
                "scene fallback with CLEAR begins") && ok;
    megler_gfx_paint clearPaint = paint;
    clearPaint.blend = MEGLER_GFX_BLEND_CLEAR;
    host.draw_rect(host.user, canvas, 3, 3, 5, 5, &clearPaint, nullptr);
    host.end_native_control_fallback(host.user, canvas);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 2 &&
                submitted[0].type == PreviewSceneCommand::Rectangle &&
                submitted[1].type == PreviewSceneCommand::Clear,
                "CLEAR retains its original unconditional scene semantics") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(!host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_WIDGET_PROGRESS_CIRCLE,
                                                    1, 2, 20, 20, 1.1f, 0, MEGLER_GFX_CONTROL_ENABLED, 0) &&
                !host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_WIDGET_PROGRESS_CIRCLE,
                                                    1, 2, 20, 20, 0.5f, 1, MEGLER_GFX_CONTROL_ENABLED, 0) &&
                !host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_WIDGET_PROGRESS_CIRCLE,
                                                    1, 2, 0, 20, 0.5f, 0, MEGLER_GFX_CONTROL_ENABLED, 0) &&
                !host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_SWITCH,
                                                    1, 2, 20, 10, 1.1f, 0, MEGLER_GFX_CONTROL_ENABLED, 0) &&
                !host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_SLIDER,
                                                    1, 2, 20, 10, 0.5f, 0.1f, MEGLER_GFX_CONTROL_ENABLED, 0),
                "native controls reject invalid values, secondary and size") && ok;
    host.present_scene_frame(host.user, canvas, 32, 24);
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                   1, 2, 10, 10, 0, 1, MEGLER_GFX_CONTROL_ENABLED, 0),
                "capture begins for SRC_ATOP fallback") && ok;
    megler_gfx_paint atopPaint = paint;
    atopPaint.filter_mode = MEGLER_GFX_BLEND_SRC_ATOP;
    atopPaint.filter_color = 0x800000ffu;
    host.draw_bitmap(host.user, canvas, &image, src, dst, &atopPaint);
    host.end_native_control_fallback(host.user, canvas);
    const bool atopSubmitted = host.present_scene_frame(host.user, canvas, 32, 24);
    ok = expect(atopSubmitted && submitted.size() == 1 &&
                submitted[0].type == PreviewSceneCommand::Bitmap &&
                submitted[0].image.pixelColor(0, 0) == QColor(127, 0, 128),
                "SRC_ATOP bitmap remains when busy substitution rejects bitmap fallback") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                   1, 2, 10, 10, 0, 1, MEGLER_GFX_CONTROL_ENABLED, 0),
                "capture begins for unsupported bitmap filter") && ok;
    atopPaint.filter_mode = MEGLER_GFX_BLEND_SRC_OUT;
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    host.draw_bitmap(host.user, canvas, &image, src, dst, &atopPaint);
    host.end_native_control_fallback(host.user, canvas);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 1 &&
                submitted[0].type == PreviewSceneCommand::Rectangle,
                "unsupported bitmap filter still rejects busy control substitution") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(!host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                    1, 2, 10, 10, 0, -0.1f, 0, 0) &&
                !host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                    1, 2, 10, 10, 0, 1.1f, 0, 0) &&
                host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                   1, 2, 10, 10, 0, 1, MEGLER_GFX_CONTROL_ENABLED, 0),
                "capture validates opacity and accepts visible refresh") && ok;
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    megler_gfx_paint unsupportedPaint = paint;
    unsupportedPaint.filter_mode = MEGLER_GFX_BLEND_XOR;
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &unsupportedPaint, nullptr);
    host.end_native_control_fallback(host.user, canvas);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 1 &&
                submitted[0].type == PreviewSceneCommand::Rectangle,
                "unsupported fallback leaves existing scene commands without native substitution") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                   1, 2, 10, 10, 0, 1, 0, 0),
                "capture begins before nested direct control") && ok;
    host.draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON, 1, 2, 10, 10, 0, 0,
                             MEGLER_GFX_CONTROL_ENABLED, 0);
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    host.end_native_control_fallback(host.user, canvas);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 2 &&
                submitted[0].type == PreviewSceneCommand::Control && !submitted[0].hasRecordedFallback &&
                submitted[1].type == PreviewSceneCommand::Rectangle,
                "nested direct control rejects outer fallback without losing scene commands") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                   1, 2, 10, 10, 0, 1, 0, 0),
                "capture begins before interrupted frame") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.begin_native_control_fallback(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                                   1, 2, 10, 10, 0, 1, 0, 0),
                "new frame resets interrupted capture") && ok;
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    host.end_native_control_fallback(host.user, canvas);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 3 &&
                submitted[0].hasRecordedFallback && submitted[2].type == PreviewSceneCommand::FallbackEnd,
                "next frame records fresh fallback") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.try_draw_native_control &&
                !host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                              0, 0, 10, 10, 0, 0, MEGLER_GFX_CONTROL_ENABLED, 0) &&
                !host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON,
                                              0, 0, 10, 10, 0, 0, MEGLER_GFX_CONTROL_ENABLED, 0) &&
                !host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON,
                                              0, 0, 10, 10, 65536, 0,
                                              MEGLER_GFX_CONTROL_FALLBACK_COLOR, 0) &&
                !host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON,
                                              0, 0, 10, 10, 6, 0,
                                              MEGLER_GFX_CONTROL_FALLBACK_SHAPE, 0) &&
                !host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_TEXT_FIELD,
                                              0, 0, 10, 10, 6, 1,
                                              MEGLER_GFX_CONTROL_FALLBACK_UNDERLINE, 0) &&
                host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON,
                                             0, 0, 10, 10, 0x8044, 0x5566,
                                             MEGLER_GFX_CONTROL_FALLBACK_COLOR, 0) &&
                host.present_scene_frame(host.user, canvas, 32, 24) &&
                submitted.size() == 1 && submitted[0].controlValue == 0x8044 &&
                submitted[0].controlSecondary == 0x5566,
                "conditional native control requires an intact color fallback") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    ok = expect(host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON,
                                            0, 0, 10, 10, 4, 0,
                                            MEGLER_GFX_CONTROL_FALLBACK_SHAPE, 0x80445566u) &&
                host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_TEXT_FIELD,
                                             0, 0, 20, 10, 3, 2,
                                             MEGLER_GFX_CONTROL_FALLBACK_UNDERLINE, 0xcc112233u) &&
                host.present_scene_frame(host.user, canvas, 32, 24) &&
                submitted.size() == 2 && submitted[0].controlValue == 4 &&
                submitted[0].color == QColor::fromRgba(0x80445566u) &&
                submitted[1].controlSecondary == 2 &&
                submitted[1].color == QColor::fromRgba(0xcc112233u),
                "rounded button and field retain their fallback geometry and color") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    host.draw_color(host.user, canvas, 0xff0000ffu, MEGLER_GFX_BLEND_SRC);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) &&
                submitted.size() == 1 && submitted[0].color == QColor(Qt::blue) &&
                submitted[0].rect == QRectF(0, 0, 32, 24),
                "typed source color replaces earlier commands") && ok;
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.clip_rect(host.user, canvas, 50, 50, 60, 60, MEGLER_GFX_CLIP_DIFFERENCE);
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) &&
                submitted.size() == 1 && submitted[0].clip == QRectF(-4, -5, 32, 24),
                "subtracting an off-screen clip retains visible scene commands") && ok;
    host.canvas_free(host.user, canvas);
    canvas = host.canvas_new_scene(host.user, 32, 24);
    host.begin_scene_frame(host.user, canvas, 48, 36);
    host.scene_operation_identity(host.user, canvas, firstPath, 3);
    host.clip_rect(host.user, canvas, 0, 0, 5, 36, MEGLER_GFX_CLIP_DIFFERENCE);
    host.draw_rect(host.user, canvas, 1, 2, 8, 9, &paint, nullptr);
    const bool presentedResized = host.present_scene_frame(host.user, canvas, 48, 36);
    if (!presentedResized || submitted.size() != 1 || submitted[0].clip != QRectF(5, 0, 43, 36)) {
        std::fprintf(stderr, "resized difference: presented=%d commands=%d\n",
                     presentedResized, submitted.size());
    }
    ok = expect(presentedResized &&
                submitted.size() == 1 && submitted[0].clip == QRectF(5, 0, 43, 36),
                "subtracting an edge uses the current scene dimensions") && ok;
    host.canvas_free(host.user, canvas);
    canvas = host.canvas_new_scene(host.user, 32, 24);
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.clip_rect(host.user, canvas, 4, 4, 8, 8, MEGLER_GFX_CLIP_DIFFERENCE);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    host.draw_text(host.user, canvas, text, 2, 3, 12, &paint, nullptr, nullptr);
    ok = expect(!host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUTTON,
                                             0, 0, 10, 10, 0x8044, 0x5566,
                                             MEGLER_GFX_CONTROL_FALLBACK_COLOR, 0) &&
                host.present_scene_frame(host.user, canvas, 32, 24) &&
                submitted.size() == 2 &&
                !submitted[0].clipPath.isEmpty() &&
                submitted[0].clipPath.contains(QPointF(2, 2)) &&
                !submitted[0].clipPath.contains(QPointF(6, 6)) &&
                submitted[1].clipPath == submitted[0].clipPath,
                "complex clips retain their holes and reject unsupported native controls") && ok;
    host.canvas_free(host.user, canvas);
    canvas = host.canvas_new_scene(host.user, 32, 24);
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.clip_rect(host.user, canvas, 4, 4, 8, 8, MEGLER_GFX_CLIP_DIFFERENCE);
    const float singular[] = {0, 0, 0, 0, 0, 0};
    host.set_matrix(host.user, canvas, singular);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.isEmpty(),
                "non-invertible transforms do not submit an invalid clip") && ok;
    host.canvas_free(host.user, canvas);
    canvas = host.canvas_new_scene(host.user, 32, 24);
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.clip_rect(host.user, canvas, 4, 4, 8, 8, MEGLER_GFX_CLIP_DIFFERENCE);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    host.save(host.user, canvas);
    host.clip_rect(host.user, canvas, 0, 0, 16, 16, MEGLER_GFX_CLIP_INTERSECT);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    host.restore(host.user, canvas);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    const float translated[] = {1, 0, 3, 0, 1, 0};
    host.set_matrix(host.user, canvas, translated);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    const float identity[] = {1, 0, 0, 0, 1, 0};
    host.set_matrix(host.user, canvas, identity);
    const bool nativeRejected = !host.try_draw_native_control(
        host.user, canvas, MEGLER_GFX_CONTROL_BUTTON, 0, 0, 10, 10, 0x8044, 0x5566,
        MEGLER_GFX_CONTROL_FALLBACK_COLOR, 0);
    host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
    const bool cachePresented = host.present_scene_frame(host.user, canvas, 32, 24);
    bool cacheCorrect = cachePresented && nativeRejected && submitted.size() == 6;
    if (cacheCorrect) {
        cacheCorrect = submitted[0].clipPath == submitted[1].clipPath &&
                       submitted[0].clipPath == submitted[3].clipPath &&
                       submitted[0].clipPath == submitted[5].clipPath &&
                       submitted[2].clip == QRectF(0, 0, 16, 16) &&
                       !submitted[2].clipPath.contains(QPointF(6, 6)) &&
                       !submitted[4].clipPath.contains(QPointF(3, 6)) &&
                       submitted[4].clipPath.contains(QPointF(6, 6));
    }
    ok = expect(cacheCorrect,
                "clip reuse respects changed clips, save/restore, transforms and native fallback") && ok;
    host.canvas_free(host.user, canvas);
    for (const int blend : {MEGLER_GFX_BLEND_CLEAR, MEGLER_GFX_BLEND_SRC}) {
        canvas = host.canvas_new_scene(host.user, 32, 24);
        host.begin_scene_frame(host.user, canvas, 32, 24);
        host.scene_operation_identity(host.user, canvas, firstPath, 3);
        host.draw_rect(host.user, canvas, 0, 0, 20, 20, &paint, nullptr);
        host.clip_rect(host.user, canvas, 4, 4, 8, 8, MEGLER_GFX_CLIP_DIFFERENCE);
        host.draw_color(host.user, canvas, 0xffffffffu, blend);
        const bool presented = host.present_scene_frame(host.user, canvas, 32, 24);
        const bool valid = presented && submitted.size() == (blend == MEGLER_GFX_BLEND_CLEAR ? 2 : 1) &&
            submitted[0].color == QColor::fromRgba(paint.color) &&
            (blend != MEGLER_GFX_BLEND_CLEAR ||
             (submitted[1].type == PreviewSceneCommand::Clear &&
              !submitted[1].clipPath.contains(QPointF(6, 6)) &&
              submitted[1].clipPath.contains(QPointF(2, 2))));
        ok = expect(valid, "partial CLEAR records its clip while unsupported SRC preserves earlier commands") && ok;
        host.canvas_free(host.user, canvas);
    }
    canvas = host.canvas_new_scene(host.user, 32, 24);
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.clip_rect(host.user, canvas, 3, 4, 12, 14, MEGLER_GFX_CLIP_INTERSECT);
    host.set_matrix(host.user, canvas, singular);
    host.draw_color(host.user, canvas, 0, MEGLER_GFX_BLEND_CLEAR);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.size() == 1 &&
                submitted[0].type == PreviewSceneCommand::Clear && submitted[0].matrix.isIdentity() &&
                submitted[0].clipPath.contains(QPointF(5, 5)) &&
                !submitted[0].clipPath.contains(QPointF(15, 15)),
                "draw-color CLEAR uses the device clip even with a singular matrix") && ok;
    host.canvas_free(host.user, canvas);
    canvas = host.canvas_new_scene(host.user, 32, 24);
    host.begin_scene_frame(host.user, canvas, 32, 24);
    host.clip_rect(host.user, canvas, 0, 0, 10, 10, MEGLER_GFX_CLIP_INTERSECT);
    host.clip_rect(host.user, canvas, 0, 0, 10, 10, MEGLER_GFX_CLIP_DIFFERENCE);
    host.draw_color(host.user, canvas, 0, MEGLER_GFX_BLEND_CLEAR);
    ok = expect(host.present_scene_frame(host.user, canvas, 32, 24) && submitted.isEmpty(),
                "draw-color CLEAR with an empty clip does not erase the scene") && ok;
    host.canvas_free(host.user, canvas);
    return ok ? 0 : 1;
}

}

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-typed")) {
        QCoreApplication app(argc, argv);
        return nativeTypedSceneCommandOnly();
    }
    QGuiApplication app(argc, argv);
    const bool expectGpuOrdering = argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--gpu-fence-ordering");
    if (argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-path"))
        return nativeScenePathCommandOnly();
    if (argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-rect-clip"))
        return nativeSceneDeferredRectClipOnly();
    if (argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-bitmap-filter"))
        return nativeSceneBitmapFilterOnly(true) || nativeSceneBitmapFilterOnly(false);
    if (argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-unsupported"))
        return nativeSceneUnsupportedOnly();
    if (argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-bitmap-shader"))
        return nativeSceneBitmapShaderOnly(false);
    if (argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-bitmap-shader-stencil"))
        return nativeSceneBitmapShaderOnly(true);
    if (argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-linear-gradient"))
        return nativeSceneLinearGradientOnly();
    if (argc == 2 && (QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-gpu-snapshot") ||
                      QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-gpu-snapshot-qsg"))) {
        const bool checkSceneComposition =
            QByteArray(argv[1]) == QByteArrayLiteral("--native-scene-gpu-snapshot-qsg");
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGLES);
        format.setVersion(2, 0);
        QOffscreenSurface surface;
        surface.setFormat(format);
        surface.create();
        QOpenGLContext context;
        context.setFormat(format);
        if (!surface.isValid() || !context.create() || !context.isOpenGLES() ||
            !context.makeCurrent(&surface)) {
            std::fprintf(stderr, "SKIP: offscreen OpenGL ES context unavailable\n");
            return 77;
        }
        return nativeEglTexture(&context, false, false, checkSceneComposition) ? 0 : 1;
    }
    {
        mg_java_media_video_draw_begin();
        bool workerMarked = true;
        std::thread otherThread([&]() { workerMarked = mg_java_media_video_draw_active(); });
        otherThread.join();
        const bool currentMarked = mg_java_media_video_draw_active();
        mg_java_media_video_draw_end();
        if (!expect(currentMarked && !workerMarked && !mg_java_media_video_draw_active(),
                    "video draw marker is scoped to the calling thread"))
            return 1;
        VideoBitmapMetrics timing;
        VideoBitmapReport report;
        VideoBitmapSample sample;
        sample.path = VideoBitmapPath::Gpu;
        sample.total = 10000000;
        sample.prep = 1000000; sample.setup = 2000000; sample.draw = 3000000;
        sample.end = 1000000; sample.fence = 1000000; sample.cleanup = 2000000;
        if (!expect(timing.record(1000000000, sample, &report) && report.frames == 1 &&
                    report.gpu == 1 && report.cpu == 0 && report.slow == 0 &&
                    report.total_us == 10000 && report.prep_us == 1000 && report.setup_us == 2000 &&
                    report.draw_us == 3000 && report.end_us == 1000 && report.fence_us == 1000 &&
                    report.cleanup_us == 2000, "video bitmap timing phases and threshold"))
            return 1;
        sample = {};
        sample.path = VideoBitmapPath::Cpu;
        sample.total = 10000001;
        if (!expect(!timing.record(2000000000, sample, &report), "video bitmap timing groups samples"))
            return 1;
        sample.path = VideoBitmapPath::Other;
        sample.total = 2000000;
        if (!expect(timing.record(4000000000, sample, &report) && report.interval_ms == 3000 &&
                    report.frames == 2 && report.cpu == 1 && report.other == 1 && report.slow == 1 &&
                    report.total_us == 12000 && report.max_us == 10000 && report.prep_us == 0,
                    "video bitmap timing reports and resets per-path data"))
            return 1;
    }
    if (!expect(readbackPixelLayout(), "readback flips rows and preserves BGRA, padding and unaligned buffers"))
        return 1;
    if (!mg_core_init())
        return 2;

    std::atomic<bool> metricsEnabled{false};
    auto metrics = std::make_shared<PreviewGpuMetrics>([&]() { return metricsEnabled.load(); });
    const PreviewGpuMetrics::Sample disabledSample = metrics->beginPresent();
    metrics->finishPresent(false, disabledSample, 12, 34);
    metrics->recordReadbackCacheHit(PreviewGpuReadbackReason::Filter);
    metrics->recordCanvasCopy();
    const QString emptyCache = QStringLiteral(
        "readback_cache_flush=0 readback_cache_filter=0 readback_cache_self=0 readback_cache_present=0 canvas_copies_gpu=0 canvas_copies_direct=0");
    const QString disabledInitial = metrics->takeReport();
    if (!expect(!disabledSample.enabled && disabledInitial.contains(QStringLiteral("frames=0 failed=0 samples=0")) &&
                disabledInitial.contains(emptyCache),
                "GPU metrics are disabled by default"))
        return 1;
    metricsEnabled.store(true);
    const PreviewGpuMetrics::Sample presentedReadback = metrics->beginReadback(PreviewGpuReadbackReason::Present);
    metrics->finishReadback(presentedReadback, 11, 5, 4);
    if (!expect(metrics->takeReport().contains(QStringLiteral("readback_flush=0 readback_filter=0 readback_self=0 "
                                                              "readback_gl_us=5 readback_convert_us=4 readback_present=1")),
                "GPU metrics distinguish embedded frame readback"))
        return 1;
    const auto pixelFrame = metrics->beginPresent();
    metrics->finishPresent(true, pixelFrame, 11, 0, true, 23);
    if (!expect(metrics->takeReport().contains(QStringLiteral("pixel_submit_samples=1 pixel_submit_us=23 pixel_submit_max_us=23")) &&
                metrics->takeReport().contains(QStringLiteral("pixel_submit_samples=0 pixel_submit_us=0 pixel_submit_max_us=0")),
                "GPU metrics report and reset the separate embedded pixel submission timing"))
        return 1;
    for (const auto reason : {PreviewGpuReadbackReason::Flush, PreviewGpuReadbackReason::Filter,
                              PreviewGpuReadbackReason::Self, PreviewGpuReadbackReason::Present})
        metrics->recordReadbackCacheHit(reason);
    metrics->recordFilterFallback(PreviewGpuFilterFallbackReason::UnsupportedMode);
    metrics->recordFilterFallback(PreviewGpuFilterFallbackReason::UnsupportedBlend);
    metrics->recordFilterFallback(PreviewGpuFilterFallbackReason::SelfBitmap);
    metrics->recordFilterFallback(PreviewGpuFilterFallbackReason::GpuFailure);
    metrics->recordFilterFallback(PreviewGpuFilterFallbackReason::InvalidBitmap);
    metrics->recordFilterDrawError();
    metrics->recordCanvasCopy();
    metrics->recordCanvasCopy(true);
    for (int i = 0; i < 16; ++i) {
        const PreviewGpuMetrics::Sample sample = metrics->beginPresent();
        metrics->finishPresent(i != 3, sample, sample.sampled ? 12 : 0, sample.sampled ? 34 : 0);
        const PreviewGpuReadbackReason reason = i % 3 == 0 ? PreviewGpuReadbackReason::Flush
            : i % 3 == 1 ? PreviewGpuReadbackReason::Filter : PreviewGpuReadbackReason::Self;
        const PreviewGpuMetrics::Sample readbackSample = metrics->beginReadback(reason);
        metrics->finishReadback(readbackSample, readbackSample.sampled ? 56 : 0,
                                readbackSample.sampled ? 20 : 0, readbackSample.sampled ? 30 : 0);
    }
    const QString report = metrics->takeReport();
    if (!expect(report.contains(QStringLiteral("frames=16 failed=1 samples=1 producer_us=12 producer_max_us=12 "
                                               "qt_wait_us=34 qt_wait_max_us=34 readbacks=16 readback_samples=1 "
                                               "readback_us=56 readback_max_us=56 readback_flush=6 readback_filter=5 "
                                               "readback_self=5 readback_gl_us=20 readback_convert_us=30 readback_present=0")) &&
    report.contains(QStringLiteral("filter_fallback_mode=1 filter_fallback_blend=1 filter_fallback_self=1 "
                                   "filter_fallback_gles=1 filter_fallback_invalid=1 filter_draw_errors=1")) &&
                report.contains(QStringLiteral(
                    "readback_cache_flush=1 readback_cache_filter=1 readback_cache_self=1 readback_cache_present=1 canvas_copies_gpu=2 canvas_copies_direct=1")),
                "GPU metrics aggregate sampled timings and failures") ||
        !expect(metrics->takeReport().contains(emptyCache), "GPU cache hits reset after a report"))
        return 1;
    const PreviewGpuMetrics::Sample stale = metrics->beginPresent();
    const PreviewGpuMetrics::Sample staleReadback = metrics->beginReadback(PreviewGpuReadbackReason::Filter);
    metrics->recordReadbackCacheHit(PreviewGpuReadbackReason::Filter);
    metricsEnabled.store(false);
    metrics->finishPresent(false, stale, 999, 999);
    metrics->finishReadback(staleReadback, 999, 999, 999);
    const QString disabledReport = metrics->takeReport();
    if (!expect(disabledReport.contains(QStringLiteral("frames=0 failed=0 samples=0")) &&
                disabledReport.contains(QStringLiteral("readback_flush=0 readback_filter=0 readback_self=0 "
                                                       "readback_gl_us=0 readback_convert_us=0 readback_present=0")) &&
                disabledReport.contains(QStringLiteral("filter_fallback_mode=0 filter_fallback_blend=0 filter_fallback_self=0 "
                                                       "filter_fallback_gles=0 filter_fallback_invalid=0 filter_draw_errors=0")) &&
                disabledReport.contains(emptyCache),
                "GPU metrics stop and discard pending samples when disabled"))
        return 1;
    metricsEnabled.store(true);
    const PreviewGpuMetrics::Sample fresh = metrics->beginPresent();
    metrics->finishPresent(false, stale, 999, 999);
    metrics->finishReadback(staleReadback, 999, 999, 999);
    metrics->finishPresent(true, fresh, 7, 8);
    if (!expect(metrics->takeReport().contains(QStringLiteral("frames=1 failed=0 samples=1 producer_us=7")),
                "GPU metrics reject samples from an earlier opt-in"))
        return 1;

    auto asyncMetrics = std::make_shared<PreviewGpuMetrics>([&]() { return metricsEnabled.load(); });
    const PreviewGpuMetrics::Sample initial = asyncMetrics->beginPresent();
    asyncMetrics->finishPresent(true, initial, 12, 34);
    metricCaller = QThread::currentThread();
    std::atomic<bool> workerSawDisabled{false};
    auto suppressedMetrics = std::make_shared<PreviewGpuMetrics>([&]() {
        if (QThread::currentThread() == metricCaller)
            return true;
        workerSawDisabled.store(true);
        return false;
    });
    const PreviewGpuMetrics::Sample suppressedInitial = suppressedMetrics->beginPresent();
    suppressedMetrics->finishPresent(true, suppressedInitial, 12, 34);
    const QtMessageHandler previousHandler = qInstallMessageHandler(captureMetric);
    QThread::msleep(3050);
    const PreviewGpuMetrics::Sample next = asyncMetrics->beginPresent();
    asyncMetrics->finishPresent(true, next, 0, 0);
    const bool firstReportFinished = QThreadPool::globalInstance()->waitForDone(3000);
    const bool reportedBeforeNextSample = !next.sampled && firstReportFinished && metricReports.load() == 1;
    for (int i = 0; i < 48; ++i) {
        const PreviewGpuMetrics::Sample nextSample = asyncMetrics->beginPresent();
        asyncMetrics->finishPresent(true, nextSample, 12, 34);
    }
    asyncMetrics.reset();
    const bool finished = QThreadPool::globalInstance()->waitForDone(3000);
    for (int i = 0; i < 16; ++i) {
        const PreviewGpuMetrics::Sample nextSample = suppressedMetrics->beginPresent();
        suppressedMetrics->finishPresent(true, nextSample, 12, 34);
    }
    const bool suppressionFinished = QThreadPool::globalInstance()->waitForDone(3000);
    qInstallMessageHandler(previousHandler);
    if (!expect(reportedBeforeNextSample && finished && suppressionFinished && metricReports.load() == 1 &&
                metricReportOnWorker.load() && workerSawDisabled.load(),
                "GPU metrics report asynchronously after about three seconds without waiting for a sampled frame"))
        return 1;
    metricsEnabled.store(false);

    megler_gfx_paint paint = {};
    paint.color = 0xffff0000u;
    paint.style = MEGLER_GFX_FILL;
    paint.flags = MEGLER_GFX_ANTI_ALIAS;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = -1;
    const int benchWidth = 320, benchHeight = 480, benchStride = benchWidth * 4, iterations = 32;
    QByteArray cpuPixels(benchStride * benchHeight, char(0));
    const megler_gfx_host *cpuHost = mg_gfx_standin();
    void *cpuCanvas = cpuHost->canvas_new(cpuHost->user, cpuPixels.data(), benchWidth, benchHeight, benchStride);
    if (!expect(cpuCanvas != nullptr, "CPU baseline canvas allocation"))
        return 1;
    QElapsedTimer cpuTimer;
    cpuTimer.start();
    for (int i = 0; i < iterations; ++i)
        cpuHost->draw_round_rect(cpuHost->user, cpuCanvas, 8, 8, 312, 472, 48, 48, &paint, nullptr);
    const qint64 cpuRenderMs = cpuTimer.elapsed();
    QElapsedTimer transferTimer;
    transferTimer.start();
    for (int i = 0; i < iterations; ++i)
        previewCopyFrame(cpuPixels.constData(), benchWidth, benchHeight, benchStride);
    const qint64 cpuTransferMs = transferTimer.elapsed();
    cpuHost->canvas_free(cpuHost->user, cpuCanvas);
    std::printf("CPU baseline (%d frames, %dx%d): render=%lld ms, frame-copy=%lld ms\n",
                iterations, benchWidth, benchHeight, static_cast<long long>(cpuRenderMs),
                static_cast<long long>(cpuTransferMs));
    std::fflush(stdout);

    QOffscreenSurface shareSurface;
    QOpenGLContext shareContext;
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(expectGpuOrdering ? 3 : 2, 0);
    shareSurface.setFormat(format);
    shareSurface.create();
    shareContext.setFormat(format);
    if (!shareSurface.isValid() || !shareContext.create() || !shareContext.isOpenGLES() ||
        !shareContext.makeCurrent(&shareSurface)) {
        std::fprintf(stderr, "SKIP: offscreen OpenGL setup failed (surface=%d context=%d gles=%d current=%d version=%d.%d)\n",
                     shareSurface.isValid(), shareContext.isValid(), shareContext.isOpenGLES(),
                     QOpenGLContext::currentContext() == &shareContext, shareContext.format().majorVersion(),
                     shareContext.format().minorVersion());
        return 77;
    }
    if (!expect(rejectedGpuUsesCpu(&shareContext), "rejected GPU frame uses CPU pixels"))
        return 1;
    if (!shareContext.makeCurrent(&shareSurface) || !nativeEglTexture(&shareContext, false) ||
        !shareContext.makeCurrent(&shareSurface) || !nativeEglTexture(&shareContext, true) ||
        !shareContext.makeCurrent(&shareSurface) || !nativeEglTexture(&shareContext, false, true))
        return 1;
    if (!shareContext.makeCurrent(&shareSurface))
        return 1;

    PresentedTexture presented;
    PreviewGpuCanvasHost gpuCanvas;
    if (!expect(gpuCanvas.setMetricsEnabled([&]() { return metricsEnabled.load(); }), "configure GPU diagnostics"))
        return 1;
    if (!gpuCanvas.prepare(&shareContext, present, release, &presented)) {
        std::fprintf(stderr, "SKIP: shared offscreen GPU Canvas context is unavailable\n");
        return 77;
    }
    if (!expect(!gpuCanvas.setMetricsEnabled([]() { return false; }), "GPU diagnostics cannot be reconfigured after prepare"))
        return 1;

    megler_gfx_host host = *mg_gfx_standin();
    gpuCanvas.install(&host);
    const int width = 64, height = 64, stride = width * 4;
    QByteArray pixels(stride * height, char(0));
    void *canvas = host.canvas_new(host.user, pixels.data(), width, height, stride);
    if (!expect(canvas != nullptr, "GPU Canvas allocation"))
        return 1;
    const auto failCanvas = [&]() {
        host.canvas_free(host.user, canvas);
        shareContext.doneCurrent();
        return 1;
    };

    QVariantList sceneCommands;
    int submittedWidth = 0;
    int submittedHeight = 0;
    gpuCanvas.setNativeSceneFrameCallback([&](const QVariantList &commands, int frameWidth, int frameHeight) {
        sceneCommands = commands;
        submittedWidth = frameWidth;
        submittedHeight = frameHeight;
        return true;
    });
    void *sceneCanvas = host.canvas_new_scene(host.user, 32, 32);
    if (!expect(sceneCanvas != nullptr, "native scene canvas allocation without pixel backing"))
        return failCanvas();
    host.begin_scene_frame(host.user, sceneCanvas, 32, 32);
    host.save(host.user, sceneCanvas);
    const float sceneMatrix[] = { 1, 0, 4, 0, 1, 5 };
    host.set_matrix(host.user, sceneCanvas, sceneMatrix);
    host.clip_rect(host.user, sceneCanvas, 0, 0, 24, 24, MEGLER_GFX_CLIP_INTERSECT);
    host.draw_rect(host.user, sceneCanvas, 1, 2, 12, 10, &paint, nullptr);
    QImage sceneBitmapImage(2, 2, QImage::Format_ARGB32_Premultiplied);
    sceneBitmapImage.fill(QColor(200, 40, 20, 255));
    megler_gfx_image sceneBitmap = {
        sceneBitmapImage.constBits(), 2, 2, sceneBitmapImage.bytesPerLine(), 7001, 1
    };
    megler_gfx_paint sceneBitmapPaint = {};
    sceneBitmapPaint.color = 0x80ffffffu;
    sceneBitmapPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    sceneBitmapPaint.filter_mode = -1;
    sceneBitmapPaint.flags = MEGLER_GFX_FILTER_BITMAP;
    const float sceneBitmapSrc[] = { 0, 0, 2, 2 };
    const float sceneBitmapDst[] = { 3, 4, 15, 16 };
    host.draw_bitmap(host.user, sceneCanvas, &sceneBitmap, sceneBitmapSrc, sceneBitmapDst, &sceneBitmapPaint);
    sceneBitmapImage.fill(QColor(20, 40, 200, 255));
    sceneBitmap.pixels = sceneBitmapImage.constBits();
    sceneBitmap.version = 2;
    host.bitmap_changed(host.user, sceneBitmap.id);
    host.draw_bitmap(host.user, sceneCanvas, &sceneBitmap, sceneBitmapSrc, sceneBitmapDst, &sceneBitmapPaint);
    if (!expect(host.try_draw_native_control &&
                !host.try_draw_native_control(host.user, canvas, MEGLER_GFX_CONTROL_BUSY,
                                              2, 3, 20, 12, 0, 0, MEGLER_GFX_CONTROL_ENABLED, 0) &&
                !host.try_draw_native_control(host.user, sceneCanvas, MEGLER_GFX_CONTROL_BUTTON,
                                              2, 3, 20, 12, 0x8044, 0x5566,
                                              MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_FALLBACK_COLOR, 0),
                "untyped scene retains the Android fallback")) {
        host.canvas_free(host.user, sceneCanvas);
        return failCanvas();
    }
    host.draw_native_control(host.user, sceneCanvas, MEGLER_GFX_CONTROL_BUTTON,
                             2, 3, 20, 12, 0, 0, MEGLER_GFX_CONTROL_ENABLED, 0xff00ff00u);
    const uint16_t sceneText[] = { 't', 'e', 's', 't' };
    paint.text_size = 12;
    paint.text_scale_x = 1;
    host.draw_text(host.user, sceneCanvas, sceneText, 4, 2, 16, &paint, nullptr, nullptr);
    const float scenePath[] = {
        MEGLER_GFX_PATH_MOVE, 1, 1,
        MEGLER_GFX_PATH_LINE, 8, 1,
        MEGLER_GFX_PATH_LINE, 4, 8,
        MEGLER_GFX_PATH_CLOSE
    };
    megler_gfx_paint scenePathPaint = {};
    scenePathPaint.color = 0xffffcc00u;
    scenePathPaint.style = MEGLER_GFX_FILL;
    scenePathPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    scenePathPaint.filter_mode = -1;
    host.draw_path(host.user, sceneCanvas, scenePath, sizeof(scenePath) / sizeof(scenePath[0]),
                   MEGLER_GFX_WINDING, &scenePathPaint, nullptr);
    host.restore(host.user, sceneCanvas);
    const int scenePresentCount = presented.presents;
    const bool sceneSubmitted = host.present_scene_frame(host.user, sceneCanvas, 32, 32);
    const QVariantMap sceneRect = sceneCommands.size() > 0 ? sceneCommands.at(0).toMap() : QVariantMap();
    const QVariantMap sceneBitmapCommand = sceneCommands.size() > 1 ? sceneCommands.at(1).toMap() : QVariantMap();
    const QVariantMap updatedSceneBitmapCommand = sceneCommands.size() > 2 ? sceneCommands.at(2).toMap() : QVariantMap();
    const QVariantMap sceneControl = sceneCommands.size() > 3 ? sceneCommands.at(3).toMap() : QVariantMap();
    const QVariantMap sceneTextCommand = sceneCommands.size() > 4 ? sceneCommands.at(4).toMap() : QVariantMap();
    const QVariantMap scenePathCommand = sceneCommands.size() > 5 ? sceneCommands.at(5).toMap() : QVariantMap();
    const QImage copiedSceneBitmap = sceneBitmapCommand.value(QStringLiteral("image")).value<QImage>();
    const QImage copiedUpdatedSceneBitmap = updatedSceneBitmapCommand.value(QStringLiteral("image")).value<QImage>();
    const QVariantList sceneTransform = sceneRect.value(QStringLiteral("matrix")).toList();
    const bool sceneOk = expect(sceneSubmitted && submittedWidth == 32 && submittedHeight == 32 &&
                                sceneCommands.size() == 6 && sceneRect.value(QStringLiteral("type")).toString() == QLatin1String("rect") &&
                                sceneRect.value(QStringLiteral("rect")).toList().at(0).toFloat() == 1 &&
                                sceneTransform.size() == 6 && sceneTransform.at(4).toFloat() == 4 &&
                                sceneTransform.at(5).toFloat() == 5 &&
                                sceneBitmapCommand.value(QStringLiteral("type")).toString() == QLatin1String("bitmap") &&
                                sceneBitmapCommand.value(QStringLiteral("bitmapId")).toUInt() == 7001 &&
                                sceneBitmapCommand.value(QStringLiteral("bitmapVersion")).toUInt() == 1 &&
                                sceneBitmapCommand.value(QStringLiteral("sourceRect")).toRectF() == QRectF(0, 0, 2, 2) &&
                                sceneBitmapCommand.value(QStringLiteral("smooth")).toBool() &&
                                qAbs(sceneBitmapCommand.value(QStringLiteral("opacity")).toReal() - 128.0 / 255.0) < 0.001 &&
                                copiedSceneBitmap.size() == QSize(2, 2) &&
                                copiedSceneBitmap.pixelColor(0, 0) == QColor(200, 40, 20, 255) &&
                                updatedSceneBitmapCommand.value(QStringLiteral("bitmapVersion")).toUInt() == 2 &&
                                copiedUpdatedSceneBitmap.pixelColor(0, 0) == QColor(20, 40, 200, 255) &&
                                sceneControl.value(QStringLiteral("type")).toString() == QLatin1String("control") &&
                                sceneControl.value(QStringLiteral("kind")).toInt() == MEGLER_GFX_CONTROL_BUTTON &&
                                sceneTextCommand.value(QStringLiteral("type")).toString() == QLatin1String("text") &&
                                sceneTextCommand.value(QStringLiteral("text")).toString() == QLatin1String("test") &&
                                scenePathCommand.value(QStringLiteral("type")).toString() == QLatin1String("path") &&
                                scenePathCommand.value(QStringLiteral("pathData")).toList().size() == 10 &&
                                scenePathCommand.value(QStringLiteral("fillRule")).toInt() == MEGLER_GFX_WINDING &&
                                presented.presents == scenePresentCount,
                                "native scene submits ordered shapes, bitmap textures, controls, text and paths");
    host.bitmap_gone(host.user, sceneBitmap.id);
    host.canvas_free(host.user, sceneCanvas);
    gpuCanvas.setNativeSceneFrameCallback(PreviewGpuCanvasHost::NativeSceneFrame());
    if (!sceneOk)
        return failCanvas();

    host.draw_round_rect(host.user, canvas, 4, 4, 60, 60, 14, 14, &paint, nullptr);
    if (!expect(host.present(host.user, canvas, 0, 0, width, height), "direct GPU texture presentation"))
        return failCanvas();
    if (!expect(presented.presents == 1 && presented.texture != 0 &&
                presented.width == width && presented.height == height,
                "present callback receives the rendered GPU texture"))
        return failCanvas();
    if (!expect(pixels.at(32 * stride + 32 * 4) == 0, "GPU presentation does not copy pixels to CPU memory"))
        return failCanvas();
    host.flush(host.user, canvas);
    if (!expect(isBgra(pixels, width, 32, 32, 0, 0, 255, 255), "rounded rectangle center is rendered"))
        return failCanvas();
    if (!expect(isBgra(pixels, width, 4, 4, 0, 0, 0, 0), "rounded rectangle corner remains transparent"))
        return failCanvas();

    if (!expect(shareContext.makeCurrent(&shareSurface), "consumer context is current"))
        return failCanvas();
    QOpenGLFunctions *gl = shareContext.functions();
    gl->initializeOpenGLFunctions();
    GLuint sentinelFramebuffer = 0, sentinelTexture = 0;
    gl->glGenFramebuffers(1, &sentinelFramebuffer);
    gl->glGenTextures(1, &sentinelTexture);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, sentinelFramebuffer);
    gl->glBindTexture(GL_TEXTURE_2D, sentinelTexture);
    const GLuint snapshot = previewGpuSnapshot(gl, presented.texture, width, height);
    GLint boundFramebuffer = 0, boundTexture = 0;
    gl->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &boundFramebuffer);
    gl->glGetIntegerv(GL_TEXTURE_BINDING_2D, &boundTexture);
    if (!expect(snapshot && snapshot != presented.texture, "consumer owns a separate snapshot") ||
        !expect(static_cast<GLuint>(boundFramebuffer) == sentinelFramebuffer &&
                static_cast<GLuint>(boundTexture) == sentinelTexture, "snapshot restores GL bindings") ||
        !expect(!previewGpuSnapshot(gl, 0, width, height), "snapshot rejects an invalid source"))
        return failCanvas();
    gl->glBindFramebuffer(GL_FRAMEBUFFER, 0);
    gl->glBindTexture(GL_TEXTURE_2D, 0);
    gl->glDeleteFramebuffers(1, &sentinelFramebuffer);
    gl->glDeleteTextures(1, &sentinelTexture);

    host.draw_color(host.user, canvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
    if (!expect(host.present(host.user, canvas, 0, 0, width, height), "present modified source") ||
        !expect(shareContext.makeCurrent(&shareSurface), "restore consumer context"))
        return failCanvas();
    const GLuint nextSnapshot = previewGpuSnapshot(gl, presented.texture, width, height);
    const bool snapshotsOk = expect(nextSnapshot && texturePixel(gl, snapshot, 255, 0, 0, 255),
                                    "previous snapshot remains unchanged after producer draws") &&
                             expect(texturePixel(gl, nextSnapshot, 0, 255, 0, 255),
                                    "new snapshot contains the new frame") &&
                             expect(previewGpuSnapshot(gl, presented.texture, width, height, snapshot) == snapshot &&
                                    texturePixel(gl, snapshot, 0, 255, 0, 255),
                                    "consumer reuses its snapshot for the new frame") &&
                             expect(!previewGpuSnapshot(gl, presented.texture, width, height, presented.texture),
                                    "producer texture cannot be reused as a snapshot") &&
                             expect(!previewGpuSnapshot(gl, presented.texture, width + 1, height, snapshot) &&
                                    gl->glIsTexture(snapshot),
                                    "failed reuse preserves the consumer-owned texture");
    gl->glDeleteTextures(1, &snapshot);
    if (!snapshotsOk) {
        if (nextSnapshot)
            gl->glDeleteTextures(1, &nextSnapshot);
        return failCanvas();
    }
    host.draw_color(host.user, canvas, 0, MEGLER_GFX_BLEND_SRC);
    host.draw_round_rect(host.user, canvas, 4, 4, 60, 60, 14, 14, &paint, nullptr);

    host.save(host.user, canvas);
    const float rounded[] = {
        MEGLER_GFX_PATH_MOVE, 12, 0,
        MEGLER_GFX_PATH_LINE, 52, 0,
        MEGLER_GFX_PATH_QUAD, 64, 0, 64, 12,
        MEGLER_GFX_PATH_LINE, 64, 52,
        MEGLER_GFX_PATH_QUAD, 64, 64, 52, 64,
        MEGLER_GFX_PATH_LINE, 12, 64,
        MEGLER_GFX_PATH_QUAD, 0, 64, 0, 52,
        MEGLER_GFX_PATH_LINE, 0, 12,
        MEGLER_GFX_PATH_QUAD, 0, 0, 12, 0,
        MEGLER_GFX_PATH_CLOSE
    };
    host.clip_path(host.user, canvas, rounded, sizeof(rounded) / sizeof(rounded[0]), MEGLER_GFX_WINDING,
                   MEGLER_GFX_CLIP_INTERSECT);
    host.draw_color(host.user, canvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
    host.restore(host.user, canvas);
    host.flush(host.user, canvas);
    if (!expect(isBgra(pixels, width, 32, 32, 0, 255, 0, 255), "path-clipped center is rendered"))
        return failCanvas();
    if (!expect(isBgra(pixels, width, 0, 0, 0, 0, 0, 0), "rounded path clip excludes its corner"))
        return failCanvas();

    QByteArray filterReferencePixels(stride * height, char(0));
    void *filterReference = cpuHost->canvas_new(cpuHost->user, filterReferencePixels.data(), width, height, stride);
    if (!expect(filterReference != nullptr, "filter readback reference canvas allocation"))
        return failCanvas();
    megler_gfx_paint filterPaint = paint;
    filterPaint.flags = 0;
    filterPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    filterPaint.filter_mode = MEGLER_GFX_BLEND_SRC;
    filterPaint.filter_color = 0xff00ff00u;
    host.draw_color(host.user, canvas, 0xffff0000u, MEGLER_GFX_BLEND_SRC);
    cpuHost->draw_color(cpuHost->user, filterReference, 0xffff0000u, MEGLER_GFX_BLEND_SRC);
    host.draw_round_rect(host.user, canvas, 8, 8, 56, 56, 12, 12, &filterPaint, nullptr);
    cpuHost->draw_round_rect(cpuHost->user, filterReference, 8, 8, 56, 56, 12, 12, &filterPaint, nullptr);
    filterPaint.filter_color = 0xff0000ffu;
    host.draw_oval(host.user, canvas, 20, 20, 44, 44, &filterPaint, nullptr);
    cpuHost->draw_oval(cpuHost->user, filterReference, 20, 20, 44, 44, &filterPaint, nullptr);
    megler_gfx_paint gpuPaint = paint;
    gpuPaint.flags = 0;
    gpuPaint.color = 0xff00ffffu;
    gpuPaint.blend = MEGLER_GFX_BLEND_SRC;
    gpuPaint.filter_mode = -1;
    host.draw_rect(host.user, canvas, 2, 2, 8, 8, &gpuPaint, nullptr);
    cpuHost->draw_rect(cpuHost->user, filterReference, 2, 2, 8, 8, &gpuPaint, nullptr);
    filterPaint.filter_color = 0xffffff00u;
    host.draw_rect(host.user, canvas, 30, 30, 40, 40, &filterPaint, nullptr);
    cpuHost->draw_rect(cpuHost->user, filterReference, 30, 30, 40, 40, &filterPaint, nullptr);
    host.flush(host.user, canvas);
    const bool filterPixelsMatch =
        isBgra(pixels, width, 1, 1, 0, 0, 255, 255) &&
        isBgra(pixels, width, 12, 32, 0, 255, 0, 255) &&
        isBgra(pixels, width, 24, 32, 255, 0, 0, 255) &&
        isBgra(pixels, width, 4, 4, 255, 255, 0, 255) &&
        isBgra(pixels, width, 35, 35, 0, 255, 255, 255) &&
        isBgra(filterReferencePixels, width, 1, 1, 0, 0, 255, 255) &&
        isBgra(filterReferencePixels, width, 12, 32, 0, 255, 0, 255) &&
        isBgra(filterReferencePixels, width, 24, 32, 255, 0, 0, 255) &&
        isBgra(filterReferencePixels, width, 4, 4, 255, 255, 0, 255) &&
        isBgra(filterReferencePixels, width, 35, 35, 0, 255, 255, 255);
    cpuHost->canvas_free(cpuHost->user, filterReference);
    if (!expect(filterPixelsMatch, "cached filter readback preserves GPU and CPU drawing results"))
        return failCanvas();

    const int filterWidth = 64, filterHeight = 64, filterStride = filterWidth * 4;
    QByteArray filteredGpuPixels(filterStride * filterHeight, char(0x5a));
    QByteArray filteredCpuPixels(filterStride * filterHeight, char(0x5a));
    void *filteredGpuCanvas = host.canvas_new(host.user, filteredGpuPixels.data(), filterWidth, filterHeight, filterStride);
    void *filteredCpuCanvas = cpuHost->canvas_new(cpuHost->user, filteredCpuPixels.data(),
                                                  filterWidth, filterHeight, filterStride);
    if (!expect(filteredGpuCanvas && filteredCpuCanvas, "filtered GPU and CPU canvases allocate")) {
        if (filteredGpuCanvas)
            host.canvas_free(host.user, filteredGpuCanvas);
        if (filteredCpuCanvas)
            cpuHost->canvas_free(cpuHost->user, filteredCpuCanvas);
        return failCanvas();
    }

    metricsEnabled.store(true);
    metricCaller = QThread::currentThread();
    const int filterReportsBefore = metricReports.load();
    const QtMessageHandler priorFilterHandler = qInstallMessageHandler(captureMetric);
    const bool metricFrameStarted = host.present(host.user, filteredGpuCanvas, 0, 0, filterWidth, filterHeight);
    int explicitFlushes = 0;
    const auto flushForComparison = [&]() {
        host.flush(host.user, filteredGpuCanvas);
        ++explicitFlushes;
    };
    if (metricFrameStarted)
        QThread::msleep(3050);

    const uint32_t bitmapPixels[] = {0xffff0000u, 0x80008000u, 0x00000000u, 0xff0000ffu};
    megler_gfx_image bitmap = {};
    bitmap.pixels = bitmapPixels;
    bitmap.width = bitmap.height = 2;
    bitmap.stride = 2 * 4;
    bitmap.id = 1;
    const float bitmapSource[] = {0, 0, 2, 2};
    const float bitmapDestination[] = {4, 4, 36, 36};
    megler_gfx_paint tintPaint = paint;
    tintPaint.color = 0x80ffffffu;
    tintPaint.flags = 0;
    tintPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    tintPaint.filter_color = 0x80e04020u;
    megler_gfx_paint shapeTint = tintPaint;
    shapeTint.color = 0x9070c040u;
    const uint32_t background = 0xff102030u;
    const float translated[] = {1, 0, 5, 0, 1, 7};
    const float identityForFilter[] = {1, 0, 0, 0, 1, 0};
    const float layerBounds[] = {2, 2, 60, 60};
    bool filteredPixelsMatch = true;
    bool filteredDrawStayedGpu = true;
    for (int filterMode = MEGLER_GFX_BLEND_CLEAR; filterMode <= MEGLER_GFX_BLEND_MULTIPLY; ++filterMode) {
        tintPaint.filter_mode = filterMode;
        shapeTint.filter_mode = filterMode;
        host.draw_color(host.user, filteredGpuCanvas, background, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, background, MEGLER_GFX_BLEND_SRC);
        host.save_layer(host.user, filteredGpuCanvas, layerBounds, 203, MEGLER_GFX_BLEND_SRC_OVER);
        cpuHost->save_layer(cpuHost->user, filteredCpuCanvas, layerBounds, 203, MEGLER_GFX_BLEND_SRC_OVER);
        host.set_matrix(host.user, filteredGpuCanvas, translated);
        cpuHost->set_matrix(cpuHost->user, filteredCpuCanvas, translated);
        host.clip_rect(host.user, filteredGpuCanvas, 4, 4, 40, 42, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 4, 4, 40, 42, MEGLER_GFX_CLIP_INTERSECT);
        host.draw_bitmap(host.user, filteredGpuCanvas, &bitmap, bitmapSource, bitmapDestination, &tintPaint);
        cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &bitmap, bitmapSource, bitmapDestination, &tintPaint);
        host.set_matrix(host.user, filteredGpuCanvas, identityForFilter);
        cpuHost->set_matrix(cpuHost->user, filteredCpuCanvas, identityForFilter);
        host.draw_rect(host.user, filteredGpuCanvas, 28, 30, 52, 52, &shapeTint, nullptr);
        cpuHost->draw_rect(cpuHost->user, filteredCpuCanvas, 28, 30, 52, 52, &shapeTint, nullptr);
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        if (filterMode == MEGLER_GFX_BLEND_CLEAR)
            filteredDrawStayedGpu = filteredGpuPixels.count(char(0x5a)) == filteredGpuPixels.size();
        flushForComparison();
        const bool modeMatches = pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2);
        if (!modeMatches) {
            std::fprintf(stderr, "Filter mode %d max pixel difference %d\n", filterMode,
                         pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
            for (int i = 0, shown = 0; i < filteredGpuPixels.size() && shown < 5; i += 4) {
                if (qAbs(static_cast<int>(static_cast<uchar>(filteredGpuPixels.at(i))) -
                         static_cast<int>(static_cast<uchar>(filteredCpuPixels.at(i)))) > 2) {
                    std::fprintf(stderr, "  pixel %d: GPU BGRA=%u,%u,%u,%u CPU BGRA=%u,%u,%u,%u\n", i / 4,
                                 static_cast<uchar>(filteredGpuPixels.at(i)),
                                 static_cast<uchar>(filteredGpuPixels.at(i + 1)),
                                 static_cast<uchar>(filteredGpuPixels.at(i + 2)),
                                 static_cast<uchar>(filteredGpuPixels.at(i + 3)),
                                 static_cast<uchar>(filteredCpuPixels.at(i)),
                                 static_cast<uchar>(filteredCpuPixels.at(i + 1)),
                                 static_cast<uchar>(filteredCpuPixels.at(i + 2)),
                                 static_cast<uchar>(filteredCpuPixels.at(i + 3)));
                    ++shown;
                }
            }
        }
        filteredPixelsMatch = modeMatches && filteredPixelsMatch;
    }

    const int gpuPaintBlends[] = {
        MEGLER_GFX_BLEND_DST, MEGLER_GFX_BLEND_DST_OVER, MEGLER_GFX_BLEND_DST_OUT,
        MEGLER_GFX_BLEND_SRC_ATOP, MEGLER_GFX_BLEND_XOR, MEGLER_GFX_BLEND_PLUS,
        MEGLER_GFX_BLEND_SCREEN
    };
    const uint32_t translucentBackground = 0x80406080u;
    for (const int blendMode : gpuPaintBlends) {
        tintPaint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
        tintPaint.blend = blendMode;
        shapeTint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
        shapeTint.blend = blendMode;
        host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        host.save_layer(host.user, filteredGpuCanvas, layerBounds, 203, MEGLER_GFX_BLEND_SRC_OVER);
        cpuHost->save_layer(cpuHost->user, filteredCpuCanvas, layerBounds, 203, MEGLER_GFX_BLEND_SRC_OVER);
        host.set_matrix(host.user, filteredGpuCanvas, translated);
        cpuHost->set_matrix(cpuHost->user, filteredCpuCanvas, translated);
        host.clip_rect(host.user, filteredGpuCanvas, 4, 4, 40, 42, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 4, 4, 40, 42, MEGLER_GFX_CLIP_INTERSECT);
        host.draw_bitmap(host.user, filteredGpuCanvas, &bitmap, bitmapSource, bitmapDestination, &tintPaint);
        cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &bitmap, bitmapSource, bitmapDestination, &tintPaint);
        host.set_matrix(host.user, filteredGpuCanvas, identityForFilter);
        cpuHost->set_matrix(cpuHost->user, filteredCpuCanvas, identityForFilter);
        host.draw_rect(host.user, filteredGpuCanvas, 28, 30, 52, 52, &shapeTint, nullptr);
        cpuHost->draw_rect(cpuHost->user, filteredCpuCanvas, 28, 30, 52, 52, &shapeTint, nullptr);
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        flushForComparison();
        const bool modeMatches = pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2);
        if (!modeMatches)
            std::fprintf(stderr, "Paint blend mode %d max pixel difference %d\n", blendMode,
                         pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
        filteredPixelsMatch = modeMatches && filteredPixelsMatch;
    }

    // Keep the source CPU mirror stale through the supported GPU copies.
    megler_gfx_image sourceImage = {};
    sourceImage.width = 16;
    sourceImage.height = 12;
    sourceImage.stride = 16 * 4;
    QByteArray copyGpuPixels(sourceImage.stride * sourceImage.height, char(0));
    QByteArray copyCpuPixels = QByteArray(sourceImage.stride * sourceImage.height, char(0));
    void *copyGpu = host.canvas_new(host.user, copyGpuPixels.data(), sourceImage.width, sourceImage.height, sourceImage.stride);
    void *copyCpu = cpuHost->canvas_new(cpuHost->user, copyCpuPixels.data(), sourceImage.width, sourceImage.height, sourceImage.stride);
    bool canvasCopiesMatch = copyGpu && copyCpu && host.draw_canvas;
    bool scaledCopyMatches = false;
    bool expandedCopiesMatch = true;
    int expectedGpuCopies = 0;
    if (canvasCopiesMatch) {
        host.draw_color(host.user, copyGpu, 0x9848b060u, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, copyCpu, 0x9848b060u, MEGLER_GFX_BLEND_SRC);
        host.draw_rect(host.user, copyGpu, 1, 2, 4, 6, &paint, nullptr);
        cpuHost->draw_rect(cpuHost->user, copyCpu, 1, 2, 4, 6, &paint, nullptr);
        host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        const float region[] = {1, 2, 12, 10};
        const float first[] = {3, 5, 14, 13};
        const float arbitraryScale[] = {3, 5, 25, 20};
        const float scaled[] = {24, 4, 46, 20};
        const float second[] = {25, 24, 36, 32};
        const float copiedRegion[] = {8, 12, 19, 20};
        megler_gfx_paint copyPaint = tintPaint;
        copyPaint.color = 0xffffffffu;
        copyPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
        copyPaint.filter_mode = -1;
        copyPaint.flags = 0;
        const bool hasGpuScaling = shareContext.isOpenGLES();
        host.save(host.user, filteredGpuCanvas);
        cpuHost->save(cpuHost->user, filteredCpuCanvas);
        host.set_matrix(host.user, filteredGpuCanvas, translated);
        cpuHost->set_matrix(cpuHost->user, filteredCpuCanvas, translated);
        host.clip_rect(host.user, filteredGpuCanvas, 3, 5, 14, 12, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 3, 5, 14, 12, MEGLER_GFX_CLIP_INTERSECT);
        const bool copiedCanvas = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu, region, first, &copyPaint);
        expectedGpuCopies += copiedCanvas;
        const bool copiedArbitrary = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu, region, arbitraryScale, &copyPaint);
        sourceImage.pixels = copyCpuPixels.constData();
        cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage, region, first, &copyPaint);
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        host.set_matrix(host.user, filteredGpuCanvas, identityForFilter);
        cpuHost->set_matrix(cpuHost->user, filteredCpuCanvas, identityForFilter);
        sourceImage.width = filterWidth;
        sourceImage.height = filterHeight;
        sourceImage.stride = filterStride;
        sourceImage.pixels = filteredGpuPixels.data();
        copyPaint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
        host.draw_bitmap(host.user, filteredGpuCanvas, &sourceImage, copiedRegion, second, &copyPaint);
        ++expectedGpuCopies;
        sourceImage.pixels = filteredCpuPixels.data();
        cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage, copiedRegion, second, &copyPaint);
        flushForComparison();
        canvasCopiesMatch = !copiedArbitrary && copiedCanvas &&
                            copyGpuPixels.count(char(0)) == copyGpuPixels.size() &&
                            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2);
        if (!canvasCopiesMatch) {
            std::fprintf(stderr, "Canvas copy: arbitrary scale accepted=%d expected=%d copy accepted=%d source mirror unchanged=%d max pixel difference=%d\n",
                         int(copiedArbitrary), 0, int(copiedCanvas),
                         int(copyGpuPixels.count(char(0)) == copyGpuPixels.size()),
                         pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
            for (int i = 0, shown = 0; i < filteredGpuPixels.size() && shown < 8; i += 4) {
                if (!pixelsMatch(filteredGpuPixels.mid(i, 4), filteredCpuPixels.mid(i, 4), 2)) {
                    std::fprintf(stderr, "  (%d,%d) GPU=%s CPU=%s\n", i / 4 % filterWidth, i / 4 / filterWidth,
                                 filteredGpuPixels.mid(i, 4).toHex().constData(), filteredCpuPixels.mid(i, 4).toHex().constData());
                    ++shown;
                }
            }
        }

        host.draw_color(host.user, copyGpu, 0xff48b060u, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, copyCpu, 0xff48b060u, MEGLER_GFX_BLEND_SRC);
        host.draw_rect(host.user, copyGpu, 1, 2, 4, 6, &paint, nullptr);
        cpuHost->draw_rect(cpuHost->user, copyCpu, 1, 2, 4, 6, &paint, nullptr);
        megler_gfx_paint clearPaint = paint;
        clearPaint.flags = 0;
        clearPaint.blend = MEGLER_GFX_BLEND_CLEAR;
        host.draw_rect(host.user, copyGpu, 7, 5, 10, 9, &clearPaint, nullptr);
        cpuHost->draw_rect(cpuHost->user, copyCpu, 7, 5, 10, 9, &clearPaint, nullptr);
        host.draw_color(host.user, filteredGpuCanvas, 0xff183050u, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, 0xff183050u, MEGLER_GFX_BLEND_SRC);
        host.save(host.user, filteredGpuCanvas);
        cpuHost->save(cpuHost->user, filteredCpuCanvas);
        host.set_matrix(host.user, filteredGpuCanvas, translated);
        cpuHost->set_matrix(cpuHost->user, filteredCpuCanvas, translated);
        // Cut the first row and column of the 2x copy to test its sampling phase.
        host.clip_rect(host.user, filteredGpuCanvas, 25, 5, 46, 20, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 25, 5, 46, 20, MEGLER_GFX_CLIP_INTERSECT);
        copyPaint.filter_mode = -1;
        copyPaint.flags = MEGLER_GFX_FILTER_BITMAP;
        host.draw_color(host.user, filteredGpuCanvas, 0xff183050u, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, 0xff183050u, MEGLER_GFX_BLEND_SRC);
        sourceImage.width = 16;
        sourceImage.height = 12;
        sourceImage.stride = 16 * 4;
        sourceImage.pixels = copyCpuPixels.constData();
        const bool smoothedCopy = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                   region, scaled, &copyPaint);
        expectedGpuCopies += smoothedCopy;
        if (smoothedCopy)
            cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage, region,
                                 scaled, &copyPaint);
        flushForComparison();
        const bool smoothedCopyMatches = smoothedCopy == hasGpuScaling &&
            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2) &&
            copyGpuPixels.count(char(0)) == copyGpuPixels.size();
        if (!smoothedCopyMatches)
            std::fprintf(stderr, "Canvas bilinear copy: accepted=%d expected=%d max difference=%d\n",
                         int(smoothedCopy), int(hasGpuScaling),
                         pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
        expandedCopiesMatch = smoothedCopyMatches && expandedCopiesMatch;
        copyPaint.flags = 0;
        host.draw_color(host.user, filteredGpuCanvas, 0xff183050u, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, 0xff183050u, MEGLER_GFX_BLEND_SRC);
        copyPaint.color = 0xffffffffu;
        copyPaint.filter_mode = -1;
        const bool copiedScaled = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu, region, scaled, &copyPaint);
        expectedGpuCopies += copiedScaled;
        sourceImage.width = 16;
        sourceImage.height = 12;
        sourceImage.stride = 16 * 4;
        sourceImage.pixels = copyCpuPixels.constData();
        if (hasGpuScaling)
            cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage, region, scaled, &copyPaint);
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        host.set_matrix(host.user, filteredGpuCanvas, identityForFilter);
        cpuHost->set_matrix(cpuHost->user, filteredCpuCanvas, identityForFilter);
        flushForComparison();
        scaledCopyMatches = copiedScaled == hasGpuScaling &&
                            copyGpuPixels.count(char(0)) == copyGpuPixels.size() &&
                            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 0);
        std::fprintf(stderr, "2x copy: %s (GPU scaling=%d accepted=%d max pixel difference=%d)\n",
                     scaledCopyMatches ? "PASS" : "FAIL", int(hasGpuScaling), int(copiedScaled),
                     pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));

        struct CopyCase { int xScale, yScale, alpha, filter, blend, layerAlpha; };
        QVector<CopyCase> cases = {
            {1, 1, 128, -1, MEGLER_GFX_BLEND_SRC_OVER, 255},
            {3, 2, 128, -1, MEGLER_GFX_BLEND_SRC_OVER, 255},
            {1, 3, 255, MEGLER_GFX_BLEND_SRC_IN, MEGLER_GFX_BLEND_SRC_OVER, 255},
            {2, 2, 128, MEGLER_GFX_BLEND_SRC_IN, MEGLER_GFX_BLEND_DST_OUT, 255},
            {2, 3, 255, -1, MEGLER_GFX_BLEND_SCREEN, 255}
        };
        for (int mode = MEGLER_GFX_BLEND_CLEAR; mode <= MEGLER_GFX_BLEND_MULTIPLY; ++mode) {
            cases.append(CopyCase{1, 1, 128, mode, MEGLER_GFX_BLEND_SRC_OVER, 203});
            cases.append(CopyCase{2, 2, 128, mode, MEGLER_GFX_BLEND_SRC_OVER, 203});
        }
        for (const CopyCase &test : cases) {
            const float destination[] = {5, 6, float(5 + 11 * test.xScale), float(6 + 8 * test.yScale)};
            host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
            host.save_layer(host.user, filteredGpuCanvas, nullptr, test.layerAlpha, MEGLER_GFX_BLEND_SRC_OVER);
            cpuHost->save_layer(cpuHost->user, filteredCpuCanvas, nullptr, test.layerAlpha, MEGLER_GFX_BLEND_SRC_OVER);
            host.clip_rect(host.user, filteredGpuCanvas, 6, 7, 37, 29, MEGLER_GFX_CLIP_INTERSECT);
            cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 6, 7, 37, 29, MEGLER_GFX_CLIP_INTERSECT);
            copyPaint.color = (uint32_t(test.alpha) << 24) | 0x00ffffffu;
            copyPaint.filter_mode = test.filter;
            copyPaint.blend = test.blend;
            const bool copied = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu, region, destination, &copyPaint);
            const bool expectedCopy = (test.xScale == 1 && test.yScale == 1) || hasGpuScaling;
            if (copied) {
                ++expectedGpuCopies;
                cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage, region, destination, &copyPaint);
            }
            host.restore(host.user, filteredGpuCanvas);
            cpuHost->restore(cpuHost->user, filteredCpuCanvas);
            flushForComparison();
            const bool matches = copied == expectedCopy &&
                pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2) &&
                copyGpuPixels.count(char(0)) == copyGpuPixels.size();
            if (!matches)
                std::fprintf(stderr, "Canvas copy %dx%d alpha=%d filter=%d blend=%d: accepted=%d expected=%d max difference=%d\n",
                             test.xScale, test.yScale, test.alpha, test.filter, test.blend, int(copied),
                             int(expectedCopy), pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
            expandedCopiesMatch = matches && expandedCopiesMatch;
        }

        megler_gfx_paint pixelPaint = paint;
        pixelPaint.flags = 0;
        pixelPaint.filter_mode = -1;
        pixelPaint.blend = MEGLER_GFX_BLEND_SRC;
        for (int y = 0; y < 9; ++y) {
            for (int x = 0; x < 15; ++x) {
                const uint32_t alpha = (x + y) % 5 == 0 ? 0u : ((x + y) % 3 == 0 ? 0x90u : 0xffu);
                pixelPaint.color = (alpha << 24) | (uint32_t(x * 13) << 16) |
                                   (uint32_t(y * 21) << 8) | uint32_t((x * 17 + y * 11) & 255);
                host.draw_rect(host.user, copyGpu, x + 1, y + 2, x + 2, y + 3, &pixelPaint, nullptr);
                cpuHost->draw_rect(cpuHost->user, copyCpu, x + 1, y + 2, x + 2, y + 3, &pixelPaint, nullptr);
            }
        }
        const float reducedRegion[] = {1, 2, 16, 11};
        const float evenRegion[] = {0, 0, 12, 8};
        const float evenDestination[] = {5, 6, 11, 10};
        copyPaint.color = 0x80ffffffu;
        copyPaint.filter_mode = -1;
        copyPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
        host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        const bool copiedEvenReduction = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                          evenRegion, evenDestination, &copyPaint);
        flushForComparison();
        const bool evenReductionMatches = !copiedEvenReduction &&
            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 0);
        if (!evenReductionMatches)
            std::fprintf(stderr, "Canvas even reduction: accepted=%d expected=%d max difference=%d\n",
                         int(copiedEvenReduction), 0,
                         pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
        expandedCopiesMatch = evenReductionMatches && expandedCopiesMatch;

        const float smoothSource[] = {2, 3, 7, 7};
        const float smoothDestinations[][4] = {{5, 6, 25, 22}, {25, 6, 28, 8}, {-3, -2, 9, 8}};
        const QImage sourceBitmap(reinterpret_cast<const uchar *>(copyCpuPixels.constData()), 16, 12, 16 * 4,
                                  QImage::Format_ARGB32_Premultiplied);
        const QImage croppedBitmap = sourceBitmap.copy(2, 3, 5, 4);
        bool sawInterpolation = false;
        for (const auto &destination : smoothDestinations) {
            host.draw_color(host.user, filteredGpuCanvas, 0xff183050u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, 0xff183050u, MEGLER_GFX_BLEND_SRC);
            host.save(host.user, filteredGpuCanvas);
            cpuHost->save(cpuHost->user, filteredCpuCanvas);
            host.clip_rect(host.user, filteredGpuCanvas, 0, 0, 45, 38, MEGLER_GFX_CLIP_INTERSECT);
            cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 0, 0, 45, 38, MEGLER_GFX_CLIP_INTERSECT);
            host.clip_rect(host.user, filteredGpuCanvas, 10, 8, 13, 11, MEGLER_GFX_CLIP_DIFFERENCE);
            cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 10, 8, 13, 11, MEGLER_GFX_CLIP_DIFFERENCE);
            copyPaint.flags = MEGLER_GFX_FILTER_BITMAP;
            copyPaint.color = 0xffffffffu;
            copyPaint.filter_mode = -1;
            copyPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
            const QByteArray staleTarget(filteredGpuPixels.constData(), filteredGpuPixels.size());
            const bool copied = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                 smoothSource, destination, &copyPaint);
            const bool noReadback = filteredGpuPixels == staleTarget &&
                copyGpuPixels.count(char(0)) == copyGpuPixels.size();
            if (copied) {
                ++expectedGpuCopies;
                cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage,
                                     smoothSource, destination, &copyPaint);
            }
            host.restore(host.user, filteredGpuCanvas);
            cpuHost->restore(cpuHost->user, filteredCpuCanvas);
            flushForComparison();
            QImage qtReference(filterWidth, filterHeight, QImage::Format_ARGB32_Premultiplied);
            qtReference.fill(0xff183050u);
            QImage qtNearest = qtReference.copy();
            const QRectF target(destination[0], destination[1], destination[2] - destination[0],
                                destination[3] - destination[1]);
            const QRegion clip = QRegion(0, 0, 45, 38).subtracted(QRegion(10, 8, 3, 3));
            const auto renderReference = [&](QImage &image, bool smooth) {
                QPainter painter(&image);
                painter.setClipRegion(clip);
                painter.setRenderHint(QPainter::SmoothPixmapTransform, smooth);
                if (copied)
                    painter.drawImage(target, croppedBitmap, QRectF(0, 0, 5, 4));
            };
            renderReference(qtReference, true);
            renderReference(qtNearest, false);
            const QByteArray qtPixels(reinterpret_cast<const char *>(qtReference.constBits()), filterStride * filterHeight);
            const QByteArray nearestPixels(reinterpret_cast<const char *>(qtNearest.constBits()), filterStride * filterHeight);
            if (copied && !pixelsMatch(qtPixels, nearestPixels, 2))
                sawInterpolation = true;
            const bool matches = copied == hasGpuScaling && noReadback &&
                pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2) &&
                pixelsMatch(filteredGpuPixels, qtPixels, 3);
            if (!matches)
                std::fprintf(stderr, "Canvas bilinear %gx%g: accepted=%d expected=%d CPU diff=%d Qt diff=%d\n",
                             target.width(), target.height(), int(copied), int(hasGpuScaling),
                             pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels),
                             pixelsMaxDifference(filteredGpuPixels, qtPixels));
            expandedCopiesMatch = matches && expandedCopiesMatch;
        }
        expandedCopiesMatch = (sawInterpolation || !hasGpuScaling) && expandedCopiesMatch;
        host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        host.save(host.user, filteredGpuCanvas);
        cpuHost->save(cpuHost->user, filteredCpuCanvas);
        host.clip_rect(host.user, filteredGpuCanvas, 9, 8, 13, 11, MEGLER_GFX_CLIP_DIFFERENCE);
        cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 9, 8, 13, 11, MEGLER_GFX_CLIP_DIFFERENCE);
        copyPaint.color = 0x80ffffffu;
        copyPaint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
        copyPaint.filter_color = 0x80e04020u;
        copyPaint.blend = MEGLER_GFX_BLEND_DST_OUT;
        const QByteArray staleTarget(filteredGpuPixels.constData(), filteredGpuPixels.size());
        const bool filteredSmoothCopy = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                          smoothSource, smoothDestinations[0], &copyPaint);
        const bool noReadback = filteredGpuPixels == staleTarget &&
            copyGpuPixels.count(char(0)) == copyGpuPixels.size();
        if (filteredSmoothCopy) {
            ++expectedGpuCopies;
            cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage,
                                 smoothSource, smoothDestinations[0], &copyPaint);
        }
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        flushForComparison();
        const bool filteredSmoothMatches = filteredSmoothCopy == hasGpuScaling && noReadback &&
            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2);
        if (!filteredSmoothMatches)
            std::fprintf(stderr, "Canvas bilinear filtered blend: accepted=%d expected=%d max difference=%d\n",
                         int(filteredSmoothCopy), int(hasGpuScaling),
                         pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
        expandedCopiesMatch = filteredSmoothMatches && expandedCopiesMatch;
        copyPaint.flags = 0;
        copyPaint.color = 0x80ffffffu;

        const float holeDestinations[][4] = {{5, 6, 20, 15}, {5, 6, 35, 24}};
        for (const auto &destination : holeDestinations) {
            for (const int blend : {MEGLER_GFX_BLEND_SRC, MEGLER_GFX_BLEND_SRC_OVER, MEGLER_GFX_BLEND_DST_IN}) {
                host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
                cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
                host.save(host.user, filteredGpuCanvas);
                cpuHost->save(cpuHost->user, filteredCpuCanvas);
                host.clip_rect(host.user, filteredGpuCanvas, 6, 7, 32, 23, MEGLER_GFX_CLIP_INTERSECT);
                cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 6, 7, 32, 23, MEGLER_GFX_CLIP_INTERSECT);
                host.clip_rect(host.user, filteredGpuCanvas, 9, 8, 14, 12, MEGLER_GFX_CLIP_DIFFERENCE);
                cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 9, 8, 14, 12, MEGLER_GFX_CLIP_DIFFERENCE);
                host.clip_rect(host.user, filteredGpuCanvas, 17, 10, 22, 16, MEGLER_GFX_CLIP_DIFFERENCE);
                cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 17, 10, 22, 16, MEGLER_GFX_CLIP_DIFFERENCE);
                copyPaint.blend = blend;
                copyPaint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
                copyPaint.filter_color = 0x80e04020u;
                const bool copied = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                     reducedRegion, destination, &copyPaint);
                const bool expectedCopy = destination[2] == 20 || hasGpuScaling;
                if (copied) {
                    ++expectedGpuCopies;
                    cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage,
                                         reducedRegion, destination, &copyPaint);
                }
                host.restore(host.user, filteredGpuCanvas);
                cpuHost->restore(cpuHost->user, filteredCpuCanvas);
                flushForComparison();
                const bool matches = copied == expectedCopy &&
                    pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2) &&
                    copyGpuPixels.count(char(0)) == copyGpuPixels.size();
                if (!matches)
                    std::fprintf(stderr, "Canvas cutout clip blend %d scaled=%d: accepted=%d expected=%d max difference=%d\n",
                                 blend, int(destination[2] != 20), int(copied), int(expectedCopy),
                                 pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
                expandedCopiesMatch = matches && expandedCopiesMatch;
            }
        }
        const float rectPath[] = {
            MEGLER_GFX_PATH_MOVE, 7, 8, MEGLER_GFX_PATH_LINE, 28, 8,
            MEGLER_GFX_PATH_LINE, 28, 21, MEGLER_GFX_PATH_LINE, 7, 21,
            MEGLER_GFX_PATH_CLOSE
        };
        const float holePath[] = {
            MEGLER_GFX_PATH_MOVE, 11, 10, MEGLER_GFX_PATH_LINE, 11, 14,
            MEGLER_GFX_PATH_LINE, 16, 14, MEGLER_GFX_PATH_LINE, 16, 10,
            MEGLER_GFX_PATH_CLOSE
        };
        host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        host.save(host.user, filteredGpuCanvas);
        cpuHost->save(cpuHost->user, filteredCpuCanvas);
        host.clip_path(host.user, filteredGpuCanvas, rectPath, sizeof(rectPath) / sizeof(rectPath[0]),
                       MEGLER_GFX_WINDING, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_path(cpuHost->user, filteredCpuCanvas, rectPath, sizeof(rectPath) / sizeof(rectPath[0]),
                           MEGLER_GFX_WINDING, MEGLER_GFX_CLIP_INTERSECT);
        host.clip_path(host.user, filteredGpuCanvas, holePath, sizeof(holePath) / sizeof(holePath[0]),
                       MEGLER_GFX_EVEN_ODD, MEGLER_GFX_CLIP_DIFFERENCE);
        cpuHost->clip_path(cpuHost->user, filteredCpuCanvas, holePath, sizeof(holePath) / sizeof(holePath[0]),
                           MEGLER_GFX_EVEN_ODD, MEGLER_GFX_CLIP_DIFFERENCE);
        const QByteArray stalePathTarget(filteredGpuPixels.constData(), filteredGpuPixels.size());
        const bool copiedRectPaths = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                       reducedRegion, holeDestinations[1], &copyPaint);
        const bool pathStayedGpu = filteredGpuPixels == stalePathTarget &&
            copyGpuPixels.count(char(0)) == copyGpuPixels.size();
        if (copiedRectPaths) {
            ++expectedGpuCopies;
            cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage,
                                 reducedRegion, holeDestinations[1], &copyPaint);
        }
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        flushForComparison();
        const bool rectPathsMatch = copiedRectPaths == hasGpuScaling && pathStayedGpu &&
            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2);
        if (!rectPathsMatch)
            std::fprintf(stderr, "Canvas rectangle path clips: accepted=%d expected=%d max difference=%d\n",
                         int(copiedRectPaths), int(hasGpuScaling),
                         pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
        expandedCopiesMatch = rectPathsMatch && expandedCopiesMatch;
        const float fractionalRectPath[] = {
            MEGLER_GFX_PATH_MOVE, 7.5f, 8, MEGLER_GFX_PATH_LINE, 28, 8,
            MEGLER_GFX_PATH_LINE, 28, 21, MEGLER_GFX_PATH_LINE, 7.5f, 21,
            MEGLER_GFX_PATH_CLOSE
        };
        host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        host.save(host.user, filteredGpuCanvas);
        cpuHost->save(cpuHost->user, filteredCpuCanvas);
        host.clip_path(host.user, filteredGpuCanvas, fractionalRectPath,
                       sizeof(fractionalRectPath) / sizeof(fractionalRectPath[0]),
                       MEGLER_GFX_WINDING, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_path(cpuHost->user, filteredCpuCanvas, fractionalRectPath,
                           sizeof(fractionalRectPath) / sizeof(fractionalRectPath[0]),
                           MEGLER_GFX_WINDING, MEGLER_GFX_CLIP_INTERSECT);
        const bool rejectedFractionalPath = !host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                               reducedRegion, holeDestinations[1], &copyPaint);
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        flushForComparison();
        expandedCopiesMatch = rejectedFractionalPath &&
            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 0) && expandedCopiesMatch;
        host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
        host.save(host.user, filteredGpuCanvas);
        cpuHost->save(cpuHost->user, filteredCpuCanvas);
        host.clip_path(host.user, filteredGpuCanvas, rounded, sizeof(rounded) / sizeof(rounded[0]),
                       MEGLER_GFX_WINDING, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_path(cpuHost->user, filteredCpuCanvas, rounded, sizeof(rounded) / sizeof(rounded[0]),
                           MEGLER_GFX_WINDING, MEGLER_GFX_CLIP_INTERSECT);
        const float holeDestination[] = {5, 6, 20, 15};
        const bool rejectedPathClip = !host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                        reducedRegion, holeDestination, &copyPaint);
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        flushForComparison();
        expandedCopiesMatch = rejectedPathClip &&
            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2) && expandedCopiesMatch;
        host.save(host.user, filteredGpuCanvas);
        cpuHost->save(cpuHost->user, filteredCpuCanvas);
        for (int i = 0; i < 9; ++i) {
            host.clip_rect(host.user, filteredGpuCanvas, float(i), 0, float(i + 1), 1, MEGLER_GFX_CLIP_DIFFERENCE);
            cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, float(i), 0, float(i + 1), 1, MEGLER_GFX_CLIP_DIFFERENCE);
        }
        const bool rejectedExcessCuts = !host.draw_canvas(host.user, filteredGpuCanvas, copyGpu,
                                                          reducedRegion, holeDestination, &copyPaint);
        host.restore(host.user, filteredGpuCanvas);
        cpuHost->restore(cpuHost->user, filteredCpuCanvas);
        flushForComparison();
        expandedCopiesMatch = rejectedExcessCuts &&
            pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2) && expandedCopiesMatch;
        copyPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
        const int dimensions[][2] = {{5, 3}, {3, 3}, {15, 3}, {30, 3}, {5, 18},
                                     {1, 1}, {8, 7}, {22, 14}};
        int reductionCase = 0;
        for (const auto &size : dimensions) {
            const float destination[] = {5, 6, float(5 + size[0]), float(6 + size[1])};
            host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
            host.save(host.user, filteredGpuCanvas);
            cpuHost->save(cpuHost->user, filteredCpuCanvas);
            host.clip_rect(host.user, filteredGpuCanvas, 5, 6, 32, 22, MEGLER_GFX_CLIP_INTERSECT);
            cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 5, 6, 32, 22, MEGLER_GFX_CLIP_INTERSECT);
            copyPaint.filter_mode = (reductionCase++ % 2) ? MEGLER_GFX_BLEND_MODULATE : -1;
            copyPaint.filter_color = 0x80e04020u;
            const bool copied = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu, reducedRegion,
                                                 destination, &copyPaint);
            if (copied) {
                ++expectedGpuCopies;
                cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage, reducedRegion,
                                     destination, &copyPaint);
            }
            host.restore(host.user, filteredGpuCanvas);
            cpuHost->restore(cpuHost->user, filteredCpuCanvas);
            flushForComparison();
            const bool matches = copied == hasGpuScaling &&
                pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2) &&
                copyGpuPixels.count(char(0)) == copyGpuPixels.size();
            if (!matches)
                std::fprintf(stderr, "Canvas reduction 15x9 to %dx%d: accepted=%d expected=%d max difference=%d\n",
                             size[0], size[1], int(copied), int(hasGpuScaling),
                             pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
            expandedCopiesMatch = matches && expandedCopiesMatch;
        }
        const float croppedDestinations[][4] = {
            {-4, -2, 4, 5}, {60, 61, 68, 68}, {-4, 50, 11, 59}
        };
        copyPaint.filter_mode = MEGLER_GFX_BLEND_SRC;
        copyPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
        for (const auto &destination : croppedDestinations) {
            host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
            const bool copied = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu, reducedRegion,
                                                 destination, &copyPaint);
            const bool scaled = destination[2] - destination[0] != 15 || destination[3] - destination[1] != 9;
            const bool intersectsCanvas = QRectF(destination[0], destination[1],
                                                 destination[2] - destination[0],
                                                 destination[3] - destination[1])
                                              .intersects(QRectF(0, 0, filterWidth, filterHeight));
            if (copied) {
                if (intersectsCanvas)
                    ++expectedGpuCopies;
                cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage, reducedRegion,
                                     destination, &copyPaint);
            }
            flushForComparison();
            const bool matches = copied == (!scaled || hasGpuScaling) &&
                                 pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2);
            if (!matches)
                std::fprintf(stderr, "Canvas cropped copy: accepted=%d max difference=%d\n",
                             int(copied), pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
            expandedCopiesMatch = matches && expandedCopiesMatch;
        }

        const int rectangularBlends[] = {
            MEGLER_GFX_BLEND_CLEAR, MEGLER_GFX_BLEND_SRC, MEGLER_GFX_BLEND_SRC_OVER,
            MEGLER_GFX_BLEND_DST_OVER, MEGLER_GFX_BLEND_SRC_IN, MEGLER_GFX_BLEND_DST_IN,
            MEGLER_GFX_BLEND_SRC_OUT, MEGLER_GFX_BLEND_DST_OUT, MEGLER_GFX_BLEND_SRC_ATOP,
            MEGLER_GFX_BLEND_DST_ATOP, MEGLER_GFX_BLEND_XOR, MEGLER_GFX_BLEND_PLUS,
            MEGLER_GFX_BLEND_MODULATE, MEGLER_GFX_BLEND_SCREEN
        };
        const float blendDestination[] = {5, 6, 20, 15};
        for (const int blend : rectangularBlends) {
            for (int filter = MEGLER_GFX_BLEND_CLEAR; filter <= MEGLER_GFX_BLEND_MULTIPLY; ++filter) {
                copyPaint.blend = blend;
                copyPaint.filter_mode = filter;
                copyPaint.filter_color = 0x80e04020u;
                host.draw_color(host.user, filteredGpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
                cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, translucentBackground, MEGLER_GFX_BLEND_SRC);
                host.save(host.user, filteredGpuCanvas);
                cpuHost->save(cpuHost->user, filteredCpuCanvas);
                host.clip_rect(host.user, filteredGpuCanvas, 7, 8, 18, 14, MEGLER_GFX_CLIP_INTERSECT);
                cpuHost->clip_rect(cpuHost->user, filteredCpuCanvas, 7, 8, 18, 14, MEGLER_GFX_CLIP_INTERSECT);
                const bool copied = host.draw_canvas(host.user, filteredGpuCanvas, copyGpu, reducedRegion,
                                                     blendDestination, &copyPaint);
                if (copied) {
                    ++expectedGpuCopies;
                    cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &sourceImage, reducedRegion,
                                         blendDestination, &copyPaint);
                }
                host.restore(host.user, filteredGpuCanvas);
                cpuHost->restore(cpuHost->user, filteredCpuCanvas);
                flushForComparison();
                const bool matches = copied && pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2) &&
                    copyGpuPixels.count(char(0)) == copyGpuPixels.size();
                if (!matches)
                    std::fprintf(stderr, "Canvas blend %d filter %d: accepted=%d max difference=%d\n",
                                 blend, filter, int(copied),
                                 pixelsMaxDifference(filteredGpuPixels, filteredCpuPixels));
                expandedCopiesMatch = matches && expandedCopiesMatch;
            }
        }

        const float selfSource[] = {1, 2, 9, 8};
        const float selfDestinations[][4] = {{3, 3, 11, 9}, {0, 0, 16, 12}, {2, 1, 14, 10}};
        for (int i = 0; i < 3; ++i) {
            if (i && !hasGpuScaling)
                continue;
            if (i == 2) {
                host.clip_rect(host.user, copyGpu, 6, 3, 9, 6, MEGLER_GFX_CLIP_DIFFERENCE);
                cpuHost->clip_rect(cpuHost->user, copyCpu, 6, 3, 9, 6, MEGLER_GFX_CLIP_DIFFERENCE);
            }
            pixelPaint.color = 0xffc02860u;
            host.draw_rect(host.user, copyGpu, 1, 2, 2, 3, &pixelPaint, nullptr);
            cpuHost->draw_rect(cpuHost->user, copyCpu, 1, 2, 2, 3, &pixelPaint, nullptr);
            megler_gfx_image selfImage = {};
            selfImage.width = 16;
            selfImage.height = 12;
            selfImage.stride = 16 * 4;
            selfImage.pixels = copyGpuPixels.data();
            megler_gfx_paint selfPaint = pixelPaint;
            selfPaint.color = 0x80ffffffu;
            selfPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
            selfPaint.flags = i == 2 ? MEGLER_GFX_FILTER_BITMAP : 0;
            selfPaint.filter_mode = i == 1 ? MEGLER_GFX_BLEND_SRC_IN : -1;
            selfPaint.filter_color = 0x80e04020u;
            const QByteArray staleSelf(copyGpuPixels.constData(), copyGpuPixels.size());
            host.draw_bitmap(host.user, copyGpu, &selfImage, selfSource, selfDestinations[i], &selfPaint);
            const bool stayedGpu = copyGpuPixels == staleSelf;
            ++expectedGpuCopies;
            selfImage.pixels = copyCpuPixels.data();
            cpuHost->draw_bitmap(cpuHost->user, copyCpu, &selfImage, selfSource, selfDestinations[i], &selfPaint);
            host.flush(host.user, copyGpu);
            ++explicitFlushes;
            const bool matches = stayedGpu && pixelsMatch(copyGpuPixels, copyCpuPixels, 2);
            if (!matches)
                std::fprintf(stderr, "Canvas overlapping self-copy %d: no readback=%d max difference=%d\n",
                             i, int(stayedGpu), pixelsMaxDifference(copyGpuPixels, copyCpuPixels));
            expandedCopiesMatch = matches && expandedCopiesMatch;
        }
    }
    if (copyGpu)
        host.canvas_free(host.user, copyGpu);
    if (copyCpu)
        cpuHost->canvas_free(cpuHost->user, copyCpu);

    const bool filterPresent = host.present(host.user, filteredGpuCanvas, 0, 0, filterWidth, filterHeight);
    const bool filterReportFinished = QThreadPool::globalInstance()->waitForDone(3000);
    metricsEnabled.store(false);
    qInstallMessageHandler(priorFilterHandler);
    QString filterReport;
    {
        QMutexLocker lock(&metricReportMutex);
        filterReport = lastMetricReport;
    }
    const auto reportCount = [&filterReport](const QString &name) {
        const QString prefix = name + QLatin1Char('=');
        for (const QString &field : filterReport.split(QLatin1Char(' '))) {
            if (field.startsWith(prefix)) {
                bool ok = false;
                const int value = field.mid(prefix.size()).toInt(&ok);
                return ok ? value : -1;
            }
        }
        return -1;
    };
    const int flushReadbacks = reportCount(QStringLiteral("readback_flush"));
    const int cachedFlushes = reportCount(QStringLiteral("readback_cache_flush"));
    if (!expect(expandedCopiesMatch, "scaled and translucent Canvas copies match CPU pixels") ||
        !expect(scaledCopyMatches, "nearest-neighbor 2x Canvas copy matches CPU pixels") ||
        !expect(metricFrameStarted && filteredDrawStayedGpu,
                "supported color-filter draws do not read the target back to CPU") ||
        !expect(filteredPixelsMatch, "all color-filter modes match CPU pixels for bitmap and shape under alpha, clip and transform") ||
        !expect(canvasCopiesMatch, "GPU canvas copies match CPU pixels") ||
        !expect(filterPresent && filterReportFinished && metricReports.load() > filterReportsBefore &&
                filterReport.contains(QStringLiteral("readback_filter=0")) &&
                filterReport.contains(QStringLiteral("readback_present=0")) &&
                filterReport.contains(QStringLiteral("readback_self=0")) &&
                flushReadbacks >= 0 && cachedFlushes >= 0 &&
                flushReadbacks + cachedFlushes == explicitFlushes &&
                filterReport.contains(QStringLiteral("canvas_copies_gpu=%1").arg(expectedGpuCopies)) &&
                filterReport.contains(QStringLiteral("filter_fallback_mode=0 filter_fallback_blend=0 "
                                                     "filter_fallback_self=0 filter_fallback_gles=0 "
                                                     "filter_fallback_invalid=0 filter_draw_errors=0")),
                "supported color-filter draws report no filter or presentation readbacks")) {
        std::fprintf(stderr, "GPU copy/filter metrics (expected copies=%d flushes=%d): %s\n",
                     expectedGpuCopies, explicitFlushes, qPrintable(filterReport));
        host.canvas_free(host.user, filteredGpuCanvas);
        cpuHost->canvas_free(cpuHost->user, filteredCpuCanvas);
        return failCanvas();
    }

    metricsEnabled.store(true);
    metricCaller = QThread::currentThread();
    const int fallbackReportsBefore = metricReports.load();
    const QtMessageHandler priorFallbackHandler = qInstallMessageHandler(captureMetric);
    const bool fallbackFrameStarted = host.present(host.user, filteredGpuCanvas, 0, 0, filterWidth, filterHeight);
    if (fallbackFrameStarted)
        QThread::msleep(3050);
    host.draw_color(host.user, filteredGpuCanvas, background, MEGLER_GFX_BLEND_SRC);
    cpuHost->draw_color(cpuHost->user, filteredCpuCanvas, background, MEGLER_GFX_BLEND_SRC);
    megler_gfx_paint fallbackPaint = tintPaint;
    fallbackPaint.filter_mode = MEGLER_GFX_BLEND_MULTIPLY + 1;
    host.draw_rect(host.user, filteredGpuCanvas, 5, 5, 20, 20, &fallbackPaint, nullptr);
    cpuHost->draw_rect(cpuHost->user, filteredCpuCanvas, 5, 5, 20, 20, &fallbackPaint, nullptr);
    fallbackPaint.filter_mode = MEGLER_GFX_BLEND_SRC_IN;
    fallbackPaint.blend = MEGLER_GFX_BLEND_DARKEN;
    host.draw_rect(host.user, filteredGpuCanvas, 22, 5, 37, 20, &fallbackPaint, nullptr);
    cpuHost->draw_rect(cpuHost->user, filteredCpuCanvas, 22, 5, 37, 20, &fallbackPaint, nullptr);
    fallbackPaint.filter_mode = MEGLER_GFX_BLEND_SRC;
    fallbackPaint.blend = MEGLER_GFX_BLEND_SRC_ATOP;
    host.draw_rect(host.user, filteredGpuCanvas, 39, 5, 54, 20, &fallbackPaint, nullptr);
    cpuHost->draw_rect(cpuHost->user, filteredCpuCanvas, 39, 5, 54, 20, &fallbackPaint, nullptr);
    fallbackPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    megler_gfx_image selfImage = {};
    selfImage.pixels = filteredGpuPixels.data();
    selfImage.width = filterWidth;
    selfImage.height = filterHeight;
    selfImage.stride = filterStride;
    megler_gfx_image cpuSelfImage = selfImage;
    cpuSelfImage.pixels = filteredCpuPixels.data();
    const float selfSource[] = {0, 0, 62, static_cast<float>(filterHeight)};
    const float selfDestination[] = {1, 0, 32, static_cast<float>(filterHeight)};
    host.draw_bitmap(host.user, filteredGpuCanvas, &selfImage, selfSource, selfDestination, &fallbackPaint);
    cpuHost->draw_bitmap(cpuHost->user, filteredCpuCanvas, &cpuSelfImage, selfSource, selfDestination, &fallbackPaint);
    host.flush(host.user, filteredGpuCanvas);
    const bool fallbackPixelsMatch = pixelsMatch(filteredGpuPixels, filteredCpuPixels, 2);
    const bool fallbackPresented = host.present(host.user, filteredGpuCanvas, 0, 0, filterWidth, filterHeight);
    const bool fallbackReportFinished = QThreadPool::globalInstance()->waitForDone(3000);
    metricsEnabled.store(false);
    qInstallMessageHandler(priorFallbackHandler);
    QString fallbackReport;
    {
        QMutexLocker lock(&metricReportMutex);
        fallbackReport = lastMetricReport;
    }
    host.canvas_free(host.user, filteredGpuCanvas);
    cpuHost->canvas_free(cpuHost->user, filteredCpuCanvas);
    if (!expect(fallbackFrameStarted && fallbackPixelsMatch,
                "unsupported mode, paint blend and self-bitmap fallback match CPU pixels") ||
        !expect(fallbackPresented && fallbackReportFinished && metricReports.load() > fallbackReportsBefore &&
                fallbackReport.contains(QStringLiteral("filter_fallback_mode=1 filter_fallback_blend=2 "
                                                     "filter_fallback_self=1")),
                "fallback diagnostics count unsupported modes, blends and self-bitmap filters"))
        return failCanvas();

    const float identity[] = {1, 0, 0, 0, 1, 0};
    host.set_matrix(host.user, canvas, identity);
    host.draw_color(host.user, canvas, 0, MEGLER_GFX_BLEND_SRC);
    paint.flags = 0;
    host.draw_rect(host.user, canvas, 2, 3, 14, 9, &paint, nullptr);
    host.flush(host.user, canvas);
    if (!expect(isBgra(pixels, width, 5, 5, 0, 0, 255, 255), "identity matrix preserves rectangle") ||
        !expect(isBgra(pixels, width, 20, 5, 0, 0, 0, 0), "identity matrix preserves rectangle bounds"))
        return failCanvas();

    host.draw_color(host.user, canvas, 0, MEGLER_GFX_BLEND_SRC);
    const float rotated[] = {0, -1, 50, 1, 0, 7};
    host.set_matrix(host.user, canvas, rotated);
    host.draw_rect(host.user, canvas, 5, 10, 15, 20, &paint, nullptr);
    host.flush(host.user, canvas);
    if (!expect(isBgra(pixels, width, 35, 17, 0, 0, 255, 255), "matrix rotates and translates rectangle") ||
        !expect(isBgra(pixels, width, 10, 15, 0, 0, 0, 0), "matrix moves the rectangle away from its original position"))
        return failCanvas();

    host.canvas_free(host.user, canvas);
    if (!expect(presented.releases == 3, "the release callback runs for both presented textures and the copy source")) {
        shareContext.doneCurrent();
        return 1;
    }
    if (!expect(shareContext.makeCurrent(&shareSurface), "consumer context after source release") ||
        !expect(texturePixel(gl, nextSnapshot, 0, 255, 0, 255), "snapshot survives source release")) {
        shareContext.doneCurrent();
        return 1;
    }
    gl->glDeleteTextures(1, &nextSnapshot);

    const uint32_t persistentBitmapId = 0x7ffffff0u;
    const int persistentReleasesBefore = presented.releases;
    QByteArray persistentPixels(stride * height, char(0));
    void *persistentCanvasA = host.canvas_new_bitmap(host.user, persistentPixels.data(), width, height,
                                                      stride, persistentBitmapId);
    if (persistentCanvasA) {
        for (int i = 0; i < persistentPixels.size(); i += 4) {
            persistentPixels[i] = char(0x20);
            persistentPixels[i + 1] = char(0x40);
            persistentPixels[i + 2] = char(0x80);
            persistentPixels[i + 3] = char(0xff);
        }
        host.bitmap_changed(host.user, persistentBitmapId);
    }
    void *persistentCanvasB = persistentCanvasA
        ? host.canvas_new_bitmap(host.user, persistentPixels.data(), width, height, stride, persistentBitmapId)
        : nullptr;
    const bool persistentPresentationA = persistentCanvasA &&
        host.present(host.user, persistentCanvasA, 0, 0, width, height);
    const uint32_t persistentTexture = presented.texture;
    const bool persistentPresentationB = persistentCanvasB &&
        host.present(host.user, persistentCanvasB, 0, 0, width, height);
    const bool persistentTextureReused = persistentPresentationA && persistentPresentationB &&
        persistentTexture != 0 && presented.texture == persistentTexture;
    const bool persistentUploadMatches = shareContext.makeCurrent(&shareSurface) &&
        texturePixel(gl, persistentTexture, 0x80, 0x40, 0x20, 0xff);
    if (persistentCanvasB)
        host.draw_color(host.user, persistentCanvasB, 0xffff0000u, MEGLER_GFX_BLEND_SRC);
    if (persistentCanvasB)
        host.flush(host.user, persistentCanvasB);
    const bool persistentFlushAvoidsReadback = persistentCanvasB &&
        isBgra(persistentPixels, width, 32, 32, 0x20, 0x40, 0x80, 0xff);
    QByteArray redReference(stride * height, char(0));
    for (int i = 0; i < redReference.size(); i += 4) {
        redReference[i + 2] = char(0xff);
        redReference[i + 3] = char(0xff);
    }
    QByteArray textureCopyPixels(stride * height, char(0));
    QByteArray cpuCopyPixels(stride * height, char(0));
    void *textureCopyCanvas = host.canvas_new(host.user, textureCopyPixels.data(), width, height, stride);
    void *cpuCopyCanvas = cpuHost->canvas_new(cpuHost->user, cpuCopyPixels.data(), width, height, stride);
    megler_gfx_image persistentImage = {};
    persistentImage.pixels = persistentPixels.data();
    persistentImage.width = width;
    persistentImage.height = height;
    persistentImage.stride = stride;
    persistentImage.id = persistentBitmapId;
    persistentImage.version = 2;
    megler_gfx_image redReferenceImage = persistentImage;
    redReferenceImage.pixels = redReference.data();
    megler_gfx_paint bitmapPaint = paint;
    bitmapPaint.color = 0x80ffffffu;
    bitmapPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    bitmapPaint.filter_mode = -1;
    const float fullSource[] = {0, 0, static_cast<float>(width), static_cast<float>(height)};
    const float fullDestination[] = {0, 0, static_cast<float>(width), static_cast<float>(height)};
    const bool copyCanvasesReady = textureCopyCanvas && cpuCopyCanvas;
    if (copyCanvasesReady) {
        host.clip_rect(host.user, textureCopyCanvas, 8, 8, 56, 56, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_rect(cpuHost->user, cpuCopyCanvas, 8, 8, 56, 56, MEGLER_GFX_CLIP_INTERSECT);
        host.draw_bitmap(host.user, textureCopyCanvas, &persistentImage, fullSource, fullDestination, &bitmapPaint);
        cpuHost->draw_bitmap(cpuHost->user, cpuCopyCanvas, &redReferenceImage, fullSource, fullDestination, &bitmapPaint);
        host.flush(host.user, textureCopyCanvas);
    }
    const bool textureCopyAvoidsReadback = persistentCanvasB &&
        isBgra(persistentPixels, width, 32, 32, 0x20, 0x40, 0x80, 0xff);
    const bool textureBitmapDrawMatches = copyCanvasesReady &&
        pixelsMatch(textureCopyPixels, cpuCopyPixels, 2) &&
        isBgra(textureCopyPixels, width, 32, 32, 0, 0, 0x80, 0x80) &&
        isBgra(textureCopyPixels, width, 4, 4, 0, 0, 0, 0);
    const bool persistentReadbackWorks = persistentCanvasB &&
        host.bitmap_readback(host.user, persistentBitmapId, persistentPixels.data(), width, height, stride) &&
        isBgra(persistentPixels, width, 32, 32, 0, 0, 0xff, 0xff);

    GLint maxTextureSize = 0;
    if (shareContext.makeCurrent(&shareSurface))
        gl->glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
    const int fallbackWidth = maxTextureSize > 0 && maxTextureSize < 1048576 ? maxTextureSize + 1 : 0;
    QByteArray fallbackPixels(fallbackWidth * 4, char(0));
    QByteArray fallbackReference(fallbackWidth * 4, char(0));
    QByteArray sourceReference(stride * height, char(0));
    void *fallbackCanvas = fallbackWidth
        ? host.canvas_new(host.user, fallbackPixels.data(), fallbackWidth, 1, fallbackWidth * 4) : nullptr;
    void *fallbackCpuCanvas = fallbackWidth
        ? cpuHost->canvas_new(cpuHost->user, fallbackReference.data(), fallbackWidth, 1, fallbackWidth * 4) : nullptr;
    void *referenceSourceCanvas = cpuHost->canvas_new(cpuHost->user, sourceReference.data(), width, height, stride);
    bool fallbackSourceStale = false;
    bool fallbackSourceMatches = false;
    if (persistentCanvasB && fallbackCanvas && fallbackCpuCanvas && referenceSourceCanvas) {
        host.draw_color(host.user, persistentCanvasB, 0xff0000ffu, MEGLER_GFX_BLEND_SRC);
        host.flush(host.user, persistentCanvasB);
        fallbackSourceStale = isBgra(persistentPixels, width, 0, 0, 0, 0, 0xff, 0xff);
        cpuHost->draw_color(cpuHost->user, referenceSourceCanvas, 0xff0000ffu, MEGLER_GFX_BLEND_SRC);
        host.draw_color(host.user, fallbackCanvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
        cpuHost->draw_color(cpuHost->user, fallbackCpuCanvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
        host.clip_rect(host.user, fallbackCanvas, 1, 0, 3, 1, MEGLER_GFX_CLIP_INTERSECT);
        cpuHost->clip_rect(cpuHost->user, fallbackCpuCanvas, 1, 0, 3, 1, MEGLER_GFX_CLIP_INTERSECT);
        const float row[] = {0, 0, 4, 1};
        megler_gfx_image referenceImage = persistentImage;
        referenceImage.pixels = sourceReference.data();
        host.draw_bitmap(host.user, fallbackCanvas, &persistentImage, row, row, &bitmapPaint);
        cpuHost->draw_bitmap(cpuHost->user, fallbackCpuCanvas, &referenceImage, row, row, &bitmapPaint);
        fallbackSourceMatches = pixelsMatch(fallbackPixels, fallbackReference, 2);
    }
    if (fallbackCanvas)
        host.canvas_free(host.user, fallbackCanvas);
    if (fallbackCpuCanvas)
        cpuHost->canvas_free(cpuHost->user, fallbackCpuCanvas);
    if (referenceSourceCanvas)
        cpuHost->canvas_free(cpuHost->user, referenceSourceCanvas);
    if (textureCopyCanvas)
        host.canvas_free(host.user, textureCopyCanvas);
    if (cpuCopyCanvas)
        cpuHost->canvas_free(cpuHost->user, cpuCopyCanvas);
    if (persistentCanvasB)
        host.canvas_free(host.user, persistentCanvasB);
    if (persistentCanvasA)
        host.canvas_free(host.user, persistentCanvasA);
    const bool persistentTextureRetained = presented.releases == persistentReleasesBefore + 1;
    host.bitmap_gone(host.user, persistentBitmapId);
    const bool persistentTextureReleased = presented.releases == persistentReleasesBefore + 2;
    if (!expect(persistentTextureReused && persistentUploadMatches,
                "multiple canvases reuse one persistent GPU bitmap and upload CPU changes") ||
        !expect(persistentFlushAvoidsReadback && persistentReadbackWorks,
                "GPU flush only orders work; explicit bitmap readback materializes CPU pixels") ||
        !expect(textureCopyAvoidsReadback && textureBitmapDrawMatches,
                "Bitmap drawing samples the persistent GPU texture without source readback, matching alpha and clipping") ||
        !expect(fallbackSourceStale && fallbackSourceMatches,
                "CPU fallback materializes a GPU bitmap source before alpha-blended clipped drawing") ||
        !expect(persistentTextureRetained && persistentTextureReleased,
                "persistent bitmap texture is released only after all canvases and the bitmap are gone")) {
        shareContext.doneCurrent();
        return 1;
    }

    {
        std::mutex bitmapMutex;
        std::condition_variable bitmapChanged;
        bool writeReady = false, workerCanvasCreated = false;
        std::thread worker([&]() {
            void *workerCanvas = host.canvas_new_bitmap(host.user, persistentPixels.data(), width, height,
                                                        stride, persistentBitmapId);
            if (workerCanvas) {
                host.draw_color(host.user, workerCanvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
                host.canvas_free(host.user, workerCanvas);
            }
            if (host.release_thread)
                host.release_thread(host.user);
            std::lock_guard<std::mutex> lock(bitmapMutex);
            workerCanvasCreated = workerCanvas != nullptr;
            writeReady = true;
            bitmapChanged.notify_one();
        });
        {
            std::unique_lock<std::mutex> lock(bitmapMutex);
            bitmapChanged.wait(lock, [&]() { return writeReady; });
        }
        const bool sharedContextReadback = workerCanvasCreated &&
            host.bitmap_readback(host.user, persistentBitmapId, persistentPixels.data(), width, height, stride) &&
            isBgra(persistentPixels, width, 32, 32, 0, 255, 0, 255);
        worker.join();
        host.bitmap_gone(host.user, persistentBitmapId);
        if (!expect(sharedContextReadback,
                    "shared-context GPU bitmap writes are visible to CPU readback"))
            return 1;
    }

    {
        const uint32_t sourceId = 0x7ffffff1u;
        metricsEnabled.store(true);
        const int width = 320, height = 480, stride = width * 4;
        QByteArray sourcePixels(stride * height, char(0));
        QByteArray sourceReference(stride * height, char(0));
        QByteArray targetPixels(stride * height, char(0));
        QByteArray targetReference(stride * height, char(0));
        void *source = nullptr;
        std::thread writer([&]() {
            source = host.canvas_new_bitmap(host.user, sourcePixels.data(), width, height, stride, sourceId);
            if (source)
                host.draw_color(host.user, source, 0x80402010u, MEGLER_GFX_BLEND_SRC);
            if (host.release_thread)
                host.release_thread(host.user);
        });
        writer.join();
        void *target = host.canvas_new(host.user, targetPixels.data(), width, height, stride);
        void *cpuSource = cpuHost->canvas_new(cpuHost->user, sourceReference.data(), width, height, stride);
        void *cpuTarget = cpuHost->canvas_new(cpuHost->user, targetReference.data(), width, height, stride);
        bool copied = false, noSourceReadback = false, matches = false;
        bool scaledCopied = false, scaledMatches = false;
        bool gpuFenceOrdering = false;
        bool sampleStateRestored = false;
        bool benchMatches = true;
        qint64 gpuCopyUs = 0, cpuFallbackUs = 0;
        if (source && target && cpuSource && cpuTarget) {
            cpuHost->draw_color(cpuHost->user, cpuSource, 0x80402010u, MEGLER_GFX_BLEND_SRC);
            host.draw_color(host.user, target, 0xff204080u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, cpuTarget, 0xff204080u, MEGLER_GFX_BLEND_SRC);
            host.clip_rect(host.user, target, 8, 8, width - 8, height - 8, MEGLER_GFX_CLIP_INTERSECT);
            cpuHost->clip_rect(cpuHost->user, cpuTarget, 8, 8, width - 8, height - 8, MEGLER_GFX_CLIP_INTERSECT);
            megler_gfx_paint copyPaint = paint;
            copyPaint.color = 0x80ffffffu;
            copyPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
            copyPaint.filter_mode = -1;
            const float region[] = {0, 0, float(width), float(height)};
            shareContext.makeCurrent(&shareSurface);
            QOpenGLContext *currentContext = QOpenGLContext::currentContext();
            QOpenGLFunctions *gl = currentContext ? currentContext->functions() : nullptr;
            if (gl) {
                gl->glSampleCoverage(0.0f, GL_FALSE);
                gl->glEnable(GL_SAMPLE_COVERAGE);
                gl->glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE);
            }
            copied = host.draw_canvas(host.user, target, source, region, region, &copyPaint);
            if (gl) {
                sampleStateRestored = gl->glIsEnabled(GL_SAMPLE_COVERAGE) &&
                                      gl->glIsEnabled(GL_SAMPLE_ALPHA_TO_COVERAGE);
                gl->glDisable(GL_SAMPLE_COVERAGE);
                gl->glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
                gl->glSampleCoverage(1.0f, GL_FALSE);
            }
            noSourceReadback = sourcePixels.count(char(0)) == sourcePixels.size();
            if (copied) {
                megler_gfx_image sourceImage = {};
                sourceImage.pixels = sourceReference.data();
                sourceImage.width = width;
                sourceImage.height = height;
                sourceImage.stride = stride;
                cpuHost->draw_bitmap(cpuHost->user, cpuTarget, &sourceImage, region, region, &copyPaint);
            }
            host.flush(host.user, target);
            matches = pixelsMatch(targetPixels, targetReference, 2);
            host.draw_color(host.user, target, 0xff204080u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, cpuTarget, 0xff204080u, MEGLER_GFX_BLEND_SRC);
            const float halfRegion[] = {0, 0, float(width / 2), float(height / 2)};
            scaledCopied = host.draw_canvas(host.user, target, source, halfRegion, region, &copyPaint);
            if (scaledCopied) {
                megler_gfx_image sourceImage = {};
                sourceImage.pixels = sourceReference.data();
                sourceImage.width = width;
                sourceImage.height = height;
                sourceImage.stride = stride;
                cpuHost->draw_bitmap(cpuHost->user, cpuTarget, &sourceImage, halfRegion, region, &copyPaint);
            }
            host.flush(host.user, target);
            scaledMatches = pixelsMatch(targetPixels, targetReference, 2);
            const int reportsBefore = metricReports.load();
            const QtMessageHandler beforeFenceReport = qInstallMessageHandler(captureMetric);
            QThread::msleep(3050);
            const bool fencePresented = host.present(host.user, target, 0, 0, width, height);
            const bool fenceReportFinished = QThreadPool::globalInstance()->waitForDone(3000);
            qInstallMessageHandler(beforeFenceReport);
            {
                QMutexLocker lock(&metricReportMutex);
                gpuFenceOrdering = fencePresented && fenceReportFinished &&
                    metricReports.load() > reportsBefore &&
                    lastMetricReport.section(QStringLiteral("fence_gpu_orders="), 1)
                        .section(QLatin1Char(' '), 0, 0).toULongLong() > 0;
                if (expectGpuOrdering && !gpuFenceOrdering)
                    std::fprintf(stderr, "Fence report: presented=%d completed=%d reports=%d/%d %s\n",
                                 int(fencePresented), int(fenceReportFinished), metricReports.load(),
                                 reportsBefore, qPrintable(lastMetricReport));
            }
            metricsEnabled.store(false);

            if (copied) {
                QByteArray fallbackPixels(stride * height, char(0));
                void *fallbackTarget = host.canvas_new(host.user, fallbackPixels.data(), width, height, stride);
                bool benchmarkOk = fallbackTarget != nullptr;
                const int repetitions = 32;
                const auto runCopies = [&](void *destination, bool gpu) {
                    QElapsedTimer timer;
                    timer.start();
                    for (int i = 0; i < repetitions && benchmarkOk; ++i) {
                        host.draw_color(host.user, source, (i & 1) ? 0x80402010u : 0x80204010u,
                                        MEGLER_GFX_BLEND_SRC);
                        if (gpu) {
                            benchmarkOk = host.draw_canvas(host.user, destination, source, region, region, &copyPaint);
                        } else {
                            benchmarkOk = host.bitmap_readback(host.user, sourceId, sourcePixels.data(),
                                                               width, height, stride);
                            megler_gfx_image sourceImage = {};
                            sourceImage.pixels = sourcePixels.data();
                            sourceImage.width = width;
                            sourceImage.height = height;
                            sourceImage.stride = stride;
                            if (benchmarkOk)
                                host.draw_bitmap(host.user, destination, &sourceImage, region, region, &copyPaint);
                        }
                    }
                    host.flush(host.user, destination);
                    return timer.nsecsElapsed() / 1000;
                };
                if (benchmarkOk) {
                    host.draw_color(host.user, target, 0xff204080u, MEGLER_GFX_BLEND_SRC);
                    host.draw_color(host.user, fallbackTarget, 0xff204080u, MEGLER_GFX_BLEND_SRC);
                    host.clip_rect(host.user, fallbackTarget, 8, 8, width - 8, height - 8, MEGLER_GFX_CLIP_INTERSECT);
                    gpuCopyUs = runCopies(target, true);
                    cpuFallbackUs = runCopies(fallbackTarget, false);
                    benchMatches = benchmarkOk && pixelsMatch(targetPixels, fallbackPixels, 2);
                }
                if (fallbackTarget)
                    host.canvas_free(host.user, fallbackTarget);
            }
        }
        if (source) host.canvas_free(host.user, source);
        if (target) host.canvas_free(host.user, target);
        if (cpuSource) cpuHost->canvas_free(cpuHost->user, cpuSource);
        if (cpuTarget) cpuHost->canvas_free(cpuHost->user, cpuTarget);
        host.bitmap_gone(host.user, sourceId);
        if (!expect(copied && noSourceReadback && matches && benchMatches && sampleStateRestored,
                    "cross-context canvas copy stays on GPU and preserves alpha, clipping and blend") ||
            !expect(scaledCopied && scaledMatches,
                    "cross-context scaled canvas copy preserves alpha, clipping and blend") ||
            !expect(!expectGpuOrdering || gpuFenceOrdering, "cross-context texture access is ordered on the GPU"))
            return 1;
        if (copied)
            std::printf("Cross-context copy benchmark (32 copies, 320x480): GPU=%lld us, forced CPU readback=%lld us\n",
                        static_cast<long long>(gpuCopyUs), static_cast<long long>(cpuFallbackUs));
    }

    {
        const uint32_t sourceId = 0x7ffffff2u;
        const int sw = 29, sh = 23, tw = 37, th = 31;
        QByteArray sourcePixels(sw * sh * 4, char(0)), sourceReference(sw * sh * 4, char(0));
        QByteArray targetPixels(tw * th * 4, char(0)), targetReference(tw * th * 4, char(0));
        void *source = host.canvas_new_bitmap(host.user, sourcePixels.data(), sw, sh, sw * 4, sourceId);
        void *target = host.canvas_new(host.user, targetPixels.data(), tw, th, tw * 4);
        void *cpuSource = cpuHost->canvas_new(cpuHost->user, sourceReference.data(), sw, sh, sw * 4);
        void *cpuTarget = cpuHost->canvas_new(cpuHost->user, targetReference.data(), tw, th, tw * 4);
        bool copied = false, matches = false, bitmapMatches = false, stateMatches = false;
        bool batchBound = false, batchRestored = false, batchPixels = false, readBindingPreserved = true;
        GLuint readSentinel = 0;
        if (source && target && cpuSource && cpuTarget) {
            host.draw_color(host.user, source, 0x80602010u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, cpuSource, 0x80602010u, MEGLER_GFX_BLEND_SRC);
            megler_gfx_paint detail = paint;
            detail.color = 0xc010a040u;
            detail.blend = MEGLER_GFX_BLEND_SRC;
            host.draw_rect(host.user, source, 7, 5, 14, 11, &detail, nullptr);
            cpuHost->draw_rect(cpuHost->user, cpuSource, 7, 5, 14, 11, &detail, nullptr);
            host.draw_color(host.user, target, 0xff203060u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, cpuTarget, 0xff203060u, MEGLER_GFX_BLEND_SRC);
            host.clip_rect(host.user, target, 5, 6, 25, 23, MEGLER_GFX_CLIP_INTERSECT);
            cpuHost->clip_rect(cpuHost->user, cpuTarget, 5, 6, 25, 23, MEGLER_GFX_CLIP_INTERSECT);
            megler_gfx_paint copyPaint = paint;
            copyPaint.color = 0x80ffffffu;
            copyPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
            copyPaint.filter_mode = -1;
            const float src[] = {3, 2, 22, 18};
            const float dst[] = {2, 4, 21, 20};
            copied = host.draw_canvas(host.user, target, source, src, dst, &copyPaint);
            megler_gfx_image sourceImage = {};
            sourceImage.pixels = sourceReference.data();
            sourceImage.width = sw;
            sourceImage.height = sh;
            sourceImage.stride = sw * 4;
            cpuHost->draw_bitmap(cpuHost->user, cpuTarget, &sourceImage, src, dst, &copyPaint);
            host.flush(host.user, target);
            matches = pixelsMatch(targetPixels, targetReference, 2);
            host.draw_color(host.user, target, 0xff203060u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, cpuTarget, 0xff203060u, MEGLER_GFX_BLEND_SRC);
            megler_gfx_image persistentImage = sourceImage;
            persistentImage.id = sourceId;
            persistentImage.pixels = sourcePixels.data();
            presented.onPresent = [&]() {
                QOpenGLContext *copyContext = QOpenGLContext::currentContext();
                QOpenGLFunctions *copyGl = copyContext ? copyContext->functions() : nullptr;
                const GLenum capabilities[] = { GL_STENCIL_TEST, GL_DEPTH_TEST, GL_CULL_FACE, GL_DITHER,
                                                GL_SAMPLE_COVERAGE, GL_SAMPLE_ALPHA_TO_COVERAGE,
                                                GL_BLEND, GL_SCISSOR_TEST };
                GLboolean saved[8] = {};
                stateMatches = copyGl != nullptr;
                if (copyGl)
                    for (int i = 0; i < 8; ++i)
                        saved[i] = copyGl->glIsEnabled(capabilities[i]);
                for (int pass = 0; pass < 2; ++pass) {
                    if (copyGl) {
                        for (int i = 0; i < 8; ++i) {
                            const bool enabled = (i < 6) != (pass != 0);
                            if (enabled) copyGl->glEnable(capabilities[i]);
                            else copyGl->glDisable(capabilities[i]);
                        }
                    }
                    host.draw_bitmap(host.user, target, &persistentImage, src, dst, &copyPaint);
                    stateMatches = stateMatches && QOpenGLContext::currentContext() == copyContext;
                    if (copyGl)
                        for (int i = 0; i < 8; ++i)
                            stateMatches = stateMatches && (copyGl->glIsEnabled(capabilities[i]) ==
                                                             (((i < 6) != (pass != 0)) ? GL_TRUE : GL_FALSE));
                    cpuHost->draw_bitmap(cpuHost->user, cpuTarget, &sourceImage, src, dst, &copyPaint);
                }
                if (copyGl) {
                    for (int i = 0; i < 8; ++i) {
                        if (saved[i]) copyGl->glEnable(capabilities[i]);
                        else copyGl->glDisable(capabilities[i]);
                    }
                }
            };
            const bool stateTestPresented = host.present(host.user, target, 0, 0, tw, th);
            presented.onPresent = {};
            stateMatches = stateMatches && stateTestPresented;
            mg_java_gfx_set_host(&host);
            host.draw_color(host.user, target, 0xff203060u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, cpuTarget, 0xff203060u, MEGLER_GFX_BLEND_SRC);
            presented.onPresent = [&]() {
                QOpenGLContext *context = QOpenGLContext::currentContext();
                if (context && context->isOpenGLES() && context->format().majorVersion() >= 3) {
                    QOpenGLFunctions *gl = context->functions();
                    gl->glGenFramebuffers(1, &readSentinel);
                    gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, readSentinel);
                }
            };
            const bool sentinelPresented = host.present(host.user, target, 0, 0, tw, th);
            presented.onPresent = {};
            mg_java_gfx_begin_frame();
            host.draw_bitmap(host.user, target, &persistentImage, src, dst, &copyPaint);
            cpuHost->draw_bitmap(cpuHost->user, cpuTarget, &sourceImage, src, dst, &copyPaint);
            std::thread batchWriter([&]() {
                host.draw_color(host.user, source, 0x80408020u, MEGLER_GFX_BLEND_SRC);
                if (host.release_thread)
                    host.release_thread(host.user);
            });
            batchWriter.join();
            cpuHost->draw_color(cpuHost->user, cpuSource, 0x80408020u, MEGLER_GFX_BLEND_SRC);
            host.draw_bitmap(host.user, target, &persistentImage, src, dst, &copyPaint);
            cpuHost->draw_bitmap(cpuHost->user, cpuTarget, &sourceImage, src, dst, &copyPaint);
            presented.onPresent = [&]() {
                GLint framebuffer = 0;
                QOpenGLContext *context = QOpenGLContext::currentContext();
                if (context)
                    context->functions()->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
                batchBound = context && framebuffer != 0;
                if (context && readSentinel) {
                    GLint readFramebuffer = 0;
                    context->functions()->glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
                    readBindingPreserved = static_cast<GLuint>(readFramebuffer) == readSentinel;
                }
            };
            const bool batchPresented = host.present(host.user, target, 0, 0, tw, th);
            mg_java_gfx_end_frame();
            presented.onPresent = [&]() {
                GLint framebuffer = -1;
                QOpenGLContext *context = QOpenGLContext::currentContext();
                if (context)
                    context->functions()->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
                batchRestored = context && framebuffer == 0;
                if (context && readSentinel) {
                    GLint readFramebuffer = 0;
                    QOpenGLFunctions *gl = context->functions();
                    gl->glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFramebuffer);
                    readBindingPreserved = readBindingPreserved && static_cast<GLuint>(readFramebuffer) == readSentinel;
                    gl->glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
                    gl->glDeleteFramebuffers(1, &readSentinel);
                }
            };
            const bool restoredPresented = host.present(host.user, target, 0, 0, tw, th);
            presented.onPresent = {};
            mg_java_gfx_set_host(nullptr);
            host.flush(host.user, target);
            batchPixels = pixelsMatch(targetPixels, targetReference, 2);
            batchBound = batchBound && sentinelPresented && batchPresented;
            batchRestored = batchRestored && restoredPresented;
            host.draw_color(host.user, source, 0x80602010u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, cpuSource, 0x80602010u, MEGLER_GFX_BLEND_SRC);
            host.draw_rect(host.user, source, 7, 5, 14, 11, &detail, nullptr);
            cpuHost->draw_rect(cpuHost->user, cpuSource, 7, 5, 14, 11, &detail, nullptr);
            host.draw_color(host.user, target, 0xff203060u, MEGLER_GFX_BLEND_SRC);
            cpuHost->draw_color(cpuHost->user, cpuTarget, 0xff203060u, MEGLER_GFX_BLEND_SRC);
            host.draw_bitmap(host.user, target, &persistentImage, src, dst, &copyPaint);
            host.draw_bitmap(host.user, target, &persistentImage, src, dst, &copyPaint);
            cpuHost->draw_bitmap(cpuHost->user, cpuTarget, &sourceImage, src, dst, &copyPaint);
            cpuHost->draw_bitmap(cpuHost->user, cpuTarget, &sourceImage, src, dst, &copyPaint);
            std::thread writer([&]() {
                host.draw_color(host.user, source, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
                if (host.release_thread)
                    host.release_thread(host.user);
            });
            writer.join();
            host.flush(host.user, target);
            bitmapMatches = pixelsMatch(targetPixels, targetReference, 2);
        }
        if (source) host.canvas_free(host.user, source);
        if (target) host.canvas_free(host.user, target);
        if (cpuSource) cpuHost->canvas_free(cpuHost->user, cpuSource);
        if (cpuTarget) cpuHost->canvas_free(cpuHost->user, cpuTarget);
        host.bitmap_gone(host.user, sourceId);
        if (!expect(copied && matches && bitmapMatches && stateMatches,
                    "offset clipped GPU and persistent bitmap copies preserve GL state and source across a later shared-context write") ||
            !expect(batchBound && batchRestored && batchPixels && readBindingPreserved,
                    "frame batch restores framebuffer bindings and preserves clipped blended cross-context copies"))
            return 1;
    }

    QByteArray gpuPixels(benchStride * benchHeight, char(0));
    void *gpuBenchCanvas = host.canvas_new(host.user, gpuPixels.data(), benchWidth, benchHeight, benchStride);
    if (!expect(gpuBenchCanvas != nullptr, "GPU benchmark canvas allocation")) {
        shareContext.doneCurrent();
        return 1;
    }
    QElapsedTimer gpuTimer;
    gpuTimer.start();
    for (int i = 0; i < iterations; ++i)
        host.draw_round_rect(host.user, gpuBenchCanvas, 8, 8, 312, 472, 48, 48, &paint, nullptr);
    const qint64 gpuSubmitMs = gpuTimer.elapsed();
    QElapsedTimer presentTimer;
    presentTimer.start();
    const bool presentedBench = host.present(host.user, gpuBenchCanvas, 0, 0, benchWidth, benchHeight);
    const qint64 gpuPresentMs = presentTimer.elapsed();
    const bool avoidedCpuCopy = gpuPixels.at((benchHeight / 2) * benchStride + (benchWidth / 2) * 4) == 0;
    std::printf("bench (%d frames, %dx%d): CPU render=%lld ms, CPU frame-copy=%lld ms; GPU draw-submit=%lld ms, GPU present-sync=%lld ms, CPU bytes copied on GPU present=0\n",
                iterations, benchWidth, benchHeight,
                static_cast<long long>(cpuRenderMs), static_cast<long long>(cpuTransferMs),
                static_cast<long long>(gpuSubmitMs), static_cast<long long>(gpuPresentMs));
    if (!expect(presentedBench && avoidedCpuCopy, "GPU rendering/presentation avoids the CPU frame copy")) {
        host.canvas_free(host.user, gpuBenchCanvas);
        shareContext.doneCurrent();
        return 1;
    }
    host.canvas_free(host.user, gpuBenchCanvas);

    PresentedPixels embedded;
    PreviewGpuCanvasHost embeddedGpu;
    if (!expect(embeddedGpu.prepareCpuPresentation(&shareContext, presentPixels, &embedded),
                "prepare offscreen GPU Canvas for pixel IPC") ||
        !expect(!embeddedGpu.prepare(&shareContext, present, release, &presented),
                "cannot switch a prepared Canvas to texture presentation")) {
        shareContext.doneCurrent();
        return 1;
    }
    megler_gfx_host embeddedHost = *mg_gfx_standin();
    embeddedGpu.install(&embeddedHost);
    QByteArray embeddedPixels(stride * height, char(0));
    void *embeddedCanvas = embeddedHost.canvas_new(embeddedHost.user, embeddedPixels.data(), width, height, stride);
    if (!expect(embeddedCanvas != nullptr, "offscreen GPU Canvas allocation")) {
        shareContext.doneCurrent();
        return 1;
    }
    embeddedHost.draw_color(embeddedHost.user, embeddedCanvas, 0xffff0000u, MEGLER_GFX_BLEND_SRC);
    const bool firstPresent = embeddedHost.present(embeddedHost.user, embeddedCanvas, 0, 0, width, height);
    const QByteArray firstFrame = embedded.pixels;
    embeddedHost.draw_color(embeddedHost.user, embeddedCanvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
    const bool secondPresent = embeddedHost.present(embeddedHost.user, embeddedCanvas, 0, 0, width, height);
    const bool framesOk = expect(firstPresent && secondPresent && embedded.calls == 2 &&
                                 isBgra(firstFrame, width, 32, 32, 0, 0, 255, 255) &&
                                 isBgra(embedded.pixels, width, 32, 32, 0, 255, 0, 255),
                                 "offscreen presentation copies stable, correctly ordered pixels");
    embeddedHost.draw_rect(embeddedHost.user, embeddedCanvas, 0, 0, width, height / 2, &paint, nullptr);
    const bool orientationOk = expect(embeddedHost.present(embeddedHost.user, embeddedCanvas, 0, 0, width, height) &&
                                     isBgra(embedded.pixels, width, 32, 8, 0, 0, 255, 255) &&
                                     isBgra(embedded.pixels, width, 32, 56, 0, 255, 0, 255),
                                     "offscreen presentation preserves vertical orientation");
    embedded.accept = false;
    const bool failedPresent = !embeddedHost.present(embeddedHost.user, embeddedCanvas, 0, 0, width, height);
    embeddedHost.flush(embeddedHost.user, embeddedCanvas);
    const bool fallbackOk = expect(failedPresent && isBgra(embeddedPixels, width, 32, 32, 0, 255, 0, 255),
                                   "offscreen presentation failure preserves CPU fallback");
    embeddedHost.canvas_free(embeddedHost.user, embeddedCanvas);
    if (!framesOk || !orientationOk || !fallbackOk) {
        shareContext.doneCurrent();
        return 1;
    }

    {
        std::mutex mutex;
        std::condition_variable changed;
        bool ready = false, finish = false, created = false, unbound = false;
        const int contextsBefore = shareContext.shareGroup()->shares().size();
        int contextsAfter = -1;
        std::thread worker([&]() {
            QByteArray pixels(stride * height, char(0));
            void *canvas = embeddedHost.canvas_new(embeddedHost.user, pixels.data(), width, height, stride);
            if (canvas) {
                embeddedHost.draw_color(embeddedHost.user, canvas, 0xffff0000u, MEGLER_GFX_BLEND_SRC);
                embeddedHost.flush(embeddedHost.user, canvas);
            }
            {
                std::unique_lock<std::mutex> lock(mutex);
                created = canvas != nullptr;
                unbound = !QOpenGLContext::currentContext();
                ready = true;
                changed.notify_one();
                changed.wait(lock, [&]() { return finish; });
            }
            if (canvas) embeddedHost.canvas_free(embeddedHost.user, canvas);
            embeddedHost.release_thread(embeddedHost.user);
        });
        {
            std::unique_lock<std::mutex> lock(mutex);
            changed.wait(lock, [&]() { return ready; });
            contextsAfter = shareContext.shareGroup()->shares().size();
            finish = true;
        }
        changed.notify_one();
        worker.join();
        if (!expect(created && unbound && contextsAfter == contextsBefore,
                    "idle worker releases its offscreen context"))
            return 1;
    }

    {
        std::unique_ptr<PreviewGpuCanvasHost> retiring(new PreviewGpuCanvasHost);
        PresentedPixels retiringFrames;
        if (!expect(retiring->prepareCpuPresentation(&shareContext, presentPixels, &retiringFrames),
                    "prepare worker surface for teardown"))
            return 1;
        megler_gfx_host retiringHost = *mg_gfx_standin();
        retiring->install(&retiringHost);
        QByteArray mainPixels(stride * height, char(0));
        void *mainCanvas = retiringHost.canvas_new(retiringHost.user, mainPixels.data(), width, height, stride);
        std::mutex mutex;
        std::condition_variable changed;
        bool ready = false, finish = false, workerOk = false;
        std::thread worker([&]() {
            QByteArray pixels(stride * height, char(0));
            void *canvas = retiringHost.canvas_new(retiringHost.user, pixels.data(), width, height, stride);
            if (canvas) {
                retiringHost.draw_color(retiringHost.user, canvas, 0xffff0000u, MEGLER_GFX_BLEND_SRC);
                retiringHost.flush(retiringHost.user, canvas);
                retiringHost.canvas_free(retiringHost.user, canvas);
            }
            std::unique_lock<std::mutex> lock(mutex);
            workerOk = canvas && !QOpenGLContext::currentContext();
            ready = true;
            changed.notify_one();
            changed.wait(lock, [&]() { return finish; });
        });
        {
            std::unique_lock<std::mutex> lock(mutex);
            changed.wait(lock, [&]() { return ready; });
        }
        if (mainCanvas) retiringHost.canvas_free(retiringHost.user, mainCanvas);
        retiring.reset();
        {
            std::lock_guard<std::mutex> lock(mutex);
            finish = true;
        }
        changed.notify_one();
        worker.join();
        if (!expect(mainCanvas && workerOk, "destroy the offscreen surface while its idle worker remains alive"))
            return 1;
    }

    {
        PreviewGpuCanvasHost remoteGpu;
        PresentedTexture remote;
        megler_gfx_host remoteHost = *mg_gfx_standin();
        if (!expect(remoteGpu.prepareRemotePresentation(&shareContext, present, release, &remote),
                    "prepare remote texture worker"))
            return 1;
        remoteGpu.install(&remoteHost);
        QByteArray remotePixels(stride * height, char(0));
        void *canvas = remoteHost.canvas_new(remoteHost.user, remotePixels.data(), width, height, stride);
        const bool unboundAfterCall = !QOpenGLContext::currentContext();
        QByteArray videoPixels(16 * 16 * 4, char(0));
        for (int i = 0; i < videoPixels.size(); i += 4) {
            videoPixels[i + 2] = char(0xff);
            videoPixels[i + 3] = char(0xff);
        }
        megler_gfx_image video = {};
        video.pixels = videoPixels.data(); video.width = video.height = 16; video.stride = 64;
        video.id = 0x7ffffff1u;
        const float videoSrc[] = {0, 0, 16, 16}, videoDst[] = {0, 0, 64, 64};
        megler_gfx_paint videoPaint = {};
        videoPaint.color = 0xffffffffu; videoPaint.blend = MEGLER_GFX_BLEND_SRC_OVER;
        videoPaint.flags = MEGLER_GFX_FILTER_BITMAP; videoPaint.filter_mode = -1;
        megler_gfx_host cpu = *mg_gfx_standin();
        QByteArray reference(stride * height, char(0));
        void *cpuCanvas = cpu.canvas_new(cpu.user, reference.data(), width, height, stride);
        if (cpuCanvas) {
            cpu.draw_color(cpu.user, cpuCanvas, 0xff000000u, MEGLER_GFX_BLEND_SRC);
            cpu.draw_bitmap(cpu.user, cpuCanvas, &video, videoSrc, videoDst, &videoPaint);
            cpu.flush(cpu.user, cpuCanvas);
            cpu.canvas_free(cpu.user, cpuCanvas);
        }
        const int beforeVideo = remote.releases;
        if (canvas) {
            remoteHost.draw_color(remoteHost.user, canvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
            mg_java_media_video_draw_begin();
            remoteHost.draw_bitmap(remoteHost.user, canvas, &video, videoSrc, videoDst, &videoPaint);
            mg_java_media_video_draw_end();
            remoteHost.flush(remoteHost.user, canvas);
        }
        const bool scaledMatches = canvas && cpuCanvas && pixelsMatch(remotePixels, reference, 2);
        const float croppedDst[] = {-32, 0, 96, 64};
        cpuCanvas = cpu.canvas_new(cpu.user, reference.data(), width, height, stride);
        if (cpuCanvas && canvas) {
            cpu.draw_color(cpu.user, cpuCanvas, 0xff000000u, MEGLER_GFX_BLEND_SRC);
            cpu.draw_bitmap(cpu.user, cpuCanvas, &video, videoSrc, croppedDst, &videoPaint);
            cpu.flush(cpu.user, cpuCanvas);
            remoteHost.draw_color(remoteHost.user, canvas, 0xff00ff00u, MEGLER_GFX_BLEND_SRC);
            remoteHost.draw_bitmap(remoteHost.user, canvas, &video, videoSrc, croppedDst, &videoPaint);
            remoteHost.flush(remoteHost.user, canvas);
        }
        const bool croppedMatches = cpuCanvas && canvas && pixelsMatch(remotePixels, reference, 2);
        if (cpuCanvas) cpu.canvas_free(cpu.user, cpuCanvas);
        remoteHost.bitmap_gone(remoteHost.user, video.id);
        const bool skippedTemporary = remote.releases == beforeVideo;

        video.id = 0x7ffffff2u;
        void *videoCanvas = remoteHost.canvas_new_bitmap(remoteHost.user, videoPixels.data(), 16, 16, 64, video.id);
        if (videoCanvas && canvas) {
            remoteHost.draw_color(remoteHost.user, videoCanvas, 0xff0000ffu, MEGLER_GFX_BLEND_SRC);
            remoteHost.flush(remoteHost.user, videoCanvas);
            remoteHost.draw_bitmap(remoteHost.user, canvas, &video, videoSrc, videoDst, &videoPaint);
            remoteHost.flush(remoteHost.user, canvas);
        }
        const bool scaledGpuSourceMatches = videoCanvas && canvas &&
            isBgra(remotePixels, width, 32, 32, 255, 0, 0, 255);
        if (videoCanvas) remoteHost.canvas_free(remoteHost.user, videoCanvas);
        remoteHost.bitmap_gone(remoteHost.user, video.id);
        const bool canRelease = remoteHost.release_thread != nullptr;
        if (canRelease) remoteHost.release_thread(remoteHost.user);
        const bool unbound = !QOpenGLContext::currentContext();
        if (canvas) remoteHost.canvas_free(remoteHost.user, canvas);
        if (!expect(scaledMatches && croppedMatches && skippedTemporary && scaledGpuSourceMatches,
                    "scaled offscreen bitmap skips the impossible GPU copy and preserves CPU and GPU sources") ||
            !expect(canvas && unboundAfterCall && canRelease && unbound,
                    "remote worker leaves the offscreen surface unbound and releases its context"))
            return 1;
    }

    shareContext.doneCurrent();
    std::puts("GPU Canvas checks passed");
    return 0;
}
