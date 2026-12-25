#include "preview_scene_segment.h"

#include "preview_scene_image_item.h"
#include "preview_scene_path_item.h"
#include "native_scene_timings.h"

#include <QCache>
#include <QDataStream>
#include <QFont>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGClipNode>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGOpacityNode>
#include <QSGTransformNode>
#include <QSet>
#ifdef MEGLER_TEST_POOL_THREAD
#include <QThread>
#endif
#include <QtGui/private/qtriangulator_p.h>
#include <QtMath>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace {

constexpr int commandPoolLimit = 256;
std::atomic<int> pooledCommandNodes{0};

bool reservePooledCommand()
{
    int current = pooledCommandNodes.load(std::memory_order_relaxed);
    while (current < commandPoolLimit) {
        if (pooledCommandNodes.compare_exchange_weak(current, current + 1,
                                                      std::memory_order_relaxed))
            return true;
    }
    return false;
}

QByteArray commandKey(const PreviewSceneCommand &command, int index)
{
    QByteArray result;
    QDataStream stream(&result, QIODevice::WriteOnly);
    if (command.identity.isEmpty()) {
        qWarning("Native scene command is missing its display-list identity");
        stream << quint8(0) << index;
    } else {
        stream << quint8(1) << command.identity << command.subIndex;
    }
    return result;
}

bool sameGeometry(const PreviewSceneCommand &a, const PreviewSceneCommand &b)
{
    return a.type == b.type && a.rect == b.rect &&
           a.radiusX == b.radiusX && a.radiusY == b.radiusY &&
           a.pathData == b.pathData && a.fillRule == b.fillRule &&
           a.style == b.style && a.strokeWidth == b.strokeWidth &&
           a.strokeCap == b.strokeCap && a.strokeJoin == b.strokeJoin &&
           a.miterLimit == b.miterLimit;
}

bool sameImage(const PreviewSceneCommand &a, const PreviewSceneCommand &b)
{
    return a.type == b.type && a.image.cacheKey() == b.image.cacheKey() &&
           a.eglFrame == b.eglFrame && a.rect == b.rect && a.sourceRect == b.sourceRect &&
           a.bitmapId == b.bitmapId && a.bitmapVersion == b.bitmapVersion &&
           a.smooth == b.smooth && (a.type != PreviewSceneCommand::EglTexture ||
                                    (a.style == b.style && a.color == b.color));
}

bool sameText(const PreviewSceneCommand &a, const PreviewSceneCommand &b)
{
    return a.type == b.type && a.text == b.text && a.color == b.color &&
           a.textX == b.textX && a.baseline == b.baseline && a.fontSize == b.fontSize &&
           a.textScaleX == b.textScaleX && a.letterSpacing == b.letterSpacing &&
           a.alignment == b.alignment && a.fakeBold == b.fakeBold;
}

bool sameTextRaster(const PreviewSceneCommand &a, const PreviewSceneCommand &b)
{
    return a.type == b.type && a.text == b.text && a.color == b.color &&
           a.fontSize == b.fontSize && a.letterSpacing == b.letterSpacing &&
           a.fakeBold == b.fakeBold;
}

void countChurn(NativeSceneTimings::ChurnCounts *counts, const PreviewSceneCommand &command,
                bool created, bool withRoot)
{
    const QVector<quint64> &identity = command.identity;
    NativeSceneTimings::IdentityClass kind = NativeSceneTimings::OtherCommand;
    if (identity.size() >= 2 && identity[0] == 0)
        kind = NativeSceneTimings::RootCommand;
    else if (identity.size() >= 4 && identity[0] == 1)
        kind = NativeSceneTimings::NodeCommand;
    if (created)
        ++counts->created[kind];
    else {
        ++counts->removed[kind];
        if (withRoot)
            ++counts->removedWithRoot[kind];
    }
    if (kind == NativeSceneTimings::NodeCommand && identity[2] != 0) {
        if (created)
            ++counts->repeatedCreated;
        else
            ++counts->repeatedRemoved;
    }
}

struct TextLayout
{
    qreal advance = 0;
    qreal left = 0;
    qreal top = 0;
    int width = 0;
    int height = 0;
    bool valid = false;
};

