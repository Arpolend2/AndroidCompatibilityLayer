#include "preview_scene_image_item.h"
#include "preview_scene_egl_texture.h"
#include "native_scene_timings.h"

#include <QHash>
#include <QCache>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGTextureMaterial>
#include <QSGTexture>
#include <QSet>
#include <QtAlgorithms>
#include <EGL/egl.h>

namespace {

struct TextureEntry {
    QSGTexture *texture = nullptr;
    int references = 0;
    int cacheCost = 0;
};

typedef QHash<QString, TextureEntry> WindowTextures;
QHash<QQuickWindow *, WindowTextures> texturesByWindow;
QHash<QQuickWindow *, QCache<QString, QSGTexture> *> idleTextTextures;
QSet<QQuickWindow *> connectedWindows;
QHash<QQuickWindow *, quint64> textureGenerations;
QMutex texturesMutex;

void clearWindowTextures(QQuickWindow *window)
{
    QList<QSGTexture *> textures;
    QCache<QString, QSGTexture> *idle = nullptr;
    {
        QMutexLocker lock(&texturesMutex);
        const WindowTextures entries = texturesByWindow.take(window);
        idle = idleTextTextures.take(window);
        ++textureGenerations[window];
        for (WindowTextures::const_iterator it = entries.constBegin(); it != entries.constEnd(); ++it)
            textures.append(it.value().texture);
    }
    qDeleteAll(textures);
    delete idle;
}

QSGTexture *acquireTexture(QQuickWindow *window, const QString &key, const QImage &image,
                           bool retainTextTexture)
{
    if (!window || key.isEmpty() || image.isNull())
        return nullptr;

    QMutexLocker lock(&texturesMutex);
    WindowTextures &entries = texturesByWindow[window];
    WindowTextures::iterator found = entries.find(key);
    if (found != entries.end()) {
        ++found.value().references;
        return found.value().texture;
    }

    QCache<QString, QSGTexture> *idle = idleTextTextures.value(window, nullptr);
    QSGTexture *texture = retainTextTexture && idle ? idle->take(key) : nullptr;
    if (!texture) {
        NativeSceneTimings::instance().cacheMiss(NativeSceneTimings::Texture);
        texture = window->createTextureFromImage(image, QQuickWindow::TextureCanUseAtlas);
    }
    if (!texture) {
        if (entries.isEmpty())
            texturesByWindow.remove(window);
        return nullptr;
    }
    TextureEntry entry;
    entry.texture = texture;
    entry.references = 1;
    if (retainTextTexture)
        entry.cacheCost = int(qMin<qint64>(8193, qMax<qint64>(1,
            (qint64(image.width()) * image.height() * 4 + 1023) / 1024)));
    entries.insert(key, entry);
    if (!connectedWindows.contains(window)) {
        connectedWindows.insert(window);
        QObject::connect(window, &QQuickWindow::sceneGraphInvalidated, window,
                         [window]() { clearWindowTextures(window); }, Qt::DirectConnection);
        QObject::connect(window, &QObject::destroyed, [window]() {
            QMutexLocker lock(&texturesMutex);
            texturesByWindow.remove(window);
            delete idleTextTextures.take(window);
            connectedWindows.remove(window);
            textureGenerations.remove(window);
        });
    }
    return texture;
}

QSGTexture *acquireEglTexture(QQuickWindow *window, const QString &key,
                              const PreviewSceneEglFramePtr &frame)
{
    if (!window || key.isEmpty() || !frame || (!frame->frame.image && !frame->importTexture) ||
        frame->frame.width <= 0 || frame->frame.height <= 0)
        return nullptr;

    QMutexLocker lock(&texturesMutex);
    WindowTextures &entries = texturesByWindow[window];
    WindowTextures::iterator found = entries.find(key);
    if (found != entries.end()) {
        ++found.value().references;
        return found.value().texture;
    }

    NativeSceneTimings::instance().cacheMiss(NativeSceneTimings::Texture);
    QOpenGLContext *context = QOpenGLContext::currentContext();
    if (!context || !context->isOpenGLES() ||
        (!frame->importTexture && eglGetCurrentDisplay() != frame->frame.display)) {
        qWarning("Native scene EGL frame does not match the current GLES display");
        if (entries.isEmpty())
            texturesByWindow.remove(window);
        return nullptr;
    }

    QString importError;
    const GLuint textureId = frame->importTexture
        ? frame->importTexture(&importError) : aurora_egl_frame_import(&frame->frame);
    if (!textureId) {
        qWarning().noquote() << "Native scene could not import a texture into the current GLES context:"
                             << (importError.isEmpty() ? QStringLiteral("EGL import failed") : importError);
        if (entries.isEmpty())
            texturesByWindow.remove(window);
        return nullptr;
    }
    QQuickWindow::CreateTextureOptions options(QQuickWindow::TextureOwnsGLTexture);
    options |= QQuickWindow::TextureHasAlphaChannel;
    QSGTexture *texture = window->createTextureFromId(
        textureId, QSize(frame->frame.width, frame->frame.height), options);
    if (!texture) {
        context->functions()->glDeleteTextures(1, &textureId);
        if (entries.isEmpty())
            texturesByWindow.remove(window);
        return nullptr;
    }

    TextureEntry entry;
    entry.texture = texture;
    entry.references = 1;
    entries.insert(key, entry);
    if (!connectedWindows.contains(window)) {
        connectedWindows.insert(window);
        QObject::connect(window, &QQuickWindow::sceneGraphInvalidated, window,
                         [window]() { clearWindowTextures(window); }, Qt::DirectConnection);
        QObject::connect(window, &QObject::destroyed, [window]() {
            QMutexLocker lock(&texturesMutex);
            texturesByWindow.remove(window);
            delete idleTextTextures.take(window);
            connectedWindows.remove(window);
            textureGenerations.remove(window);
        });
    }
    return texture;
}

quint64 textureGeneration(QQuickWindow *window)
{
    QMutexLocker lock(&texturesMutex);
    return textureGenerations.value(window, 0);
}

void releaseTexture(QQuickWindow *window, const QString &key)
{
    if (!window || key.isEmpty())
        return;

    QSGTexture *texture = nullptr;
    {
        QMutexLocker lock(&texturesMutex);
        QHash<QQuickWindow *, WindowTextures>::iterator windowIt = texturesByWindow.find(window);
        if (windowIt == texturesByWindow.end())
            return;
        WindowTextures::iterator textureIt = windowIt.value().find(key);
        if (textureIt == windowIt.value().end())
            return;
        if (--textureIt.value().references == 0) {
            texture = textureIt.value().texture;
            const int cost = textureIt.value().cacheCost;
            windowIt.value().erase(textureIt);
            if (cost > 0) {
                QCache<QString, QSGTexture> *&idle = idleTextTextures[window];
                if (!idle) idle = new QCache<QString, QSGTexture>(8192);
                idle->insert(key, texture, cost);
                texture = nullptr;
            }
        }
        if (windowIt.value().isEmpty()) {
            texturesByWindow.erase(windowIt);
        }
    }
    delete texture;
}

QString textureKey(const QImage &image, quint32 id, quint32 version)
{
    return QString::number(id) + QLatin1Char(':') + QString::number(version) +
           QLatin1Char(':') + QString::number(image.cacheKey());
}

QString eglTextureKey(const PreviewSceneEglFramePtr &frame)
{
    return QStringLiteral("egl:%1").arg(
        QString::number(reinterpret_cast<quintptr>(frame.get()), 16));
}

class SharedTextureNode : public QSGGeometryNode
{
public:
    SharedTextureNode()
        : m_geometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4)
    {
        m_geometry.setDrawingMode(GL_TRIANGLE_STRIP);
        setGeometry(&m_geometry);
        setMaterial(&m_material);
        setOpaqueMaterial(&m_opaqueMaterial);
    }

