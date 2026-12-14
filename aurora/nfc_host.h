#pragma once

#include "../core/include/megler.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QElapsedTimer>
#include <QMap>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QWaitCondition>
#include <functional>

class AuroraNfcHost : public QObject {
    Q_OBJECT
public:
    typedef std::function<void(const megler_nfc_event &)> EventSink;
    explicit AuroraNfcHost(const QDBusConnection &bus, const QString &service,
                           const EventSink &sink, QObject *parent = nullptr,
                           const QString &ownedConnectionName = QString());
    megler_nfc_host callbacks();
    void shutdown();

signals:
    void readerRequested(bool enabled);
    void transceiveRequested(int tag, int request, int kind, const QByteArray &data);
    void writeRequested(int tag, int request, const QByteArray &data);

private slots:
    void tagRemoved(const QDBusMessage &message);

private:
    struct Tag {
        int id = 0;
        int technologies = 0;
        int ndefType = -1;
        int version = 0;
        int ndefOffset = 0;
        int ndefCapacity = 0;
        bool ndefWritable = false;
        bool ndefKnown = false;
        bool writing = false;
        QByteArray uid;
        int sak = -1;
        QByteArray iso;
        QByteArray ndef;
        QList<QDBusObjectPath> records;
        int recordIndex = 0;
        bool published = false;
    };
    void poll();
    void processAdapter(const QDBusMessage &reply);
    void updateTags(const QList<QDBusObjectPath> &paths);
    void readTag(const QString &path, int id);
    void readRecord(const QString &path, int id);
    void probeType2(const QString &path, int id, bool acquired, const std::function<void()> &done);
    void writeNdef(int tag, int request, const QByteArray &data);
    void finishWrite(const QString &path, int tag, int request, bool acquire2, int status);
    void publishTag(const QString &path, int id);
    void updateMode();
    void transceive(int tag, int request, int kind, const QByteArray &data);
    void complete(int tag, int request, int kind, int status, const QByteArray &data = QByteArray());
    void call(const QString &path, const QString &interface, const QString &method,
              const QVariantList &args, const std::function<void(const QDBusMessage &)> &done);
    QString pathForTag(int id) const;
    bool currentTag(const QString &path, int id) const;
    void setState(int state, int features);

    QDBusConnection m_bus;
    QString m_service;
    QString m_ownedConnectionName;
    EventSink m_sink;
    QTimer m_timer;
    QMutex m_mutex;
    QWaitCondition m_stateReady;
    int m_state = MEGLER_NFC_NONE;
    int m_features = 0;
    bool m_stateKnown = false;
    QString m_adapter;
    QMap<QString, Tag> m_tags;
    int m_nextTag = 1;
    bool m_reader = false;
    bool m_modePending = false;
    QElapsedTimer m_modeRetry;
    uint m_modeId = 0;
    bool m_pollPending = false;
    bool m_stopped = false;
    QString m_lastError;
};

megler_nfc_host auroraNfcHost();
void auroraNfcShutdown();