class CommandNode : public QSGTransformNode
{
public:
    CommandNode()
    {
        clip = new QSGClipNode;
        clipGeometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 4);
        clip->setGeometry(clipGeometry);
        clip->setFlag(QSGNode::OwnsGeometry, true);
        clip->setIsRectangular(true);
        opacity = new QSGOpacityNode;
        appendChildNode(clip);
        clip->appendChildNode(opacity);
    }

    ~CommandNode() override
    {
        if (!clip->parent())
            delete clip;
    }

    void setClipping(bool enabled)
    {
        if (enabled == bool(clip->parent()))
            return;
        if (enabled) {
            removeChildNode(opacity);
            appendChildNode(clip);
            clip->appendChildNode(opacity);
        } else {
            clip->removeChildNode(opacity);
            removeChildNode(clip);
            appendChildNode(opacity);
        }
    }

    QSGClipNode *clip;
    QSGGeometry *clipGeometry;
    QSGOpacityNode *opacity;
    QSGNode *content = nullptr;
    PreviewSceneCommand previous;
    QString previousFont;
    TextLayout textLayout;
    bool initialized = false;
    bool seen = false;
    NativeSceneTimings::IdentityClass pooledKind = NativeSceneTimings::OtherCommand;
    bool pooledRepeated = false;
};

constexpr size_t clipMeshGlobalLimit = 4 * 1024 * 1024;
constexpr size_t clipMeshSegmentLimit = 64 * 1024;
std::atomic<size_t> clipMeshBytes{0};

class SegmentNode : public QSGNode
{
public:
    struct ClipMesh {
        QVector<QPainterPath::Element> elements;
        Qt::FillRule fillRule = Qt::OddEvenFill;
        QVector<QSGGeometry::Point2D> vertices;
        size_t bytes = 0;

        bool matches(const QPainterPath &path) const
        {
            if (fillRule != path.fillRule() || elements.size() != path.elementCount())
                return false;
            for (int i = 0; i < elements.size(); ++i) {
                const QPainterPath::Element x = elements.at(i);
                const QPainterPath::Element y = path.elementAt(i);
                if (x.type != y.type || x.x != y.x || x.y != y.y)
                    return false;
            }
            return true;
        }
    };
    SegmentNode()
    {
#ifdef MEGLER_TEST_POOL_THREAD
        poolThread = QThread::currentThread();
#endif
        NativeSceneTimings::ChurnCounts counts;
        counts.rootsCreated = 1;
        NativeSceneTimings::instance().churnChanged(counts);
    }

    ~SegmentNode() override
    {
#ifdef MEGLER_TEST_POOL_THREAD
        if (!freeNodes.isEmpty() && poolThread != QThread::currentThread())
            qFatal("Pooled scene nodes destroyed outside their scene-graph thread");
#endif
        clipMeshes.clear();
        clipMeshBytes.fetch_sub(cachedClipBytes, std::memory_order_relaxed);
        NativeSceneTimings::ChurnCounts counts;
        counts.rootsDestroyed = 1;
        for (auto it = nodes.constBegin(); it != nodes.constEnd(); ++it)
            countChurn(&counts, it.value()->previous, false, true);
        for (CommandNode *node : freeNodes) {
            ++counts.removed[node->pooledKind];
            ++counts.removedWithRoot[node->pooledKind];
            if (node->pooledRepeated)
                ++counts.repeatedRemoved;
            delete node;
            pooledCommandNodes.fetch_sub(1, std::memory_order_relaxed);
        }
        NativeSceneTimings::instance().nodesChanged(0, quint64(nodes.size() + freeNodes.size()), -qint64(hidden),
                                                     0, -qint64(missingContent), 0, 0, &counts);
    }

