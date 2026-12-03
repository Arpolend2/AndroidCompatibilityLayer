#include "embedded_scene_sender.h"
#include "preview_scene_wire.h"

#include <QDebug>
#include <QHash>
#include <QMetaObject>
#include <QMutexLocker>
#include <QSet>

EmbeddedSceneSender::EmbeddedSceneSender(EmbeddedGpuTransport *transport, QObject *parent)
    : QObject(parent), m_transport(transport), m_thread(&EmbeddedSceneSender::run, this)
{
}

EmbeddedSceneSender::~EmbeddedSceneSender()
{
    stop();
}

bool EmbeddedSceneSender::submit(const PreviewSceneFrame &commands, int width, int height)
{
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096) return false;
    QMutexLocker lock(&m_mutex);
    if (m_stopping || m_failed) return false;
    m_pending = commands;
    m_width = width;
    m_height = height;
    m_hasPending = true;
    m_condition.wakeOne();
    return true;
}

bool EmbeddedSceneSender::acknowledge()
{
    QMutexLocker lock(&m_mutex);
    if (m_stopping || m_failed || !m_waitingForAck || !m_readyForAck) return false;
    m_waitingForAck = false;
    m_readyForAck = false;
    m_condition.wakeOne();
    return true;
}

bool EmbeddedSceneSender::idle()
{
    QMutexLocker lock(&m_mutex);
    return !m_stopping && !m_failed && !m_hasPending && !m_waitingForAck;
}

void EmbeddedSceneSender::stop()
{
    {
        QMutexLocker lock(&m_mutex);
        if (m_stopping) return;
        m_stopping = true;
        m_hasPending = false;
        m_pending.clear();
        m_condition.wakeOne();
    }
    if (m_transport) m_transport->closePeer();
    if (m_thread.joinable()) m_thread.join();
}

void EmbeddedSceneSender::run()
{
    for (;;) {
        PreviewSceneFrame frame;
        int width = 0, height = 0;
        {
            QMutexLocker lock(&m_mutex);
            while (!m_stopping && (!m_hasPending || m_waitingForAck || m_failed))
                m_condition.wait(&m_mutex);
            if (m_stopping) return;
            frame.swap(m_pending);
            width = m_width;
            height = m_height;
            m_hasPending = false;
            m_waitingForAck = true;
        }

        QByteArray data;
        QString error;
        QHash<const PreviewSceneEglFrame *, quint64> tokens;
        QSet<const PreviewSceneEglFrame *> unavailable;
        PreviewSceneFrame supported;
        supported.reserve(frame.size());
        for (const PreviewSceneCommand &command : frame) {
            if (command.type != PreviewSceneCommand::EglTexture || !command.eglFrame) {
                supported.append(command);
                continue;
            }
            const auto &source = command.eglFrame;
            if (unavailable.contains(source.get())) continue;
            if (tokens.contains(source.get())) {
                supported.append(command);
                continue;
            }
            AuroraDmaBufFrame resource;
            QString exportError;
            if (!EmbeddedGpuTransport::exportSceneFrame(source->frame, &resource, &exportError)) {
                if (!m_exportFailureLogged) {
                    qWarning().noquote() << "Embedded native scene texture omitted:" << exportError;
                    m_exportFailureLogged = true;
                }
                unavailable.insert(source.get());
                continue;
            }
            if (!m_transport || !m_transport->sendFrame(resource, &error)) {
                if (error.isEmpty()) error = tr("The native scene GPU channel is unavailable.");
                break;
            }
            tokens.insert(source.get(), resource.id);
            supported.append(command);
        }
        if (unavailable.isEmpty()) m_exportFailureLogged = false;
        const auto token = [&tokens](const PreviewSceneEglFramePtr &source) {
            return tokens.value(source.get());
        };
        QString encodeError;
        if (error.isEmpty() && !PreviewSceneWire::encode(supported, width, height, token, &data,
                                                        &encodeError, &m_images))
            error = encodeError;
        if (!QMetaObject::invokeMethod(this, "finishEncoding", Qt::QueuedConnection,
                                       Q_ARG(QByteArray, data), Q_ARG(QString, error))) {
            QMutexLocker lock(&m_mutex);
            m_failed = true;
            qWarning("Cannot deliver the embedded native scene encoder result.");
        }
    }
}

void EmbeddedSceneSender::finishEncoding(const QByteArray &data, const QString &error)
{
    {
        QMutexLocker lock(&m_mutex);
        if (m_stopping) return;
        if (!error.isEmpty()) {
            m_failed = true;
            m_pending.clear();
            m_hasPending = false;
        } else m_readyForAck = true;
    }
    if (!error.isEmpty()) emit failed(error);
    else emit sceneReady(data);
}
