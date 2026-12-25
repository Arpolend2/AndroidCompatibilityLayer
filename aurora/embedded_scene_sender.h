#ifndef ANDROID_COMPATIBILITY_LAYER_EMBEDDED_SCENE_SENDER_H
#define ANDROID_COMPATIBILITY_LAYER_EMBEDDED_SCENE_SENDER_H

#include "embedded_gpu_transport.h"
#include "preview_scene_frame.h"
#include "preview_scene_wire.h"

#include <QMutex>
#include <QObject>
#include <QWaitCondition>
#include <thread>

class EmbeddedSceneSender : public QObject
{
    Q_OBJECT
public:
    explicit EmbeddedSceneSender(EmbeddedGpuTransport *transport, QObject *parent = nullptr);
    ~EmbeddedSceneSender() override;
    bool submit(const PreviewSceneFrame &commands, int width, int height);
    bool acknowledge();
    bool idle();
    void stop();

signals:
    void sceneReady(const QByteArray &data);
    void failed(const QString &reason);

private slots:
    void finishEncoding(const QByteArray &data, const QString &error);

private:
    void run();
    EmbeddedGpuTransport *m_transport;
    QMutex m_mutex;
    QWaitCondition m_condition;
    PreviewSceneFrame m_pending;
    int m_width = 0;
    int m_height = 0;
    bool m_hasPending = false;
    bool m_waitingForAck = false;
    bool m_readyForAck = false;
    bool m_failed = false;
    bool m_stopping = false;
    bool m_exportFailureLogged = false;
    bool m_gbmExportLogged = false;
    // Used only by the encoder thread; mirrors the receiver's bitmap cache.
    PreviewSceneWire::EncoderImages m_images;
    std::thread m_thread;
};

#endif
