#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_COMPOSITION_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_COMPOSITION_H

#include "preview_scene_frame.h"

#include <QHash>
#include <QCache>
#include <QPointer>
#include <QQmlComponent>
#include <QQuickItem>
#include <QSet>
#include <QVariantMap>
#include <memory>

Q_DECLARE_METATYPE(QPainterPath)

class RefreshOffscreenSurface;
class QTimer;

class PreviewSceneClipMask : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QVariant path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(bool drawMask READ drawMask WRITE setDrawMask NOTIFY drawMaskChanged)

public:
    explicit PreviewSceneClipMask(QQuickItem *parent = nullptr);
    QVariant path() const;
    void setPath(const QVariant &path);
    bool drawMask() const { return m_drawMask; }
    void setDrawMask(bool draw);
    bool contains(const QPointF &point) const override;

signals:
    void pathChanged();
    void drawMaskChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;

private:
    QPainterPath m_path;
    bool m_drawMask = false;
};

class PreviewSceneComposition : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QQmlComponent *controlComponent READ controlComponent WRITE setControlComponent NOTIFY controlComponentChanged)
    Q_PROPERTY(QQmlComponent *textComponent READ textComponent WRITE setTextComponent NOTIFY textComponentChanged)
    Q_PROPERTY(QQmlComponent *refreshComponent READ refreshComponent WRITE setRefreshComponent NOTIFY refreshComponentChanged)
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontFamilyChanged)
    Q_PROPERTY(QColor panelPrimaryColor READ panelPrimaryColor WRITE setPanelPrimaryColor NOTIFY panelPrimaryColorChanged)
    Q_PROPERTY(QColor panelHighlightColor READ panelHighlightColor WRITE setPanelHighlightColor NOTIFY panelHighlightColorChanged)

public:
    explicit PreviewSceneComposition(QQuickItem *parent = nullptr);
    QQmlComponent *controlComponent() const { return m_controlComponent.data(); }
    void setControlComponent(QQmlComponent *component);
    QQmlComponent *textComponent() const { return m_textComponent.data(); }
    void setTextComponent(QQmlComponent *component);
    QString fontFamily() const { return m_fontFamily; }
    void setFontFamily(const QString &fontFamily);
    QColor panelPrimaryColor() const { return m_panelPrimaryColor; }
    void setPanelPrimaryColor(const QColor &color);
    QColor panelHighlightColor() const { return m_panelHighlightColor; }
    void setPanelHighlightColor(const QColor &color);
    void setFrame(const PreviewSceneFrame &commands);
    void setWebViewItem(int id, QQuickItem *browser);
    QQmlComponent *refreshComponent() const { return m_refreshComponent.data(); }
    void setRefreshComponent(QQmlComponent *component);
    void mirrorTouch(int phase, const QPointF &scenePoint, int pointer);

signals:
    void controlComponentChanged();
    void textComponentChanged();
    void fontFamilyChanged();
    void panelPrimaryColorChanged();
    void panelHighlightColorChanged();
    void refreshComponentChanged();

protected:
    void geometryChanged(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;

private:
    struct Slot {
        QQuickItem *item = nullptr;
        QVariantMap controlData;
    };
private slots:
    void updateFrame();
    void renderRefresh();

private:
    QPointer<QQmlComponent> m_controlComponent;
    QPointer<QQmlComponent> m_textComponent;
    QPointer<QQmlComponent> m_refreshComponent;
    QString m_fontFamily;
    QColor m_panelPrimaryColor;
    QColor m_panelHighlightColor;
    QCache<QString, QImage> m_panelIconCache { 8192 };
    PreviewSceneFrame m_commands;
    QHash<QByteArray, Slot> m_slots;
    QHash<int, QPointer<QQuickItem>> m_webViewItems;
    int m_refreshDiagnostic = -1;
    std::shared_ptr<RefreshOffscreenSurface> m_refreshSurface;
    PreviewSceneCommand m_refreshTarget;
    bool m_refreshTargetValid = false;
    bool m_refreshPressed = false;
    bool m_refreshBusy = false;
    bool m_refreshMultitouch = false;
    int m_refreshPointer = -1;
    QSet<int> m_refreshPointers;
    QTimer *m_refreshTimer = nullptr;
    qint64 m_refreshUntil = 0;
};

#endif
