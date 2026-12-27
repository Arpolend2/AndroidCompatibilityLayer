#include "../preview_gpu.h"
#include "../preview_scene_composition.h"
#include "../preview_scene_surfaces.h"
#include "../preview_frame_export.h"
#include "../../core/include/megler.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLFunctions>
#include <QPainter>
#include <QQuickItemGrabResult>
#include <QQuickPaintedItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QThread>

#include <atomic>
#include <cstdio>
#include <thread>

class FrameNotifier : public QObject
{
    Q_OBJECT
public:
    PreviewGpuItem *item = nullptr;
    std::atomic<bool> expectFrame{false};
    int requests = 0;

public slots:
    void requestGpuFrame()
    {
        if (requests++ == 0)
            expectFrame.store(true);
        item->update();
    }
};

class BlackFrame : public QQuickPaintedItem
{
public:
    using QQuickPaintedItem::QQuickPaintedItem;
    void paint(QPainter *painter) override { painter->fillRect(boundingRect(), Qt::black); }
};

static bool waitUntil(const std::atomic<bool> &done, int timeout)
{
    QElapsedTimer timer;
    timer.start();
    while (!done.load() && timer.elapsed() < timeout) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    return done.load();
}

static bool checkDmaBufOwnership()
{
    PreviewGpuState state;
    if (state.canCaptureRemoteCanvas()) return false;
    FrameNotifier notifier;
    bool canceled = false;
    auto completion = [&](quint64 id, bool accepted) { canceled = id == 1 && !accepted; };
    state.setDmaBufOwner(11, 1);
    AuroraDmaBufFrame first;
    first.id = 1;
    first.channel = 11;
    first.generation = 1;
    if (!state.submitDmaBuf(std::move(first), &notifier, completion)) return false;
    if (state.canCaptureRemoteCanvas()) return false;
    state.setDmaBufOwner(0, 0);
    if (!canceled) return false;
    AuroraDmaBufFrame closed;
    closed.id = 2;
    closed.channel = 11;
    closed.generation = 1;
    if (state.submitDmaBuf(std::move(closed), &notifier, completion)) return false;
    state.setDmaBufOwner(11, 2);
    AuroraDmaBufFrame stale;
    stale.id = 3;
    stale.channel = 11;
    stale.generation = 1;
    if (state.submitDmaBuf(std::move(stale), &notifier, completion)) return false;
    AuroraDmaBufFrame current;
    current.id = 4;
    current.channel = 11;
    current.generation = 2;
    if (!state.submitDmaBuf(std::move(current), &notifier, completion)) return false;
    state.setDmaBufOwner(0, 0);
    return true;
}

