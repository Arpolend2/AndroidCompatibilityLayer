#ifndef ACL_SCENE_FRAME_PROBE_H
#define ACL_SCENE_FRAME_PROBE_H

#include <QImage>
#include <QString>

class QQuickWindow;

// Diagnostic only: reads one composed window frame after the native scene is shown and saves
// it with its non-black share, so a black screen can be inspected from the device logs.
namespace SceneFrameProbe {
double nonBlackShare(const QImage &image);
void schedule(QQuickWindow *window, const QString &tag, int delayMs = 3000);
}

#endif
