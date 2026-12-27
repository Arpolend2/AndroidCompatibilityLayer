#include "preview_gpu.h"
#include "preview_gpu_order.h"
#include "preview_gpu_snapshot.h"
#include "native_scene_timings.h"
#include "store_worker_teardown.h"

#include <QElapsedTimer>
#include <QByteArray>
#include <QMetaObject>
#include <QMutexLocker>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QQuickWindow>
#include <QSGSimpleRectNode>
#include <QSGSimpleTextureNode>
#include <QSGTexture>

#include <climits>

namespace {
const int LayerCount = 8;
const int MaximumCaptureDimension = 4096;
const qint64 MaximumCaptureBytes = 32 * 1024 * 1024;

struct GpuRoot : QSGNode {
    QSGSimpleRectNode *background = new QSGSimpleRectNode;
    QSGClipNode *clip = new QSGClipNode;
    QSGTexture *native = nullptr;
    quint64 nativeChannel = 0;
    quint64 nativeGeneration = 0;
    QSGTexture *views = nullptr;
    QSGTexture *canvas = nullptr;
    QSGTexture *heldCanvas = nullptr;
    QPointer<QOpenGLContext> canvasContext;
    QPointer<QOpenGLContext> heldCanvasContext;
    QSGTexture *layers[LayerCount] = {};
    QSGTexture *opaque[LayerCount] = {};
    quint64 viewsRevision = 0;
    quint64 canvasRevision = 0;
    quint64 heldCanvasRevision = 0;
    quint64 layerGeneration[LayerCount] = {};
    bool java = false;

    GpuRoot()
    {
        background->setColor(Qt::black);
        appendChildNode(background);
        clip->setIsRectangular(true);
        clip->setGeometry(new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 4));
        clip->setFlag(QSGNode::OwnsGeometry);
        appendChildNode(clip);
    }

    ~GpuRoot() override
    {
        delete clip;
        delete background;
        delete native;
        delete views;
        delete canvas;
        delete heldCanvas;
        for (int i = 0; i < LayerCount; ++i) {
            delete layers[i];
            delete opaque[i];
        }
    }
};

void clearChildren(QSGNode *node)
{
    while (node->firstChild()) delete node->firstChild();
}

QSGTexture *importFrame(QQuickWindow *window, const AuroraEglFrame &frame, bool opaque)
{
    const GLuint texture = aurora_egl_frame_import(&frame);
    if (!texture) return nullptr;
    QQuickWindow::CreateTextureOptions options(QQuickWindow::TextureOwnsGLTexture);
    options |= opaque ? QQuickWindow::TextureIsOpaque : QQuickWindow::TextureHasAlphaChannel;
    QSGTexture *result = window->createTextureFromId(texture, QSize(frame.width, frame.height), options);
    if (!result) glDeleteTextures(1, &texture);
    return result;
}

void addTexture(QSGNode *parent, QSGTexture *texture, const QRectF &rect, bool flip, bool linear = false)
{
    if (!texture || rect.isEmpty()) return;
    QSGSimpleTextureNode *node = new QSGSimpleTextureNode;
    node->setTexture(texture);
    node->setRect(rect);
    node->setFiltering(linear ? QSGTexture::Linear : QSGTexture::Nearest);
    if (flip) node->setTextureCoordinatesTransform(QSGSimpleTextureNode::MirrorVertically);
    parent->appendChildNode(node);
}

QImage readComposedFrame(QQuickWindow *window, QString *failure)
{
    QOpenGLContext *context = QOpenGLContext::currentContext();
    if (!window || !context || !context->isOpenGLES()) {
        if (failure) *failure = QStringLiteral("Qt did not provide a current GLES context after composition");
        return QImage();
    }
    QSize size = window->renderTargetSize();
    if (size.isEmpty())
        size = window->size() * window->devicePixelRatio();
    if (size.width() <= 0 || size.height() <= 0 ||
        size.width() > MaximumCaptureDimension || size.height() > MaximumCaptureDimension) {
        if (failure) *failure = QStringLiteral("composed frame is empty or exceeds the diagnostic size limit");
        return QImage();
    }
    const qint64 bytes = static_cast<qint64>(size.width()) * size.height() * 4;
    if (bytes <= 0 || bytes > MaximumCaptureBytes) {
        if (failure) *failure = QStringLiteral("composed frame is empty or exceeds the diagnostic size limit");
        return QImage();
    }

    QByteArray rgba(static_cast<int>(bytes), char(0));
    QOpenGLFunctions *gl = context->functions();
    GLint previousFramebuffer = 0;
    GLint previousPackAlignment = 4;
    gl->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFramebuffer);
    gl->glGetIntegerv(GL_PACK_ALIGNMENT, &previousPackAlignment);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, window->renderTargetId());
    if (previousPackAlignment != 4)
        gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl->glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    const GLenum error = gl->glGetError();
    gl->glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFramebuffer));
    if (previousPackAlignment != 4)
        gl->glPixelStorei(GL_PACK_ALIGNMENT, previousPackAlignment);
    if (error != GL_NO_ERROR) {
        if (failure)
            *failure = QStringLiteral("composed-frame glReadPixels failed (OpenGL error 0x%1)")
                           .arg(static_cast<unsigned int>(error), 4, 16, QLatin1Char('0'));
        return QImage();
    }
    const QImage bottomUp(reinterpret_cast<const uchar *>(rgba.constData()), size.width(), size.height(),
                          size.width() * 4, QImage::Format_RGBA8888);
    QImage result = bottomUp.mirrored(false, true).copy();
    if (result.isNull() && failure)
        *failure = QStringLiteral("could not allocate the composed-frame image");
    return result;
}
}

PreviewGpuState::~PreviewGpuState()
{
    if (traceTeardown) traceStoreWorkerTeardown("releasing GPU frame state");
    dmaBufFrame.close();
    aurora_egl_capture_context_release(&captureContext);
    aurora_egl_frame_release(&frame);
    aurora_egl_frame_release(&opaqueFrame);
    if (traceTeardown) traceStoreWorkerTeardown("GPU frame release complete");
}

