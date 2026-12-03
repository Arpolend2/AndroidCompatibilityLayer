#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_PATH_ITEM_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_PATH_ITEM_H

#include "../core/include/megler.h"
#include "preview_scene_frame.h"

#include <QColor>
#include <QQuickItem>
#include <QVariantList>
#include <QVector>

class QSGNode;
class QPainterPath;

struct PreviewScenePathData
{
    QVector<qreal> path;
    int fillRule = MEGLER_GFX_WINDING;
    QColor color = Qt::white;
    PreviewSceneLinearGradient linearGradient;
    int style = MEGLER_GFX_FILL;
    qreal strokeWidth = 0;
    int strokeCap = MEGLER_GFX_CAP_BUTT;
    int strokeJoin = MEGLER_GFX_JOIN_MITER;
    qreal miterLimit = 4;
};

QSGNode *previewSceneUpdatePathNode(QSGNode *oldNode, const PreviewScenePathData &data,
                                    bool geometryDirty, bool validSize);
QSGNode *previewSceneUpdatePainterPathNode(QSGNode *oldNode, const QPainterPath &path,
                                           const PreviewScenePathData &data, bool geometryDirty);

class PreviewScenePathItem : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QVariantList pathData READ pathData WRITE setPathData NOTIFY pathDataChanged)
    Q_PROPERTY(int fillRule READ fillRule WRITE setFillRule NOTIFY fillRuleChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(int style READ style WRITE setStyle NOTIFY styleChanged)
    Q_PROPERTY(qreal strokeWidth READ strokeWidth WRITE setStrokeWidth NOTIFY strokeWidthChanged)
    Q_PROPERTY(int strokeCap READ strokeCap WRITE setStrokeCap NOTIFY strokeCapChanged)
    Q_PROPERTY(int strokeJoin READ strokeJoin WRITE setStrokeJoin NOTIFY strokeJoinChanged)
    Q_PROPERTY(qreal miterLimit READ miterLimit WRITE setMiterLimit NOTIFY miterLimitChanged)

public:
    explicit PreviewScenePathItem(QQuickItem *parent = nullptr);

    QVariantList pathData() const { return m_pathData; }
    int fillRule() const { return m_fillRule; }
    QColor color() const { return m_color; }
    int style() const { return m_style; }
    qreal strokeWidth() const { return m_strokeWidth; }
    int strokeCap() const { return m_strokeCap; }
    int strokeJoin() const { return m_strokeJoin; }
    qreal miterLimit() const { return m_miterLimit; }

    void setPathData(const QVariantList &pathData);
    void setFillRule(int fillRule);
    void setColor(const QColor &color);
    void setStyle(int style);
    void setStrokeWidth(qreal strokeWidth);
    void setStrokeCap(int strokeCap);
    void setStrokeJoin(int strokeJoin);
    void setMiterLimit(qreal miterLimit);

signals:
    void pathDataChanged();
    void fillRuleChanged();
    void colorChanged();
    void styleChanged();
    void strokeWidthChanged();
    void strokeCapChanged();
    void strokeJoinChanged();
    void miterLimitChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;

private:
    QVariantList m_pathData;
    QVector<qreal> m_renderPathData;
    int m_fillRule = MEGLER_GFX_WINDING;
    QColor m_color = Qt::white;
    int m_style = MEGLER_GFX_FILL;
    qreal m_strokeWidth = 0;
    int m_strokeCap = MEGLER_GFX_CAP_BUTT;
    int m_strokeJoin = MEGLER_GFX_JOIN_MITER;
    qreal m_miterLimit = 4;
    bool m_geometryDirty = true;
};

#endif
