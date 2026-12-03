#ifndef ANDROID_COMPATIBILITY_LAYER_EMBEDDED_SCENE_RESOURCES_H
#define ANDROID_COMPATIBILITY_LAYER_EMBEDDED_SCENE_RESOURCES_H

#include "embedded_gpu_transport.h"
#include "preview_scene_frame.h"
#include "preview_scene_wire.h"

#include <QHash>

class EmbeddedSceneResources
{
public:
    bool add(AuroraDmaBufFrame &&frame, QString *error);
    bool takeScene(const QByteArray &data, PreviewSceneFrame *commands,
                   int *width, int *height, QString *error,
                   PreviewSceneWire::Stats *stats = nullptr);
    /* Drops everything, including bitmaps the sender expects to be cached;
     * only valid when the scene stream ends. */
    void clear();
    int cachedImages() const { return m_images.size(); }
    quint64 cachedImageBytes() const { return m_images.bytes(); }

private:
    void releaseFrameResources();
    QHash<quint64, PreviewSceneEglFramePtr> m_resources;
    quint64 m_pixels = 0;
    PreviewSceneWire::DecoderImages m_images;
};

#endif
