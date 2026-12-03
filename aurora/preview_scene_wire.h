#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_WIRE_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_WIRE_H

#include "preview_scene_frame.h"

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QString>
#include <functional>

namespace PreviewSceneWire {

using EglToken = std::function<quint64(const PreviewSceneEglFramePtr &)>;

struct Stats {
    quint32 inlineImages = 0;
    quint64 inlineBytes = 0;
    quint32 reusedImages = 0;
    quint64 reusedBytes = 0;
    quint32 evictedImages = 0;
};

class EncoderImages;
class DecoderImages;

/* With an image cache, bitmaps the receiver already holds travel as ids. The
 * encoder owns eviction and lists evicted ids in each frame, so both caches
 * stay identical while frames are decoded in order. Any failure resets both. */
bool encode(const PreviewSceneFrame &commands, int width, int height,
            const EglToken &eglToken, QByteArray *bytes, QString *error,
            EncoderImages *cache = nullptr, Stats *stats = nullptr);
bool decode(const QByteArray &bytes, PreviewSceneFrame *commands, int *width, int *height,
            QVector<quint64> *eglTokens, QString *error,
            DecoderImages *cache = nullptr, Stats *stats = nullptr);

class EncoderImages
{
public:
    void reset() { *this = EncoderImages(); }
    int size() const { return m_entries.size(); }
    quint64 bytes() const { return m_bytes; }

private:
    friend bool encode(const PreviewSceneFrame &, int, int, const EglToken &, QByteArray *,
                       QString *, EncoderImages *, Stats *);
    struct Entry {
        quint32 id = 0;
        quint64 bytes = 0;
        quint64 lastUse = 0;
    };
    QHash<qint64, Entry> m_entries;
    quint64 m_bytes = 0;
    quint64 m_serial = 0;
    quint32 m_nextId = 1;
};

class DecoderImages
{
public:
    void reset() { m_images.clear(); m_bytes = 0; }
    int size() const { return m_images.size(); }
    quint64 bytes() const { return m_bytes; }

private:
    friend bool decode(const QByteArray &, PreviewSceneFrame *, int *, int *, QVector<quint64> *,
                       QString *, DecoderImages *, Stats *);
    QHash<quint32, QImage> m_images;
    quint64 m_bytes = 0;
};

}

#endif
