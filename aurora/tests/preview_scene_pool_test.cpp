#include "../preview_scene_segment.h"
#include "../preview_scene_composition.h"
#include "../preview_scene_path_item.h"
#include "../native_scene_timings.h"

#include <QElapsedTimer>
#include <QAtomicInt>
#include <QDataStream>
#include <QEventLoop>
#include <QGuiApplication>
#include <QOpenGLContext>
#include <QOffscreenSurface>
#include <QOpenGLFunctions>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGNode>
#include <QSurfaceFormat>
#include <QThread>
#include <algorithm>
#include <cstdio>

class TestSegment : public PreviewSceneSegment
{
public:
    QSGNode *synchronize(QSGNode *node) { return updatePaintNode(node, nullptr); }
};

static PreviewSceneCommand rectangle(quint64 id, const QRectF &rect, const QColor &color)
{
    PreviewSceneCommand command;
    command.type = PreviewSceneCommand::Rectangle;
    command.identity << id;
    command.rect = rect;
    command.clip = QRectF(0, 0, 64, 64);
    command.color = color;
    return command;
}

static int testPoolLifetime()
{
    const int segmentsCount = 120;
    const int commandsCount = 10;
    QVector<TestSegment *> segments;
    QVector<QSGNode *> roots;
    NativeSceneTimings &timings = NativeSceneTimings::instance();
    for (int i = 0; i < segmentsCount; ++i) {
        TestSegment *segment = new TestSegment;
        PreviewSceneFrame commands;
        for (int j = 0; j < commandsCount; ++j) {
            PreviewSceneCommand command = rectangle(j, QRectF(j, 0, 1, 10), Qt::red);
            command.identity = QVector<quint64>() << 1 << quint64(i + 1) << 0 << quint64(j);
            commands.append(command);
        }
        segment->setCommands(commands);
        segments.append(segment);
        roots.append(segment->synchronize(nullptr));
    }
    timings.takeNodeCounts();
    timings.takeChurnCounts();
    for (int i = 0; i < segmentsCount; ++i) {
        PreviewSceneFrame commands;
        for (int j = 0; j < commandsCount; ++j) {
            PreviewSceneCommand command = rectangle(j, QRectF(j, 0, 1, 10), Qt::blue);
            command.identity = QVector<quint64>() << 1 << quint64(i + 1) << 0 << quint64(100 + j);
            commands.append(command);
        }
        segments[i]->setCommands(commands);
        roots[i] = segments[i]->synchronize(roots[i]);
    }
    NativeSceneTimings::NodeCounts counts = timings.takeNodeCounts();
    NativeSceneTimings::ChurnCounts churn = timings.takeChurnCounts();
    if (counts.created != 0 || counts.removed != 0 || churn.pooledReused != 1200) {
        std::fprintf(stderr, "Same-frame node reuse failed: created=%llu removed=%llu\n",
                     static_cast<unsigned long long>(counts.created),
                     static_cast<unsigned long long>(counts.removed));
        return 1;
    }
    for (int i = 0; i < segmentsCount; ++i) {
        PreviewSceneFrame commands;
        for (int j = 0; j < commandsCount; ++j) {
            PreviewSceneCommand command = rectangle(j, QRectF(j, 0, 1, 10), Qt::green);
            command.identity = QVector<quint64>() << 1 << quint64(i + 1) << 0 << quint64(200 + j);
            commands.append(command);
        }
        segments[i]->setCommands(commands);
        roots[i] = segments[i]->synchronize(roots[i]);
    }
    counts = timings.takeNodeCounts();
    churn = timings.takeChurnCounts();
    if (counts.created != 0 || counts.removed != 0 || churn.pooledReused != 1200) {
        std::fprintf(stderr, "Repeated same-frame reuse failed: created=%llu removed=%llu reused=%llu\n",
                     static_cast<unsigned long long>(counts.created),
                     static_cast<unsigned long long>(counts.removed),
                     static_cast<unsigned long long>(churn.pooledReused));
        return 1;
    }
    for (int i = 0; i < segmentsCount; ++i) {
        PreviewSceneFrame commands = segments[i]->commands();
        for (int j = 0; j < commandsCount; ++j) {
            PreviewSceneCommand command = rectangle(j, QRectF(j, 0, 1, 10), Qt::red);
            command.identity = QVector<quint64>() << 1 << quint64(i + 1) << 0 << quint64(300 + j);
            commands.append(command);
        }
        segments[i]->setCommands(commands);
        roots[i] = segments[i]->synchronize(roots[i]);
    }
    timings.takeNodeCounts();
    timings.takeChurnCounts();
    for (int i = 0; i < segmentsCount; ++i) {
        PreviewSceneFrame commands = segments[i]->commands();
        commands.resize(commandsCount);
        segments[i]->setCommands(commands);
        roots[i] = segments[i]->synchronize(roots[i]);
    }
    counts = timings.takeNodeCounts();
    if (counts.created != 0 || counts.removed != 944) {
        std::fprintf(stderr, "Global pool cap failed: created=%llu removed=%llu\n",
                     static_cast<unsigned long long>(counts.created),
                     static_cast<unsigned long long>(counts.removed));
        return 1;
    }
    timings.takeChurnCounts();
    for (int i = 0; i < segmentsCount; ++i) {
        PreviewSceneFrame commands = segments[i]->commands();
        for (int j = 0; j < commandsCount; ++j) {
            PreviewSceneCommand command = rectangle(j, QRectF(j, 0, 1, 10), Qt::blue);
            command.identity = QVector<quint64>() << 1 << quint64(i + 1) << 0 << quint64(400 + j);
            commands.append(command);
        }
        segments[i]->setCommands(commands);
        roots[i] = segments[i]->synchronize(roots[i]);
    }
    counts = timings.takeNodeCounts();
    churn = timings.takeChurnCounts();
    if (counts.created != 944 || counts.removed != 0 || churn.pooledReused != 256) {
        std::fprintf(stderr, "Global pool reuse failed: created=%llu removed=%llu reused=%llu\n",
                     static_cast<unsigned long long>(counts.created),
                     static_cast<unsigned long long>(counts.removed),
                     static_cast<unsigned long long>(churn.pooledReused));
        return 1;
    }
    for (int i = 0; i < segmentsCount; ++i) {
        delete roots[i];
        delete segments[i];
    }
    timings.takeNodeCounts();
    timings.takeChurnCounts();
    TestSegment recycled;
    PreviewSceneCommand command = rectangle(1, QRectF(0, 0, 10, 10), Qt::red);
    command.identity = QVector<quint64>() << 1 << 99 << 0 << 1;
    recycled.setCommands(PreviewSceneFrame() << command);
    QSGNode *root = recycled.synchronize(nullptr);
    timings.takeNodeCounts();
    command.identity[3] = 2;
    recycled.setCommands(PreviewSceneFrame() << command);
    root = recycled.synchronize(root);
    counts = timings.takeNodeCounts();
    delete root;
    if (counts.created != 0 || counts.removed != 0) {
        std::fprintf(stderr, "Global pool reservations were not released after segment destruction\n");
        return 1;
    }
    TestSegment missing;
    command.type = PreviewSceneCommand::Bitmap;
    command.image = QImage(2, 2, QImage::Format_ARGB32_Premultiplied);
    missing.setCommands(PreviewSceneFrame() << command);
    root = missing.synchronize(nullptr);
    timings.takeNodeCounts();
    command.type = PreviewSceneCommand::Rectangle;
    command.identity[3] = 3;
    missing.setCommands(PreviewSceneFrame() << command);
    root = missing.synchronize(root);
    counts = timings.takeNodeCounts();
    delete root;
    if (counts.created != 1 || counts.removed != 1) {
        std::fprintf(stderr, "A node without content was incorrectly retained\n");
        return 1;
    }
    return 0;
}