QString PreviewGpuState::lastFailure() const
{
    QMutexLocker lock(&mutex);
    return failureReason;
}

QVector<PreviewGpuState::SceneLayer> PreviewGpuState::sceneLayers() const
{
    QMutexLocker lock(&mutex);
    QVector<SceneLayer> result;
    result.reserve(LayerCount);
    for (int i = 0; i < LayerCount; ++i) {
        SceneLayer layer;
        layer.rect = layers[i].rect;
        layer.flags = layers[i].flags;
        layer.surfaceSequence = layers[i].surfaceSequence;
        layer.frame = layers[i].sceneFrame;
        layer.opaqueFrame = layers[i].sceneOpaqueFrame;
        result.append(layer);
    }
    return result;
}

int PreviewGpuState::submitScene(EGLDisplay display, EGLSurface surface, int width, int height, int layer,
                                 quint64 surfaceSequence)
{
    quint64 currentGeneration;
    quint64 layerGeneration;
    {
        QMutexLocker lock(&mutex);
        if (layer < 0 || layer >= LayerCount) {
            failureReason = QStringLiteral("invalid SurfaceView layer index");
            return 0;
        }
        currentGeneration = generation;
        layerGeneration = layers[layer].generation;
        if (frameCaptureRequested) {
            frameCaptureRequested = false;
            frameCaptureCompleted = true;
            frameCaptureFailure = QStringLiteral("frame-pair capture is unavailable for native scene SurfaceView");
        }
    }
    AuroraEglFrame captured = {}, opaque = {};
    char failure[160] = {};
    AuroraEglFrameResult result;
    QElapsedTimer transportTimer;
    transportTimer.start();
    QMutexLocker captureLock(&captureMutex);
    result = aurora_egl_frame_capture_cached(&captureContext, display, surface, width, height,
                                              0, &captured, failure, sizeof(failure));
    if (result == AURORA_EGL_FRAME_READY)
        result = aurora_egl_frame_capture_cached(&captureContext, display, surface, width, height,
                                                  1, &opaque, failure, sizeof(failure));
    NativeSceneTimings::instance().transportFinished(transportTimer.nsecsElapsed(),
        result == AURORA_EGL_FRAME_READY ? quint64(width) * height * 8 : 0,
        result == AURORA_EGL_FRAME_READY);
    if (result != AURORA_EGL_FRAME_READY) {
        aurora_egl_frame_release(&captured);
        aurora_egl_frame_release(&opaque);
        QMutexLocker lock(&mutex);
        failureReason = failure[0] ? QString::fromLatin1(failure)
                                   : QStringLiteral("SurfaceView EGL capture failed");
        return result == AURORA_EGL_FRAME_CONTEXT_LOST ? -1 : 0;
    }
    PreviewSceneEglFramePtr frame = std::make_shared<PreviewSceneEglFrame>();
    PreviewSceneEglFramePtr opaqueFrame = std::make_shared<PreviewSceneEglFrame>();
    frame->frame = captured;
    opaqueFrame->frame = opaque;
    QMutexLocker lock(&mutex);
    if (generation != currentGeneration || layers[layer].generation != layerGeneration) {
        // A placement or reset raced the capture: drop only this frame, the layer keeps composing.
        failureReason = QStringLiteral("SurfaceView frame became stale before publication");
        return SceneFrameDropped;
    }
    layers[layer].sceneFrame = frame;
    layers[layer].sceneOpaqueFrame = opaqueFrame;
    layers[layer].surfaceSequence = surfaceSequence;
    failureReason.clear();
    return 1;
}

bool PreviewGpuState::canCaptureSingleCanvas() const
{
    return backCaptureStatus() == BackCaptureReady;
}

bool PreviewGpuState::canCaptureRemoteCanvas() const
{
    QMutexLocker lock(&mutex);
    if (!active || !nativeFrame || !dmaBufCanvas || canvasPending || pending || dmaBufPending || java)
        return false;
    for (int i = 0; i < LayerCount; ++i)
        if (!layers[i].rect.isEmpty()) return false;
    return true;
}

PreviewGpuState::BackCaptureStatus PreviewGpuState::backCaptureStatus() const
{
    QMutexLocker lock(&mutex);
    if (canvasPending || pending || dmaBufPending) return BackCapturePending;
    if (nativeFrame) return BackCaptureLayers;
    for (int i = 0; i < LayerCount; ++i)
        if (!layers[i].rect.isEmpty()) return BackCaptureLayers;
    if (!active || !canvasMode || !canvasAccepted) return BackCaptureNoCanvas;
    return BackCaptureReady;
}

bool PreviewGpuState::holdCanvasFrame()
{
    QMutexLocker lock(&mutex);
    if (!active || !canvasMode || !canvasNodeTexture ||
        nativeFrame || dmaBufCanvas || java)
        return false;
    for (int i = 0; i < LayerCount; ++i)
        if (!layers[i].rect.isEmpty()) return false;
    canvasFrameHold = true;
    return true;
}

void PreviewGpuState::releaseCanvasFrameHold()
{
    QMutexLocker lock(&mutex);
    canvasFrameHold = false;
}

bool PreviewGpuState::canvasFrameHeld() const
{
    QMutexLocker lock(&mutex);
    return canvasFrameHold;
}

bool PreviewGpuState::requestFramePairCapture(quint64 sequence)
{
    if (!sequence) return false;
    QMutexLocker lock(&mutex);
    if (frameCaptureRequested || frameCaptureActive || frameCaptureCompleted)
        return false;
    frameCaptureSequence = sequence;
    frameCaptureAt = QDateTime();
    frameCaptureBefore = QImage();
    frameCaptureAfter = QImage();
    frameCaptureFailure.clear();
    frameCaptureRequested = true;
    return true;
}

bool PreviewGpuState::framePairCaptureReady() const
{
    QMutexLocker lock(&mutex);
    return frameCaptureCompleted;
}

