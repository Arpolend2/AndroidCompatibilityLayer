#include "preview_scene_image_item.h"
#include "preview_scene_egl_texture.h"
#include "preview_scene_frame.h"
#include "native_scene_timings.h"

#include <QHash>
#include <QCache>
#include <QList>
#include <QMutex>
#include <QMutexLocker>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QOpenGLShaderProgram>
#include <QQuickWindow>
#include <QSGGeometryNode>
#include <QSGTextureMaterial>
#include <QSGTexture>
#include <QVector4D>
#include <QSet>
#include <QtAlgorithms>
#include <EGL/egl.h>
#include <functional>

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

class FilteredTextureMaterial;

class FilteredTextureShader : public QSGMaterialShader
{
public:
    const char *const *attributeNames() const override
    {
        static const char *names[] = {"vertex", "texCoord", nullptr};
        return names;
    }
    void updateState(const RenderState &state, QSGMaterial *material, QSGMaterial *) override;

protected:
    const char *vertexShader() const override
    {
        return "attribute highp vec2 vertex;\n"
               "attribute highp vec2 texCoord;\n"
               "uniform highp mat4 qt_Matrix;\n"
               "varying highp vec2 uv;\n"
               "void main() { uv = texCoord; gl_Position = qt_Matrix * vec4(vertex, 0.0, 1.0); }\n";
    }
    const char *fragmentShader() const override
    {
        return "#ifdef GL_ES\nprecision mediump float;\n#endif\n"
               "varying highp vec2 uv;\n"
               "uniform sampler2D source;\n"
               "uniform vec4 tint;\n"
               "uniform float opacity;\n"
               "uniform float atop;\n"
               "void main() {\n"
               "  vec4 pixel = texture2D(source, uv);\n"
               "  vec4 result = tint * pixel.a;\n"
               "  result.rgb += pixel.rgb * (1.0 - tint.a) * atop;\n"
               "  result.a += pixel.a * (1.0 - tint.a) * atop;\n"
               "  gl_FragColor = result * opacity;\n"
               "}\n";
    }
};

class FilteredTextureMaterial : public QSGMaterial
{
public:
    FilteredTextureMaterial() { setFlag(Blending); }
    QSGMaterialType *type() const override
    {
        static QSGMaterialType materialType;
        return &materialType;
    }
    QSGMaterialShader *createShader() const override { return new FilteredTextureShader; }
    int compare(const QSGMaterial *other) const override
    {
        const std::less<const QSGMaterial *> less;
        return less(this, other) ? -1 : less(other, this) ? 1 : 0;
    }
    QSGTexture *texture = nullptr;
    QColor color;
    int filter = PreviewSceneCommand::NoEglFilter;
};

void FilteredTextureShader::updateState(const RenderState &state, QSGMaterial *material, QSGMaterial *)
{
    const auto *filtered = static_cast<FilteredTextureMaterial *>(material);
    if (state.isMatrixDirty())
        program()->setUniformValue("qt_Matrix", state.combinedMatrix());
    const QColor &color = filtered->color;
    const float alpha = float(color.alphaF());
    program()->setUniformValue("tint", QVector4D(float(color.redF()) * alpha,
                                                 float(color.greenF()) * alpha,
                                                 float(color.blueF()) * alpha, alpha));
    program()->setUniformValue("opacity", float(state.opacity()));
    program()->setUniformValue("atop", filtered->filter == PreviewSceneCommand::EglSrcAtop ? 1.0f : 0.0f);
    program()->setUniformValue("source", 0);
    QOpenGLContext::currentContext()->functions()->glActiveTexture(GL_TEXTURE0);
    filtered->texture->bind();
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
        m_filteredMaterial.texture = texture;
        setOpaqueMaterial(m_filteredMaterial.filter != PreviewSceneCommand::NoEglFilter ||
                          texture->hasAlphaChannel() ? nullptr : &m_opaqueMaterial);
        markDirty(DirtyMaterial);
    }

    void setFiltering(QSGTexture::Filtering filtering)
    {
        m_material.setFiltering(filtering);
        m_opaqueMaterial.setFiltering(filtering);
        if (m_filteredMaterial.texture)
            m_filteredMaterial.texture->setFiltering(filtering);
        markDirty(DirtyMaterial);
    }

    void setFilter(int filter, const QColor &color)
    {
        m_filteredMaterial.filter = filter;
        m_filteredMaterial.color = color;
        setMaterial(filter == PreviewSceneCommand::NoEglFilter
                        ? static_cast<QSGMaterial *>(&m_material) : &m_filteredMaterial);
        setOpaqueMaterial(filter == PreviewSceneCommand::NoEglFilter && texture() &&
                          !texture()->hasAlphaChannel() ? &m_opaqueMaterial : nullptr);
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
        if (m_flip) {
            // Source rectangles are top-down, but EGL textures are bottom-up.
            uv = QRectF(uv.x(), atlas.y() + atlas.height() - (uv.y() - atlas.y()),
                        uv.width(), -uv.height());
        }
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
    FilteredTextureMaterial m_filteredMaterial;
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
    if (data.filter < PreviewSceneCommand::NoEglFilter ||
        data.filter > PreviewSceneCommand::EglSrcAtop ||
        (data.filter != PreviewSceneCommand::NoEglFilter &&
         (!eglFrame || !data.filterColor.isValid()))) {
        qWarning("Native scene bitmap has an invalid GPU filter");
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
    node->setFilter(data.filter, data.filterColor);
    return node;
}

void previewSceneUpdateImageRect(QSGNode *node, const QRectF &rect)
{
    static_cast<SharedTextureNode *>(node)->setRect(rect);
}
