#include "embedded_preview.h"
#include "../core/src/drivers/mg_java_gfx.h"
#include "../core/src/run/mg_run.h"
#include "back_preview_size.h"
#include "system_clipboard_host.h"
#include "standalone_apk_export.h"
#include "standalone_diagnostic_registry.h"
#include "scene_frame_probe.h"
#include <QElapsedTimer>

#include "picker_host.h"
#include "preview_keyboard.h"
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
#include "preview_gpu.h"
#endif
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
#include "native_scene_timings.h"
#endif

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMetaMethod>
#include <QProcess>
#include <QQuickWindow>
#include <QThread>
#include <QTimer>
#include <QtEndian>
#include <atomic>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {
const quint32 maxFrameBytes = 32 * 1024 * 1024;
const quint32 maxControlBytes = 64 * 1024;
const int webViewCallOperation = 13;
const int webViewReplyOperation = 14;
const int uiHeaderBytes = 6; // 'U', operation, big-endian request ID; remaining bytes are UTF-8.

bool uiPayloadOperation(int operation)
{
    return operation == 0 || (operation >= MEGLER_UI_WEBVIEW_OPEN && operation <= webViewReplyOperation);
}

QByteArray packet(const QByteArray &body)
{
    QByteArray result(4, '\0');
    qToBigEndian<quint32>(quint32(body.size()), reinterpret_cast<uchar *>(result.data()));
    result += body;
    return result;
}

bool peerIs(QLocalSocket *socket, qint64 pid)
{
    struct ucred credentials = {};
    socklen_t size = sizeof(credentials);
    return pid > 0 && getsockopt(int(socket->socketDescriptor()), SOL_SOCKET, SO_PEERCRED,
                                  &credentials, &size) == 0 &&
           size == sizeof(credentials) && credentials.pid == pid;
}

bool number(const QJsonObject &o, const char *name, double min, double max, double *out)
{
    const QJsonValue value = o.value(QLatin1String(name));
    const double n = value.toDouble();
    if (!value.isDouble() || !(n >= min && n <= max)) return false;
    *out = n;
    return true;
}

bool pointerMeta(const QJsonObject &o, int *out)
{
    const int known = MEGLER_META_SHIFT | MEGLER_META_ALT | MEGLER_META_CTRL | MEGLER_META_META;
    double meta;
    if (!number(o, "meta", 0, known, &meta) || meta != int(meta) || (int(meta) & ~known)) return false;
    *out = int(meta);
    return true;
}
}

EmbeddedChannel::EmbeddedChannel(QObject *parent) : QObject(parent) {}

void EmbeddedChannel::attach(QLocalSocket *socket)
{
    m_socket = socket;
    m_failed = false;
    m_input.clear();
    socket->setReadBufferSize(qint64(maxFrameBytes) + 4);
    connect(socket, &QLocalSocket::readyRead, this, &EmbeddedChannel::read);
    connect(socket, &QLocalSocket::disconnected, this, [this]() { fail(tr("Preview channel disconnected.")); });
    if (socket->bytesAvailable()) read();
}

void EmbeddedChannel::reset()
{
    if (m_socket) {
        m_socket->disconnect(this);
        m_socket->abort();
        m_socket->deleteLater();
        m_socket.clear();
    }
    m_input.clear();
    m_sharedReader.reset();
    m_sharedDirectory.reset();
    m_sharedWriter.close();
    m_failed = false;
}

QString EmbeddedChannel::createSharedFrames()
{
    m_sharedDirectory.reset(new QTemporaryDir(QStringLiteral("/dev/shm/acl-preview-XXXXXX")));
    if (m_sharedDirectory->isValid()) {
        m_sharedReader.reset(new QTemporaryFile(m_sharedDirectory->path() + QStringLiteral("/frame-XXXXXX")));
        if (m_sharedReader->open()) return m_sharedReader->fileName();
    }
    qWarning("Cannot create shared preview storage; using socket pixels.");
    m_sharedReader.reset();
    m_sharedDirectory.reset();
    return QString();
}

void EmbeddedChannel::useSharedFrames(const QString &path)
{
    disableSharedFrames();
    const QByteArray name = QFile::encodeName(path);
    const int fd = ::open(name.constData(), O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        qWarning("Cannot open shared preview storage; using socket pixels.");
        return;
    }
    struct stat status = {};
    if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_uid != geteuid() ||
        (status.st_mode & (S_IRWXG | S_IRWXO)) ||
        !m_sharedWriter.open(fd, QIODevice::ReadWrite | QIODevice::Unbuffered, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        qWarning("Cannot use shared preview storage; using socket pixels.");
    }
}

void EmbeddedChannel::disableSharedFrames()
{
    m_sharedWriter.close();
}

bool EmbeddedChannel::connected() const
{
    return m_socket && !m_failed && m_socket->state() == QLocalSocket::ConnectedState;
}

bool EmbeddedChannel::send(const QJsonObject &message)
{
    const QByteArray body = QByteArray("J") + QJsonDocument(message).toJson(QJsonDocument::Compact);
    if (!connected() || body.size() > int(maxControlBytes) ||
        m_socket->bytesToWrite() > qint64(maxFrameBytes) ||
        m_socket->write(packet(body)) != body.size() + 4) {
        fail(tr("Cannot send preview control message."));
        return false;
    }
    return true;
}

bool EmbeddedChannel::sendUiPayload(int operation, int id, const QString &payload)
{
    const QByteArray text = payload.toUtf8();
    if (!uiPayloadOperation(operation) || id <= 0 || text.size() > MEGLER_UI_MAX_PAYLOAD_BYTES) {
        qWarning("Native UI payload rejected");
        return false;
    }
    QByteArray body(uiHeaderBytes, '\0');
    body[0] = 'U';
    body[1] = char(operation);
    qToBigEndian<quint32>(quint32(id), reinterpret_cast<uchar *>(body.data() + 2));
    body += text;
    if (!connected() || m_socket->bytesToWrite() > qint64(maxFrameBytes) ||
        m_socket->write(packet(body)) != body.size() + 4) {
        fail(tr("Cannot send preview control message."));
        return false;
    }
    return true;
}

bool EmbeddedChannel::sendFrame(const QImage &frame, quint64 surfaceEpoch)
{
    const qint64 bytes = qint64(frame.width()) * frame.height() * 4;
    if (!connected() || frame.isNull() || frame.format() != QImage::Format_RGB32 ||
        frame.width() > 4096 || frame.height() > 4096 || bytes > maxFrameBytes - 17 ||
        frame.bytesPerLine() != frame.width() * 4) {
        fail(tr("Invalid preview frame."));
        return false;
    }
    QByteArray body(17, '\0');
    body[0] = 'F';
    qToBigEndian<quint32>(quint32(frame.width()), reinterpret_cast<uchar *>(body.data() + 1));
    qToBigEndian<quint32>(quint32(frame.height()), reinterpret_cast<uchar *>(body.data() + 5));
    qToBigEndian<quint64>(surfaceEpoch, reinterpret_cast<uchar *>(body.data() + 9));
    if (m_sharedWriter.isOpen()) {
        if (m_sharedWriter.resize(bytes) && m_sharedWriter.seek(0) &&
            m_sharedWriter.write(reinterpret_cast<const char *>(frame.constBits()), bytes) == bytes &&
            m_sharedWriter.flush()) {
            body[0] = 'S';
            const QByteArray output = packet(body);
            if (m_socket->write(output) == output.size()) return true;
            fail(tr("Cannot send shared preview frame notice."));
            return false;
        }
        qWarning("Cannot write the shared preview frame; using socket pixels.");
        disableSharedFrames();
    }
    body.append(reinterpret_cast<const char *>(frame.constBits()), int(bytes));
    const QByteArray output = packet(body);
    if (m_socket->write(output) != output.size()) {
        fail(tr("Cannot send preview frame."));
        return false;
    }
    return true;
}

bool EmbeddedChannel::sendScene(const QByteArray &scene, quint64 surfaceEpoch)
{
    if (!connected() || scene.isEmpty() || scene.size() > int(maxFrameBytes) - 9 ||
        m_socket->bytesToWrite() > qint64(maxFrameBytes) - scene.size() - 9) {
        fail(tr("Invalid or congested native scene channel."));
        return false;
    }
    QByteArray body(9, '\0');
    body[0] = 'N';
    qToBigEndian<quint64>(surfaceEpoch, reinterpret_cast<uchar *>(body.data() + 1));
    body += scene;
    const QByteArray output = packet(body);
    if (m_socket->write(output) != output.size()) {
        fail(tr("Cannot send native scene."));
        return false;
    }
    return true;
}

void EmbeddedChannel::read()
{
    while (connected() && m_socket->bytesAvailable()) {
        const qint64 room = qint64(maxFrameBytes) + 4 - m_input.size();
        if (room <= 0) { fail(tr("Preview message is too large.")); return; }
        m_input += m_socket->read(qMin(room, m_socket->bytesAvailable()));
        while (m_input.size() >= 4) {
            const quint32 size = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(m_input.constData()));
            if (!size || size > maxFrameBytes) { fail(tr("Invalid preview message size.")); return; }
            if (m_input.size() < qint64(size) + 4) break;
            const QByteArray body = m_input.mid(4, int(size));
            m_input.remove(0, int(size) + 4);
            if (body[0] == 'J') {
                QJsonParseError error;
                const QJsonDocument doc = QJsonDocument::fromJson(body.mid(1), &error);
                if (size > maxControlBytes || error.error != QJsonParseError::NoError || !doc.isObject()) {
                    fail(tr("Invalid preview control message.")); return;
                }
                emit message(doc.object());
            } else if (body[0] == 'U') {
                if (size < uiHeaderBytes || size > uiHeaderBytes + MEGLER_UI_MAX_PAYLOAD_BYTES ||
                    !uiPayloadOperation(body[1])) {
                    fail(tr("Invalid preview control message.")); return;
                }
                const quint32 id = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(body.constData() + 2));
                if (!id || id > 0x7fffffffu) { fail(tr("Invalid preview control message.")); return; }
                const int operation = body[1];
                QJsonObject ui{{QStringLiteral("type"), operation ? QStringLiteral("nativeUiRequest")
                                                                  : QStringLiteral("nativeUiTextAction")},
                               {QStringLiteral("id"), int(id)},
                               {QStringLiteral("payload"), QString::fromUtf8(body.constData() + uiHeaderBytes,
                                                                           body.size() - uiHeaderBytes)}};
                if (operation) ui.insert(QStringLiteral("operation"), operation);
                emit message(ui);
            } else if (body[0] == 'N' && size > 9) {
                if (!isSignalConnected(QMetaMethod::fromSignal(&EmbeddedChannel::scene))) {
                    fail(tr("Native scene transport was not negotiated."));
                    return;
                }
                m_receivedSceneSurfaceEpoch = qFromBigEndian<quint64>(
                    reinterpret_cast<const uchar *>(body.constData() + 1));
                emit scene(body.mid(9));
            } else if ((body[0] == 'F' && size >= 17) || (body[0] == 'S' && size == 17)) {
                const uchar *data = reinterpret_cast<const uchar *>(body.constData());
                const quint32 w = qFromBigEndian<quint32>(data + 1);
                const quint32 h = qFromBigEndian<quint32>(data + 5);
                const bool shared = body[0] == 'S';
                m_receivedFrameSurfaceEpoch = qFromBigEndian<quint64>(data + 9);
                const quint64 bytes = quint64(w) * h * 4;
                if (!w || !h || w > 4096 || h > 4096 || bytes > maxFrameBytes - 17 ||
                    (!shared && bytes != size - 17)) {
                    fail(tr("Invalid preview frame size.")); return;
                }
                if (shared) {
                    if (!m_sharedReader || !m_sharedReader->isOpen()) {
                        fail(tr("Shared preview frame was not negotiated."));
                        return;
                    }
                    QImage image(int(w), int(h), QImage::Format_RGB32);
                    // Copy into owned pixels before ACK. Do not mmap a file the peer could truncate.
                    const ssize_t count = image.isNull() ? -1 :
                        ::pread(m_sharedReader->handle(), image.bits(), size_t(bytes), 0);
                    if (count != qint64(bytes)) {
                        qWarning("Cannot read the shared preview frame; requesting socket pixels.");
                        send(QJsonObject{{QStringLiteral("type"), QStringLiteral("retryFrameInline")}});
                    } else {
                        emit frame(image);
                    }
                    continue;
                }
                const QImage image(data + 17, int(w), int(h), int(w * 4), QImage::Format_RGB32);
                emit frame(image.copy());
            } else {
                fail(tr("Invalid preview message.")); return;
            }
        }
    }
}

void EmbeddedChannel::fail(const QString &reason)
{
    if (m_failed) return;
    m_failed = true;
    if (m_socket) m_socket->abort();
    emit failed(reason);
}

