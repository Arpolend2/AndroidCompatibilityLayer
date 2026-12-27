#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_VIEWPORT_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_VIEWPORT_H

#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QtGlobal>

struct PreviewViewport
{
    QSize pixels;
    int density;
};

inline PreviewViewport previewViewport(qreal width, qreal height, qreal pixelRatio, int cap = 0,
                                       int displayDensity = 0)
{
    int w = qMax(1, qRound(width * pixelRatio));
    int h = qMax(1, qRound(height * pixelRatio));
    const int longer = qMax(w, h);
    if (cap > 0 && longer > cap) {
        const qreal factor = qreal(cap) / longer;
        w = qMax(1, qRound(w * factor));
        h = qMax(1, qRound(h * factor));
    }
    const qreal scale = qMin(qreal(qMin(w, h)) / 480, qreal(qMax(w, h)) / 800);
    return {QSize(w, h), displayDensity > 0 ? displayDensity : qMax(1, qRound(160 * scale))};
}

inline PreviewViewport authenticationViewport(qreal width, qreal visibleHeight, qreal keyboardInset,
                                               qreal pixelRatio)
{
    // Keep Android's display configuration independent of the IME's visible area.
    return previewViewport(width, visibleHeight + keyboardInset, pixelRatio, 2048);
}

inline QRectF previewSceneTarget(qreal surfaceWidth, qreal surfaceHeight, int sceneWidth, int sceneHeight)
{
    if (surfaceWidth <= 0 || surfaceHeight <= 0 || sceneWidth <= 0 || sceneHeight <= 0)
        return QRectF();
    const qreal scale = qMin(surfaceWidth / sceneWidth, surfaceHeight / sceneHeight);
    const qreal width = sceneWidth * scale;
    const qreal height = sceneHeight * scale;
    return QRectF((surfaceWidth - width) / 2, (surfaceHeight - height) / 2, width, height);
}

inline bool previewScenePoint(const QRectF &target, const QPointF &point, int sceneWidth, int sceneHeight,
                              bool requireInside, QPointF *scenePoint)
{
    if (!scenePoint || target.isEmpty() || sceneWidth <= 0 || sceneHeight <= 0)
        return false;
    if (requireInside && !target.contains(point))
        return false;
    const qreal scale = target.width() / sceneWidth;
    if (scale <= 0)
        return false;
    scenePoint->setX(qBound(qreal(0), (point.x() - target.left()) / scale, qreal(sceneWidth - 1)));
    scenePoint->setY(qBound(qreal(0), (point.y() - target.top()) / scale, qreal(sceneHeight - 1)));
    return true;
}

#endif
