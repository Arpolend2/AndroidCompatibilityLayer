#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_APK_BUNDLE_INSTALL_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_APK_BUNDLE_INSTALL_H

#include <QObject>
#include <QProcess>
#include <QString>
#include <functional>

class QTemporaryDir;
class QThread;
class WorkerProcess;
class InstallRequestCommit;

class ApkBundleInstall : public QObject
{
    Q_OBJECT

public:
    ApkBundleInstall(const QString &storeRoot, const QString &androidRoot, int densityDpi,
                     const QString &languages, QObject *parent = nullptr);
    ~ApkBundleInstall() override;

    bool start(const QString &path, QString *error, bool storeHandoff = false,
               const QString &expectedPackage = QString());
    bool busy() const { return m_temporaryDirectory != nullptr || m_standaloneState != StandaloneState::None; }
    void cancel();
    void setLanguages(const QString &languages) { m_languages = languages; }
    void decision(bool accepted);
    void unavailable();
    void standaloneRpmBuilt(const QString &path);
    void standaloneRpmFailed(const QString &message);
    void standaloneRpmPublished(const QString &package);
    bool waitingForStandaloneRpm(const QString &package) const;
    bool standaloneRpmHandoffFailed(const QString &message);
    bool standaloneRpmWaitTimedOut(const QString &package, const QString &message);
    void setUpdateGuard(const std::function<bool(const QString &, const QString &, QString *, bool *)> &guard) { m_updateGuard = guard; }

signals:
    void confirmationRequested(const QString &label, const QString &package, quint32 version);
    void versionBlocked(const QString &message);
    void standaloneRpmRequested(const QString &package, int snapshotFd, const QString &splitDirectory);
    void standaloneRpmReady(const QString &package, const QString &path);
    void standaloneRpmCanceled();
    void standaloneRpmDiscard(const QString &path);
    void finished(bool installed, const QString &message, const QString &package, const QByteArray &fingerprint,
                  bool allowAutomaticRpm);

private:
    void startImporter(const QString &source, const QString &suffix, bool storeHandoff);
    void processFinished(int exitCode, QProcess::ExitStatus status);
    void standaloneBaseStaged();
    void standaloneUpdatePrepared();
    void finish(bool installed, const QString &message);

    QString m_storeRoot;
    QString m_androidRoot;
    int m_densityDpi;
    QString m_languages;
    QTemporaryDir *m_temporaryDirectory;
    WorkerProcess *m_process;
    QThread *m_snapshotWorker = nullptr;
    QThread *m_commitWorker = nullptr;
    InstallRequestCommit *m_commit = nullptr;
    int m_snapshotFd = -1;
    QString m_package;
    QString m_expectedPackage;
    QString m_storeSourceName;
    bool m_prompting = false;
    bool m_storeHandoff = false;
    bool m_inheritSplits = false;
    quint32 m_version = 0;
    int m_expansionCount = 0;
    bool m_updating = false;
    bool m_cancelRequested = false;
    enum class StandaloneState { None, Building, Preparing, Waiting };
    StandaloneState m_standaloneState = StandaloneState::None;
    QString m_standaloneRpmPath;
    QByteArray m_fingerprint;
    std::function<bool(const QString &, const QString &, QString *, bool *)> m_updateGuard;
};

#endif