EmbeddedPreview::EmbeddedPreview(QObject *parent)
    : PreviewPlayer(QString(), QString(), QString(), parent)
{
    connect(&m_server, &QLocalServer::newConnection, this, &EmbeddedPreview::acceptPending);
    m_connectionTimer.setSingleShot(true);
    connect(&m_connectionTimer, &QTimer::timeout, this, [this]() {
        if (!m_process || m_channel.connected()) return;
        m_status = tr("Android preview did not connect.");
        emit remoteStatusChanged();
        emit channelError(m_status);
        m_process->kill();
    });
    connect(&m_channel, &EmbeddedChannel::message, this, &EmbeddedPreview::receive);
    connect(&m_channel, &EmbeddedChannel::frame, this, [this](const QImage &image) {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        if (m_suppressCpuFrames.loadAcquire()) {
            command(QStringLiteral("frameAck"));
            return;
        }
#endif
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
        gpuState()->clear();
#endif
        const bool changed = m_frame != image;
        m_frame = image;
        acceptOrientationFrame(m_channel.receivedFrameSurfaceEpoch(), image.width(), image.height());
        noteRemoteFrame(changed);
        emit frameChanged();
        command(QStringLiteral("frameAck"));
    });
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    connect(&m_channel, &EmbeddedChannel::scene, this, [this](const QByteArray &data) {
        PreviewSceneFrame frame;
        int width = 0, height = 0;
        QString error;
        PreviewSceneWire::Stats wire;
        NativeSceneTimings &timings = NativeSceneTimings::instance();
        const qint64 decodeStart = timings.now();
        const bool accepted = m_sceneMode &&
            m_sceneResources.takeScene(data, &frame, &width, &height, &error, &wire);
        if (m_sceneMode)
            timings.sceneWireDecoded(quint64(data.size()), wire.inlineImages, wire.inlineBytes,
                                     wire.reusedImages, wire.reusedBytes, wire.evictedImages,
                                     timings.now() - decodeStart, accepted);
        if (accepted) {
            setNativeTypedSceneFrame(frame, width, height, m_channel.receivedSceneSurfaceEpoch());
            const bool firstBackFrame = m_remoteBackWaitingForFrame && !m_remoteBackFrameChanged;
            noteRemoteFrame(true);
            if (firstBackFrame) qInfo("Back preview: native scene frame after Back");
            emit frameChanged();
            if (!m_sceneLogged) {
                m_sceneLogged = true;
                qInfo("Embedded native scene: ordered commands received");
            }
        } else {
            m_sceneResources.clear();
            if (error.isEmpty()) error = tr("Native scene transport was not negotiated.");
            m_status = error;
            emit remoteStatusChanged();
            emit channelError(error);
        }
        command(QStringLiteral("sceneAck"), QJsonObject{
            {QStringLiteral("accepted"), accepted}, {QStringLiteral("error"), error}});
    });
    m_gpuTransport.setFrameHandler([this](AuroraDmaBufFrame &&frame) {
        receiveGpuFrame(std::move(frame));
    });
    connect(&m_gpuTransport, &EmbeddedGpuTransport::failed, this, [this](const QString &reason) {
        const bool sceneMode = m_sceneMode;
        m_sceneResources.clear();
        m_sceneMode = false;
        clearNativeTypedSceneFrame();
        m_suppressCpuFrames.storeRelease(0);
        gpuState()->clear();
        clearRemoteBackHistory();
        emit frameChanged();
        if (!m_stopping && !m_restarting) {
            if (sceneMode) {
                m_status = reason;
                emit remoteStatusChanged();
                emit channelError(reason);
            } else {
                qWarning().noquote() << "Embedded GPU transport unavailable; CPU fallback remains active:" << reason;
            }
        }
    });
    connect(&m_gpuTransport, &EmbeddedGpuTransport::peerDisconnected, this, [this]() {
        const bool sceneMode = m_sceneMode;
        m_sceneResources.clear();
        m_sceneMode = false;
        clearNativeTypedSceneFrame();
        m_suppressCpuFrames.storeRelease(0);
        gpuState()->clear();
        clearRemoteBackHistory();
        emit frameChanged();
        if (sceneMode && !m_stopping && !m_restarting) {
            m_status = tr("The native scene GPU channel disconnected.");
            emit remoteStatusChanged();
            emit channelError(m_status);
        }
    });
#endif
    connect(&m_channel, &EmbeddedChannel::failed, this, [this](const QString &error) {
        setScreenAwakeRequested(false);
        cancelWebViewCalls();
        emit nativeUiHostLost();
        m_pendingBackRequest = 0;
        clearRemoteBackHistory();
        if (!m_stopping && !m_restarting) {
            m_status = error;
            emit remoteStatusChanged();
            emit channelError(error);
        }
    });
}

void EmbeddedPreview::setSurface(PreviewSurface *surface)
{
    QObject::disconnect(m_splashSurfaceConnection);
    PreviewPlayer::setSurface(surface);
    if (surface) {
        m_splashSurfaceConnection = connect(surface, &QQuickItem::windowChanged,
                                             this, &EmbeddedPreview::setSplashWindow);
    }
    setSplashWindow(surface ? surface->window() : nullptr);
}

void EmbeddedPreview::setSplashWindow(QQuickWindow *window)
{
    QObject::disconnect(m_splashSyncConnection);
    QObject::disconnect(m_splashSwapConnection);
    if (!window) return;
    const auto synchronized = std::make_shared<std::atomic<int>>(0);
    m_splashSyncConnection = connect(window, &QQuickWindow::beforeSynchronizing, this,
        [this, synchronized]() {
            const bool ready = m_remoteFrameCurrent &&
                (nativeSceneAvailable() ? nativeSceneReadyForSynchronization() : !m_frame.isNull());
            synchronized->store(!m_splashPresented && ready ? m_splashGeneration : 0,
                                std::memory_order_release);
        }, Qt::DirectConnection);
    m_splashSwapConnection = connect(window, &QQuickWindow::frameSwapped, this,
        [this, synchronized]() {
            const int generation = synchronized->exchange(0, std::memory_order_acq_rel);
            if (generation && !QMetaObject::invokeMethod(this, "splashFrameSwapped", Qt::QueuedConnection,
                                                         Q_ARG(int, generation)))
                qWarning("Embedded splash: could not report the first scene frame");
        }, Qt::DirectConnection);
}

void EmbeddedPreview::splashFrameSwapped(int generation)
{
    if (generation != m_splashGeneration || m_splashPresented) return;
    m_splashPresented = true;
    qInfo("Embedded splash: first scene frame presented");
    if (previewSurface()) SceneFrameProbe::schedule(previewSurface()->window(), QStringLiteral("embedded-scene"));
    emit splashPresentedChanged();
}

bool EmbeddedPreview::listen(QProcess *process, QString *error)
{
    if (error) error->clear();
    if (!process || !m_directory.isValid() || m_server.isListening() || m_channel.connected()) {
        if (error) *error = tr("Cannot initialize the embedded preview channel.");
        return false;
    }
    m_process = process;
    m_channel.reset();
    setScreenAwakeRequested(false);
    setBackNavigationRootState(MEGLER_BACK_ROOT_UNKNOWN);
    if (!m_storeDownloads.isEmpty()) {
        m_storeDownloads.clear();
        emit storeDownloadsChanged();
    }
    resetNativeWebViewProfileRequests();
    m_stopping = false;
    m_pendingBackRequest = 0;
    m_storeBackgroundNotified = false;
    if (!m_restarting) {
        m_storeAutoClosePending = false;
        m_storeAutoCloseCommit = 0;
    }
    m_restarting = false;
    if (m_splashGeneration == 2147483647) m_splashGeneration = 1;
    else ++m_splashGeneration;
    if (m_splashPresented) {
        m_splashPresented = false;
        emit splashPresentedChanged();
    }
    qInfo("Embedded splash: waiting for the first scene frame");
    clearRemoteBackHistory();
    if (m_keyboard) m_keyboard->start();
    m_frame = QImage();
    m_status = tr("Starting Android app...");
    emit remoteStatusChanged();
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    m_gpuTransport.close();
    m_gpuEndpoint.clear();
    m_sceneResources.clear();
    m_sceneMode = false;
    m_sceneLogged = false;
    clearNativeTypedSceneFrame();
    m_suppressCpuFrames.storeRelease(0);
    if (!m_cpuFrameTransportOnly) {
        m_gpuEndpoint = m_directory.path() + QStringLiteral("/gpu");
        QString gpuError;
        if (!m_gpuTransport.listen(m_gpuEndpoint, -1, &gpuError)) {
            qWarning().noquote() << "Embedded native scene GPU channel unavailable:" << gpuError;
            m_gpuEndpoint.clear();
            m_process.clear();
            cancelOrientationFrameWait();
            if (m_keyboard) m_keyboard->stop();
            if (error) *error = gpuError;
            return false;
        }
    }
#endif
    if (!m_server.listen(m_directory.path() + QStringLiteral("/channel"))) {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        m_gpuTransport.close();
        m_gpuEndpoint.clear();
#endif
        if (error) *error = m_server.errorString();
        return false;
    }
    connect(process, &QProcess::started, this, &EmbeddedPreview::acceptPending, Qt::UniqueConnection);
    connect(process, &QProcess::started, this, [this, process]() {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        if (m_process == process)
            m_gpuTransport.setExpectedPeerPid(process->processId());
#endif
        if (m_process == process && !m_channel.connected()) m_connectionTimer.start(15000);
    });
    connect(process, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
            this, [this, process](int, QProcess::ExitStatus) {
        if (m_process != process) return;
        emit nativeUiHostLost();
        m_server.close();
        m_connectionTimer.stop();
        m_channel.reset();
        setScreenAwakeRequested(false);
        if (!m_storeDownloads.isEmpty()) {
            m_storeDownloads.clear();
            emit storeDownloadsChanged();
        }
        m_pendingBackRequest = 0;
        clearRemoteBackHistory();
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        m_gpuTransport.close();
        m_gpuEndpoint.clear();
        m_sceneResources.clear();
        m_sceneMode = false;
        clearNativeTypedSceneFrame();
        gpuState()->clear();
#endif
        m_process.clear();
        if (m_keyboard) m_keyboard->stop();
        if (!m_stopping) {
            m_status = tr("Android app ended.");
            emit remoteStatusChanged();
        }
    });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (m_process != process || error != QProcess::FailedToStart) return;
        emit nativeUiHostLost();
        m_server.close();
        m_connectionTimer.stop();
        m_channel.reset();
        setScreenAwakeRequested(false);
        m_pendingBackRequest = 0;
        clearRemoteBackHistory();
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        m_gpuTransport.close();
        m_gpuEndpoint.clear();
        m_sceneResources.clear();
        m_sceneMode = false;
        clearNativeTypedSceneFrame();
        gpuState()->clear();
#endif
        m_process.clear();
        cancelOrientationFrameWait();
        m_status = tr("Could not start Android app: %1").arg(process->errorString());
        emit remoteStatusChanged();
    });
    return true;
}

#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
void EmbeddedPreview::receiveGpuFrame(AuroraDmaBufFrame &&frame)
{
    const quint64 id = frame.id;
    if (frame.sceneResource) {
        QString error;
        const bool accepted = m_sceneMode && m_sceneResources.add(std::move(frame), &error);
        if (!accepted) {
            m_sceneResources.clear();
            qWarning().noquote() << "Embedded scene resource rejected:"
                                 << (error.isEmpty() ? tr("Native scene was not negotiated.") : error);
        }
        if (!m_gpuTransport.sendReply(id, accepted))
            qWarning("Embedded scene resource acknowledgment could not be sent.");
        return;
    }
    if (m_sceneMode && !frame.probeOnly) {
        qWarning("Embedded native scene rejected a full-frame GPU presentation.");
        if (!m_gpuTransport.sendReply(id, false))
            qWarning("Embedded full-frame rejection could not be sent.");
        return;
    }
    if (m_cpuFrameTransportOnly && !frame.probeOnly) {
        qWarning("Embedded GPU probe channel rejected a live frame; CPU output is unchanged.");
        m_gpuTransport.sendReply(id, false);
        return;
    }
    const bool probeOnly = frame.probeOnly;
    if (probeOnly) {
        QPointer<EmbeddedPreview> self(this);
        if (!gpuState()->submitDmaBuf(std::move(frame), this, [self](quint64 frameId, bool accepted) {
                if (self) self->m_gpuTransport.sendReply(frameId, accepted);
            }))
            m_gpuTransport.sendReply(id, false);
        return;
    }
    const int width = frame.width;
    const int height = frame.height;
    const quint64 surfaceEpoch = frame.surfaceEpoch;
    QPointer<EmbeddedPreview> self(this);
    // Ignore older CPU-channel frames while this GPU frame is awaiting import.
    m_suppressCpuFrames.storeRelease(1);
    if (!gpuState()->submitDmaBuf(std::move(frame), this, [self, width, height, surfaceEpoch](quint64 frameId, bool accepted) {
            if (self) {
                if (accepted) {
                    QMetaObject::invokeMethod(self, "gpuFrameReady", Qt::QueuedConnection,
                                              Q_ARG(int, width), Q_ARG(int, height),
                                              Q_ARG(quint64, surfaceEpoch));
                } else {
                    self->m_suppressCpuFrames.storeRelease(0);
                }
                if (!self->m_gpuTransport.sendReply(frameId, accepted))
                    qWarning("Embedded GPU frame acknowledgment could not be sent.");
            }
        })) {
        m_suppressCpuFrames.storeRelease(0);
        m_gpuTransport.sendReply(id, false);
        qWarning().noquote() << "Embedded GPU frame rejected; using CPU fallback:"
                             << gpuState()->lastFailure();
        return;
    }
}