static bool checkSceneSurfaceCommands()
{
    PreviewSceneCommand background;
    background.rect = background.clip = QRectF(0, 0, 100, 100);
    PreviewSceneCommand control = background;
    control.type = PreviewSceneCommand::Control;
    control.controlKind = MEGLER_GFX_CONTROL_BUTTON;
    control.identity << 12;
    PreviewSceneCommand clear = background;
    clear.type = PreviewSceneCommand::Clear;
    clear.rect = QRectF(20, 20, 40, 40);
    PreviewSceneCommand foreground = background;
    foreground.rect = QRectF(25, 25, 10, 10);
    PreviewSceneFrame source;
    source << background << control << clear << foreground;
    QVector<PreviewGpuState::SceneLayer> layers(3);
    for (int i = 0; i < layers.size(); ++i) {
        layers[i].rect = QRect(i, i, 50, 50);
        layers[i].frame = std::make_shared<PreviewSceneEglFrame>();
        layers[i].opaqueFrame = std::make_shared<PreviewSceneEglFrame>();
        layers[i].frame->frame.width = layers[i].opaqueFrame->frame.width = 8;
        layers[i].frame->frame.height = layers[i].opaqueFrame->frame.height = 8;
        layers[i].surfaceSequence = 12;
    }
    if (!PreviewSceneSurfaces::orientationReady(layers, 100, 100, 12) ||
        PreviewSceneSurfaces::orientationReady(layers, 100, 100, 0) ||
        PreviewSceneSurfaces::orientationReady(layers, 100, 100, 11)) return false;
    layers[1].surfaceSequence = 11;
    if (PreviewSceneSurfaces::orientationReady(layers, 100, 100, 12)) return false;
    layers[1].rect = QRect(101, 0, 10, 10);
    if (!PreviewSceneSurfaces::orientationReady(layers, 100, 100, 12)) return false;
    layers[1].rect = QRect(1, 1, 50, 50);
    layers[1].surfaceSequence = 0;
    if (PreviewSceneSurfaces::orientationTracked(layers, 100, 100)) return false;
    const auto untrackedFrame = layers[1].frame;
    layers[1].frame.reset();
    if (!PreviewSceneSurfaces::orientationTracked(layers, 100, 100) ||
        PreviewSceneSurfaces::orientationReady(layers, 100, 100, 12)) return false;
    layers[1].frame = untrackedFrame;
    layers[1].rect = QRect(101, 0, 10, 10);
    if (!PreviewSceneSurfaces::orientationTracked(layers, 100, 100)) return false;
    layers[1].rect = QRect(1, 1, 50, 50);
    layers[1].surfaceSequence = 12;
    if (!PreviewSceneSurfaces::orientationTracked(layers, 100, 100)) return false;
    layers[1].frame.reset();
    if (PreviewSceneSurfaces::orientationReady(layers, 100, 100, 12)) return false;
    layers[1].frame = std::make_shared<PreviewSceneEglFrame>();
    layers[1].frame->frame.width = layers[1].frame->frame.height = 8;
    layers[1].flags = MEGLER_GL_OVERLAY | MEGLER_GL_TRANSLUCENT;
    layers[2].flags = MEGLER_GL_ABOVE | MEGLER_GL_TRANSLUCENT;
    bool unsupported = false;
    const PreviewSceneFrame output = PreviewSceneSurfaces::compose(source, layers, 100, 100, &unsupported);
    if (unsupported || output.size() != 6 || output[0].eglFrame != layers[0].opaqueFrame ||
        output[1].eglFrame != layers[1].opaqueFrame || output.last().eglFrame != layers[2].frame ||
        output[2].type != PreviewSceneCommand::Rectangle ||
        PreviewSceneSurfaces::clipPath(output[2]).contains(QPointF(30, 30)) ||
        !PreviewSceneSurfaces::clipPath(output[2]).contains(QPointF(5, 5))) {
        std::fprintf(stderr, "FAIL: SurfaceView composition header unsupported=%d count=%d\n", unsupported, output.size());
        return false;
    }
    int pieces = 0;
    for (const PreviewSceneCommand &command : output) {
        if (command.type != PreviewSceneCommand::Control) continue;
        ++pieces;
        if (command.identity != control.identity || command.clipPath.isEmpty() ||
            command.clipPath.contains(QPointF(30, 30))) return false;
    }
    if (pieces != 1 || output[4].rect != foreground.rect) {
        std::fprintf(stderr, "FAIL: SurfaceView control count=%d\n", pieces);
        return false;
    }
    int ignored = 0;
    const PreviewSceneFrame noSurface = PreviewSceneSurfaces::compose(
        source, QVector<PreviewGpuState::SceneLayer>(3), 100, 100, &unsupported, &ignored);
    if (unsupported || ignored != 1 || noSurface.size() != 3 ||
        !PreviewSceneSurfaces::clipPath(noSurface[0]).contains(QPointF(30, 30)) ||
        !noSurface[1].clipPath.isEmpty() || noSurface[1].clip != control.clip) {
        std::fprintf(stderr, "FAIL: clear without SurfaceView erased views ignored=%d count=%d\n",
                     ignored, noSurface.size());
        return false;
    }
    QVector<PreviewGpuState::SceneLayer> aboveOnly = layers;
    aboveOnly[0].rect = aboveOnly[1].rect = QRect();
    const PreviewSceneFrame above = PreviewSceneSurfaces::compose(source, aboveOnly, 100, 100, &unsupported, &ignored);
    if (unsupported || ignored != 1 || above.size() != 4 ||
        !PreviewSceneSurfaces::clipPath(above[0]).contains(QPointF(30, 30))) {
        std::fprintf(stderr, "FAIL: clear under an above-views SurfaceView erased views\n");
        return false;
    }
    QVector<PreviewGpuState::SceneLayer> partialLayer = layers;
    partialLayer[1].rect = partialLayer[2].rect = QRect();
    partialLayer[0].rect = QRect(0, 0, 30, 100);
    const PreviewSceneFrame half = PreviewSceneSurfaces::compose(source, partialLayer, 100, 100, &unsupported, &ignored);
    if (unsupported || ignored != 0 || half.size() != 4 ||
        PreviewSceneSurfaces::clipPath(half[1]).contains(QPointF(25, 30)) ||
        !PreviewSceneSurfaces::clipPath(half[1]).contains(QPointF(40, 30))) {
        std::fprintf(stderr, "FAIL: clear was not limited to the SurfaceView's area\n");
        return false;
    }

    control.controlKind = MEGLER_GFX_CONTROL_WEBVIEW;
    PreviewSceneFrame webview;
    webview << control << clear;
    const PreviewSceneFrame clippedWebview = PreviewSceneSurfaces::applyClears(webview, &unsupported);
    if (unsupported || clippedWebview.size() != 1 || clippedWebview[0].identity != control.identity ||
        clippedWebview[0].clipPath.isEmpty() || clippedWebview[0].clipPath.contains(QPointF(30, 30)))
        return false;
    PreviewSceneCommand secondClear = clear;
    secondClear.rect = QRectF(70, 10, 10, 10);
    const PreviewSceneFrame multiple = PreviewSceneSurfaces::applyClears(
        PreviewSceneFrame() << control << clear << secondClear, &unsupported);
    if (unsupported || multiple.size() != 1 || multiple[0].identity != control.identity ||
        multiple[0].clipPath.contains(QPointF(30, 30)) ||
        multiple[0].clipPath.contains(QPointF(75, 15)) ||
        !multiple[0].clipPath.contains(QPointF(5, 5)))
        return false;
    PreviewSceneCommand translated = control;
    translated.matrix.translate(10, 20);
    const PreviewSceneFrame transformed = PreviewSceneSurfaces::applyClears(
        PreviewSceneFrame() << translated << clear, &unsupported);
    if (unsupported || transformed.size() != 1 ||
        transformed[0].clipPath.contains(QPointF(15, 5)) ||
        !transformed[0].clipPath.contains(QPointF(5, 5)))
        return false;

    control.controlKind = MEGLER_GFX_CONTROL_BUTTON;
    control.hasRecordedFallback = true;
    PreviewSceneCommand end;
    end.type = PreviewSceneCommand::FallbackEnd;
    PreviewSceneFrame fallback;
    fallback << control << background << end << clear;
    const PreviewSceneFrame clipped = PreviewSceneSurfaces::applyClears(fallback, &unsupported);
    if (unsupported || clipped.size() != 3 ||
        clipped[0].type != PreviewSceneCommand::Control || !clipped[0].hasRecordedFallback ||
        PreviewSceneSurfaces::clipPath(clipped[1]).contains(QPointF(30, 30))) {
        std::fprintf(stderr, "FAIL: recorded fallback clip unsupported=%d count=%d\n", unsupported, clipped.size());
        return false;
    }
    clear.rect = QRectF(0, 0, 100, 50);
    const PreviewSceneFrame partial = PreviewSceneSurfaces::applyClears(
        PreviewSceneFrame() << control << clear, &unsupported);
    const bool exact = !unsupported && partial.size() == 1 && partial[0].identity == control.identity &&
        partial[0].clip == QRectF(0, 50, 100, 50);
    if (!exact) std::fprintf(stderr, "FAIL: single rectangle control clip unsupported=%d count=%d\n", unsupported, partial.size());
    const PreviewSceneFrame graphic = PreviewSceneSurfaces::applyClears(
        PreviewSceneFrame() << background << clear, &unsupported);
    if (!exact || unsupported || graphic.size() != 1 || graphic[0].clip != QRectF(0, 50, 100, 50))
        return false;
    clear.rect = QRectF(0, 0, 100, 100);
    const PreviewSceneFrame erased = PreviewSceneSurfaces::applyClears(
        PreviewSceneFrame() << background << control << clear, &unsupported);
    return !unsupported && erased.size() == 2 && erased[0].clip.isEmpty() && erased[1].clip.isEmpty();
}

