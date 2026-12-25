#include "preview_scene_wire.h"

#include "../core/include/megler.h"

#include <QBuffer>
#include <QDataStream>
#include <QHash>
#include <QSet>
#include <QtMath>
#include <algorithm>

namespace {

const quint32 magic = 0x53434e45;
const quint16 version = 5;
const int maxBytes = 32 * 1024 * 1024 - 1;
const quint32 maxCommands = 65536;
const quint32 maxElements = 65536;
const quint32 maxIdentity = 256;
const int maxDimension = 4096;
/* The encoder caches at most this many bitmaps and keeps unreferenced ones
 * only while the total stays under the retention budget. The decoder limits
 * are stricter guards against a misbehaving sender. */
const int maxEncoderImages = 1024;
const quint64 maxFrameCachedBytes = quint64(48) * 1024 * 1024;
const quint64 retainedBytes = quint64(16) * 1024 * 1024;
const int maxDecoderImages = 4096;
const quint64 maxDecoderBytes = quint64(64) * 1024 * 1024;

bool fail(QString *error, const char *reason)
{
    if (error) *error = QString::fromLatin1(reason);
    return false;
}

bool finiteReal(qreal value) { return qIsFinite(double(value)); }

bool validEglFilter(const PreviewSceneCommand &command)
{
    return command.type != PreviewSceneCommand::EglTexture ||
           (command.style >= PreviewSceneCommand::NoEglFilter &&
            command.style <= PreviewSceneCommand::EglSrcAtop &&
            (command.style == PreviewSceneCommand::NoEglFilter || command.color.isValid()));
}

bool validPathData(const QVector<qreal> &data)
{
    int i = 0;
    while (i < data.size()) {
        const qreal verb = data.at(i++);
        if (!finiteReal(verb) || verb < MEGLER_GFX_PATH_MOVE || verb > MEGLER_GFX_PATH_CLOSE ||
            verb != qFloor(verb)) return false;
        const int needed = verb == MEGLER_GFX_PATH_MOVE || verb == MEGLER_GFX_PATH_LINE ? 2
                         : verb == MEGLER_GFX_PATH_QUAD ? 4
                         : verb == MEGLER_GFX_PATH_CUBIC ? 6 : 0;
        if (data.size() - i < needed) return false;
        i += needed;
    }
    return true;
}

bool putRect(QDataStream &stream, const QRectF &rect)
{
    if (!finiteReal(rect.x()) || !finiteReal(rect.y()) || !finiteReal(rect.width()) || !finiteReal(rect.height()))
        return false;
    stream << double(rect.x()) << double(rect.y()) << double(rect.width()) << double(rect.height());
    return true;
}

bool getRect(QDataStream &stream, QRectF *rect)
{
    double x = 0, y = 0, w = 0, h = 0;
    stream >> x >> y >> w >> h;
    if (stream.status() != QDataStream::Ok || !finiteReal(x) || !finiteReal(y) || !finiteReal(w) || !finiteReal(h))
        return false;
    *rect = QRectF(x, y, w, h);
    return true;
}

bool putPath(QDataStream &stream, const QPainterPath &path)
{
    if (path.elementCount() > int(maxElements)) return false;
    stream << quint8(path.fillRule()) << quint32(path.elementCount());
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        if (!finiteReal(e.x) || !finiteReal(e.y)) return false;
        stream << quint8(e.type) << double(e.x) << double(e.y);
    }
    return true;
}