void EmbeddedPreview::gpuFrameReady(int width, int height, quint64 surfaceEpoch)
{
    if (!m_suppressCpuFrames.loadAcquire()) return;
    if (m_frame.size() != QSize(width, height)) {
        QImage placeholder(width, height, QImage::Format_RGB32);
        if (placeholder.isNull()) {
            qWarning("Cannot allocate the GPU frame size placeholder.");
            return;
        }
        placeholder.fill(Qt::black);
        m_frame = placeholder;
    }
    noteRemoteFrame(true);
    acceptOrientationFrame(surfaceEpoch, width, height);
    emit remoteStatusChanged();
    emit frameChanged();
}
#endif

QString EmbeddedPreview::endpoint() const { return m_server.fullServerName(); }

void EmbeddedPreview::noteRemoteFrame(bool changed)
{
    ++m_remoteFrameRevision;
    m_remoteFrameCurrent = true;
    if (m_remoteBackWaitingForFrame && changed) m_remoteBackFrameChanged = true;
}

void EmbeddedPreview::updateRemoteBackPreview()
{
    if (m_remoteBackWaitingForFrame) return;
    m_remoteBackPreview = m_remoteBackHistory.isEmpty() ? QImage() : m_remoteBackHistory.last();
    m_remoteBackPreviewSourceSize = m_remoteBackHistorySourceSizes.isEmpty()
        ? QSize() : m_remoteBackHistorySourceSizes.last();
    emit backPreviewChanged();
}

void EmbeddedPreview::clearRemoteBackHistory()
{
    const int pendingRequest = m_remoteBackStageAsync ? m_remoteBackStageRequest : 0;
    ++m_remoteFrameRevision;
    m_remoteFrameCurrent = false;
    m_remoteBackHistory.clear();
    m_remoteBackHistorySourceSizes.clear();
    m_remoteBackHistoryDiscarded = 0;
    m_remoteBackStagedFrame = QImage();
    m_remoteBackStagedSourceSize = QSize();
    m_remoteBackGrab.clear();
    m_remoteBackStageRequest = 0;
    m_remoteBackStageReplied = false;
    m_remoteBackStageAsync = false;
    m_remoteBackWaitingForFrame = false;
    m_remoteBackFrameChanged = false;
    if (!m_remoteBackPreview.isNull()) {
        m_remoteBackPreview = QImage();
        m_remoteBackPreviewSourceSize = QSize();
        emit backPreviewChanged();
    }
    if (pendingRequest)
        command(QStringLiteral("historyPrepared"), QJsonObject{
            {QStringLiteral("request"), pendingRequest}, {QStringLiteral("async"), true}});
}

void EmbeddedPreview::beginBackFrameWait()
{
    m_remoteBackWaitingForFrame = true;
    m_remoteBackFrameChanged = false;
}

bool EmbeddedPreview::hasFrameAfterGestureBack() const
{
    return !m_remoteBackWaitingForFrame || m_remoteBackFrameChanged;
}

void EmbeddedPreview::endGestureFrameWait()
{
    m_remoteBackWaitingForFrame = false;
    m_remoteBackFrameChanged = false;
    updateRemoteBackPreview();
    command(QStringLiteral("endGestureFrameWait"));
}

void EmbeddedPreview::replyRemoteBackHistory(int request)
{
    if (request != m_remoteBackStageRequest || m_remoteBackStageReplied) return;
    m_remoteBackStageReplied = true;
    if (m_remoteBackStageAsync) {
        qInfo("Back preview: snapshot_ms=%lld",
              static_cast<long long>(m_remoteBackCaptureTimer.elapsed()));
        finishRemoteBackHistory(request, true);
        command(QStringLiteral("historyPrepared"), QJsonObject{
            {QStringLiteral("request"), request}, {QStringLiteral("async"), true}});
    } else {
        command(QStringLiteral("historyPrepared"), QJsonObject{{QStringLiteral("request"), request}});
    }
}

void EmbeddedPreview::prepareRemoteBackHistory(int request, int transition, bool capture, bool asynchronous)
{
    if (m_remoteBackStageRequest) {
        qWarning("Embedded Back history preparation replaced an unfinished request.");
        clearRemoteBackHistory();
    }
    m_remoteBackStageRequest = request;
    m_remoteBackStageTransition = transition;
    m_remoteBackStageReplied = false;
    m_remoteBackStageAsync = asynchronous;
    m_remoteBackCaptureTimer.start();
    m_remoteBackStageGpu = false;
    m_remoteBackStageScene = false;
    m_remoteBackStagedFrame = QImage();
    m_remoteBackStagedSourceSize = QSize();
    if (transition != MEGLER_FRAME_PUSH || !capture || !m_remoteFrameCurrent) {
        replyRemoteBackHistory(request);
        return;
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (m_sceneMode && nativeSceneAvailable()) {
        m_remoteBackStageScene = true;
        const QSize sourceSize(nativeSceneWidth(), nativeSceneHeight());
        QQuickItem *item = nativeSceneCaptureItem();
        if (sourceSize.isEmpty() ||
            qint64(sourceSize.width()) * sourceSize.height() > 8 * 1024 * 1024 ||
            !item || !item->window()) {
            qWarning("Embedded Back native scene capture unavailable.");
            replyRemoteBackHistory(request);
            return;
        }
        const quint64 revision = m_remoteFrameRevision;
        const QSize size = backPreviewSize(sourceSize);
        QPointer<QQuickItem> capturedItem = item;
        m_remoteBackGrab = item->grabToImage(size);
        if (m_remoteBackGrab.isNull()) {
            qWarning("Embedded Back native scene grab request failed.");
            replyRemoteBackHistory(request);
            return;
        }
        connect(m_remoteBackGrab.data(), &QQuickItemGrabResult::ready, this,
                [this, request, revision, sourceSize, size, capturedItem]() {
            if (request != m_remoteBackStageRequest || m_remoteBackStageReplied) return;
            const QSharedPointer<QQuickItemGrabResult> grab = m_remoteBackGrab;
            const QImage image = grab->image();
            if (revision == m_remoteFrameRevision &&
                QSize(nativeSceneWidth(), nativeSceneHeight()) == sourceSize &&
                m_sceneMode && capturedItem &&
                capturedItem == nativeSceneCaptureItem() && !image.isNull() && image.size() == size) {
                m_remoteBackStagedFrame = image;
                m_remoteBackStagedSourceSize = sourceSize;
            } else
                qWarning("Embedded Back native scene capture stale or invalid.");
            m_remoteBackGrab.clear();
            replyRemoteBackHistory(request);
        });
        QTimer::singleShot(250, this, [this, request]() {
            if (request != m_remoteBackStageRequest || m_remoteBackStageReplied) return;
            m_remoteBackGrab.clear();
            qWarning("Embedded Back native scene capture timed out.");
            replyRemoteBackHistory(request);
        });
        return;
    }
#endif
    if (m_frame.isNull() || qint64(m_frame.width()) * m_frame.height() > 8 * 1024 * 1024) {
        replyRemoteBackHistory(request);
        return;
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (m_suppressCpuFrames.loadAcquire()) {
        m_remoteBackStageGpu = true;
        PreviewSurface *surface = previewSurface();
        if (!surface || !gpuState()->canCaptureRemoteCanvas()) {
            replyRemoteBackHistory(request);
            return;
        }
        const quint64 revision = m_remoteFrameRevision;
        const QSize sourceSize = m_frame.size();
        const QSize size = backPreviewSize(sourceSize);
        m_remoteBackGrab = surface->grabToImage(size);
        if (m_remoteBackGrab.isNull()) {
            replyRemoteBackHistory(request);
            return;
        }
        connect(m_remoteBackGrab.data(), &QQuickItemGrabResult::ready, this, [this, request, revision, sourceSize, size]() {
            if (request != m_remoteBackStageRequest || m_remoteBackStageReplied) return;
            const QSharedPointer<QQuickItemGrabResult> grab = m_remoteBackGrab;
            const QImage image = grab->image();
            if (revision == m_remoteFrameRevision && sourceSize == m_frame.size() &&
                m_suppressCpuFrames.loadAcquire() &&
                gpuState()->canCaptureRemoteCanvas() && !image.isNull() && image.size() == size) {
                m_remoteBackStagedFrame = image;
                m_remoteBackStagedSourceSize = sourceSize;
            }
            m_remoteBackGrab.clear();
            replyRemoteBackHistory(request);
        });
        QTimer::singleShot(250, this, [this, request]() {
            if (request != m_remoteBackStageRequest || m_remoteBackStageReplied) return;
            m_remoteBackGrab.clear();
            qWarning("Embedded Back GPU frame capture timed out.");
            replyRemoteBackHistory(request);
        });
        return;
    }
#endif
    m_remoteBackStagedFrame = m_frame;
    m_remoteBackStagedSourceSize = m_frame.size();
    replyRemoteBackHistory(request);
}

void EmbeddedPreview::finishRemoteBackHistory(int request, bool commit)
{
    if (request != m_remoteBackStageRequest) {
        qWarning("Stale embedded Back history completion; history was discarded.");
        clearRemoteBackHistory();
        return;
    }
    const int transition = m_remoteBackStageTransition;
    if (!commit || !m_remoteBackStageReplied) {
        m_remoteBackHistory.clear();
        m_remoteBackHistorySourceSizes.clear();
        m_remoteBackHistoryDiscarded = 0;
        qWarning("Embedded Back history transition was not confirmed; history was discarded.");
    } else if (transition == MEGLER_FRAME_RESET) {
        m_remoteBackHistory.clear();
        m_remoteBackHistorySourceSizes.clear();
        m_remoteBackHistoryDiscarded = 0;
    } else if (transition == MEGLER_FRAME_PUSH || transition == MEGLER_FRAME_PUSH_UNAVAILABLE) {
        m_remoteBackHistory.append(transition == MEGLER_FRAME_PUSH ? m_remoteBackStagedFrame : QImage());
        m_remoteBackHistorySourceSizes.append(transition == MEGLER_FRAME_PUSH ? m_remoteBackStagedSourceSize : QSize());
        trimBackPreviewHistory(m_remoteBackHistory, m_remoteBackHistorySourceSizes, nullptr,
                               m_remoteBackHistoryDiscarded);
        qInfo("Back preview: history push");
        if (transition == MEGLER_FRAME_PUSH)
            qInfo("%s", m_remoteBackStagedFrame.isNull() ? "Back preview: previous frame unavailable"
                  : m_remoteBackStageScene ? "Back preview: previous native scene saved"
                  : m_remoteBackStageGpu ? "Back preview: previous GPU frame saved"
                                         : "Back preview: previous CPU frame saved");
    } else if (transition < 0) {
        popBackPreviewHistory(m_remoteBackHistory, m_remoteBackHistorySourceSizes, nullptr,
                              m_remoteBackHistoryDiscarded, -qint64(transition));
        qInfo("Back preview: history pop");
    }
    m_remoteFrameCurrent = false;
    m_remoteBackStagedFrame = QImage();
    m_remoteBackStagedSourceSize = QSize();
    m_remoteBackGrab.clear();
    m_remoteBackStageRequest = 0;
    m_remoteBackStageReplied = false;
    m_remoteBackStageAsync = false;
    updateRemoteBackPreview();
}

void EmbeddedPreview::acceptPending()
{
    if (!m_process || m_process->processId() <= 0) return;
    while (m_server.hasPendingConnections()) {
        QLocalSocket *socket = m_server.nextPendingConnection();
        if (m_channel.connected() || !peerIs(socket, m_process->processId())) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        socket->setParent(this);
        m_remoteScrollSupported = false;
        m_remoteHoverSupported = false;
        m_channel.attach(socket);
        m_connectionTimer.stop();
        m_server.close();
        const QString sharedPath = m_channel.createSharedFrames();
        if (!sharedPath.isEmpty())
            command(QStringLiteral("sharedFrames"), QJsonObject{{QStringLiteral("path"), sharedPath}});
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        if (!m_gpuEndpoint.isEmpty())
        {
            m_sceneMode = nativeSceneRendererRequested();
            command(QStringLiteral("gpuConnect"), QJsonObject{
                {QStringLiteral("endpoint"), m_gpuEndpoint},
                {QStringLiteral("nativeScene"), m_sceneMode}
            });
        }
#endif
        if (m_stopping) {
            command(QStringLiteral("stop"));
            continue;
        }
        setRemoteTheme(m_dark, m_accent);
        if (m_width > 0 && m_height > 0) setViewport(m_width, m_height, m_ratio);
        setUiReady(m_ready);
        setNativeUiReady(m_nativeUiRemoteReady);
        if (m_remoteWindowPaused)
            command(QStringLiteral("windowPaused"), QJsonObject{{QStringLiteral("paused"), true}});
        if (m_storeAutoClosePending)
            command(QStringLiteral("storeCloseWhenIdle"), QJsonObject{{QStringLiteral("request"), m_storeAutoCloseSerial}});
    }
}

void EmbeddedPreview::setRemoteTheme(bool dark, const QColor &accent)
{
    m_dark = dark;
    m_accent = accent;
    command(QStringLiteral("theme"), QJsonObject{{QStringLiteral("dark"), dark},
            {QStringLiteral("accent"), accent.name(QColor::HexArgb)}});
}

void EmbeddedPreview::setRemoteKeyboard(PreviewKeyboard *keyboard)
{
    m_keyboard = keyboard;
    PreviewPlayer::setKeyboard(keyboard);
    keyboard->setRemote(true);
    keyboard->start();
    connect(keyboard, &PreviewKeyboard::textCommitted, this, [this](const QString &text) {
        command(QStringLiteral("text"), QJsonObject{{QStringLiteral("text"), text}});
    });
    connect(keyboard, &PreviewKeyboard::textKey, this, [this](int key) {
        command(QStringLiteral("textKey"), QJsonObject{{QStringLiteral("key"), key}});
    });
    connect(keyboard, &PreviewKeyboard::keyboardClosed, this, [this]() { command(QStringLiteral("keyboardClosed")); });
    connect(keyboard, &PreviewKeyboard::keyboardHeight, this, [this](int height) {
        command(QStringLiteral("keyboardHeight"), QJsonObject{{QStringLiteral("height"), height}});
    });
}

void EmbeddedPreview::command(const QString &type, const QJsonObject &values)
{
    if (!m_channel.connected()) return;
    QJsonObject message(values);
    message.insert(QStringLiteral("type"), type);
    m_channel.send(message);
}

bool EmbeddedPreview::touch(int phase, float x, float y, int pointer)
{
    if (!m_channel.connected() || m_stopping) return false;
    const bool sent = m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("touch")},
            {QStringLiteral("phase"), phase},
            {QStringLiteral("pointer"), pointer},
            {QStringLiteral("x"), double(x)}, {QStringLiteral("y"), double(y)}});
    if (sent)
        mirrorNativeSceneTouch(phase, x, y, pointer);
    return sent;
}

