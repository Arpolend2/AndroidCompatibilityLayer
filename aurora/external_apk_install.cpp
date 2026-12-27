#include "external_apk_install.h"

#include "external_apk_path.h"
#include "install_request_commit.h"

#include <QDir>
#include <QFileInfo>

namespace {
const quint64 RequestId = 1;
const quint64 MaxApkBytes = 512u * 1024 * 1024;
}

class ExternalApkCommitWorker : public QThread
{
public:
    ExternalApkCommitWorker(InstallRequestCommit *commit, bool allowStandalone, bool prepare,
                            const QString &rpmPath)
        : m_commit(commit), m_allowStandalone(allowStandalone), m_prepare(prepare), m_rpmPath(rpmPath) {}
    bool installed = false;
    bool standaloneRequired = false;
    bool versionRejected = false;
    QString error;

protected:
    void run() override
    {
        if (m_prepare) {
            installed = m_commit->prepareStandaloneUpdate(&error, &versionRejected, m_rpmPath);
        } else {
            installed = m_commit->commit(&error, &versionRejected,
                                         m_allowStandalone ? &standaloneRequired : nullptr);
        }
    }

private:
    InstallRequestCommit *m_commit;
    bool m_allowStandalone, m_prepare;
    QString m_rpmPath;
};

ExternalApkInstall::ExternalApkInstall(const QString &storeRoot, QObject *parent)
    : QObject(parent), m_storeRoot(storeRoot), m_commit(nullptr), m_active(false), m_prompting(false),
      m_allowUpdate(false), m_updating(false)
{
    connect(&m_prepare, &InstallRequestPrepare::ready, this, &ExternalApkInstall::ready);
    connect(&m_prepare, &InstallRequestPrepare::failed, this, [this](quint64 id, const QString &error) {
        if (id == RequestId && m_active) finish(false, error);
    });
    connect(&m_prepare, &InstallRequestPrepare::available, this, [this]() {
        if (m_active && m_cancelRequested && !m_commit)
            finish(false, tr("Installation was canceled."));
    });
}

ExternalApkInstall::~ExternalApkInstall()
{
    if (m_commit) m_commit->cancel();
    if (m_commitWorker) {
        m_commitWorker->wait();
        delete m_commitWorker;
    }
    if (m_commit) {
        m_commit->wait();
        delete m_commit;
    }
}

bool ExternalApkInstall::start(const QString &path, QString *error, const QString &expectedPackage, bool allowUpdate,
                               bool storeHandoff)
{
    if (error) error->clear();
    if (busy() || m_storeRoot.isEmpty()) {
        if (error) *error = tr("Installation is unavailable or busy.");
        return false;
    }
    QString local;
    if (!externalApkPath(path, &local, error)) return false;
    const QFileInfo file(local);
    if (!m_prepare.start(RequestId, file.absolutePath(), local, QStringLiteral("external.apk"), MaxApkBytes, storeHandoff)) {
        if (error) *error = tr("Installation is unavailable or busy.");
        return false;
    }
    m_expectedPackage = expectedPackage;
    m_allowUpdate = allowUpdate;
    m_updating = false;
    m_cancelRequested = false;
    m_standaloneUpdate = false;
    m_standaloneState = StandaloneState::None;
    m_standaloneRpmPath.clear();
    m_active = true;
    return true;
}

bool ExternalApkInstall::busy() const
{
    return m_active || m_commit || m_prepare.busy();
}

bool ExternalApkInstall::waitingForStandaloneRpm(const QString &package) const
{
    const InstallRequestCandidate *candidate = m_prepare.candidate(RequestId);
    return m_active && m_standaloneState == StandaloneState::Waiting &&
        candidate && candidate->package() == package;
}

void ExternalApkInstall::cancel()
{
    if (!m_active || m_cancelRequested) return;
    m_cancelRequested = true;
    if (m_standaloneState == StandaloneState::Building) {
        emit standaloneRpmCanceled();
        delete m_commit;
        m_commit = nullptr;
        finish(false, tr("Installation was canceled."));
        return;
    }
    if (m_standaloneState == StandaloneState::Waiting) {
        delete m_commit;
        m_commit = nullptr;
        finish(false, tr("The request was canceled, but the APK remains blocked because the RPM may still be installed."));
        return;
    }
    if (m_commit) {
        m_commit->cancel();
    } else {
        m_prepare.cancel(RequestId);
    }
}

