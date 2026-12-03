#include "../embedded_scene_sender.h"
#include "../preview_scene_wire.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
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
    return 0;
}