bool EmbeddedPreview::scroll(float x, float y, float vertical, float horizontal, int metaState)
{
    return m_remoteScrollSupported && m_channel.connected() && !m_stopping &&
           m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("scroll")},
                {QStringLiteral("x"), double(x)}, {QStringLiteral("y"), double(y)},
                {QStringLiteral("vertical"), double(vertical)}, {QStringLiteral("horizontal"), double(horizontal)},
                {QStringLiteral("meta"), metaState}});
}

bool EmbeddedPreview::hover(bool leaving, float x, float y, int metaState)
{
    return m_remoteHoverSupported && m_channel.connected() && !m_stopping && !m_remoteWindowPaused &&
           m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("hover")},
                {QStringLiteral("leaving"), leaving}, {QStringLiteral("x"), double(x)},
                {QStringLiteral("y"), double(y)}, {QStringLiteral("meta"), metaState}});
}

void EmbeddedPreview::back()
{
    if (m_keyboard && m_keyboard->back()) return;
    command(QStringLiteral("back"));
}

bool EmbeddedPreview::requestGestureBack()
{
    if (!m_channel.connected() || m_stopping || m_pendingBackRequest) return false;
    if (m_keyboard && m_keyboard->back()) return false;
    m_backRequestSerial = m_backRequestSerial == 2147483647 ? 1 : m_backRequestSerial + 1;
    const int request = m_backRequestSerial;
    if (!m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("gestureBack")},
                                    {QStringLiteral("request"), request}}))
        return false;
    m_pendingBackRequest = request;
    m_ignorePendingBackResult = false;
    beginBackFrameWait();
    return true;
}

bool EmbeddedPreview::setBackWindowPaused(bool paused)
{
    if (m_stopping) return false;
    if (!paused) m_storeBackgroundNotified = false;
    m_remoteWindowPaused = paused;
    if (!m_channel.connected()) {
        qWarning("Embedded preview: window pause will be applied when the worker reconnects.");
        return true;
    }
    if (!m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("windowPaused")},
                                    {QStringLiteral("paused"), paused}}))
        qWarning("Embedded preview: cannot send window pause state; it will be retried on reconnect.");
    return true;
}

void EmbeddedPreview::returnToManagerAfterBack()
{
    if (!backLeaveToManager() || m_stopping) return;
    minimizeAfterBack();
    qInfo("Embedded preview: returning to manager after Android Back.");
    emit returnToManagerRequested();
}

bool EmbeddedPreview::setStorePageActive(bool active)
{
    if (!backLeaveToManager()) return false;
    if (!active && m_pendingBackRequest) m_ignorePendingBackResult = true;
    return setBackWindowPaused(!active);
}

void EmbeddedPreview::closeStoreWhenIdle()
{
    if (!backLeaveToManager() || m_stopping || m_storeAutoClosePending) return;
    m_storeAutoCloseSerial = m_storeAutoCloseSerial == 2147483647 ? 1 : m_storeAutoCloseSerial + 1;
    m_storeAutoClosePending = true;
    qInfo("Aurora Store: automatic close requested.");
    command(QStringLiteral("storeCloseWhenIdle"), QJsonObject{{QStringLiteral("request"), m_storeAutoCloseSerial}});
}

void EmbeddedPreview::cancelStoreCloseWhenIdle()
{
    if (!m_storeAutoClosePending) return;
    m_storeAutoClosePending = false;
    command(QStringLiteral("cancelStoreClose"));
}

void EmbeddedPreview::setViewport(qreal width, qreal height, qreal ratio, int rotation)
{
    if (width <= 0 || height <= 0 || ratio <= 0 || rotation < -1 || rotation > 3) {
        PreviewPlayer::setViewport(width, height, ratio, rotation);
        return;
    }
    const bool changed = width != m_width || height != m_height || ratio != m_ratio ||
        (rotation >= 0 && rotation != displayRotation());
    if (changed)
        clearRemoteBackHistory();
    PreviewPlayer::setViewport(width, height, ratio, rotation);
    m_width = width; m_height = height; m_ratio = ratio;
    const bool requestFrame = orientationFramePending() && (changed || !orientationSurfaceSequence());
    if (requestFrame) {
        m_orientationEpoch = m_orientationEpoch == 2147483647 ? 1 : m_orientationEpoch + 1;
        expectOrientationFrame(quint64(m_orientationEpoch));
    }
    command(QStringLiteral("viewport"), QJsonObject{{QStringLiteral("width"), width},
            {QStringLiteral("height"), height}, {QStringLiteral("ratio"), ratio},
            {QStringLiteral("rotation"), displayRotation()},
            {QStringLiteral("surfaceEpoch"), orientationFramePending() ? m_orientationEpoch : 0},
            {QStringLiteral("forceFrame"), requestFrame}});
}

void EmbeddedPreview::setDisplayRotation(int rotation)
{
    if (rotation < 0 || rotation > 3) {
        PreviewPlayer::setDisplayRotation(rotation);
        return;
    }
    if (rotation == displayRotation()) return;
    clearRemoteBackHistory();
    PreviewPlayer::setDisplayRotation(rotation);
    if (m_width > 0 && m_height > 0) setViewport(m_width, m_height, m_ratio);
}

void EmbeddedPreview::stop()
{
    if (m_stopping) return;
    m_stopping = true;
    setScreenAwakeRequested(false);
    cancelWebViewCalls();
    m_pendingBackRequest = 0;
    clearRemoteBackHistory();
    if (m_keyboard) m_keyboard->stop();
    command(QStringLiteral("stop"));
    QPointer<QProcess> process = m_process;
    QTimer::singleShot(7000, this, [this, process]() {
        if (process && process == m_process && process->state() != QProcess::NotRunning) {
            qWarning("Embedded Android preview did not stop in time.");
            process->kill();
        }
    });
}

void EmbeddedPreview::expectRestart()
{
    m_restarting = true;
    clearRemoteBackHistory();
    m_status = tr("Restarting Android app...");
    emit remoteStatusChanged();
}

void EmbeddedPreview::close()
{
    stop();
}

void EmbeddedPreview::closeToManager()
{
    if (!closeOnBackGesture() || m_stopping) return;
    qInfo("Embedded preview: explicit return to manager.");
    emit returnToManagerRequested();
    stop();
}

void EmbeddedPreview::setUiReady(bool ready)
{
    m_ready = ready;
    command(QStringLiteral("uiReady"), QJsonObject{{QStringLiteral("ready"), ready},
            {QStringLiteral("pickerMultiple"), true}, {QStringLiteral("pickerPhoto"), true}});
}

void EmbeddedPreview::setNativeUiReady(bool ready)
{
    if (!ready) resetNativeWebViewProfileRequests();
    m_nativeUiRemoteReady = ready;
    command(QStringLiteral("nativeUiReady"), QJsonObject{{QStringLiteral("ready"), ready}});
}

bool EmbeddedPreview::nativeUiAction(int id, int action, int value)
{
    if (deferNativeTextAction(id, action, value)) return true;
    if (!m_channel.connected() || m_stopping) return false;
    return m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("nativeUiAction")},
            {QStringLiteral("id"), id}, {QStringLiteral("action"), action}, {QStringLiteral("value"), value}});
}

bool EmbeddedPreview::nativeUiTextAction(int id, const QString &payload)
{
    return m_channel.connected() && !m_stopping && m_channel.sendUiPayload(0, id, payload);
}

bool EmbeddedPreview::nativeWebViewProfileResult(int id, const QString &reply)
{
    return m_channel.connected() && !m_stopping
            && m_channel.sendUiPayload(MEGLER_UI_WEBVIEW_PROFILE_REQUEST, id, reply);
}

QString EmbeddedPreview::nativeWebViewCall(int id, const QString &request)
{
    const QString payload = QString::number(id) + QLatin1Char('\n') + request;
    if (!m_channel.connected() || m_stopping || id <= 0 || request.isEmpty()
            || payload.toUtf8().size() > MEGLER_UI_MAX_PAYLOAD_BYTES || m_pendingWebViewCalls.size() >= 16) return QString();

    do {
        m_webViewCallSerial = m_webViewCallSerial == 2147483647 ? 1 : m_webViewCallSerial + 1;
    } while (m_pendingWebViewCalls.contains(m_webViewCallSerial));
    const int token = m_webViewCallSerial;
    QPointer<EmbeddedPreview> self(this);
    QEventLoop loop;
    PendingWebViewCall pending;
    pending.loop = &loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    m_pendingWebViewCalls.insert(token, &pending);
    if (!m_channel.sendUiPayload(webViewCallOperation, token, payload)) {
        m_pendingWebViewCalls.remove(token);
        return QString();
    }
    timeout.start(5000);
    if (!pending.completed) loop.exec();
    if (!self) return QString();
    m_pendingWebViewCalls.remove(token);
    return pending.succeeded ? pending.reply : QString();
}

void EmbeddedPreview::cancelWebViewCalls()
{
    for (PendingWebViewCall *pending : m_pendingWebViewCalls) {
        pending->succeeded = false;
        pending->completed = true;
        if (pending->loop) pending->loop->quit();
    }
}

void EmbeddedPreview::nativeUiClosed(int id)
{
    command(QStringLiteral("nativeUiClosed"), QJsonObject{{QStringLiteral("id"), id}});
}