static bool checkNativeSceneContext()
{
    QQuickWindow window;
    window.setGeometry(0, 0, 96, 64);
    window.setColor(Qt::red);
    std::shared_ptr<PreviewGpuState> state = std::make_shared<PreviewGpuState>();
    PreviewGpuItem *item = new PreviewGpuItem(state, window.contentItem(), true);
    item->setSize(QSizeF(96, 64));
    window.show();
    item->update();
    QElapsedTimer timer;
    timer.start();
    while (!state->qtContext() && timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    if (!state->qtContext() || !state->qtContext()->isOpenGLES() ||
        state->qtDisplay() == EGL_NO_DISPLAY)
        return false;
    FrameNotifier notifier;
    notifier.item = item;
    state->place(0, 3, 5, 24, 20, 0, &notifier);
    if (!state->requestFramePairCapture(42)) return false;
    std::atomic<bool> done{false}, layerOk{false};
    QVector<PreviewSceneEglFramePtr> capturedFrames;
    QVector<PreviewSceneEglFramePtr> capturedAlphaFrames;
    const EGLDisplay display = state->qtDisplay();
    std::thread producer([&]() {
        const EGLint configAttrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                     EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                                     EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                                     EGL_ALPHA_SIZE, 8, EGL_NONE};
        const EGLint surfaceAttrs[] = {EGL_WIDTH, 8, EGL_HEIGHT, 8, EGL_NONE};
        const EGLint contextAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        EGLConfig config = nullptr;
        EGLint count = 0;
        EGLSurface surface = EGL_NO_SURFACE;
        EGLContext context = EGL_NO_CONTEXT;
        if (eglChooseConfig(display, configAttrs, &config, 1, &count) && count) {
            surface = eglCreatePbufferSurface(display, config, surfaceAttrs);
            if (surface != EGL_NO_SURFACE)
                context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttrs);
        }
        bool ok = context != EGL_NO_CONTEXT && eglMakeCurrent(display, surface, surface, context);
        PreviewSceneEglFramePtr first;
        for (int pass = 0; ok && pass < 3; ++pass) {
            glClearColor(pass == 0 ? 1 : 0, pass == 1 ? 1 : 0,
                         pass == 2 ? 0.5f : 0, pass == 2 ? 0.5f : 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glFinish();
            ok = state->submitScene(display, surface, 8, 8, 0, 17) == 1;
            const auto layers = state->sceneLayers();
            ok = ok && layers.size() == 8 && layers[0].rect == QRect(3, 5, 24, 20) &&
                 layers[0].frame && layers[0].opaqueFrame && layers[0].surfaceSequence == 17;
            if (!ok) break;
            if (!pass) first = layers[0].frame;
            else ok = first != layers[0].frame;
            capturedFrames.append(layers[0].opaqueFrame);
            capturedAlphaFrames.append(layers[0].frame);
            GLuint texture = aurora_egl_frame_import(&layers[0].frame->frame);
            GLuint framebuffer = 0;
            glGenFramebuffers(1, &framebuffer);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
            unsigned char pixel[4] = {};
            if (texture && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
                glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
            ok = ok && texture && (pass == 2
                ? (pixel[2] >= 120 && pixel[2] <= 136 && pixel[3] >= 120 && pixel[3] <= 136)
                : (pixel[pass ? 1 : 0] > 240 && pixel[pass ? 0 : 1] < 15));
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glDeleteFramebuffers(1, &framebuffer);
            if (texture) glDeleteTextures(1, &texture);
        }
        layerOk.store(ok);
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
        if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
        done.store(true);
    });
    const bool finished = waitUntil(done, 4000);
    producer.join();
    if (!finished || !layerOk.load()) {
        std::fprintf(stderr, "FAIL: SurfaceView capture in native scene: %s\n", qPrintable(state->lastFailure()));
        return false;
    }
    PreviewGpuFrameCapture unsupportedCapture;
    if (!state->takeFramePairCapture(&unsupportedCapture) || unsupportedCapture.sequence != 42 ||
        unsupportedCapture.failure.isEmpty()) {
        std::fprintf(stderr, "FAIL: SurfaceView diagnostic capture was not explicitly rejected\n");
        return false;
    }
    const auto beforeAttach = state->sceneLayers();
    {
        PreviewGpuItem lateConsumer(state, nullptr, true);
        lateConsumer.setParentItem(window.contentItem());
        lateConsumer.setParentItem(nullptr);
    }
    const auto afterAttach = state->sceneLayers();
    if (afterAttach[0].frame != beforeAttach[0].frame ||
        afterAttach[0].opaqueFrame != beforeAttach[0].opaqueFrame ||
        afterAttach[0].rect != beforeAttach[0].rect) {
        std::fprintf(stderr, "FAIL: attaching a Qt scene consumer discarded the producer SurfaceView\n");
        return false;
    }
    PreviewSceneComposition *composition = new PreviewSceneComposition(window.contentItem());
    composition->setSize(QSizeF(96, 64));
    PreviewSceneCommand background;
    background.type = PreviewSceneCommand::Rectangle;
    background.identity << 1;
    background.rect = background.clip = QRectF(0, 0, 96, 64);
    background.color = Qt::blue;
    PreviewSceneCommand clear = background;
    clear.type = PreviewSceneCommand::Clear;
    clear.rect = QRectF(3, 5, 24, 20);
    PreviewSceneCommand foreground = background;
    foreground.identity.clear();
    foreground.identity << 2;
    foreground.rect = QRectF(5, 8, 4, 4);
    foreground.color = Qt::yellow;
    const PreviewSceneFrame source = PreviewSceneFrame() << background << clear << foreground;
    QVector<PreviewGpuState::SceneLayer> layers = state->sceneLayers();
    auto publish = [&]() {
        bool unsupported = false;
        const PreviewSceneFrame result = PreviewSceneSurfaces::compose(source, layers, 96, 64, &unsupported);
        if (unsupported) return false;
        composition->setFrame(result);
        return true;
    };
    auto pixels = [&](const QColor &hole, const QColor &outside, const QColor &front) {
        auto close = [](const QColor &a, const QColor &b) {
            return qAbs(a.red() - b.red()) <= 3 && qAbs(a.green() - b.green()) <= 3 &&
                   qAbs(a.blue() - b.blue()) <= 3;
        };
        QElapsedTimer wait;
        wait.start();
        do {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
            const QImage rendered = window.grabWindow();
            if (!rendered.isNull() && close(rendered.pixelColor(10, 15), hole) &&
                close(rendered.pixelColor(80, 40), outside) && close(rendered.pixelColor(6, 9), front))
                return true;
            QThread::msleep(10);
        } while (wait.elapsed() < 3000);
        return false;
    };
    layers[0].opaqueFrame = capturedFrames[0];
    bool sceneOk = publish() && pixels(Qt::red, Qt::blue, Qt::yellow);
    layers[0].opaqueFrame = capturedFrames[1];
    sceneOk = publish() && pixels(Qt::green, Qt::blue, Qt::yellow) && sceneOk;
    layers[0].flags = MEGLER_GL_ABOVE;
    sceneOk = publish() && pixels(Qt::green, Qt::blue, Qt::green) && sceneOk;
    layers[0].flags = MEGLER_GL_ABOVE | MEGLER_GL_TRANSLUCENT;
    layers[0].frame = capturedAlphaFrames[2];
    sceneOk = publish() && pixels(Qt::blue, Qt::blue, QColor(127, 127, 128)) && sceneOk;
    layers[0].flags = 0;
    layers[0].opaqueFrame = capturedFrames[1];
    layers[0].rect = QRect(30, 30, 24, 20);
    sceneOk = publish() && pixels(Qt::blue, Qt::blue, Qt::yellow) && sceneOk;
    layers[0].rect = QRect();
    sceneOk = publish() && pixels(Qt::blue, Qt::blue, Qt::yellow) && sceneOk;
    delete composition;
    if (!sceneOk) {
        std::fprintf(stderr, "FAIL: SurfaceView pixels in native scene\n");
        return false;
    }
    state->invalidate();
    const auto invalidated = state->sceneLayers();
    if (!invalidated[0].rect.isEmpty() || invalidated[0].frame || invalidated[0].opaqueFrame) {
        std::fprintf(stderr, "FAIL: producer invalidation retained a SurfaceView layer\n");
        return false;
    }
    state->place(0, 0, 0, 0, 0, 0, &notifier);
    const auto hidden = state->sceneLayers();
    if (!hidden[0].rect.isEmpty() || hidden[0].frame || hidden[0].opaqueFrame) {
        std::fprintf(stderr, "FAIL: SurfaceView retained a hidden layer\n");
        return false;
    }
    window.update();
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    const QImage frame = window.grabWindow();
    if (frame.isNull() || frame.pixelColor(frame.width() / 2, frame.height() / 2) != QColor(Qt::red)) {
        std::fprintf(stderr, "FAIL: background after removing scene: %s\n",
                     frame.isNull() ? "null" : qPrintable(frame.pixelColor(frame.width() / 2, frame.height() / 2).name()));
        return false;
    }
    delete item;
    return !state->qtContext() && state->qtDisplay() == EGL_NO_DISPLAY;
}

static bool checkLayerComposition()
{
    QQuickWindow window;
    window.setGeometry(0, 0, 64, 64);
    std::shared_ptr<PreviewGpuState> holder = std::make_shared<PreviewGpuState>();
    PreviewGpuState &state = *holder;
    PreviewGpuItem *item = new PreviewGpuItem(holder, window.contentItem());
    item->setSize(QSizeF(64, 64));
    FrameNotifier notifier;
    notifier.item = item;
    window.show();
    item->update();
    QElapsedTimer startup;
    startup.start();
    while (!state.qtContext() && startup.elapsed() < 3000) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    QOpenGLContext *share = state.qtContext();
    if (!share || !share->isOpenGLES()) return false;
    QOffscreenSurface surface;
    surface.setFormat(share->format());
    surface.create();
    if (!surface.isValid()) return false;
    std::atomic<int> requested{1}, completed{0};
    std::atomic<bool> ok{true};
    PreviewGpuFrameCapture frameCapture;
    bool frameCaptureValid = false;
    std::thread producer([&]() {
        QOpenGLContext context;
        context.setFormat(share->format());
        context.setShareContext(share);
        if (!context.create() || !context.makeCurrent(&surface)) {
            ok.store(false);
            completed.store(5);
            return;
        }
        QOpenGLFunctions *gl = context.functions();
        gl->initializeOpenGLFunctions();
        QByteArray pixels(64 * 64 * 4, char(0));
        for (int y = 0; y < 64; ++y)
            for (int x = 32; x < 64; ++x) {
                pixels[(y * 64 + x) * 4 + 1] = char(255);
                pixels[(y * 64 + x) * 4 + 3] = char(255);
            }
        GLuint canvas = 0;
        gl->glGenTextures(1, &canvas);
        gl->glBindTexture(GL_TEXTURE_2D, canvas);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.constData());
        gl->glFinish();
        EGLDisplay display = eglGetCurrentDisplay();
        const EGLint configAttrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
                                     EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
        const EGLint surfaceAttrs[] = {EGL_WIDTH, 8, EGL_HEIGHT, 8, EGL_NONE};
        const EGLint contextAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        EGLConfig config = nullptr;
        EGLint count = 0;
        bool available = display != EGL_NO_DISPLAY && eglChooseConfig(display, configAttrs, &config, 1, &count) && count;
        EGLSurface eglSurface = available ? eglCreatePbufferSurface(display, config, surfaceAttrs) : EGL_NO_SURFACE;
        EGLContext guest = eglSurface != EGL_NO_SURFACE
            ? eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttrs) : EGL_NO_CONTEXT;
        available = guest != EGL_NO_CONTEXT && eglMakeCurrent(display, eglSurface, eglSurface, guest);
        if (available) {
            gl->glClearColor(1, 0, 0, 1);
            gl->glClear(GL_COLOR_BUFFER_BIT);
            gl->glFinish();
        }
        unsigned char pixel[4] = {};
        if (available) gl->glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
        const bool canvasReady = available && canvas && gl->glGetError() == GL_NO_ERROR &&
            pixel[0] >= 240 && pixel[1] <= 15 && pixel[2] <= 15 &&
            state.presentCanvas(canvas, 64, 64, &notifier);
        const bool singleCanvasCapture = state.canCaptureSingleCanvas();
        state.place(0, 0, 0, 64, 64, 0, &notifier);
        const bool layeredCaptureRejected = !state.canCaptureSingleCanvas();
        const bool captureArmed = state.requestFramePairCapture(73);
        const int submitted = state.submit(display, eglSurface, 8, 8, &notifier, 0);
        frameCaptureValid = state.takeFramePairCapture(&frameCapture) &&
            frameCapture.sequence == 73 && frameCapture.failure.isEmpty() &&
            frameCapture.beforeTransfer.size() == QSize(8, 8) &&
            frameCapture.composedAfter.size() == QSize(64, 64) &&
            frameCapture.beforeTransfer.pixelColor(4, 4).red() >= 240 &&
            frameCapture.beforeTransfer.pixelColor(4, 4).green() <= 15 &&
            frameCapture.composedAfter.pixelColor(16, 32).red() >= 240 &&
            frameCapture.composedAfter.pixelColor(48, 32).green() >= 240;
        ok.store(canvasReady && singleCanvasCapture && layeredCaptureRejected &&
                 captureArmed && submitted == 1 && frameCaptureValid);
        if (!ok.load())
            std::fprintf(stderr, "FAIL: EGL composition available=%d canvas=%d single=%d layeredRejected=%d "
                         "armed=%d submitted=%d capture=%d (%s)\n",
                         available, canvasReady, singleCanvasCapture, layeredCaptureRejected,
                         captureArmed, submitted, frameCaptureValid, qPrintable(frameCapture.failure));
        if (!frameCaptureValid)
            std::fprintf(stderr, "FAIL: capture dimensions before=%dx%d after=%dx%d colors=%s/%s/%s\n",
                         frameCapture.beforeTransfer.width(), frameCapture.beforeTransfer.height(),
                         frameCapture.composedAfter.width(), frameCapture.composedAfter.height(),
                         qPrintable(frameCapture.beforeTransfer.isNull() ? QString() : frameCapture.beforeTransfer.pixelColor(4, 4).name()),
                         qPrintable(frameCapture.composedAfter.isNull() ? QString() : frameCapture.composedAfter.pixelColor(16, 32).name()),
                         qPrintable(frameCapture.composedAfter.isNull() ? QString() : frameCapture.composedAfter.pixelColor(48, 32).name()));
        if (!context.makeCurrent(&surface)) ok.store(false);
        if (guest != EGL_NO_CONTEXT) eglDestroyContext(display, guest);
        if (eglSurface != EGL_NO_SURFACE) eglDestroySurface(display, eglSurface);
        completed.store(1);
        while (requested.load() < 2) QThread::msleep(1);
        QImage views(64, 64, QImage::Format_ARGB32_Premultiplied);
        views.fill(Qt::transparent);
        for (int y = 0; y < 64; ++y)
            for (int x = 32; x < 64; ++x)
                views.setPixel(x, y, qRgba(0, 0, 255, 255));
        ok.store(ok.load() && state.setViews(views.constBits(), 64, 64, views.bytesPerLine(), &notifier));
        completed.store(2);
        while (requested.load() < 3) QThread::msleep(1);
        ok.store(ok.load() && state.presentCanvas(canvas, 64, 64, &notifier));
        completed.store(3);
        while (requested.load() < 4) QThread::msleep(1);
        state.place(0, 0, 0, 64, 64, MEGLER_GL_ABOVE, &notifier);
        ok.store(ok.load() && state.presentCanvas(canvas, 64, 64, &notifier));
        completed.store(4);
        while (requested.load() < 5) QThread::msleep(1);
        if (!state.releaseCanvasTexture(canvas, &notifier)) ok.store(false);
        else gl->glDeleteTextures(1, &canvas);
        completed.store(5);
        context.doneCurrent();
    });

    auto waitStep = [&](int step) {
        QElapsedTimer timer;
        timer.start();
        while (completed.load() < step && timer.elapsed() < 4000) {
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        if (completed.load() < step || !ok.load())
            std::fprintf(stderr, "FAIL: composition step %d: %s\n", step, qPrintable(state.lastFailure()));
        return completed.load() >= step && ok.load();
    };
    auto checkPixels = [&](const QColor &left, const QColor &right) {
        const QImage frame = window.grabWindow();
        if (frame.isNull()) return false;
        const QColor a = frame.pixelColor(frame.width() / 4, frame.height() / 2);
        const QColor b = frame.pixelColor(frame.width() * 3 / 4, frame.height() / 2);
        auto close = [](const QColor &p, const QColor &expected) {
            return qAbs(p.red() - expected.red()) < 16 && qAbs(p.green() - expected.green()) < 16 &&
                   qAbs(p.blue() - expected.blue()) < 16;
        };
        const bool matches = close(a, left) && close(b, right);
        if (!matches)
            std::fprintf(stderr, "FAIL: composition pixels left=%s right=%s expected=%s,%s\n",
                         qPrintable(a.name()), qPrintable(b.name()), qPrintable(left.name()), qPrintable(right.name()));
        return matches;
    };
    bool passed = waitStep(1) && checkPixels(Qt::red, Qt::green);
    QTemporaryDir exportRoot;
    QString exportDirectory, exportError;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const bool exported = frameCaptureValid && exportRoot.isValid() &&
        PreviewFrameExport::savePair(exportRoot.path(), frameCapture.sequence, frameCapture.capturedAt,
                                     frameCapture.beforeTransfer, frameCapture.composedAfter, now,
                                     &exportDirectory, &exportError) &&
        QFileInfo(QDir(exportDirectory).filePath(QStringLiteral("gl-before-transfer.png"))).isFile() &&
        QFileInfo(QDir(exportDirectory).filePath(QStringLiteral("composed-after.png"))).isFile();
    if (!exported) {
        std::fprintf(stderr, "FAIL: GPU frame-pair capture/export: %s\n", qPrintable(exportError));
        passed = false;
    }
    requested.store(2);
    passed = waitStep(2) && checkPixels(Qt::red, Qt::blue) && passed;
    requested.store(3);
    passed = waitStep(3) && checkPixels(Qt::red, Qt::green) && passed;
    requested.store(4);
    passed = waitStep(4) && checkPixels(Qt::red, Qt::red) && passed;
    requested.store(5);
    passed = waitStep(5) && passed;
    producer.join();
    return passed;
}