bool PreviewGpuState::takeFramePairCapture(PreviewGpuFrameCapture *capture)
{
    if (!capture) return false;
    QMutexLocker lock(&mutex);
    if (!frameCaptureCompleted) return false;
    capture->sequence = frameCaptureSequence;
    capture->capturedAt = frameCaptureAt;
    capture->beforeTransfer = frameCaptureBefore;
    capture->composedAfter = frameCaptureAfter;
    capture->failure = frameCaptureFailure;
    frameCaptureRequested = false;
    frameCaptureActive = false;
    frameCaptureAwaitingRender = false;
    frameCaptureCompleted = false;
    frameCaptureSequence = 0;
    frameCaptureAt = QDateTime();
    frameCaptureBefore = QImage();
    frameCaptureAfter = QImage();
    frameCaptureFailure.clear();
    return true;
}

void PreviewGpuState::cancelFramePairCapture(quint64 sequence, const QString &reason)
{
    QMutexLocker lock(&mutex);
    if (sequence == 0 || frameCaptureSequence != sequence) return;
    if (frameCaptureRequested && !frameCaptureActive) {
        frameCaptureRequested = false;
        frameCaptureCompleted = false;
        frameCaptureSequence = 0;
        frameCaptureAt = QDateTime();
        frameCaptureBefore = QImage();
        frameCaptureAfter = QImage();
        frameCaptureFailure.clear();
        return;
    }
    if (frameCaptureCompleted) return;
    frameCaptureRequested = false;
    frameCaptureActive = false;
    frameCaptureAwaitingRender = false;
    frameCaptureCompleted = true;
    frameCaptureFailure = reason;
    frameCaptureBefore = QImage();
    frameCaptureAfter = QImage();
    finished.wakeAll();
}

bool PreviewGpuState::submitDmaBuf(AuroraDmaBufFrame &&incoming, QObject *notifier,
                                   const std::function<void(quint64, bool)> &completion)
{
    QMutexLocker lock(&mutex);
    if (dmaBufOwnerRequired && (!dmaBufOwnerChannel ||
        incoming.channel != dmaBufOwnerChannel || incoming.generation != dmaBufOwnerGeneration)) {
        failureReason = QStringLiteral("DMA-BUF frame belongs to a different sign-in session");
        return false;
    }
    if (dmaBufPending || incoming.id == 0 || !notifier || !completion) {
        failureReason = QStringLiteral("another DMA-BUF frame is still pending");
        return false;
    }
    dmaBufFrame = std::move(incoming);
    dmaBufCompletion = completion;
    dmaBufPending = true;
    if (!QMetaObject::invokeMethod(notifier, "requestGpuFrame", Qt::QueuedConnection)) {
        dmaBufFrame.close();
        dmaBufPending = false;
        dmaBufCompletion = {};
        active = nativeFrame || java || canvasMode;
        failureReason = QStringLiteral("could not schedule a Qt DMA-BUF import");
        return false;
    }
    return true;
}

void PreviewGpuState::setDmaBufOwner(quint64 channel, quint64 generation)
{
    QMutexLocker lock(&mutex);
    if (!channel || !generation) channel = generation = 0;
    if (!dmaBufOwnerRequired || channel != dmaBufOwnerChannel || generation != dmaBufOwnerGeneration) {
        clearLocked();
        dmaBufOwnerRequired = true;
        dmaBufOwnerChannel = channel;
        dmaBufOwnerGeneration = generation;
    }
}

EGLDisplay PreviewGpuState::qtDisplay() const
{
    QMutexLocker lock(&mutex);
    return consumerDisplay;
}

QOpenGLContext *PreviewGpuState::qtContext() const
{
    QMutexLocker lock(&mutex);
    return consumerContext.data();
}

bool PreviewGpuState::presentCanvas(uint32_t texture, int width, int height, QObject *notifier)
{
    if (!texture || width <= 0 || height <= 0)
        return false;
    QMutexLocker lock(&mutex);
    if (!consumerContext || !consumerContext->isValid())
        return false;
    const quint64 currentGeneration = generation;
    QElapsedTimer timer;
    timer.start();
    while (canvasPending || canvasCompleted < canvasRevision) {
        const qint64 elapsed = timer.elapsed();
        if (elapsed >= 1000)
            return false;
        finished.wait(&mutex, static_cast<unsigned long>(1000 - elapsed));
    }
    if (generation != currentGeneration || !consumerContext || !consumerContext->isValid())
        return false;
    canvasTexture = texture;
    canvasSize = QSize(width, height);
    canvasMode = true;
    nativeFrame = false;
    dmaBufCanvas = false;
    canvasPending = true;
    canvasAccepted = false;
    active = true;
    const quint64 revision = ++canvasRevision;
    if (!QMetaObject::invokeMethod(notifier, "requestGpuFrame", Qt::QueuedConnection)) {
        canvasPending = false;
        canvasAccepted = false;
        canvasCompleted = revision;
        canvasMode = false;
        canvasTexture = 0;
        canvasSize = QSize();
        finished.wakeAll();
        return false;
    }
    while (canvasCompleted < revision && generation == currentGeneration) {
        const qint64 elapsed = timer.elapsed();
        if (elapsed >= 1000)
            break;
        finished.wait(&mutex, static_cast<unsigned long>(1000 - elapsed));
    }
    if (generation == currentGeneration && canvasCompleted < revision && canvasPending) {
        canvasPending = false;
        canvasAccepted = false;
        canvasCompleted = revision;
        canvasMode = false;
        canvasTexture = 0;
        canvasSize = QSize();
        failureReason = QStringLiteral("Qt scene graph did not consume the Canvas frame before timeout");
        finished.wakeAll();
    }
    return generation == currentGeneration && canvasCompleted >= revision && canvasAccepted;
}