bool getPath(QDataStream &stream, QPainterPath *path)
{
    quint8 fill;
    quint32 count;
    stream >> fill >> count;
    if (stream.status() != QDataStream::Ok || fill > 1 || count > maxElements ||
        quint64(count) * 17 > quint64(stream.device()->bytesAvailable())) return false;
    QPainterPath result;
    result.setFillRule(Qt::FillRule(fill));
    for (quint32 i = 0; i < count; ++i) {
        quint8 type;
        double x = 0, y = 0;
        stream >> type >> x >> y;
        if (stream.status() != QDataStream::Ok || !finiteReal(x) || !finiteReal(y)) return false;
        if (type == QPainterPath::MoveToElement) {
            result.moveTo(x, y);
        } else if (type == QPainterPath::LineToElement) {
            if (!i) return false;
            result.lineTo(x, y);
        } else if (type == QPainterPath::CurveToElement) {
            if (!i || i + 2 >= count) return false;
            quint8 t1, t2;
            double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            stream >> t1 >> x1 >> y1 >> t2 >> x2 >> y2;
            if (stream.status() != QDataStream::Ok || t1 != QPainterPath::CurveToDataElement ||
                t2 != QPainterPath::CurveToDataElement || !finiteReal(x1) || !finiteReal(y1) ||
                !finiteReal(x2) || !finiteReal(y2)) return false;
            result.cubicTo(x, y, x1, y1, x2, y2);
            i += 2;
        } else {
            return false;
        }
    }
    *path = result;
    return true;
}

bool putColor(QDataStream &stream, const QColor &color)
{
    stream << quint8(color.isValid()) << quint32(color.rgba());
    return true;
}

bool getColor(QDataStream &stream, QColor *color)
{
    quint8 valid;
    quint32 rgba;
    stream >> valid >> rgba;
    if (stream.status() != QDataStream::Ok || valid > 1) return false;
    *color = valid ? QColor::fromRgba(rgba) : QColor();
    return true;
}

bool putText(QDataStream &stream, const QString &text)
{
    if (text.size() > int(maxElements)) return false;
    stream << quint32(text.size());
    for (QChar ch : text) stream << quint16(ch.unicode());
    return true;
}

bool getText(QDataStream &stream, QString *text)
{
    quint32 size;
    stream >> size;
    if (stream.status() != QDataStream::Ok || size > maxElements ||
        quint64(size) * 2 > quint64(stream.device()->bytesAvailable())) return false;
    QString result;
    result.reserve(int(size));
    for (quint32 i = 0; i < size; ++i) {
        quint16 unit;
        stream >> unit;
        result.append(QChar(unit));
    }
    *text = result;
    return stream.status() == QDataStream::Ok;
}

bool putImage(QDataStream &stream, const QImage &image)
{
    if (image.isNull()) {
        stream << quint32(0) << quint32(0);
        return true;
    }
    if (image.width() > maxDimension || image.height() > maxDimension ||
        qint64(image.width()) * image.height() * 4 > maxBytes) return false;
    const QImage pixels = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (pixels.isNull()) return false;
    stream << quint32(pixels.width()) << quint32(pixels.height());
    for (int y = 0; y < pixels.height(); ++y)
        if (stream.writeRawData(reinterpret_cast<const char *>(pixels.constScanLine(y)),
                                pixels.width() * 4) != pixels.width() * 4) return false;
    return true;
}

bool getImage(QDataStream &stream, QImage *image)
{
    quint32 w, h;
    stream >> w >> h;
    if (stream.status() != QDataStream::Ok || w > maxDimension || h > maxDimension ||
        ((w == 0) != (h == 0))) return false;
    if (!w) { *image = QImage(); return true; }
    const quint64 size = quint64(w) * h * 4;
    if (size > maxBytes || size > quint64(stream.device()->bytesAvailable())) return false;
    QImage result(int(w), int(h), QImage::Format_ARGB32_Premultiplied);
    if (result.isNull()) return false;
    for (quint32 y = 0; y < h; ++y)
        if (stream.readRawData(reinterpret_cast<char *>(result.scanLine(int(y))), int(w * 4)) != int(w * 4))
            return false;
    *image = result;
    return true;
}