    void cacheClipMesh(const QPainterPath &path, const QSGGeometry::Point2D *vertices, int count)
    {
        if (path.elementCount() > 4096 || count > 16384)
            return;
        const size_t bytes = size_t(path.elementCount()) * sizeof(QPainterPath::Element) +
                             size_t(count) * sizeof(QSGGeometry::Point2D) + 256;
        if (bytes > clipMeshSegmentLimit)
            return;
        while (!clipMeshes.isEmpty() &&
               (clipMeshes.size() >= 8 || cachedClipBytes + bytes > clipMeshSegmentLimit)) {
            const size_t removed = clipMeshes.last().bytes;
            clipMeshes.removeLast();
            cachedClipBytes -= removed;
            clipMeshBytes.fetch_sub(removed, std::memory_order_relaxed);
        }
        size_t current = clipMeshBytes.load(std::memory_order_relaxed);
        do {
            if (current > clipMeshGlobalLimit - bytes)
                return;
        } while (!clipMeshBytes.compare_exchange_weak(current, current + bytes,
                                                       std::memory_order_relaxed));
        ClipMesh mesh;
        mesh.bytes = bytes;
        mesh.fillRule = path.fillRule();
        mesh.elements.reserve(path.elementCount());
        for (int i = 0; i < path.elementCount(); ++i)
            mesh.elements.append(path.elementAt(i));
        mesh.vertices.reserve(count);
        mesh.vertices.resize(count);
        if (count)
            std::copy(vertices, vertices + count, mesh.vertices.begin());
        clipMeshes.prepend(mesh);
        cachedClipBytes += bytes;
    }

    QHash<QByteArray, CommandNode *> nodes;
    QVector<CommandNode *> freeNodes;
#ifdef MEGLER_TEST_POOL_THREAD
    QThread *poolThread = nullptr;
#endif
    QVector<ClipMesh> clipMeshes;
    size_t cachedClipBytes = 0;
    quint64 hidden = 0;
    quint64 missingContent = 0;
};

PreviewScenePathData paintData(const PreviewSceneCommand &command)
{
    PreviewScenePathData result;
    result.path = command.pathData;
    result.fillRule = command.fillRule;
    result.color = command.color;
    result.linearGradient = command.linearGradient;
    result.style = command.style;
    result.strokeWidth = command.strokeWidth;
    result.strokeCap = command.strokeCap;
    result.strokeJoin = command.strokeJoin;
    result.miterLimit = command.miterLimit;
    return result;
}

QPainterPath shapePath(const PreviewSceneCommand &command)
{
    QPainterPath path;
    if (command.type == PreviewSceneCommand::Ellipse)
        path.addEllipse(command.rect);
    else if (command.type == PreviewSceneCommand::RoundRectangle)
        path.addRoundedRect(command.rect, command.radiusX, command.radiusY);
    else
        path.addRect(command.rect);
    return path;
}

QRectF textRect(const TextLayout &layout, const PreviewSceneCommand &command)
{
    const qreal scale = command.textScaleX > 0 ? command.textScaleX : 1;
    const qreal alignedX = command.textX -
        (command.alignment == 1 ? layout.advance / 2 :
         command.alignment == 2 ? layout.advance : 0);
    return QRectF(alignedX + layout.left * scale, command.baseline + layout.top,
                  layout.width * scale, layout.height);
}

QImage textImage(const PreviewSceneCommand &command, const QString &family,
                 TextLayout *layout, QRectF *target)
{
    static thread_local QCache<QByteArray, QImage> textImages{8192};
    layout->valid = false;
    if (!std::isfinite(double(command.fontSize)) || command.fontSize < 1 ||
        command.fontSize > 8192) {
        qWarning("Native scene text run has an invalid font size");
        return QImage();
    }
    QFont font(family);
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
    const qreal requestedWidth = right - left;
    const qreal requestedHeight = bottom - top;
    if (!std::isfinite(double(requestedWidth)) || !std::isfinite(double(requestedHeight)) ||
        requestedWidth <= 0 || requestedHeight <= 0 ||
        requestedWidth > 8192 || requestedHeight > 8192 ||
        requestedWidth * requestedHeight > 16777216) {
        static std::atomic<int> oversizedTextWarnings{0};
        if (oversizedTextWarnings.fetch_add(1, std::memory_order_relaxed) < 8) {
            qWarning("Native scene text run omitted: chars=%d font=%.2f spacing=%.2f "
                     "advance=%.2f raster=%.2fx%.2f",
                     command.text.size(), double(command.fontSize), double(command.letterSpacing),
                     double(advance), double(requestedWidth), double(requestedHeight));
        }
        return QImage();
    }
    const int width = qMax(1, qCeil(requestedWidth));
    const int height = qMax(1, qCeil(requestedHeight));
    layout->advance = advance;
    layout->left = left;
    layout->top = top;
    layout->width = width;
    layout->height = height;
    layout->valid = true;
    *target = textRect(*layout, command);

    QByteArray key;
    QDataStream stream(&key, QIODevice::WriteOnly);
    stream << command.text << font << command.color << width << height << left << top;
    if (QImage *cached = textImages.object(key))
        return *cached;
    NativeSceneTimings::instance().cacheMiss(NativeSceneTimings::TextRaster);
    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) {
        qWarning("Native scene could not allocate a text run texture");
        return image;
    }
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::TextAntialiasing);
    painter.setFont(font);
    painter.setPen(command.color);
    painter.drawText(QPointF(-left, -top), command.text);
    painter.end();
    textImages.insert(key, new QImage(image),
                      qMax(1, int((qint64(image.bytesPerLine()) * height + 1023) / 1024)));
    return image;
}

