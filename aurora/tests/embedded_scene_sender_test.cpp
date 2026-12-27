#include "../embedded_scene_sender.h"
#include "../preview_scene_wire.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSemaphore>
#include <QThread>

static bool waitUntil(const std::function<bool()> &condition, int timeout)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeout) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return condition();
}

static PreviewSceneFrame scene(quint64 id)
{
    PreviewSceneCommand command;
    command.type = PreviewSceneCommand::Rectangle;
    command.identity << id;
    return PreviewSceneFrame() << command;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    EmbeddedGpuTransport transport;
    EmbeddedSceneSender sender(&transport);
    QList<QByteArray> ready;
    QString failure;
    QObject::connect(&sender, &EmbeddedSceneSender::sceneReady,
                     [&](const QByteArray &data) { ready.append(data); });
    QObject::connect(&sender, &EmbeddedSceneSender::failed,
                     [&](const QString &error) { failure = error; });

    if (sender.acknowledge() || sender.submit(scene(1), 0, 480) ||
        !sender.submit(scene(1), 800, 480)) return 1;
    if (!waitUntil([&]() { return ready.size() == 1 || !failure.isEmpty(); }, 2000) ||
        !failure.isEmpty()) return 2;
    if (!sender.submit(scene(2), 800, 480) || !sender.submit(scene(3), 800, 480))
        return 3;
    if (waitUntil([&]() { return ready.size() != 1; }, 50)) return 4;
    if (!sender.acknowledge() || sender.acknowledge()) return 5;
    if (!waitUntil([&]() { return ready.size() == 2 || !failure.isEmpty(); }, 2000) ||
        !failure.isEmpty()) return 6;
    PreviewSceneFrame result;
    QVector<quint64> tokens;
    int width = 0, height = 0;
    QString error;
    if (!PreviewSceneWire::decode(ready.last(), &result, &width, &height, &tokens, &error) ||
        width != 800 || height != 480 || result.size() != 1 ||
        result[0].identity != QVector<quint64>() << quint64(3)) return 7;
    if (!sender.acknowledge()) return 8;

    PreviewSceneCommand invalid;
    invalid.type = PreviewSceneCommand::EglTexture;
    invalid.eglFrame = std::make_shared<PreviewSceneEglFrame>();
    if (!sender.submit(scene(4) << invalid << invalid, 800, 480)) return 9;
    if (!waitUntil([&]() { return ready.size() == 3 || !failure.isEmpty(); }, 2000) ||
        !failure.isEmpty() ||
        !PreviewSceneWire::decode(ready.last(), &result, &width, &height, &tokens, &error) ||
        result.size() != 1 || result[0].identity != QVector<quint64>() << quint64(4) ||
        !sender.acknowledge()) return 10;

    invalid.eglFrame.reset();
    if (!sender.submit(PreviewSceneFrame() << invalid, 800, 480)) return 11;
    if (!waitUntil([&]() { return !failure.isEmpty(); }, 2000) ||
        sender.submit(scene(5), 800, 480) || sender.acknowledge()) return 12;
    sender.stop();

    QSemaphore delivered;
    QByteArray directData;
    quint64 directChannel = 0, directGeneration = 0, directEpoch = 0;
    EmbeddedSceneSender direct(nullptr, nullptr,
        [&](const QByteArray &data, quint64 channel, quint64 generation, quint64 epoch, QString *) {
            directData = data;
            directChannel = channel;
            directGeneration = generation;
            directEpoch = epoch;
            delivered.release();
            return true;
        });
    if (direct.submit(scene(6), 800, 480) ||
        direct.submit(scene(6), 800, 480, 17, 0) ||
        !direct.submit(scene(6), 800, 480, 17, 3, 42) ||
        !delivered.tryAcquire(1, 2000) ||
        directChannel != 17 || directGeneration != 3 || directEpoch != 42 ||
        !PreviewSceneWire::decode(directData, &result, &width, &height, &tokens, &error) ||
        result.size() != 1 || result[0].identity != QVector<quint64>() << quint64(6))
        return 13;
    direct.stop();

    QSemaphore entered, release, completed;
    QList<quint64> identities;
    QList<quint64> epochs;
    EmbeddedSceneSender backpressure(nullptr, nullptr,
        [&](const QByteArray &data, quint64, quint64, quint64 epoch, QString *reason) {
            PreviewSceneFrame decoded;
            QVector<quint64> resourceTokens;
            int sceneWidth = 0, sceneHeight = 0;
            if (!PreviewSceneWire::decode(data, &decoded, &sceneWidth, &sceneHeight,
                                          &resourceTokens, reason) || decoded.size() != 1)
                return false;
            identities.append(decoded[0].identity[0]);
            epochs.append(epoch);
            if (identities.size() == 1) {
                entered.release();
                if (!release.tryAcquire(1, 2000)) return false;
            }
            completed.release();
            return true;
        });
    const bool submitted = backpressure.submit(scene(7), 800, 480, 17, 3, 70) &&
        entered.tryAcquire(1, 2000) &&
        backpressure.submit(scene(8), 800, 480, 17, 3, 80) &&
        backpressure.submit(scene(9), 480, 800, 18, 4, 90);
    release.release();
    if (!submitted || !completed.tryAcquire(2, 2000)) return 14;
    backpressure.stop();
    if (identities != (QList<quint64>() << 7 << 9) ||
        epochs != (QList<quint64>() << 70 << 90)) return 15;

    QSemaphore failedDelivery;
    EmbeddedSceneSender failing(nullptr, nullptr,
        [&](const QByteArray &, quint64, quint64, quint64, QString *) {
            failedDelivery.release();
            return false;
        });
    if (!failing.submit(scene(10), 800, 480, 17, 3) ||
        !failedDelivery.tryAcquire(1, 2000) ||
        !waitUntil([&]() { return !failing.submit(scene(11), 800, 480, 17, 3); }, 2000))
        return 16;
    failing.stop();

    QSemaphore unexpectedDelivery;
    EmbeddedSceneSender failedExport(nullptr, nullptr,
        [&](const QByteArray &, quint64, quint64, quint64, QString *) {
            unexpectedDelivery.release();
            return true;
        });
    invalid.eglFrame = std::make_shared<PreviewSceneEglFrame>();
    if (!failedExport.submit(scene(12) << invalid, 800, 480, 17, 3) ||
        !waitUntil([&]() { return !failedExport.submit(scene(12) << invalid, 800, 480, 17, 3); }, 2000) ||
        unexpectedDelivery.tryAcquire()) return 17;
    failedExport.stop();
    return 0;
}