    ~SharedTextureNode() override
    {
        if (generation == textureGeneration(window))
            releaseTexture(window, key);
    }

    QSGTexture *texture() const { return m_material.texture(); }

    void setTexture(QSGTexture *texture)
    {
        m_material.setTexture(texture);
        m_opaqueMaterial.setTexture(texture);
        setOpaqueMaterial(texture->hasAlphaChannel() ? nullptr : &m_opaqueMaterial);
        markDirty(DirtyMaterial);
    }

    void setFiltering(QSGTexture::Filtering filtering)
    {
        if (m_material.filtering() == filtering)
            return;
        m_material.setFiltering(filtering);
        m_opaqueMaterial.setFiltering(filtering);
        markDirty(DirtyMaterial);
    }

    void updateGeometry(const QRectF &target, const QRectF &source, bool flip)
    {
        m_source = source;
        m_flip = flip;
        setRect(target);
    }

    void setRect(const QRectF &target)
    {
        const QSize size = texture()->textureSize();
        const QRectF atlas = texture()->normalizedTextureSubRect();
        QRectF uv(atlas.x() + m_source.x() * atlas.width() / size.width(),
                  atlas.y() + m_source.y() * atlas.height() / size.height(),
                  m_source.width() * atlas.width() / size.width(),
                  m_source.height() * atlas.height() / size.height());
        if (m_flip)
            uv = QRectF(uv.x(), uv.y() + uv.height(), uv.width(), -uv.height());
        QSGGeometry::updateTexturedRectGeometry(&m_geometry, target, uv);
        markDirty(DirtyGeometry);
    }