static QSGGeometryNode *commandGeometry(QSGNode *node)
{
    while (node && node->type() != QSGNode::GeometryNodeType)
        node = node->firstChild();
    return static_cast<QSGGeometryNode *>(node);
}

static QSGGeometryNode *shapeGeometry(QSGNode *root)
{
    return commandGeometry(root ? root->firstChild() : nullptr);
}

static QSGGeometryNode *nextShapeGeometry(QSGNode *root)
{
    return commandGeometry(root && root->firstChild() ? root->firstChild()->nextSibling() : nullptr);
}

static int testPoolGeometry()
{
    TestSegment segment;
    PreviewSceneCommand old = rectangle(1, QRectF(1.25, 2.5, 15.75, 12.25), Qt::red);
    old.identity = QVector<quint64>() << 1 << 10 << 0 << 1;
    struct Pixels { uchar *data; QAtomicInt *released; };
    QAtomicInt released(0);
    Pixels *pixels = new Pixels{new uchar[16], &released};
    old.image = QImage(pixels->data, 2, 2, 8, QImage::Format_ARGB32_Premultiplied,
                       [](void *info) {
                           Pixels *value = static_cast<Pixels *>(info);
                           delete[] value->data;
                           value->released->ref();
                           delete value;
                       }, pixels);
    old.eglFrame = std::make_shared<PreviewSceneEglFrame>();
    std::weak_ptr<PreviewSceneEglFrame> weakFrame = old.eglFrame;
    segment.setCommands(PreviewSceneFrame() << old);
    QSGNode *root = segment.synchronize(nullptr);
    old.image = QImage();
    old.eglFrame.reset();
    QSGGeometryNode *original = shapeGeometry(root);
    if (!original || !original->geometry()) {
        std::fprintf(stderr, "Initial rectangle geometry missing\n");
        delete root;
        return 1;
    }
    PreviewSceneCommand alternate = old;
    alternate.identity[1] = 20;
    segment.setCommands(PreviewSceneFrame() << alternate);
    root = segment.synchronize(root);
    if (released.load() != 1 || !weakFrame.expired()) {
        std::fprintf(stderr, "Retained rectangle held unrelated image or EGL resources\n");
        delete root;
        return 1;
    }
    PreviewSceneCommand next = old;
    next.identity[1] = 30;
    next.rect = QRectF(7.5, 3.125, 22.25, 10.75);
    next.color = Qt::green;
    next.matrix.translate(2.5, 3);
    next.opacity = 0.6;
    next.clip = QRectF(0, 0, 30, 30);
    NativeSceneTimings::instance().takeChurnCounts();
    segment.setCommands(PreviewSceneFrame() << next);
    root = segment.synchronize(root);
    const NativeSceneTimings::ChurnCounts changedCounts =
        NativeSceneTimings::instance().takeChurnCounts();
    QSGGeometryNode *reused = shapeGeometry(root);
    TestSegment fresh;
    fresh.setCommands(PreviewSceneFrame() << next);
    QSGNode *freshRoot = fresh.synchronize(nullptr);
    QSGGeometryNode *expected = shapeGeometry(freshRoot);
    bool matches = reused && expected &&
        reused->geometry()->vertexCount() == expected->geometry()->vertexCount();
    if (matches) {
        const QSGGeometry::Point2D *actualPoints = reused->geometry()->vertexDataAsPoint2D();
        const QSGGeometry::Point2D *expectedPoints = expected->geometry()->vertexDataAsPoint2D();
        for (int i = 0; i < reused->geometry()->vertexCount(); ++i) {
            if (actualPoints[i].x != expectedPoints[i].x ||
                actualPoints[i].y != expectedPoints[i].y)
                matches = false;
        }
    }
    delete freshRoot;
    delete root;
    if (!matches || changedCounts.pooledReused != 1 || changedCounts.pooledGeometryReused != 0) {
        std::fprintf(stderr, "Changed rectangle geometry differs from a fresh node\n");
        return 1;
    }
    TestSegment matching;
    PreviewSceneCommand a = rectangle(1, QRectF(1, 2, 5, 6), Qt::red);
    PreviewSceneCommand b = rectangle(2, QRectF(20, 10, 12, 8), Qt::blue);
    a.identity = QVector<quint64>() << 1 << 10 << 0 << 1;
    b.identity = QVector<quint64>() << 1 << 20 << 0 << 1;
    matching.setCommands(PreviewSceneFrame() << a << b);
    root = matching.synchronize(nullptr);
    QSGGeometryNode *geometryA = shapeGeometry(root);
    QSGGeometryNode *geometryB = nextShapeGeometry(root);
    a.identity[1] = 110;
    b.identity[1] = 120;
    matching.setCommands(PreviewSceneFrame() << a << b);
    root = matching.synchronize(root);
    a.identity[1] = 210;
    b.identity[1] = 220;
    NativeSceneTimings::instance().takeChurnCounts();
    matching.setCommands(PreviewSceneFrame() << b << a);
    root = matching.synchronize(root);
    const NativeSceneTimings::ChurnCounts matchingCounts =
        NativeSceneTimings::instance().takeChurnCounts();
    matches = geometryA && geometryB && shapeGeometry(root) == geometryB &&
        nextShapeGeometry(root) == geometryA && matchingCounts.pooledReused == 2 &&
        matchingCounts.pooledGeometryReused == 2;
    delete root;
    if (!matches) {
        std::fprintf(stderr, "Matching pooled rectangles did not retain their geometry\n");
        return 1;
    }
    return 0;
}

