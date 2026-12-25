#include "standalone_splash_gate.h"
#include "scene_frame_probe.h"

#include <QMetaObject>
#include <QQuickWindow>
#include <atomic>
#include <memory>

StandaloneSplashGate::StandaloneSplashGate(QQuickWindow *window, const std::function<bool()> &sceneReady)
    : QObject(window)
{
    const auto synchronized = std::make_shared<std::atomic_bool>(false);
    // Qt blocks the GUI thread during synchronization, so sceneReady can inspect QQuickItems.
    connect(window, &QQuickWindow::beforeSynchronizing, this, [sceneReady, synchronized]() {
        synchronized->store(sceneReady(), std::memory_order_release);
    }, Qt::DirectConnection);
    connect(window, &QQuickWindow::frameSwapped, this, [this, synchronized]() {
        if (synchronized->exchange(false, std::memory_order_acq_rel) &&
            !QMetaObject::invokeMethod(this, "sceneSwapped", Qt::QueuedConnection))
            qWarning("Standalone splash: could not report the first scene frame");
    }, Qt::DirectConnection);
}

void StandaloneSplashGate::sceneSwapped()
{
    if (m_presented) return;
    m_presented = true;
    qInfo("Standalone splash: first scene frame presented");
    SceneFrameProbe::schedule(qobject_cast<QQuickWindow *>(parent()), QStringLiteral("standalone-scene"));
    emit presentedChanged();
}
