#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_SURFACES_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_SURFACES_H

#include "preview_gpu.h"
#include "preview_gpu_order.h"
#include "preview_scene_frame.h"

namespace PreviewSceneSurfaces {

inline bool orientationTracked(const QVector<PreviewGpuState::SceneLayer> &layers,
                               int width, int height)
{
    const QRect viewport(0, 0, width, height);
    for (const PreviewGpuState::SceneLayer &layer : layers) {
        if (layer.rect.intersects(viewport) && layer.frame && layer.opaqueFrame &&
            !layer.surfaceSequence) return false;
    }
    return true;
}

inline bool orientationReady(const QVector<PreviewGpuState::SceneLayer> &layers,
                             int width, int height, quint64 sequence)
{
    if (!sequence) return false;
    const QRect viewport(0, 0, width, height);
    for (const PreviewGpuState::SceneLayer &layer : layers) {
        if (!layer.rect.intersects(viewport)) continue;
        if (!layer.frame || !layer.opaqueFrame || layer.surfaceSequence != sequence) return false;
    }
    return true;
}

inline QPainterPath clipPath(const PreviewSceneCommand &command)
{
    QPainterPath bounds;
    bounds.addRect(command.clip);
    return command.clipPath.isEmpty() ? bounds : bounds.intersected(command.clipPath);
}

inline bool rectangular(const QPainterPath &path, QRectF *rect)
{
    if (path.isEmpty()) return false;
    const QPainterPath simplified = path.simplified();
    const QRectF bounds = simplified.boundingRect();
    if (bounds.isEmpty()) return false;
    QPainterPath rectangle;
    rectangle.addRect(bounds);
    if (!rectangle.subtracted(simplified).isEmpty() || !simplified.subtracted(rectangle).isEmpty()) return false;
    if (rect) *rect = bounds;
    return true;
}

// reveal, when given, is where a SurfaceView layer lies under the views: a clear opens the views only there.
// Elsewhere nothing is under the window, and a clear would only erase the app's own drawing to black.
inline PreviewSceneFrame applyClears(const PreviewSceneFrame &source, bool *unsupported,
                                     const QPainterPath *reveal = nullptr, int *ignored = nullptr)
{
    PreviewSceneFrame output;
    if (unsupported) *unsupported = false;
    if (ignored) *ignored = 0;
    for (const PreviewSceneCommand &command : source) {
        if (command.type != PreviewSceneCommand::Clear) {
            output.append(command);
            continue;
        }
        QPainterPath shape;
        shape.addRect(command.rect);
        QPainterPath sceneClear = command.matrix.map(shape.intersected(clipPath(command)));
        if (reveal) {
            sceneClear = sceneClear.intersected(*reveal).simplified();
            if (sceneClear.isEmpty()) {
                if (ignored) ++*ignored;
                continue;
            }
        }
        PreviewSceneFrame clipped;
        for (int i = 0; i < output.size(); ++i) {
            PreviewSceneCommand previous = output.at(i);
            if (previous.type == PreviewSceneCommand::FallbackEnd || previous.clip.isEmpty()) {
                clipped.append(previous);
                continue;
            }
            bool invertible = false;
            const QTransform inverse = previous.matrix.inverted(&invertible);
            if (!invertible) {
                clipped.append(previous);
                continue;
            }
            const QPainterPath hole = inverse.map(sceneClear);
            QPainterPath original = clipPath(previous);
            if (!original.intersects(hole)) {
                clipped.append(previous);
                continue;
            }
            if (previous.type == PreviewSceneCommand::Control) {
                if (previous.controlKind == MEGLER_GFX_CONTROL_REFRESH_TARGET ||
                    previous.controlKind == MEGLER_GFX_CONTROL_REFRESH_TARGET_END) {
                    clipped.append(previous);
                    continue;
                }
                QPainterPath visible;
                visible.addRect(previous.rect);
                visible = visible.intersected(original);
                if (!visible.intersects(hole)) {
                    clipped.append(previous);
                    continue;
                }
                const QPainterPath remainder = visible.subtracted(hole).simplified();
                if (remainder.isEmpty()) {
                    previous.clip = QRectF();
                    previous.clipPath = QPainterPath();
                    clipped.append(previous);
                    continue;
                }
                QRectF rect;
                if (!rectangular(remainder, &rect)) {
                    previous.clip = remainder.boundingRect();
                    previous.clipPath = remainder;
                } else {
                    previous.clip = rect;
                    previous.clipPath = QPainterPath();
                }
                clipped.append(previous);
                continue;
            }
            const QPainterPath remaining = original.subtracted(hole).simplified();
            if (remaining.isEmpty()) {
                previous.clip = QRectF();
                previous.clipPath = QPainterPath();
            } else {
                QRectF rect;
                const bool isRect = rectangular(remaining, &rect);
                previous.clip = isRect ? rect : remaining.boundingRect();
                previous.clipPath = isRect ? QPainterPath() : remaining;
            }
            clipped.append(previous);
        }
        output = clipped;
    }
    return output;
}

inline PreviewSceneFrame compose(const PreviewSceneFrame &source,
                                 const QVector<PreviewGpuState::SceneLayer> &layers,
                                 int width, int height, bool *unsupported, int *ignoredClears = nullptr)
{
    QVector<PreviewGpuOrderLayer> orderLayers(layers.size());
    QVector<int> order(layers.size() + 1);
    QPainterPath reveal;
    for (int i = 0; i < layers.size(); ++i) {
        orderLayers[i].shown = !layers[i].rect.isEmpty() && layers[i].frame && layers[i].opaqueFrame;
        orderLayers[i].flags = layers[i].flags;
        if (orderLayers[i].shown && !(layers[i].flags & MEGLER_GL_ABOVE)) {
            QPainterPath rect;
            rect.addRect(QRectF(layers[i].rect));
            reveal = reveal.united(rect);
        }
    }
    PreviewSceneFrame views = applyClears(source, unsupported, &reveal, ignoredClears);
    const int count = previewGpuOrder(orderLayers.constData(), orderLayers.size(), order.data());
    PreviewSceneFrame result;
    for (int n = 0; n < count; ++n) {
        const int index = order[n];
        if (index < 0) {
            result += views;
            continue;
        }
        const PreviewGpuState::SceneLayer &layer = layers[index];
        PreviewSceneCommand image;
        image.type = PreviewSceneCommand::EglTexture;
        image.identity << quint64(0xffffffffffffffffULL) << quint64(index);
        image.rect = layer.rect;
        image.clip = QRectF(0, 0, width, height);
        const bool translucent = (layer.flags & (MEGLER_GL_ABOVE | MEGLER_GL_TRANSLUCENT)) ==
                                 (MEGLER_GL_ABOVE | MEGLER_GL_TRANSLUCENT);
        image.eglFrame = translucent ? layer.frame : layer.opaqueFrame;
        image.sourceRect = QRectF(0, 0, image.eglFrame->frame.width, image.eglFrame->frame.height);
        result.append(image);
    }
    return result;
}

}
#endif