static QImage grabScene(QQuickWindow &window)
{
    QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
    return window.grabWindow();
}

static int testPoolRectanglePixels()
{
    QQuickWindow window;
    QSurfaceFormat format = window.format();
    format.setStencilBufferSize(8);
    window.setFormat(format);
    window.setColor(Qt::black);
    window.resize(64, 64);
    window.show();
    QElapsedTimer exposure;
    exposure.start();
    while (!window.isExposed() && exposure.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        QThread::msleep(10);
    }
    if (!window.isExposed())
        return 1;
    PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
    segment->setSize(window.size());
    for (int frame = 0; frame < 20; ++frame) {
        PreviewSceneFrame commands;
        for (int i = 0; i < 12; ++i) {
            const qreal x = qreal((i * 13 + frame * 3) % 46) + 0.125 * (i % 4);
            const qreal y = qreal((i * 9 + frame * 5) % 46) + 0.25 * (frame % 3);
            PreviewSceneCommand command = rectangle(i, QRectF(x, y, 4.5 + i % 7, 7.25 + frame % 6),
                                                     QColor::fromRgb((i * 61) % 256,
                                                                     (frame * 37) % 256,
                                                                     (i * 23 + frame * 11) % 256,
                                                                     180 + i % 76));
            command.identity = QVector<quint64>() << 1 << quint64(frame * 100 + i + 1) << 0 << 1;
            command.opacity = 0.55 + (i % 4) * 0.1;
            command.matrix.translate((frame % 4) * 0.25, (i % 3) * 0.5);
            command.clip = QRectF(i % 5, frame % 5, 50, 50);
            if ((i + frame) % 3 == 0)
                command.clipPath.addEllipse(QRectF(2, 2, 50, 50));
            if ((i + frame) % 2 == 0) {
                command.linearGradient.enabled = true;
                command.linearGradient.equation = QVector3D(0.02f, 0.01f, 0);
                command.linearGradient.first = command.color;
                command.linearGradient.last = Qt::blue;
                command.linearGradient.paintAlpha = 0.75;
            }
            commands.append(command);
        }
        NativeSceneTimings::instance().takeChurnCounts();
        segment->setVisible(true);
        segment->setCommands(commands);
        const QImage reused = grabScene(window);
        const NativeSceneTimings::ChurnCounts churn = NativeSceneTimings::instance().takeChurnCounts();
        segment->setVisible(false);
        PreviewSceneSegment *fresh = new PreviewSceneSegment(window.contentItem());
        fresh->setSize(window.size());
        fresh->setCommands(commands);
        const QImage expected = grabScene(window);
        delete fresh;
        if (reused.isNull() || reused != expected ||
            (frame >= 2 && churn.pooledReused != 12)) {
            std::fprintf(stderr, "Pooled rectangle pixels differ at frame %d, reused=%llu\n",
                         frame, static_cast<unsigned long long>(churn.pooledReused));
            delete segment;
            return 1;
        }
    }
    delete segment;
    return 0;
}