bool PreviewGpuState::releaseCanvasTexture(uint32_t texture, QObject *notifier,
                                          const std::function<void()> &beforeRelease)
{
    QMutexLocker lock(&mutex);
    if (!texture || (texture != canvasTexture && texture != canvasNodeTexture))
        return true;
    if (beforeRelease) beforeRelease();
    canvasTexture = 0;
    canvasSize = QSize();
    canvasMode = false;
    canvasPending = true;
    canvasAccepted = false;
    active = java || nativeFrame;
    const quint64 currentGeneration = generation;
    const quint64 revision = ++canvasRevision;
    if (!QMetaObject::invokeMethod(notifier, "requestGpuFrame", Qt::QueuedConnection)) {
        canvasPending = false;
        canvasCompleted = revision;
        finished.wakeAll();
        return false;
    }
    QElapsedTimer timer;
    timer.start();
    while (canvasCompleted < revision && generation == currentGeneration) {
        const qint64 elapsed = timer.elapsed();
        if (elapsed >= 1000)
            break;
        finished.wait(&mutex, static_cast<unsigned long>(1000 - elapsed));
    }
    return generation == currentGeneration && canvasCompleted >= revision && canvasAccepted;
}

int PreviewGpuState::submit(EGLDisplay display, EGLSurface surface, int width, int height, QObject *notifier, int layer)
{
    quint64 currentGeneration, layerGeneration = 0;
    bool captureThisFrame = false;
    if (layer < -1 || layer >= LayerCount) {
        QMutexLocker lock(&mutex);
        failureReason = QStringLiteral("invalid GPU layer index");
        return 0;
    }
    {
        QMutexLocker lock(&mutex);
        failureReason.clear();
        QElapsedTimer timer;
        timer.start();
        while (busy && consumerDisplay == display) {
            const qint64 elapsed = timer.elapsed();
            if (elapsed >= 1000) {
                failureReason = QStringLiteral("timed out waiting for the previous GPU frame");
                return 0;
            }
            finished.wait(&mutex, static_cast<unsigned long>(1000 - elapsed));
        }
        if (consumerDisplay != display) {
            failureReason = consumerDisplay == EGL_NO_DISPLAY
                ? QStringLiteral("Qt scene graph has no current GLES EGL display")
                : QStringLiteral("Qt and Android use different EGL displays");
            return 0;
        }
        busy = true;
        currentGeneration = generation;
        if (layer >= 0) layerGeneration = layers[layer].generation;
        captureThisFrame = frameCaptureRequested;
        if (captureThisFrame) {
            frameCaptureRequested = false;
            frameCaptureActive = true;
            frameCaptureAwaitingRender = false;
            frameCaptureCompleted = false;
            frameCaptureAt = QDateTime::currentDateTimeUtc();
            frameCaptureBefore = QImage();
            frameCaptureAfter = QImage();
            frameCaptureFailure.clear();
        }
    }
    AuroraEglFrame captured = {}, capturedOpaque = {};
    char transferFailure[160] = {};
    char readbackFailure[160] = {};
    QByteArray rgba;
    QImage capturedBefore;
    QString captureError;
    AuroraEglFrameResult result;
    QMutexLocker captureLock(&captureMutex);
    QElapsedTimer transportTimer;
    transportTimer.start();
    const bool captureDimensionsValid = width > 0 && height > 0 &&
        width <= MaximumCaptureDimension && height <= MaximumCaptureDimension &&
        static_cast<qint64>(width) * height * 4 <= MaximumCaptureBytes;
    if (captureThisFrame && captureDimensionsValid) {
        rgba.resize(width * height * 4);
        result = aurora_egl_frame_capture_with_readback(display, surface, width, height, layer < 0,
                                                        &captured, rgba.data(), static_cast<size_t>(rgba.size()),
                                                        readbackFailure, sizeof(readbackFailure));
        if (result == AURORA_EGL_FRAME_READY) {
            const QImage bottomUp(reinterpret_cast<const uchar *>(rgba.constData()), width, height, width * 4,
                                  QImage::Format_RGBA8888);
            capturedBefore = bottomUp.mirrored(false, true).copy();
            if (capturedBefore.isNull())
                captureError = QStringLiteral("could not allocate the pre-transfer GL frame");
        } else {
            captureError = QString::fromLatin1(readbackFailure[0] ? readbackFailure : "source GL readback failed");
            if (result != AURORA_EGL_FRAME_CONTEXT_LOST)
                result = aurora_egl_frame_capture_cached(&captureContext, display, surface, width, height, layer < 0, &captured,
                                                  transferFailure, sizeof(transferFailure));
        }
    } else {
        if (captureThisFrame)
            captureError = QStringLiteral("GL frame is empty or exceeds the diagnostic size limit");
        result = aurora_egl_frame_capture_cached(&captureContext, display, surface, width, height, layer < 0, &captured,
                                          transferFailure, sizeof(transferFailure));
    }
    if (result == AURORA_EGL_FRAME_READY && layer >= 0)
        result = aurora_egl_frame_capture_cached(&captureContext, display, surface, width, height, 1, &capturedOpaque,
                                          transferFailure, sizeof(transferFailure));
    NativeSceneTimings::instance().transportFinished(transportTimer.nsecsElapsed(),
        result == AURORA_EGL_FRAME_READY ? quint64(width) * height * 4 * (layer >= 0 ? 2 : 1) : 0,
        result == AURORA_EGL_FRAME_READY);
    captureLock.unlock();
    if (result != AURORA_EGL_FRAME_READY) {
        aurora_egl_frame_release(&captured);
        aurora_egl_frame_release(&capturedOpaque);
        QMutexLocker lock(&mutex);
        busy = false;
        failureReason = transferFailure[0]
            ? QString::fromLatin1(transferFailure)
            : result == AURORA_EGL_FRAME_CONTEXT_LOST
                ? QStringLiteral("system EGL context was lost while capturing a frame")
                : QStringLiteral("native EGL frame capture was rejected");
        if (captureThisFrame) {
            frameCaptureActive = false;
            frameCaptureAwaitingRender = false;
            frameCaptureCompleted = true;
            frameCaptureFailure = captureError.isEmpty() ? failureReason : captureError;
        }
        finished.wakeAll();
        return result == AURORA_EGL_FRAME_CONTEXT_LOST ? -1 : 0;
    }
    QMutexLocker lock(&mutex);
    if (consumerDisplay != display || generation != currentGeneration ||
        (layer >= 0 && layerGeneration != layers[layer].generation)) {
        aurora_egl_frame_release(&captured);
        aurora_egl_frame_release(&capturedOpaque);
        busy = false;
        failureReason = QStringLiteral("GPU frame became stale before Qt consumed it");
        if (captureThisFrame) {
            frameCaptureActive = false;
            frameCaptureAwaitingRender = false;
            frameCaptureCompleted = true;
            frameCaptureFailure = QStringLiteral("GL frame became stale before Qt consumed it");
        }
        finished.wakeAll();
        return 0;
    }
    frame = captured;
    opaqueFrame = capturedOpaque;
    pendingLayer = layer;
    if (layer >= 0) {
        java = true;
    } else {
        nativeFrame = false;
        dmaBufCanvas = false;
        java = false;
        canvasMode = false;
        canvasTexture = 0;
        canvasSize = QSize();
    }
    pendingLayerGeneration = layerGeneration;
    pending = true;
    done = accepted = false;
    if (captureThisFrame) {
        frameCaptureBefore = capturedBefore;
        frameCaptureFailure = captureError;
        if (!captureError.isEmpty()) {
            frameCaptureActive = false;
            frameCaptureCompleted = true;
        }
    }
    if (!QMetaObject::invokeMethod(notifier, "requestGpuFrame", Qt::QueuedConnection)) {
        aurora_egl_frame_release(&frame);
        aurora_egl_frame_release(&opaqueFrame);
        failureReason = QStringLiteral("could not schedule a Qt scene graph update");
        pending = busy = false;
        if (captureThisFrame && !frameCaptureCompleted) {
            frameCaptureActive = false;
            frameCaptureCompleted = true;
            frameCaptureFailure = failureReason;
        }
        finished.wakeAll();
        return 0;
    }
    QElapsedTimer timer;
    timer.start();
    while (!done) {
        const qint64 elapsed = timer.elapsed();
        if (elapsed >= 1000) break;
        finished.wait(&mutex, static_cast<unsigned long>(1000 - elapsed));
    }
    if (!done) {
        aurora_egl_frame_release(&frame);
        aurora_egl_frame_release(&opaqueFrame);
        failureReason = QStringLiteral("Qt scene graph did not consume the GPU frame before timeout");
        pending = active = busy = false;
        if (captureThisFrame && !frameCaptureCompleted) {
            frameCaptureActive = false;
            frameCaptureAwaitingRender = false;
            frameCaptureCompleted = true;
            frameCaptureFailure = failureReason;
        }
        finished.wakeAll();
        return 0;
    }
    if (!accepted && failureReason.isEmpty())
        failureReason = QStringLiteral("Qt scene graph rejected the GPU frame");
    if (captureThisFrame && !frameCaptureCompleted) {
        QElapsedTimer captureTimer;
        captureTimer.start();
        while (!frameCaptureCompleted) {
            const qint64 elapsed = captureTimer.elapsed();
            if (elapsed >= 1000) break;
            finished.wait(&mutex, static_cast<unsigned long>(1000 - elapsed));
        }
        if (!frameCaptureCompleted) {
            frameCaptureActive = false;
            frameCaptureAwaitingRender = false;
            frameCaptureCompleted = true;
            frameCaptureFailure = QStringLiteral("Qt did not finish the composed-frame readback before timeout");
        }
    }
    busy = false;
    finished.wakeAll();
    return accepted ? 1 : 0;
}

