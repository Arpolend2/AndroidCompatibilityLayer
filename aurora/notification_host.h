#ifndef ANDROID_COMPATIBILITY_LAYER_NOTIFICATION_HOST_H
#define ANDROID_COMPATIBILITY_LAYER_NOTIFICATION_HOST_H

#include "../core/include/megler.h"

#include <QMap>
#include <QAtomicInt>
#include <QElapsedTimer>
#include <QMutex>
#include <QObject>
#include <QPair>
#include <QString>
#include <QVariantList>

class QDBusMessage;

class NotificationHost : public QObject
{
    Q_OBJECT
public:
    explicit NotificationHost(QObject *parent = nullptr);
    megler_notification_host host();
    Q_INVOKABLE QVariantList coverNotifications() const;
    QVariantList activeTransfers() const;
    bool hasActiveTransfers() const;
    bool hasRecentTransfer() const;

signals:
    void coverNotificationsChanged();
    void activeTransfersChanged();

private slots:
    void notificationClosed(uint id, uint reason, const QDBusMessage &message);
    void notificationOwnerChanged(const QString &name, const QString &oldOwner, const QString &newOwner);

private:
    static bool MEGLER_CB send(void *user, int operation, const char *package,
                               const char *tag, int id, const char *title, const char *body);
    static bool MEGLER_CB sendDetailed(void *user, const char *package, const char *tag, int id,
                                       const char *title, const char *body, int flags, int max,
                                       int progress, bool indeterminate, int importance, bool silent);
    static bool MEGLER_CB sendVisible(void *user, const char *package, const char *tag, int id,
                                      const char *title, const char *body, int flags, int max,
                                      int progress, bool indeterminate, int importance, bool silent,
                                      int visibility);
    bool process(int operation, const char *package, const char *tag, int id,
                 const char *title, const char *body, int flags = 0, int max = 0,
                 int progress = 0, bool indeterminate = false, int importance = -1,
                 bool silent = false, int visibility = 0);
    void coverChanged();

    mutable QMutex m_mutex;
    QString m_package;
    QString m_owner;
    QMap<QPair<QString, int>, uint> m_ids;
    QMap<QPair<QString, int>, QVariantMap> m_coverNotifications;
    QMap<QPair<QString, int>, QVariantMap> m_activeTransfers;
    QAtomicInt m_activeTransferCount = 0;
    QElapsedTimer m_lastTransferFinished;
};

#endif