struct TrackedPixels
{
    uchar *data;
    QAtomicInt *released;
};

static void releaseTrackedPixels(void *info)
{
    TrackedPixels *tracked = static_cast<TrackedPixels *>(info);
    delete[] tracked->data;
    tracked->released->ref();
    delete tracked;
}

static PreviewSceneEglFramePtr makeEglFrame(QOpenGLContext &producer,
                                            QOffscreenSurface &surface,
                                            const QColor &color)
{
    if (!producer.makeCurrent(&surface)) {
        std::fprintf(stderr, "EGL producer context unavailable\n");
        return PreviewSceneEglFramePtr();
    }
    EGLDisplay display = eglGetCurrentDisplay();
    EGLSurface target = eglGetCurrentSurface(EGL_DRAW);
    EGLint width = 0, height = 0;
    if (display == EGL_NO_DISPLAY || target == EGL_NO_SURFACE ||
        !eglQuerySurface(display, target, EGL_WIDTH, &width) ||
        !eglQuerySurface(display, target, EGL_HEIGHT, &height)) {
        std::fprintf(stderr, "EGL producer surface unavailable\n");
        producer.doneCurrent();
        return PreviewSceneEglFramePtr();
    }
    QOpenGLFunctions *gl = producer.functions();
    gl->glClearColor(color.redF(), color.greenF(), color.blueF(), 1);
    gl->glClear(GL_COLOR_BUFFER_BIT);
    PreviewSceneEglFramePtr result = std::make_shared<PreviewSceneEglFrame>();
    char error[160] = {};
    const AuroraEglFrameResult status = aurora_egl_frame_capture(
        display, target, width, height, 0, &result->frame, error, sizeof(error));
    producer.doneCurrent();
    if (status != AURORA_EGL_FRAME_READY) {
        std::fprintf(stderr, "EGL frame capture failed: %s\n", error);
        return PreviewSceneEglFramePtr();
    }
    return result;
}

