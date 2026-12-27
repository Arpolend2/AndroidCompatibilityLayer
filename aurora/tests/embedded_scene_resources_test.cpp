#include "../embedded_scene_resources.h"
#include "../preview_scene_wire.h"

#include <QCoreApplication>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

static AuroraDmaBufFrame resource(quint64 id)
{
    AuroraDmaBufFrame frame;
    frame.id = id;
    frame.sceneResource = true;
    frame.width = 16;
    frame.height = 8;
    frame.fourcc = 0x34325241;
    frame.planeCount = 1;
    frame.fds[0] = open("/dev/null", O_RDONLY | O_CLOEXEC);
    frame.strides[0] = 64;
    return frame;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    PreviewSceneEglFramePtr original = std::make_shared<PreviewSceneEglFrame>();
    PreviewSceneCommand texture;
    texture.type = PreviewSceneCommand::EglTexture;
    texture.eglFrame = original;
    PreviewSceneCommand shape;
    shape.type = PreviewSceneCommand::Rectangle;
    shape.semanticRole = 10;
    shape.semanticViewId = 42;
    shape.semanticOccurrence = 17;
    shape.semanticBounds = QRectF(2, 3, 10, 20);
    shape.panelRole = 5;
    shape.panelViewId = 43;
    shape.panelOccurrence = 18;
    PreviewSceneFrame source;
    source << texture << shape << texture;
    QByteArray wire;
    QString error;
    if (!PreviewSceneWire::encode(source, 800, 480,
            [](const PreviewSceneEglFramePtr &) { return quint64(42); }, &wire, &error))
        return 1;

    EmbeddedSceneResources staged;
    AuroraDmaBufFrame incoming = resource(42);
    const int fd = incoming.fds[0];
    if (fd < 0 || !staged.add(std::move(incoming), &error)) return 2;
    AuroraDmaBufFrame duplicate = resource(42);
    if (duplicate.fds[0] < 0 || staged.add(std::move(duplicate), &error) || error.isEmpty())
        return 3;
    PreviewSceneFrame decoded;
    int width = 0, height = 0;
    if (!staged.takeScene(wire, &decoded, &width, &height, &error) ||
        width != 800 || height != 480 || decoded.size() != 3 ||
        decoded[0].eglFrame != decoded[2].eglFrame || !decoded[0].eglFrame ||
        !decoded[0].eglFrame->importTexture || decoded[0].eglFrame->frame.width != 16 ||
        decoded[1].type != PreviewSceneCommand::Rectangle ||
        decoded[1].semanticRole != shape.semanticRole ||
        decoded[1].semanticViewId != shape.semanticViewId ||
        decoded[1].semanticOccurrence != shape.semanticOccurrence ||
        decoded[1].semanticBounds != shape.semanticBounds ||
        decoded[1].panelRole != shape.panelRole ||
        decoded[1].panelViewId != shape.panelViewId ||
        decoded[1].panelOccurrence != shape.panelOccurrence || fcntl(fd, F_GETFD) < 0)
        return 4;
    error.clear();
    if (decoded[0].eglFrame->importTexture(&error) != 0 || error.isEmpty()) return 13;
    decoded.clear();
    errno = 0;
    if (fcntl(fd, F_GETFD) >= 0 || errno != EBADF) return 5;

    AuroraDmaBufFrame missing = resource(43);
    const int missingFd = missing.fds[0];
    if (missingFd < 0 || !staged.add(std::move(missing), &error)) return 6;
    decoded << shape;
    width = 17;
    height = 19;
    error.clear();
    if (staged.takeScene(wire, &decoded, &width, &height, &error) || error.isEmpty() ||
        decoded.size() != 1 || width != 17 || height != 19)
        return 7;
    errno = 0;
    if (fcntl(missingFd, F_GETFD) >= 0 || errno != EBADF) return 8;

    AuroraDmaBufFrame expected = resource(42);
    AuroraDmaBufFrame extra = resource(44);
    if (expected.fds[0] < 0 || extra.fds[0] < 0 ||
        !staged.add(std::move(expected), &error) || !staged.add(std::move(extra), &error))
        return 9;
    error.clear();
    if (staged.takeScene(wire, &decoded, &width, &height, &error) ||
        !error.contains(QStringLiteral("unreferenced")))
        return 10;

    for (quint64 i = 1; i <= 64; ++i) {
        AuroraDmaBufFrame item = resource(i);
        if (item.fds[0] < 0 || !staged.add(std::move(item), &error)) return 11;
    }
    AuroraDmaBufFrame overflow = resource(65);
    if (overflow.fds[0] < 0 || staged.add(std::move(overflow), &error)) return 12;
    staged.clear();

    EmbeddedSceneResources cached;
    PreviewSceneWire::EncoderImages encoderImages;
    PreviewSceneCommand bitmap;
    bitmap.type = PreviewSceneCommand::Bitmap;
    bitmap.image = QImage(8, 4, QImage::Format_ARGB32_Premultiplied);
    bitmap.image.fill(Qt::red);
    PreviewSceneFrame bitmapFrame;
    bitmapFrame << bitmap;
    QByteArray firstBitmap, secondBitmap;
    PreviewSceneWire::Stats stats;
    PreviewSceneFrame firstDecoded;
    if (!PreviewSceneWire::encode(bitmapFrame, 800, 480, {}, &firstBitmap, &error, &encoderImages) ||
        !PreviewSceneWire::encode(bitmapFrame, 800, 480, {}, &secondBitmap, &error, &encoderImages) ||
        !cached.takeScene(firstBitmap, &firstDecoded, &width, &height, &error, &stats) ||
        stats.inlineImages != 1 || cached.cachedImages() != 1 ||
        !cached.takeScene(secondBitmap, &decoded, &width, &height, &error, &stats) ||
        stats.reusedImages != 1 || decoded.size() != 1 ||
        decoded[0].image.cacheKey() != firstDecoded[0].image.cacheKey())
        return 14;
    cached.clear();
    if (cached.cachedImages() != 0 ||
        cached.takeScene(secondBitmap, &decoded, &width, &height, &error, &stats))
        return 15;

    EmbeddedSceneResources owned;
    if (owned.setOwner(17, 0) || !owned.setOwner(17, 1)) return 16;
    AuroraDmaBufFrame stale = resource(42);
    stale.channel = 17;
    stale.generation = 2;
    if (stale.fds[0] < 0 || owned.add(std::move(stale), &error)) return 17;
    AuroraDmaBufFrame correct = resource(42);
    correct.channel = 17;
    correct.generation = 1;
    const int ownedFd = correct.fds[0];
    if (ownedFd < 0 || !owned.add(std::move(correct), &error) ||
        !owned.takeScene(wire, &decoded, &width, &height, &error))
        return 18;
    decoded.clear();
    AuroraDmaBufFrame pending = resource(43);
    pending.channel = 17;
    pending.generation = 1;
    const int pendingFd = pending.fds[0];
    if (pendingFd < 0 || !owned.add(std::move(pending), &error) ||
        !owned.setOwner(17, 2)) return 19;
    errno = 0;
    if (fcntl(pendingFd, F_GETFD) >= 0 || errno != EBADF) return 20;
    AuroraDmaBufFrame previous = resource(42);
    previous.channel = 17;
    previous.generation = 1;
    if (previous.fds[0] < 0 || owned.add(std::move(previous), &error)) return 21;
    if (!owned.setOwner(0, 0)) return 22;
    AuroraDmaBufFrame unowned = resource(42);
    if (unowned.fds[0] < 0 || !owned.add(std::move(unowned), &error)) return 23;
    owned.clear();
    if (!owned.setOwner(17, 3) ||
        !owned.takeScene(firstBitmap, &decoded, &width, &height, &error, &stats) ||
        !owned.setOwner(17, 3) || owned.cachedImages() != 1 ||
        !owned.takeScene(secondBitmap, &decoded, &width, &height, &error, &stats) ||
        !owned.setOwner(17, 4) || owned.cachedImages() != 0 ||
        owned.takeScene(secondBitmap, &decoded, &width, &height, &error, &stats))
        return 24;
    return 0;
}
