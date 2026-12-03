#ifndef REFRESH_OFFSCREEN_SURFACE_H
#define REFRESH_OFFSCREEN_SURFACE_H

#include "preview_scene_egl_texture.h"

#include <QObject>
#include <QPointF>
#include <QSize>
#include <QTouchDevice>
#include <functional>
#include <memory>

class QQmlComponent;
class QQmlContext;
class QQuickWindow;

class RefreshOffscreenSurface : public QObject
{
public:
    explicit RefreshOffscreenSurface(QObject *parent = nullptr);
    ~RefreshOffscreenSurface() override;

    bool initialize(QQmlComponent *component, QQmlContext *context,
                    QQuickWindow *host, const QSize &size);
    bool resize(const QSize &size);
    bool touch(int phase, const QPointF &position);
    bool setBusy(bool busy);
    bool render();
    PreviewSceneEglFramePtr frame() const;

private:
    struct State;
    std::unique_ptr<State> m;
};

#endif
