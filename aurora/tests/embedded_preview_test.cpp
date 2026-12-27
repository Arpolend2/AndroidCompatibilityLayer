#include "../embedded_preview.h"
#include "../../core/src/run/mg_run.h"
#include "../store_preview_supervisor.h"
#include "../standalone_apk_export.h"
#include "../audio_output.h"
#include "../bluetooth_host.h"
#include "../wifi_host.h"
#include "../camera_host.h"
#include "../install_request_host.h"
#include "../location_host.h"
#include "../picker_host.h"
#include "../preview_keyboard.h"
#include "../preview_text.h"
#include "../preview_scene_wire.h"
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
#include "../preview_scene_composition.h"
#endif
#include "../error_log.h"
#include "../cef_cookie_store.h"
#include "../sensor_host.h"
#include "../../core/src/apk/mg_apk.h"
#include "preview_shortcuts_stubs.h"
extern "C" {
#include "../../core/src/drivers/mg_store_restart.h"
}

#include <QFile>
#include <QDBusUnixFileDescriptor>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QInputMethodEvent>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QQuickRenderControl>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QTouchDevice>
#include <QTouchEvent>
#include <QWheelEvent>
#include <QProcess>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QThread>
#include <cstdio>
#include <cstring>
#include <csignal>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

static megler_run_config config;
static bool gestureIpcMode = false;
static int gestureIpcCalls = 0;
static void *backgroundObserverUser;
static megler_background_observer backgroundObserver;
static bool historyIpcMode = false;
static std::atomic<int> historyGeneration(0);
static void *historyObserverUser = nullptr;
static megler_activity_frame_observer historyObserver = nullptr;
static void output(const char *text) { std::printf("%s\n", text); std::fflush(stdout); }

static bool testFrameCaptureRequiresLogging()
{
    PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
    QString error;
    if (!ErrorLog::setDetailedEnabled(false, &error)) return false;
    player.captureFramePair();
    if (player.frameCapturePending() || player.frameCaptureEnabled() ||
        player.frameCaptureStatus().isEmpty()) return false;
    if (!ErrorLog::setDetailedEnabled(true, &error)) return false;
    QEventLoop loop;
    QTimer::singleShot(650, &loop, &QEventLoop::quit);
    loop.exec();
    if (!player.frameCaptureEnabled()) return false;
    if (!ErrorLog::setDetailedPaused(true)) return false;
    player.captureFramePair();
    if (player.frameCaptureEnabled() || player.frameCapturePending()) return false;
    if (!ErrorLog::setDetailedPaused(false)) return false;
    player.captureFramePair();
    if (!player.frameCaptureEnabled()) return false;
    if (!ErrorLog::setDetailedEnabled(false, &error)) return false;
    player.captureFramePair();
    return !player.frameCaptureEnabled() && !player.frameCapturePending();
}

static bool testViewportUpdates()
{
    class ViewportPlayer : public PreviewPlayer {
    public:
        ViewportPlayer() : PreviewPlayer(QStringLiteral("."), QStringLiteral(".")) {}
        bool usesGpuSurface() const override { return false; }
        void setViewport(qreal width, qreal height, qreal ratio, int rotation = -1) override
        {
            ++updates;
            size = QSizeF(width, height);
            PreviewPlayer::setViewport(width, height, ratio, rotation);
        }
        int updates = 0;
        QSizeF size;
    } player;
    PreviewSurface surface;
    surface.setWidth(540);
    surface.setHeight(960);
    surface.setPlayer(&player);
    QCoreApplication::processEvents();
    player.updates = 0;
    surface.setPageOrientation(Qt::LandscapeOrientation);
    surface.setWidth(960);
    surface.setHeight(540);
    if (player.updates != 0) return false;
    QCoreApplication::processEvents();
    if (player.updates != 1 || player.size != QSizeF(960, 540)) return false;
    player.setViewport(960, 540, 1, 3);
    if (player.displayRotation() != 3) return false;
    player.setViewport(960, 540, 1);
    return player.displayRotation() == 3;
}

static bool testSharedFrames()
{
    QTemporaryDir directory;
    QLocalServer server;
    if (!directory.isValid() || !server.listen(directory.path() + QStringLiteral("/channel")))
        return false;
    auto *senderSocket = new QLocalSocket(&server);
    senderSocket->connectToServer(server.fullServerName());
    if (!senderSocket->waitForConnected(1000) || !server.waitForNewConnection(1000))
        return false;
    auto *receiverSocket = server.nextPendingConnection();
    EmbeddedChannel sender, receiver;
    sender.attach(senderSocket);
    receiver.attach(receiverSocket);
    const QString path = receiver.createSharedFrames();
    if (path.isEmpty()) return false;
    sender.useSharedFrames(path);

    QImage received;
    bool retry = false;
    bool failed = false;
    QEventLoop loop;
    QObject::connect(&receiver, &EmbeddedChannel::frame, &loop, [&](const QImage &frame) {
        received = frame;
        loop.quit();
    });
    QObject::connect(&sender, &EmbeddedChannel::message, &loop, [&](const QJsonObject &message) {
        retry = message.value(QStringLiteral("type")).toString() == QLatin1String("retryFrameInline");
        loop.quit();
    });
    QObject::connect(&receiver, &EmbeddedChannel::failed, &loop, [&]() { failed = true; loop.quit(); });
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    auto receive = [&]() {
        timeout.start(1000);
        loop.exec();
        timeout.stop();
    };

    for (const QSize &size : {QSize(3, 5), QSize(9, 2)}) {
        QImage pixels(size, QImage::Format_RGB32);
        pixels.fill(qRgb(size.width(), 2, 3));
        if (!sender.sendFrame(pixels, 42) || QFile(path).size() != pixels.byteCount()) return false;
        receive();
        if (failed || received != pixels || receiver.receivedFrameSurfaceEpoch() != 42) return false;
    }

    QImage pixels(5, 5, QImage::Format_RGB32);
    pixels.fill(qRgb(4, 5, 6));
    received = QImage();
    if (!sender.sendFrame(pixels) || !QFile(path).resize(0)) return false;
    receive();
    if (failed || !retry || !received.isNull()) return false;

    sender.disableSharedFrames();
    if (!sender.sendFrame(pixels, 73)) return false;
    receive();
    if (failed || received != pixels || receiver.receivedFrameSurfaceEpoch() != 73 ||
        QFile(path).size() != 0) return false;

    QJsonObject ui;
    QObject::connect(&receiver, &EmbeddedChannel::message, &loop, [&](const QJsonObject &message) {
        ui = message;
        loop.quit();
    });
    const QString payload = QString::fromUtf8("\xc3\xa9\"\\").repeated(MEGLER_UI_MAX_PAYLOAD_BYTES / 4);
    if (sender.sendUiPayload(MEGLER_UI_WEBVIEW_UPDATE, 41, payload + QLatin1Char('x'))) return false;
    for (int operation : {int(MEGLER_UI_WEBVIEW_UPDATE), 0}) {
        if (!sender.sendUiPayload(operation, 41, payload)) return false;
        receive();
        if (failed || ui.value("id").toInt() != 41 || ui.value("payload").toString() != payload ||
            ui.value("operation").toInt() != operation ||
            ui.value("type").toString() != (operation ? "nativeUiRequest" : "nativeUiTextAction"))
            return false;
    }

    QByteArray scene;
    QObject::connect(&receiver, &EmbeddedChannel::scene, &loop, [&](const QByteArray &data) {
        scene = data;
        loop.quit();
    });
    PreviewSceneCommand command;
    command.type = PreviewSceneCommand::Text;
    command.text = QStringLiteral("Embedded scene");
    command.rect = QRectF(2, 3, 10, 11);
    PreviewSceneFrame source;
    source.append(command);
    QByteArray sentScene;
    QString error;
    if (!PreviewSceneWire::encode(source, 480, 800, {}, &sentScene, &error)) return false;
    if (!sender.sendScene(sentScene, 99)) return false;
    receive();
    PreviewSceneFrame decoded;
    QVector<quint64> tokens;
    int width = 0, height = 0;
    return !failed && scene == sentScene && receiver.receivedSceneSurfaceEpoch() == 99 &&
        PreviewSceneWire::decode(scene, &decoded, &width, &height, &tokens, &error) &&
        width == 480 && height == 800 && decoded.size() == 1 &&
        decoded[0].type == command.type && decoded[0].rect == command.rect &&
        decoded[0].text == command.text;
}

static bool testSceneBackpressure()
{
    QTemporaryDir directory;
    QLocalServer server;
    if (!directory.isValid() || !server.listen(directory.path() + QStringLiteral("/channel")))
        return false;
    QLocalSocket socket;
    socket.connectToServer(server.fullServerName());
    if (!socket.waitForConnected(1000) || !server.waitForNewConnection(1000))
        return false;
    EmbeddedChannel sender;
    sender.attach(&socket);
    QString failure;
    QObject::connect(&sender, &EmbeddedChannel::failed, [&](const QString &reason) { failure = reason; });
    const QByteArray scene(17 * 1024 * 1024, 's');
    return sender.sendScene(scene) && !sender.sendScene(scene) &&
        !failure.isEmpty() && !sender.connected();
}

