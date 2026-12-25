#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_FRAME_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_FRAME_H

#include "preview_scene_egl_texture.h"

#include <QColor>
#include <QImage>
#include <QPainterPath>
#include <QRectF>
#include <QString>
#include <QTransform>
#include <QVector>
#include <QVector3D>

struct PreviewSceneLinearGradient
{
    bool enabled = false;
    QVector3D equation;
    QColor first;
    QColor last;
    qreal paintAlpha = 1;
    int tile = 0;

    bool operator==(const PreviewSceneLinearGradient &other) const
    {
        return enabled == other.enabled && (!enabled ||
               (equation == other.equation && first == other.first &&
                last == other.last && paintAlpha == other.paintAlpha && tile == other.tile));
    }
    bool operator!=(const PreviewSceneLinearGradient &other) const { return !(*this == other); }
};

struct PreviewSceneCommand
{
    enum Type { Rectangle, RoundRectangle, Ellipse, Path, Bitmap, EglTexture, Text, Control, FallbackEnd, Clear };
    enum EglFilter { NoEglFilter = 0, EglSrcIn = 1, EglSrcAtop = 2 };

    Type type = Rectangle;
    QVector<quint64> identity;
    unsigned subIndex = 0;
    QRectF rect;
    QRectF clip;
    QPainterPath clipPath;
    QTransform matrix;
    qreal opacity = 1;
    QColor color;
    PreviewSceneLinearGradient linearGradient;
    int style = 0; // For EglTexture, an EglFilter; color holds its filter color.
    qreal strokeWidth = 0;
    qreal radiusX = 0;
    qreal radiusY = 0;
    QVector<qreal> pathData;
    int fillRule = 0;
    int strokeCap = 0;
    int strokeJoin = 0;
    qreal miterLimit = 4;
    QImage image;
    PreviewSceneEglFramePtr eglFrame;
    QRectF sourceRect;
    quint32 bitmapId = 0;
    quint32 bitmapVersion = 0;
    bool smooth = false;
    QString text;
    qreal textX = 0;
    qreal baseline = 0;
    qreal fontSize = 1;
    qreal textScaleX = 1;
    qreal letterSpacing = 0;
    int alignment = 0;
    bool fakeBold = false;
    int semanticRole = 0;
    quint32 semanticViewId = 0;
    quint32 semanticOccurrence = 0;
    QRectF semanticBounds;
    int panelRole = 0;
    quint32 panelViewId = 0;
    quint32 panelOccurrence = 0;
    int controlKind = 0;
    bool hasRecordedFallback = false;
    int controlFlags = 0;
    qreal controlValue = 0;
    qreal controlSecondary = 0;
};

typedef QVector<PreviewSceneCommand> PreviewSceneFrame;

inline bool previewSceneSameClipPath(const QPainterPath &a, const QPainterPath &b)
{
    if (a.fillRule() != b.fillRule() || a.elementCount() != b.elementCount())
        return false;
    for (int i = 0; i < a.elementCount(); ++i) {
        const QPainterPath::Element x = a.elementAt(i);
        const QPainterPath::Element y = b.elementAt(i);
        if (x.type != y.type || x.x != y.x || x.y != y.y)
            return false;
    }
    return true;
}

inline QRectF previewSceneDefaultClip(const QTransform &matrix, int width, int height)
{
    bool invertible = false;
    const QTransform inverse = matrix.inverted(&invertible);
    return invertible ? inverse.mapRect(QRectF(0, 0, width, height)) : QRectF();
}

#endif
