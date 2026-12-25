#include "../preview_scene_segment.h"
#include "../preview_scene_composition.h"
#include "../preview_scene_path_item.h"
#include "../native_scene_timings.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QPainter>
#include <QQuickWindow>
#include <QSGClipNode>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGNode>
#include <QSGSimpleRectNode>
#include <QSurfaceFormat>
#include <QThread>
#include <qqml.h>
#include <cmath>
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

class CompositionTestControl : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QVariant command READ command WRITE setCommand)
    Q_PROPERTY(QColor color READ color WRITE setColor)
    Q_PROPERTY(bool controlReady READ controlReady WRITE setControlReady NOTIFY controlReadyChanged)

public:
    CompositionTestControl() { setFlag(ItemHasContents, true); }

    QVariant command() const { return m_command; }
    QColor color() const { return m_color; }
    bool controlReady() const { return m_controlReady; }
    int commandUpdates() const { return m_commandUpdates; }

    void setCommand(const QVariant &command)
    {
        ++m_commandUpdates;
        m_command = command;
        const QVariantMap data = command.toMap();
        const QVariantList rect = data.value(QStringLiteral("rect")).toList();
        if (rect.size() == 4) {
            if (!m_visual) {
                m_visual = new CompositionTestControl;
                m_visual->setParent(this);
                m_visual->setParentItem(this);
            }
            m_visual->setPosition(QPointF(rect[0].toReal(), rect[1].toReal()));
            m_visual->setSize(QSizeF(rect[2].toReal(), rect[3].toReal()));
        }
        const QColor commandColor = data.value(QStringLiteral("color")).value<QColor>();
        if (commandColor.isValid() && m_visual)
            m_visual->setColor(commandColor);
    }

    void setColor(const QColor &color)
    {
        m_color = color;
        update();
    }

    void setControlReady(bool ready)
    {
        if (m_controlReady == ready)
            return;
        m_controlReady = ready;
        emit controlReadyChanged();
    }

signals:
    void controlReadyChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override
    {
        QSGSimpleRectNode *node = static_cast<QSGSimpleRectNode *>(oldNode);
        if (!node)
            node = new QSGSimpleRectNode;
        node->setRect(boundingRect());
        node->setColor(m_color);
        return node;
    }

private:
    QVariant m_command;
    CompositionTestControl *m_visual = nullptr;
    QColor m_color = Qt::transparent;
    bool m_controlReady = true;
    int m_commandUpdates = 0;
};

static void registerCompositionTestTypes()
{
    static bool registered = false;
    if (registered)
        return;
    qmlRegisterType<CompositionTestControl>("NativeSceneTest", 1, 0, "CompositionTestControl");
    registered = true;
}