static bool testMultitouch()
{
    struct Touch { int phase, pointer; QPointF position; };
    struct Wheel { QPointF position; float vertical, horizontal; int meta; };
    struct Hover { bool leaving; QPointF position; int meta; };
    class Player : public PreviewPlayer {
    public:
        Player() : PreviewPlayer(QStringLiteral("."), QStringLiteral(".")), image(400, 800, QImage::Format_RGB32) {}
        bool usesGpuSurface() const override { return false; }
        QImage frame() const override { return image; }
        bool touch(int phase, float x, float y, int pointer = 1) override
        {
            touches.push_back(Touch{phase, pointer, QPointF(x, y)});
            return true;
        }
        void setViewport(qreal, qreal, qreal, int = -1) override {}
        bool scroll(float x, float y, float vertical, float horizontal, int meta) override
        {
            if (!nativeWheel) return false;
            wheels.push_back(Wheel{QPointF(x, y), vertical, horizontal, meta});
            return true;
        }
        bool hover(bool leaving, float x, float y, int meta) override
        {
            hovers.push_back(Hover{leaving, QPointF(x, y), meta});
            return true;
        }
        QImage image;
        std::vector<Touch> touches;
        std::vector<Wheel> wheels;
        std::vector<Hover> hovers;
        bool nativeWheel = false;
    } player;
    class Surface : public PreviewSurface {
    public:
        using PreviewSurface::touchEvent;
        using PreviewSurface::touchUngrabEvent;
        using PreviewSurface::mousePressEvent;
        using PreviewSurface::mouseReleaseEvent;
        using PreviewSurface::wheelEvent;
        using PreviewSurface::hoverMoveEvent;
        using PreviewSurface::hoverLeaveEvent;
    };
    QQuickRenderControl renderControl;
    QQuickWindow window(&renderControl);
    Surface surface;
    QTouchDevice device;
    device.setType(QTouchDevice::TouchScreen);
    device.setCapabilities(QTouchDevice::Position);
    const auto point = [](int id, Qt::TouchPointState state, qreal x, qreal y) {
        QTouchEvent::TouchPoint p(id);
        p.setState(state);
        p.setPos(QPointF(x, y));
        p.setScenePos(QPointF(x, y));
        p.setScreenPos(QPointF(x, y));
        return p;
    };
    bool windowDelivery = false;
    QMap<int, QPointF> starts, lastPositions;
    ulong timestamp = 0;
    const auto send = [&](QEvent::Type type, QList<QTouchEvent::TouchPoint> points) {
        Qt::TouchPointStates states;
        for (auto &p : points) {
            if (p.state() == Qt::TouchPointPressed) starts[p.id()] = lastPositions[p.id()] = p.pos();
            p.setStartPos(starts.value(p.id()));
            p.setStartScenePos(starts.value(p.id()));
            p.setStartScreenPos(starts.value(p.id()));
            p.setLastPos(lastPositions.value(p.id()));
            p.setLastScenePos(lastPositions.value(p.id()));
            p.setLastScreenPos(lastPositions.value(p.id()));
            if (windowDelivery) {
                p.setScenePos(surface.mapToScene(p.pos()));
                p.setStartScenePos(surface.mapToScene(starts.value(p.id())));
                p.setLastScenePos(surface.mapToScene(lastPositions.value(p.id())));
                p.setScreenPos(window.mapToGlobal(p.scenePos().toPoint()));
                p.setStartScreenPos(window.mapToGlobal(p.startScenePos().toPoint()));
                p.setLastScreenPos(window.mapToGlobal(p.lastScenePos().toPoint()));
            }
            lastPositions[p.id()] = p.pos();
            states |= p.state();
        }
        QTouchEvent event(type, &device, Qt::NoModifier, states, points);
        event.setTimestamp(timestamp += 20);
        if (windowDelivery) {
            QCoreApplication::sendEvent(&window, &event);
            renderControl.polishItems();
        }
        else surface.touchEvent(&event);
        return event.isAccepted();
    };
    surface.setWidth(200);
    surface.setHeight(400);
    surface.setPlayer(&player);
    if (!send(QEvent::TouchBegin, {point(42, Qt::TouchPointPressed, 60, 80)})) return false;
    if (!send(QEvent::TouchUpdate, {point(42, Qt::TouchPointStationary, 60, 80),
                                  point(99, Qt::TouchPointPressed, 140, 80)})) return false;
    if (player.touches.size() != 2 || player.touches[0].phase != 0 || player.touches[1].phase != 0 ||
        player.touches[0].pointer == player.touches[1].pointer ||
        player.touches[0].position != QPointF(120, 160) ||
        player.touches[1].position != QPointF(280, 160) || !surface.keepTouchGrab()) return false;
    const int first = player.touches[0].pointer, second = player.touches[1].pointer;
    send(QEvent::TouchUpdate, {point(99, Qt::TouchPointMoved, 160, 80), point(42, Qt::TouchPointMoved, 40, 80)});
    if (player.touches.size() != 4 || player.touches[2].phase != 1 || player.touches[3].phase != 1 ||
        player.touches[2].pointer != second || player.touches[3].pointer != first ||
        player.touches[2].position != QPointF(320, 160) ||
        player.touches[3].position != QPointF(80, 160)) return false;
    send(QEvent::TouchUpdate, {point(99, Qt::TouchPointReleased, 160, 80), point(42, Qt::TouchPointStationary, 40, 80)});
    if (player.touches.size() != 5 || player.touches.back().phase != 2 ||
        player.touches.back().pointer != second) return false;
    send(QEvent::TouchEnd, {point(42, Qt::TouchPointReleased, 40, 80)});
    if (player.touches.back().phase != 2 || player.touches.back().pointer != first || surface.keepTouchGrab()) return false;

    // Wide surface with a portrait frame: both fingers use the letterboxed image coordinates.
    player.touches.clear();
    surface.setWidth(400);
    surface.setHeight(200);
    send(QEvent::TouchBegin, {point(5, Qt::TouchPointPressed, 175, 50), point(6, Qt::TouchPointPressed, 225, 150)});
    if (player.touches.size() != 2 || player.touches[0].position != QPointF(100, 200) ||
        player.touches[1].position != QPointF(300, 600)) return false;
    send(QEvent::TouchCancel, {});
    if (player.touches.size() != 3 || player.touches.back().phase != 3 || surface.keepTouchGrab()) return false;
    send(QEvent::TouchUpdate, {point(6, Qt::TouchPointMoved, 225, 160)});
    if (player.touches.size() != 3) return false;

    player.image = QImage(800, 400, QImage::Format_RGB32);
    player.touches.clear();
    send(QEvent::TouchBegin, {point(5, Qt::TouchPointPressed, 100, 50), point(6, Qt::TouchPointPressed, 300, 150)});
    if (player.touches.size() != 2 || player.touches[0].position != QPointF(200, 100) ||
        player.touches[1].position != QPointF(600, 300)) return false;
    surface.setWidth(420);
    if (player.touches.size() != 3 || player.touches.back().phase != 3) return false;
    surface.setWidth(400);

    player.touches.clear();
    send(QEvent::TouchBegin, {point(11, Qt::TouchPointPressed, 5, 50)});
    if (surface.keepTouchGrab()) return false;
    surface.touchUngrabEvent();
    if (player.touches.size() != 2 || player.touches.back().phase != 3) return false;
    player.touches.clear();
    send(QEvent::TouchBegin, {point(11, Qt::TouchPointPressed, 100, 50)});
    player.image = QImage();
    surface.touchUngrabEvent();
    if (player.touches.size() != 2 || player.touches.back().phase != 3) return false;
    player.image = QImage(800, 400, QImage::Format_RGB32);
    player.touches.clear();
    QMouseEvent synthetic(QEvent::MouseButtonPress, QPointF(100, 50), QPointF(100, 50), QPointF(100, 50),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier, Qt::MouseEventSynthesizedByQt);
    surface.mousePressEvent(&synthetic);
    if (!player.touches.empty()) return false;
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(100, 50), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(100, 50), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    surface.mousePressEvent(&press);
    surface.mouseReleaseEvent(&release);
    if (player.touches.size() != 2 || player.touches[0].phase != 0 || player.touches[1].phase != 2 ||
        player.touches[0].pointer != 1) return false;
    player.touches.clear();
    send(QEvent::TouchBegin, {point(1, Qt::TouchPointPressed, 100, 50)});
    surface.setBackPreview(true);
    if (player.touches.size() != 2 || player.touches.back().phase != 3) return false;
    player.touches.clear();
    send(QEvent::TouchBegin, {point(1, Qt::TouchPointPressed, 100, 50)});
    if (!player.touches.empty()) return false;
    surface.setBackPreview(false);
    QWheelEvent wheel(QPointF(100, 50), 120, Qt::NoButton, Qt::NoModifier);
    surface.wheelEvent(&wheel);
    if (player.touches.size() != 1 || player.touches[0].phase != 0) return false;
    send(QEvent::TouchBegin, {point(20, Qt::TouchPointPressed, 100, 50)});
    if (player.touches.size() != 3 || player.touches[1].phase != 3 ||
        player.touches[2].phase != 0) return false;
    QWheelEvent duringTouch(QPointF(100, 50), 120, Qt::NoButton, Qt::NoModifier);
    surface.wheelEvent(&duringTouch);
    if (duringTouch.isAccepted() || player.touches.size() != 3) return false;
    send(QEvent::TouchEnd, {point(20, Qt::TouchPointReleased, 100, 50)});
    if (player.touches.size() != 4 || player.touches.back().phase != 2) return false;
    player.touches.clear();
    player.nativeWheel = true;
    const auto mouseWheel = [&](QPointF local) {
        QWheelEvent event(local, local, QPoint(10, -20), QPoint(), 0, Qt::Vertical,
                          Qt::NoButton, Qt::ShiftModifier | Qt::ControlModifier);
        surface.wheelEvent(&event);
        return event.isAccepted();
    };
    surface.setWidth(400);
    surface.setHeight(200);
    player.image = QImage(800, 200, QImage::Format_RGB32);
    if (mouseWheel(QPointF(90, 30)) || !mouseWheel(QPointF(90, 90))) return false;
    surface.setWidth(200);
    surface.setHeight(400);
    player.image = QImage(200, 800, QImage::Format_RGB32);
    if (mouseWheel(QPointF(30, 90)) || !mouseWheel(QPointF(90, 90))) return false;
    if (!player.touches.empty() || player.wheels.size() != 2 ||
        player.wheels[0].position != QPointF(180, 80) ||
        player.wheels[1].position != QPointF(80, 180) ||
        player.wheels[1].vertical != -0.5f || player.wheels[1].horizontal != 0.25f ||
        player.wheels[1].meta != (MEGLER_META_SHIFT | MEGLER_META_CTRL)) return false;
    surface.setWidth(400);
    surface.setHeight(200);
    player.image = QImage(800, 400, QImage::Format_RGB32);
    window.setGeometry(0, 0, 400, 200);
    surface.setParentItem(window.contentItem());
    window.contentItem()->setVisible(true);
    windowDelivery = true;
    const auto mouseMove = [&](QPointF p, Qt::MouseEventSource source) {
        QMouseEvent move(QEvent::MouseMove, p, p, p, Qt::NoButton, Qt::NoButton, Qt::AltModifier, source);
        QCoreApplication::sendEvent(&window, &move);
    };
    mouseMove(QPointF(90, 90), Qt::MouseEventSynthesizedByQt);
    if (!player.hovers.empty() || !player.touches.empty()) return false;
    mouseMove(QPointF(100, 50), Qt::MouseEventNotSynthesized);
    if (player.hovers.empty() || player.hovers.back().leaving ||
        player.hovers.back().position != QPointF(200, 100) || player.hovers.back().meta != MEGLER_META_ALT ||
        !player.touches.empty()) return false;
    surface.setWidth(420);
    if (!player.hovers.back().leaving || player.hovers.back().position != QPointF(200, 100)) return false;
    surface.setWidth(400);
    player.image = QImage(800, 200, QImage::Format_RGB32);
    const auto hover = [&](QPointF p) {
        QHoverEvent event(QEvent::HoverMove, p, p, Qt::AltModifier);
        surface.hoverMoveEvent(&event);
        return event.isAccepted();
    };
    if (hover(QPointF(90, 30)) || !hover(QPointF(90, 90)) || player.hovers.back().position != QPointF(180, 80))
        return false;
    if (hover(QPointF(90, 30)) || !player.hovers.back().leaving) return false;
    player.image = QImage(800, 400, QImage::Format_RGB32);
    if (!hover(QPointF(90, 90))) return false;
    send(QEvent::TouchBegin, {point(20, Qt::TouchPointPressed, 100, 50),
                             point(30, Qt::TouchPointPressed, 300, 150)});
    if (!player.hovers.back().leaving || hover(QPointF(90, 90))) return false;
    if (player.touches.size() != 2 || player.touches[0].pointer == player.touches[1].pointer) {
        std::fprintf(stderr, "Qt TouchBegin delivered %zu contacts\n", player.touches.size());
        return false;
    }
    send(QEvent::TouchUpdate, {point(20, Qt::TouchPointMoved, 80, 50),
                              point(30, Qt::TouchPointMoved, 320, 150)});
    send(QEvent::TouchEnd, {point(20, Qt::TouchPointReleased, 80, 50),
                           point(30, Qt::TouchPointReleased, 320, 150)});
    if (player.touches.size() != 6 || player.touches[2].phase != 1 || player.touches[3].phase != 1 ||
        player.touches[4].phase != 2 || player.touches[5].phase != 2) {
        std::fprintf(stderr, "Qt TouchEnd count %zu\n", player.touches.size());
        return false;
    }
    send(QEvent::TouchBegin, {point(20, Qt::TouchPointPressed, 100, 50),
                             point(30, Qt::TouchPointPressed, 300, 150)});
    send(QEvent::TouchCancel, {});
    if (player.touches.size() != 9 || player.touches.back().phase != 3) {
        std::fprintf(stderr, "Qt TouchCancel count %zu\n", player.touches.size());
        return false;
    }
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData(
        "import QtQuick 2.2\nimport Sailfish.Silica 1.0\n"
        "PageStack { id: nav; width: 400; height: 200;"
        " Component { id: page; Page { forwardNavigation: true } }"
        " Component.onCompleted: { push(page, {}, PageStackAction.Immediate);"
        " push(page, {}, PageStackAction.Immediate) } }", QUrl());
    QScopedPointer<QObject> navigation(component.create());
    auto *navigationItem = qobject_cast<QQuickItem *>(navigation.data());
    if (!navigationItem) {
        std::fprintf(stderr, "Cannot create SDK navigation filter: %s\n", qPrintable(component.errorString()));
        return false;
    }
    navigationItem->setParentItem(window.contentItem());
    auto *pageItem = qobject_cast<QQuickItem *>(navigation->property("currentPage").value<QObject *>());
    if (!pageItem) return false;
    surface.setParentItem(pageItem);
    window.show();
    window.requestActivate();
    QCoreApplication::processEvents();
    for (const QSize size : {QSize(200, 400), QSize(400, 200)}) {
        window.setGeometry(0, 0, size.width(), size.height());
        navigationItem->setWidth(size.width());
        navigationItem->setHeight(size.height());
        surface.setWidth(size.width());
        surface.setHeight(size.height());
        QCoreApplication::processEvents();
        player.image = QImage(size * 2, QImage::Format_RGB32);
        player.touches.clear();
        send(QEvent::TouchBegin, {point(20, Qt::TouchPointPressed, size.width() / 2, 50)});
        send(QEvent::TouchUpdate, {point(20, Qt::TouchPointMoved, size.width() * 3 / 4, 50)});
        send(QEvent::TouchUpdate, {point(20, Qt::TouchPointMoved, size.width() - 2, 50)});
        const qreal centerDrag = qMax(qAbs(navigation->property("_rightFlickDifference").toReal()),
                                     qAbs(navigation->property("_leftFlickDifference").toReal()));
        send(QEvent::TouchEnd, {point(20, Qt::TouchPointReleased, size.width() - 2, 50)});
        if (centerDrag != 0 || player.touches.size() != 4) {
            std::fprintf(stderr, "SDK navigation moved on central touch: drag %g, contacts %zu\n",
                         double(centerDrag), player.touches.size());
            return false;
        }
        player.touches.clear();
        send(QEvent::TouchBegin, {point(20, Qt::TouchPointPressed, size.width() / 3, 50),
                                 point(30, Qt::TouchPointPressed, size.width() * 2 / 3, 50)});
        send(QEvent::TouchUpdate, {point(20, Qt::TouchPointMoved, size.width() / 3 - 10, 50),
                                  point(30, Qt::TouchPointMoved, size.width() * 2 / 3 + 10, 50)});
        send(QEvent::TouchEnd, {point(20, Qt::TouchPointReleased, size.width() / 3 - 10, 50),
                               point(30, Qt::TouchPointReleased, size.width() * 2 / 3 + 10, 50)});
        if (player.touches.size() != 6 || player.touches[0].pointer == player.touches[1].pointer) return false;
        for (const Touch &touch : player.touches) if (touch.phase == 3) return false;
        if (window.mouseGrabberItem() == &surface || surface.keepMouseGrab() || surface.keepTouchGrab()) return false;
        player.touches.clear();
        send(QEvent::TouchBegin, {point(20, Qt::TouchPointPressed, 2, 50)});
        send(QEvent::TouchUpdate, {point(20, Qt::TouchPointMoved, size.width() / 2, 50)});
        send(QEvent::TouchUpdate, {point(20, Qt::TouchPointMoved, size.width() - 2, 50)});
        const bool navigationGrabbed = window.mouseGrabberItem() == navigationItem;
        const bool androidCancelled = !player.touches.empty() && player.touches.back().phase == 3;
        send(QEvent::TouchEnd, {point(20, Qt::TouchPointReleased, size.width() - 2, 50)});
        if (!navigationGrabbed || !androidCancelled) {
            std::fprintf(stderr, "SDK edge interception: native grab %d, Android cancel %d, contacts %zu\n",
                         int(navigationGrabbed), int(androidCancelled), player.touches.size());
            return false;
        }
        player.touches.clear();
        send(QEvent::TouchBegin, {point(20, Qt::TouchPointPressed, size.width() - 2, 50)});
        send(QEvent::TouchUpdate, {point(20, Qt::TouchPointMoved, size.width() / 2, 50)});
        send(QEvent::TouchUpdate, {point(20, Qt::TouchPointMoved, 2, 50)});
        const bool rightGrabbed = window.mouseGrabberItem() == navigationItem;
        const bool rightCancelled = !player.touches.empty() && player.touches.back().phase == 3;
        send(QEvent::TouchEnd, {point(20, Qt::TouchPointReleased, 2, 50)});
        if (!rightGrabbed || !rightCancelled) {
            std::fprintf(stderr, "SDK right-edge interception failed\n");
            return false;
        }
    }
    surface.setParentItem(window.contentItem());
    const auto hoverCount = player.hovers.size();
    {
        Surface disappearing;
        disappearing.setWidth(400);
        disappearing.setHeight(200);
        disappearing.setPlayer(&player);
        disappearing.setParentItem(window.contentItem());
        QHoverEvent move(QEvent::HoverMove, QPointF(100, 50), QPointF(100, 50), Qt::NoModifier);
        disappearing.hoverMoveEvent(&move);
        if (!move.isAccepted()) return false;
    }
    if (player.hovers.size() != hoverCount + 2 || !player.hovers.back().leaving) return false;
    return true;
}