void ExternalApkInstall::ready(quint64 id)
{
    if (id != RequestId || !m_active) return;
    const InstallRequestCandidate *candidate = m_prepare.candidate(id);
    if (!candidate) {
        finish(false, tr("The requested APK is unavailable."));
        return;
    }
    if (!m_expectedPackage.isEmpty() && candidate->package() != m_expectedPackage) {
        finish(false, tr("The downloaded APK does not contain the expected application."));
        return;
    }
    m_updating = QFileInfo::exists(QDir(m_storeRoot).filePath(
        candidate->package() + QStringLiteral("/active/base.apk")));
    if (m_updating && !m_allowUpdate) {
        finish(false, tr("Updates are not supported."));
        return;
    }
    m_prompting = true;
    emit confirmationRequested(candidate->label(), candidate->package(), candidate->version());
}

void ExternalApkInstall::decision(bool accepted)
{
    if (!m_active || !m_prompting) return;
    m_prompting = false;
    if (!accepted) {
        finish(false, tr("Installation was declined."));
        return;
    }
    const InstallRequestCandidate *candidate = m_prepare.candidate(RequestId);
    if (!candidate) {
        finish(false, tr("The approved APK is unavailable."));
        return;
    }
    m_commit = new InstallRequestCommit(candidate->path(), m_storeRoot, candidate->package(), m_updating);
    if (m_updateGuard) m_commit->setUpdateGuard(m_updateGuard);
    connect(m_commit, &QThread::finished, this, &ExternalApkInstall::staged);
    m_commit->start();
}

void ExternalApkInstall::unavailable()
{
    if (m_active && m_prompting) finish(false, tr("The confirmation window is unavailable."));
}

void ExternalApkInstall::staged()
{
    if (!m_active) return;
    const InstallRequestCandidate *candidate = m_prepare.candidate(RequestId);
    if (!candidate) {
        delete m_commit;
        m_commit = nullptr;
        finish(false, tr("The approved APK is unavailable."));
        return;
    }
    m_commitWorker = new ExternalApkCommitWorker(
        m_commit, m_updating && !m_updateGuard, m_standaloneState == StandaloneState::Preparing,
        m_standaloneRpmPath);
    m_commitWorker->setObjectName(QStringLiteral("externalApkCommitWorker"));
    m_commitWorker->setParent(this);
    connect(m_commitWorker, &QThread::finished, this, &ExternalApkInstall::committed);
    m_commitWorker->start();
}