void replaceContent(CommandNode *node, QSGNode *content)
{
    if (node->content == content)
        return;
    if (node->content)
        node->opacity->removeChildNode(node->content);
    node->content = content;
    if (content)
        node->opacity->appendChildNode(content);
}

bool retainableRectangle(const CommandNode *node)
{
    const PreviewSceneCommand &command = node->previous;
    if (command.type != PreviewSceneCommand::Rectangle || command.style != MEGLER_GFX_FILL ||
        !command.rect.isValid() || !std::isfinite(double(command.rect.left())) ||
        !std::isfinite(double(command.rect.top())) ||
        !std::isfinite(double(command.rect.right())) ||
        !std::isfinite(double(command.rect.bottom())) || !node->content)
        return false;
    QSGNode *child = node->content->firstChild();
    if (!child || child->nextSibling() || child->type() != QSGNode::GeometryNodeType)
        return false;
    QSGGeometry *geometry = static_cast<QSGGeometryNode *>(child)->geometry();
    return geometry && geometry->drawingMode() == GL_TRIANGLES &&
        geometry->indexCount() == 0 && geometry->vertexCount() >= 3 &&
        geometry->vertexCount() <= 12 && geometry->vertexCount() % 3 == 0;
}

void updateCommand(SegmentNode *root, CommandNode *node, const PreviewSceneCommand &command,
                   QQuickWindow *window, const QString &fontFamily,
                   quint64 *textRepositions, quint64 *textImageUpdates, bool resetState)
{
    const bool first = !node->initialized;
    if (first || resetState || node->previous.matrix != command.matrix)
        node->setMatrix(QMatrix4x4(command.matrix));
    if (first || resetState || node->previous.clip != command.clip ||
        !previewSceneSameClipPath(node->previous.clipPath, command.clipPath)) {
        if (command.clipPath.isEmpty()) {
            node->clipGeometry->allocate(4);
            node->clipGeometry->setDrawingMode(GL_TRIANGLE_STRIP);
            QSGGeometry::updateRectGeometry(node->clipGeometry, command.clip);
            node->clip->setIsRectangular(true);
        } else {
            node->clipGeometry->setDrawingMode(GL_TRIANGLES);
            int hit = -1;
            for (int i = 0; i < root->clipMeshes.size(); ++i) {
                if (root->clipMeshes[i].matches(command.clipPath)) {
                    hit = i;
                    break;
                }
            }
            if (hit >= 0) {
                if (hit)
                    root->clipMeshes.prepend(root->clipMeshes.takeAt(hit));
                const QVector<QSGGeometry::Point2D> &vertices = root->clipMeshes.first().vertices;
                node->clipGeometry->allocate(vertices.size());
                if (!vertices.isEmpty())
                    std::copy(vertices.constBegin(), vertices.constEnd(),
                              node->clipGeometry->vertexDataAsPoint2D());
            } else {
                const QTriangleSet triangles = qTriangulate(command.clipPath);
                const int count = triangles.indices.size();
                node->clipGeometry->allocate(count);
                QSGGeometry::Point2D *vertices = node->clipGeometry->vertexDataAsPoint2D();
                bool valid = true;
                for (int i = 0; i < count; ++i) {
                    const quint32 index = triangles.indices.type() == QVertexIndexVector::UnsignedInt
                        ? static_cast<const quint32 *>(triangles.indices.data())[i]
                        : static_cast<const quint16 *>(triangles.indices.data())[i];
                    if (quint64(index) * 2 + 1 >= quint64(triangles.vertices.size())) {
                        qWarning("Native scene clip triangulation returned an invalid index");
                        node->clipGeometry->allocate(0);
                        valid = false;
                        break;
                    }
                    vertices[i].set(float(triangles.vertices.at(index * 2)),
                                    float(triangles.vertices.at(index * 2 + 1)));
                }
                if (valid)
                    root->cacheClipMesh(command.clipPath, vertices, count);
            }
            node->clip->setIsRectangular(false);
        }
        node->clip->setClipRect(command.clip);
        node->clip->markDirty(QSGNode::DirtyGeometry);
    }
    if (first || resetState || node->previous.opacity != command.opacity)
        node->opacity->setOpacity(command.opacity);

    if (!first && node->previous.type != command.type) {
        QSGNode *old = node->content;
        replaceContent(node, nullptr);
        delete old;
    }
    if (command.type == PreviewSceneCommand::Path ||
        command.type == PreviewSceneCommand::Rectangle ||
        command.type == PreviewSceneCommand::RoundRectangle ||
        command.type == PreviewSceneCommand::Ellipse) {
        bool geometryDirty = first || !sameGeometry(node->previous, command);
        if (resetState && !first && node->previous.type == PreviewSceneCommand::Rectangle &&
            command.type == PreviewSceneCommand::Rectangle && command.style == MEGLER_GFX_FILL &&
            node->previous.rect == command.rect)
            geometryDirty = false;
        if (geometryDirty || !node->initialized || node->previous.color != command.color ||
            node->previous.linearGradient != command.linearGradient) {
            NativeSceneTimedScope timing(NativeSceneTimings::Path);
            const PreviewScenePathData data = paintData(command);
            QSGNode *old = node->content;
            if (old)
                node->opacity->removeChildNode(old);
            QSGNode *updated = command.type == PreviewSceneCommand::Path
                ? previewSceneUpdatePathNode(old, data, geometryDirty, true)
                : previewSceneUpdatePainterPathNode(old, geometryDirty ? shapePath(command)
                                                                        : QPainterPath(),
                                                    data, geometryDirty);
            node->content = updated;
            if (updated)
                node->opacity->appendChildNode(updated);
        }
    } else if (command.type == PreviewSceneCommand::Bitmap ||
               command.type == PreviewSceneCommand::EglTexture) {
        if (first || !node->content || !sameImage(node->previous, command)) {
            PreviewSceneImageData data;
            data.image = command.image;
            data.nativeFrame = command.eglFrame;
            data.targetRect = command.rect;
            data.sourceRect = command.sourceRect;
            data.bitmapId = command.bitmapId;
            data.bitmapVersion = command.bitmapVersion;
            data.smooth = command.smooth;
            if (command.type == PreviewSceneCommand::EglTexture) {
                data.filter = command.style;
                data.filterColor = command.color;
            }
            QSGNode *old = node->content;
            if (old)
                node->opacity->removeChildNode(old);
            node->content = previewSceneUpdateImageNode(window, old, data);
            if (node->content)
                node->opacity->appendChildNode(node->content);
        }
    } else if (command.type == PreviewSceneCommand::Text) {
        if (first || !node->content || !sameText(node->previous, command) ||
            node->previousFont != fontFamily) {
            if (!first && node->content && node->textLayout.valid &&
                node->previousFont == fontFamily && sameTextRaster(node->previous, command)) {
                previewSceneUpdateImageRect(node->content, textRect(node->textLayout, command));
                ++*textRepositions;
            } else {
                ++*textImageUpdates;
                PreviewSceneImageData data;
                data.image = textImage(command, fontFamily, &node->textLayout,
                                       &data.targetRect);
                data.smooth = true;
                data.retainTextTexture = true;
                QSGNode *old = node->content;
                if (old)
                    node->opacity->removeChildNode(old);
                node->content = previewSceneUpdateImageNode(window, old, data);
                if (node->content)
                    node->opacity->appendChildNode(node->content);
            }
        }
    } else {
        qWarning("Native scene control was submitted to a graphics segment");
    }
    node->previous = command;
    node->previousFont = fontFamily;
    node->initialized = true;
    QRectF contentBounds;
    if (command.type == PreviewSceneCommand::Bitmap ||
        command.type == PreviewSceneCommand::EglTexture ||
        (command.type == PreviewSceneCommand::Rectangle && command.style == MEGLER_GFX_FILL))
        contentBounds = command.rect;
    else if (command.type == PreviewSceneCommand::Text && node->textLayout.valid)
        contentBounds = textRect(node->textLayout, command);
    const bool bounded = contentBounds.isValid() &&
        std::isfinite(double(contentBounds.left())) && std::isfinite(double(contentBounds.top())) &&
        std::isfinite(double(contentBounds.right())) && std::isfinite(double(contentBounds.bottom()));
    // Separate clip nodes prevent QSG batching, even for identical clips.
    node->setClipping(!(command.clipPath.isEmpty() && bounded &&
                        command.clip.isValid() && command.clip.contains(contentBounds)));
}

}

