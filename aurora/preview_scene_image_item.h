#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_IMAGE_ITEM_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_IMAGE_ITEM_H

#include "preview_scene_egl_texture.h"

#include <QImage>
#include <QQuickItem>
#include <QRectF>
#include <QVariant>

class QQuickWindow;
class QSGNode;

struct PreviewSceneImageData
{
    QImage image;
    PreviewSceneEglFramePtr nativeFrame;
    QRectF targetRect;
    QRectF sourceRect;
    quint32 bitmapId = 0;
    quint32 bitmapVersion = 0;
    bool smooth = false;
    bool retainTextTexture = false;
    int filter = 0;
    QColor filterColor;
};

QSGNode *previewSceneUpdateImageNode(QQuickWindow *window, QSGNode *oldNode,
                                     const PreviewSceneImageData &data);
void previewSceneUpdateImageRect(QSGNode *node, const QRectF &rect);

class PreviewSceneImageItem : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QImage image READ image WRITE setImage NOTIFY imageChanged)
    Q_PROPERTY(QVariant nativeFrame READ nativeFrame WRITE setNativeFrame NOTIFY nativeFrameChanged)
    Q_PROPERTY(QRectF sourceRect READ sourceRect WRITE setSourceRect NOTIFY sourceRectChanged)
    Q_PROPERTY(bool smooth READ smooth WRITE setSmooth NOTIFY smoothChanged)
    Q_PROPERTY(quint32 bitmapId READ bitmapId WRITE setBitmapId NOTIFY bitmapIdChanged)
    Q_PROPERTY(quint32 bitmapVersion READ bitmapVersion WRITE setBitmapVersion NOTIFY bitmapVersionChanged)

public:
    explicit PreviewSceneImageItem(QQuickItem *parent = nullptr);

    QImage image() const { return m_image; }
    QVariant nativeFrame() const { return m_nativeFrame; }
    QRectF sourceRect() const { return m_sourceRect; }
    bool smooth() const { return m_smooth; }
    quint32 bitmapId() const { return m_bitmapId; }
    quint32 bitmapVersion() const { return m_bitmapVersion; }

    void setImage(const QImage &image);
    void setNativeFrame(const QVariant &frame);
    void setSourceRect(const QRectF &rect);
    void setSmooth(bool smooth);
    void setBitmapId(quint32 id);
    void setBitmapVersion(quint32 version);

signals:
    void imageChanged();
    void nativeFrameChanged();
    void sourceRectChanged();
    void smoothChanged();
    void bitmapIdChanged();
    void bitmapVersionChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;

private:
    QImage m_image;
    QVariant m_nativeFrame;
    QRectF m_sourceRect;
    bool m_smooth = false;
    quint32 m_bitmapId = 0;
    quint32 m_bitmapVersion = 0;
};

#endif