void ExternalApkInstall::committed()
{
    ExternalApkCommitWorker *worker = m_commitWorker;
    m_commitWorker = nullptr;
    InstallRequestCommit *commit = m_commit;
    const InstallRequestCandidate *candidate = m_prepare.candidate(RequestId);
    const QString package = candidate ? candidate->package() : QString();
    const QByteArray fingerprint = candidate ? candidate->fingerprint() : QByteArray();
    QString error = worker->error;
    const bool preparingStandalone = m_standaloneState == StandaloneState::Preparing;
    const bool installed = m_active && worker->installed && (!preparingStandalone || !m_cancelRequested);
    const bool prepared = worker->installed;
    const bool versionRejected = m_active && worker->versionRejected;
    const bool standaloneRequired = m_active && !m_cancelRequested && worker->standaloneRequired;
    if (!installed && error.isEmpty()) error = commit->error();
    delete worker;
    if (standaloneRequired && candidate && candidate->descriptor() >= 0) {
        qInfo("APK update: stage=building-rpm");
        m_standaloneState = StandaloneState::Building;
        m_standaloneUpdate = true;
        emit standaloneRpmRequested(package, candidate->descriptor());
        return;
    }
    if (preparingStandalone && installed) {
        qInfo("APK update: stage=waiting-rpm");
        m_standaloneState = StandaloneState::Waiting;
        emit standaloneRpmDiscard(m_standaloneRpmPath);
        emit standaloneRpmReady(package, QDir(m_storeRoot).filePath(
            package + QStringLiteral("/.standalone-update/update.rpm")));
        return;
    }
    bool discardRpm = true;
    if (preparingStandalone && prepared && m_cancelRequested) {
        QString cancelError;
        if (!InstallRequestCommit::cancelStandaloneUpdateBeforeHandoff(m_storeRoot, package, &cancelError)) {
            error = cancelError;
            discardRpm = false;
        } else {
            error = tr("Installation was canceled.");
        }
    }
    m_commit = nullptr;
    delete commit;
    if (preparingStandalone && discardRpm && !m_standaloneRpmPath.isEmpty())
        emit standaloneRpmDiscard(m_standaloneRpmPath);
    if (!installed && error.isEmpty()) error = tr("Could not add the requested APK to the library.");
    if (versionRejected) emit versionBlocked(error);
    finish(installed, installed ? (m_updating ? tr("APK updated. Compatibility is not guaranteed.")
                                              : tr("APK added to the library. Compatibility is not guaranteed.")) : error,
           installed ? package : QString(), installed ? fingerprint : QByteArray());
}

void ExternalApkInstall::standaloneRpmBuilt(const QString &path)
{
    if (!m_active || m_standaloneState != StandaloneState::Building) return;
    if (path.isEmpty()) {
        standaloneRpmFailed(tr("Could not create the standalone RPM."));
        return;
    }
    m_standaloneRpmPath = path;
    m_standaloneState = StandaloneState::Preparing;
    qInfo("APK update: stage=staging");
    staged();
}

void ExternalApkInstall::standaloneRpmFailed(const QString &message)
{
    if (!m_active || m_standaloneState == StandaloneState::None) return;
    if (m_commitWorker) {
        m_commit->cancel();
        return;
    }
    delete m_commit;
    m_commit = nullptr;
    finish(false, message);
}

void ExternalApkInstall::standaloneRpmPublished(const QString &package)
{
    if (!m_active || m_standaloneState != StandaloneState::Waiting) return;
    const InstallRequestCandidate *candidate = m_prepare.candidate(RequestId);
    if (!candidate || candidate->package() != package) return;
    const QByteArray fingerprint = candidate->fingerprint();
    qInfo("APK update: stage=published");
    delete m_commit;
    m_commit = nullptr;
    finish(true, tr("APK updated. Compatibility is not guaranteed."), package, fingerprint);
}

bool ExternalApkInstall::standaloneRpmHandoffFailed(const QString &message)
{
    if (!m_active || m_standaloneState != StandaloneState::Waiting) return false;
    const InstallRequestCandidate *candidate = m_prepare.candidate(RequestId);
    QString cancelError;
    const bool canceled = candidate && InstallRequestCommit::cancelStandaloneUpdateBeforeHandoff(
        m_storeRoot, candidate->package(), &cancelError);
    delete m_commit;
    m_commit = nullptr;
    finish(false, canceled ? message : message + QLatin1Char(' ') + cancelError);
    return canceled;
}

bool ExternalApkInstall::standaloneRpmWaitTimedOut(const QString &package, const QString &message)
{
    if (!m_active || m_standaloneState != StandaloneState::Waiting) return false;
    const InstallRequestCandidate *candidate = m_prepare.candidate(RequestId);
    if (!candidate || candidate->package() != package) return false;
    qInfo("APK update: stage=timeout");
    delete m_commit;
    m_commit = nullptr;
    finish(false, message);
    return true;
}

void ExternalApkInstall::finish(bool installed, const QString &message, const QString &package, const QByteArray &fingerprint)
{
    m_active = false;
    m_prepare.cancel(RequestId);
    m_prompting = false;
    m_expectedPackage.clear();
    m_allowUpdate = false;
    m_updating = false;
    m_standaloneState = StandaloneState::None;
    emit finished(installed, message, package, fingerprint);
}