void EmbeddedPreview::selected(const QString &token, const QString &path)
{
    command(QStringLiteral("selected"), QJsonObject{{QStringLiteral("token"), token}, {QStringLiteral("path"), path}});
}
void EmbeddedPreview::selectedMany(const QString &token, const QStringList &paths)
{
    command(QStringLiteral("selectedMany"), QJsonObject{{QStringLiteral("token"), token},
            {QStringLiteral("paths"), QJsonArray::fromStringList(paths)}});
}
void EmbeddedPreview::validatePhoto(const QString &token, const QString &path)
{
    command(QStringLiteral("validatePhoto"), QJsonObject{{QStringLiteral("token"), token},
            {QStringLiteral("path"), path}});
}
void EmbeddedPreview::confirmPhoto(const QString &token)
{
    command(QStringLiteral("confirmPhoto"), QJsonObject{{QStringLiteral("token"), token}});
}
void EmbeddedPreview::canceled(const QString &token)
{
    command(QStringLiteral("canceled"), QJsonObject{{QStringLiteral("token"), token}});
}
void EmbeddedPreview::showFailed(const QString &token)
{
    command(QStringLiteral("pickerFailed"), QJsonObject{{QStringLiteral("token"), token}});
}
bool EmbeddedPreview::completeUninstall(const QString &packageName)
{
    const bool sent = m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("uninstallClosed")},
                                                  {QStringLiteral("package"), packageName}});
    if (!sent)
        qWarning("ACL uninstall: cannot report dialog closure");
    return sent;
}

void EmbeddedPreview::receive(const QJsonObject &message)
{
    const QString type = message.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("backNavigationRoot")) {
        double state;
        if (!number(message, "state", MEGLER_BACK_ROOT_UNKNOWN, MEGLER_BACK_ROOT_YES, &state) ||
            state != int(state)) {
            qWarning("Invalid embedded Back navigation root state.");
            return;
        }
        setBackNavigationRootState(int(state));
        return;
    }
    if (type == QLatin1String("scrollSupported")) {
        const QJsonValue supported = message.value(QStringLiteral("supported"));
        const QJsonValue hover = message.value(QStringLiteral("hover"));
        if (!supported.isBool() || (!hover.isUndefined() && !hover.isBool())) {
            qWarning("Invalid embedded pointer capabilities.");
            return;
        }
        m_remoteScrollSupported = supported.toBool();
        m_remoteHoverSupported = hover.toBool();
        return;
    }
    if (type == QLatin1String("nativeUiRequest")
            && message.value(QStringLiteral("operation")).toInt() == webViewReplyOperation) {
        double token;
        const QJsonValue reply = message.value(QStringLiteral("payload"));
        if (!number(message, "id", 1, 2147483647, &token) || token != int(token)
                || !reply.isString() || reply.toString().toUtf8().size() > MEGLER_UI_MAX_PAYLOAD_BYTES) {
            qWarning("Invalid embedded WebView bridge response.");
            return;
        }
        PendingWebViewCall *pending = m_pendingWebViewCalls.value(int(token), nullptr);
        if (!pending) {
            qWarning("Stale embedded WebView bridge response.");
            return;
        }
        pending->succeeded = !reply.toString().isEmpty();
        pending->completed = true;
        pending->reply = reply.toString();
        if (pending->loop) pending->loop->quit();
        return;
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (type == QLatin1String("gpuFallback")) {
        m_suppressCpuFrames.storeRelease(0);
        gpuState()->clear();
        clearRemoteBackHistory();
        emit frameChanged();
    } else
#endif
    if (type == QLatin1String("historyPrepare")) {
        double request, transition;
        const QJsonValue capture = message.value(QStringLiteral("capture"));
        const QJsonValue asynchronous = message.value(QStringLiteral("async"));
        if (!number(message, "request", 1, 2147483647, &request) || request != int(request) ||
            !number(message, "transition", -65535, MEGLER_FRAME_PUSH_UNAVAILABLE, &transition) ||
            transition != int(transition) || !capture.isBool() ||
            (!asynchronous.isUndefined() && !asynchronous.isBool())) {
            qWarning("Invalid embedded Back history preparation.");
            clearRemoteBackHistory();
            return;
        }
        prepareRemoteBackHistory(int(request), int(transition), capture.toBool(),
                                 asynchronous.toBool(false));
    } else if (type == QLatin1String("historyCommit") || type == QLatin1String("historyAbort")) {
        double request;
        if (!number(message, "request", 1, 2147483647, &request) || request != int(request)) {
            qWarning("Invalid embedded Back history completion.");
            clearRemoteBackHistory();
            return;
        }
        finishRemoteBackHistory(int(request), type == QLatin1String("historyCommit"));
    } else if (type == QLatin1String("gestureBackResult")) {
        double request, result;
        if (!number(message, "request", 1, 2147483647, &request) || request != int(request) ||
            !number(message, "result", -1, MEGLER_BACK_ENDED, &result) || result != int(result) ||
            int(request) != m_pendingBackRequest) {
            qWarning("Invalid or stale embedded gesture Back result.");
            return;
        }
        m_pendingBackRequest = 0;
        if (m_ignorePendingBackResult) {
            m_ignorePendingBackResult = false;
            return;
        }
        if (result == MEGLER_BACK_LEAVE && backLeaveToManager()) {
            if (m_storeBackgroundNotified) return;
            m_storeBackgroundNotified = true;
        }
        if (!m_stopping) emit gestureBackResult(int(result));
    } else if (type == QLatin1String("appBackgrounded")) {
        if (backLeaveToManager() && !m_stopping && !m_storeBackgroundNotified) {
            m_storeBackgroundNotified = true;
            emit appBackgrounded();
        }
    } else if (type == QLatin1String("storeCloseReady")) {
        double request;
        if (!number(message, "request", 1, 2147483647, &request) || request != int(request)) {
            qWarning("Invalid Store auto-close response.");
            return;
        }
        if (m_storeAutoClosePending && int(request) == m_storeAutoCloseSerial && !m_stopping) {
            m_storeAutoCloseCommit = int(request);
            command(QStringLiteral("storeCloseCommit"), QJsonObject{{QStringLiteral("request"), int(request)}});
        }
    } else if (type == QLatin1String("storeCloseAccepted")) {
        double request;
        if (!number(message, "request", 1, 2147483647, &request) || request != int(request)) {
            qWarning("Invalid Store auto-close confirmation.");
            return;
        }
        if (int(request) == m_storeAutoCloseCommit && !m_stopping) {
            const bool reopen = !m_storeAutoClosePending;
            m_storeAutoClosePending = false;
            m_storeAutoCloseCommit = 0;
            qInfo("Aurora Store: downloads and APK imports are idle; closing.");
            if (reopen) emit storeAutoCloseInterrupted();
            stop();
        }
    } else if (type == QLatin1String("storeDownloads")) {
        const QJsonValue downloads = message.value(QStringLiteral("downloads"));
        if (!backLeaveToManager() || !downloads.isArray() || downloads.toArray().size() > 32) {
            qWarning("Invalid Store download notification data.");
            return;
        }
        for (const QJsonValue &value : downloads.toArray()) {
            if (!value.isObject()) {
                qWarning("Invalid Store download notification entry.");
                return;
            }
            const QJsonObject entry = value.toObject();
            double max, progress;
            if (!entry.value(QStringLiteral("title")).isString() ||
                !entry.value(QStringLiteral("text")).isString() ||
                entry.value(QStringLiteral("title")).toString().size() > 96 ||
                entry.value(QStringLiteral("text")).toString().size() > 96 ||
                !entry.value(QStringLiteral("indeterminate")).isBool() ||
                !number(entry, "max", -2147483648.0, 2147483647.0, &max) ||
                !number(entry, "progress", -2147483648.0, 2147483647.0, &progress) ||
                max != int(max) || progress != int(progress)) {
                qWarning("Invalid Store download notification entry.");
                return;
            }
        }
        m_storeDownloads = downloads.toArray().toVariantList();
        emit storeDownloadsChanged();
    } else if (type == QLatin1String("shutdownComplete")) {
        if (m_stopping) emit shutdownComplete();
    } else if (type == QLatin1String("screenAwake")) {
        const QJsonValue requested = message.value(QStringLiteral("requested"));
        if (!requested.isBool()) {
            qWarning("Invalid embedded screen-awake request.");
            return;
        }
        if (!m_stopping) setScreenAwakeRequested(requested.toBool());
    } else if (type == QLatin1String("status")) {
        m_status = message.value(QStringLiteral("status")).toString();
        emit remoteStatusChanged();
    } else if (type == QLatin1String("keyboardShow")) {
        double kind, flags, enter;
        if (m_keyboard && number(message, "kind", 0, 100, &kind) &&
            number(message, "flags", 0, 65535, &flags) && number(message, "enter", 0, 100, &enter))
            m_keyboard->showKeyboard(int(kind), int(flags), int(enter));
    } else if (type == QLatin1String("keyboardHide")) {
        if (m_keyboard) m_keyboard->hideKeyboard();
    } else if (type == QLatin1String("nativeUiRequest")) {
        double operation, id;
        const QJsonValue payload = message.value(QStringLiteral("payload"));
        if (number(message, "operation", MEGLER_UI_OPEN, MEGLER_UI_WEBVIEW_PROFILE_REQUEST, &operation) && operation == int(operation)
                && number(message, "id", 1, 2147483647, &id) && id == int(id) && payload.isString()) {
            updateNativeTextInput(int(operation), int(id), payload.toString());
            emit nativeUiRequest(int(operation), int(id), payload.toString());
        } else qWarning("Invalid embedded native UI request.");
    } else if (type == QLatin1String("uninstallCheckFailed")) {
        const QString packageName = message.value(QStringLiteral("package")).toString();
        if (StandaloneDiagnosticRegistry::validPackage(packageName))
            emit uninstallCheckFailed(packageName);
        else qWarning("Invalid embedded uninstall check failure.");
    } else if (type == QLatin1String("uninstallInstructions")) {
        const QString packageName = message.value(QStringLiteral("package")).toString();
        if (StandaloneDiagnosticRegistry::validPackage(packageName))
            emit showUninstallInstructions(packageName);
        else qWarning("Invalid embedded uninstall instruction request.");
    } else if (type == QLatin1String("picker")) {
        const QString token = message.value(QStringLiteral("token")).toString();
        const QJsonArray array = message.value(QStringLiteral("filters")).toArray();
        QStringList filters;
        for (const QJsonValue &value : array) if (value.isString()) filters << value.toString();
        if (!token.isEmpty() && !filters.isEmpty())
            emit showPicker(token, filters, message.value(QStringLiteral("multiple")).toBool(false));
        else {
            qWarning("Invalid embedded preview picker request.");
            if (!token.isEmpty()) showFailed(token);
        }
    } else if (type == QLatin1String("photo")) {
        const QString token = message.value(QStringLiteral("token")).toString();
        const QString path = message.value(QStringLiteral("path")).toString();
        if (!token.isEmpty() && !path.isEmpty()) emit showPhoto(token, path);
        else if (!token.isEmpty()) showFailed(token);
    } else if (type == QLatin1String("closePhoto")) {
        emit closePhoto(message.value(QStringLiteral("token")).toString());
    } else if (type == QLatin1String("photoValidated")) {
        const QJsonValue valid = message.value(QStringLiteral("valid"));
        const QString token = message.value(QStringLiteral("token")).toString();
        if (!token.isEmpty() && valid.isBool()) emit photoValidated(token, valid.toBool());
        else qWarning("Invalid embedded preview photo validation.");
    } else {
        qWarning("Unknown embedded preview message.");
    }
}