#ifdef MG_EXPERIMENTAL_GPU_CANVAS
struct TestCanvas {
    void *pixels;
    int width;
    int height;
    int stride;
};
static std::vector<unsigned int> testPixels;
static void *testCanvas = nullptr;

static void *MEGLER_CB cpuCanvasNew(void *, void *pixels, int width, int height, int stride)
{
    return new TestCanvas{pixels, width, height, stride};
}

static void MEGLER_CB cpuCanvasFree(void *, void *canvas)
{
    delete static_cast<TestCanvas *>(canvas);
}

static void MEGLER_CB cpuDrawColor(void *, void *canvas, uint32_t color, int)
{
    TestCanvas *target = static_cast<TestCanvas *>(canvas);
    for (int y = 0; y < target->height; ++y) {
        QRgb *row = reinterpret_cast<QRgb *>(static_cast<char *>(target->pixels) + y * target->stride);
        for (int x = 0; x < target->width; ++x)
            row[x] = color;
    }
}

extern "C" const megler_gfx_host *mg_gfx_standin()
{
    static megler_gfx_host host = {};
    host.canvas_new = cpuCanvasNew;
    host.canvas_free = cpuCanvasFree;
    host.draw_color = cpuDrawColor;
    return &host;
}

extern "C" bool mg_egl_set_native_display(void *) { return true; }
extern "C" uint64_t mg_egl_presented_surface_sequence() { return 0; }
extern "C" bool mg_java_gfx_retains_thread_context(void) { return false; }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
extern "C" bool mg_java_gfx_defer_frame_end(void (MEGLER_CB *)(void *), void *) { return false; }
extern "C" bool mg_java_media_video_draw_active(void) { return false; }
extern "C" void mg_java_gfx_take_scene_record_timing(uint64_t *nanos, uint64_t *count)
{
    *nanos = 0;
    *count = 0;
}
extern "C" uint64_t mg_time_monotonic_ns(void)
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}
#endif

static bool drawTestFrame(uint32_t color)
{
    config.gfx.draw_color(config.gfx.user, testCanvas, color, MEGLER_GFX_BLEND_SRC);
    if (config.gfx.present && config.gfx.present(config.gfx.user, testCanvas, 0, 0, config.width, config.height))
        return true;
    if (config.gfx.flush)
        config.gfx.flush(config.gfx.user, testCanvas);
    config.window.present_pixels(config.window.user, testPixels.data(), config.width, config.height, config.width * 4);
    return false;
}
#endif
extern "C" bool megler_init(const megler_config *) { return true; }
extern "C" bool mg_apk_read_info(const char *, mg_apk_info *info)
{
    *info = {};
    std::strcpy(info->package, "org.example.test");
    return true;
}
extern "C" void mg_apk_info_free(mg_apk_info *) {}
extern "C" bool mg_apk_gms_name(const char *) { return false; }
extern "C" bool mg_apk_is_microg(const char *) { return false; }
extern "C" bool mg_java_set_shared_microg_client(int, int, int, const char *) { return false; }
extern "C" void mg_java_close_shared_microg_client() {}
extern "C" bool megler_apk_describe_activities(const char *, const char *, const char *) { return false; }
extern "C" bool megler_background_work_active() { return false; }
extern "C" uint64_t megler_store_idle_snapshot() { return 0; }
extern "C" bool megler_store_idle_commit(uint64_t snapshot) { return snapshot == 0; }
extern "C" void megler_store_enable_notification_tracking() {}
extern "C" void megler_key_event(int, bool, int, int, int) {}
bool StandaloneApkExport::hasPendingRequests() { return false; }
extern "C" void megler_set_paused(bool paused)
{
    if (gestureIpcMode) output(paused ? "window-paused" : "window-resumed");
}
extern "C" bool megler_set_camera_storage_alias(const char *, bool) { return true; }
extern "C" bool megler_set_camera_capture_host(const megler_camera_capture_host *) { return true; }
extern "C" void megler_nfc_set_host(const megler_nfc_host *) {}
extern "C" bool megler_set_back_navigation_root_observer(void *, megler_back_navigation_root_observer) { return true; }
extern "C" bool megler_set_activity_frame_observer(void *user, megler_activity_frame_observer observer)
{
    historyObserverUser = user;
    historyObserver = observer;
    return true;
}
extern "C" bool megler_set_background_observer(void *user, megler_background_observer observer)
{
    if (backgroundObserver && backgroundObserverUser != user) return false;
    backgroundObserverUser = observer ? user : nullptr;
    backgroundObserver = observer;
    return true;
}
extern "C" int megler_current_activity_frame() { return historyGeneration.load(); }
extern "C" void mg_java_media_set_checked_drain(bool (MEGLER_CB *)(void *, void *)) {}
extern "C" void mg_java_media_set_host(const megler_codec_host *) {}
int takeSharedMicrogStream(QDBusUnixFileDescriptor *, QString *error)
{
    if (error) *error = QStringLiteral("Shared microG is not available in this test");
    return -1;
}
extern "C" void megler_set_locale(const char *) {}
extern "C" void megler_set_native_ui(bool) {}
extern "C" void megler_set_diagnostic_capture_query(megler_diagnostic_capture_fn) {}
extern "C" void megler_set_theme(uint32_t, bool) {}
extern "C" bool megler_run(const megler_run_config *run)
{
    config = *run;
    if (historyIpcMode) {
        output("history-ready");
        return true;
    }
    if (run->rotation == 1) output("initialRotation1");
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    testPixels.resize(size_t(run->width) * run->height);
    testCanvas = config.gfx.canvas_new(config.gfx.user, testPixels.data(), run->width, run->height, run->width * 4);
    if (!testCanvas) return false;
    const bool presented = drawTestFrame(0xff010203);
    output(presented ? "gpu" : config.gfx.present ? "gpu-fallback" : "cpu-canvas");
    QTimer::singleShot(150, []() {
        if (testCanvas) drawTestFrame(0xff040506);
    });
#else
    std::vector<unsigned int> pixels(size_t(run->width) * run->height, 0xff010203);
    config.window.present_pixels(config.window.user, pixels.data(), run->width, run->height, run->width * 4);
    QTimer::singleShot(150, []() {
        std::vector<unsigned int> next(size_t(config.width) * config.height, 0xff040506);
        config.window.present_pixels(config.window.user, next.data(), config.width, config.height, config.width * 4);
    });
#endif
    config.keyboard.show(config.keyboard.user, MEGLER_KEYBOARD_EMAIL, 0, MEGLER_ENTER_DONE);
    output("started");
    return true;
}
extern "C" const char *megler_last_error() { return ""; }
extern "C" void megler_touch(int phase, int, float x, float)
{
    if (historyIpcMode && phase == 3) {
        const int action = int(x);
        if (action >= 20 && action <= 22) {
            const unsigned int colors[] = {0xffff0000, 0xff00ff00, 0xff0000ff};
            std::vector<unsigned int> pixels(size_t(config.width) * config.height, colors[action - 20]);
            config.window.present_pixels(config.window.user, pixels.data(), config.width, config.height, config.width * 4);
        } else if (((action >= 1 && action <= 9) || (action >= 30 && action <= 42) || action == 49) && historyObserver) {
            const int transitions[] = {0, MEGLER_FRAME_RESET, MEGLER_FRAME_PUSH, MEGLER_FRAME_PUSH,
                -1, MEGLER_FRAME_PUSH_UNAVAILABLE, -1, MEGLER_FRAME_PUSH, MEGLER_FRAME_PUSH,
                MEGLER_FRAME_RESET};
            const int transition = action <= 9 ? transitions[action]
                : action <= 39 ? MEGLER_FRAME_PUSH : action == 40 ? -7
                : action == 41 ? -1 : action == 42 ? -100 : MEGLER_FRAME_RESET;
            std::thread([action, transition]() {
                const QByteArray start = QStringLiteral("history-start:%1").arg(action).toLatin1();
                output(start.constData());
                historyObserver(historyObserverUser, action, transition);
                historyGeneration.store(action);
                const QByteArray done = QStringLiteral("history-done:%1").arg(action).toLatin1();
                output(done.constData());
            }).detach();
        }
        return;
    }
    if (phase == 0) output("touch");
}
extern "C" void megler_key(int, bool) {}
extern "C" bool megler_mouse_supported() { return false; }
extern "C" void megler_mouse(int, float, float, float) {}
extern "C" bool megler_scroll_supported() { return false; }
extern "C" bool megler_scroll(float, float, float, float, int) { return false; }
extern "C" bool megler_hover_supported() { return false; }
extern "C" bool megler_hover(bool, float, float, int) { return false; }
extern "C" int megler_back(unsigned, unsigned)
{
    if (!gestureIpcMode) return MEGLER_BACK_TAKEN;
    QThread::msleep(100);
    return ++gestureIpcCalls == 1 ? MEGLER_BACK_TAKEN : MEGLER_BACK_LEAVE;
}
extern "C" bool megler_running() { return true; }
static mg_surface testSurface = {};
extern "C" void mg_run_surface(mg_surface *out) { *out = testSurface; }
extern "C" bool mg_run_request_surface_frame() { ++testSurface.seq; return true; }
extern "C" uint64_t mg_java_gfx_presented_surface_sequence() { return 0; }
extern "C" uint64_t mg_java_gl_presented_surface_sequence() { return 0; }
extern "C" void megler_set_surface(int width, int height, int density, int rotation)
{
    if (testSurface.width != width || testSurface.height != height ||
        testSurface.density_dpi != density || testSurface.rotation != rotation) {
        testSurface.width = width;
        testSurface.height = height;
        testSurface.density_dpi = density;
        testSurface.rotation = rotation;
        ++testSurface.seq;
    }
    const QByteArray size = QStringLiteral("surface:%1x%2:%3").arg(width).arg(height).arg(rotation).toLatin1();
    output(size.constData());
    if (rotation == 3) output("rotation3");
}
extern "C" void megler_stop() {
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (testCanvas) {
        config.gfx.canvas_free(config.gfx.user, testCanvas);
        testCanvas = nullptr;
    }
#endif
    output("stopped"); config.on_exit(config.user, 0, "");
}
extern "C" void megler_text_commit(const char *text) { if (QByteArray(text) == "hello") output("text"); }
extern "C" void megler_text_key(int) {}
extern "C" void megler_keyboard_closed() { output("keyboardClosed"); }
static void *uiHostUser;
static megler_ui_request uiHostRequest;
static int uiFailedCount, uiFailedId;
static bool recordNativeTextKinds;
static QStringList nativeTextKinds;
static std::mutex bridgeCookieMutex;
static std::condition_variable bridgeCookieChanged;
static bool bridgeCookieReady = false;
extern "C" bool megler_set_ui_host(void *user, megler_ui_request request)
{
    if (uiHostRequest && uiHostUser != user) return false;
    uiHostUser = request ? user : nullptr;
    uiHostRequest = request;
    return true;
}
extern "C" bool megler_webview_call(const char *request, unsigned, megler_webview_reply reply, void *user)
{
    if (!reply) return false;
    if (QJsonDocument::fromJson(request).object().value(QStringLiteral("nestedCookies")).toBool()) {
        std::unique_lock<std::mutex> lock(bridgeCookieMutex);
        bridgeCookieReady = false;
        if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_WEBVIEW_PROFILE_REQUEST, 82,
                                           "{\"action\":\"getCookie\",\"url\":\"https://example.test/\"}") ||
                !bridgeCookieChanged.wait_for(lock, std::chrono::seconds(2), [] { return bridgeCookieReady; }))
            return false;
    }
    const QByteArray response = strlen(request) > 65536
            ? QJsonDocument(QJsonObject{{QStringLiteral("ok"), true},
                                       {QStringLiteral("value"), QString::fromUtf8(request)}}).toJson(QJsonDocument::Compact)
            : QByteArray("{\"ok\":true,\"value\":\"roundtrip\"}");
    reply(user, response.constData());
    return true;
}
extern "C" bool megler_webview_profile_result(int id, const char *reply)
{
    if (!id) return true;
    if (id == 82 && reply && QJsonDocument::fromJson(reply).object().value(QStringLiteral("value")).toString() == QLatin1String("sid=one")) {
        std::lock_guard<std::mutex> lock(bridgeCookieMutex);
        bridgeCookieReady = true;
        bridgeCookieChanged.notify_all();
        return true;
    }
    if (id != 81 || !reply || QJsonDocument::fromJson(reply).object().value(QStringLiteral("value")).toString() != QLatin1String("sid=one"))
        return false;
    output("native-cookie-profile");
    if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_WEBVIEW_OPEN, 81, "{\"userAgent\":\"Android test\"}") ||
            !uiHostRequest(uiHostUser, MEGLER_UI_WEBVIEW_UPDATE, 81, "{\"action\":\"readProfile\"}"))
        QCoreApplication::exit(1);
    return true;
}
void requestGlobalCefCookies(const QJsonObject &, const std::function<void(const QJsonObject &)> &completion)
{
    completion(QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("value"), QStringLiteral("sid=one")}});
}

