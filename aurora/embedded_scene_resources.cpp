#include "embedded_scene_resources.h"
#include "preview_scene_wire.h"

#include <QSet>

namespace {
const int maxResources = 64;
const quint64 maxPixels = 32 * 1024 * 1024;

bool fail(QString *error, const char *reason)
{
    if (error) *error = QString::fromLatin1(reason);
    return false;
}
}

bool EmbeddedSceneResources::setOwner(quint64 channel, quint64 generation)
{
    if (bool(channel) != bool(generation)) return false;
    if (m_channel != channel || m_generation != generation) {
        clear();
        m_channel = channel;
        m_generation = generation;
    }
    return true;
}

bool EmbeddedSceneResources::add(AuroraDmaBufFrame &&frame, QString *error)
{
    if (!frame.sceneResource || frame.probeOnly || !frame.id ||
        frame.channel != m_channel || frame.generation != m_generation ||
        frame.width <= 0 || frame.height <= 0 || frame.width > 4096 || frame.height > 4096 ||
        frame.fourcc <= 0 || frame.planeCount <= 0 || frame.planeCount > 4)
        return fail(error, "Invalid native scene resource.");
    for (int i = 0; i < frame.planeCount; ++i)
        if (frame.fds[i] < 0 || frame.strides[i] <= 0 || frame.offsets[i] < 0)
            return fail(error, "Invalid native scene resource plane.");
    const quint64 pixels = quint64(frame.width) * quint64(frame.height);
    if (m_resources.contains(frame.id) || m_resources.size() >= maxResources ||
        pixels > maxPixels - m_pixels)
        return fail(error, "Duplicate or excessive native scene resources.");

    const quint64 token = frame.id;
    const auto dma = std::make_shared<AuroraDmaBufFrame>(std::move(frame));
    const auto resource = std::make_shared<PreviewSceneEglFrame>();
    resource->frame.width = dma->width;
    resource->frame.height = dma->height;
    resource->importTexture = [dma](QString *reason) {
        return aurora_import_dma_buf_texture(*dma, eglGetCurrentDisplay(), reason);
    };
    m_resources.insert(token, resource);
    m_pixels += pixels;
    return true;
}

bool EmbeddedSceneResources::takeScene(const QByteArray &data, PreviewSceneFrame *commands,
                                       int *width, int *height, QString *error,
                                       PreviewSceneWire::Stats *stats)
{
    if (!commands || !width || !height) {
        clear();
        return fail(error, "Invalid native scene output.");
    }
    PreviewSceneFrame result;
    QVector<quint64> tokens;
    int w = 0, h = 0;
    if (!PreviewSceneWire::decode(data, &result, &w, &h, &tokens, error, &m_images, stats)) {
        clear();
        return false;
    }
    QSet<quint64> used;
    for (int i = 0; i < result.size(); ++i) {
        const quint64 token = tokens.at(i);
        if (!token) continue;
        const auto resource = m_resources.constFind(token);
        if (resource == m_resources.constEnd()) {
            clear();
            return fail(error, "Native scene resource is missing.");
        }
        result[i].eglFrame = resource.value();
        used.insert(token);
    }
    if (used.size() != m_resources.size()) {
        clear();
        return fail(error, "Native scene contains unreferenced resources.");
    }
    releaseFrameResources();
    *commands = result;
    *width = w;
    *height = h;
    return true;
}

void EmbeddedSceneResources::releaseFrameResources()
{
    m_resources.clear();
    m_pixels = 0;
}

void EmbeddedSceneResources::clear()
{
    releaseFrameResources();
    m_images.reset();
}