EmbeddedPreviewChild::EmbeddedPreviewChild(PreviewPlayer *player, AuroraPickerHost *picker, QObject *parent)
    : QObject(parent), m_player(player), m_picker(picker)
{
    m_storeCloseTimer.setInterval(250);
    connect(&m_storeCloseTimer, &QTimer::timeout, this, &EmbeddedPreviewChild::checkStoreAutoClose);
    connect(&m_channel, &EmbeddedChannel::message, this, &EmbeddedPreviewChild::receive);
    connect(&m_channel, &EmbeddedChannel::failed, this, &EmbeddedPreviewChild::failed);
    connect(player, &PreviewPlayer::statusChanged, this, &EmbeddedPreviewChild::sendStatus);
    connect(player, &PreviewPlayer::statusChanged, this, &EmbeddedPreviewChild::syncWindowPaused);
    connect(player, &PreviewPlayer::screenAwakeRequestedChanged, this, [this]() {
        command(QStringLiteral("screenAwake"),
                QJsonObject{{QStringLiteral("requested"), m_player->screenAwakeRequested()}});
    });
    connect(player, &PreviewPlayer::activeTransfersChanged, this, &EmbeddedPreviewChild::sendStoreDownloads);
    connect(player, &PreviewPlayer::nativeUiRequest, this, [this](int operation, int id, const QString &payload) {
        if (operation >= MEGLER_UI_WEBVIEW_OPEN && operation <= MEGLER_UI_WEBVIEW_PROFILE_REQUEST) {
            if (!m_channel.sendUiPayload(operation, id, payload)) {
                if (operation == MEGLER_UI_WEBVIEW_PROFILE_REQUEST)
                    m_player->nativeWebViewProfileResult(id, QStringLiteral("{\"ok\":false}"));
                else m_player->nativeUiAction(id, MEGLER_UI_FAILED, 0);
            }
            return;
        }
        command(QStringLiteral("nativeUiRequest"), QJsonObject{{QStringLiteral("operation"), operation},
                {QStringLiteral("id"), id}, {QStringLiteral("payload"), payload}});
    });
    connect(player, &PreviewPlayer::gestureBackResult, this, [this](int result) {
        if (!m_gestureBackRequest || m_stopping) return;
        const int request = m_gestureBackRequest;
        m_gestureBackRequest = 0;
        command(QStringLiteral("gestureBackResult"), QJsonObject{{QStringLiteral("request"), request},
                {QStringLiteral("result"), result}});
    });
    connect(player, &PreviewPlayer::pointerCapabilitiesChanged, this, [this](bool scroll, bool hover) {
        command(QStringLiteral("scrollSupported"), QJsonObject{{QStringLiteral("supported"), scroll},
                {QStringLiteral("hover"), hover}});
    });
    connect(player, &PreviewPlayer::frameChanged, this, [this]() {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        if (!m_gpuPresenting.loadAcquire() && !m_sceneSender) {
#endif
            m_framePending = true;
            sendFrame();
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        }
#endif
        sendStatus();
    });
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    connect(player, &PreviewPlayer::nativeSceneChanged, this, [this]() {
        if (!m_sceneSender || !m_player->nativeSceneAvailable()) return;
        const quint64 surfaceEpoch = m_orientationSurfaceSequence &&
            m_player->nativeSceneSurfaceSequence() == m_orientationSurfaceSequence
            ? m_orientationEpoch : 0;
        if (!m_sceneSender->submit(m_player->nativeTypedSceneFrame(),
                                   m_player->nativeSceneWidth(), m_player->nativeSceneHeight(),
                                   0, 0, surfaceEpoch))
            emit failed(tr("Could not queue the embedded native scene."));
    });
#endif
    connect(picker, &AuroraPickerHost::showUninstallInstructions, this, [this](const QString &packageName) {
        if (!m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("uninstallInstructions")},
                                        {QStringLiteral("package"), packageName}}))
            qWarning("ACL uninstall: cannot forward removal instructions");
    });
    connect(picker, &AuroraPickerHost::showPicker, this, [this](const QString &token, const QStringList &filters, bool multiple) {
        command(QStringLiteral("picker"), QJsonObject{{QStringLiteral("token"), token},
                {QStringLiteral("filters"), QJsonArray::fromStringList(filters)},
                {QStringLiteral("multiple"), multiple}});
    });
    connect(picker, &AuroraPickerHost::showPhoto, this, [this](const QString &token, const QString &path) {
        command(QStringLiteral("photo"), QJsonObject{{QStringLiteral("token"), token}, {QStringLiteral("path"), path}});
    });
    connect(picker, &AuroraPickerHost::closePhoto, this, [this](const QString &token) {
        command(QStringLiteral("closePhoto"), QJsonObject{{QStringLiteral("token"), token}});
    });
    connect(picker, &AuroraPickerHost::photoValidated, this, [this](const QString &token, bool valid) {
        command(QStringLiteral("photoValidated"), QJsonObject{{QStringLiteral("token"), token},
                {QStringLiteral("valid"), valid}});
    });
}

void EmbeddedPreviewChild::setStoreExporter(StandaloneApkExport *exporter)
{
    m_storeExporter = exporter;
    if (exporter) megler_store_enable_notification_tracking();
}

void EmbeddedPreviewChild::checkStoreAutoClose()
{
    if (!m_storeCloseRequest || m_stopping) return;
    const uint64_t activity = megler_store_idle_snapshot();
    m_storeObservedActivity = activity;
    const int blockReason = !m_storeExporter ? 1 : !m_player->notificationActivityKnown() ? 2 :
            activity == UINT64_MAX ? 3 : m_player->hasActiveNotifications() ? 4 :
            m_storeExporter->hasPendingRequests() ? 5 : m_player->hasRecentTransfer() ? 6 :
            m_picker->hasPendingUninstall() ? 7 : 0;
    if (blockReason != m_storeCloseBlockReason) {
        m_storeCloseBlockReason = blockReason;
        const char *reasons[] = {"idle", "exporter unavailable", "notification state unavailable",
                                 "guest activity", "active notification", "import acknowledgement",
                                 "recent transfer", "uninstall request"};
        qInfo("Aurora Store: automatic close waiting: %s.", reasons[blockReason]);
    }
    if (blockReason) return;
    const int request = m_storeCloseRequest;
    m_storeCloseTimer.stop();
    command(QStringLiteral("storeCloseReady"), QJsonObject{{QStringLiteral("request"), request}});
}

EmbeddedPreviewChild::~EmbeddedPreviewChild()
{
    if (m_backgroundObserverRegistered && !megler_set_background_observer(this, nullptr))
        qWarning("Cannot unregister embedded background observer.");
    if (m_historyObserverRegistered && !megler_set_activity_frame_observer(this, nullptr))
        qWarning("Cannot unregister embedded Back frame observer.");
    if (m_backNavigationRootObserverRegistered &&
        !megler_set_back_navigation_root_observer(this, nullptr))
        qWarning("Cannot unregister embedded Back navigation root observer.");
}

bool EmbeddedPreviewChild::enableBackgroundNotification()
{
    if (m_backgroundObserverRegistered) return true;
    m_backgroundObserverRegistered = megler_set_background_observer(this, appBackgrounded);
    return m_backgroundObserverRegistered;
}

void MEGLER_CB EmbeddedPreviewChild::appBackgrounded(void *user)
{
    if (!QMetaObject::invokeMethod(static_cast<EmbeddedPreviewChild *>(user),
                                   "notifyAppBackgrounded", Qt::QueuedConnection))
        qWarning("Cannot schedule embedded background notification.");
}

void EmbeddedPreviewChild::notifyAppBackgrounded()
{
    if (!m_stopping) command(QStringLiteral("appBackgrounded"));
}

bool EmbeddedPreviewChild::enableBackFrameHistory()
{
    if (m_historyObserverRegistered) return true;
    m_historyObserverRegistered = megler_set_activity_frame_observer(this, activityFrame);
    if (!m_historyObserverRegistered) {
        qWarning("Cannot register embedded Back frame observer.");
        return false;
    }
    m_backNavigationRootObserverRegistered =
        megler_set_back_navigation_root_observer(this, backNavigationRoot);
    if (!m_backNavigationRootObserverRegistered)
        qWarning("Cannot register embedded Back navigation root observer.");
    m_historyAsync.storeRelease(1);
    return true;
}

void MEGLER_CB EmbeddedPreviewChild::backNavigationRoot(void *user, int state)
{
    if (!QMetaObject::invokeMethod(static_cast<EmbeddedPreviewChild *>(user),
                                   "notifyBackNavigationRoot", Qt::QueuedConnection,
                                   Q_ARG(int, state)))
        qWarning("Cannot schedule embedded Back navigation root update.");
}

void EmbeddedPreviewChild::notifyBackNavigationRoot(int state)
{
    if (m_stopping || state < MEGLER_BACK_ROOT_UNKNOWN || state > MEGLER_BACK_ROOT_YES) return;
    command(QStringLiteral("backNavigationRoot"), QJsonObject{{QStringLiteral("state"), state}});
}

void MEGLER_CB EmbeddedPreviewChild::activityFrame(void *user, int generation, int transition)
{
    EmbeddedPreviewChild *self = static_cast<EmbeddedPreviewChild *>(user);
    int previousGeneration;
    {
        QMutexLocker lock(&self->m_historyMutex);
        if (generation == self->m_historyGeneration) return;
        previousGeneration = self->m_historyGeneration;
        self->m_historyGeneration = generation;
    }
    bool gpu = false;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    gpu = self->m_gpuPresenting.loadAcquire();
#endif
    const bool capture = transition == MEGLER_FRAME_PUSH &&
                         self->m_player->hasActivityFrameFor(previousGeneration, gpu);
    self->activityFrameChanged(transition, capture, previousGeneration);
}

void EmbeddedPreviewChild::activityFrameChanged(int transition, bool capture, int previousGeneration)
{
    QMutexLocker lock(&m_historyMutex);
    if (m_historySequence == 2147483647) m_historySequence = 0;
    const int request = ++m_historySequence;
    if (m_historyAsync.loadAcquire()) {
        BackHistoryRequest pending;
        pending.request = request;
        pending.transition = transition;
        const bool anotherRequestPending = m_asyncBackHistoryActiveHold || !m_asyncBackHistory.isEmpty();
        pending.capture = capture && !anotherRequestPending;
        pending.previousGeneration = previousGeneration;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        pending.holdScene = pending.capture && m_nativeSceneHistoryAsync.loadAcquire();
        if (pending.holdScene) m_player->holdNativeScene(previousGeneration);
#else
        pending.holdScene = false;
#endif
        m_asyncBackHistory.enqueue(pending);
        lock.unlock();
        if (!QMetaObject::invokeMethod(this, "processAsyncBackHistory", Qt::QueuedConnection)) {
            {
                QMutexLocker queueLock(&m_historyMutex);
                if (!m_asyncBackHistory.isEmpty() &&
                    m_asyncBackHistory.last().request == pending.request)
                    m_asyncBackHistory.removeLast();
            }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
            if (pending.holdScene) m_player->releaseNativeSceneHold();
#endif
            qWarning("Cannot schedule asynchronous embedded Back history preparation.");
        }
        return;
    }
    if (QThread::currentThread() == thread()) {
        lock.unlock();
        qWarning("Embedded Back frame transition occurred on the channel thread; frame is unavailable.");
        command(QStringLiteral("historyPrepare"), QJsonObject{{QStringLiteral("request"), request},
                {QStringLiteral("transition"), transition}, {QStringLiteral("capture"), false}});
        command(QStringLiteral("historyCommit"), QJsonObject{{QStringLiteral("request"), request}});
        return;
    }
    m_historyWaiting = request;
    m_historyAcknowledged = false;
    if (!QMetaObject::invokeMethod(this, "prepareBackHistory", Qt::QueuedConnection,
                                   Q_ARG(int, request), Q_ARG(int, transition), Q_ARG(bool, capture),
                                   Q_ARG(int, previousGeneration))) {
        m_historyWaiting = 0;
        qWarning("Cannot schedule embedded Back history preparation.");
        return;
    }
    QElapsedTimer timer;
    timer.start();
    while (!m_historyAcknowledged && timer.elapsed() < 600)
        m_historyWait.wait(&m_historyMutex, static_cast<unsigned long>(qMax(1, 600 - int(timer.elapsed()))));
    const bool commit = m_historyAcknowledged;
    m_historyWaiting = 0;
    lock.unlock();
    if (!commit) qWarning("Embedded Back history preparation timed out.");
    if (!QMetaObject::invokeMethod(this, "finishBackHistory", Qt::QueuedConnection,
                                   Q_ARG(int, request), Q_ARG(bool, commit)))
        qWarning("Cannot schedule embedded Back history completion.");
}

void EmbeddedPreviewChild::prepareBackHistory(int request, int transition, bool capture, int previousGeneration)
{
    bool asynchronous = false;
    {
        QMutexLocker lock(&m_historyMutex);
        asynchronous = m_historyAsync.loadAcquire() && m_asyncBackHistoryActive == request;
        if (!asynchronous && m_historyWaiting != request) return;
    }
    if (!asynchronous && !capture && transition == MEGLER_FRAME_PUSH) {
        bool gpu = false;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        gpu = m_gpuPresenting.loadAcquire();
#endif
        capture = m_player->hasActivityFrameFor(previousGeneration, gpu);
    }
    m_historyDeferredRequest = request;
    m_historyDeferredTransition = transition;
    m_historyDeferredCapture = capture;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (!m_gpuPresenting.loadAcquire() && !m_sceneSender)
#endif
    {
        if (capture) m_framePending = true;
        sendFrame();
    }
    sendBackHistoryWhenReady();
}

void EmbeddedPreviewChild::processAsyncBackHistory()
{
    BackHistoryRequest request;
    {
        QMutexLocker lock(&m_historyMutex);
        if (!m_historyAsync.loadAcquire() || m_asyncBackHistoryActive || m_asyncBackHistory.isEmpty())
            return;
        request = m_asyncBackHistory.dequeue();
        m_asyncBackHistoryActive = request.request;
        m_asyncBackHistoryActiveHold = request.holdScene;
    }
    prepareBackHistory(request.request, request.transition, request.capture, request.previousGeneration);
}