static int testPoolEgl()
{
    QQuickWindow window;
    QAtomicInt invalidated(0);
    QObject::connect(&window, &QQuickWindow::sceneGraphInvalidated, &window,
                     [&invalidated]() { invalidated.ref(); }, Qt::DirectConnection);
    window.setPersistentOpenGLContext(false);
    window.setPersistentSceneGraph(false);
    window.setColor(Qt::black);
    window.resize(64, 64);
    window.show();
    QElapsedTimer exposure;
    exposure.start();
    while (!window.isExposed() && exposure.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        QThread::msleep(10);
    }
    if (!window.isExposed()) {
        std::fprintf(stderr, "EGL consumer window was not exposed\n");
        return 1;
    }
    QOffscreenSurface surface;
    surface.setFormat(window.format());
    surface.create();
    QOpenGLContext producer;
    producer.setFormat(window.format());
    if (!surface.isValid() || !producer.create() || !producer.isOpenGLES()) {
        std::fprintf(stderr, "EGL producer creation failed\n");
        return 1;
    }
    PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
    segment->setSize(window.size());
    std::weak_ptr<PreviewSceneEglFrame> weak;
    {
        PreviewSceneEglFramePtr frame = makeEglFrame(producer, surface, Qt::red);
        if (!frame) {
            delete segment;
            return 1;
        }
        weak = frame;
        PreviewSceneCommand command = rectangle(1, QRectF(5, 5, 40, 40), Qt::white);
        command.type = PreviewSceneCommand::EglTexture;
        command.identity = QVector<quint64>() << 1 << 10 << 0 << 1;
        command.eglFrame = frame;
        segment->setCommands(PreviewSceneFrame() << command);
        const QImage rendered = grabScene(window);
        if (rendered.isNull() || rendered.pixelColor(20, 20) != QColor(Qt::red)) {
            std::fprintf(stderr, "Real EGL frame did not render red\n");
            delete segment;
            return 1;
        }
    }
    PreviewSceneCommand shape = rectangle(1, QRectF(5, 5, 40, 40), Qt::blue);
    shape.identity = QVector<quint64>() << 1 << 20 << 0 << 1;
    segment->setCommands(PreviewSceneFrame() << shape);
    grabScene(window);
    if (!weak.expired()) {
        std::fprintf(stderr, "Pooled node retained the EGL frame\n");
        delete segment;
        return 1;
    }
    PreviewSceneEglFramePtr next = makeEglFrame(producer, surface, Qt::green);
    if (!next) {
        delete segment;
        return 1;
    }
    PreviewSceneCommand command = rectangle(1, QRectF(5, 5, 40, 40), Qt::white);
    command.type = PreviewSceneCommand::EglTexture;
    command.identity = QVector<quint64>() << 1 << 30 << 0 << 1;
    command.eglFrame = next;
    NativeSceneTimings::instance().takeChurnCounts();
    segment->setCommands(PreviewSceneFrame() << command);
    const QImage reused = grabScene(window);
    const NativeSceneTimings::ChurnCounts churn = NativeSceneTimings::instance().takeChurnCounts();
    if (reused.isNull() || reused.pixelColor(20, 20) != QColor(Qt::green) ||
        churn.pooledReused != 1) {
        std::fprintf(stderr, "Reused EGL node did not render green\n");
        delete segment;
        return 1;
    }
    segment->setVisible(false);
    PreviewSceneSegment *fresh = new PreviewSceneSegment(window.contentItem());
    fresh->setSize(window.size());
    fresh->setCommands(PreviewSceneFrame() << command);
    const QImage expected = grabScene(window);
    delete fresh;
    if (expected.isNull() || reused != expected) {
        std::fprintf(stderr, "Reused EGL pixels differ from a fresh node\n");
        delete segment;
        return 1;
    }
    std::weak_ptr<PreviewSceneEglFrame> nextWeak = next;
    next.reset();
    command.eglFrame.reset();
    segment->setVisible(true);
    if (!QCoreApplication::arguments().contains(QStringLiteral("--skip-invalidation"))) {
        window.hide();
        window.releaseResources();
        QElapsedTimer timer;
        timer.start();
        while (!invalidated.load() && timer.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
            QThread::msleep(10);
        }
        if (!invalidated.load()) {
            std::fprintf(stderr, "EGL scene graph was not invalidated\n");
            delete segment;
            return 1;
        }
        window.show();
        exposure.restart();
        while (!window.isExposed() && exposure.elapsed() < 5000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
            QThread::msleep(10);
        }
        const QImage recreated = grabScene(window);
        if (!window.isExposed() || recreated.isNull() || recreated != expected) {
            std::fprintf(stderr, "EGL frame did not survive context invalidation\n");
            delete segment;
            return 1;
        }
    }
    shape.identity[1] = 40;
    segment->setCommands(PreviewSceneFrame() << shape);
    grabScene(window);
    if (!nextWeak.expired()) {
        std::fprintf(stderr, "EGL frame was retained after context recreation\n");
        delete segment;
        return 1;
    }
    delete segment;
    return 0;
}