extern "C" bool megler_ui_action(int id, int action, int value)
{
    if (action == MEGLER_UI_WEBVIEW_PROFILE && id == 81 && value == 3) {
        output("native-webview-profile");
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    }
    if (action == MEGLER_UI_FAILED) {
        ++uiFailedCount;
        uiFailedId = id;
    }
    if (id == 77 && action == MEGLER_UI_SELECT && value == 4) {
        static int attempts = 0;
        if (++attempts <= 2) {
            output("native-ui-queue-full");
            return false;
        }
        output("native-ui-selected");
        if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_UPDATE, id, "{\"kind\":\"menu\",\"items\":[]}"))
            output("native-ui-update-failed");
        if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_CLOSE, id, ""))
            output("native-ui-close-failed");
    }
    return true;
}
static const char NativeTextPayload[] = "{\"seq\":1,\"text\":\"line\\n\xd0\x96\xf0\x9f\x98\x80\"}";
extern "C" bool megler_ui_text_action(int id, const char *payload)
{
    if (recordNativeTextKinds && payload)
        nativeTextKinds.append(QJsonDocument::fromJson(payload).object().value(QStringLiteral("kind")).toString());
    if (id != 77) return true;
    if (!payload || std::strcmp(payload, NativeTextPayload)) {
        output("native-text-payload-mismatch");
        return true;
    }
    static int attempts = 0;
    if (++attempts <= 2) { output("native-text-queue-full"); return false; }
    output("native-text-received");
    return true;
}
extern "C" void megler_keyboard_height(int) {}
static AuroraPickerHost *testPicker = nullptr;
static QByteArray testFolder;
static void issuePickerRequest(unsigned id)
{
    megler_pick_request request = {};
    request.id = id;
    request.kind = id < 44 ? MEGLER_PICK_FILES : MEGLER_PICK_PHOTO;
    request.multiple = id == 43;
    request.folder = testFolder.constData();
    request.types = "text/plain";
    if (!testPicker->host().pick(testPicker->host().user, &request)) output("pickerFailed");
}

extern "C" void megler_pick_done(unsigned id, int status, int count, const char *const *names)
{
    if (id == 42 && status == MEGLER_PICK_OK && count == 1 && names && QByteArray(names[0]) == "picked.txt")
        output("picked");
    else if (id == 43 && status == MEGLER_PICK_OK && count == 2 && names &&
             QByteArray(names[0]) == "1_picked.txt" && QByteArray(names[1]) == "2_picked.txt")
        output("pickedMultiple");
    else if (id == 44 && status == MEGLER_PICK_OK && count == 1 && names && QByteArray(names[0]) == "photo.jpg")
        output("pickedPhoto");
    else if (id == 45 && status == MEGLER_PICK_CANCELED && count == 0)
        output("photoCanceled");
    else { output("pickerBadReply"); return; }
    if (id < 45) QTimer::singleShot(0, [id]() { issuePickerRequest(id + 1); });
}
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
megler_gfx_host previewGraphics() { return *mg_gfx_standin(); }
megler_gfx_host previewGraphics(PreviewGpuCanvasHost *gpu) {
    megler_gfx_host host = previewGraphics();
    gpu->install(&host);
    return host;
}
#else
megler_gfx_host previewGraphics() { return {}; }
#endif
megler_camera_host auroraCameraHost() { return {}; }
megler_microphone_host auroraMicrophoneHost() { return {}; }
void auroraMicrophoneStop() {}
void previewInstallThemeIcons() {}
megler_camera_capture_host auroraCameraCaptureHost() { return {}; }
megler_bluetooth_host auroraBluetoothHost() { return {}; }
megler_nfc_host auroraNfcHost() { return {}; }
megler_wifi_host auroraWifiHost() { return {}; }
megler_sensor_host auroraSensorHost() { return {}; }
megler_location_host auroraLocationHost() { return {}; }
bool auroraLocationSetFixedLocation(double, double, float) { return true; }
void auroraLocationUseDeviceLocation() {}
megler_audio_host AuroraAudioOutput::callbacks() { return {}; }
megler_system_host InstallRequestHost::host() { return {}; }
QString InstallRequestHost::appsDir() const { return {}; }

