#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_EXTERNAL_APK_INSTALL_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_EXTERNAL_APK_INSTALL_H

#include "install_request_prepare.h"
#include <QObject>
#include <functional>

class InstallRequestCommit;
class ExternalApkCommitWorker;

class ExternalApkInstall : public QObject
{
    Q_OBJECT
public:
    explicit ExternalApkInstall(const QString &storeRoot, QObject *parent = nullptr);
    ~ExternalApkInstall() override;

    bool start(const QString &path, QString *error, const QString &expectedPackage = QString(),
               bool allowUpdate = false, bool storeHandoff = false);
    bool busy() const;
    bool isUpdate() const { return m_updating; }
    bool installedStandaloneRpm() const { return m_standaloneUpdate; }
    bool waitingForStandaloneRpm(const QString &package) const;
    void cancel();
    void decision(bool accepted);
    void unavailable();
    void standaloneRpmBuilt(const QString &path);
    void standaloneRpmFailed(const QString &message);
    void standaloneRpmPublished(const QString &package);
    bool standaloneRpmHandoffFailed(const QString &message);
    bool standaloneRpmWaitTimedOut(const QString &package, const QString &message);
    void setUpdateGuard(const std::function<bool(const QString &, const QString &, QString *, bool *)> &guard) { m_updateGuard = guard; }

signals:
    void confirmationRequested(const QString &label, const QString &packageName, quint32 version);
    void versionBlocked(const QString &message);
    void standaloneRpmRequested(const QString &package, int snapshotFd);
    void standaloneRpmReady(const QString &package, const QString &path);
    void standaloneRpmCanceled();
    void standaloneRpmDiscard(const QString &path);
    void finished(bool installed, const QString &message, const QString &package, const QByteArray &fingerprint);

private:
    void ready(quint64 id);
    void staged();
    void committed();
    void finish(bool installed, const QString &message, const QString &package = QString(),
                const QByteArray &fingerprint = QByteArray());

    QString m_storeRoot;
    QString m_expectedPackage;
    InstallRequestPrepare m_prepare;
    InstallRequestCommit *m_commit;
    ExternalApkCommitWorker *m_commitWorker = nullptr;
    bool m_active;
    bool m_prompting;
    bool m_allowUpdate;
    bool m_updating;
    bool m_cancelRequested = false;
    enum class StandaloneState { None, Building, Preparing, Waiting };
    StandaloneState m_standaloneState = StandaloneState::None;
    bool m_standaloneUpdate = false;
    QString m_standaloneRpmPath;
    std::function<bool(const QString &, const QString &, QString *, bool *)> m_updateGuard;
};

#endif