bool PreviewGpuState::setViews(const void *pixels, int width, int height, int stride, QObject *notifier)
{
    if (!pixels || width <= 0 || height <= 0 || width > INT_MAX / 4 || stride < width * 4) return false;
    QImage copy = QImage(static_cast<const uchar *>(pixels), width, height, stride, QImage::Format_ARGB32_Premultiplied).copy();
    if (copy.isNull()) return false;
    QMutexLocker lock(&mutex);
    if (consumerDisplay == EGL_NO_DISPLAY) return false;
    const quint64 currentGeneration = generation;
    canvasMode = false;
    views = copy;
    ++viewsRevision;
    const quint64 revision = viewsRevision;
    java = active = true;
    if (!QMetaObject::invokeMethod(notifier, "requestGpuFrame", Qt::QueuedConnection)) return false;
    QElapsedTimer timer;
    timer.start();
    while (viewsCompleted < revision && generation == currentGeneration) {
        const qint64 elapsed = timer.elapsed();
        if (elapsed >= 1000) break;
        finished.wait(&mutex, static_cast<unsigned long>(1000 - elapsed));
    }
    return generation == currentGeneration && viewsCompleted >= revision && viewsAccepted;
}

void PreviewGpuState::place(int layer, int x, int y, int width, int height, int flags, QObject *notifier)
{
    if (layer < 0 || layer >= LayerCount) return;
    QMutexLocker lock(&mutex);
    Layer &l = layers[layer];
    if (width <= 0 || height <= 0) {
        l.rect = QRect();
        ++l.generation;
        l.sceneFrame.reset();
        l.sceneOpaqueFrame.reset();
        l.surfaceSequence = 0;
    } else {
        l.rect = QRect(x, y, width, height);
    }
    l.flags = flags;
    if (!QMetaObject::invokeMethod(notifier, "requestGpuFrame", Qt::QueuedConnection))
        qWarning("GPU layer update could not be scheduled");
}

void PreviewGpuState::clear()
{
    QMutexLocker lock(&mutex);
    clearLocked();
}