bool putCommand(QDataStream &stream, const PreviewSceneCommand &c, quint64 token, quint32 imageIndex)
{
    if (c.type < PreviewSceneCommand::Rectangle || c.type > PreviewSceneCommand::Clear ||
        c.identity.size() > int(maxIdentity) || c.pathData.size() > int(maxElements) ||
        !validPathData(c.pathData) || !validEglFilter(c) ||
        c.linearGradient.tile < MEGLER_GFX_TILE_CLAMP ||
        c.linearGradient.tile > MEGLER_GFX_TILE_MIRROR) return false;
    stream << quint8(c.type) << quint32(c.identity.size());
    for (quint64 id : c.identity) stream << id;
    stream << quint32(c.subIndex);
    if (!putRect(stream, c.rect) || !putRect(stream, c.clip) || !putPath(stream, c.clipPath)) return false;
    const qreal matrix[] = {c.matrix.m11(), c.matrix.m12(), c.matrix.m13(),
                            c.matrix.m21(), c.matrix.m22(), c.matrix.m23(),
                            c.matrix.m31(), c.matrix.m32(), c.matrix.m33()};
    for (qreal value : matrix) {
        if (!finiteReal(value)) return false;
        stream << double(value);
    }
    const qreal values[] = {c.opacity, c.linearGradient.equation.x(), c.linearGradient.equation.y(),
                            c.linearGradient.equation.z(), c.linearGradient.paintAlpha, c.strokeWidth,
                            c.radiusX, c.radiusY, c.miterLimit, c.textX, c.baseline, c.fontSize,
                            c.textScaleX, c.letterSpacing, c.controlValue, c.controlSecondary};
    for (qreal value : values) {
        if (!finiteReal(value)) return false;
        stream << double(value);
    }
    stream << quint8(c.linearGradient.enabled ? c.linearGradient.tile + 1 : 0);
    putColor(stream, c.color); putColor(stream, c.linearGradient.first); putColor(stream, c.linearGradient.last);
    stream << qint32(c.style) << qint32(c.fillRule) << qint32(c.strokeCap) << qint32(c.strokeJoin);
    stream << quint32(c.pathData.size());
    for (qreal value : c.pathData) {
        if (!finiteReal(value)) return false;
        stream << double(value);
    }
    stream << imageIndex;
    if (!putRect(stream, c.sourceRect) || !putText(stream, c.text))
        return false;
    stream << token << c.bitmapId << c.bitmapVersion << quint8(c.smooth) << qint32(c.alignment)
           << quint8(c.fakeBold) << qint32(c.controlKind) << quint8(c.hasRecordedFallback)
           << qint32(c.controlFlags) << qint32(c.semanticRole) << c.semanticViewId
           << c.semanticOccurrence << qint32(c.panelRole) << c.panelViewId << c.panelOccurrence;
    if (!putRect(stream, c.semanticBounds)) return false;
    return stream.status() == QDataStream::Ok;
}

