#include <QGuiApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QOpenGLContext>
#include <QOffscreenSurface>
#include <QPainter>
#include <QQmlContext>
#include <QQuickView>
#include <QSurfaceFormat>
#include <QThread>
#include <cstdio>
#include <new>
#include <type_traits>

#include "../egl_frame_transport.h"
#include "../preview_scene_image_item.h"
#include "../preview_scene_egl_texture.h"
#include "../preview_scene_segment.h"
#include "../native_scene_timings.h"

#include <EGL/egl.h>
#include <GLES2/gl2.h>

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "Expected the bitmap scene QML fixture path\n");
        return 1;
    }

    QCoreApplication::setAttribute(Qt::AA_UseOpenGLES);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    qRegisterMetaType<PreviewSceneEglFramePtr>("PreviewSceneEglFramePtr");
    qmlRegisterType<PreviewSceneImageItem>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneBitmap");

    QOffscreenSurface offscreenSurface;
    offscreenSurface.setFormat(format);
    offscreenSurface.create();
    QOpenGLContext displayProbe;
    displayProbe.setFormat(format);
    if (!offscreenSurface.isValid() || !displayProbe.create() ||
        !displayProbe.makeCurrent(&offscreenSurface)) {
        std::fprintf(stderr, "Unable to initialize the Qt EGL display\n");
        return 1;
    }

    EGLDisplay display = eglGetCurrentDisplay();
    displayProbe.doneCurrent();
    EGLConfig config = nullptr;
    EGLint configCount = 0;
    const EGLint configAttributes[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    const EGLint surfaceAttributes[] = { EGL_WIDTH, 2, EGL_HEIGHT, 2, EGL_NONE };
    const EGLint contextAttributes[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    if (display == EGL_NO_DISPLAY ||
        !eglChooseConfig(display, configAttributes, &config, 1, &configCount) || configCount != 1) {
        std::fprintf(stderr, "Unable to choose an EGL pbuffer configuration\n");
        return 1;
    }
    EGLContext producerContext = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttributes);
    EGLSurface producerSurface = eglCreatePbufferSurface(display, config, surfaceAttributes);
    if (producerContext == EGL_NO_CONTEXT || producerSurface == EGL_NO_SURFACE ||
        !eglMakeCurrent(display, producerSurface, producerSurface, producerContext)) {
        std::fprintf(stderr, "Unable to create a two-by-two EGL producer surface\n");
        return 1;
    }

    glViewport(0, 0, 2, 2);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    const GLfloat colors[][4] = {
        { 0, 1, 0, 1 }, { 0, 0, 1, 1 }, { 1, 0, 0, 1 }, { 1, 1, 1, 1 }
    };
    const GLint positions[][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
    for (int i = 0; i < 4; ++i) {
        glScissor(positions[i][0], positions[i][1], 1, 1);
        glClearColor(colors[i][0], colors[i][1], colors[i][2], colors[i][3]);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    while (glGetError() != GL_NO_ERROR) {}
    PreviewSceneEglFramePtr eglFrame(new PreviewSceneEglFrame);
    char captureFailure[256] = {};
    const AuroraEglFrameResult captureResult = aurora_egl_frame_capture(
        display, producerSurface, 2, 2, 0, &eglFrame->frame,
        captureFailure, sizeof(captureFailure));
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    PreviewSceneEglFramePtr nextEglFrame(new PreviewSceneEglFrame);
    char nextCaptureFailure[256] = {};
    const AuroraEglFrameResult nextCaptureResult = aurora_egl_frame_capture(
        display, producerSurface, 2, 2, 0, &nextEglFrame->frame,
        nextCaptureFailure, sizeof(nextCaptureFailure));
    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(display, producerSurface);
    eglDestroyContext(display, producerContext);
    if (captureResult != AURORA_EGL_FRAME_READY) {
        std::fprintf(stderr, "Unable to capture the native EGL frame: %s\n", captureFailure);
        return 1;
    }
    if (nextCaptureResult != AURORA_EGL_FRAME_READY) {
        std::fprintf(stderr, "Unable to capture the second native EGL frame: %s\n", nextCaptureFailure);
        return 1;
    }

    QImage fixture(2, 2, QImage::Format_ARGB32_Premultiplied);
    fixture.setPixelColor(0, 0, QColor(0, 255, 0, 255));
    fixture.setPixelColor(1, 0, QColor(255, 0, 0, 128));
    fixture.setPixelColor(0, 1, QColor(255, 255, 0, 255));
    fixture.setPixelColor(1, 1, QColor(255, 255, 255, 255));

    QQuickView view;
    view.setFlags(Qt::FramelessWindowHint);
    view.rootContext()->setContextProperty(QStringLiteral("fixtureImage"), fixture);
    view.rootContext()->setContextProperty(QStringLiteral("fixtureEglFrame"),
                                           QVariant::fromValue(eglFrame));
    view.setSource(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    if (view.status() == QQuickView::Error || !view.rootObject()) {
        std::fprintf(stderr, "Unable to load bitmap scene QML%s%s\n",
                     view.errors().isEmpty() ? "" : ": ",
                     view.errors().isEmpty() ? "" : qPrintable(view.errors().first().toString()));
        return 1;
    }

    view.resize(96, 32);
    view.show();
    QElapsedTimer timer;
    timer.start();
    QImage frame;
    while (timer.elapsed() < 5000 && frame.isNull()) {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = view.grabWindow();
        if (frame.isNull())
            QThread::msleep(10);
    }
    if (frame.size() != QSize(96, 32)) {
        std::fprintf(stderr, "Scene graph did not produce the expected bitmap frame (%dx%d)\n",
                     frame.width(), frame.height());
        return 1;
    }

    QOpenGLContext *context = view.openglContext();
    if (!context || !context->isOpenGLES()) {
        std::fprintf(stderr, "Scene graph did not use an OpenGL ES context\n");
        return 1;
    }
    std::printf("Scene graph OpenGL ES %d.%d\n", context->format().majorVersion(),
                context->format().minorVersion());

    const QColor leftTop = frame.pixelColor(8, 8);
    const QColor leftBottom = frame.pixelColor(8, 24);
    const QColor rightTop = frame.pixelColor(40, 8);
    const QColor rightBottom = frame.pixelColor(40, 24);
    const QColor eglTopLeft = frame.pixelColor(72, 8);
    const QColor eglTopRight = frame.pixelColor(88, 8);
    const QColor eglBottomLeft = frame.pixelColor(72, 24);
    const QColor eglBottomRight = frame.pixelColor(88, 24);
    const auto near = [](int actual, int expected) { return qAbs(actual - expected) <= 8; };
    if (leftTop != QColor(0, 255, 0, 255) || leftBottom != QColor(255, 255, 0, 255) ||
        !near(rightTop.red(), 128) || !near(rightTop.green(), 0) || !near(rightTop.blue(), 127) ||
        rightBottom != QColor(255, 255, 255, 255) ||
        eglTopLeft != QColor(255, 0, 0, 255) || eglTopRight != QColor(255, 255, 255, 255) ||
        eglBottomLeft != QColor(0, 255, 0, 255) || eglBottomRight != QColor(0, 0, 255, 255)) {
        std::fprintf(stderr, "Shared QSG texture had wrong bitmap/EGL crop/orientation/alpha: "
                     "LT=%s LB=%s RT=%s RB=%s ETL=%s ETR=%s EBL=%s EBR=%s\n",
                     qPrintable(leftTop.name(QColor::HexArgb)),
                     qPrintable(leftBottom.name(QColor::HexArgb)),
                     qPrintable(rightTop.name(QColor::HexArgb)),
                     qPrintable(rightBottom.name(QColor::HexArgb)),
                     qPrintable(eglTopLeft.name(QColor::HexArgb)),
                     qPrintable(eglTopRight.name(QColor::HexArgb)),
                     qPrintable(eglBottomLeft.name(QColor::HexArgb)),
                     qPrintable(eglBottomRight.name(QColor::HexArgb)));
        return 1;
    }

    QImage replacement(2, 2, QImage::Format_ARGB32_Premultiplied);
    replacement.fill(QColor(42, 180, 90));
    view.rootContext()->setContextProperty(QStringLiteral("fixtureImage"), replacement);
    view.rootContext()->setContextProperty(QStringLiteral("fixtureEglFrame"), QVariant());
    timer.restart();
    bool replaced = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = view.grabWindow();
        if (!frame.isNull() && frame.pixelColor(8, 8) == QColor(42, 180, 90) &&
            frame.pixelColor(40, 8) == QColor(42, 180, 90) &&
            frame.pixelColor(72, 8) == QColor(42, 180, 90)) {
            replaced = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!replaced) {
        std::fprintf(stderr, "Replacing shared bitmap and EGL textures did not update all scene nodes\n");
        return 1;
    }

    view.rootObject()->setVisible(false);
    view.setColor(Qt::blue);
    PreviewSceneSegment *segment = new PreviewSceneSegment(view.contentItem());
    segment->setSize(QSizeF(96, 32));
    {
        PreviewSceneCommand text;
        text.type = PreviewSceneCommand::Text;
        text.identity << 847;
        text.text = QStringLiteral("Texture reuse");
        text.fontSize = 14;
        text.color = Qt::white;
        text.clip = QRectF(0, 0, 96, 32);
        text.baseline = 20;
        NativeSceneTimings &timings = NativeSceneTimings::instance();
        view.grabWindow();
        timings.takeNodeCounts();
        segment->setCommands(PreviewSceneFrame() << text);
        view.grabWindow();
        const auto first = timings.takeNodeCounts();
        segment->setCommands(PreviewSceneFrame());
        view.grabWindow();
        timings.takeNodeCounts();
        segment->setCommands(PreviewSceneFrame() << text);
        view.grabWindow();
        const auto reused = timings.takeNodeCounts();
        text.color = Qt::red;
        segment->setCommands(PreviewSceneFrame() << text);
        view.grabWindow();
        const auto changed = timings.takeNodeCounts();
        if (first.cacheMisses[NativeSceneTimings::Texture] != 1 ||
            reused.cacheMisses[NativeSceneTimings::Texture] != 0 ||
            changed.cacheMisses[NativeSceneTimings::Texture] != 1) {
            std::fprintf(stderr, "Text texture cache misses: first=%llu reused=%llu changed=%llu\n",
                static_cast<unsigned long long>(first.cacheMisses[NativeSceneTimings::Texture]),
                static_cast<unsigned long long>(reused.cacheMisses[NativeSceneTimings::Texture]),
                static_cast<unsigned long long>(changed.cacheMisses[NativeSceneTimings::Texture]));
            return 1;
        }
    }
    PreviewSceneCommand command;
    command.type = PreviewSceneCommand::EglTexture;
    command.identity << 42;
    command.eglFrame = eglFrame;
    command.rect = QRectF(0, 0, 32, 32);
    command.clip = QRectF(0, 0, 96, 32);
    PreviewSceneFrame commands;
    commands << command;
    segment->setCommands(commands);
    timer.restart();
    bool eglVisible = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = view.grabWindow();
        if (!frame.isNull() && frame.pixelColor(8, 8) == QColor(Qt::red) &&
            frame.pixelColor(8, 24) == QColor(Qt::green)) {
            eglVisible = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!eglVisible) {
        std::fprintf(stderr, "C++ segment did not render the captured EGL frame\n");
        return 1;
    }
    command.type = PreviewSceneCommand::Bitmap;
    command.eglFrame.reset();
    command.image = replacement;
    commands[0] = command;
    segment->setCommands(commands);
    timer.restart();
    bool bitmapVisible = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = view.grabWindow();
        if (!frame.isNull() && frame.pixelColor(8, 8) == QColor(42, 180, 90)) {
            bitmapVisible = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!bitmapVisible) {
        std::fprintf(stderr, "C++ segment did not replace an EGL frame with a bitmap\n");
        return 1;
    }

    PreviewSceneEglFramePtr remoteFrame(new PreviewSceneEglFrame);
    remoteFrame->frame.width = 2;
    remoteFrame->frame.height = 2;
    remoteFrame->importTexture = [](QString *) {
        const GLubyte pixels[] = {
            255, 0, 255, 255, 255, 0, 255, 255,
            255, 0, 255, 255, 255, 0, 255, 255
        };
        GLint previous = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);
        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glBindTexture(GL_TEXTURE_2D, GLuint(previous));
        return texture;
    };
    command.type = PreviewSceneCommand::EglTexture;
    command.image = QImage();
    command.eglFrame = remoteFrame;
    commands[0] = command;
    segment->setCommands(commands);
    timer.restart();
    bool remoteVisible = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = view.grabWindow();
        if (!frame.isNull() && frame.pixelColor(8, 8) == QColor(Qt::magenta)) {
            remoteVisible = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!remoteVisible) {
        std::fprintf(stderr, "C++ segment did not render the imported remote texture\n");
        return 1;
    }

    PreviewSceneEglFramePtr filterFrame(new PreviewSceneEglFrame);
    filterFrame->frame.width = 3;
    filterFrame->frame.height = 1;
    filterFrame->importTexture = [](QString *) {
        const GLubyte pixels[] = {0, 0, 0, 0, 128, 0, 0, 128, 0, 255, 0, 255};
        GLuint texture = 0;
        glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 3, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        return texture;
    };
    QImage input(3, 1, QImage::Format_ARGB32_Premultiplied);
    input.setPixelColor(0, 0, Qt::transparent);
    input.setPixelColor(1, 0, QColor(255, 0, 0, 128));
    input.setPixelColor(2, 0, Qt::green);
    command.eglFrame = filterFrame;
    command.rect = QRectF(0, 0, 48, 16);
    command.sourceRect = QRectF(0, 0, 3, 1);
    command.clip = QRectF(8, 0, 32, 16);
    command.matrix = QTransform().translate(4, 4);
    command.opacity = 0.5;
    struct FilterCase { int mode; QColor color; };
    const FilterCase cases[] = {
        {PreviewSceneCommand::EglSrcIn, QColor(64, 128, 192, 128)},
        {PreviewSceneCommand::EglSrcIn, QColor(192, 24, 64, 200)},
        {PreviewSceneCommand::EglSrcAtop, QColor(64, 128, 192, 128)},
        {PreviewSceneCommand::NoEglFilter, QColor()}
    };
    for (const FilterCase &test : cases) {
        const int filter = test.mode;
        command.style = filter;
        command.color = test.color;
        commands[0] = command;
        segment->setCommands(commands);
        QImage expected(96, 32, QImage::Format_ARGB32_Premultiplied);
        expected.fill(Qt::blue);
        QImage tinted = input.copy();
        if (filter != PreviewSceneCommand::NoEglFilter) {
            QPainter tint(&tinted);
            tint.setCompositionMode(filter == PreviewSceneCommand::EglSrcIn
                ? QPainter::CompositionMode_SourceIn : QPainter::CompositionMode_SourceAtop);
            tint.fillRect(tinted.rect(), command.color);
        }
        QPainter reference(&expected);
        reference.translate(4, 4);
        reference.setClipRect(command.clip);
        reference.setOpacity(command.opacity);
        reference.drawImage(command.rect, tinted, command.sourceRect);
        reference.end();
        timer.restart();
        bool matches = false;
        do {
            app.processEvents(QEventLoop::AllEvents, 50);
            frame = view.grabWindow();
            matches = !frame.isNull();
            for (const QPoint point : {QPoint(6, 8), QPoint(14, 8), QPoint(26, 8),
                                       QPoint(42, 8), QPoint(48, 8)}) {
                if (!matches)
                    break;
                const QColor actual = frame.pixelColor(point), wanted = expected.pixelColor(point);
                matches = near(actual.red(), wanted.red()) && near(actual.green(), wanted.green()) &&
                          near(actual.blue(), wanted.blue()) && near(actual.alpha(), wanted.alpha());
            }
            if (matches)
                break;
            QThread::msleep(10);
        } while (timer.elapsed() < 5000);
        if (!matches) {
            std::fprintf(stderr, "GPU bitmap filter %d did not match the premultiplied reference\n", filter);
            return 1;
        }
    }

    typedef std::aligned_storage<sizeof(PreviewSceneEglFrame),
                                 alignof(PreviewSceneEglFrame)>::type FrameStorage;
    const std::shared_ptr<FrameStorage> storage(new FrameStorage);
    auto makeFrameInStorage = [storage](PreviewSceneEglFramePtr &source) {
        PreviewSceneEglFrame *placed = new (storage.get()) PreviewSceneEglFrame;
        placed->frame = source->frame;
        source->frame = {};
        return PreviewSceneEglFramePtr(placed, [storage](PreviewSceneEglFrame *value) {
            value->~PreviewSceneEglFrame();
        });
    };
    PreviewSceneEglFramePtr first = makeFrameInStorage(eglFrame);
    std::weak_ptr<PreviewSceneEglFrame> firstWeak = first;
    delete segment;
    view.rootObject()->setVisible(true);
    PreviewSceneImageItem *eglItem = view.rootObject()->findChild<PreviewSceneImageItem *>(
        QStringLiteral("eglBitmap"));
    if (!eglItem) {
        std::fprintf(stderr, "Unable to find EGL bitmap item\n");
        return 1;
    }
    eglItem->setNativeFrame(QVariant::fromValue(first));
    timer.restart();
    eglVisible = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = view.grabWindow();
        if (!frame.isNull() && frame.pixelColor(72, 8) == QColor(Qt::red)) {
            eglVisible = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!eglVisible) {
        std::fprintf(stderr, "First reused-address EGL frame was not rendered\n");
        return 1;
    }

    eglItem->setNativeFrame(QVariant());
    first.reset();
    if (firstWeak.expired()) {
        PreviewSceneEglFramePtr reused = makeFrameInStorage(nextEglFrame);
        eglItem->setNativeFrame(QVariant::fromValue(reused));
        timer.restart();
        do {
            app.processEvents(QEventLoop::AllEvents, 50);
            frame = view.grabWindow();
            if (!frame.isNull() && frame.pixelColor(72, 8) == QColor(Qt::magenta))
                break;
            QThread::msleep(10);
        } while (timer.elapsed() < 5000);
        const bool changed = !frame.isNull() && frame.pixelColor(72, 8) == QColor(Qt::magenta);
        if (!changed)
            std::fprintf(stderr, "EGL frame address reused before QSG synchronization; pixel=%s\n",
                         frame.isNull() ? "null" : qPrintable(frame.pixelColor(72, 8).name()));
        eglItem->setNativeFrame(QVariant());
        app.processEvents();
        reused.reset();
        return changed ? 0 : 1;
    }
    timer.restart();
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = view.grabWindow();
        if (firstWeak.expired() && !frame.isNull() &&
            frame.pixelColor(72, 8) == QColor(42, 180, 90))
            break;
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!firstWeak.expired()) {
        std::fprintf(stderr, "EGL frame remained held after replacing the QSG node (references=%ld)\n",
                     firstWeak.lock().use_count() - 1);
        return 1;
    }
    PreviewSceneEglFramePtr reused = makeFrameInStorage(nextEglFrame);
    eglItem->setNativeFrame(QVariant::fromValue(reused));
    timer.restart();
    bool reusedVisible = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = view.grabWindow();
        if (!frame.isNull() && frame.pixelColor(72, 8) == QColor(Qt::magenta)) {
            reusedVisible = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    eglItem->setNativeFrame(QVariant());
    app.processEvents();
    reused.reset();
    if (!reusedVisible) {
        std::fprintf(stderr, "Reused-address EGL frame did not render the new content\n");
        return 1;
    }
    return 0;
}
