#ifndef ANDROID_COMPATIBILITY_LAYER_EMBEDDED_SCENE_SENDER_H
#define ANDROID_COMPATIBILITY_LAYER_EMBEDDED_SCENE_SENDER_H

#include "embedded_gpu_transport.h"
#include "preview_scene_frame.h"
#include "preview_scene_wire.h"

#include <QMutex>
#include <QObject>
#include <QWaitCondition>
#include <functional>
#include <thread>

class EmbeddedSceneSender : public QObject
{
    Q_OBJECT
public:
    // Called on the encoder thread. Return only after delivery is acknowledged;
    // false permanently stops this sender. Callbacks must have bounded waits.
    using DirectDelivery = std::function<bool(const QByteArray &, quint64, quint64, quint64, QString *)>;
    explicit EmbeddedSceneSender(EmbeddedGpuTransport *transport, QObject *parent = nullptr,
                                 const DirectDelivery &directDelivery = {},
                                 const std::function<void(const QString &)> &directFailure = {});
    ~EmbeddedSceneSender() override;
    bool submit(const PreviewSceneFrame &commands, int width, int height,
                quint64 channel = 0, quint64 generation = 0, quint64 surfaceEpoch = 0);
    bool acknowledge();
    bool idle();
    void stop();

signals:
    void sceneReady(const QByteArray &data, quint64 surfaceEpoch);
    void failed(const QString &reason);

private slots:
    void finishEncoding(const QByteArray &data, const QString &error, quint64 surfaceEpoch);

private:
    void run();
    EmbeddedGpuTransport *m_transport;
    QMutex m_mutex;
    QWaitCondition m_condition;
    PreviewSceneFrame m_pending;
    int m_width = 0;
    int m_height = 0;
    quint64 m_channel = 0;
    quint64 m_generation = 0;
    quint64 m_surfaceEpoch = 0;
    DirectDelivery m_directDelivery;
    std::function<void(const QString &)> m_directFailure;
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