bool getCommand(QDataStream &stream, const QVector<QImage> &images, PreviewSceneCommand *c, quint64 *token)
{
    quint8 type = 0, enabled = 0, smooth = 0, bold = 0, fallback = 0;
    quint32 count = 0, index = 0;
    stream >> type >> count;
    if (stream.status() != QDataStream::Ok || type > PreviewSceneCommand::Clear ||
        count > maxIdentity || quint64(count) * 8 > quint64(stream.device()->bytesAvailable())) return false;
    c->type = PreviewSceneCommand::Type(type);
    c->identity.reserve(int(count));
    for (quint32 i = 0; i < count; ++i) { quint64 id; stream >> id; c->identity.append(id); }
    stream >> index;
    c->subIndex = index;
    if (!getRect(stream, &c->rect) || !getRect(stream, &c->clip) || !getPath(stream, &c->clipPath)) return false;
    double matrix[9] = {}, values[16] = {};
    for (double &value : matrix) { stream >> value; if (!finiteReal(value)) return false; }
    c->matrix = QTransform(matrix[0], matrix[1], matrix[2], matrix[3], matrix[4],
                           matrix[5], matrix[6], matrix[7], matrix[8]);
    for (double &value : values) { stream >> value; if (!finiteReal(value)) return false; }
    c->opacity = values[0];
    c->linearGradient.equation = QVector3D(float(values[1]), float(values[2]), float(values[3]));
    if (!finiteReal(c->linearGradient.equation.x()) || !finiteReal(c->linearGradient.equation.y()) ||
        !finiteReal(c->linearGradient.equation.z())) return false;
    c->linearGradient.paintAlpha = values[4];
    c->strokeWidth = values[5]; c->radiusX = values[6]; c->radiusY = values[7]; c->miterLimit = values[8];
    c->textX = values[9]; c->baseline = values[10]; c->fontSize = values[11]; c->textScaleX = values[12];
    c->letterSpacing = values[13]; c->controlValue = values[14]; c->controlSecondary = values[15];
    stream >> enabled;
    if (enabled > 3 || !getColor(stream, &c->color) || !getColor(stream, &c->linearGradient.first) ||
        !getColor(stream, &c->linearGradient.last)) return false;
    c->linearGradient.enabled = enabled != 0;
    c->linearGradient.tile = enabled ? enabled - 1 : MEGLER_GFX_TILE_CLAMP;
    qint32 style, fill, cap, join;
    stream >> style >> fill >> cap >> join >> count;
    if (stream.status() != QDataStream::Ok || count > maxElements ||
        quint64(count) * 8 > quint64(stream.device()->bytesAvailable())) return false;
    c->style = style; c->fillRule = fill; c->strokeCap = cap; c->strokeJoin = join;
    c->pathData.reserve(int(count));
    for (quint32 i = 0; i < count; ++i) {
        double value = 0;
        stream >> value;
        if (!finiteReal(value)) return false;
        c->pathData.append(value);
    }
    if (!validPathData(c->pathData)) return false;
    quint32 imageIndex = 0;
    stream >> imageIndex;
    if (stream.status() != QDataStream::Ok || imageIndex > quint32(images.size())) return false;
    if (imageIndex) c->image = images.at(int(imageIndex - 1));
    if (!getRect(stream, &c->sourceRect) || !getText(stream, &c->text))
        return false;
    qint32 alignment, kind, flags, semanticRole, panelRole;
    stream >> *token >> c->bitmapId >> c->bitmapVersion >> smooth >> alignment >> bold >> kind >> fallback >> flags;
    stream >> semanticRole >> c->semanticViewId >> c->semanticOccurrence
           >> panelRole >> c->panelViewId >> c->panelOccurrence;
    if (!getRect(stream, &c->semanticBounds)) return false;
    if (stream.status() != QDataStream::Ok || smooth > 1 || bold > 1 || fallback > 1 ||
        ((c->type == PreviewSceneCommand::EglTexture) != (*token != 0)) ||
        !validEglFilter(*c)) return false;
    c->smooth = smooth; c->alignment = alignment; c->fakeBold = bold;
    c->controlKind = kind; c->hasRecordedFallback = fallback; c->controlFlags = flags;
    c->semanticRole = semanticRole; c->panelRole = panelRole;
    return true;
}

}