static int testPoolPixels()
{
    QQuickWindow window;
    QAtomicInt invalidated(0);
    QObject::connect(&window, &QQuickWindow::sceneGraphInvalidated, &window,
                     [&invalidated]() { invalidated.ref(); }, Qt::DirectConnection);
    window.setPersistentOpenGLContext(false);
    window.setPersistentSceneGraph(false);
    QSurfaceFormat format = window.format();
    format.setStencilBufferSize(8);
    window.setFormat(format);
    window.setColor(Qt::black);
    window.resize(64, 64);
    window.show();
    QElapsedTimer exposure;
    exposure.start();
    while (!window.isExposed() && exposure.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        QThread::msleep(10);
    }
    if (!window.isExposed()) {
        std::fprintf(stderr, "GLES window was not exposed\n");
        return 1;
    }
    PreviewSceneCommand shape = rectangle(1, QRectF(5, 5, 40, 40), Qt::red);
    shape.identity = QVector<quint64>() << 1 << 10 << 0 << 1;
    PreviewSceneCommand bitmap = rectangle(2, QRectF(20, 20, 20, 20), Qt::white);
    bitmap.type = PreviewSceneCommand::Bitmap;
    bitmap.identity = QVector<quint64>() << 1 << 20 << 0 << 1;
    bitmap.image = QImage(2, 2, QImage::Format_ARGB32_Premultiplied);
    bitmap.image.fill(Qt::yellow);
    bitmap.bitmapId = 1;
    bitmap.bitmapVersion = 1;
    PreviewSceneCommand text = rectangle(3, QRectF(), Qt::white);
    text.type = PreviewSceneCommand::Text;
    text.identity = QVector<quint64>() << 1 << 30 << 0 << 1;
    text.text = QStringLiteral("A");
    text.textX = 2;
    text.baseline = 60;
    text.fontSize = 14;
    PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
    segment->setSize(window.size());
    segment->setCommands(PreviewSceneFrame() << shape << bitmap << text);
    const QImage initial = grabScene(window);
    if (initial.isNull() || initial.pixelColor(10, 10) != QColor(Qt::red) ||
        initial.pixelColor(25, 25) != QColor(Qt::yellow) ||
        !window.openglContext() || !window.openglContext()->isOpenGLES()) {
        std::fprintf(stderr, "Initial scene or GLES context unavailable\n");
        delete segment;
        return 1;
    }
    PreviewSceneCommand middleShape = shape;
    middleShape.identity[1] = 110;
    PreviewSceneCommand middleBitmap = bitmap;
    middleBitmap.identity[1] = 120;
    PreviewSceneCommand middleText = text;
    middleText.identity[1] = 130;
    segment->setCommands(PreviewSceneFrame() << middleShape << middleBitmap << middleText);
    if (grabScene(window).isNull()) {
        delete segment;
        return 1;
    }

    shape.identity[1] = 210;
    shape.clipPath.addEllipse(QRectF(0, 0, 50, 50));
    shape.matrix.translate(1, 2);
    shape.opacity = 0.75;
    shape.linearGradient.enabled = true;
    shape.linearGradient.equation = QVector3D(1.0f / 40.0f, 0, 0);
    shape.linearGradient.first = QColor(Qt::red);
    shape.linearGradient.last = QColor(Qt::green);
    shape.linearGradient.paintAlpha = 1;
    bitmap.identity[1] = 220;
    bitmap.image.fill(Qt::blue);
    ++bitmap.bitmapVersion;
    text.identity[1] = 230;
    text.text = QStringLiteral("B");
    const PreviewSceneFrame after = PreviewSceneFrame() << bitmap << shape << text;
    NativeSceneTimings::instance().takeChurnCounts();
    segment->setCommands(after);
    const QImage updated = grabScene(window);
    const NativeSceneTimings::ChurnCounts churn = NativeSceneTimings::instance().takeChurnCounts();
    if (updated.isNull() || churn.pooledReused != 3) {
        std::fprintf(stderr, "Expected three actual pooled QSG nodes\n");
        delete segment;
        return 1;
    }
    segment->setVisible(false);
    PreviewSceneSegment *fresh = new PreviewSceneSegment(window.contentItem());
    fresh->setSize(window.size());
    fresh->setCommands(after);
    const QImage expected = grabScene(window);
    delete fresh;
    segment->setVisible(true);
    if (expected.isNull() || expected != updated) {
        std::fprintf(stderr, "Pooled scene differs from freshly rendered GLES pixels\n");
        delete segment;
        return 1;
    }

    bitmap.type = PreviewSceneCommand::Ellipse;
    bitmap.color = Qt::green;
    bitmap.identity[1] = 320;
    shape.identity[1] = 310;
    shape.clipPath = QPainterPath();
    shape.clip = QRectF(0, 0, 20, 64);
    shape.linearGradient.enabled = false;
    text.identity[1] = 330;
    text.text = QStringLiteral("C");
    const PreviewSceneFrame final = PreviewSceneFrame() << shape << bitmap << text;
    NativeSceneTimings::instance().takeChurnCounts();
    segment->setCommands(final);
    const QImage updatedAgain = grabScene(window);
    const NativeSceneTimings::ChurnCounts more = NativeSceneTimings::instance().takeChurnCounts();
    segment->setVisible(false);
    fresh = new PreviewSceneSegment(window.contentItem());
    fresh->setSize(window.size());
    fresh->setCommands(final);
    const QImage expectedAgain = grabScene(window);
    delete fresh;
    if (more.pooledReused != 3 || updatedAgain.isNull() ||
        updatedAgain != expectedAgain) {
        std::fprintf(stderr, "Pooled changed type or clipping differs from fresh GLES pixels\n");
        delete segment;
        return 1;
    }
    segment->setVisible(true);
    QAtomicInt imageReleased(0);
    {
        TrackedPixels *tracked = new TrackedPixels{new uchar[16], &imageReleased};
        PreviewSceneCommand temporary = bitmap;
        temporary.type = PreviewSceneCommand::Bitmap;
        temporary.identity[1] = 999;
        temporary.image = QImage(tracked->data, 2, 2, 8, QImage::Format_ARGB32_Premultiplied,
                                 releaseTrackedPixels, tracked);
        temporary.image.fill(Qt::cyan);
        segment->setCommands(PreviewSceneFrame() << temporary);
        if (grabScene(window).isNull()) {
            std::fprintf(stderr, "Tracked bitmap could not be rendered\n");
            delete segment;
            return 1;
        }
    }
    segment->setCommands(final);
    grabScene(window);
    if (imageReleased.load() != 1) {
        std::fprintf(stderr, "Pooled node retained bitmap pixels\n");
        delete segment;
        return 1;
    }
    if (QCoreApplication::arguments().contains(QStringLiteral("--skip-invalidation"))) {
        delete segment;
        return 0;
    }
    window.hide();
    window.releaseResources();
    QElapsedTimer invalidation;
    invalidation.start();
    while (!invalidated.load() && invalidation.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        QThread::msleep(10);
    }
    if (!invalidated.load()) {
        std::fprintf(stderr, "Scene graph context was not invalidated\n");
        delete segment;
        return 1;
    }
    window.show();
    exposure.restart();
    while (!window.isExposed() && exposure.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 100);
        QThread::msleep(10);
    }
    const QImage recreated = grabScene(window);
    if (!window.isExposed() || recreated.isNull() || recreated != expectedAgain) {
        std::fprintf(stderr, "Scene differs after context invalidation\n");
        delete segment;
        return 1;
    }
    PreviewSceneFrame alternate = final;
    for (PreviewSceneCommand &command : alternate)
        command.identity[1] += 1000;
    segment->setCommands(alternate);
    grabScene(window);
    NativeSceneTimings::instance().takeChurnCounts();
    segment->setCommands(final);
    const QImage recycled = grabScene(window);
    const NativeSceneTimings::ChurnCounts afterInvalidation =
        NativeSceneTimings::instance().takeChurnCounts();
    delete segment;
    if (recycled.isNull() || recycled != expectedAgain ||
        afterInvalidation.pooledReused != 3) {
        std::fprintf(stderr, "Pool did not recover correctly after context invalidation\n");
        return 1;
    }
    return 0;
}
int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_UseOpenGLES);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    const QStringList args = QCoreApplication::arguments();
    if (args.contains(QStringLiteral("--lifetime"))) return testPoolLifetime();
    if (args.contains(QStringLiteral("--geometry")) || args.contains(QStringLiteral("--pool-geometry")))
        return testPoolGeometry();
    if (args.contains(QStringLiteral("--rectangle-pixels"))) return testPoolRectanglePixels();
    if (args.contains(QStringLiteral("--pixels"))) return testPoolPixels();
    if (args.contains(QStringLiteral("--egl"))) return testPoolEgl();
    std::fprintf(stderr, "Specify a pool test to run\n");
    return 1;
}