int main(int argc, char **argv)
{
    nativeWebViewProfileHandler() = requestGlobalCefCookies;
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("EmbeddedPreviewTest"));
    QCoreApplication::setApplicationName(QStringLiteral("EmbeddedPreviewTest"));
    if (argc == 2 && QByteArray(argv[1]) == "--scene-channel-test")
        return testSharedFrames() && testSceneBackpressure() ? 0 : 1;
    if (argc == 3 && QByteArray(argv[1]) == "--download-ipc-child") {
        QLocalSocket socket;
        socket.connectToServer(QString::fromLocal8Bit(argv[2]));
        if (!socket.waitForConnected(5000)) return 1;
        EmbeddedChannel channel;
        channel.attach(&socket);
        const QJsonObject entry{{QStringLiteral("title"), QStringLiteral("Example")},
                                {QStringLiteral("text"), QStringLiteral("Downloading")},
                                {QStringLiteral("max"), 100}, {QStringLiteral("progress"), 25},
                                {QStringLiteral("indeterminate"), false}};
        QTimer::singleShot(200, [&channel, entry]() {
            channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("storeDownloads")},
                                     {QStringLiteral("downloads"), QJsonArray{entry}}});
        });
        QTimer::singleShot(400, [&channel]() {
            channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("storeDownloads")},
                                     {QStringLiteral("downloads"), QJsonArray{}}});
        });
        QTimer::singleShot(700, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (argc == 2 && QByteArray(argv[1]) == "--download-ipc-test") {
        QProcess process;
        EmbeddedPreview preview;
        preview.setCpuFrameTransportOnly();
        preview.setBackLeaveToManager(true);
        QString error;
        if (!preview.listen(&process, &error)) return 1;
        int states = 0;
        bool valid = true;
        QObject::connect(&preview, &EmbeddedPreview::storeDownloadsChanged, [&]() {
            ++states;
            const QVariantList downloads = preview.storeDownloads();
            if (states == 1) {
                valid = downloads.size() == 1 &&
                        downloads.first().toMap().value(QStringLiteral("title")).toString() == QLatin1String("Example") &&
                        downloads.first().toMap().value(QStringLiteral("progress")).toInt() == 25;
            } else if (states == 2) {
                valid = valid && downloads.isEmpty();
            } else valid = false;
        });
        QEventLoop loop;
        QObject::connect(&process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                         &loop, &QEventLoop::quit);
        process.start(QCoreApplication::applicationFilePath(),
                      QStringList() << QStringLiteral("--download-ipc-child") << preview.endpoint());
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
            return 2;
        }
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 &&
                valid && states == 2 ? 0 : 1;
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (argc == 5 && QByteArray(argv[1]) == "--scene-back-ipc-child") {
        class SceneBackPlayer : public PreviewPlayer {
        public:
            SceneBackPlayer(int width, int height)
                : PreviewPlayer(QStringLiteral("."), QStringLiteral(".")), m_width(width), m_height(height) {}
            bool touch(int phase, float x, float, int) override
            {
                if (phase != 3) return false;
                const int action = int(x);
                if (action >= 1 && action <= 3) {
                    const int transitions[] = {0, MEGLER_FRAME_RESET, MEGLER_FRAME_PUSH, -1};
                    std::thread([action, transitions]() {
                        historyObserver(historyObserverUser, action, transitions[action]);
                        historyGeneration.store(action);
                        const QByteArray done = QStringLiteral("scene-history:%1").arg(action).toLatin1();
                        output(done.constData());
                    }).detach();
                } else if (action == 20 || action == 21 || action == 22) {
                    PreviewSceneCommand command;
                    command.identity << 1;
                    command.rect = QRectF(0, 0, m_width, m_height);
                    command.clip = command.rect;
                    command.color = action == 21 ? Qt::blue : Qt::red;
                    const PreviewSceneFrame frame = PreviewSceneFrame() << command;
                    bool queued = false;
                    if (!QMetaObject::invokeMethod(this, "queueNativeTypedSceneFrame", Qt::DirectConnection,
                                                   Q_RETURN_ARG(bool, queued),
                                                   Q_ARG(PreviewSceneFrame, frame),
                                                   Q_ARG(int, m_width), Q_ARG(int, m_height)) || !queued)
                        return false;
                    if (action == 22) {
                        std::thread([]() {
                            historyObserver(historyObserverUser, 2, MEGLER_FRAME_PUSH);
                            historyGeneration.store(2);
                            output("scene-history:2");
                        }).detach();
                        QThread::msleep(100);
                    }
                }
                return true;
            }
        private:
            int m_width;
            int m_height;
        } player(QByteArray(argv[3]).toInt(), QByteArray(argv[4]).toInt());
        player.setCpuPresentationOnly(true);
        player.setViewport(QByteArray(argv[3]).toInt(), QByteArray(argv[4]).toInt(), 1);
        AuroraPickerHost picker;
        EmbeddedPreviewChild bridge(&player, &picker);
        if (!bridge.enableBackFrameHistory()) return 1;
        QObject::connect(&bridge, &EmbeddedPreviewChild::failed, &app, [&app](const QString &reason) {
            std::fprintf(stderr, "%s\n", qPrintable(reason));
            app.exit(3);
        });
        QObject::connect(&bridge, &EmbeddedPreviewChild::gpuChannelConnected, &app, []() {
            output("scene-back-ready");
        });
        QObject::connect(&player, &PreviewPlayer::finished, &app, &QCoreApplication::quit);
        QString error;
        if (!bridge.connectTo(QString::fromLocal8Bit(argv[2]), &error)) return 1;
        QTimer::singleShot(10000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if ((argc == 2 || argc == 3) && QByteArray(argv[1]) == "--scene-back-ipc-test") {
        const bool portrait = argc == 3 && QByteArray(argv[2]) == "--portrait";
        const int width = portrait ? 48 : 96;
        const int height = portrait ? 96 : 48;
        QProcess process;
        EmbeddedPreview preview;
        preview.setNativeUi(true);
        QQuickWindow window;
        window.setGeometry(0, 0, width, height);
        PreviewSceneComposition composition(window.contentItem());
        composition.setSize(QSizeF(width, height));
        preview.attachNativeSceneComposition(&composition);
        PreviewSurface surface(window.contentItem());
        surface.setSize(QSizeF(width, height));
        surface.setPlayer(&preview);
        window.show();
        QString error;
        if (!preview.listen(&process, &error)) return 1;
        preview.setViewport(width, height, 1);
        process.start(QCoreApplication::applicationFilePath(),
                      {QStringLiteral("--scene-back-ipc-child"), preview.endpoint(),
                       QString::number(width), QString::number(height)});
        QByteArray childOutput;
        auto waitFor = [&](const std::function<bool()> &condition) {
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < 3000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                childOutput += process.readAllStandardOutput();
                if (condition()) return true;
                QThread::msleep(5);
            }
            return false;
        };
        auto saw = [&](const char *text) { return childOutput.contains(text); };
        auto send = [&](int action) { return preview.touch(3, action, 0); };
        auto sceneIs = [&](const QColor &color) {
            const PreviewSceneFrame frame = preview.nativeTypedSceneFrame();
            return frame.size() == 1 && frame[0].color == color;
        };
        bool ok = !preview.splashPresented() &&
                  waitFor([&]() { return saw("scene-back-ready"); }) &&
                  send(1) && waitFor([&]() { return saw("scene-history:1"); }) &&
                  send(22) && waitFor([&]() { return saw("scene-history:2"); }) &&
                  sceneIs(Qt::red) && preview.splashPresented() &&
                  preview.hasBackPreview() &&
                  preview.backPreview().size() == QSize(width / 2, height / 2) &&
                  preview.backPreview().pixelColor(width / 4, height / 4) == QColor(Qt::red) &&
                  send(21) && waitFor([&]() { return sceneIs(Qt::blue); });
        if (ok) {
            preview.beginBackFrameWait();
            ok = send(3) && waitFor([&]() { return saw("scene-history:3"); }) &&
                 preview.hasBackPreview() && !preview.hasFrameAfterGestureBack() &&
                 send(20) && waitFor([&]() { return sceneIs(Qt::red) && preview.hasFrameAfterGestureBack(); });
            preview.endGestureFrameWait();
            ok = ok && !preview.hasBackPreview();
        }
        preview.stop();
        waitFor([&]() { return process.state() == QProcess::NotRunning; });
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
            ok = false;
        }
        if (!ok) std::fprintf(stderr, "Embedded scene Back IPC failed:\n%s\n", childOutput.constData());
        return ok ? 0 : 1;
    }
    if (argc == 3 && QByteArray(argv[1]) == "--scene-ipc-child") {
        class ScenePlayer : public PreviewPlayer {
        public:
            ScenePlayer() : PreviewPlayer(QStringLiteral("."), QStringLiteral(".")) {}
            bool touch(int phase, float x, float y, int pointer) override
            {
                if (phase == 0 && qAbs(x - 12) < 0.01 && qAbs(y - 34) < 0.01 && pointer == 1)
                    output("scene-touch");
                return true;
            }
        } player;
        player.setCpuPresentationOnly(true);
        AuroraPickerHost picker;
        EmbeddedPreviewChild bridge(&player, &picker);
        QObject::connect(&bridge, &EmbeddedPreviewChild::failed, &app, [&app](const QString &reason) {
            std::fprintf(stderr, "%s\n", qPrintable(reason));
            app.exit(3);
        });
        QObject::connect(&bridge, &EmbeddedPreviewChild::gpuChannelConnected, &app, [&]() {
            PreviewSceneCommand command;
            command.type = PreviewSceneCommand::Text;
            command.text = QStringLiteral("first");
            command.semanticRole = MEGLER_GFX_SEMANTIC_PANEL_TEXT;
            command.semanticViewId = 41;
            command.semanticOccurrence = 42;
            command.semanticBounds = QRectF(1, 2, 30, 40);
            command.panelRole = MEGLER_GFX_SEMANTIC_TOP_PANEL;
            command.panelViewId = 43;
            command.panelOccurrence = 44;
            player.setNativeTypedSceneFrame(PreviewSceneFrame() << command, 480, 800);
            QTimer::singleShot(500, &app, [&]() {
                PreviewSceneCommand next;
                next.type = PreviewSceneCommand::Text;
                next.text = QStringLiteral("second");
                player.setNativeTypedSceneFrame(PreviewSceneFrame() << next, 800, 480);
            });
        });
        QString error;
        if (!bridge.connectTo(QString::fromLocal8Bit(argv[2]), &error)) return 1;
        QTimer::singleShot(1800, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (argc == 2 && QByteArray(argv[1]) == "--scene-ipc-test") {
        QProcess process;
        EmbeddedPreview preview;
        class SceneSurface : public PreviewSurface {
        public:
            using PreviewSurface::mousePressEvent;
            using PreviewSurface::mouseReleaseEvent;
        } surface;
        surface.setWidth(960);
        surface.setHeight(540);
        surface.setPlayer(&preview);
        QString error;
        QStringList observed;
        bool semanticsPreserved = false;
        bool sceneReleasedBackWait = false;
        int sceneFrames = 0;
        QObject::connect(&preview, &PreviewPlayer::frameChanged, &app, [&]() {
            if (!preview.nativeSceneAvailable()) return;
            ++sceneFrames;
            if (sceneFrames == 1) preview.beginBackFrameWait();
            else if (sceneFrames == 2) sceneReleasedBackWait = preview.hasFrameAfterGestureBack();
        });
        QObject::connect(&preview, &PreviewPlayer::nativeSceneChanged, &app, [&]() {
            const PreviewSceneFrame frame = preview.nativeTypedSceneFrame();
            if (!preview.nativeSceneAvailable() || frame.size() != 1) return;
            observed << frame[0].text;
            if (frame[0].text == QLatin1String("first")) {
                semanticsPreserved = frame[0].semanticRole == MEGLER_GFX_SEMANTIC_PANEL_TEXT &&
                    frame[0].semanticViewId == 41 && frame[0].semanticOccurrence == 42 &&
                    frame[0].semanticBounds == QRectF(1, 2, 30, 40) &&
                    frame[0].panelRole == MEGLER_GFX_SEMANTIC_TOP_PANEL &&
                    frame[0].panelViewId == 43 && frame[0].panelOccurrence == 44;
                const QPointF point(326.1, 22.95);
                QMouseEvent press(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QMouseEvent release(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                surface.mousePressEvent(&press);
                surface.mouseReleaseEvent(&release);
            }
        });
        for (int attempt = 0; attempt < 2; ++attempt) {
            observed.clear();
            semanticsPreserved = false;
            sceneReleasedBackWait = false;
            sceneFrames = 0;
            if (!preview.listen(&process, &error)) return 1;
            QEventLoop loop;
            QObject::connect(&process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                             &loop, &QEventLoop::quit);
            process.start(QCoreApplication::applicationFilePath(),
                          QStringList() << QStringLiteral("--scene-ipc-child") << preview.endpoint());
            QTimer::singleShot(8000, &loop, &QEventLoop::quit);
            loop.exec();
            if (process.state() != QProcess::NotRunning) {
                process.kill();
                process.waitForFinished();
                return 2;
            }
            if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0 ||
                observed != (QStringList() << QStringLiteral("first") << QStringLiteral("second")) ||
                !semanticsPreserved || !sceneReleasedBackWait ||
                !process.readAllStandardOutput().contains("scene-touch") || preview.nativeSceneAvailable())
                return 3;
        }
        return 0;
    }
#endif
    if (argc == 3 && QByteArray(argv[1]) == "--uninstall-instructions-ipc-child") {
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        AuroraPickerHost picker;
        QTemporaryDir results;
        if (!results.isValid() || !QDir().mkpath(results.path() + QStringLiteral("/installs"))) return 1;
        picker.setUninstallContext(results.path(), QString(), QByteArray());
        EmbeddedPreviewChild bridge(&player, &picker);
        QString error;
        if (!bridge.connectTo(QString::fromLocal8Bit(argv[2]), &error)) return 1;
        QTimer::singleShot(500, &picker, [&]() {
            picker.setUiReady(true);
            const megler_system_host host = picker.host();
            if (!host.uninstall_app || !host.uninstall_app(host.user, "org.example.app"))
                app.exit(1);
        });
        QTimer::singleShot(1500, &app, [&]() {
            QFile result(results.path() + QStringLiteral("/installs/org.example.app.uninstall.txt"));
            if (!result.open(QIODevice::ReadOnly) || !result.readAll().endsWith("\tunknown"))
                app.exit(1);
            else app.quit();
        });
        return app.exec();
    }
    if (argc == 2 && QByteArray(argv[1]) == "--uninstall-instructions-ipc-test") {
        QProcess process;
        EmbeddedPreview preview;
        QString error;
        if (!preview.listen(&process, &error)) return 1;
        QString packageName;
        QObject::connect(&preview, &EmbeddedPreview::showUninstallInstructions,
                         [&](const QString &name) {
            packageName = name;
            preview.completeUninstall(name);
        });
        QEventLoop loop;
        QObject::connect(&process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                         &loop, &QEventLoop::quit);
        process.start(QCoreApplication::applicationFilePath(),
                      {QStringLiteral("--uninstall-instructions-ipc-child"), preview.endpoint()});
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished();
            return 1;
        }
        return process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 &&
               packageName == QLatin1String("org.example.app") ? 0 : 1;
    }
    if (argc == 3 && QByteArray(argv[1]) == "--gesture-back-ipc-child") {
        gestureIpcMode = true;
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        player.setCpuPresentationOnly(true);
        AuroraPickerHost picker;
        EmbeddedPreviewChild bridge(&player, &picker);
        if (!bridge.enableBackgroundNotification()) return 1;
        player.setRemoteKeyboard(bridge.keyboardHost());
        QObject::connect(&player, &PreviewPlayer::finished, &app, &QCoreApplication::quit);
        QString error;
        if (!bridge.connectTo(QString::fromLocal8Bit(argv[2]), &error)) return 1;
        QTimer::singleShot(500, []() {
            if (backgroundObserver) {
                backgroundObserver(backgroundObserverUser);
                backgroundObserver(backgroundObserverUser);
            }
        });
        QTimer::singleShot(8000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (argc == 2 && QByteArray(argv[1]) == "--gesture-back-ipc-test") {
        QProcess process;
        EmbeddedPreview preview;
        preview.setCpuFrameTransportOnly();
        preview.setBackLeaveToManager(true);
        QQuickWindow window;
        window.show();
        window.requestActivate();
        app.processEvents();
        if (!window.isActive()) return 1;
        PreviewSurface surface;
        surface.setParentItem(window.contentItem());
        surface.setPlayer(&preview);
        int deactivationRequests = 0;
        QObject::connect(&preview, &PreviewPlayer::windowDeactivationRequested, [&]() { ++deactivationRequests; });
        QString error;
        if (!preview.listen(&process, &error)) return 1;
        preview.setViewport(100, 100, 1);
        preview.setUiReady(true);
        bool started = false, failed = false, done = false;
        int results = 0, managerReturns = 0, backgroundEvents = 0;
        QObject::connect(&preview, &PreviewPlayer::returnToManagerRequested, [&]() { ++managerReturns; });
        QObject::connect(&preview, &PreviewPlayer::frameChanged, [&]() {
            if (started || preview.frame().isNull()) return;
            started = true;
            bool accepted = false;
            if (!QMetaObject::invokeMethod(&preview, "requestGestureBack", Qt::DirectConnection,
                                           Q_RETURN_ARG(bool, accepted)) ||
                !accepted || preview.requestGestureBack()) failed = true;
        });
        QObject::connect(&preview, &PreviewPlayer::gestureBackResult, [&](int result) {
            ++results;
            preview.endGestureFrameWait();
            if (results == 1) {
                if (result != MEGLER_BACK_TAKEN || managerReturns) failed = true;
            } else if (results == 2) {
                if (result != MEGLER_BACK_LEAVE) failed = true;
                preview.returnToManagerAfterBack();
                window.visibilityChanged(QWindow::Minimized);
                window.visibilityChanged(QWindow::Windowed);
                if (!preview.requestGestureBack() || !preview.setStorePageActive(false) ||
                    !preview.setStorePageActive(true)) failed = true;
                QTimer::singleShot(300, [&]() {
                    const QByteArray outputText = process.readAllStandardOutput();
                    if (results != 2 || managerReturns != 2 || backgroundEvents != 1 || deactivationRequests != 2 ||
                        process.state() != QProcess::Running ||
                        !outputText.contains("window-paused\n") || !outputText.contains("window-resumed\n") ||
                        outputText.contains("stopped\n")) failed = true;
                    done = true;
                    preview.stop();
                });
            } else failed = true;
        });
        QObject::connect(&preview, &PreviewPlayer::appBackgrounded, [&]() {
            ++backgroundEvents;
            if (results != 1) failed = true;
            preview.returnToManagerAfterBack();
            window.visibilityChanged(QWindow::Minimized);
            QTimer::singleShot(100, [&]() {
                window.visibilityChanged(QWindow::Windowed);
                if (!preview.requestGestureBack()) failed = true;
            });
        });
        QObject::connect(&process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                         [&](int code, QProcess::ExitStatus status) {
            if (!done || code || status != QProcess::NormalExit) failed = true;
            app.quit();
        });
        process.start(QCoreApplication::applicationFilePath(),
                      {QStringLiteral("--gesture-back-ipc-child"), preview.endpoint()});
        QTimer::singleShot(7000, &app, &QCoreApplication::quit);
        app.exec();
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
            return 1;
        }
        if (failed || !done || results != 2) {
            std::fprintf(stderr, "Embedded gesture Back IPC failed: results=%d manager=%d\n",
                         results, managerReturns);
            return 1;
        }
        return 0;
    }
    if (argc == 3 && QByteArray(argv[1]) == "--back-history-ipc-child") {
        historyIpcMode = true;
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        player.setCpuPresentationOnly(true);
        AuroraPickerHost picker;
        EmbeddedPreviewChild bridge(&player, &picker);
        if (!bridge.enableBackFrameHistory()) return 1;
        QObject::connect(&player, &PreviewPlayer::finished, &app, &QCoreApplication::quit);
        QString error;
        if (!bridge.connectTo(QString::fromLocal8Bit(argv[2]), &error)) return 1;
        QTimer::singleShot(15000, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (argc == 2 && QByteArray(argv[1]) == "--back-history-ipc-test") {
        QProcess process;
        EmbeddedPreview preview;
        preview.setNativeUi(true);
        int frames = 0;
        int historyChanges = 0;
        QObject::connect(&preview, &PreviewPlayer::frameChanged, [&]() { ++frames; });
        QObject::connect(&preview, &PreviewPlayer::backPreviewChanged, [&]() { ++historyChanges; });
        preview.setCpuFrameTransportOnly();
        QString error;
        if (!preview.listen(&process, &error)) return 1;
        preview.setViewport(100, 100, 1);
        preview.setUiReady(true);
        process.start(QCoreApplication::applicationFilePath(),
                      {QStringLiteral("--back-history-ipc-child"), preview.endpoint()});
        QByteArray childOutput;
        auto waitFor = [&](const std::function<bool()> &condition, int milliseconds = 2000) {
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < milliseconds) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                childOutput += process.readAllStandardOutput();
                if (condition()) return true;
                QThread::msleep(5);
            }
            return false;
        };
        auto saw = [&](const char *text) { return childOutput.contains(text); };
        auto send = [&](int action) { return preview.touch(3, action, 0); };
        auto frameIs = [&](const QColor &color) {
            return !preview.frame().isNull() && preview.frame().pixelColor(0, 0) == color;
        };
        auto previousIs = [&](const QColor &color) {
            return preview.hasBackPreview() && preview.backPreview().size() == QSize(100, 100) &&
                   preview.backPreview().pixelColor(0, 0) == color;
        };
        bool ok = waitFor([&]() { return saw("history-ready\n"); }) &&
                  send(1) && waitFor([&]() { return saw("history-done:1\n"); }) &&
                  send(20) && waitFor([&]() { return frameIs(Qt::red); }) &&
                  send(2) && waitFor([&]() { return saw("history-done:2\n") && previousIs(Qt::red); }) &&
                  frames == 1 &&
                  send(21) && waitFor([&]() { return frameIs(Qt::green); }) &&
                  send(3) && waitFor([&]() { return saw("history-done:3\n") && previousIs(Qt::green); }) &&
                  frames == 2 &&
                  send(22) && waitFor([&]() { return frameIs(Qt::blue); });
        if (ok) {
            preview.beginBackFrameWait();
            ok = !preview.hasFrameAfterGestureBack() && send(4) &&
                 waitFor([&]() { return saw("history-done:4\n"); });
            waitFor([]() { return false; }, 150);
            ok = ok && previousIs(Qt::green);
            preview.endGestureFrameWait();
            ok = ok && previousIs(Qt::red) &&
                 send(5) && waitFor([&]() { return saw("history-done:5\n") && !preview.hasBackPreview(); }) &&
                 send(6) && waitFor([&]() { return saw("history-done:6\n") && previousIs(Qt::red); }) &&
                 send(22) && waitFor([&]() { return frameIs(Qt::blue); }) &&
                 send(7) && waitFor([&]() { return saw("history-start:7\n"); });
        }
        if (ok) {
            QThread::msleep(850);
            ok = waitFor([&]() { return saw("history-done:7\n") && !preview.hasBackPreview(); }) &&
                 send(20) && waitFor([&]() { return frameIs(Qt::red); }) &&
                 send(8) && waitFor([&]() { return saw("history-done:8\n") && previousIs(Qt::red); });
        }
        if (ok) {
            int previousChanges = historyChanges;
            ok = send(49) && waitFor([&]() { return saw("history-done:49\n") && historyChanges > previousChanges; });
            for (int i = 0; ok && i < 10; ++i) {
                const int previousFrames = frames;
                previousChanges = historyChanges;
                const QByteArray done = QStringLiteral("history-done:%1\n").arg(30 + i).toLatin1();
                ok = send(20 + i % 3) && waitFor([&]() { return frames > previousFrames; }) &&
                     send(30 + i) && waitFor([&]() { return childOutput.contains(done) && historyChanges > previousChanges; });
            }
            if (ok) {
                previousChanges = historyChanges;
                ok = previousIs(Qt::red) && send(40) &&
                     waitFor([&]() { return saw("history-done:40\n") && historyChanges > previousChanges; }) &&
                     previousIs(Qt::blue);
            }
            if (ok) {
                previousChanges = historyChanges;
                ok = send(41) &&
                     waitFor([&]() { return saw("history-done:41\n") && historyChanges > previousChanges; }) &&
                     !preview.hasBackPreview();
            }
            if (ok) {
                previousChanges = historyChanges;
                ok = send(42) &&
                     waitFor([&]() { return saw("history-done:42\n") && historyChanges > previousChanges; }) &&
                     !preview.hasBackPreview();
            }
        }
        if (ok) {
            preview.setViewport(120, 100, 1, 1);
            ok = !preview.hasBackPreview();
        }
        preview.stop();
        waitFor([&]() { return process.state() == QProcess::NotRunning; }, 2000);
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
            ok = false;
        }
        if (!ok) {
            std::fprintf(stderr, "Embedded Back history IPC failed. Worker output:\n%s\n",
                         childOutput.constData());
            return 1;
        }
        return 0;
    }
    if (argc == 2 && QByteArray(argv[1]) == "--frame-retry-ipc-test") {
        QTemporaryDir directory;
        QLocalServer server;
        QProcess process;
        if (!directory.isValid() || !server.listen(directory.path() + QStringLiteral("/channel")))
            return 1;
        process.start(QCoreApplication::applicationFilePath(),
                      {QStringLiteral("--back-history-ipc-child"), server.fullServerName()});
        if (!process.waitForStarted(1000) || !server.waitForNewConnection(2000)) {
            process.kill();
            process.waitForFinished(1000);
            return 1;
        }
        EmbeddedChannel channel;
        channel.attach(server.nextPendingConnection());
        int frames = 0;
        QImage received;
        QObject::connect(&channel, &EmbeddedChannel::frame, [&](const QImage &frame) {
            ++frames;
            received = frame;
        });
        auto send = [&](const char *type, QJsonObject values = QJsonObject()) {
            values.insert(QStringLiteral("type"), QLatin1String(type));
            return channel.send(values);
        };
        QByteArray childOutput;
        auto waitFor = [&](const std::function<bool()> &condition) {
            QElapsedTimer timer;
            timer.start();
            while (timer.elapsed() < 2000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
                childOutput += process.readAllStandardOutput();
                if (condition()) return true;
                QThread::msleep(5);
            }
            return false;
        };
        auto touch = [&](int action) {
            return send("touch", {{QStringLiteral("phase"), 3}, {QStringLiteral("x"), action},
                                  {QStringLiteral("y"), 0}});
        };
        bool ok = send("viewport", {{QStringLiteral("width"), 100}, {QStringLiteral("height"), 100},
                                    {QStringLiteral("ratio"), 1}}) &&
                  send("uiReady", {{QStringLiteral("ready"), true}}) &&
                  waitFor([&]() { return childOutput.contains("history-ready\n"); }) &&
                  touch(20) && waitFor([&]() { return frames == 1; }) &&
                  received.pixelColor(0, 0) == Qt::red &&
                  send("retryFrameInline") && waitFor([&]() { return frames == 2; }) &&
                  received.pixelColor(0, 0) == Qt::red &&
                  send("frameAck") &&
                  touch(21) && waitFor([&]() { return frames == 3; }) &&
                  received.pixelColor(0, 0) == Qt::green &&
                  send("frameAck");
        send("stop");
        ok = waitFor([&]() { return process.state() == QProcess::NotRunning; }) && ok;
        if (process.state() != QProcess::NotRunning) {
            process.kill();
            process.waitForFinished(1000);
        }
        if (!ok) std::fprintf(stderr, "Embedded frame retry IPC failed:\n%s\n", childOutput.constData());
        return ok ? 0 : 1;
    }
    if (argc == 2 && QByteArray(argv[1]) == "--multitouch-test") {
        if (testMultitouch()) return 0;
        std::fprintf(stderr, "Preview multitouch regression failed.\n");
        return 1;
    }
    if (argc == 3 && QByteArray(argv[1]) == "--touch-ipc-child") {
        class Player : public PreviewPlayer {
        public:
            Player() : PreviewPlayer(QStringLiteral("."), QStringLiteral(".")) {}
            QImage frame() const override { return QImage(100, 100, QImage::Format_RGB32); }
            bool touch(int phase, float x, float y, int pointer = 1) override
            {
                const QByteArray event = QStringLiteral("pointer:%1:%2:%3:%4")
                    .arg(phase).arg(pointer).arg(x).arg(y).toLatin1();
                output(event.constData());
                return true;
            }
            bool scroll(float x, float y, float vertical, float horizontal, int meta) override
            {
                const QByteArray event = QStringLiteral("wheel:%1:%2:%3:%4:%5")
                    .arg(x).arg(y).arg(vertical).arg(horizontal).arg(meta).toLatin1();
                output(event.constData());
                return true;
            }
            bool hover(bool leaving, float x, float y, int meta) override
            {
                const QByteArray event = QStringLiteral("hover:%1:%2:%3:%4")
                    .arg(int(leaving)).arg(x).arg(y).arg(meta).toLatin1();
                output(event.constData());
                return true;
            }
        } player;
        AuroraPickerHost picker;
        EmbeddedPreviewChild bridge(&player, &picker);
        QString error;
        if (!bridge.connectTo(QString::fromLocal8Bit(argv[2]), &error)) return 1;
        QTimer::singleShot(50, &player, [&]() {
            emit player.pointerCapabilitiesChanged(true, true);
            emit player.frameChanged();
        });
        QTimer::singleShot(500, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (argc == 2 && QByteArray(argv[1]) == "--touch-ipc-test") {
        QProcess process;
        EmbeddedPreview preview;
        preview.setCpuFrameTransportOnly();
        preview.setBackLeaveToManager(true);
        QString error;
        if (!preview.listen(&process, &error)) return 1;
        if (preview.scroll(10, 20, -0.5f, 0.25f, MEGLER_META_SHIFT) ||
            preview.hover(false, 10, 20, MEGLER_META_SHIFT)) return 1;
        bool sent = false, failed = false, finished = false;
        QObject::connect(&preview, &EmbeddedPreview::frameChanged, [&]() {
            if (sent || preview.frame().isNull()) return;
            sent = true;
            const bool delivered = preview.touch(0, 10, 20) && preview.touch(0, 30, 40, 7) &&
                preview.touch(1, 50, 60, 7) && preview.touch(2, 50, 60, 7) && preview.touch(3, 10, 20) &&
                preview.scroll(30, 40, -0.5f, 0.25f, MEGLER_META_SHIFT) &&
                preview.scroll(30, 40, 1, 0, 4) &&
                preview.hover(false, 120.5f, 40, MEGLER_META_ALT) &&
                preview.hover(false, 120.5f, 40, 4) &&
                preview.hover(true, 120.5f, 40, MEGLER_META_ALT) &&
                preview.setStorePageActive(false) &&
                !preview.hover(false, 90, 80, 0) &&
                preview.setStorePageActive(true);
            if (!delivered) failed = true;
        });
        QObject::connect(&process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                         [&](int code, QProcess::ExitStatus status) {
            finished = true;
            failed = failed || code != 0 || status != QProcess::NormalExit;
            app.quit();
        });
        process.start(QCoreApplication::applicationFilePath(),
                      {QStringLiteral("--touch-ipc-child"), preview.endpoint()});
        QTimer::singleShot(3000, &app, &QCoreApplication::quit);
        app.exec();
        if (!finished) {
            process.kill();
            process.waitForFinished(1000);
            return 1;
        }
        const QByteArray events = process.readAllStandardOutput();
        if (!sent || failed || !events.contains("pointer:0:1:10:20\n") ||
            !events.contains("pointer:0:7:30:40\n") || !events.contains("pointer:1:7:50:60\n") ||
            !events.contains("pointer:2:7:50:60\n") || !events.contains("pointer:3:1:10:20\n") ||
            !events.contains("wheel:30:40:-0.5:0.25:1\n") || events.count("wheel:") != 1 ||
            !events.contains("hover:0:120.5:40:2\nhover:1:120.5:40:2\n") || events.count("hover:") != 2) {
            std::fprintf(stderr, "Embedded pointer transport failed:\n%s\nWorker stderr:\n%s\n",
                         events.constData(), process.readAllStandardError().constData());
            return 1;
        }
        return 0;
    }
    if (argc == 2 && QByteArray(argv[1]) == "--frame-capture-test")
        return testFrameCaptureRequiresLogging() ? 0 : 1;
    if (argc == 2 && QByteArray(argv[1]) == "--shared-frames-test") {
        if (!testSharedFrames()) {
            std::fprintf(stderr, "Shared CPU preview frame transport failed.\n");
            return 1;
        }
        return 0;
    }
    if (argc == 5 && QByteArray(argv[1]) == "--store-child") {
        const QByteArray mode(argv[2]);
        QFile count(QString::fromLocal8Bit(argv[3]));
        int n = 0;
        if (count.open(QIODevice::ReadOnly)) { n = count.readAll().toInt(); count.close(); }
        if (!count.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 4;
        count.write(QByteArray::number(++n));
        count.close();
        if (mode == "frames" || mode == "teardown-hang" || mode == "teardown-normal") {
            PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
            player.setCpuPresentationOnly(true);
            AuroraPickerHost picker;
            player.setPicker(&picker);
            EmbeddedPreviewChild bridge(&player, &picker);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
            QObject::connect(&bridge, &EmbeddedPreviewChild::gpuChannelConnected, [&]() {
                QFile connected(QString::fromLocal8Bit(argv[3]) + QStringLiteral(".gpu"));
                const QByteArray entry = QByteArray::number(n) + '\n';
                if (!connected.open(QIODevice::WriteOnly | QIODevice::Append) ||
                    connected.write(entry) != entry.size()) app.exit(10);
                output("gpu-connected");
            });
#endif
            player.setRemoteKeyboard(bridge.keyboardHost());
            QString error;
            if (!bridge.connectTo(QString::fromLocal8Bit(argv[4]), &error)) return 8;
            if (mode == "frames") {
                QTimer::singleShot(350, &app, [&]() {
                    if (n == 1 && !mg_store_restart_request("com.aurora.store")) app.exit(9);
                    else app.quit();
                });
            } else {
                QObject::connect(&player, &PreviewPlayer::finished, &app, [&]() {
                    QTimer::singleShot(800, &app, &QCoreApplication::quit);
                });
            }
            const int result = app.exec();
            if (mode != "frames") bridge.notifyShutdownComplete();
            if (mode == "teardown-hang") QThread::sleep(30);
            return result;
        }
        if (mode == "restart" || mode == "hang" || mode == "hang-close" || mode == "hang-cancel-download" ||
                mode == "hang-preview-close" || mode == "stale-watchdog" || mode == "rate" ||
                mode == "requested-crash" || mode == "close" || mode == "other") {
            if ((mode != "restart" && mode != "hang" && mode != "stale-watchdog") || n == 1) {
                const bool accepted = mg_store_restart_request(mode == "other" ? "other.app" : "com.aurora.store");
                if (accepted != !(mode == "other" || (mode == "rate" && n == 4))) return 6;
            }
        }
        if ((mode == "hang" && n == 1) || mode == "hang-close" || mode == "hang-preview-close" ||
            mode == "hang-cancel-download")
            QThread::sleep(30);
        if (mode == "stale-watchdog" && n == 2) QThread::msleep(1500);
        if (mode == "close") QThread::msleep(600);
        if (mode == "crash" || mode == "requested-crash") std::raise(SIGABRT);
        if (mode == "error") return 7;
        return 0;
    }
    if (argc == 2 && QByteArray(argv[1]) == "--supervisor-test") {
        QTemporaryDir directory;
        if (!directory.isValid()) return 1;
        const bool storeGpu = qEnvironmentVariableIntValue("ACL_TEST_STORE_GPU") == 1;
        const QByteArray modes[] = {"restart", "hang", "hang-close", "hang-preview-close", "hang-cancel-download",
                                    "stale-watchdog", "normal", "error", "crash",
                                    "requested-crash", "close", "rate", "other", "frames",
                                    "teardown-hang", "teardown-normal"};
        const int expected[] = {2, 2, 1, 1, 1, 2, 1, 1, 1, 1, 1, 4, 1, 2, 1, 1};
        for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); ++i) {
            const QString countName = directory.path() + QLatin1Char('/') + QString::fromLatin1(modes[i]);
            EmbeddedPreview preview;
#ifdef ACL_TEST_LEGACY_EMBEDDED_GPU
            preview.useLegacyGpuForTest();
#endif
            if (!storeGpu) preview.setCpuFrameTransportOnly();
            preview.setViewport(540, 960, 1);
            preview.setUiReady(true);
            StorePreviewSupervisor supervisor(&preview, QCoreApplication::applicationFilePath(),
                QStringList() << QStringLiteral("--store-child") << QString::fromLatin1(modes[i]) << countName);
            QEventLoop loop;
            bool done = false;
            int processesCreated = 0;
            bool processConfigurationValid = true;
            QObject::connect(&supervisor, &StorePreviewSupervisor::processCreated, &loop,
                             [&](QProcess *process) {
                ++processesCreated;
                processConfigurationValid &= process &&
                        process->processChannelMode() == QProcess::ForwardedChannels;
            });
            int frames = 0;
            bool sawFirstCpuFrame = false;
            bool sawSecondCpuFrame = false;
            bool sawUnexpectedFrame = false;
            qint64 lastFrameKey = 0;
            QObject::connect(&preview, &EmbeddedPreview::frameChanged, &loop, [&]() {
                const QImage frame = preview.frame();
                if (!frame.isNull() && frame.cacheKey() != lastFrameKey) {
                    lastFrameKey = frame.cacheKey();
                    ++frames;
                    sawFirstCpuFrame |= frame.pixel(0, 0) == 0xff010203;
                    sawSecondCpuFrame |= frame.pixel(0, 0) == 0xff040506;
                    sawUnexpectedFrame |= frame.pixel(0, 0) != 0xff010203 && frame.pixel(0, 0) != 0xff040506;
                }
            });
            int code = -1;
            bool crashed = false;
            QObject::connect(&supervisor, &StorePreviewSupervisor::finished, &loop,
                [&](int result, bool failure) { code = result; crashed = failure; done = true; loop.quit(); });
            QString error;
            QElapsedTimer elapsed;
            qint64 stoppedAt = -1;
            qint64 confirmedAt = -1;
            const bool teardown = modes[i].startsWith("teardown-");
            QObject::connect(&preview, &EmbeddedPreview::shutdownComplete, &loop,
                [&]() { confirmedAt = elapsed.elapsed(); });
            if (teardown) {
                QObject::connect(&preview, &EmbeddedPreview::frameChanged, &loop, [&]() {
                    if (stoppedAt >= 0 || preview.frame().isNull()) return;
                    stoppedAt = elapsed.elapsed();
                    supervisor.stop();
                });
            }
            elapsed.start();
            if (!supervisor.start(&error)) { std::fprintf(stderr, "%s\n", qPrintable(error)); return 1; }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
            if (QFileInfo(QFileInfo(preview.endpoint()).dir().filePath(QStringLiteral("gpu"))).exists() != storeGpu ||
                preview.usesGpuSurface() != storeGpu) {
                std::fprintf(stderr, "Store did not configure its requested GPU endpoint\n");
                return 1;
            }
#endif
            if (modes[i] == "close" || modes[i] == "hang-close")
                QTimer::singleShot(200, &supervisor, &StorePreviewSupervisor::stop);
            if (modes[i] == "hang-preview-close")
                QTimer::singleShot(200, &preview, &EmbeddedPreview::close);
            if (modes[i] == "hang-cancel-download")
                QTimer::singleShot(200, &supervisor, &StorePreviewSupervisor::cancelDownload);
            QTimer::singleShot(12000, &loop, &QEventLoop::quit);
            loop.exec();
            const qint64 teardownMs = elapsed.elapsed() - confirmedAt;
            if (teardown && (stoppedAt < 0 || confirmedAt - stoppedAt < 700 ||
                    (modes[i] == "teardown-hang" && (teardownMs < 500 || teardownMs >= 2500)))) {
                std::fprintf(stderr, "%s: stop=%lld confirmation=%lld teardown=%lld ms\n",
                             modes[i].constData(), static_cast<long long>(stoppedAt),
                             static_cast<long long>(confirmedAt), static_cast<long long>(teardownMs));
                return 1;
            }
            if ((modes[i] == "hang" || modes[i] == "hang-cancel-download") &&
                elapsed.elapsed() >= 4000) {
                std::fprintf(stderr, "expected a prompt restart of the unresponsive Store worker\n");
                return 1;
            }
            QFile count(countName);
            if (!count.open(QIODevice::ReadOnly)) return 1;
            const int runs = count.readAll().toInt();
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
            if (modes[i] == "frames" && storeGpu) {
                QFile connected(countName + QStringLiteral(".gpu"));
                if (!connected.open(QIODevice::ReadOnly) || connected.readAll() != "1\n2\n") {
                    std::fprintf(stderr, "Store GPU channel was not reconnected after restart\n");
                    return 1;
                }
            }
#endif
            if (!done || runs != expected[i] || processesCreated != expected[i] || !processConfigurationValid ||
                    (modes[i] == "frames" && (frames < 2 || !sawFirstCpuFrame || !sawSecondCpuFrame || sawUnexpectedFrame)) ||
                    (modes[i] == "error" && code != 7) ||
                    ((modes[i] == "crash" || modes[i] == "requested-crash" ||
                      modes[i] == "hang-close" || modes[i] == "hang-preview-close" || modes[i] == "hang-cancel-download" ||
                      modes[i] == "teardown-hang") != crashed)) {
                std::fprintf(stderr, "supervisor %s: runs=%d code=%d crashed=%d done=%d\n",
                             modes[i].constData(), runs, code, crashed, done);
                return 1;
            }
        }
        {
            EmbeddedPreview preview;
            StorePreviewSupervisor supervisor(&preview, directory.path() + QStringLiteral("/missing-worker"), {});
            QEventLoop loop;
            int finishedCount = 0;
            int exitCode = 0;
            QObject::connect(&supervisor, &StorePreviewSupervisor::finished, &loop,
                [&](int code, bool) { ++finishedCount; exitCode = code; loop.quit(); });
            QString error;
            if (!supervisor.start(&error)) return 1;
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            loop.exec();
            if (finishedCount != 1 || exitCode == 0) {
                std::fprintf(stderr, "missing Store worker did not report failure exactly once\n");
                return 1;
            }
            QProcess replacement;
            if (!preview.listen(&replacement, &error)) {
                std::fprintf(stderr, "Store preview channel was not released after start failure: %s\n",
                             qPrintable(error));
                return 1;
            }
        }
        return 0;
    }
    const bool profileChild = argc == 4 && QByteArray(argv[1]) == "--webview-profile-ipc-child";
    if (profileChild || (argc == 4 && QByteArray(argv[1]) == "--child")) {
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        player.setCpuPresentationOnly(true);
        AuroraPickerHost picker;
        testPicker = &picker;
        testFolder = argv[3];
        player.setPicker(&picker);
        EmbeddedPreviewChild bridge(&player, &picker);
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        QObject::connect(&bridge, &EmbeddedPreviewChild::gpuChannelConnected, []() { output("gpu-connected"); });
#endif
        player.setRemoteKeyboard(bridge.keyboardHost());
        QString error;
        if (!bridge.connectTo(QString::fromLocal8Bit(argv[2]), &error)) return 2;
        QObject::connect(&bridge, &EmbeddedPreviewChild::failed, &app, [&app](const QString &) { app.exit(3); });
        QObject::connect(&player, &PreviewPlayer::finished, &app, &QCoreApplication::quit);
        QTimer::singleShot(200, &player, [&]() {
            if (profileChild) {
                if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_WEBVIEW_PROFILE_REQUEST, 81,
                                                   "{\"action\":\"getCookie\",\"url\":\"https://example.test/\"}"))
                    app.exit(1);
                return;
            }
            issuePickerRequest(42);
            if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_OPEN, 77, "{\"kind\":\"menu\",\"items\":[]}"))
                output("native-ui-open-failed");
            if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_TOAST_OPEN, 78, "{\"text\":\"hello\"}")
                    || !uiHostRequest(uiHostUser, MEGLER_UI_TOAST_CLOSE, 78, ""))
                output("native-toast-failed");
            if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_OPEN, 79, "{\"title\":\"AppBar\"}")
                    || !uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_UPDATE, 79, "{\"title\":\"Updated\"}")
                    || !uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_CLOSE, 79, ""))
                output("native-appbar-failed");
        });
        return app.exec();
    }

    const bool profileRoundtrip = argc == 2 && QByteArray(argv[1]) == "--webview-profile-ipc-test";
    if (profileRoundtrip || (argc == 2 && QByteArray(argv[1]) == "--native-ui-death-test")) {
        QTemporaryDir directory;
        if (!directory.isValid()) return 1;
        EmbeddedPreview preview;
        preview.setCpuFrameTransportOnly();
        QProcess process;
        bool opened = false, lost = false, cookiesBeforeView = false, largeCall = false, nestedCookies = false;
        QString bridgeReply;
        QObject::connect(&preview, &EmbeddedPreview::nativeUiRequest,
                         [&](int operation, int id, const QString &payload) {
            if (profileRoundtrip && (id == 81 || id == 82)) {
                if (operation == MEGLER_UI_WEBVIEW_PROFILE_REQUEST) {
                    if (id == 81) cookiesBeforeView = !opened;
                    if (!preview.nativeWebViewProfileRequest(id, payload)) app.exit(1);
                }
                if (operation == MEGLER_UI_WEBVIEW_OPEN && payload == QLatin1String("{\"userAgent\":\"Android test\"}"))
                    opened = true;
                if (opened && operation == MEGLER_UI_WEBVIEW_UPDATE && payload == QLatin1String("{\"action\":\"readProfile\"}")) {
                    QTimer::singleShot(0, &preview, [&, id]() {
                        bridgeReply = preview.nativeWebViewCall(id,
                                QStringLiteral("{\"sessionId\":81,\"name\":\"probe\",\"method\":\"echo\",\"args\":[]}"));
                        const QString request = QString::fromUtf8(QJsonDocument(QJsonObject{
                            {QStringLiteral("sessionId"), id},
                            {QStringLiteral("argument"), QString(98304, QLatin1Char('x'))}}).toJson(QJsonDocument::Compact));
                        const QString response = preview.nativeWebViewCall(id, request);
                        largeCall = QJsonDocument::fromJson(response.toUtf8()).object().value(QStringLiteral("value")).toString() == request;
                        nestedCookies = preview.nativeWebViewCall(id, QStringLiteral("{\"sessionId\":81,\"nestedCookies\":true}"))
                                == QLatin1String("{\"ok\":true,\"value\":\"roundtrip\"}");
                        preview.nativeUiAction(id, MEGLER_UI_WEBVIEW_PROFILE, 3);
                    });
                }
            } else if (!profileRoundtrip && operation == MEGLER_UI_OPEN && id == 77) {
                opened = true;
                process.kill();
            }
        });
        QObject::connect(&preview, &EmbeddedPreview::nativeUiHostLost, [&]() { lost = true; });
        QObject::connect(&process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                         [&](int code, QProcess::ExitStatus status) {
            QTimer::singleShot(0, [&, code, status]() {
                const QByteArray output = process.readAllStandardOutput();
                const QByteArray errors = process.readAllStandardError();
                bool ok = profileRoundtrip ? (code == 0 && status == QProcess::NormalExit &&
                                              bridgeReply == QLatin1String("{\"ok\":true,\"value\":\"roundtrip\"}") &&
                                              cookiesBeforeView && largeCall && nestedCookies && output.contains("native-cookie-profile\n") &&
                                              output.contains("native-webview-profile\n"))
                                           : (lost && status == QProcess::CrashExit);
                if (profileRoundtrip && !ok)
                    std::fprintf(stderr, "profile IPC failed: code=%d status=%d opened=%d beforeView=%d largeCall=%d nestedCookies=%d bridge=%s stdout=%s stderr=%s\n",
                                 code, int(status), opened, cookiesBeforeView, largeCall, nestedCookies, qPrintable(bridgeReply),
                                 output.constData(), errors.constData());
                app.exit(opened && ok ? 0 : 1);
            });
        });
        QString error;
        if (!preview.listen(&process, &error)) return 1;
        preview.setViewport(540, 960, 1, 1);
        preview.setUiReady(true);
        preview.setNativeUiReady(true);
        process.start(QCoreApplication::applicationFilePath(),
                      QStringList() << (profileRoundtrip ? QStringLiteral("--webview-profile-ipc-child") : QStringLiteral("--child"))
                                    << preview.endpoint() << directory.path());
        QTimer::singleShot(10000, [&]() {
            std::fprintf(stderr, "Native UI IPC test timed out\n");
            process.kill();
            app.exit(1);
        });
        return app.exec();
    }

    if (argc == 2 && QByteArray(argv[1]) == "--native-appbar-concurrency-test") {
        historyIpcMode = true;
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        player.setCpuPresentationOnly(true);
        player.setNativeUiReady(true);
        QList<int> operations, ids;
        QObject::connect(&player, &PreviewPlayer::nativeUiRequest,
                         [&](int operation, int id, const QString &) {
            operations.append(operation);
            ids.append(id);
            if (operation == MEGLER_UI_APPBAR_CLOSE) player.nativeUiClosed(id);
        });
        player.start();
        if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_OPEN, 88, "{}")
                || !uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_OPEN, 91, "{}")
                || uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_OPEN, 92, "{}")
                || !uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_UPDATE, 91, "{}")
                || !uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_CLOSE, 91, "")) return 1;
        QCoreApplication::processEvents();
        bool ok = operations == (QList<int>() << MEGLER_UI_OPEN << MEGLER_UI_APPBAR_OPEN
                                << MEGLER_UI_APPBAR_UPDATE << MEGLER_UI_APPBAR_CLOSE)
                && ids == (QList<int>() << 88 << 91 << 91 << 91)
                && !player.nativeUiAction(91, MEGLER_UI_SELECT, 1)
                && !player.nativeUiTextAction(91, "{\"value\":65536,\"x\":40,\"y\":60}")
                && player.nativeUiAction(88, MEGLER_UI_BACK, 0)
                && uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_OPEN, 92, "{}")
                && player.nativeUiAction(92, MEGLER_UI_SELECT, -1)
                && player.nativeUiTextAction(92, "{\"value\":65536,\"x\":40,\"y\":60}");
        player.setNativeUiReady(false);
        QCoreApplication::processEvents();
        ok = ok && uiFailedCount == 2 && uiHostRequest(uiHostUser, MEGLER_UI_APPBAR_CLOSE, 92, "");
        player.close();
        return ok ? 0 : 1;
    }

    if (argc == 2 && QByteArray(argv[1]) == "--native-toast-concurrency-test") {
        historyIpcMode = true;
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        player.setCpuPresentationOnly(true);
        player.setNativeUiReady(true);
        QList<int> operations, ids;
        QObject::connect(&player, &PreviewPlayer::nativeUiRequest,
                         [&](int operation, int id, const QString &) {
            operations.append(operation);
            ids.append(id);
            if (operation == MEGLER_UI_TOAST_CLOSE) player.nativeUiClosed(id);
        });
        player.start();
        if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_OPEN, 88, "{}")
                || !uiHostRequest(uiHostUser, MEGLER_UI_TOAST_OPEN, 89, "{\"text\":\"first\"}")
                || !uiHostRequest(uiHostUser, MEGLER_UI_TOAST_CLOSE, 89, "")
                || !uiHostRequest(uiHostUser, MEGLER_UI_TOAST_OPEN, 90, "{\"text\":\"second\"}")) return 1;
        QCoreApplication::processEvents();
        bool ok = operations == (QList<int>() << MEGLER_UI_OPEN << MEGLER_UI_TOAST_OPEN
                                << MEGLER_UI_TOAST_CLOSE << MEGLER_UI_TOAST_OPEN)
                && ids == (QList<int>() << 88 << 89 << 89 << 90)
                && player.nativeUiAction(88, MEGLER_UI_BACK, 0)
                && player.nativeUiAction(90, MEGLER_UI_FAILED, 0);
        player.setNativeUiReady(false);
        ok = ok && uiFailedCount == 3 && uiFailedId == 90;
        player.close();
        return ok ? 0 : 1;
    }

    if (argc == 2 && QByteArray(argv[1]) == "--native-text-android-close-test") {
        historyIpcMode = true;
        recordNativeTextKinds = true;
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        player.setCpuPresentationOnly(true);
        player.setNativeUiReady(true);
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData("import QtQuick 2.0\nTextInput {}", QUrl());
        QObject *editor = component.create();
        if (!editor) return 1;
        int opens = 0, closes = 0;
        QObject::connect(&player, &PreviewPlayer::nativeUiRequest,
                         [&](int operation, int id, const QString &) {
            if (operation == MEGLER_UI_OPEN) ++opens;
            if (operation == MEGLER_UI_CLOSE) {
                ++closes;
                player.nativeUiClosed(id);
            }
        });
        player.start();
        const QVariantMap state = QJsonObject{
            {QStringLiteral("text"), QStringLiteral("abc")},
            {QStringLiteral("selectionStart"), 3}, {QStringLiteral("selectionEnd"), 3},
            {QStringLiteral("composingStart"), -1}, {QStringLiteral("composingEnd"), -1},
            {QStringLiteral("inputType"), 1}, {QStringLiteral("revision"), 1},
            {QStringLiteral("ack"), 0}
        }.toVariantMap();
        bool ok = true;
        for (int id = 88; id <= 89; ++id) {
            ok = ok && uiHostRequest && uiHostRequest(uiHostUser, MEGLER_UI_OPEN, id, "{}");
            QCoreApplication::processEvents();
            ok = ok && player.attachNativeTextInput(editor, id, state);
            if (id == 88) {
                player.nativeTextImeAction(id);
            } else {
                QInputMethodEvent edit;
                edit.setCommitString(QStringLiteral("x"));
                QCoreApplication::sendEvent(editor, &edit);
            }
            ok = ok && nativeTextKinds.size() == id - 87
                    && nativeTextKinds.last() == (id == 88 ? QStringLiteral("action") : QStringLiteral("edit"));
            ok = ok && uiHostRequest(uiHostUser, MEGLER_UI_CLOSE, id, "");
            QCoreApplication::processEvents();
            ok = ok && closes == id - 87;
        }
        ok = ok && opens == 2 && closes == 2;
        delete editor;
        player.close();
        return ok ? 0 : 1;
    }

    if (argc == 2 && QByteArray(argv[1]) == "--native-ui-ready-loss-test") {
        historyIpcMode = true;
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        player.setCpuPresentationOnly(true);
        player.setNativeUiReady(true);
        int requests = 0;
        QObject::connect(&player, &PreviewPlayer::nativeUiRequest,
                         [&](int, int, const QString &) { ++requests; });
        player.start();
        if (!uiHostRequest || !uiHostRequest(uiHostUser, MEGLER_UI_OPEN, 88, "{}")) return 1;
        player.setNativeUiReady(false);
        player.setNativeUiReady(true);
        QCoreApplication::processEvents();
        const bool ok = requests == 0 && uiFailedCount == 1 && uiFailedId == 88 &&
                uiHostRequest(uiHostUser, MEGLER_UI_CLOSE, 88, "");
        player.close();
        return ok ? 0 : 1;
    }

    if (!testViewportUpdates()) {
        std::fprintf(stderr, "viewport resize was not coalesced into one event-loop update\n");
        return 1;
    }
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    const QString fileName = directory.path() + QStringLiteral("/picked.txt");
    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly) || file.write("content") != 7) return 1;
    file.close();
    if (!QDir().mkdir(directory.path() + QStringLiteral("/output"))) return 1;
    QQuickItem root;
    PreviewKeyboard keyboard(&root);
    EmbeddedPreview preview;
    QQuickWindow splashWindow;
    PreviewSurface *splashSurface = new PreviewSurface(splashWindow.contentItem());
    splashSurface->setPlayer(&preview);