int main(int argc, char **argv)
{
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setSamples(0);
    format.setAlphaBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    if (!checkDmaBufOwnership()) {
        std::fprintf(stderr, "FAIL: stale DMA-BUF sign-in ownership\n");
        return 1;
    }
    if (!checkSceneSurfaceCommands()) {
        std::fprintf(stderr, "FAIL: SurfaceView scene ordering or clipping\n");
        return 1;
    }
    if (app.arguments().contains(QStringLiteral("--ownership-only"))) return 0;
    if (!checkNativeSceneContext()) {
        std::fprintf(stderr, "FAIL: native scene context initialization or transparent presentation\n");
        return 1;
    }
    if (app.arguments().contains(QStringLiteral("--native-scene-context"))) return 0;
    QQuickWindow window;
    window.setGeometry(0, 0, 64, 64);
    std::shared_ptr<PreviewGpuState> state = std::make_shared<PreviewGpuState>();
    BlackFrame *parent = new BlackFrame(window.contentItem());
    parent->setSize(QSizeF(64, 64));
    PreviewGpuItem *item = new PreviewGpuItem(state, parent);
    item->setSize(QSizeF(64, 64));
    FrameNotifier notifier;
    notifier.item = item;
    std::atomic<bool> producerDone{false}, produced{false}, observed{false}, early{false};
    std::atomic<bool> releaseRequested{false}, releaseDone{false}, released{false};
    std::atomic<bool> releaseAffectedPresentation{false};
    std::atomic<bool> nextRequested{false}, nextDone{false}, nextOk{false};
    std::atomic<bool> resizeRequested{false}, resizeDone{false}, resizeOk{false};
    std::atomic<qint64> renderWaitMs{-1};
    QObject::connect(&window, &QQuickWindow::beforeRendering, &window, [&]() {
        if (!notifier.expectFrame.exchange(false))
            return;
        QElapsedTimer timer;
        timer.start();
        while (!producerDone.load() && timer.elapsed() < 500)
            QThread::msleep(1);
        renderWaitMs.store(timer.elapsed());
        early.store(producerDone.load() && produced.load());
        observed.store(true);
    }, Qt::DirectConnection);
    window.show();
    item->update();
    QElapsedTimer timer;
    timer.start();
    while (!state->qtContext() && timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    QOpenGLContext *share = state->qtContext();
    if (!share || !share->isOpenGLES()) {
        std::fprintf(stderr, "SKIP: Qt Quick has no OpenGL ES scene graph\n");
        return 77;
    }

    QOffscreenSurface surface;
    surface.setFormat(share->format());
    surface.create();
    if (!surface.isValid()) {
        std::fprintf(stderr, "SKIP: offscreen producer surface unavailable\n");
        return 77;
    }
    std::thread producer([&]() {
        QOpenGLContext context;
        context.setFormat(share->format());
        context.setShareContext(share);
        if (!context.create() || !context.makeCurrent(&surface) || context.shareGroup() != share->shareGroup()) {
            producerDone.store(true);
            nextDone.store(true);
            resizeDone.store(true);
            releaseDone.store(true);
            return;
        }
        QOpenGLFunctions *gl = context.functions();
        gl->initializeOpenGLFunctions();
        GLuint texture = 0;
        gl->glGenTextures(1, &texture);
        gl->glBindTexture(GL_TEXTURE_2D, texture);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        const unsigned char red[] = {255, 0, 0, 255};
        gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);
        gl->glFinish();
        const bool ok = texture && gl->glGetError() == GL_NO_ERROR &&
                        state->presentCanvas(texture, 1, 1, &notifier);
        if (ok) {
            const unsigned char green[] = {0, 255, 0, 255};
            gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, green);
            gl->glFinish();
        }
        produced.store(ok && gl->glGetError() == GL_NO_ERROR);
        producerDone.store(true);
        while (!nextRequested.load())
            QThread::msleep(1);
        const bool second = ok && state->presentCanvas(texture, 1, 1, &notifier);
        if (second) {
            const unsigned char blue[] = {0, 0, 255, 255, 0, 0, 255, 255};
            gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, blue);
            gl->glFinish();
        }
        nextOk.store(second && gl->glGetError() == GL_NO_ERROR);
        nextDone.store(true);
        while (!resizeRequested.load())
            QThread::msleep(1);
        const bool resized = second && state->presentCanvas(texture, 2, 1, &notifier);
        if (resized) {
            const unsigned char yellow[] = {255, 255, 0, 255, 255, 255, 0, 255};
            gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE, yellow);
            gl->glFinish();
        }
        resizeOk.store(resized && gl->glGetError() == GL_NO_ERROR);
        resizeDone.store(true);
        while (!releaseRequested.load())
            QThread::msleep(1);
        const bool safeToDelete = !ok || state->releaseCanvasTexture(texture, &notifier, [&]() {
            releaseAffectedPresentation.store(true);
        });
        released.store(safeToDelete);
        if (safeToDelete)
            gl->glDeleteTextures(1, &texture);
        releaseDone.store(true);
        context.doneCurrent();
    });

    const bool frameObserved = waitUntil(observed, 3000);
    const bool producerFinished = waitUntil(producerDone, 2000);
    const QImage image = window.grabWindow();
    const QColor center = image.isNull() ? QColor() : image.pixelColor(image.width() / 2, image.height() / 2);
    const QSharedPointer<QQuickItemGrabResult> grab = parent->grabToImage(QSize(64, 64));
    std::atomic<bool> grabDone{false};
    if (grab)
        QObject::connect(grab.data(), &QQuickItemGrabResult::ready, &window, [&]() { grabDone.store(true); });
    const bool grabbed = grab && waitUntil(grabDone, 3000);
    const QImage captured = grabbed ? grab->image() : QImage();
    const QColor capturedCenter = captured.isNull() ? QColor() : captured.pixelColor(32, 32);
    nextRequested.store(true);
    const bool nextFinished = waitUntil(nextDone, 2000);
    const QImage nextImage = window.grabWindow();
    const QColor nextCenter = nextImage.isNull() ? QColor() : nextImage.pixelColor(nextImage.width() / 2, nextImage.height() / 2);
    resizeRequested.store(true);
    const bool resizeFinished = waitUntil(resizeDone, 2000);
    const QImage resizedImage = window.grabWindow();
    const QColor resizedCenter = resizedImage.isNull() ? QColor() : resizedImage.pixelColor(resizedImage.width() / 2, resizedImage.height() / 2);
    releaseRequested.store(true);
    const bool releaseFinished = waitUntil(releaseDone, 2000);
    producer.join();
    if (!frameObserved || !producerFinished || !early.load() || !produced.load() ||
        !nextFinished || !nextOk.load() || !resizeFinished || !resizeOk.load() || !releaseFinished || !released.load() ||
        !releaseAffectedPresentation.load() ||
        !center.isValid() || center.red() < 240 || center.green() > 15 || center.blue() > 15 ||
        !capturedCenter.isValid() || capturedCenter.red() < 240 || capturedCenter.green() > 15 || capturedCenter.blue() > 15 ||
        !nextCenter.isValid() || nextCenter.red() > 15 || nextCenter.green() < 240 || nextCenter.blue() > 15 ||
        !resizedCenter.isValid() || resizedCenter.red() > 15 || resizedCenter.green() > 15 || resizedCenter.blue() < 240) {
        std::fprintf(stderr, "FAIL: frame must be independent and acknowledged before Qt renders it (wait %lld ms)\n",
                     static_cast<long long>(renderWaitMs.load()));
        return 1;
    }
    if (!app.arguments().contains(QStringLiteral("--canvas-only")) && !checkLayerComposition()) {
        std::fprintf(stderr, "FAIL: SurfaceView must be below Canvas/views, except when placed above\n");
        return 1;
    }
    std::printf("GPU Canvas acknowledgment and redraw checks passed (wait %lld ms)\n",
                static_cast<long long>(renderWaitMs.load()));
    return 0;
}

#include "preview_gpu_state_test.moc"