void EmbeddedPreviewChild::sendBackHistoryWhenReady()
{
    if (!m_historyDeferredRequest || m_frameOutstanding) return;
    bool capture = m_historyDeferredCapture;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (m_sceneSender && !m_sceneSender->idle()) return;
    if (!m_gpuPresenting.loadAcquire() && !m_sceneSender)
#endif
    {
        if (m_framePending) {
            if (m_player->frame().isNull()) {
                m_framePending = false;
                capture = false;
            } else {
                sendFrame();
                if (m_frameOutstanding) return;
                capture = false;
            }
        }
    }
    const int request = m_historyDeferredRequest;
    m_historyDeferredRequest = 0;
    const bool asynchronous = m_historyAsync.loadAcquire() && m_asyncBackHistoryActive == request;
    QJsonObject values{{QStringLiteral("request"), request},
                       {QStringLiteral("transition"), m_historyDeferredTransition},
                       {QStringLiteral("capture"), capture}};
    if (asynchronous) values.insert(QStringLiteral("async"), true);
    command(QStringLiteral("historyPrepare"), values);
}

void EmbeddedPreviewChild::finishBackHistory(int request, bool commit)
{
    if (m_historyDeferredRequest == request) m_historyDeferredRequest = 0;
    command(commit ? QStringLiteral("historyCommit") : QStringLiteral("historyAbort"),
            QJsonObject{{QStringLiteral("request"), request}});
}

bool EmbeddedPreviewChild::connectTo(const QString &endpoint, QString *error)
{
    if (error) error->clear();
    m_socket.connectToServer(endpoint);
    if (!m_socket.waitForConnected(5000) || !peerIs(&m_socket, getppid())) {
        if (error) *error = tr("Cannot authenticate the embedded preview manager.");
        m_socket.abort();
        return false;
    }
    m_channel.attach(&m_socket);
    if (m_storeExporter) sendStoreDownloads();
    return true;
}

void EmbeddedPreviewChild::sendStoreDownloads()
{
    if (!m_storeExporter || !m_channel.connected()) return;
    const QVariantList downloads = m_player->activeTransfers();
    if (m_storeDownloadCountLogged != downloads.size()) {
        m_storeDownloadCountLogged = downloads.size();
        qInfo("Aurora Store: active transfer notifications=%d", m_storeDownloadCountLogged);
        if (downloads.size() > 32)
            qWarning("Aurora Store: only the first 32 transfer notifications can be shown.");
    }
    command(QStringLiteral("storeDownloads"),
            QJsonObject{{QStringLiteral("downloads"), QJsonArray::fromVariantList(downloads.mid(0, 32))}});
}

void EmbeddedPreviewChild::notifyShutdownComplete()
{
    if (!m_stopping || !m_channel.connected()) return;
    if (!m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("shutdownComplete")}})) return;
    // The worker's event loop has exited; drain the notification before teardown.
    QElapsedTimer elapsed;
    elapsed.start();
    m_socket.flush();
    while (m_socket.bytesToWrite() > 0) {
        const qint64 left = 100 - elapsed.elapsed();
        if (left <= 0 || !m_socket.waitForBytesWritten(int(left))) {
            qWarning("Cannot flush embedded preview shutdown confirmation.");
            break;
        }
    }
}

void EmbeddedPreviewChild::command(const QString &type, const QJsonObject &values)
{
    QJsonObject message(values);
    message.insert(QStringLiteral("type"), type);
    m_channel.send(message);
}

#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
bool MEGLER_CB EmbeddedPreviewChild::presentGpuCanvas(void *user, uint32_t texture, int width, int height)
{
    EmbeddedPreviewChild *self = static_cast<EmbeddedPreviewChild *>(user);
    if (!self || self->m_gpuFailed.loadAcquire()) return false;
    quint64 surfaceEpoch;
    {
        QMutexLocker lock(&self->m_orientationMutex);
        const quint64 sequence = mg_java_gfx_presented_surface_sequence();
        surfaceEpoch = self->m_orientationSurfaceSequence &&
            sequence == self->m_orientationSurfaceSequence ? self->m_orientationEpoch : 0;
    }
    QString error;
    const bool directExport = EmbeddedGpuTransport::canExportDmaBuf(nullptr);
    const bool accepted = directExport
        ? self->m_gpuTransport.presentTexture(texture, width, height, &error, 0, 0, surfaceEpoch)
        : self->m_gpuTransport.presentGbmTexture(texture, width, height, &error, 0, 0, surfaceEpoch);
    self->m_gpuPresenting.storeRelease(accepted ? 1 : 0);
    if (accepted) {
        if (self->m_gpuActiveLogged.testAndSetOrdered(0, 1))
            qInfo("Embedded GPU DMA-BUF frame imported and acknowledged; frame readback is disabled");
    } else {
        self->m_gpuFailed.storeRelease(1);
        self->m_gpuTransport.closePeer();
        QMetaObject::invokeMethod(self, "notifyGpuFallback", Qt::QueuedConnection);
        qWarning().noquote() << "Embedded GPU presentation unavailable; using CPU fallback:"
                             << (error.isEmpty() ? QStringLiteral("GPU channel is unavailable") : error);
    }
    return accepted;
}

void EmbeddedPreviewChild::notifyGpuFallback()
{
    command(QStringLiteral("gpuFallback"));
}
#endif

void EmbeddedPreviewChild::sendFrame()
{
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (m_gpuPresenting.loadAcquire()) return;
#endif
    if (!m_framePending || m_frameOutstanding || !m_channel.connected()) return;
    const QImage frame = m_player->frame();
    if (frame.isNull()) return;
    m_framePending = false;
    // History preparation can request the frame that the manager already acknowledged.
    if (frame.cacheKey() == m_sentFrameKey) return;
    m_frameOutstanding = true;
    const quint64 sequence = m_player->frameSurfaceSequence(frame);
    const quint64 surfaceEpoch = m_orientationSurfaceSequence &&
        sequence == m_orientationSurfaceSequence ? m_orientationEpoch : 0;
    if (m_channel.sendFrame(frame, surfaceEpoch)) m_sentFrameKey = frame.cacheKey();
}

void EmbeddedPreviewChild::sendStatus()
{
    const QString status = m_player->showStatus() ? m_player->status() : QString();
    if (m_statusSent && status == m_lastStatus) return;
    m_statusSent = true;
    m_lastStatus = status;
    command(QStringLiteral("status"), QJsonObject{{QStringLiteral("status"), status}});
}

void EmbeddedPreviewChild::maybeStart()
{
    if (!m_uiReady || !m_haveViewport || m_startScheduled || m_stopping) return;
    m_startScheduled = true;
    QTimer::singleShot(0, this, [this]() {
        if (!m_uiReady) m_startScheduled = false;
        else if (!m_stopping) m_player->start();
    });
}

void EmbeddedPreviewChild::syncWindowPaused()
{
    if (m_stopping || !megler_running() || m_windowPaused == m_windowPauseApplied) return;
    megler_set_paused(m_windowPaused);
    m_windowPauseApplied = m_windowPaused;
}

megler_keyboard_host EmbeddedPreviewChild::keyboardHost()
{
    megler_keyboard_host host = {};
    host.user = this;
    host.show = requestShow;
    host.hide = requestHide;
    SystemClipboardHost::attach(&host);
    return host;
}

void MEGLER_CB EmbeddedPreviewChild::requestShow(void *user, int kind, int flags, int enter)
{
    QMetaObject::invokeMethod(static_cast<EmbeddedPreviewChild *>(user), "showKeyboard", Qt::QueuedConnection,
                              Q_ARG(int, kind), Q_ARG(int, flags), Q_ARG(int, enter));
}
void MEGLER_CB EmbeddedPreviewChild::requestHide(void *user)
{
    QMetaObject::invokeMethod(static_cast<EmbeddedPreviewChild *>(user), "hideKeyboard", Qt::QueuedConnection);
}
void EmbeddedPreviewChild::showKeyboard(int kind, int flags, int enter)
{
    command(QStringLiteral("keyboardShow"), QJsonObject{{QStringLiteral("kind"), kind},
            {QStringLiteral("flags"), flags}, {QStringLiteral("enter"), enter}});
}
void EmbeddedPreviewChild::hideKeyboard() { command(QStringLiteral("keyboardHide")); }