#ifdef ACL_TEST_LEGACY_EMBEDDED_GPU
    preview.useLegacyGpuForTest();
#endif
    preview.setRemoteKeyboard(&keyboard);
    QProcess process;
    QLocalSocket rogue;
    bool rogueRejected = false;
    bool failed = false;
    int runs = 0;
    int frames = 0;
    int picks = 0;
    int uiOpens = 0, uiUpdates = 0, uiCloses = 0, toastOpens = 0, toastCloses = 0;
    int appBarOpens = 0, appBarUpdates = 0, appBarCloses = 0;
    qint64 lastFrameKey = 0;
    QByteArray outputText;
    QObject::connect(&preview, &EmbeddedPreview::frameChanged, [&]() {
        QImage image = preview.frame();
        // GPU transport status updates can also signal without delivering new pixels.
        if (image.isNull() || image.cacheKey() == lastFrameKey) return;
        lastFrameKey = image.cacheKey();
        const QRgb expected = frames % 2 == 0 ? 0xff010203 : 0xff040506;
        if (image.pixel(0, 0) != expected) failed = true;
        if (frames % 2 == 0) {
            if (preview.splashPresented()) failed = true;
            splashWindow.beforeSynchronizing();
            splashWindow.frameSwapped();
            QTimer::singleShot(0, &preview, [&]() {
                if (!preview.splashPresented()) {
                    std::fprintf(stderr, "Embedded splash did not wait for a presented frame\n");
                    failed = true;
                }
            });
        }
        ++frames;
        preview.touch(0, 1, 1);
    });
    QObject::connect(&preview, &EmbeddedPreview::showPicker, [&](const QString &token, const QStringList &, bool multiple) {
        ++picks;
        if (multiple) preview.selectedMany(token, QStringList() << fileName << fileName);
        else preview.selected(token, fileName);
    });
    QObject::connect(&preview, &EmbeddedPreview::nativeUiRequest, [&](int operation, int id, const QString &payload) {
        if (id == 79) {
            if (operation == MEGLER_UI_APPBAR_OPEN && payload.contains(QStringLiteral("\"title\":\"AppBar\"")))
                ++appBarOpens;
            else if (operation == MEGLER_UI_APPBAR_UPDATE && payload.contains(QStringLiteral("\"title\":\"Updated\"")))
                ++appBarUpdates;
            else if (operation == MEGLER_UI_APPBAR_CLOSE) {
                ++appBarCloses;
                preview.nativeUiClosed(id);
            } else failed = true;
            return;
        }
        if (id == 78) {
            if (operation == MEGLER_UI_TOAST_OPEN && payload.contains(QStringLiteral("\"text\":\"hello\"")))
                ++toastOpens;
            else if (operation == MEGLER_UI_TOAST_CLOSE) {
                ++toastCloses;
                preview.nativeUiClosed(id);
            } else failed = true;
            return;
        }
        if (id != 77) { failed = true; return; }
        if (operation == MEGLER_UI_OPEN) {
            ++uiOpens;
            if (!payload.contains(QStringLiteral("\"kind\":\"menu\"")) ||
                    !preview.nativeUiTextAction(id, QString::fromUtf8(NativeTextPayload)) ||
                    !preview.nativeUiAction(id, MEGLER_UI_SELECT, 4)) failed = true;
        } else if (operation == MEGLER_UI_UPDATE) {
            ++uiUpdates;
            if (!payload.contains(QStringLiteral("\"items\":[]"))) failed = true;
        } else if (operation == MEGLER_UI_CLOSE) {
            ++uiCloses;
            preview.nativeUiClosed(id);
        } else failed = true;
    });
    QString photoToken, photoPath;
    bool invalidPhotoChecked = false;
    int photos = 0;
    QObject::connect(&preview, &EmbeddedPreview::showPhoto, [&](const QString &token, const QString &path) {
        ++photos;
        photoToken = token;
        photoPath = path;
        if (photos % 2 == 0) {
            preview.canceled(token);
            preview.validatePhoto(token, path);
            return;
        }
        QFile photo(path);
        if (!photo.open(QIODevice::WriteOnly) || photo.write(QByteArray::fromHex("ffd8ff0102")) != 5) {
            failed = true;
            return;
        }
        photo.close();
        invalidPhotoChecked = false;
        preview.validatePhoto(token, fileName);
    });
    QObject::connect(&preview, &EmbeddedPreview::photoValidated, [&](const QString &token, bool valid) {
        if (token != photoToken) { failed = true; return; }
        if (!invalidPhotoChecked) {
            if (valid) { failed = true; return; }
            invalidPhotoChecked = true;
            preview.validatePhoto(token, photoPath);
        } else {
            if (!valid) { failed = true; return; }
            preview.confirmPhoto(token);
        }
    });
    QObject::connect(&process, &QProcess::readyReadStandardOutput, [&]() {
        outputText += process.readAllStandardOutput();
    });
    QObject::connect(&preview, &EmbeddedPreview::channelError, [&](const QString &error) {
        std::fprintf(stderr, "channel: %s\n", qPrintable(error));
        failed = true;
    });
    QObject::connect(&rogue, &QLocalSocket::disconnected, [&]() { rogueRejected = true; });
    auto start = [&]() {
        QString error;
        if (!preview.listen(&process, &error)) { std::fprintf(stderr, "%s\n", qPrintable(error)); failed = true; return; }
        splashWindow.beforeSynchronizing();
        splashWindow.frameSwapped();
        QCoreApplication::processEvents();
        if (preview.splashPresented()) {
            std::fprintf(stderr, "Embedded splash ended before receiving a frame\n");
            failed = true;
        }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        if (!preview.usesGpuSurface() ||
            !QFileInfo(QFileInfo(preview.endpoint()).dir().filePath(QStringLiteral("gpu"))).exists()) {
            std::fprintf(stderr, "microG preview did not open its GPU endpoint\n");
            failed = true;
        }
#endif
        if (preview.stopping()) failed = true;
        preview.setViewport(540, 960, 1, 1);
        preview.setUiReady(true);
        preview.setNativeUiReady(true);
        if (runs == 0) {
            rogue.connectToServer(preview.endpoint());
            if (!rogue.waitForConnected(1000)) failed = true;
        }
        process.start(QCoreApplication::applicationFilePath(),
                      QStringList() << QStringLiteral("--child") << preview.endpoint()
                                    << directory.path() + QStringLiteral("/output"));
    };
    QObject::connect(&process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                     [&](int code, QProcess::ExitStatus status) {
        outputText += process.readAllStandardOutput();
        const bool normalRun = outputText.contains("started\n") && outputText.contains("touch\n") &&
                outputText.contains("text\n") && outputText.contains("picked\n") &&
                outputText.contains("pickedMultiple\n") && outputText.contains("pickedPhoto\n") &&
                outputText.contains("native-ui-selected\n") &&
                outputText.count("native-text-received\n") == 1 &&
                outputText.count("native-text-queue-full\n") == 2 &&
                !outputText.contains("native-text-payload-mismatch\n") &&
                outputText.count("native-ui-queue-full\n") == 2 &&
                outputText.count("native-ui-selected\n") == 1 &&
                !outputText.contains("native-ui-open-failed\n") &&
                !outputText.contains("native-ui-update-failed\n") &&
                !outputText.contains("native-ui-close-failed\n") &&
                outputText.contains("photoCanceled\n") && outputText.contains("stopped\n") &&
                outputText.contains("initialRotation1\n") && outputText.contains("rotation3\n") &&
                outputText.count("surface:960x540:3\n") == 1 &&
                !outputText.contains("surface:540x960:3\n");
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        if (runs < 2 && !outputText.contains("gpu-connected\n")) {
            std::fprintf(stderr, "microG GPU channel was not authenticated\n");
            failed = true;
        }
        const QByteArray expectedRenderer = qgetenv("ACL_TEST_EXPECT_GPU") == "1" ? "gpu\n" : "cpu-canvas\n";
        if (runs < 2 && !outputText.contains(expectedRenderer)) {
            std::fprintf(stderr, "expected renderer %s; child output: %s\n",
                         expectedRenderer.constData(), outputText.constData());
            failed = true;
        }
#endif
        if (status != QProcess::NormalExit || code != 0 ||
            (runs < 2 && (uiOpens != 1 || uiUpdates != 1 || uiCloses != 1
                          || toastOpens != 1 || toastCloses != 1
                          || appBarOpens != 1 || appBarUpdates != 1 || appBarCloses != 1)) ||
            (runs < 2 ? !normalRun : (!outputText.isEmpty() && outputText != "gpu-connected\n"))) {
            std::fprintf(stderr, "child output: %s, code %d\n", outputText.constData(), code);
            failed = true;
        }
        ++runs;
        uiOpens = uiUpdates = uiCloses = 0;
        toastOpens = toastCloses = 0;
        appBarOpens = appBarUpdates = appBarCloses = 0;
        if (runs < 3) {
            QFile::remove(directory.path() + QStringLiteral("/output/picked.txt"));
            QFile::remove(directory.path() + QStringLiteral("/output/1_picked.txt"));
            QFile::remove(directory.path() + QStringLiteral("/output/2_picked.txt"));
            QFile::remove(directory.path() + QStringLiteral("/output/photo.jpg"));
            outputText.clear();
            QTimer::singleShot(0, [&]() {
                start();
                if (runs == 2) {
                    preview.stop();
                    if (!preview.stopping()) failed = true;
                }
            });
        } else app.exit(failed || !rogueRejected || frames != 4 || picks != 4 || photos != 4 ? 1 : 0);
    });
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, [&]() {
        // The mock emits fixed-size frames; finish input before requesting a different size.
        if (outputText.contains("initialRotation1\n") && outputText.contains("text\n") &&
            preview.displayRotation() == 1)
            preview.setViewport(960, 540, 1, 3);
        if (keyboard.inputMethodQuery(Qt::ImEnabled).toBool() &&
            outputText.contains("started\n") && outputText.contains("touch\n") && picks > runs) {
            QInputMethodEvent event;
            event.setCommitString(QStringLiteral("hello"));
            QCoreApplication::sendEvent(&keyboard, &event);
            if (outputText.contains("photoCanceled\n") && outputText.contains("text\n") &&
                outputText.contains("rotation3\n") && uiCloses == 1 && appBarCloses == 1
                   && frames >= (runs + 1) * 2)
                preview.stop();
        }
    });
    timer.start(50);
    QTimer::singleShot(10000, [&]() {
        std::fprintf(stderr, "embedded preview timed out: %s\n", outputText.constData());
        process.disconnect();
        process.kill();
        process.waitForFinished();
        app.exit(1);
    });
    start();
    return app.exec();
}
