#include "embedded_scene_sender.h"
#include "preview_scene_wire.h"

#include <QDebug>
#include <QHash>
#include <QMetaObject>
#include <QMutexLocker>
#include <QSet>

namespace {
bool exportSceneWithGbm(const AuroraEglFrame &source, AuroraDmaBufFrame *frame, QString *error)
{
    if (source.display == EGL_NO_DISPLAY || source.image == EGL_NO_IMAGE_KHR ||
        source.fence == EGL_NO_SYNC_KHR || source.width <= 0 || source.height <= 0 ||
        eglGetCurrentContext() != EGL_NO_CONTEXT) {
        if (error) *error = QStringLiteral("Invalid native scene frame or encoder EGL context.");
        return false;
    }

    const EGLenum previousApi = eglQueryAPI();
    const EGLint configAttrs[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE
    };
    const EGLint contextAttrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    const EGLint surfaceAttrs[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
    EGLConfig config = nullptr;
    EGLint count = 0;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    GLuint texture = 0;
    bool ok = false;
    if (!eglBindAPI(EGL_OPENGL_ES_API) ||
        !eglChooseConfig(source.display, configAttrs, &config, 1, &count) || count != 1) {
        if (error) *error = QStringLiteral("Could not select an EGL configuration for scene export.");
    } else if ((context = eglCreateContext(source.display, config, EGL_NO_CONTEXT, contextAttrs)) == EGL_NO_CONTEXT ||
               (surface = eglCreatePbufferSurface(source.display, config, surfaceAttrs)) == EGL_NO_SURFACE ||
               !eglMakeCurrent(source.display, surface, surface, context)) {
        if (error) *error = QStringLiteral("Could not create an EGL context for scene export.");
    } else if (!(texture = aurora_egl_frame_import(&source))) {
        if (error) *error = QStringLiteral("Could not import the native scene EGL image for GPU export.");
    } else {
        ok = EmbeddedGpuTransport::copySceneTextureToGbm(texture, source.width, source.height, frame, error);
    }
    if (texture) glDeleteTextures(1, &texture);
    bool cleanupOk = true;
    if (eglGetCurrentContext() == context && context != EGL_NO_CONTEXT &&
        !eglMakeCurrent(source.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT)) {
        qWarning("Could not release the native scene export EGL context.");
        cleanupOk = false;
    }
    if (surface != EGL_NO_SURFACE && !eglDestroySurface(source.display, surface)) {
        qWarning("Could not destroy the native scene export EGL surface.");
        cleanupOk = false;
    }
    if (context != EGL_NO_CONTEXT && !eglDestroyContext(source.display, context)) {
        qWarning("Could not destroy the native scene export EGL context.");
        cleanupOk = false;
    }
    if (!eglBindAPI(previousApi)) {
        qWarning("Could not restore the encoder thread's EGL API.");
        cleanupOk = false;
    }
    if (!cleanupOk && ok) {
        frame->close();
        if (error) *error = QStringLiteral("Could not clean up the native scene export EGL context.");
        return false;
    }
    return ok;
}
}

EmbeddedSceneSender::EmbeddedSceneSender(EmbeddedGpuTransport *transport, QObject *parent,
                                         const DirectDelivery &directDelivery,
                                         const std::function<void(const QString &)> &directFailure)
    : QObject(parent), m_transport(transport), m_directDelivery(directDelivery), m_directFailure(directFailure),
      m_thread(&EmbeddedSceneSender::run, this)
{
}

EmbeddedSceneSender::~EmbeddedSceneSender()
{
    stop();
}

bool EmbeddedSceneSender::submit(const PreviewSceneFrame &commands, int width, int height,
                                 quint64 channel, quint64 generation, quint64 surfaceEpoch)
{
    if (width <= 0 || height <= 0 || width > 4096 || height > 4096 ||
        bool(channel) != bool(generation) ||
        (m_directDelivery ? !channel : channel != 0)) return false;
    QMutexLocker lock(&m_mutex);
    if (m_stopping || m_failed) return false;
    m_pending = commands;
    m_width = width;
    m_height = height;
    m_channel = channel;
    m_generation = generation;
    m_surfaceEpoch = surfaceEpoch;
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
        quint64 channel = 0, generation = 0, surfaceEpoch = 0;
        {
            QMutexLocker lock(&m_mutex);
            while (!m_stopping && (!m_hasPending || m_waitingForAck || m_failed))
                m_condition.wait(&m_mutex);
            if (m_stopping) return;
            frame.swap(m_pending);
            width = m_width;
            height = m_height;
            channel = m_channel;
            generation = m_generation;
            surfaceEpoch = m_surfaceEpoch;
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
                QString gbmError;
                if (!exportSceneWithGbm(source->frame, &resource, &gbmError)) {
                    if (m_directDelivery) {
                        error = QStringLiteral("Cannot export a native scene resource: %1; GBM: %2")
                                    .arg(exportError, gbmError);
                        break;
                    }
                    if (!m_exportFailureLogged) {
                        qWarning().noquote() << "Embedded native scene texture omitted:"
                                             << exportError << "GBM:" << gbmError;
                        m_exportFailureLogged = true;
                    }
                    unavailable.insert(source.get());
                    continue;
                }
                if (!m_gbmExportLogged) {
                    qInfo("Embedded native scene: GPU texture copied to a GBM resource");
                    m_gbmExportLogged = true;
                }
            }
            resource.channel = channel;
            resource.generation = generation;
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
                                                        &encodeError, m_directDelivery ? nullptr : &m_images))
            error = encodeError;
        if (m_directDelivery) {
            if (error.isEmpty() && !m_directDelivery(data, channel, generation, surfaceEpoch, &error) && error.isEmpty())
                error = QStringLiteral("Cannot deliver the native scene.");
            {
                QMutexLocker lock(&m_mutex);
                if (m_stopping) return;
                if (!error.isEmpty()) {
                    m_failed = true;
                    m_pending.clear();
                    m_hasPending = false;
                }
                m_waitingForAck = false;
                m_condition.wakeOne();
            }
            if (!error.isEmpty()) {
                qWarning().noquote() << "Native scene delivery failed:" << error;
                if (m_directFailure) m_directFailure(error);
            }
            continue;
        }
        if (!QMetaObject::invokeMethod(this, "finishEncoding", Qt::QueuedConnection,
                                       Q_ARG(QByteArray, data), Q_ARG(QString, error),
                                       Q_ARG(quint64, surfaceEpoch))) {
            QMutexLocker lock(&m_mutex);
            m_failed = true;
            qWarning("Cannot deliver the embedded native scene encoder result.");
        }
    }
}

void EmbeddedSceneSender::finishEncoding(const QByteArray &data, const QString &error, quint64 surfaceEpoch)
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
    else emit sceneReady(data, surfaceEpoch);
}
