#ifndef ANDROID_COMPATIBILITY_LAYER_STANDALONE_CLEANUP_H
#define ANDROID_COMPATIBILITY_LAYER_STANDALONE_CLEANUP_H

#include "standalone_install_status.h"

#include <QByteArray>
#include <QStringList>
#include <QThread>

#include <functional>

class StandaloneCleanup : public QThread
{
public:
    using Status = StandaloneInstallStatus::State;
    using StatusReader = std::function<Status(const QString &)>;
    using DetachedCallback = std::function<void(const QString &)>;
    enum class Result { Unchanged, Observed, Removed, Unavailable, Failed };

    StandaloneCleanup(const QString &appsRoot, const QString &descriptionsRoot,
                      const QString &stateRoot, const QString &organizationRoot, const QByteArray &certificate,
                      DetachedCallback detached = {});
    static Result process(const QString &appsRoot, const QString &descriptionsRoot,
                          const QString &stateRoot, const QString &package,
                          const StatusReader &status, QString *error, const DetachedCallback &detached = {});

    QStringList removed;
    QStringList errors;
    int observed = 0;
    bool unavailable = false;

protected:
    void run() override;

private:
    QString m_appsRoot;
    QString m_descriptionsRoot;
    QString m_stateRoot;
    QString m_organizationRoot;
    QByteArray m_certificate;
    DetachedCallback m_detached;
};

#endif