PreviewSceneSegment::PreviewSceneSegment(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
    NativeSceneTimings::ChurnCounts counts;
    counts.segmentItemsCreated = 1;
    NativeSceneTimings::instance().churnChanged(counts);
}

PreviewSceneSegment::~PreviewSceneSegment()
{
    NativeSceneTimings::ChurnCounts counts;
    counts.segmentItemsDestroyed = 1;
    NativeSceneTimings::instance().churnChanged(counts);
}

void PreviewSceneSegment::setCommands(const PreviewSceneFrame &commands)
{
    m_commands = commands;
    update();
}

void PreviewSceneSegment::setFontFamily(const QString &fontFamily)
{
    if (m_fontFamily == fontFamily)
        return;
    m_fontFamily = fontFamily;
    update();
}

QSGNode *PreviewSceneSegment::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    NativeSceneTimedScope timing(NativeSceneTimings::Update);
    SegmentNode *root = static_cast<SegmentNode *>(oldNode);
    if (!root)
        root = new SegmentNode;
    QHash<QByteArray, quint32> occurrences;
    QVector<QByteArray> keys;
    keys.reserve(m_commands.size());
    quint64 created = 0;
    quint64 removed = 0;
    quint64 hidden = 0;
    quint64 missing = 0;
    quint64 createdMissing = 0;
    quint64 textRepositions = 0;
    quint64 textImageUpdates = 0;
    NativeSceneTimings::ChurnCounts churn;
    QSet<quint64> priorNodeIds;
    QSet<quint64> nextNodeIds;
    bool nodeIdsPrepared = false;
    auto prepareNodeIds = [&]() {
        if (nodeIdsPrepared)
            return;
        for (auto it = root->nodes.constBegin(); it != root->nodes.constEnd(); ++it) {
            const QVector<quint64> &identity = it.value()->previous.identity;
            if (identity.size() >= 4 && identity[0] == 1)
                priorNodeIds.insert(identity[1]);
        }
        for (const PreviewSceneCommand &next : m_commands) {
            const QVector<quint64> &identity = next.identity;
            if (identity.size() >= 4 && identity[0] == 1)
                nextNodeIds.insert(identity[1]);
        }
        nodeIdsPrepared = true;
    };
    for (int i = 0; i < m_commands.size(); ++i) {
        const PreviewSceneCommand &command = m_commands.at(i);
        QByteArray key = commandKey(command, i);
        const quint32 occurrence = occurrences.value(key, 0);
        occurrences.insert(key, occurrence + 1);
        if (occurrence) {
            qWarning("Native scene received a duplicate command identity");
            ++churn.duplicateKeys;
        }
        QDataStream keyStream(&key, QIODevice::Append);
        keyStream << occurrence;
        keys.append(key);
        CommandNode *existing = root->nodes.value(key, nullptr);
        if (existing)
            existing->seen = true;
    }
    // Retire missing nodes before adding replacements so this frame can reuse them.
    for (auto it = root->nodes.begin(); it != root->nodes.end();) {
        CommandNode *node = it.value();
        if (node->seen) {
            node->seen = false;
            ++it;
        } else {
            prepareNodeIds();
            const bool poolNode = node->content &&
                root->freeNodes.size() < qMin(m_commands.size(), commandPoolLimit) &&
                reservePooledCommand();
            if (!poolNode) {
                const QVector<quint64> &identity = node->previous.identity;
                if (identity.size() >= 4 && identity[0] == 1) {
                    prepareNodeIds();
                    if (nextNodeIds.contains(identity[1]))
                        ++churn.nodeRemovedNextIdInSegment;
                    else
                        ++churn.nodeRemovedNextIdAbsent;
                }
                countChurn(&churn, node->previous, false, false);
            }
            root->removeChildNode(node);
            if (poolNode) {
                const QVector<quint64> &identity = node->previous.identity;
                node->pooledKind = identity.size() >= 2 && identity[0] == 0
                    ? NativeSceneTimings::RootCommand
                    : identity.size() >= 4 && identity[0] == 1
                        ? NativeSceneTimings::NodeCommand : NativeSceneTimings::OtherCommand;
                node->pooledRepeated = node->pooledKind == NativeSceneTimings::NodeCommand &&
                    identity[2] != 0;
                const bool keepRectangle = retainableRectangle(node);
                PreviewSceneCommand previousCommand;
                if (keepRectangle) {
                    previousCommand.type = PreviewSceneCommand::Rectangle;
                    previousCommand.rect = node->previous.rect;
                    previousCommand.style = MEGLER_GFX_FILL;
                    previousCommand.color = node->previous.color;
                    previousCommand.linearGradient = node->previous.linearGradient;
                } else {
                    QSGNode *old = node->content;
                    replaceContent(node, nullptr);
                    delete old;
                }
                node->previous = previousCommand;
                node->previousFont.clear();
                node->textLayout = TextLayout();
                node->initialized = keepRectangle;
                node->clipGeometry->allocate(4);
                node->clipGeometry->setDrawingMode(GL_TRIANGLE_STRIP);
                node->clip->markDirty(QSGNode::DirtyGeometry);
                root->freeNodes.append(node);
            } else {
                delete node;
                ++removed;
            }
            it = root->nodes.erase(it);
        }
    }
    QSGNode *previous = nullptr;
    for (int i = 0; i < m_commands.size(); ++i) {
        const PreviewSceneCommand &command = m_commands.at(i);
        const QByteArray &key = keys.at(i);
        CommandNode *node = root->nodes.value(key, nullptr);
        bool fromPool = false;
        if (!node && !root->freeNodes.isEmpty()) {
            int poolIndex = root->freeNodes.size() - 1;
            if (command.type == PreviewSceneCommand::Rectangle && command.style == MEGLER_GFX_FILL) {
                const int start = qMax(0, poolIndex - 3);
                for (int candidate = poolIndex; candidate >= start; --candidate) {
                    CommandNode *available = root->freeNodes.at(candidate);
                    if (available->initialized && available->previous.type == PreviewSceneCommand::Rectangle &&
                        available->previous.rect == command.rect) {
                        poolIndex = candidate;
                        break;
                    }
                }
            }
            node = root->freeNodes.takeAt(poolIndex);
            pooledCommandNodes.fetch_sub(1, std::memory_order_relaxed);
            root->nodes.insert(key, node);
            fromPool = true;
            ++churn.pooledReused;
            if (node->initialized && node->previous.type == PreviewSceneCommand::Rectangle &&
                command.type == PreviewSceneCommand::Rectangle && command.style == MEGLER_GFX_FILL &&
                node->previous.rect == command.rect)
                ++churn.pooledGeometryReused;
        }
        const bool newlyCreated = !node;
        if (!node) {
            if (command.identity.size() >= 4 && command.identity[0] == 1) {
                prepareNodeIds();
                if (priorNodeIds.contains(command.identity[1]))
                    ++churn.nodeCreatedPriorIdInSegment;
                else
                    ++churn.nodeCreatedPriorIdAbsent;
            }
            countChurn(&churn, command, true, false);
            node = new CommandNode;
            ++created;
            root->nodes.insert(key, node);
            if (previous)
                root->insertChildNodeAfter(node, previous);
            else
                root->prependChildNode(node);
        } else if (fromPool) {
            if (previous)
                root->insertChildNodeAfter(node, previous);
            else
                root->prependChildNode(node);
        } else if (node->previousSibling() != previous) {
            root->removeChildNode(node);
            if (previous)
                root->insertChildNodeAfter(node, previous);
            else
                root->prependChildNode(node);
        }
        updateCommand(root, node, command, window(), m_fontFamily,
                      &textRepositions, &textImageUpdates, fromPool);
        if (!node->content) {
            ++missing;
            if (newlyCreated)
                ++createdMissing;
        }
        if (!node->content || command.opacity <= 0 || command.clip.isEmpty())
            ++hidden;
        previous = node;
    }
    NativeSceneTimings::instance().nodesChanged(created, removed, qint64(hidden) - qint64(root->hidden),
                                                createdMissing, qint64(missing) - qint64(root->missingContent),
                                                textRepositions, textImageUpdates, &churn);
    root->hidden = hidden;
    root->missingContent = missing;
    return root;
}