void EmbeddedPreviewChild::receive(const QJsonObject &message)
{
    const QString type = message.value(QStringLiteral("type")).toString();
    double a, b, c;
    if (type == QLatin1String("nativeUiRequest")) {
        double id, operation;
        const QJsonValue reply = message.value(QStringLiteral("payload"));
        if (number(message, "operation", webViewCallOperation, webViewCallOperation, &operation)
                && number(message, "id", 1, 2147483647, &id) && id == int(id) && reply.isString()) {
            const QString payload = reply.toString();
            const int separator = payload.indexOf(QLatin1Char('\n'));
            bool validId = false;
            const int viewId = payload.left(separator).toInt(&validId);
            const bool valid = separator > 0 && validId && viewId > 0
                    && payload.toUtf8().size() <= MEGLER_UI_MAX_PAYLOAD_BYTES;
            const int token = int(id);
            // readyRead is not recursive; cookie replies must remain readable during the call.
            QTimer::singleShot(0, this, [this, token, viewId, payload, separator, valid]() {
                QString result;
                QPointer<EmbeddedPreviewChild> self(this);
                if (valid) result = m_player->nativeWebViewCall(viewId, payload.mid(separator + 1));
                else qWarning("Invalid embedded WebView bridge request.");
                if (!self) return;
                if (!m_channel.sendUiPayload(webViewReplyOperation, token, result)
                        && !m_channel.sendUiPayload(webViewReplyOperation, token, QString()))
                    qWarning("Embedded WebView bridge failure could not be returned.");
            });
            return;
        }
        if (number(message, "operation", MEGLER_UI_WEBVIEW_PROFILE_REQUEST, MEGLER_UI_WEBVIEW_PROFILE_REQUEST, &operation)
                && number(message, "id", 1, 2147483647, &id) && id == int(id) && reply.isString())
            m_player->nativeWebViewProfileResult(int(id), reply.toString());
        else qWarning("Invalid embedded WebView profile result.");
        return;
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (type == QLatin1String("gpuConnect")) {
        const QString endpoint = message.value(QStringLiteral("endpoint")).toString();
        const QJsonValue sceneValue = message.value(QStringLiteral("nativeScene"));
        if (!sceneValue.isUndefined() && !sceneValue.isBool()) {
            emit failed(tr("Invalid embedded native scene negotiation."));
            return;
        }
        const bool nativeScene = sceneValue.toBool(false);
        QString error;
        if (endpoint.isEmpty() || !m_gpuTransport.connectTo(endpoint, getppid(), &error)) {
            if (nativeScene) {
                emit failed(error.isEmpty() ? tr("The native scene GPU channel is unavailable.") : error);
                return;
            }
            qWarning().noquote() << "Embedded GPU channel unavailable; using CPU presentation:"
                                 << (error.isEmpty() ? QStringLiteral("missing endpoint") : error);
        } else {
            m_player->setRemoteGpuCanvasPresentation(presentGpuCanvas,
                                                      this, &m_gpuTransport);
            if (nativeScene) {
                if (m_sceneSender) {
                    emit failed(tr("The native scene was negotiated twice."));
                    return;
                }
                m_sceneSender.reset(new EmbeddedSceneSender(&m_gpuTransport));
                connect(m_sceneSender.get(), &EmbeddedSceneSender::sceneReady, this,
                        [this](const QByteArray &data, quint64 surfaceEpoch) {
                    if (!m_channel.sendScene(data, surfaceEpoch))
                        emit failed(tr("Could not send the embedded native scene."));
                });
                connect(m_sceneSender.get(), &EmbeddedSceneSender::failed, this,
                        [this](const QString &reason) { emit failed(reason); });
                m_player->setRemoteNativeSceneRequested(true);
                m_nativeSceneHistoryAsync.storeRelease(1);
                qInfo("Embedded native scene: asynchronous resource transport enabled");
            }
            qInfo("Embedded worker authenticated a GPU channel to its parent");
            emit gpuChannelConnected();
        }
        maybeStart();
    } else if (type == QLatin1String("sceneAck")) {
        const QJsonValue accepted = message.value(QStringLiteral("accepted"));
        if (!m_sceneSender || !accepted.isBool() || !accepted.toBool() ||
            !m_sceneSender->acknowledge()) {
            const QString reason = message.value(QStringLiteral("error")).toString();
            emit failed(reason.isEmpty() ? tr("Invalid or rejected native scene acknowledgment.") : reason);
        } else sendBackHistoryWhenReady();
    } else
#endif
    if (type == QLatin1String("sharedFrames")) {
        m_channel.useSharedFrames(message.value(QStringLiteral("path")).toString());
    } else if (type == QLatin1String("retryFrameInline")) {
        if (m_frameOutstanding) {
            m_channel.disableSharedFrames();
            m_frameOutstanding = false;
            m_sentFrameKey = 0;
            m_framePending = true;
            sendFrame();
        }
    } else if (type == QLatin1String("frameAck")) {
        m_frameOutstanding = false;
        sendFrame();
        sendBackHistoryWhenReady();
    } else if (type == QLatin1String("historyPrepared")) {
        double request;
        const QJsonValue asynchronous = message.value(QStringLiteral("async"));
        if (!number(message, "request", 1, 2147483647, &request) || request != int(request) ||
            (!asynchronous.isUndefined() && !asynchronous.isBool())) {
            qWarning("Invalid embedded Back history acknowledgment.");
            return;
        }
        if (asynchronous.toBool(false)) {
            bool matched = false;
            bool releaseHold = false;
            {
                QMutexLocker lock(&m_historyMutex);
                if (m_asyncBackHistoryActive == int(request)) {
                    m_asyncBackHistoryActive = 0;
                    releaseHold = m_asyncBackHistoryActiveHold;
                    m_asyncBackHistoryActiveHold = false;
                    matched = true;
                }
            }
            if (matched) {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
                if (releaseHold) m_player->releaseNativeSceneHold();
#else
                Q_UNUSED(releaseHold);
#endif
                processAsyncBackHistory();
            } else {
                qWarning("Stale asynchronous embedded Back history acknowledgment.");
            }
            return;
        }
        QMutexLocker lock(&m_historyMutex);
        if (m_historyWaiting == int(request)) {
            m_historyAcknowledged = true;
            m_historyWait.wakeAll();
        } else {
            qWarning("Stale embedded Back history acknowledgment.");
        }
    } else if (type == QLatin1String("theme")) {
        const QColor accent(message.value(QStringLiteral("accent")).toString());
        if (accent.isValid()) m_player->setSystemTheme(message.value(QStringLiteral("dark")).toBool(), accent);
    } else if (type == QLatin1String("viewport") &&
               number(message, "width", 1, 8192, &a) && number(message, "height", 1, 8192, &b) &&
               number(message, "ratio", 0.1, 8, &c)) {
        int viewportRotation = -1;
        if (message.contains(QStringLiteral("rotation"))) {
            double rotation;
            if (!number(message, "rotation", 0, 3, &rotation) || rotation != int(rotation)) {
                qWarning() << "Invalid embedded viewport rotation";
                return;
            }
            viewportRotation = int(rotation);
        }
        double surfaceEpoch = 0;
        if (message.contains(QStringLiteral("surfaceEpoch")) &&
            (!number(message, "surfaceEpoch", 0, 2147483647, &surfaceEpoch) ||
             surfaceEpoch != int(surfaceEpoch))) {
            qWarning("Invalid embedded surface epoch.");
            return;
        }
        if (message.contains(QStringLiteral("forceFrame")) &&
            !message.value(QStringLiteral("forceFrame")).isBool()) {
            qWarning("Invalid embedded surface frame request.");
            return;
        }
        {
            QMutexLocker lock(&m_orientationMutex);
            const quint64 previousSequence = m_player->coreSurfaceSequence();
            m_player->setViewport(a, b, c, viewportRotation);
            if (message.value(QStringLiteral("forceFrame")).toBool() &&
                previousSequence == m_player->coreSurfaceSequence() && megler_running() &&
                !mg_run_request_surface_frame())
                qWarning("Cannot request an embedded orientation frame.");
            m_orientationEpoch = quint64(surfaceEpoch);
            m_orientationSurfaceSequence = m_orientationEpoch ? m_player->coreSurfaceSequence() : 0;
        }
        m_haveViewport = true;
        maybeStart();
    } else if (type == QLatin1String("touch") &&
               number(message, "phase", 0, 3, &a) && number(message, "x", 0, 8192, &b) &&
               number(message, "y", 0, 8192, &c)) {
        double pointer = 1;
        if (a != int(a) || (message.contains(QStringLiteral("pointer")) &&
            (!number(message, "pointer", 0, 15, &pointer) || pointer != int(pointer)))) {
            qWarning("Invalid embedded touch pointer.");
            return;
        }
        m_player->touch(int(a), float(b), float(c), int(pointer));
    } else if (type == QLatin1String("scroll")) {
        double x, y, vertical, horizontal;
        int meta;
        if (!number(message, "x", 0, 8192, &x) || !number(message, "y", 0, 8192, &y) ||
            !number(message, "vertical", -100000, 100000, &vertical) ||
            !number(message, "horizontal", -100000, 100000, &horizontal) ||
            !pointerMeta(message, &meta)) {
            qWarning("Invalid embedded scroll event.");
            return;
        }
        if (!m_stopping && !m_windowPaused)
            m_player->scroll(float(x), float(y), float(vertical), float(horizontal), meta);
    } else if (type == QLatin1String("hover")) {
        const QJsonValue leaving = message.value(QStringLiteral("leaving"));
        double x, y;
        int meta;
        if (!leaving.isBool() || !number(message, "x", 0, 8192, &x) ||
            !number(message, "y", 0, 8192, &y) || !pointerMeta(message, &meta)) {
            qWarning("Invalid embedded hover event.");
            return;
        }
        if (!m_stopping && !m_windowPaused) m_player->hover(leaving.toBool(), float(x), float(y), meta);
    } else if (type == QLatin1String("back")) {
        m_player->back();
    } else if (type == QLatin1String("gestureBack")) {
        double request;
        if (!number(message, "request", 1, 2147483647, &request) || request != int(request)) {
            qWarning("Invalid embedded gesture Back request.");
            return;
        }
        const int id = int(request);
        if (m_stopping || m_gestureBackRequest) {
            qWarning("Embedded gesture Back request rejected while another request is active.");
            command(QStringLiteral("gestureBackResult"), QJsonObject{{QStringLiteral("request"), id},
                    {QStringLiteral("result"), -1}});
        } else {
            m_gestureBackRequest = id;
            if (!m_player->requestGestureBack()) {
                m_gestureBackRequest = 0;
                qWarning("Embedded gesture Back request was not accepted.");
                command(QStringLiteral("gestureBackResult"), QJsonObject{{QStringLiteral("request"), id},
                        {QStringLiteral("result"), -1}});
            }
        }
    } else if (type == QLatin1String("endGestureFrameWait")) {
        m_player->endGestureFrameWait();
    } else if (type == QLatin1String("storeCloseWhenIdle")) {
        double request;
        if (!m_storeExporter || !number(message, "request", 1, 2147483647, &request) || request != int(request)) {
            qWarning("Invalid Store auto-close request.");
            return;
        }
        m_storeCloseRequest = int(request);
        m_storeCloseBlockReason = -1;
        m_storeObservedActivity = megler_store_idle_snapshot();
        m_storeCloseTimer.start();
        checkStoreAutoClose();
    } else if (type == QLatin1String("storeCloseCommit")) {
        double request;
        if (!number(message, "request", 1, 2147483647, &request) || request != int(request) ||
            int(request) != m_storeCloseRequest || m_stopping) return;
        const uint64_t activity = megler_store_idle_snapshot();
        if (!m_storeExporter || !m_player->notificationActivityKnown() || activity == UINT64_MAX ||
            activity != m_storeObservedActivity || m_player->hasActiveNotifications() ||
            m_storeExporter->hasPendingRequests() || m_player->hasRecentTransfer() ||
            m_picker->hasPendingUninstall() ||
            !megler_store_idle_commit(activity)) {
            m_storeObservedActivity = megler_store_idle_snapshot();
            m_storeCloseTimer.start();
            return;
        }
        m_storeCloseRequest = 0;
        command(QStringLiteral("storeCloseAccepted"), QJsonObject{{QStringLiteral("request"), int(request)}});
        m_stopping = true;
        m_player->close();
    } else if (type == QLatin1String("cancelStoreClose")) {
        m_storeCloseRequest = 0;
        m_storeCloseTimer.stop();
    } else if (type == QLatin1String("windowPaused")) {
        const QJsonValue paused = message.value(QStringLiteral("paused"));
        if (!paused.isBool()) {
            qWarning("Invalid embedded window pause state.");
            return;
        }
        m_windowPaused = paused.toBool();
        syncWindowPaused();
    } else if (type == QLatin1String("stop")) {
        m_stopping = true;
        m_player->close();
    } else if (type == QLatin1String("uiReady")) {
        m_uiReady = message.value(QStringLiteral("ready")).toBool();
        m_picker->setPickerCapabilities(message.value(QStringLiteral("pickerMultiple")).toBool(false),
                                        message.value(QStringLiteral("pickerPhoto")).toBool(false));
        m_picker->setUiReady(m_uiReady);
        maybeStart();
    } else if (type == QLatin1String("nativeUiReady")) {
        const QJsonValue ready = message.value(QStringLiteral("ready"));
        if (ready.isBool()) m_player->setNativeUiReady(ready.toBool());
        else qWarning("Invalid embedded native UI readiness.");
    } else if (type == QLatin1String("nativeUiClosed")) {
        double id;
        if (number(message, "id", 1, 2147483647, &id) && id == int(id))
            m_player->nativeUiClosed(int(id));
        else qWarning("Invalid embedded native UI closure.");
    } else if (type == QLatin1String("nativeUiTextAction")) {
        double id;
        const QJsonValue payload = message.value(QStringLiteral("payload"));
        if (number(message, "id", 1, 2147483647, &id) && id == int(id) && payload.isString()
                && payload.toString().toUtf8().size() <= MEGLER_UI_MAX_PAYLOAD_BYTES) {
            if (!m_player->nativeUiTextAction(int(id), payload.toString()))
                qWarning("Embedded native text action was not accepted.");
        } else qWarning("Invalid embedded native text action.");
    } else if (type == QLatin1String("nativeUiAction")) {
        double id, action, value;
        if (number(message, "id", 1, 2147483647, &id) && id == int(id)
                && number(message, "action", 1, MEGLER_UI_WEBVIEW_PROFILE, &action) && action == int(action)
                && (action <= MEGLER_UI_FAILED || action == MEGLER_UI_WEBVIEW_PROFILE)
                && number(message, "value", -2147483648.0, 2147483647, &value) && value == int(value)) {
            if (!m_player->nativeUiAction(int(id), int(action), int(value)))
                qWarning("Embedded native UI action was not accepted.");
        } else qWarning("Invalid embedded native UI action.");
    } else if (type == QLatin1String("uninstallClosed")) {
        const QString packageName = message.value(QStringLiteral("package")).toString();
        if (StandaloneDiagnosticRegistry::validPackage(packageName)) {
            if (!m_picker->completeUninstall(packageName) &&
                !m_channel.send(QJsonObject{{QStringLiteral("type"), QStringLiteral("uninstallCheckFailed")},
                                            {QStringLiteral("package"), packageName}}))
                qWarning("ACL uninstall: cannot report check failure");
        }
        else qWarning("Invalid embedded uninstall dialog completion.");
    } else if (type == QLatin1String("selected")) {
        m_picker->selected(message.value(QStringLiteral("token")).toString(), message.value(QStringLiteral("path")).toString());
    } else if (type == QLatin1String("selectedMany")) {
        const QJsonValue pathsValue = message.value(QStringLiteral("paths"));
        QStringList paths;
        if (!pathsValue.isArray()) {
            m_picker->showFailed(message.value(QStringLiteral("token")).toString());
            return;
        }
        for (const QJsonValue &value : pathsValue.toArray()) {
            if (!value.isString()) {
                m_picker->showFailed(message.value(QStringLiteral("token")).toString());
                return;
            }
            paths << value.toString();
        }
        m_picker->selectedMany(message.value(QStringLiteral("token")).toString(), paths);
    } else if (type == QLatin1String("validatePhoto")) {
        m_picker->validatePhoto(message.value(QStringLiteral("token")).toString(), message.value(QStringLiteral("path")).toString());
    } else if (type == QLatin1String("confirmPhoto")) {
        m_picker->confirmPhoto(message.value(QStringLiteral("token")).toString());
    } else if (type == QLatin1String("canceled")) {
        m_picker->canceled(message.value(QStringLiteral("token")).toString());
    } else if (type == QLatin1String("pickerFailed")) {
        m_picker->showFailed(message.value(QStringLiteral("token")).toString());
    } else if (type == QLatin1String("text")) {
        const QByteArray text = message.value(QStringLiteral("text")).toString().toUtf8();
        megler_text_commit(text.constData());
    } else if (type == QLatin1String("textKey") && number(message, "key", 0, 100, &a)) {
        megler_text_key(int(a));
    } else if (type == QLatin1String("keyboardClosed")) {
        megler_keyboard_closed();
    } else if (type == QLatin1String("keyboardHeight") && number(message, "height", 0, 8192, &a)) {
        megler_keyboard_height(int(a));
    } else {
        qWarning("Invalid embedded preview command.");
    }
}