int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_UseOpenGLES);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    registerCompositionTestTypes();

    QPainterPath original;
    original.moveTo(20, 20);
    original.lineTo(30, 30);
    QPainterPath nearby;
    nearby.moveTo(qreal(20.0001), 20);
    nearby.lineTo(30, 30);
    QPainterPath oppositeFill = original;
    oppositeFill.setFillRule(Qt::WindingFill);
    if (!previewSceneSameClipPath(original, original) ||
        previewSceneSameClipPath(original, nearby) ||
        previewSceneSameClipPath(original, oppositeFill)) {
        std::fprintf(stderr, "Clip path cache must compare exact elements and fill rules\n");
        return 1;
    }
    {
        QPainterPath large;
        large.moveTo(100, 0);
        for (int i = 1; i < 4200; ++i) {
            const double angle = i * 6.283185307179586 / 4200;
            large.lineTo(100 * std::cos(angle), 100 * std::sin(angle));
        }
        large.closeSubpath();
        PreviewSceneCommand a = rectangle(2001, QRectF(-100, -100, 200, 200), Qt::red);
        a.clip = QRectF(-100, -100, 200, 200);
        a.clipPath = large;
        PreviewSceneCommand b = a;
        b.identity[0] = 2002;
        TestSegment segment;
        segment.setCommands(PreviewSceneFrame() << a << b);
        QSGNode *root = segment.synchronize(nullptr);
        QSGNode *first = root ? root->firstChild() : nullptr;
        QSGNode *second = first ? first->nextSibling() : nullptr;
        QSGClipNode *clipA = first ? static_cast<QSGClipNode *>(first->firstChild()) : nullptr;
        QSGClipNode *clipB = second ? static_cast<QSGClipNode *>(second->firstChild()) : nullptr;
        const QSGGeometry *geometryA = clipA ? clipA->geometry() : nullptr;
        const QSGGeometry *geometryB = clipB ? clipB->geometry() : nullptr;
        bool same = large.elementCount() > 4096 && geometryA && geometryB &&
                    geometryA->vertexCount() > 0 && geometryA->vertexCount() == geometryB->vertexCount();
        for (int i = 0; same && i < geometryA->vertexCount(); ++i) {
            const QSGGeometry::Point2D x = geometryA->vertexDataAsPoint2D()[i];
            const QSGGeometry::Point2D y = geometryB->vertexDataAsPoint2D()[i];
            same = x.x == y.x && x.y == y.y;
        }
        delete root;
        if (!same) {
            std::fprintf(stderr, "Large uncached clips did not preserve their geometry\n");
            return 1;
        }
    }

    NativeSceneTimings &timings = NativeSceneTimings::instance();
    timings.takeNodeCounts();
    TestSegment countedA;
    TestSegment countedB;
    PreviewSceneCommand visible = rectangle(100, QRectF(0, 0, 10, 10), Qt::red);
    PreviewSceneCommand hidden = rectangle(101, QRectF(0, 0, 10, 10), Qt::blue);
    hidden.opacity = 0;
    countedA.setCommands(PreviewSceneFrame() << visible << hidden);
    countedB.setCommands(PreviewSceneFrame() << visible);
    QSGNode *countedRootA = countedA.synchronize(nullptr);
    QSGNode *countedRootB = countedB.synchronize(nullptr);
    NativeSceneTimings::NodeCounts counts = timings.takeNodeCounts();
    if (counts.created != 3 || counts.removed != 0 || counts.hidden != 1) {
        std::fprintf(stderr, "Scene node counts did not aggregate segments\n");
        return 1;
    }
    countedA.setCommands(PreviewSceneFrame() << visible);
    countedRootA = countedA.synchronize(countedRootA);
    delete countedRootB;
    counts = timings.takeNodeCounts();
    if (counts.created != 0 || counts.removed != 1 || counts.hidden != 0) {
        std::fprintf(stderr, "Scene node counts missed a removed node or segment\n");
        return 1;
    }
    delete countedRootA;
    counts = timings.takeNodeCounts();
    if (counts.created != 0 || counts.removed != 2 || counts.hidden != 0) {
        std::fprintf(stderr, "Scene node counts missed the last removed segment\n");
        return 1;
    }
    timings.takeChurnCounts();
    TestSegment *diagnostic = new TestSegment;
    PreviewSceneCommand rootCommand = rectangle(1, QRectF(0, 0, 10, 10), Qt::red);
    rootCommand.identity = QVector<quint64>() << 0 << 5;
    PreviewSceneCommand nodeCommand = rectangle(2, QRectF(0, 0, 10, 10), Qt::green);
    nodeCommand.identity = QVector<quint64>() << 1 << 42 << 0 << 2;
    PreviewSceneCommand repeatCommand = nodeCommand;
    repeatCommand.identity[2] = 1;
    PreviewSceneCommand otherCommand = rectangle(9, QRectF(0, 0, 10, 10), Qt::blue);
    diagnostic->setCommands(PreviewSceneFrame() << rootCommand << nodeCommand
                                                << repeatCommand << otherCommand);
    QSGNode *diagnosticRoot = diagnostic->synchronize(nullptr);
    NativeSceneTimings::ChurnCounts churn = timings.takeChurnCounts();
    if (churn.segmentItemsCreated != 1 || churn.rootsCreated != 1 ||
        churn.created[NativeSceneTimings::RootCommand] != 1 ||
        churn.created[NativeSceneTimings::NodeCommand] != 2 ||
        churn.created[NativeSceneTimings::OtherCommand] != 1 ||
        churn.repeatedCreated != 1) {
        std::fprintf(stderr, "Scene churn did not classify created command identities\n");
        return 1;
    }
    diagnostic->setCommands(PreviewSceneFrame() << nodeCommand << repeatCommand << nodeCommand);
    diagnosticRoot = diagnostic->synchronize(diagnosticRoot);
    churn = timings.takeChurnCounts();
    if (churn.removed[NativeSceneTimings::RootCommand] != 0 ||
        churn.removed[NativeSceneTimings::OtherCommand] != 0 ||
        churn.removedWithRoot[NativeSceneTimings::RootCommand] != 0 ||
        churn.created[NativeSceneTimings::NodeCommand] != 0 ||
        churn.pooledReused != 1 || churn.duplicateKeys != 1) {
        std::fprintf(stderr, "Scene churn did not distinguish individual removals and duplicate keys\n");
        return 1;
    }
    delete diagnosticRoot;
    delete diagnostic;
    churn = timings.takeChurnCounts();
    if (churn.segmentItemsDestroyed != 1 || churn.rootsDestroyed != 1 ||
        churn.removed[NativeSceneTimings::NodeCommand] != 3 ||
        churn.removedWithRoot[NativeSceneTimings::NodeCommand] != 3 ||
        churn.removedWithRoot[NativeSceneTimings::RootCommand] +
            churn.removedWithRoot[NativeSceneTimings::OtherCommand] != 1 ||
        churn.repeatedRemoved != 1) {
        std::fprintf(stderr, "Scene churn did not classify nodes removed with a segment root\n");
        return 1;
    }
    {
        PreviewSceneComposition composition;
        composition.setFrame(PreviewSceneFrame() << rootCommand);
    }
    churn = timings.takeChurnCounts();
    if (churn.segmentItemsCreated != 1 || churn.segmentItemsDestroyed != 1) {
        std::fprintf(stderr, "Scene churn did not count segment items\n");
        return 1;
    }
    {
        TestSegment segment;
        PreviewSceneCommand old = rectangle(1, QRectF(0, 0, 10, 10), Qt::red);
        old.identity = QVector<quint64>() << 1 << 42 << 0 << 1;
        PreviewSceneCommand stable = old;
        stable.identity[3] = 2;
        PreviewSceneCommand vanished = old;
        vanished.identity[1] = 43;
        segment.setCommands(PreviewSceneFrame() << old << stable << vanished);
        QSGNode *attributionRoot = segment.synchronize(nullptr);
        timings.takeNodeCounts();
        churn = timings.takeChurnCounts();
        if (churn.nodeCreatedPriorIdAbsent != 3 || churn.nodeCreatedPriorIdInSegment != 0) {
            std::fprintf(stderr, "New segment IDs were not classified against the empty previous frame\n");
            delete attributionRoot;
            return 1;
        }
        PreviewSceneCommand inserted = old;
        inserted.identity[3] = 3;
        PreviewSceneCommand newId = old;
        newId.identity[1] = 44;
        segment.setCommands(PreviewSceneFrame() << stable << inserted << newId);
        attributionRoot = segment.synchronize(attributionRoot);
        churn = timings.takeChurnCounts();
        if (churn.created[NativeSceneTimings::NodeCommand] != 0 ||
            churn.removed[NativeSceneTimings::NodeCommand] != 0 ||
            churn.pooledReused != 2 ||
            churn.nodeCreatedPriorIdInSegment != 0 || churn.nodeCreatedPriorIdAbsent != 0 ||
            churn.nodeRemovedNextIdInSegment != 0 || churn.nodeRemovedNextIdAbsent != 0) {
            std::fprintf(stderr, "Node ID attribution failed on mixed insertion and removal\n");
            delete attributionRoot;
            return 1;
        }
        segment.setCommands(PreviewSceneFrame() << stable);
        attributionRoot = segment.synchronize(attributionRoot);
        churn = timings.takeChurnCounts();
        if (churn.nodeRemovedNextIdInSegment + churn.nodeRemovedNextIdAbsent != 1) {
            std::fprintf(stderr, "Node ID attribution failed when no keys were created\n");
            delete attributionRoot;
            return 1;
        }
        delete attributionRoot;
        churn = timings.takeChurnCounts();
        if (churn.removedWithRoot[NativeSceneTimings::NodeCommand] != 2 ||
            churn.nodeRemovedNextIdInSegment || churn.nodeRemovedNextIdAbsent) {
            std::fprintf(stderr, "Segment destruction should not be attributed to its next frame\n");
            return 1;
        }
        timings.takeNodeCounts();
    }
    PreviewSceneCommand red = rectangle(1, QRectF(0, 0, 40, 40), Qt::red);
    PreviewSceneCommand yellow = rectangle(2, QRectF(40, 0, 20, 20), Qt::yellow);
    PreviewSceneFrame commands;
    commands << red << yellow;
    TestSegment unit;
    unit.setCommands(commands);
    QSGNode *root = unit.synchronize(nullptr);
    QSGNode *redNode = root ? root->firstChild() : nullptr;
    QSGNode *yellowNode = redNode ? redNode->nextSibling() : nullptr;
    if (!redNode || !yellowNode) {
        std::fprintf(stderr, "Scene segment did not create its nodes\n");
        delete root;
        return 1;
    }
    QSGNode *opacityNode = redNode->firstChild();
    if (opacityNode && opacityNode->type() == QSGNode::ClipNodeType)
        opacityNode = opacityNode->firstChild();
    QSGNode *pathRoot = opacityNode ? opacityNode->firstChild() : nullptr;
    QSGGeometryNode *geometryNode = pathRoot
        ? static_cast<QSGGeometryNode *>(pathRoot->firstChild()) : nullptr;
    const QSGGeometry *geometry = geometryNode ? geometryNode->geometry() : nullptr;
    red.color = Qt::blue;
    commands[0] = red;
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (!geometry || !pathRoot->firstChild() ||
        static_cast<QSGGeometryNode *>(pathRoot->firstChild())->geometry() != geometry) {
        std::fprintf(stderr, "Scene segment did not retain geometry after a color change\n");
        delete root;
        return 1;
    }
    red.linearGradient.enabled = true;
    red.linearGradient.equation = QVector3D(0.025f, 0, 0);
    red.linearGradient.first = Qt::red;
    red.linearGradient.last = Qt::blue;
    commands[0] = red;
    unit.setCommands(commands);
    root = unit.synchronize(root);
    QSGGeometryNode *gradientNode = static_cast<QSGGeometryNode *>(pathRoot->firstChild());
    QSGFlatColorMaterial flatMaterial;
    if (!gradientNode || gradientNode->geometry() != geometry ||
        gradientNode->material()->type() == flatMaterial.type()) {
        std::fprintf(stderr, "Scene segment did not update the material to a gradient\n");
        delete root;
        return 1;
    }
    QSGMaterial *gradientMaterial = gradientNode->material();
    PreviewScenePathData otherData;
    otherData.linearGradient = red.linearGradient;
    otherData.linearGradient.last = Qt::green;
    QPainterPath otherPath;
    otherPath.addRect(QRectF(0, 0, 10, 10));
    QSGNode *otherRoot = previewSceneUpdatePainterPathNode(nullptr, otherPath, otherData, true);
    QSGGeometryNode *otherGeometry = otherRoot
        ? static_cast<QSGGeometryNode *>(otherRoot->firstChild()) : nullptr;
    QSGMaterial *otherMaterial = otherGeometry ? otherGeometry->material() : nullptr;
    if (!otherMaterial || gradientMaterial->compare(gradientMaterial) != 0 ||
        gradientMaterial->compare(otherMaterial) == 0 || otherMaterial->compare(gradientMaterial) == 0) {
        std::fprintf(stderr, "Distinct gradient materials compare as batch-compatible\n");
        delete otherRoot;
        delete root;
        return 1;
    }
    delete otherRoot;
    red.linearGradient.last = Qt::green;
    commands[0] = red;
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (gradientNode->material() != gradientMaterial || gradientNode->geometry() != geometry) {
        std::fprintf(stderr, "Scene segment did not retain the gradient material and geometry\n");
        delete root;
        return 1;
    }
    red.linearGradient.enabled = false;
    commands[0] = red;
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (gradientNode->material()->type() != flatMaterial.type() ||
        gradientNode->geometry() != geometry) {
        std::fprintf(stderr, "Scene segment did not restore the flat material\n");
        delete root;
        return 1;
    }
    red.color = Qt::red;
    red.matrix.translate(2, 3);
    commands[0] = red;
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (root->firstChild() != redNode || redNode->nextSibling() != yellowNode) {
        std::fprintf(stderr, "Scene segment did not retain nodes after a transform\n");
        delete root;
        return 1;
    }
    commands.clear();
    commands << yellow << red;
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (root->firstChild() != yellowNode || yellowNode->nextSibling() != redNode) {
        std::fprintf(stderr, "Scene segment did not retain nodes while reordering\n");
        delete root;
        return 1;
    }
    PreviewSceneCommand duplicate = red;
    duplicate.color = Qt::green;
    commands << duplicate;
    unit.setCommands(commands);
    root = unit.synchronize(root);
    QSGNode *duplicateNode = redNode->nextSibling();
    if (!duplicateNode || duplicateNode == redNode || duplicateNode->nextSibling()) {
        std::fprintf(stderr, "Scene segment omitted a command with a duplicate identity\n");
        delete root;
        return 1;
    }
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (redNode->nextSibling() != duplicateNode) {
        std::fprintf(stderr, "Scene segment did not retain a duplicate occurrence\n");
        delete root;
        return 1;
    }
    commands.removeAt(1);
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (root->firstChild() != yellowNode || yellowNode->nextSibling() != redNode ||
        redNode->nextSibling()) {
        std::fprintf(stderr, "Scene segment did not remove the stale duplicate occurrence\n");
        delete root;
        return 1;
    }
    commands.clear();
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (root->firstChild()) {
        std::fprintf(stderr, "Scene segment retained nodes after an empty frame\n");
        delete root;
        return 1;
    }
    commands << red;
    unit.setCommands(commands);
    root = unit.synchronize(root);
    if (!root->firstChild() || root->firstChild()->nextSibling()) {
        std::fprintf(stderr, "Scene segment did not recreate nodes after an empty frame\n");
        delete root;
        return 1;
    }
    delete root;
    if (QCoreApplication::arguments().contains(QStringLiteral("--node-counts-only")))
        return 0;

    QQuickWindow window;
    window.setColor(Qt::black);
    window.resize(64, 64);
    PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
    segment->setSize(QSizeF(64, 64));
    red.matrix.reset();
    PreviewSceneCommand bitmap;
    bitmap.type = PreviewSceneCommand::Bitmap;
    bitmap.identity << 3;
    bitmap.rect = QRectF(10, 10, 20, 20);
    bitmap.clip = QRectF(0, 0, 64, 64);
    bitmap.image = QImage(2, 2, QImage::Format_ARGB32_Premultiplied);
    bitmap.image.fill(Qt::green);
    bitmap.bitmapId = 7;
    bitmap.bitmapVersion = 1;
    PreviewSceneCommand path = rectangle(4, QRectF(), Qt::yellow);
    path.type = PreviewSceneCommand::Path;
    path.pathData << MEGLER_GFX_PATH_MOVE << 42 << 2
                  << MEGLER_GFX_PATH_LINE << 62 << 2
                  << MEGLER_GFX_PATH_LINE << 52 << 22
                  << MEGLER_GFX_PATH_CLOSE;
    PreviewSceneCommand text = rectangle(5, QRectF(), Qt::white);
    text.type = PreviewSceneCommand::Text;
    text.text = QStringLiteral("A");
    text.textX = 2;
    text.baseline = 60;
    text.fontSize = 16;
    commands.clear();
    commands << red << bitmap << path << text;
    segment->setCommands(commands);
    window.show();
    QElapsedTimer timer;
    timer.start();
    QImage frame;
    while (timer.elapsed() < 5000) {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull() && frame.pixelColor(15, 15) == QColor(Qt::green) &&
            frame.pixelColor(52, 8) == QColor(Qt::yellow))
            break;
        QThread::msleep(10);
    }
    if (frame.isNull() || frame.pixelColor(3, 3) != QColor(Qt::red) ||
        frame.pixelColor(15, 15) != QColor(Qt::green) ||
        frame.pixelColor(52, 8) != QColor(Qt::yellow) ||
        frame.pixelColor(63, 63) != QColor(Qt::black)) {
        std::fprintf(stderr, "Scene segment did not render ordered shapes, path and bitmap\n");
        return 1;
    }
    bool textVisible = false;
    for (int y = 42; y < 62; ++y)
        for (int x = 0; x < 20; ++x)
            textVisible = textVisible || frame.pixelColor(x, y) != QColor(Qt::black);
    if (!textVisible) {
        std::fprintf(stderr, "Scene segment did not render text\n");
        return 1;
    }

    commands.clear();
    red.clip = QRectF(0, 0, 20, 40);
    red.opacity = 0.5;
    red.matrix.translate(2, 0);
    commands << bitmap << red << path << text;
    segment->setCommands(commands);
    timer.restart();
    bool clippingVisible = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        const QColor mixed = frame.isNull() ? QColor() : frame.pixelColor(15, 15);
        if (!frame.isNull() && qAbs(mixed.red() - 128) <= 8 &&
            qAbs(mixed.green() - 127) <= 8 && mixed.blue() <= 8 &&
            frame.pixelColor(25, 15) == QColor(Qt::green)) {
            clippingVisible = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!clippingVisible) {
        std::fprintf(stderr, "Scene segment did not preserve order and clipping after updating\n");
        return 1;
    }

    PreviewSceneCommand clipped = rectangle(20, QRectF(0, 0, 40, 40), Qt::red);
    clipped.matrix.translate(2, 0);
    QPainterPath outer;
    outer.addRect(QRectF(0, 0, 40, 40));
    QPainterPath hole;
    hole.addRect(QRectF(10, 10, 10, 10));
    clipped.clip = outer.boundingRect();
    clipped.clipPath = outer.subtracted(hole);
    segment->setCommands(PreviewSceneFrame() << clipped);
    timer.restart();
    bool complexClipVisible = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull() && frame.pixelColor(3, 3) == QColor(Qt::red) &&
            frame.pixelColor(15, 15) == QColor(Qt::black) &&
            frame.pixelColor(25, 15) == QColor(Qt::red)) {
            complexClipVisible = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!complexClipVisible) {
        std::fprintf(stderr, "Scene segment did not render a transformed clip with a hole\n");
        return 1;
    }
    clipped.clipPath = QPainterPath();
    clipped.clipPath.addEllipse(QRectF(0, 0, 40, 40));
    segment->setCommands(PreviewSceneFrame() << clipped);
    timer.restart();
    bool curvedClipVisible = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull() && frame.pixelColor(3, 3) == QColor(Qt::black) &&
            frame.pixelColor(22, 20) == QColor(Qt::red) &&
            frame.pixelColor(41, 39) == QColor(Qt::black)) {
            curvedClipVisible = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!curvedClipVisible) {
        std::fprintf(stderr, "Scene segment did not update a curved clip\n");
        return 1;
    }
    clipped.clipPath = QPainterPath();
    clipped.clip = QRectF(0, 0, 10, 10);
    segment->setCommands(PreviewSceneFrame() << clipped);
    timer.restart();
    bool rectangleClipRestored = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull() && frame.pixelColor(3, 3) == QColor(Qt::red) &&
            frame.pixelColor(15, 15) == QColor(Qt::black) &&
            frame.pixelColor(25, 15) == QColor(Qt::black)) {
            rectangleClipRestored = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!rectangleClipRestored) {
        std::fprintf(stderr, "Scene segment did not restore rectangular clipping\n");
        return 1;
    }

    {
        red.linearGradient.enabled = true;
        red.linearGradient.equation = QVector3D(1.0f / 40.0f, 0, 0);
        red.linearGradient.first = Qt::red;
        red.linearGradient.last = Qt::blue;
        PreviewSceneCommand cover = rectangle(6, QRectF(10, 10, 3, 5), Qt::white);
        commands.clear();
        commands << bitmap << red << cover;
        segment->setCommands(commands);
        timer.restart();
        bool gradientVisible = false;
        do {
            app.processEvents(QEventLoop::AllEvents, 50);
            frame = window.grabWindow();
            const QColor mixed = frame.isNull() ? QColor() : frame.pixelColor(15, 15);
            const qreal t = (15.5 - 2) / 40.0;
            if (!frame.isNull() && qAbs(mixed.red() - qRound(255 * (1 - t) * 0.5)) <= 8 &&
                qAbs(mixed.green() - 127) <= 8 && qAbs(mixed.blue() - qRound(255 * t * 0.5)) <= 8 &&
                frame.pixelColor(25, 15) == QColor(Qt::green) &&
                frame.pixelColor(11, 12) == QColor(Qt::white)) {
                gradientVisible = true;
                break;
            }
            QThread::msleep(10);
        } while (timer.elapsed() < 5000);
        if (!gradientVisible) {
            std::fprintf(stderr, "Scene gradient did not preserve transform, clipping and draw order\n");
            return 1;
        }

        PreviewSceneCommand gradientA = rectangle(30, QRectF(0, 0, 20, 20), Qt::white);
        gradientA.linearGradient.enabled = true;
        gradientA.linearGradient.equation = QVector3D(1.0f / 20, 0, 0);
        gradientA.linearGradient.first = Qt::red;
        gradientA.linearGradient.last = Qt::blue;
        PreviewSceneCommand gradientB = rectangle(31, QRectF(20, 0, 20, 20), Qt::white);
        gradientB.linearGradient.enabled = true;
        gradientB.linearGradient.equation = QVector3D(0, 1.0f / 20, 0);
        gradientB.linearGradient.first = Qt::green;
        gradientB.linearGradient.last = Qt::yellow;
        gradientB.linearGradient.paintAlpha = 0.5;
        PreviewSceneCommand gradientC = rectangle(32, QRectF(40, 0, 20, 20), Qt::white);
        gradientC.linearGradient.enabled = true;
        gradientC.linearGradient.equation = QVector3D(1.0f / 20, 0, -2);
        gradientC.linearGradient.first = Qt::white;
        gradientC.linearGradient.last = Qt::red;
        gradientC.linearGradient.paintAlpha = 0.25;
        PreviewSceneCommand clippedGradient = rectangle(33, QRectF(0, 25, 40, 35), Qt::white);
        clippedGradient.linearGradient.enabled = true;
        clippedGradient.linearGradient.equation = QVector3D(1.0f / 40, 0, 0);
        clippedGradient.linearGradient.first = Qt::magenta;
        clippedGradient.linearGradient.last = Qt::cyan;
        clippedGradient.linearGradient.paintAlpha = 0.75;
        clippedGradient.matrix.translate(2, 0);
        QPainterPath outer;
        outer.addRect(clippedGradient.rect);
        QPainterPath hole;
        hole.addRect(QRectF(10, 35, 10, 10));
        clippedGradient.clip = outer.boundingRect();
        clippedGradient.clipPath = outer.subtracted(hole);
        segment->setCommands(PreviewSceneFrame() << gradientA << gradientB << gradientC << clippedGradient);
        timer.restart();
        bool simultaneousGradients = false;
        do {
            app.processEvents(QEventLoop::AllEvents, 50);
            frame = window.grabWindow();
            if (!frame.isNull()) {
                const QColor a = frame.pixelColor(5, 5);
                const QColor b = frame.pixelColor(25, 5);
                const QColor c = frame.pixelColor(45, 5);
                const QColor clipped = frame.pixelColor(25, 40);
                simultaneousGradients =
                    qAbs(a.red() - 185) <= 8 && a.green() <= 8 && qAbs(a.blue() - 70) <= 8 &&
                    qAbs(b.red() - 35) <= 8 && qAbs(b.green() - 128) <= 8 && b.blue() <= 8 &&
                    qAbs(c.red() - 64) <= 8 && qAbs(c.green() - 46) <= 8 && qAbs(c.blue() - 46) <= 8 &&
                    qAbs(clipped.red() - 79) <= 8 && qAbs(clipped.green() - 112) <= 8 &&
                    qAbs(clipped.blue() - 191) <= 8 && frame.pixelColor(15, 40) == QColor(Qt::black) &&
                    frame.pixelColor(44, 40) == QColor(Qt::black);
                if (simultaneousGradients)
                    break;
            }
            QThread::msleep(10);
        } while (timer.elapsed() < 5000);
        if (!simultaneousGradients) {
            std::fprintf(stderr, "Distinct simultaneous gradients or non-rectangular clipping failed\n");
            return 1;
        }
        gradientB.linearGradient.equation = QVector3D(1.0f / 20, 0, -1);
        gradientB.linearGradient.first = Qt::blue;
        gradientB.linearGradient.last = Qt::white;
        gradientB.linearGradient.paintAlpha = 0.75;
        hole = QPainterPath();
        hole.addRect(QRectF(20, 35, 10, 10));
        clippedGradient.clipPath = outer.subtracted(hole);
        segment->setCommands(PreviewSceneFrame() << gradientA << gradientB << gradientC << clippedGradient);
        timer.restart();
        bool gradientUpdateVisible = false;
        do {
            app.processEvents(QEventLoop::AllEvents, 50);
            frame = window.grabWindow();
            if (!frame.isNull()) {
                const QColor a = frame.pixelColor(5, 5);
                const QColor b = frame.pixelColor(25, 5);
                const QColor c = frame.pixelColor(45, 5);
                const QColor restored = frame.pixelColor(15, 40);
                gradientUpdateVisible =
                    qAbs(a.red() - 185) <= 8 && qAbs(a.blue() - 70) <= 8 &&
                    qAbs(b.red() - 53) <= 8 && qAbs(b.green() - 53) <= 8 && qAbs(b.blue() - 191) <= 8 &&
                    qAbs(c.red() - 64) <= 8 && qAbs(c.green() - 46) <= 8 &&
                    qAbs(restored.blue() - 191) <= 8 && frame.pixelColor(25, 40) == QColor(Qt::black);
                if (gradientUpdateVisible)
                    break;
            }
            QThread::msleep(10);
        } while (timer.elapsed() < 5000);
        if (!gradientUpdateVisible) {
            std::fprintf(stderr, "Gradient uniform or non-rectangular clip update failed\n");
            return 1;
        }

    }

    {
        QPainterPath nested;
        nested.addRect(QRectF(0, 0, 40, 40));
        nested.addRect(QRectF(10, 10, 10, 10));
        QPainterPath winding = nested;
        winding.setFillRule(Qt::WindingFill);
        QPainterPath odd = nested;
        odd.setFillRule(Qt::OddEvenFill);
        PreviewSceneCommand background = rectangle(1001, QRectF(0, 0, 64, 64), Qt::red);
        PreviewSceneCommand blue = rectangle(1002, QRectF(0, 0, 40, 40), Qt::blue);
        blue.clip = QRectF(0, 0, 40, 40);
        blue.clipPath = winding;
        PreviewSceneCommand green = rectangle(1003, QRectF(0, 0, 40, 40), Qt::green);
        green.clip = blue.clip;
        green.clipPath = odd;
        green.matrix.translate(12, 0);
        PreviewSceneCommand cover = rectangle(1004, QRectF(6, 4, 4, 4), Qt::white);
        const auto waitForPixels = [&](const QColor &holePixel, const QColor &leftPixel) {
            timer.restart();
            do {
                app.processEvents(QEventLoop::AllEvents, 50);
                frame = window.grabWindow();
                if (!frame.isNull() && frame.pixelColor(27, 15) == holePixel &&
                    frame.pixelColor(11, 15) == leftPixel &&
                    frame.pixelColor(15, 15) == QColor(Qt::green) &&
                    frame.pixelColor(50, 15) == QColor(Qt::green) &&
                    frame.pixelColor(60, 15) == QColor(Qt::red) &&
                    frame.pixelColor(7, 5) == QColor(Qt::white))
                    return true;
                QThread::msleep(10);
            } while (timer.elapsed() < 5000);
            return false;
        };
        segment->setCommands(PreviewSceneFrame() << background << blue << green << cover);
        if (!waitForPixels(Qt::blue, Qt::blue)) {
            std::fprintf(stderr, "Clip reuse did not preserve fill rules and command order\n");
            return 1;
        }
        blue.clipPath = odd;
        green.clipPath = winding;
        segment->setCommands(PreviewSceneFrame() << background << blue << green << cover);
        if (!waitForPixels(Qt::green, Qt::red)) {
            std::fprintf(stderr, "Clip reuse did not update paths with different fill rules\n");
            return 1;
        }
        green.clipPath = odd;
        segment->setCommands(PreviewSceneFrame() << background << blue << green << cover);
        if (!waitForPixels(Qt::blue, Qt::red)) {
            std::fprintf(stderr, "Shared clips did not preserve transformed holes\n");
            return 1;
        }
        PreviewSceneFrame eviction;
        for (int i = 0; i < 12; ++i) {
            PreviewSceneCommand candidate = rectangle(1100 + i, QRectF(0, 0, 40, 40), Qt::blue);
            QPainterPath outerPath;
            outerPath.addRect(QRectF(0, 0, 40, 40));
            QPainterPath cut;
            cut.addEllipse(QRectF(4 + i, 12, 6, 6));
            candidate.clipPath = outerPath.subtracted(cut);
            eviction << candidate;
        }
        segment->setCommands(eviction);
        app.processEvents(QEventLoop::AllEvents, 50);
        if (window.grabWindow().isNull()) {
            std::fprintf(stderr, "Could not render clip cache eviction frame\n");
            return 1;
        }
        segment->setCommands(PreviewSceneFrame() << background << blue << green << cover);
        if (!waitForPixels(Qt::blue, Qt::red)) {
            std::fprintf(stderr, "Clip output changed after cache eviction\n");
            return 1;
        }
    }

    delete segment;
    QQmlEngine engine;
    QQmlComponent control(&engine);
    control.setData("import NativeSceneTest 1.0\n"
                    "CompositionTestControl {}", QUrl());
    if (!control.isReady()) {
        std::fprintf(stderr, "Control test QML failed: %s\n", qPrintable(control.errorString()));
        return 1;
    }
    PreviewSceneComposition *composition = new PreviewSceneComposition(window.contentItem());
    composition->setSize(QSizeF(64, 64));
    composition->setControlComponent(&control);
    PreviewSceneCommand background = rectangle(10, QRectF(0, 0, 64, 64), Qt::red);
    PreviewSceneCommand native = rectangle(11, QRectF(10, 10, 20, 20), Qt::blue);
    native.type = PreviewSceneCommand::Control;
    native.controlKind = 1;
    PreviewSceneCommand foreground = rectangle(12, QRectF(20, 0, 10, 40), Qt::yellow);
    commands.clear();
    commands << background << native << foreground;
    composition->setFrame(commands);
    const QList<QQuickItem *> initialItems = composition->childItems();
    if (initialItems.size() != 3) {
        std::fprintf(stderr, "Composition did not create two segments and one control\n");
        return 1;
    }
    CompositionTestControl *stableControl = nullptr;
    for (QQuickItem *item : initialItems) {
        CompositionTestControl *candidate = dynamic_cast<CompositionTestControl *>(item);
        if (candidate) stableControl = candidate;
    }
    if (!stableControl || stableControl->commandUpdates() != 1) return 1;
    composition->setFrame(commands);
    if (stableControl->commandUpdates() != 1) {
        std::fprintf(stderr, "Unchanged control data was applied again\n");
        return 1;
    }
    QPainterPath controlClip;
    controlClip.addRect(native.clip);
    QPainterPath controlHole;
    controlHole.addRect(QRectF(15, 15, 2, 2));
    native.clipPath = controlClip.subtracted(controlHole);
    commands[1] = native;
    composition->setFrame(commands);
    composition->setFrame(commands);
    if (stableControl->commandUpdates() != 2) {
        std::fprintf(stderr, "Control clip changes were not applied exactly once\n");
        return 1;
    }
    PreviewSceneSegment *firstSegment = nullptr;
    for (QQuickItem *item : initialItems) {
        PreviewSceneSegment *candidate = dynamic_cast<PreviewSceneSegment *>(item);
        if (candidate && candidate->z() == 0)
            firstSegment = candidate;
    }
    if (!firstSegment) {
        std::fprintf(stderr, "Composition did not create its first graphics segment\n");
        return 1;
    }
    background.matrix.translate(1, 0);
    commands[0] = background;
    composition->setFrame(commands);
    if (composition->childItems() != initialItems) {
        std::fprintf(stderr, "Composition recreated items for a transform change\n");
        return 1;
    }
    timer.restart();
    bool ordered = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull() && frame.pixelColor(5, 5) == QColor(Qt::red) &&
            frame.pixelColor(15, 15) == QColor(Qt::blue) &&
            frame.pixelColor(25, 15) == QColor(Qt::yellow)) {
            ordered = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!ordered) {
        std::fprintf(stderr, "Composition did not preserve graphics/control order\n");
        return 1;
    }
    PreviewSceneSegment *secondSegment = nullptr;
    for (QQuickItem *item : composition->childItems()) {
        PreviewSceneSegment *candidate = dynamic_cast<PreviewSceneSegment *>(item);
        if (candidate && candidate->z() == 2)
            secondSegment = candidate;
    }
    PreviewSceneCommand replacementControl = native;
    replacementControl.identity[0] = 10011;
    commands[1] = replacementControl;
    composition->setFrame(commands);
    if (!secondSegment || !composition->childItems().contains(firstSegment) ||
        !composition->childItems().contains(secondSegment) || secondSegment->z() != 2) {
        std::fprintf(stderr, "Composition recreated a graphics segment when its control changed\n");
        return 1;
    }
    timer.restart();
    ordered = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull() && frame.pixelColor(5, 5) == QColor(Qt::red) &&
            frame.pixelColor(15, 15) == QColor(Qt::blue) &&
            frame.pixelColor(25, 15) == QColor(Qt::yellow)) {
            ordered = true;
            break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!ordered) {
        std::fprintf(stderr, "Composition lost order after replacing a control\n");
        return 1;
    }
    replacementControl.controlKind = MEGLER_GFX_CONTROL_WEBVIEW;
    replacementControl.controlFlags = 77;
    commands[1] = replacementControl;
    QQuickItem browser;
    composition->setWebViewItem(77, &browser);
    composition->setFrame(commands);
    CompositionTestControl *browserSlot = nullptr;
    for (QQuickItem *item : composition->childItems()) {
        CompositionTestControl *candidate = dynamic_cast<CompositionTestControl *>(item);
        const QVariantMap command = candidate ? candidate->command().toMap() : QVariantMap();
        if (command.value(QStringLiteral("kind")).toInt() == MEGLER_GFX_CONTROL_WEBVIEW &&
            command.value(QStringLiteral("webViewItem")).value<QObject *>() == &browser)
            browserSlot = candidate;
    }
    composition->setWebViewItem(77, nullptr);
    if (!browserSlot || browserSlot->command().toMap().value(QStringLiteral("webViewItem")).value<QObject *>()) {
        std::fprintf(stderr, "Composition did not attach and release the browser in its GPU scene slot\n");
        return 1;
    }
    QQmlComponent busy(&engine);
    busy.setData("import NativeSceneTest 1.0\n"
                 "CompositionTestControl {}", QUrl());
    composition->setControlComponent(&busy);
    PreviewSceneCommand refresh = native;
    refresh.controlKind = 10;
    refresh.hasRecordedFallback = true;
    PreviewSceneCommand fallbackA = rectangle(13, QRectF(10, 10, 20, 20), Qt::green);
    fallbackA.matrix.translate(2, 3);
    fallbackA.opacity = 0.5;
    fallbackA.clip = QRectF(11, 12, 8, 9);
    QPainterPath fallbackClip;
    fallbackClip.addRect(fallbackA.clip);
    QPainterPath fallbackHole;
    fallbackHole.addRect(QRectF(13, 15, 2, 2));
    fallbackA.clipPath = fallbackClip.subtracted(fallbackHole);
    PreviewSceneCommand fallbackB = rectangle(14, QRectF(12, 13, 4, 5), Qt::white);
    PreviewSceneCommand fallbackEnd;
    fallbackEnd.type = PreviewSceneCommand::FallbackEnd;
    commands = PreviewSceneFrame() << background << refresh << fallbackA << fallbackB << fallbackEnd << foreground;
    composition->setFrame(commands);
    QQuickItem *refreshItem = nullptr;
    for (QQuickItem *item : composition->childItems())
        if (!dynamic_cast<PreviewSceneSegment *>(item)) refreshItem = item;
    if (!refreshItem || !refreshItem->property("controlReady").toBool() ||
        composition->childItems().size() != 3) {
        std::fprintf(stderr, "Ready refresh must replace recorded fallback in order\n");
        return 1;
    }
    refreshItem->setProperty("controlReady", false);
    app.processEvents();
    QList<QQuickItem *> fallbackItems = composition->childItems();
    PreviewSceneSegment *fallbackSegment = nullptr;
    for (QQuickItem *item : fallbackItems)
        if (PreviewSceneSegment *segmentItem = dynamic_cast<PreviewSceneSegment *>(item))
            fallbackSegment = segmentItem;
    if (!fallbackSegment || fallbackSegment->commands().size() != 4 ||
        refreshItem->isVisible() ||
        fallbackSegment->commands()[1].identity != fallbackA.identity ||
        fallbackSegment->commands()[1].matrix != fallbackA.matrix ||
        fallbackSegment->commands()[1].clip != fallbackA.clip ||
        !previewSceneSameClipPath(fallbackSegment->commands()[1].clipPath, fallbackA.clipPath) ||
        fallbackSegment->commands()[1].opacity != fallbackA.opacity ||
        fallbackSegment->commands()[2].identity != fallbackB.identity ||
        fallbackSegment->commands()[3].identity != foreground.identity) {
        std::fprintf(stderr, "Lost recorded fallback after late failure\n");
        return 1;
    }
    timer.restart();
    bool fallbackPixels = false;
    do {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull()) {
            const QColor pixel = frame.pixelColor(19, 21);
            fallbackPixels = qAbs(pixel.red() - 127) <= 3 &&
                             qAbs(pixel.green() - 128) <= 3 && pixel.blue() <= 3 &&
                             frame.pixelColor(25, 15) == QColor(Qt::yellow) &&
                             frame.pixelColor(15, 18) == QColor(Qt::red) &&
                             frame.pixelColor(10, 22) == QColor(Qt::red);
            if (fallbackPixels) break;
        }
        QThread::msleep(10);
    } while (timer.elapsed() < 5000);
    if (!fallbackPixels) {
        std::fprintf(stderr, "Fallback pixels lost alpha, transform, clipping or ordering\n");
        return 1;
    }
    fallbackB = rectangle(15, QRectF(12, 13, 4, 5), Qt::cyan);
    commands = PreviewSceneFrame() << background << refresh << fallbackA << fallbackB << fallbackEnd << foreground;
    composition->setFrame(commands);
    fallbackSegment = nullptr;
    for (QQuickItem *item : composition->childItems())
        if (PreviewSceneSegment *segmentItem = dynamic_cast<PreviewSceneSegment *>(item))
            fallbackSegment = segmentItem;
    if (!fallbackSegment || fallbackSegment->commands().size() != 4 ||
        fallbackSegment->commands()[2].identity != fallbackB.identity) {
        std::fprintf(stderr, "Updated frame lost current fallback commands\n");
        return 1;
    }
    refreshItem->setProperty("controlReady", true);
    app.processEvents();
    if (!refreshItem->isVisible() || composition->childItems().size() != 3) {
        std::fprintf(stderr, "Late delegate recovery did not restore native refresh\n");
        return 1;
    }
    QQmlComponent brokenBusy(&engine);
    brokenBusy.setData("import QtQuick 2.0\nMissingControl {}", QUrl());
    composition->setControlComponent(&brokenBusy);
    fallbackItems = composition->childItems();
    fallbackSegment = fallbackItems.size() == 1
        ? dynamic_cast<PreviewSceneSegment *>(fallbackItems.first()) : nullptr;
    if (!fallbackSegment || fallbackSegment->commands().size() != 4) {
        std::fprintf(stderr, "Failed delegate creation lost the recorded fallback\n");
        return 1;
    }
    composition->setControlComponent(nullptr);
    fallbackItems = composition->childItems();
    fallbackSegment = fallbackItems.size() == 1
        ? dynamic_cast<PreviewSceneSegment *>(fallbackItems.first()) : nullptr;
    if (!fallbackSegment || fallbackSegment->commands().size() != 4) {
        std::fprintf(stderr, "Missing delegate lost the recorded fallback\n");
        return 1;
    }
    composition->setControlComponent(&busy);
    if (composition->childItems().size() != 3) {
        std::fprintf(stderr, "Refresh did not recover when delegate became available\n");
        return 1;
    }
    composition->setControlComponent(&control);
    commands.clear();
    commands << background << foreground;
    composition->setFrame(commands);
    if (composition->childItems().size() != 1 || composition->childItems().first() != firstSegment) {
        std::fprintf(stderr, "Composition did not merge adjacent graphics segments\n");
        return 1;
    }
    delete composition;
    return 0;
}

#include "preview_scene_segment_test.moc"
