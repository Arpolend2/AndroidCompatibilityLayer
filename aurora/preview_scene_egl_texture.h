#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_EGL_TEXTURE_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_EGL_TEXTURE_H

#include "egl_frame_transport.h"

#include <QMetaType>
#include <QString>
#include <functional>
#include <memory>

struct PreviewSceneEglFrame {
    AuroraEglFrame frame = {};
    bool video = false;
    std::function<GLuint(QString *)> importTexture;

    ~PreviewSceneEglFrame()
    {
        aurora_egl_frame_release(&frame);
    }
};

using PreviewSceneEglFramePtr = std::shared_ptr<PreviewSceneEglFrame>;
Q_DECLARE_METATYPE(PreviewSceneEglFramePtr)

#endif
