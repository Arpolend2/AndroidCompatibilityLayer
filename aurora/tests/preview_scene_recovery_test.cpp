#include "../preview_scene_segment.h"
#include "../preview_scene_image_item.h"
#include "../preview_scene_path_item.h"
#include "../native_scene_timings.h"

#include <QGuiApplication>
#include <QFont>
#include <QFontMetricsF>
#include <QSGClipNode>
#include <QSGNode>
#include <QSGTransformNode>
#include <QtMath>
#include <cstdio>

static bool failImage = false;
static int imageAttempts = 0;
static int shapeAttempts = 0;
static int rectUpdates = 0;
static QRectF lastRect;
static bool lastImageWasNull = false;

QSGNode *previewSceneUpdateImageNode(QQuickWindow *, QSGNode *oldNode,
                                     const PreviewSceneImageData &data)
{
    ++imageAttempts;
    lastImageWasNull = data.image.isNull();
    lastRect = data.targetRect;
    if (failImage) {
        delete oldNode;
        return nullptr;
    }
    return oldNode ? oldNode : new QSGNode;
}

void previewSceneUpdateImageRect(QSGNode *, const QRectF &rect)
{
    ++rectUpdates;
    lastRect = rect;
}

QSGNode *previewSceneUpdatePathNode(QSGNode *oldNode, const PreviewScenePathData &,
                                   bool, bool)
{
    ++shapeAttempts;
    return oldNode ? oldNode : new QSGNode;
}

QSGNode *previewSceneUpdatePainterPathNode(QSGNode *oldNode, const QPainterPath &,
                                          const PreviewScenePathData &, bool)
{
    ++shapeAttempts;
    return oldNode ? oldNode : new QSGNode;
}

class TestSegment : public PreviewSceneSegment
{
public:
    QSGNode *synchronize(QSGNode *node) { return updatePaintNode(node, nullptr); }
};

static bool checkRecovery(TestSegment &segment, PreviewSceneCommand command)
{
    NativeSceneTimings &timings = NativeSceneTimings::instance();
    timings.takeNodeCounts();
    segment.setCommands(PreviewSceneFrame() << command);
    failImage = true;
    QSGNode *root = segment.synchronize(nullptr);
    const NativeSceneTimings::NodeCounts failed = timings.takeNodeCounts();
    timings.frameSwapped();
    const NativeSceneTimings::NodeCounts swap = timings.takeNodeCounts();
    const int first = imageAttempts;
    failImage = false;
    segment.setCommands(PreviewSceneFrame() << command);
    root = segment.synchronize(root);
    QSGNode *opacity = root->firstChild()->firstChild();
    if (opacity->type() == QSGNode::ClipNodeType)
        opacity = opacity->firstChild();
    const NativeSceneTimings::NodeCounts after = timings.takeNodeCounts();
    const bool recovered = imageAttempts == first + 1 && opacity->firstChild() &&
        failed.createdMissing == 1 && failed.missingContent == 1 &&
        swap.swaps == 1 && swap.swapsMissing == 1 && after.missingContent == 0 &&
        (command.type != PreviewSceneCommand::Text || lastImageWasNull ||
         (failed.cacheMisses[NativeSceneTimings::TextRaster] == 1 &&
          after.cacheMisses[NativeSceneTimings::TextRaster] == 0));
    if (!recovered)
        std::fprintf(stderr, "recovery: attempts=%d first=%d content=%d new_empty=%llu empty=%llu swaps=%llu empty_swaps=%llu after_empty=%llu text_miss=%llu/%llu\n",
                     imageAttempts, first, opacity->firstChild() != nullptr,
                     (unsigned long long)failed.createdMissing, (unsigned long long)failed.missingContent,
                     (unsigned long long)swap.swaps, (unsigned long long)swap.swapsMissing,
                     (unsigned long long)after.missingContent,
                     (unsigned long long)failed.cacheMisses[NativeSceneTimings::TextRaster],
                     (unsigned long long)after.cacheMisses[NativeSceneTimings::TextRaster]);
    if (!recovered)
        std::fprintf(stderr, "recovery: image_is_null=%d\n", lastImageWasNull);
    delete root;
    return recovered;
}