void PreviewGpuState::clearLocked()
{
    ++generation;
    active = java = false;
    nativeFrame = false;
    dmaBufCanvas = false;
    canvasFrameHold = false;
    const bool hadCanvas = canvasTexture || canvasNodeTexture || canvasPending;
    canvasMode = false;
    canvasPending = hadCanvas;
    canvasAccepted = false;
    canvasTexture = 0;
    canvasSize = QSize();
    if (hadCanvas)
        ++canvasRevision;
    else
        canvasCompleted = canvasRevision;
    views = QImage();
    ++viewsRevision;
    viewsAccepted = false;
    for (int i = 0; i < LayerCount; ++i) {
        layers[i].rect = QRect();
        ++layers[i].generation;
        layers[i].sceneFrame.reset();
        layers[i].sceneOpaqueFrame.reset();
        layers[i].surfaceSequence = 0;
    }
    if (pending) {
        aurora_egl_frame_release(&frame);
        aurora_egl_frame_release(&opaqueFrame);
        pending = false;
        done = true;
        accepted = false;
    }
    if (dmaBufPending) {
        const quint64 id = dmaBufFrame.id;
        dmaBufFrame.close();
        dmaBufPending = false;
        const std::function<void(quint64, bool)> completion = dmaBufCompletion;
        dmaBufCompletion = {};
        if (completion) completion(id, false);
    }
    if (frameCaptureRequested || frameCaptureActive || frameCaptureAwaitingRender) {
        frameCaptureRequested = false;
        frameCaptureActive = false;
        frameCaptureAwaitingRender = false;
        frameCaptureCompleted = true;
        frameCaptureBefore = QImage();
        frameCaptureAfter = QImage();
        frameCaptureFailure = QStringLiteral("GPU frame capture was interrupted by a preview reset");
    }
    finished.wakeAll();
}

void PreviewGpuState::invalidate()
{
    QMutexLocker lock(&mutex);
    clearLocked();
    canvasTexture = canvasNodeTexture = 0;
    canvasPending = false;
    canvasCompleted = canvasRevision;
    consumerDisplay = EGL_NO_DISPLAY;
    consumerContext = nullptr;
}

void PreviewGpuState::invalidateSceneConsumer()
{
    QMutexLocker lock(&mutex);
    // Native scene EGLImages belong to the producer, not the attaching Qt window.
    consumerDisplay = EGL_NO_DISPLAY;
    consumerContext = nullptr;
}

PreviewGpuItem::PreviewGpuItem(const std::shared_ptr<PreviewGpuState> &state, QQuickItem *parent,
                               bool contextOnly)
    : QQuickItem(parent), m_state(state), m_contextOnly(contextOnly)
{
    setFlag(ItemHasContents, true);
    setAcceptedMouseButtons(Qt::NoButton);
    auto watchWindow = [this](QQuickWindow *window) {
        disconnect(m_invalidation);
        disconnect(m_afterRendering);
        if (m_contextOnly) m_state->invalidateSceneConsumer();
        else m_state->invalidate();
        if (window) {
            std::shared_ptr<PreviewGpuState> state = m_state;
            const bool contextOnly = m_contextOnly;
            m_invalidation = connect(window, &QQuickWindow::sceneGraphInvalidated, this,
                                     [state, contextOnly]() {
                                         if (contextOnly) state->invalidateSceneConsumer();
                                         else state->invalidate();
                                     }, Qt::DirectConnection);
            m_afterRendering = connect(window, &QQuickWindow::afterRendering, this, [state, window]() {
                QMutexLocker lock(&state->mutex);
                if (!state->frameCaptureAwaitingRender) return;
                state->frameCaptureAwaitingRender = false;
                QString failure;
                state->frameCaptureAfter = readComposedFrame(window, &failure);
                state->frameCaptureFailure = failure;
                state->frameCaptureActive = false;
                state->frameCaptureCompleted = true;
                state->finished.wakeAll();
            }, Qt::DirectConnection);
        }
    };
    connect(this, &QQuickItem::windowChanged, this, watchWindow);
    watchWindow(window());
}

PreviewGpuItem::~PreviewGpuItem()
{
    if (m_contextOnly) m_state->invalidateSceneConsumer();
    else m_state->invalidate();
}

