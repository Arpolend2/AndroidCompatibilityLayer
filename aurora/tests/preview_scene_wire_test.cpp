#include "../preview_scene_wire.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QtEndian>
#include <cstdio>
#include <limits>

extern "C" void aurora_egl_frame_release(AuroraEglFrame *) {}

static bool expect(bool condition, const char *description)
{
    if (!condition) std::fprintf(stderr, "FAIL: %s\n", description);
    return condition;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    bool ok = true;
    PreviewSceneCommand shape;
    shape.type = PreviewSceneCommand::Path;
    shape.identity = QVector<quint64>() << 123 << Q_UINT64_C(0xffffffffffffffff);
    shape.rect = QRectF(2.5, 3.5, 50, 80);
    shape.clip = QRectF(1, 2, 30, 40);
    shape.clipPath.moveTo(1, 2);
    shape.clipPath.cubicTo(3, 4, 5, 6, 7, 8);
    shape.matrix = QTransform().translate(3, 4).rotate(15);
    shape.opacity = 0.75;
    shape.linearGradient.enabled = true;
    shape.linearGradient.equation = QVector3D(1, 2, 3);
    shape.linearGradient.first = QColor(1, 2, 3, 4);
    shape.linearGradient.last = QColor(5, 6, 7, 8);
    shape.pathData = QVector<qreal>() << 1 << 2 << 3;
    shape.text = QString::fromUtf8("hello");
    shape.image = QImage(2, 2, QImage::Format_ARGB32_Premultiplied);
    shape.image.fill(QColor(100, 40, 20, 128));
    shape.sourceRect = QRectF(1, 2, 3, 4);
    shape.bitmapId = 7;
    shape.bitmapVersion = 2;
    shape.controlKind = 4;
    shape.controlValue = 0.4;
    PreviewSceneFrame source;
    source << shape;
    QByteArray bytes;
    QString error;
    ok = expect(PreviewSceneWire::encode(source, 480, 800, {}, &bytes, &error), "encode") && ok;
    PreviewSceneFrame result;
    QVector<quint64> tokens;
    int width = 0, height = 0;
    ok = expect(PreviewSceneWire::decode(bytes, &result, &width, &height, &tokens, &error),
                "decode") && ok;
    if (result.size() == 1) {
        const PreviewSceneCommand &c = result.first();
        ok = expect(width == 480 && height == 800 && tokens == QVector<quint64>(1, 0) &&
                    c.type == shape.type && c.identity == shape.identity && c.rect == shape.rect &&
                    c.clip == shape.clip && previewSceneSameClipPath(c.clipPath, shape.clipPath) &&
                    c.matrix == shape.matrix && c.opacity == shape.opacity &&
                    c.linearGradient == shape.linearGradient && c.pathData == shape.pathData &&
                    c.text == shape.text && c.image == shape.image && c.sourceRect == shape.sourceRect &&
                    c.bitmapId == shape.bitmapId && c.bitmapVersion == shape.bitmapVersion &&
                    c.controlKind == shape.controlKind && c.controlValue == shape.controlValue,
                    "preserve command data") && ok;
    } else {
        ok = expect(false, "decoded command count") && ok;
    }
    for (int tile : {1, 2}) {
        source[0].linearGradient.tile = tile;
        QByteArray tiledBytes;
        PreviewSceneFrame tiledResult;
        QVector<quint64> tiledTokens;
        ok = expect(PreviewSceneWire::encode(source, 480, 800, {}, &tiledBytes, &error) &&
                    PreviewSceneWire::decode(tiledBytes, &tiledResult, &width, &height,
                                             &tiledTokens, &error) &&
                    tiledResult.size() == 1 && tiledResult[0].linearGradient.tile == tile,
                    "preserve tiled gradient mode across the scene channel") && ok;
    }
    source[0].linearGradient.tile = 3;
    QByteArray invalidTile;
    ok = expect(!PreviewSceneWire::encode(source, 480, 800, {}, &invalidTile, &error),
                "reject invalid gradient tile mode") && ok;
    source[0].linearGradient.tile = 0;
    QByteArray gradientMarker;
    QDataStream markerStream(&gradientMarker, QIODevice::WriteOnly);
    markerStream << quint8(1) << quint8(shape.color.isValid()) << quint32(shape.color.rgba())
                 << quint8(1) << quint32(shape.linearGradient.first.rgba())
                 << quint8(1) << quint32(shape.linearGradient.last.rgba());
    const int gradientOffset = bytes.indexOf(gradientMarker);
    if (expect(gradientOffset >= 0 && bytes.indexOf(gradientMarker, gradientOffset + 1) < 0,
               "locate unique gradient mode")) {
        QByteArray malformed = bytes;
        malformed[gradientOffset] = char(4);
        ok = expect(!PreviewSceneWire::decode(malformed, &result, &width, &height, &tokens, &error),
                    "reject invalid encoded gradient mode") && ok;
    } else {
        ok = false;
    }
    {
        PreviewSceneCommand clear;
        clear.type = PreviewSceneCommand::Clear;
        clear.identity << 42;
        clear.rect = QRectF(4, 5, 20, 30);
        clear.clip = QRectF(0, 0, 100, 100);
        clear.clipPath.addEllipse(QRectF(2, 3, 10, 12));
        clear.matrix.translate(7, 8);
        const PreviewSceneFrame ordered = PreviewSceneFrame() << shape << clear << shape;
        QByteArray clearBytes;
        PreviewSceneFrame decoded;
        QVector<quint64> clearTokens;
        int clearWidth = 0, clearHeight = 0;
        ok = expect(PreviewSceneWire::encode(ordered, 800, 480, {}, &clearBytes, &error) &&
                    PreviewSceneWire::decode(clearBytes, &decoded, &clearWidth, &clearHeight,
                                             &clearTokens, &error) &&
                    clearWidth == 800 && clearHeight == 480 && decoded.size() == 3 &&
                    decoded[0].type == shape.type && decoded[1].type == clear.type &&
                    decoded[2].type == shape.type && decoded[1].identity == clear.identity &&
                    decoded[1].rect == clear.rect && decoded[1].clip == clear.clip &&
                    previewSceneSameClipPath(decoded[1].clipPath, clear.clipPath) &&
                    decoded[1].matrix == clear.matrix,
                    "preserve ordered clear geometry across the scene channel") && ok;
    }
    for (int i = 0; i < bytes.size(); ++i) {
        if (PreviewSceneWire::decode(bytes.left(i), &result, &width, &height, &tokens, &error)) {
            ok = expect(false, "reject every truncated packet") && ok;
            break;
        }
    }
    ok = expect(!PreviewSceneWire::decode(bytes + 'x', &result, &width, &height, &tokens, &error),
                "reject trailing data") && ok;
    QByteArray oldProtocol = bytes;
    qToBigEndian<quint16>(4, reinterpret_cast<uchar *>(oldProtocol.data() + 4));
    ok = expect(!PreviewSceneWire::decode(oldProtocol, &result, &width, &height, &tokens, &error),
                "reject previous protocol without tiled gradient semantics") && ok;
    QByteArray oversized = bytes;
    qToBigEndian<quint32>(0xffffffffu, reinterpret_cast<uchar *>(oversized.data() + 14));
    ok = expect(!PreviewSceneWire::decode(oversized, &result, &width, &height, &tokens, &error),
                "reject oversized command count") && ok;
    QByteArray pathSequence;
    QDataStream pathStream(&pathSequence, QIODevice::WriteOnly);
    pathStream.setVersion(QDataStream::Qt_5_6);
    pathStream.setFloatingPointPrecision(QDataStream::DoublePrecision);
    pathStream << quint32(3) << double(1) << double(2) << double(3);
    const int pathOffset = bytes.indexOf(pathSequence);
    if (expect(pathOffset >= 0 && bytes.indexOf(pathSequence, pathOffset + 1) < 0,
               "locate unique encoded path")) {
        QByteArray malformed = bytes;
        qToBigEndian<quint64>(Q_UINT64_C(0x7fefffffffffffff),
                              reinterpret_cast<uchar *>(malformed.data() + pathOffset + 4));
        ok = expect(!PreviewSceneWire::decode(malformed, &result, &width, &height, &tokens, &error),
                    "reject oversized decoded path verb") && ok;
        qToBigEndian<quint64>(Q_UINT64_C(0x4000000000000000),
                              reinterpret_cast<uchar *>(malformed.data() + pathOffset + 4));
        ok = expect(!PreviewSceneWire::decode(malformed, &result, &width, &height, &tokens, &error),
                    "reject truncated decoded path operation") && ok;
    } else {
        ok = false;
    }
    source.append(shape);
    ok = expect(PreviewSceneWire::encode(source, 480, 800, {}, &bytes, &error) &&
                PreviewSceneWire::decode(bytes, &result, &width, &height, &tokens, &error) &&
                result.size() == 2 && result[0].image.cacheKey() == result[1].image.cacheKey(),
                "reuse bitmap shared by multiple commands") && ok;
    source.removeLast();
    source[0].opacity = std::numeric_limits<double>::quiet_NaN();
    ok = expect(!PreviewSceneWire::encode(source, 480, 800, {}, &bytes, &error),
                "reject nonfinite values") && ok;
    source[0] = shape;
    source[0].pathData = QVector<qreal>() << std::numeric_limits<double>::max();
    ok = expect(!PreviewSceneWire::encode(source, 480, 800, {}, &bytes, &error),
                "reject invalid path verbs") && ok;
    source[0] = shape;
    source[0].type = PreviewSceneCommand::EglTexture;
    ok = expect(!PreviewSceneWire::encode(source, 480, 800, {}, &bytes, &error),
                "reject missing EGL resource") && ok;
    source[0].eglFrame = std::make_shared<PreviewSceneEglFrame>();
    source[0].style = PreviewSceneCommand::EglSrcAtop;
    source[0].color = QColor(42, 127, 203, 91);
    const PreviewSceneWire::EglToken exportToken = [](const PreviewSceneEglFramePtr &) {
        return Q_UINT64_C(0xfedcba9876543210);
    };
    ok = expect(PreviewSceneWire::encode(source, 480, 800, exportToken, &bytes, &error) &&
                PreviewSceneWire::decode(bytes, &result, &width, &height, &tokens, &error) &&
                result.size() == 1 && !result[0].eglFrame &&
                result[0].style == source[0].style && result[0].color == source[0].color &&
                tokens.size() == 1 &&
                tokens[0] == Q_UINT64_C(0xfedcba9876543210),
                "transport EGL token without process-local handles") && ok;
    source[0].style = PreviewSceneCommand::EglSrcAtop + 1;
    ok = expect(!PreviewSceneWire::encode(source, 480, 800, exportToken, &bytes, &error),
                "reject unknown EGL filters") && ok;
    source[0].style = PreviewSceneCommand::EglSrcAtop;
    source[0].color = QColor();
    ok = expect(!PreviewSceneWire::encode(source, 480, 800, exportToken, &bytes, &error),
                "reject EGL filter without a color") && ok;
    source[0].color = QColor(42, 127, 203, 91);
    const PreviewSceneEglFramePtr first = source[0].eglFrame;
    const PreviewSceneEglFramePtr second = std::make_shared<PreviewSceneEglFrame>();
    PreviewSceneCommand otherTexture = source[0];
    otherTexture.eglFrame = second;
    PreviewSceneFrame mixed;
    mixed << source[0] << shape << otherTexture << source[0];
    const PreviewSceneWire::EglToken mixedTokens = [first, second](const PreviewSceneEglFramePtr &frame) {
        return frame == first ? quint64(17) : frame == second ? quint64(42) : quint64(0);
    };
    ok = expect(PreviewSceneWire::encode(mixed, 800, 480, mixedTokens, &bytes, &error) &&
                PreviewSceneWire::decode(bytes, &result, &width, &height, &tokens, &error) &&
                width == 800 && height == 480 && result.size() == 4 &&
                result[0].type == PreviewSceneCommand::EglTexture && result[1].type == shape.type &&
                result[2].type == PreviewSceneCommand::EglTexture &&
                result[3].type == PreviewSceneCommand::EglTexture &&
                tokens == (QVector<quint64>() << 17 << 0 << 42 << 17),
                "preserve order and shared resource tokens in mixed scene") && ok;
    PreviewSceneCommand large;
    large.image = QImage(4095, 2048, QImage::Format_ARGB32_Premultiplied);
    large.image.fill(Qt::black);
    PreviewSceneFrame nearLimit;
    nearLimit << large;
    const int limit = 32 * 1024 * 1024 - 1;
    if (expect(PreviewSceneWire::encode(nearLimit, 480, 800, {}, &bytes, &error),
               "encode large image")) {
        const int chars = (limit - bytes.size()) / 2;
        if (expect(chars >= 0 && chars < 65535, "calculate boundary text length")) {
            nearLimit[0].text = QString(chars, QLatin1Char('x'));
            ok = expect(PreviewSceneWire::encode(nearLimit, 480, 800, {}, &bytes, &error) &&
                        bytes.size() <= limit && bytes.size() >= limit - 1,
                        "accept payload at channel boundary") && ok;
            nearLimit[0].text.append(QLatin1Char('x'));
            ok = expect(!PreviewSceneWire::encode(nearLimit, 480, 800, {}, &bytes, &error),
                        "reject payload larger than channel limit") && ok;
        } else {
            ok = false;
        }
    } else {
        ok = false;
    }

    {
        using namespace PreviewSceneWire;
        EncoderImages encoderCache;
        DecoderImages decoderCache;
        Stats encoded, decoded;
        PreviewSceneCommand bitmap = shape;
        bitmap.text.clear();
        bitmap.image = QImage(64, 32, QImage::Format_ARGB32_Premultiplied);
        bitmap.image.fill(QColor(10, 20, 30, 255));
        const quint64 bitmapBytes = 64 * 32 * 4;
        PreviewSceneFrame frame;
        frame << bitmap << bitmap;
        QByteArray firstPacket, secondPacket;
        PreviewSceneFrame firstResult, secondResult;
        ok = expect(encode(frame, 480, 800, {}, &firstPacket, &error, &encoderCache, &encoded) &&
                    encoded.inlineImages == 1 && encoded.reusedImages == 0 &&
                    encoded.inlineBytes == bitmapBytes && encoderCache.size() == 1 &&
                    decode(firstPacket, &firstResult, &width, &height, &tokens, &error,
                           &decoderCache, &decoded) &&
                    decoded.inlineImages == 1 && decoderCache.size() == 1 &&
                    decoderCache.bytes() == bitmapBytes && firstResult.size() == 2 &&
                    firstResult[0].image == bitmap.image,
                    "cache first bitmap on both sides") && ok;
        ok = expect(encode(frame, 480, 800, {}, &secondPacket, &error, &encoderCache, &encoded) &&
                    encoded.inlineImages == 0 && encoded.reusedImages == 1 &&
                    encoded.reusedBytes == bitmapBytes &&
                    quint64(secondPacket.size()) + bitmapBytes <= quint64(firstPacket.size()) &&
                    decode(secondPacket, &secondResult, &width, &height, &tokens, &error,
                           &decoderCache, &decoded) &&
                    decoded.reusedImages == 1 && decoded.inlineImages == 0 && secondResult.size() == 2 &&
                    secondResult[0].image.cacheKey() == firstResult[0].image.cacheKey() &&
                    secondResult[1].image.cacheKey() == firstResult[0].image.cacheKey(),
                    "send cached bitmap as id and keep the decoded image identity") && ok;
        PreviewSceneFrame ignored;
        ok = expect(!decode(secondPacket, &ignored, &width, &height, &tokens, &error),
                    "reject cached bitmap reference without decoder cache") && ok;
        DecoderImages emptyCache;
        ok = expect(!decode(secondPacket, &ignored, &width, &height, &tokens, &error, &emptyCache) &&
                    emptyCache.size() == 0,
                    "reject reference to bitmap missing from decoder cache") && ok;
        ok = expect(!decode(firstPacket, &ignored, &width, &height, &tokens, &error, &decoderCache) &&
                    decoderCache.size() == 1 &&
                    decode(secondPacket, &ignored, &width, &height, &tokens, &error, &decoderCache),
                    "reject duplicate cache id without changing the cache") && ok;
        ok = expect(!decode(secondPacket + 'x', &ignored, &width, &height, &tokens, &error,
                            &decoderCache) && decoderCache.size() == 1 &&
                    decode(secondPacket, &ignored, &width, &height, &tokens, &error, &decoderCache),
                    "failed decode keeps the cache intact") && ok;

        PreviewSceneFrame changed;
        bitmap.image.fill(QColor(200, 0, 0, 255));
        changed << bitmap;
        changed[0].opacity = std::numeric_limits<double>::quiet_NaN();
        ok = expect(!encode(changed, 480, 800, {}, &bytes, &error, &encoderCache, &encoded) &&
                    encoderCache.size() == 1,
                    "failed encode keeps the encoder cache intact") && ok;
        changed[0].opacity = 1;
        ok = expect(encode(changed, 480, 800, {}, &bytes, &error, &encoderCache, &encoded) &&
                    encoded.inlineImages == 1 && encoded.reusedImages == 0 &&
                    decode(bytes, &ignored, &width, &height, &tokens, &error, &decoderCache) &&
                    ignored.size() == 1 && ignored[0].image == bitmap.image &&
                    ignored[0].image.pixelColor(0, 0) == QColor(200, 0, 0, 255),
                    "modified bitmap is resent instead of reusing stale pixels") && ok;

        decoderCache.reset();
        ok = expect(!decode(secondPacket, &ignored, &width, &height, &tokens, &error, &decoderCache),
                    "reset decoder cache forgets cached bitmaps") && ok;
    }

    {
        using namespace PreviewSceneWire;
        EncoderImages encoderCache;
        DecoderImages decoderCache;
        Stats encoded, decoded;
        const quint64 largeBytes = quint64(2048) * 1024 * 4;
        QVector<QImage> large;
        for (int i = 0; i < 4; ++i) {
            large.append(QImage(2048, 1024, QImage::Format_ARGB32_Premultiplied));
            large.last().fill(QColor(i * 40, 0, 0, 255));
        }
        const auto frameWith = [&](const QVector<int> &indices) {
            PreviewSceneFrame frame;
            for (int index : indices) {
                PreviewSceneCommand command;
                command.type = PreviewSceneCommand::Bitmap;
                command.image = large[index];
                frame << command;
            }
            return frame;
        };
        const auto roundTrip = [&](const QVector<int> &indices, PreviewSceneFrame *result) {
            return encode(frameWith(indices), 480, 800, {}, &bytes, &error, &encoderCache, &encoded) &&
                   decode(bytes, result, &width, &height, &tokens, &error, &decoderCache, &decoded) &&
                   encoded.evictedImages == decoded.evictedImages &&
                   encoderCache.size() == decoderCache.size() &&
                   encoderCache.bytes() == decoderCache.bytes();
        };
        PreviewSceneFrame decodedFrame;
        ok = expect(roundTrip({0, 1, 2}, &decodedFrame) && encoded.evictedImages == 0 &&
                    decoderCache.bytes() == 3 * largeBytes,
                    "bitmaps used by the current frame are never evicted") && ok;
        ok = expect(roundTrip({3}, &decodedFrame) && encoded.evictedImages == 2 &&
                    decoderCache.size() == 2 && decoderCache.bytes() == 2 * largeBytes,
                    "evict least recently used bitmaps beyond the retention budget") && ok;
        ok = expect(roundTrip({2, 3}, &decodedFrame) && encoded.reusedImages == 2 &&
                    encoded.inlineImages == 0 && encoded.evictedImages == 0,
                    "retained bitmaps remain reusable after eviction") && ok;
        ok = expect(roundTrip({0}, &decodedFrame) && encoded.inlineImages == 1 &&
                    encoded.evictedImages == 1 && decodedFrame.size() == 1 &&
                    decodedFrame[0].image == large[0],
                    "evicted bitmap is resent with pixels") && ok;
    }
    return ok ? 0 : 1;
}