static bool checkReplacementRecovery(TestSegment &segment, PreviewSceneCommand command)
{
    segment.setCommands(PreviewSceneFrame() << command);
    QSGNode *root = segment.synchronize(nullptr);
    command.bitmapVersion++;
    failImage = true;
    segment.setCommands(PreviewSceneFrame() << command);
    root = segment.synchronize(root);
    const int first = imageAttempts;
    failImage = false;
    segment.setCommands(PreviewSceneFrame() << command);
    root = segment.synchronize(root);
    QSGNode *opacity = root->firstChild()->firstChild();
    if (opacity->type() == QSGNode::ClipNodeType)
        opacity = opacity->firstChild();
    const bool recovered = imageAttempts == first + 1 && opacity->firstChild();
    delete root;
    return recovered;
}

static bool checkTextCacheSurvivesSegment(TestSegment &segment, PreviewSceneCommand text)
{
    text.text = QStringLiteral("segment cache survival test");
    NativeSceneTimings &timings = NativeSceneTimings::instance();
    timings.takeNodeCounts();
    segment.setCommands(PreviewSceneFrame() << text);
    QSGNode *root = segment.synchronize(nullptr);
    const NativeSceneTimings::NodeCounts first = timings.takeNodeCounts();
    delete root;
    root = segment.synchronize(nullptr);
    const NativeSceneTimings::NodeCounts second = timings.takeNodeCounts();
    delete root;
    text.color = Qt::red;
    segment.setCommands(PreviewSceneFrame() << text);
    root = segment.synchronize(nullptr);
    const NativeSceneTimings::NodeCounts changed = timings.takeNodeCounts();
    delete root;
    return first.cacheMisses[NativeSceneTimings::TextRaster] == 1 &&
           second.cacheMisses[NativeSceneTimings::TextRaster] == 0 &&
           changed.cacheMisses[NativeSceneTimings::TextRaster] == 1;
}

static QRectF expectedTextRect(const PreviewSceneCommand &command)
{
    QFont font;
    font.setPixelSize(qMax(1, qRound(command.fontSize)));
    font.setWeight(command.fakeBold ? QFont::Bold : QFont::Normal);
    font.setLetterSpacing(QFont::AbsoluteSpacing, command.letterSpacing);
    const QFontMetricsF metrics(font);
    const qreal advance = metrics.width(command.text);
    const QRectF bounds = metrics.boundingRect(command.text);
    const qreal left = qMin<qreal>(0, bounds.left()) - 2;
    const qreal right = qMax<qreal>(advance, bounds.right()) + 2;
    const qreal top = qMin(-metrics.ascent(), bounds.top()) - 2;
    const qreal bottom = qMax(metrics.descent(), bounds.bottom()) + 2;
    const qreal scale = command.textScaleX > 0 ? command.textScaleX : 1;
    const qreal alignedX = command.textX -
        (command.alignment == 1 ? advance / 2 : command.alignment == 2 ? advance : 0);
    return QRectF(alignedX + left * scale, command.baseline + top,
                  qMax(1, qCeil(right - left)) * scale, qMax(1, qCeil(bottom - top)));
}