    QQuickWindow *window = nullptr;
    QString key;
    quint64 generation = 0;
    PreviewSceneEglFramePtr nativeFrame;

private:
    QSGGeometry m_geometry;
    QSGTextureMaterial m_material;
    QSGOpaqueTextureMaterial m_opaqueMaterial;
    QRectF m_source;
    bool m_flip = false;
};

}

PreviewSceneImageItem::PreviewSceneImageItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

void PreviewSceneImageItem::setImage(const QImage &image)
{
    if (m_image.cacheKey() == image.cacheKey())
        return;
    m_image = image;
    emit imageChanged();
    update();
}

void PreviewSceneImageItem::setNativeFrame(const QVariant &frame)
{
    if (m_nativeFrame.value<PreviewSceneEglFramePtr>() ==
        frame.value<PreviewSceneEglFramePtr>())
        return;
    m_nativeFrame = frame;
    emit nativeFrameChanged();
    update();
}

void PreviewSceneImageItem::setSourceRect(const QRectF &rect)
{
    if (m_sourceRect == rect)
        return;
    m_sourceRect = rect;
    emit sourceRectChanged();
    update();
}

void PreviewSceneImageItem::setSmooth(bool smooth)
{
    if (m_smooth == smooth)
        return;
    m_smooth = smooth;
    emit smoothChanged();
    update();
}

void PreviewSceneImageItem::setBitmapId(quint32 id)
{
    if (m_bitmapId == id)
        return;
    m_bitmapId = id;
    emit bitmapIdChanged();
    update();
}

void PreviewSceneImageItem::setBitmapVersion(quint32 version)
{
    if (m_bitmapVersion == version)
        return;
    m_bitmapVersion = version;
    emit bitmapVersionChanged();
    update();
}

QSGNode *PreviewSceneImageItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    PreviewSceneImageData data;
    data.image = m_image;
    data.nativeFrame = m_nativeFrame.value<PreviewSceneEglFramePtr>();
    data.targetRect = boundingRect();
    data.sourceRect = m_sourceRect;
    data.bitmapId = m_bitmapId;
    data.bitmapVersion = m_bitmapVersion;
    data.smooth = m_smooth;
    return previewSceneUpdateImageNode(window(), oldNode, data);
}

QSGNode *previewSceneUpdateImageNode(QQuickWindow *window, QSGNode *oldNode,
                                     const PreviewSceneImageData &data)
{
    SharedTextureNode *node = static_cast<SharedTextureNode *>(oldNode);
    const PreviewSceneEglFramePtr &eglFrame = data.nativeFrame;
    const QSize sourceSize = eglFrame
        ? QSize(eglFrame->frame.width, eglFrame->frame.height) : data.image.size();
    if (sourceSize.isEmpty() || data.targetRect.width() <= 0 ||
        data.targetRect.height() <= 0 || !window) {
        delete node;
        return nullptr;
    }

    const QRectF source = data.sourceRect.isValid() && !data.sourceRect.isEmpty()
        ? data.sourceRect : QRectF(QPointF(0, 0), QSizeF(sourceSize));
    if (source.left() < 0 || source.top() < 0 || source.right() > sourceSize.width() ||
        source.bottom() > sourceSize.height()) {
        qWarning("Native scene bitmap source rectangle is outside its image");
        delete node;
        return nullptr;
    }

    const QString key = eglFrame ? eglTextureKey(eglFrame)
        : (data.retainTextTexture ? QStringLiteral("text:") : QString()) +
          textureKey(data.image, data.bitmapId, data.bitmapVersion);
    QSGTexture *texture = nullptr;
    if (node && node->window == window && node->key == key &&
        node->generation == textureGeneration(window)) {
        texture = node->texture();
    } else {
        texture = eglFrame ? acquireEglTexture(window, key, eglFrame)
                           : acquireTexture(window, key, data.image, data.retainTextTexture);
        if (!texture) {
            qWarning("Native scene could not create a shared bitmap texture");
            delete node;
            return nullptr;
        }
        if (!node) {
            node = new SharedTextureNode;
            node->setTexture(texture);
        } else {
            QQuickWindow *oldWindow = node->window;
            const QString oldKey = node->key;
            const bool oldReferenceValid = node->generation == textureGeneration(oldWindow);
            node->setTexture(texture);
            if (oldReferenceValid)
                releaseTexture(oldWindow, oldKey);
        }
        node->window = window;
        node->key = key;
        node->generation = textureGeneration(window);
    }

    node->updateGeometry(data.targetRect, source, bool(eglFrame));
    node->nativeFrame = eglFrame;
    node->setFiltering(data.smooth ? QSGTexture::Linear : QSGTexture::Nearest);
    return node;
}

void previewSceneUpdateImageRect(QSGNode *node, const QRectF &rect)
{
    static_cast<SharedTextureNode *>(node)->setRect(rect);
}