QSGNode *PreviewGpuItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    QMutexLocker lock(&m_state->mutex);
    auto failCapture = [this](const QString &reason) {
        if (!m_state->frameCaptureActive) return;
        m_state->frameCaptureActive = false;
        m_state->frameCaptureAwaitingRender = false;
        m_state->frameCaptureCompleted = true;
        m_state->frameCaptureFailure = reason;
        m_state->finished.wakeAll();
    };
    QOpenGLContext *context = QOpenGLContext::currentContext();
    m_state->consumerContext = context && context->isOpenGLES() ? context : nullptr;
    m_state->consumerDisplay = context && context->isOpenGLES() ? eglGetCurrentDisplay() : EGL_NO_DISPLAY;
    if (m_contextOnly) {
        delete oldNode;
        return nullptr;
    }
    GpuRoot *root = static_cast<GpuRoot *>(oldNode);
    if (!root) root = new GpuRoot;
    if (!m_state->canvasFrameHold && root->heldCanvas) {
        delete root->canvas;
        root->canvas = root->heldCanvas;
        root->canvasContext = root->heldCanvasContext;
        root->canvasRevision = root->heldCanvasRevision;
        root->heldCanvas = nullptr;
        root->heldCanvasContext = nullptr;
        root->heldCanvasRevision = 0;
    }
    clearChildren(root->clip);
    if (m_state->pending) {
        const int layer = m_state->pendingLayer;
        const bool current = layer < 0 || m_state->pendingLayerGeneration == m_state->layers[layer].generation;
        QSGTexture *first = nullptr, *second = nullptr;
        if (current && !window()) {
            m_state->failureReason = QStringLiteral("Qt scene graph window is unavailable");
        } else if (current && m_state->consumerDisplay != m_state->frame.display) {
            m_state->failureReason = QStringLiteral("Qt EGL display changed before frame import");
        } else if (current) {
            first = importFrame(window(), m_state->frame, layer < 0);
            if (!first) {
                m_state->failureReason = QStringLiteral("Qt could not import the EGLImage or wait on its GPU fence");
            } else if (layer >= 0) {
                second = importFrame(window(), m_state->opaqueFrame, true);
                if (!second)
                    m_state->failureReason = QStringLiteral("Qt could not import the opaque SurfaceView EGLImage");
            }
        }
        bool ok = !current || (first && (layer < 0 || second));
        if (ok && current) {
            m_state->failureReason.clear();
            if (layer < 0) {
                delete root->native;
                root->native = first;
                m_state->java = false;
                m_state->nativeFrame = true;
                m_state->dmaBufCanvas = false;
            } else {
                delete root->layers[layer];
                delete root->opaque[layer];
                root->layers[layer] = first;
                root->opaque[layer] = second;
                root->layerGeneration[layer] = m_state->pendingLayerGeneration;
            }
        } else {
            delete first;
            delete second;
        }
        if (!current)
            failCapture(QStringLiteral("GL layer changed before the captured frame could be composed"));
        else if (!ok)
            failCapture(m_state->failureReason);
        aurora_egl_frame_release(&m_state->frame);
        aurora_egl_frame_release(&m_state->opaqueFrame);
        m_state->accepted = ok;
        m_state->active = ok;
        m_state->pending = false;
        m_state->done = true;
        m_state->finished.wakeAll();
    }
    if (m_state->dmaBufPending) {
        const quint64 id = m_state->dmaBufFrame.id;
        const bool probeOnly = m_state->dmaBufFrame.probeOnly;
        const quint64 channel = m_state->dmaBufFrame.channel;
        const quint64 generation = m_state->dmaBufFrame.generation;
        QString importError;
        GLuint imported = 0;
        GLuint snapshot = 0;
        if (m_state->dmaBufOwnerRequired && (!m_state->dmaBufOwnerChannel ||
            channel != m_state->dmaBufOwnerChannel || generation != m_state->dmaBufOwnerGeneration)) {
            importError = QStringLiteral("DMA-BUF frame belongs to a different sign-in session");
        } else if (!context || !context->isOpenGLES() || m_state->consumerDisplay == EGL_NO_DISPLAY) {
            importError = QStringLiteral("Qt scene graph has no current GLES EGL display");
        } else {
            imported = aurora_import_dma_buf_texture(m_state->dmaBufFrame, m_state->consumerDisplay, &importError);
            if (imported) {
                snapshot = previewGpuSnapshot(context->functions(), imported,
                                              m_state->dmaBufFrame.width, m_state->dmaBufFrame.height);
                context->functions()->glDeleteTextures(1, &imported);
                imported = 0;
                if (!snapshot)
                    importError = QStringLiteral("Qt could not copy the imported DMA-BUF into its owned GPU texture");
            }
        }
        QSGTexture *texture = nullptr;
        if (snapshot && window()) {
            QQuickWindow::CreateTextureOptions options(QQuickWindow::TextureOwnsGLTexture);
            options |= QQuickWindow::TextureHasAlphaChannel;
            texture = window()->createTextureFromId(snapshot,
                QSize(m_state->dmaBufFrame.width, m_state->dmaBufFrame.height), options);
            if (!texture) {
                context->functions()->glDeleteTextures(1, &snapshot);
                importError = QStringLiteral("Qt could not create a scene graph texture for the GPU frame");
            }
        } else if (snapshot) {
            context->functions()->glDeleteTextures(1, &snapshot);
            importError = QStringLiteral("Qt scene graph window is unavailable");
        }
        const bool ok = texture != nullptr;
        if (probeOnly) {
            delete texture;
            if (!ok) qWarning().noquote() << "Embedded GPU GBM parent probe:" << importError;
        } else if (ok) {
            delete root->native;
            root->native = texture;
            root->nativeChannel = channel;
            root->nativeGeneration = generation;
            m_state->nativeFrame = true;
            m_state->dmaBufCanvas = true;
            m_state->java = false;
            m_state->canvasMode = false;
            m_state->canvasTexture = 0;
            m_state->canvasSize = QSize();
            m_state->failureReason.clear();
            m_state->active = true;
        } else {
            m_state->failureReason = importError;
            m_state->active = m_state->nativeFrame || m_state->java || m_state->canvasMode;
            qWarning().noquote() << "Embedded GPU frame import failed; using CPU fallback:" << importError;
        }
        m_state->dmaBufFrame.close();
        m_state->dmaBufPending = false;
        const std::function<void(quint64, bool)> completion = m_state->dmaBufCompletion;
        m_state->dmaBufCompletion = {};
        if (completion) completion(id, ok);
    }
    if (m_state->canvasPending) {
        const quint64 revision = m_state->canvasRevision;
        const bool holdPublication = m_state->canvasFrameHold && root->canvas;
        if (m_state->canvasMode && m_state->canvasTexture && !m_state->canvasSize.isEmpty()
            && window() && m_state->consumerContext && m_state->consumerContext->isOpenGLES()) {
            QOpenGLFunctions *gl = context->functions();
            QSGTexture *reusableTexture = holdPublication ? root->heldCanvas : root->canvas;
            const QPointer<QOpenGLContext> reusableContext =
                holdPublication ? root->heldCanvasContext : root->canvasContext;
            const GLuint reusable = reusableTexture && reusableContext == context &&
                                    reusableTexture->textureSize() == m_state->canvasSize
                ? static_cast<GLuint>(reusableTexture->textureId()) : 0;
            // Both the previous draw and this copy execute in the Qt context, in GL command order.
            const GLuint snapshot = previewGpuSnapshot(gl, m_state->canvasTexture,
                                                       m_state->canvasSize.width(), m_state->canvasSize.height(), reusable);
            QQuickWindow::CreateTextureOptions options(QQuickWindow::TextureHasAlphaChannel);
            options |= QQuickWindow::TextureOwnsGLTexture;
            QSGTexture *canvas = snapshot == reusable && reusable ? reusableTexture
                : snapshot ? window()->createTextureFromId(snapshot, m_state->canvasSize, options) : nullptr;
            if (canvas) {
                if (holdPublication) {
                    if (canvas != root->heldCanvas)
                        delete root->heldCanvas;
                    root->heldCanvas = canvas;
                    root->heldCanvasContext = context;
                    root->heldCanvasRevision = revision;
                } else {
                    if (canvas != root->canvas)
                        delete root->canvas;
                    root->canvas = canvas;
                    root->canvasContext = context;
                    root->canvasRevision = revision;
                }
                m_state->canvasNodeTexture = m_state->canvasTexture;
                m_state->canvasAccepted = true;
                m_state->active = true;
            } else {
                if (snapshot && snapshot != reusable)
                    gl->glDeleteTextures(1, &snapshot);
                m_state->canvasAccepted = false;
                m_state->failureReason = QStringLiteral("Qt could not copy the GPU Canvas texture");
            }
        } else {
            if (!holdPublication) {
                delete root->canvas;
                root->canvas = nullptr;
                root->canvasContext = nullptr;
            }
            delete root->heldCanvas;
            root->heldCanvas = nullptr;
            root->heldCanvasContext = nullptr;
            root->heldCanvasRevision = 0;
            root->canvasRevision = revision;
            m_state->canvasNodeTexture = 0;
            m_state->canvasTexture = 0;
            m_state->canvasAccepted = !m_state->canvasMode;
            if (!m_state->canvasMode)
                m_state->active = m_state->java || m_state->nativeFrame;
        }
        m_state->canvasPending = false;
        // The snapshot is complete and independent of the producer before this acknowledgment.
        m_state->canvasCompleted = revision;
        m_state->finished.wakeAll();
    }
    if (!m_state->canvasMode && !m_state->canvasFrameHold) {
        delete root->canvas;
        root->canvas = nullptr;
        root->canvasContext = nullptr;
        delete root->heldCanvas;
        root->heldCanvas = nullptr;
        root->heldCanvasContext = nullptr;
        root->heldCanvasRevision = 0;
        m_state->canvasNodeTexture = 0;
    }
    const bool displayCanvas = m_state->canvasMode || (m_state->canvasFrameHold && root->canvas);
    if (!m_state->active && !displayCanvas) {
        failCapture(QStringLiteral("Qt scene graph did not produce a composed frame"));
        delete root;
        return nullptr;
    }
    if (m_state->dmaBufOwnerRequired && root->native &&
        (!m_state->dmaBufOwnerChannel || root->nativeChannel != m_state->dmaBufOwnerChannel ||
         root->nativeGeneration != m_state->dmaBufOwnerGeneration)) {
        delete root->native;
        root->native = nullptr;
        m_state->nativeFrame = false;
        m_state->dmaBufCanvas = false;
    }
    if (m_state->java && !m_state->canvasMode && root->viewsRevision != m_state->viewsRevision) {
        QSGTexture *views = window() && !m_state->views.isNull() ?
            window()->createTextureFromImage(m_state->views, QQuickWindow::TextureHasAlphaChannel) : nullptr;
        delete root->views;
        root->views = views;
        root->viewsRevision = m_state->viewsRevision;
        m_state->viewsCompleted = m_state->viewsRevision;
        m_state->viewsAccepted = views != nullptr;
        m_state->finished.wakeAll();
        if (!views) {
            m_state->failureReason = QStringLiteral("Qt could not upload the Java view overlay texture");
            m_state->active = false;
            failCapture(m_state->failureReason);
            delete root;
            return nullptr;
        }
    }
    const QSize sourceSize = displayCanvas
        ? (root->canvas ? root->canvas->textureSize() : m_state->canvasSize)
        : m_state->java ? m_state->views.size() : root->native ? root->native->textureSize() : QSize();
    root->background->setRect(sourceSize.isEmpty() ? QRectF() : boundingRect());
    const QSizeF size = QSizeF(sourceSize).scaled(boundingRect().size(), Qt::KeepAspectRatio);
    const QRectF target((width() - size.width()) / 2, (height() - size.height()) / 2, size.width(), size.height());
    QSGGeometry::updateRectGeometry(root->clip->geometry(), target);
    root->clip->markDirty(QSGNode::DirtyGeometry);
    root->clip->setClipRect(target);
    if (!m_state->java) {
        if (displayCanvas)
            addTexture(root->clip, root->canvas, target, true, true);
        else
            addTexture(root->clip, root->native, target, true);
    } else if (sourceSize.width() > 0 && sourceSize.height() > 0) {
        PreviewGpuOrderLayer orderLayers[LayerCount];
        int order[LayerCount + 1];
        for (int i = 0; i < LayerCount; ++i) {
            orderLayers[i].shown = root->layers[i] && root->layerGeneration[i] == m_state->layers[i].generation &&
                                   !m_state->layers[i].rect.isEmpty();
            orderLayers[i].flags = m_state->layers[i].flags;
        }
        const int count = previewGpuOrder(orderLayers, LayerCount, order);
        for (int i = 0; i < count; ++i) {
            const int layer = order[i];
            if (layer < 0) {
                if (displayCanvas)
                    addTexture(root->clip, root->canvas, target, true, true);
                else
                    addTexture(root->clip, root->views, target, false);
            } else {
                const QRect &r = m_state->layers[layer].rect;
                const QRectF rect(target.left() + r.x() * target.width() / sourceSize.width(),
                                  target.top() + r.y() * target.height() / sourceSize.height(),
                                  r.width() * target.width() / sourceSize.width(),
                                  r.height() * target.height() / sourceSize.height());
                const bool translucent = (m_state->layers[layer].flags & (MEGLER_GL_ABOVE | MEGLER_GL_TRANSLUCENT)) ==
                                         (MEGLER_GL_ABOVE | MEGLER_GL_TRANSLUCENT);
                addTexture(root->clip, translucent ? root->layers[layer] : root->opaque[layer], rect, true);
            }
        }
    }
    if (m_state->frameCaptureActive)
        m_state->frameCaptureAwaitingRender = true;
    return root;
}

void PreviewGpuItem::releaseResources()
{
    if (m_contextOnly) m_state->invalidateSceneConsumer();
    else m_state->invalidate();
}
