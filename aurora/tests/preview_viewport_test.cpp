#include "../preview_viewport.h"
#include "../preview_wheel.h"

#include <cstdio>

int main()
{
    const PreviewViewport portrait = previewViewport(1080, 2340, 1);
    const PreviewViewport landscape = previewViewport(2340, 1080, 1);
    const PreviewViewport scaled = previewViewport(540, 1170, 2);
    const PreviewViewport capped = previewViewport(1080, 2340, 1, 960);
    const PreviewViewport cappedLandscape = previewViewport(2340, 1080, 1, 960);
    const PreviewViewport small = previewViewport(400, 800, 1, 960);
    if (portrait.pixels != QSize(1080, 2340) || portrait.density != 360 ||
        landscape.pixels != QSize(2340, 1080) || landscape.density != portrait.density ||
        scaled.pixels != portrait.pixels || scaled.density != portrait.density ||
        capped.pixels != QSize(443, 960) || capped.density != 148 ||
        cappedLandscape.pixels != QSize(960, 443) || cappedLandscape.density != capped.density ||
        small.pixels != QSize(400, 800) || small.density != previewViewport(400, 800, 1).density) {
        std::fprintf(stderr, "Incorrect preview viewport\n");
        return 1;
    }
    const PreviewViewport initial = previewViewport(2000, 1132, 1);
    for (const int height : {1125, 1103, 1129, 1132}) {
        const PreviewViewport resized = previewViewport(2000, height, 1, 0, initial.density);
        const PreviewViewport rotatedResize = previewViewport(height, 2000, 1, 0, initial.density);
        if (resized.pixels != QSize(2000, height) ||
            rotatedResize.pixels != QSize(height, 2000) ||
            resized.density != initial.density || rotatedResize.density != initial.density) {
            std::fprintf(stderr, "Window resizing changed the Android display density\n");
            return 1;
        }
    }
    const PreviewViewport resizedCapped = previewViewport(960, 440, 1, 960, capped.density);
    if (resizedCapped.pixels != QSize(960, 440) || resizedCapped.density != capped.density) {
        std::fprintf(stderr, "Capped viewport resizing changed the Android display density\n");
        return 1;
    }
    for (const QSize &size : {QSize(1024, 510), QSize(510, 1024)}) {
        const PreviewViewport closed = authenticationViewport(size.width(), size.height(), 0, 2);
        for (int inset : {60, 189, 0}) {
            const PreviewViewport changing =
                    authenticationViewport(size.width(), size.height() - inset, inset, 2);
            if (changing.pixels != closed.pixels || changing.density != closed.density) {
                std::fprintf(stderr, "Shared microG keyboard changed Android display configuration\n");
                return 1;
            }
        }
    }
    const PreviewViewport rotated = authenticationViewport(510, 1024 - 189, 189, 2);
    if (rotated.pixels != QSize(1020, 2048)) {
        std::fprintf(stderr, "Shared microG viewport did not rotate with the keyboard open\n");
        return 1;
    }
    QPointF end;
    const QRectF target(10, 20, 200, 300);
    if (!previewWheelGesture(target, QPointF(80, 100), false, 1, &end) || end != QPointF(80, 164) ||
        !previewWheelGesture(target, QPointF(80, 100), true, -1, &end) || end != QPointF(16, 100) ||
        previewWheelGesture(target, QPointF(80, 310), false, 1, &end) ||
        previewWheelGesture(target, QPointF(0, 100), false, 1, &end) ||
        previewWheelGesture(target, QPointF(80, 100), false, 0, &end)) {
        std::fprintf(stderr, "Incorrect wheel gesture mapping\n");
        return 1;
    }
    const QRectF scenePortrait = previewSceneTarget(540, 960, 480, 800);
    const QRectF sceneLandscape = previewSceneTarget(960, 540, 480, 800);
    QPointF scenePoint;
    if (scenePortrait != QRectF(0, 30, 540, 900) ||
        sceneLandscape != QRectF(318, 0, 324, 540) ||
        !previewScenePoint(scenePortrait, QPointF(270, 30), 480, 800, true, &scenePoint) ||
        qAbs(scenePoint.x() - 240) > 0.001 || qAbs(scenePoint.y()) > 0.001 ||
        previewScenePoint(scenePortrait, QPointF(270, 29), 480, 800, true, &scenePoint) ||
        !previewScenePoint(sceneLandscape, QPointF(480, 270), 480, 800, true, &scenePoint) ||
        qAbs(scenePoint.x() - 240) > 0.001 || qAbs(scenePoint.y() - 400) > 0.001 ||
        previewSceneTarget(0, 540, 480, 800) != QRectF()) {
        std::fprintf(stderr, "Incorrect native scene viewport or input mapping\n");
        return 1;
    }
    return 0;
}