static bool checkTextLayoutUpdates(TestSegment &segment, PreviewSceneCommand text)
{
    NativeSceneTimings::instance().takeTextCounts();
    segment.setCommands(PreviewSceneFrame() << text);
    QSGNode *root = segment.synchronize(nullptr);
    bool ok = lastRect == expectedTextRect(text);
    if (!ok) {
        const QRectF expected = expectedTextRect(text);
        std::fprintf(stderr, "Initial text rectangle mismatch %.3f %.3f %.3f %.3f vs %.3f %.3f %.3f %.3f\n",
                     lastRect.x(), lastRect.y(), lastRect.width(), lastRect.height(),
                     expected.x(), expected.y(), expected.width(), expected.height());
    }
    const int initialImages = imageAttempts;
    const int initialRects = rectUpdates;
    for (int i = 0; i < 12; ++i) {
        text.textX = 12.25 + i;
        text.baseline = 35.5 - i;
        text.textScaleX = i % 2 ? 1.75 : 0;
        text.alignment = i % 3;
        segment.setCommands(PreviewSceneFrame() << text);
        root = segment.synchronize(root);
        if (lastRect != expectedTextRect(text)) {
            std::fprintf(stderr, "Text rectangle mismatch at step %d\n", i);
            ok = false;
        }
    }
    if (imageAttempts != initialImages || rectUpdates != initialRects + 12)
        std::fprintf(stderr, "Text update counts: image=%d rect=%d\n",
                     imageAttempts - initialImages, rectUpdates - initialRects);
    ok = ok && imageAttempts == initialImages && rectUpdates == initialRects + 12;
    text.letterSpacing = 2;
    segment.setCommands(PreviewSceneFrame() << text);
    root = segment.synchronize(root);
    ok = ok && imageAttempts == initialImages + 1 && lastRect == expectedTextRect(text);
    text.textX += 5;
    segment.setCommands(PreviewSceneFrame() << text);
    root = segment.synchronize(root);
    ok = ok && imageAttempts == initialImages + 1 && lastRect == expectedTextRect(text);
    text.color = Qt::red;
    segment.setCommands(PreviewSceneFrame() << text);
    root = segment.synchronize(root);
    ok = ok && imageAttempts == initialImages + 2;
    const NativeSceneTimings::TextCounts counts = NativeSceneTimings::instance().takeTextCounts();
    if (counts.repositioned != 13 || counts.imageUpdates != 3)
        std::fprintf(stderr, "Text timing counts: moved=%llu image=%llu\n",
                     static_cast<unsigned long long>(counts.repositioned),
                     static_cast<unsigned long long>(counts.imageUpdates));
    ok = ok && counts.repositioned == 13 && counts.imageUpdates == 3;
    delete root;
    return ok;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTransform scroll;
    scroll.translate(0, -40);
    if (previewSceneDefaultClip(scroll, 32, 24) != QRectF(0, 40, 32, 24)) {
        std::fprintf(stderr, "Default clip does not follow a scrolling transform\n");
        return 1;
    }
    QTransform rotated;
    rotated.translate(16, 12);
    rotated.rotate(45);
    const QRectF clip = previewSceneDefaultClip(rotated, 32, 24);
    bool invertible = false;
    const QTransform inverse = rotated.inverted(&invertible);
    for (const QPointF &corner : {QPointF(0, 0), QPointF(32, 0),
                                  QPointF(32, 24), QPointF(0, 24)}) {
        if (!invertible || !clip.adjusted(-0.001, -0.001, 0.001, 0.001)
                              .contains(inverse.map(corner))) {
            std::fprintf(stderr, "Default clip excludes a rotated viewport corner\n");
            return 1;
        }
    }
    QTransform singular;
    singular.scale(0, 1);
    if (!previewSceneDefaultClip(singular, 32, 24).isEmpty()) {
        std::fprintf(stderr, "Singular transform must not create visible clip area\n");
        return 1;
    }
    NativeSceneTimings &timings = NativeSceneTimings::instance();
    timings.takeNodeCounts();
    timings.nodesChanged(3, 0, 0);
    timings.frameSwapped();
    timings.nodesChanged(2, 1, 0);
    timings.frameSwapped();
    const NativeSceneTimings::NodeCounts counts = timings.takeNodeCounts();
    if (counts.created != 5 || counts.removed != 1) {
        std::fprintf(stderr, "Node counts were lost between reports\n");
        return 1;
    }

    TestSegment segment;
    PreviewSceneCommand scrolled;
    scrolled.type = PreviewSceneCommand::Rectangle;
    scrolled.identity << 3;
    scrolled.rect = QRectF(0, 40, 10, 10);
    scrolled.clip = previewSceneDefaultClip(scroll, 32, 24);
    scrolled.matrix = scroll;
    scrolled.color = Qt::red;
    segment.setCommands(PreviewSceneFrame() << scrolled);
    QSGNode *scrollRoot = segment.synchronize(nullptr);
    QSGTransformNode *transform = static_cast<QSGTransformNode *>(scrollRoot->firstChild());
    QSGNode *scrollChild = transform->firstChild();
    QSGClipNode *scrollClip = scrollChild->type() == QSGNode::ClipNodeType
        ? static_cast<QSGClipNode *>(scrollChild) : nullptr;
    const QPointF localPoint(5, 45);
    if ((scrollClip && !scrollClip->clipRect().contains(localPoint)) ||
        transform->matrix().map(QVector3D(localPoint.x(), localPoint.y(), 0)).toPointF() != QPointF(5, 5)) {
        std::fprintf(stderr, "A scrolled-in point was clipped out of the scene\n");
        delete scrollRoot;
        return 1;
    }
    delete scrollRoot;
    {
        PreviewSceneCommand a = scrolled;
        a.identity = QVector<quint64>() << 100;
        a.rect = QRectF(1, 41, 5, 5);
        PreviewSceneCommand b = a;
        b.identity = QVector<quint64>() << 200;
        b.rect = QRectF(8, 41, 5, 5);
        PreviewSceneCommand inserted = a;
        inserted.color = Qt::blue;
        segment.setCommands(PreviewSceneFrame() << a << b);
        timings.takeNodeCounts();
        QSGNode *listRoot = segment.synchronize(nullptr);
        QSGNode *oldA = listRoot->firstChild();
        QSGNode *oldB = oldA->nextSibling();
        const int firstShapes = shapeAttempts;
        timings.takeNodeCounts();
        inserted.identity = QVector<quint64>() << 300;
        segment.setCommands(PreviewSceneFrame() << inserted << a << b);
        listRoot = segment.synchronize(listRoot);
        NativeSceneTimings::NodeCounts insertionCounts = timings.takeNodeCounts();
        QSGNode *first = listRoot->firstChild();
        if (!first || first->nextSibling() != oldA || oldA->nextSibling() != oldB ||
            oldB->nextSibling() || insertionCounts.created != 1 ||
            insertionCounts.removed != 0 || insertionCounts.hidden != 0 ||
            shapeAttempts != firstShapes + 1) {
            std::fprintf(stderr, "Insertion did not preserve unchanged command nodes and content\n");
            delete listRoot;
            return 1;
        }
        segment.setCommands(PreviewSceneFrame() << b << inserted << a);
        listRoot = segment.synchronize(listRoot);
        insertionCounts = timings.takeNodeCounts();
        if (listRoot->firstChild() != oldB || oldB->nextSibling() != first ||
            first->nextSibling() != oldA || insertionCounts.created != 0 ||
            insertionCounts.removed != 0 || insertionCounts.hidden != 0 ||
            shapeAttempts != firstShapes + 1) {
            std::fprintf(stderr, "Reordering recreated unchanged command nodes\n");
            delete listRoot;
            return 1;
        }
        delete listRoot;
        timings.takeNodeCounts();
    }
    PreviewSceneCommand bitmap;
    bitmap.type = PreviewSceneCommand::Bitmap;
    bitmap.identity << 1;
    bitmap.rect = QRectF(0, 0, 10, 10);
    bitmap.clip = bitmap.rect;
    bitmap.image = QImage(2, 2, QImage::Format_ARGB32_Premultiplied);
    if (!checkRecovery(segment, bitmap)) {
        std::fprintf(stderr, "Bitmap content did not recover after a transient failure\n");
        return 1;
    }
    if (!checkReplacementRecovery(segment, bitmap)) {
        std::fprintf(stderr, "Bitmap content did not recover after a failed replacement\n");
        return 1;
    }
    PreviewSceneCommand text;
    text.type = PreviewSceneCommand::Text;
    text.identity << 2;
    text.clip = QRectF(0, 0, 64, 64);
    text.text = QStringLiteral("A");
    text.fontSize = 12;
    text.color = Qt::white;
    if (!checkRecovery(segment, text)) {
        std::fprintf(stderr, "Text content did not recover after a transient failure\n");
        return 1;
    }
    if (!checkTextCacheSurvivesSegment(segment, text)) {
        std::fprintf(stderr, "Text raster cache did not survive segment destruction or distinguish colors\n");
        return 1;
    }
    if (!QCoreApplication::arguments().contains(QStringLiteral("--recovery-only")) &&
        !checkTextLayoutUpdates(segment, text)) {
        std::fprintf(stderr, "Text position or raster updates changed behavior\n");
        return 1;
    }
    return 0;
}