namespace PreviewSceneWire {

bool encode(const PreviewSceneFrame &commands, int width, int height,
            const EglToken &eglToken, QByteArray *bytes, QString *error,
            EncoderImages *cache, Stats *stats)
{
    if (!bytes || width <= 0 || height <= 0 || width > maxDimension || height > maxDimension ||
        commands.size() > int(maxCommands)) return fail(error, "Invalid native scene frame.");
    struct Planned {
        QImage image;
        qint64 key = 0;
        quint64 bytes = 0;
        quint32 id = 0;
        bool inlined = true;
    };
    QHash<qint64, quint32> imageIndices;
    QVector<Planned> images;
    for (const PreviewSceneCommand &command : commands) {
        if (command.image.isNull() || imageIndices.contains(command.image.cacheKey())) continue;
        Planned planned;
        planned.image = command.image;
        planned.key = command.image.cacheKey();
        planned.bytes = quint64(command.image.width()) * quint64(command.image.height()) * 4;
        images.append(planned);
        imageIndices.insert(planned.key, quint32(images.size()));
    }

    QHash<qint64, EncoderImages::Entry> entries;
    quint64 cachedBytes = 0, serial = 0;
    quint32 nextId = 1;
    QVector<quint32> evicted;
    Stats frameStats;
    if (cache) {
        entries = cache->m_entries;
        cachedBytes = cache->m_bytes;
        serial = cache->m_serial + 1;
        nextId = cache->m_nextId;
        quint64 frameBytes = 0;
        int frameImages = 0;
        for (Planned &planned : images) {
            const auto found = entries.find(planned.key);
            if (found == entries.end()) continue;
            found->lastUse = serial;
            planned.id = found->id;
            planned.inlined = false;
            frameBytes += found->bytes;
            ++frameImages;
        }
        for (Planned &planned : images) {
            if (!planned.inlined || frameImages >= maxEncoderImages || nextId == 0xffffffffu ||
                frameBytes + planned.bytes > maxFrameCachedBytes) continue;
            EncoderImages::Entry entry;
            entry.id = nextId++;
            entry.bytes = planned.bytes;
            entry.lastUse = serial;
            entries.insert(planned.key, entry);
            cachedBytes += planned.bytes;
            frameBytes += planned.bytes;
            ++frameImages;
            planned.id = entry.id;
        }
        if (cachedBytes > retainedBytes || entries.size() > maxEncoderImages) {
            QVector<QPair<QPair<quint64, quint32>, qint64>> stale;
            for (auto it = entries.constBegin(); it != entries.constEnd(); ++it)
                if (it->lastUse != serial)
                    stale.append(qMakePair(qMakePair(it->lastUse, it->id), it.key()));
            std::sort(stale.begin(), stale.end());
            for (const auto &candidate : stale) {
                if (cachedBytes <= retainedBytes && entries.size() <= maxEncoderImages) break;
                const EncoderImages::Entry entry = entries.take(candidate.second);
                cachedBytes -= entry.bytes;
                evicted.append(entry.id);
            }
        }
    }

    QByteArray result;
    QDataStream stream(&result, QIODevice::WriteOnly);
    stream.setVersion(QDataStream::Qt_5_6);
    stream.setFloatingPointPrecision(QDataStream::DoublePrecision);
    stream << magic << version << quint32(width) << quint32(height) << quint32(commands.size())
           << quint32(images.size()) << quint32(evicted.size());
    for (quint32 id : evicted) stream << id;
    for (const Planned &planned : images) {
        stream << planned.id << quint8(planned.inlined);
        if (!planned.inlined) {
            ++frameStats.reusedImages;
            frameStats.reusedBytes += planned.bytes;
            continue;
        }
        if (!putImage(stream, planned.image) || result.size() > maxBytes)
            return fail(error, "Native scene bitmap is invalid or too large.");
        ++frameStats.inlineImages;
        frameStats.inlineBytes += planned.bytes;
    }
    for (const PreviewSceneCommand &command : commands) {
        quint64 token = 0;
        if (command.type == PreviewSceneCommand::EglTexture) {
            if (!command.eglFrame || !eglToken || !(token = eglToken(command.eglFrame)))
                return fail(error, "Native scene EGL resource could not be exported.");
        } else if (command.eglFrame) {
            return fail(error, "Unexpected native scene EGL resource.");
        }
        const quint32 imageIndex = command.image.isNull() ? 0 : imageIndices.value(command.image.cacheKey());
        if (!putCommand(stream, command, token, imageIndex) || result.size() > maxBytes)
            return fail(error, "Native scene command is invalid or too large.");
    }
    if (stream.status() != QDataStream::Ok) return fail(error, "Cannot encode native scene.");
    if (cache) {
        cache->m_entries = entries;
        cache->m_bytes = cachedBytes;
        cache->m_serial = serial;
        cache->m_nextId = nextId;
    }
    frameStats.evictedImages = quint32(evicted.size());
    if (stats) *stats = frameStats;
    *bytes = result;
    return true;
}

bool decode(const QByteArray &bytes, PreviewSceneFrame *commands, int *width, int *height,
            QVector<quint64> *eglTokens, QString *error, DecoderImages *cache, Stats *stats)
{
    if (!commands || !width || !height || !eglTokens || bytes.size() > maxBytes)
        return fail(error, "Invalid native scene input.");
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly)) return fail(error, "Cannot read native scene.");
    QDataStream stream(&buffer);
    stream.setVersion(QDataStream::Qt_5_6);
    stream.setFloatingPointPrecision(QDataStream::DoublePrecision);
    quint32 header, w, h, count, imageCount, evictCount;
    quint16 revision;
    stream >> header >> revision >> w >> h >> count >> imageCount >> evictCount;
    if (stream.status() != QDataStream::Ok || header != magic || revision != version ||
        !w || !h || w > maxDimension || h > maxDimension || count > maxCommands ||
        imageCount > count || evictCount > quint32(maxDecoderImages) ||
        quint64(count) * 256 + quint64(imageCount) * 5 + quint64(evictCount) * 4 >
        quint64(buffer.bytesAvailable()))
        return fail(error, "Invalid native scene header.");
    QHash<quint32, QImage> cached;
    quint64 cachedBytes = 0;
    if (cache) {
        cached = cache->m_images;
        cachedBytes = cache->m_bytes;
    }
    const auto imageBytes = [](const QImage &image) {
        return quint64(image.width()) * quint64(image.height()) * 4;
    };
    Stats frameStats;
    for (quint32 i = 0; i < evictCount; ++i) {
        quint32 id = 0;
        stream >> id;
        const auto found = cached.find(id);
        if (stream.status() != QDataStream::Ok || !cache || found == cached.end())
            return fail(error, "Invalid native scene bitmap eviction.");
        cachedBytes -= imageBytes(found.value());
        cached.erase(found);
        ++frameStats.evictedImages;
    }
    QVector<QImage> images;
    QSet<quint32> referenced;
    images.reserve(int(imageCount));
    for (quint32 i = 0; i < imageCount; ++i) {
        quint32 id = 0;
        quint8 inlined = 0;
        stream >> id >> inlined;
        if (stream.status() != QDataStream::Ok || inlined > 1 || (id && referenced.contains(id)))
            return fail(error, "Invalid native scene bitmap.");
        QImage image;
        if (inlined) {
            if (!getImage(stream, &image) || image.isNull())
                return fail(error, "Invalid native scene bitmap.");
            if (cache && id) {
                if (cached.contains(id)) return fail(error, "Invalid native scene bitmap.");
                cached.insert(id, image);
                cachedBytes += imageBytes(image);
                if (cached.size() > maxDecoderImages || cachedBytes > maxDecoderBytes)
                    return fail(error, "Native scene bitmap cache is too large.");
            }
            ++frameStats.inlineImages;
            frameStats.inlineBytes += imageBytes(image);
        } else {
            const auto found = cached.constFind(id);
            if (!cache || !id || found == cached.constEnd())
                return fail(error, "Native scene bitmap is missing from the cache.");
            image = found.value();
            ++frameStats.reusedImages;
            frameStats.reusedBytes += imageBytes(image);
        }
        if (id) referenced.insert(id);
        images.append(image);
    }
    PreviewSceneFrame result;
    QVector<quint64> tokens;
    result.reserve(int(count));
    tokens.reserve(int(count));
    for (quint32 i = 0; i < count; ++i) {
        PreviewSceneCommand command;
        quint64 token = 0;
        if (!getCommand(stream, images, &command, &token)) return fail(error, "Invalid native scene command.");
        result.append(command);
        tokens.append(token);
    }
    if (stream.status() != QDataStream::Ok || !buffer.atEnd())
        return fail(error, "Trailing or truncated native scene data.");
    if (cache) {
        cache->m_images = cached;
        cache->m_bytes = cachedBytes;
    }
    if (stats) *stats = frameStats;
    *commands = result;
    *eglTokens = tokens;
    *width = int(w);
    *height = int(h);
    return true;
}

}
