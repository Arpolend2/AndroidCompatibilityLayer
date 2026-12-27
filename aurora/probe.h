#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PROBE_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PROBE_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QDebug>
#include <QDir>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonParseError>
#include <QFile>
#include <QProcess>
#include <QSaveFile>
#include <QUrl>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMap>
#include <QLockFile>
#include <QPointer>
#include <QQueue>
#include <QSet>
#include <QStandardPaths>
#include <QCryptographicHash>
#include <auroraapp.h>
#include "application_executables.h"
#include <QSysInfo>
#include <QTimer>
#include <QThread>
#include <QDateTime>
#include <QQuickView>
#include <QScreen>
#include <QUuid>
#include <algorithm>
#include <functional>
#include <sys/stat.h>

#include "apk_store.h"
#include "apk_bundle_install.h"
#include "app_storage_lock.h"
#include "external_apk_install.h"
#include "external_apk_path.h"
#include "install_request_commit.h"
#include "microg_install.h"
#include "microg_account_profiles.h"
#include "shared_microg_module.h"
#include "google_services_runtime.h"
#include "preview_sessions.h"
#include "runtime_settings.h"
#include "log_channel.h"
#include "diagnostic_log.h"
#include "error_log.h"
#include "play_store_updates.h"
#include "permission_settings.h"
#include "preview_viewport.h"
#include "rpm_test_keys.h"
#include "shared_package_root.h"
#include "standalone_install_status.h"
#include "standalone_app_mapping.h"
#include "standalone_diagnostic_registry.h"
#include "standalone_start.h"
#include "worker_process.h"
#include "../core/src/apk/mg_apk.h"

class LibraryStoreWorker : public QThread
{
public:
    enum Operation { Refresh, Remove };
    LibraryStoreWorker(const QString &root, Operation operation, const QStringList &packages = {})
        : m_root(root), m_operation(operation), m_packages(packages) {}

    QVariantList apps;
    QString message;
    bool removed = false;

protected:
    void run() override
    {
        ApkStore store(m_root);
        if (m_operation == Remove) {
            removed = store.remove(m_packages.first(), &message);
        } else if (m_packages.isEmpty()) {
            apps = store.apps();
        } else {
            for (const QString &package : m_packages) apps.append(store.apps(package));
        }
    }

private:
    QString m_root;
    Operation m_operation;
    QStringList m_packages;
};

class RpmHandoffWorker : public QThread
{
public:
    explicit RpmHandoffWorker(const std::function<QString(QString *)> &prepare) : m_prepare(prepare) {}
    QString path;
    QString error;
protected:
    void run() override { path = m_prepare(&error); }
private:
    std::function<QString(QString *)> m_prepare;
};

class StandaloneUpdateRecoveryWorker : public QThread
{
public:
    explicit StandaloneUpdateRecoveryWorker(const QString &root) : m_root(root) {}
    QStringList completed;
    QMap<QString, QString> errors;
protected:
    void run() override
    {
        const QDir root(m_root);
        for (const QFileInfo &app : root.entryInfoList(
                 QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name)) {
            const QFileInfo pending(QDir(app.filePath()).filePath(QStringLiteral(".standalone-update")));
            if (!pending.exists() && !pending.isSymLink()) continue;
            QString error;
            bool retryLater = false;
            if (InstallRequestCommit::finishStandaloneUpdate(m_root, app.fileName(), &error, {}, &retryLater))
                completed.append(app.fileName());
            else if (!retryLater)
                errors.insert(app.fileName(), error.isEmpty() ? QObject::tr("The APK update could not be completed safely.") : error);
        }
    }
private:
    QString m_root;
};

class Probe : public QObject
{
    Q_OBJECT
    struct PendingInstall {
        QString token, label, package;
        quint32 version;
        bool external;
        bool bundle;
    };
    Q_PROPERTY(QString result READ result NOTIFY resultChanged)
    Q_PROPERTY(QUrl yandexLogFormUrl READ yandexLogFormUrl CONSTANT)
    Q_PROPERTY(QString appResult READ appResult NOTIFY appResultChanged)
    Q_PROPERTY(QString appResultPackage READ appResultPackage NOTIFY appResultChanged)
    Q_PROPERTY(bool previewRunning READ previewRunning NOTIFY previewRunningChanged)
    Q_PROPERTY(bool externalInstallBusy READ externalInstallBusy NOTIFY externalInstallBusyChanged)
    Q_PROPERTY(bool libraryImportActive READ libraryImportActive NOTIFY externalInstallBusyChanged)
    Q_PROPERTY(QVariantList installedApps READ installedApps NOTIFY installedAppsChanged)
    Q_PROPERTY(QString deviceOperatingSystem READ deviceOperatingSystem CONSTANT)
    Q_PROPERTY(QString deviceCpuArchitecture READ deviceCpuArchitecture CONSTANT)
    Q_PROPERTY(int renderSizeCap READ renderSizeCap NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(bool standaloneRpmBusy READ standaloneRpmBusy NOTIFY standaloneRpmChanged)
    Q_PROPERTY(bool standaloneRpmBuilding READ standaloneRpmBuilding NOTIFY standaloneRpmChanged)
    Q_PROPERTY(QString standaloneRpmStatus READ standaloneRpmStatus NOTIFY standaloneRpmChanged)
    Q_PROPERTY(bool standaloneRpmOpened READ standaloneRpmOpened NOTIFY standaloneRpmChanged)
    Q_PROPERTY(QString standaloneRpmPackage READ standaloneRpmPackage NOTIFY standaloneRpmChanged)
    Q_PROPERTY(bool standaloneLaunchBusy READ standaloneLaunchBusy NOTIFY standaloneLaunchChanged)
    Q_PROPERTY(bool autoInstallRpm READ autoInstallRpm NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString androidLocale READ androidLocale NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString systemAndroidLocale READ systemAndroidLocale CONSTANT)
    Q_PROPERTY(QString androidTheme READ androidTheme NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(bool nativeUiEnabled READ nativeUiEnabled NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString androidLocation READ androidLocation NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesProvider READ googleServicesProvider NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesGmsApkPath READ googleServicesGmsApkPath NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesCompanionApkPath READ googleServicesCompanionApkPath NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(bool microgBusy READ microgBusy NOTIFY microgChanged)
    Q_PROPERTY(QString microgStatus READ microgStatus NOTIFY microgChanged)
    Q_PROPERTY(bool microgDownloadActive READ microgDownloadActive NOTIFY microgChanged)
    Q_PROPERTY(int microgDownloadProgress READ microgDownloadProgress NOTIFY microgChanged)
    Q_PROPERTY(bool playStoreBusy READ playStoreBusy NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreBrowsingBusy READ playStoreBrowsingBusy NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreBrowsingStatus READ playStoreBrowsingStatus NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreStatus READ playStoreStatus NOTIFY playStoreChanged)
    Q_PROPERTY(int playStoreProgress READ playStoreProgress NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreDownloadPackage READ playStoreDownloadPackage NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreCanCancelDownload READ playStoreCanCancelDownload NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreCanPauseDownload READ playStoreCanPauseDownload NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreDownloadPaused READ playStoreDownloadPaused NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreCanPauseUpdate READ playStoreCanPauseUpdate NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreUpdatePaused READ playStoreUpdatePaused NOTIFY playStoreChanged)
    Q_PROPERTY(QVariantList playStoreResults READ playStoreResults NOTIFY playStoreChanged)
    Q_PROPERTY(QVariantMap playStoreUpdates READ playStoreUpdates NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreHasUpdates READ playStoreHasUpdates NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreUpdatesAllCurrent READ playStoreUpdatesAllCurrent NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreUpdatesStatus READ playStoreUpdatesStatus NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreUpdatesBusy READ playStoreUpdatesBusy NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreUpdatingPackage READ playStoreUpdatingPackage NOTIFY playStoreChanged)
    Q_PROPERTY(QVariantList playStoreScreenshots READ playStoreScreenshots NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreScreenshotsPackage READ playStoreScreenshotsPackage NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreScreenshotsError READ playStoreScreenshotsError NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreScreenshotsBusy READ playStoreScreenshotsBusy NOTIFY playStoreChanged)
    Q_PROPERTY(QString managerVersion READ managerVersion CONSTANT)
    Q_PROPERTY(QString runtimeSettingsError READ runtimeSettingsError NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString coreLog READ coreLog NOTIFY coreLogChanged)
    Q_PROPERTY(bool coreLogAvailable READ coreLogAvailable NOTIFY coreLogChanged)
    Q_PROPERTY(QString logStorageError READ logStorageError NOTIFY coreLogChanged)
    Q_PROPERTY(bool detailedLogEnabled READ detailedLogEnabled NOTIFY detailedLogChanged)
    Q_PROPERTY(bool detailedLogPaused READ detailedLogPaused NOTIFY detailedLogChanged)
    Q_PROPERTY(QString detailedLogError READ detailedLogError NOTIFY detailedLogChanged)
    Q_PROPERTY(QStringList microgAccounts READ microgAccounts NOTIFY microgAccountsChanged)
    Q_PROPERTY(QVariantList microgAccountProfiles READ microgAccountProfiles NOTIFY microgAccountsChanged)
    Q_PROPERTY(QString microgAccountsError READ microgAccountsError NOTIFY microgAccountsChanged)
    Q_PROPERTY(bool installConfirmationVisible READ installConfirmationVisible NOTIFY installConfirmationChanged)
    Q_PROPERTY(QString installConfirmationToken READ installConfirmationToken NOTIFY installConfirmationChanged)
    Q_PROPERTY(QString installConfirmationLabel READ installConfirmationLabel NOTIFY installConfirmationChanged)
    Q_PROPERTY(QString installConfirmationPackage READ installConfirmationPackage NOTIFY installConfirmationChanged)
    Q_PROPERTY(quint32 installConfirmationVersion READ installConfirmationVersion NOTIFY installConfirmationChanged)
    Q_PROPERTY(bool installConfirmationIsUpdate READ installConfirmationIsUpdate NOTIFY installConfirmationChanged)
    Q_PROPERTY(bool installConfirmationIsBundle READ installConfirmationIsBundle NOTIFY installConfirmationChanged)

public:
    void setSharedMicrogModuleRoot(const QString &root)
    {
        const QString destination = SharedMicrogModule::path(root);
        if (!m_microgInstall.setDestination(destination)) {
            qWarning("Cannot configure the shared microG APK destination.");
            return;
        }
        m_sharedMicrogModuleRoot = root;
    }
    void setEmbeddedMicrog(EmbeddedEndpoint *embedded) { m_embeddedMicrog = embedded; }
    void setSharedMicrogVaultPreviewHandlers(const std::function<bool(QString *)> &pause,
                                             const std::function<void()> &resume)
    { m_pauseSharedMicrogVault = pause; m_resumeSharedMicrogVault = resume; }
    void setEmbeddedStore(EmbeddedStoreEndpoint *embedded) { m_embeddedStore = embedded; }
    void setEmbeddedStoreHelper(EmbeddedStoreEndpoint *embedded) { m_embeddedStoreHelper = embedded; }
    void offerStandaloneInstall(const QString &package, const QString &message)
    {
        emit standaloneInstallOffered(package, message);
    }
    explicit Probe(const QString &androidRoot, QObject *parent = nullptr, DiagnosticLog *diagnosticLog = nullptr)
        : QObject(parent), m_androidRoot(androidRoot),
          m_store(appStoragePath()), m_externalInstall(appStoragePath()),
          m_bundleInstall(appStoragePath(), androidRoot, bundleDensityDpi(), RuntimeSettings::locale()),
          m_microgInstall(QString()),
          m_diagnosticLog(diagnosticLog)
    {
        connect(&m_sessions, &PreviewSessions::finished, this,
                [this](const QString &, const QString &key, int, bool, const QString &) {
            if (key != QLatin1String("__microg__") || !m_microgVaultPausedForPreview) return;
            m_microgVaultPausedForPreview = false;
            if (m_resumeSharedMicrogVault) m_resumeSharedMicrogVault();
        });
        QString detailedError;
        if (!ErrorLog::detailedEnabled(&m_detailedLogEnabled, &detailedError))
            m_detailedLogError = detailedError;
        m_detailedLogPaused = ErrorLog::detailedPaused();
        m_playStorePollTimer.setInterval(500);
        connect(&m_playStorePollTimer, &QTimer::timeout, this, &Probe::pollNativeStoreHelper);
        m_detailedLogTimer.setInterval(1000);
        connect(&m_detailedLogTimer, &QTimer::timeout, this, [this]() {
            if (m_detailedLogEnabled) refreshDetailedLog();
            emit coreLogChanged();
        });
        if (m_detailedLogEnabled) {
            refreshDetailedLog();
        }
        m_detailedLogTimer.start();
        m_standaloneRecoveryTimer.setInterval(5000);
        connect(&m_standaloneRecoveryTimer, &QTimer::timeout, this, &Probe::recoverStandaloneUpdates);
        m_standaloneRecoveryTimer.start();
        QTimer::singleShot(0, this, &Probe::recoverStandaloneUpdates);
        m_standaloneTimeout.setSingleShot(true);
        connect(&m_standaloneTimeout, &QTimer::timeout, this, [this]() {
            if (m_standaloneRpm.state() == QProcess::NotRunning) return;
            m_standaloneTimedOut = true;
            logStandaloneRpmEvent("timeout");
            m_standaloneRpm.kill();
        });
        connect(&m_standaloneRpm, &WorkerProcess::started, this, [this]() {
            qInfo("Standalone RPM: pid=%lld request=%llu event=started worker=%lld",
                  static_cast<long long>(QCoreApplication::applicationPid()),
                  static_cast<unsigned long long>(m_standaloneRequest),
                  static_cast<long long>(m_standaloneRpm.processId()));
        });
        connect(&m_standaloneRpm, &WorkerProcess::readyReadStandardError, this, [this]() {
            readStandaloneRpmDiagnostics(false);
        });
        connect(&m_standaloneRpm, &WorkerProcess::finished,
                this, [this](int exitCode, QProcess::ExitStatus status) {
            qInfo("Standalone RPM: builder finished exit=%d normal=%d timed-out=%d",
                  exitCode, status == QProcess::NormalExit, m_standaloneTimedOut);
            qInfo("Standalone RPM: pid=%lld request=%llu event=finished exit=%d normal=%d timed-out=%d",
                  static_cast<long long>(QCoreApplication::applicationPid()),
                  static_cast<unsigned long long>(m_standaloneRequest), exitCode,
                  status == QProcess::NormalExit, m_standaloneTimedOut);
            m_standaloneTimeout.stop();
            const QByteArray output = m_standaloneRpm.readAllStandardOutput();
            readStandaloneRpmDiagnostics(true);
            m_standaloneBuildInProgress = false;
            const QString diagnostic = QString::fromUtf8(m_standaloneDiagnostic).trimmed();
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(output.trimmed(), &parseError);
            const QJsonObject result = doc.object();
            const QString path = result.value(QStringLiteral("path")).toString();
            const QString apk = m_store.apkPath(m_standalonePackage);
            const QString root = QDir(m_store.appPath(m_standalonePackage)).filePath(QStringLiteral("standalone-rpm"));
            const QFileInfo file(path);
            if (m_standaloneUpdateBuild) {
                m_standaloneUpdateBuild = false;
                const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
                const QString stagingRoot = QDir(base).filePath(QStringLiteral("standalone-rpm-staging"));
                const QFileInfo dir(file.absolutePath());
                const bool validOutput = !base.isEmpty() && !path.isEmpty() && file.isFile() && !file.isSymLink() &&
                    dir.isDir() && !dir.isSymLink() && dir.fileName().startsWith(QStringLiteral("build-")) &&
                    QDir::cleanPath(dir.absolutePath()) == QDir::cleanPath(stagingRoot) &&
                    !QFileInfo(stagingRoot).isSymLink();
                if (m_standaloneUpdateCanceled) {
                    m_standaloneUpdateCanceled = false;
                    if (m_standaloneBundleUpdateBuild)
                        m_bundleInstall.standaloneRpmFailed(tr("Installation was canceled."));
                    m_standaloneBundleUpdateBuild = false;
                    if (validOutput && !QDir(dir.filePath()).removeRecursively())
                        qWarning("Could not remove the temporary standalone RPM directory.");
                } else if (status != QProcess::NormalExit || exitCode != 0 ||
                           parseError.error != QJsonParseError::NoError || !doc.isObject() ||
                           !result.value(QStringLiteral("ok")).toBool() || !validOutput) {
                    QString message = m_standaloneTimedOut ? tr("The RPM builder timed out.")
                                                          : result.value(QStringLiteral("error")).toString();
                    if (message.isEmpty()) message = diagnostic;
                    if (message.isEmpty()) message = tr("The RPM builder exited unexpectedly.");
                    m_standaloneRpmStatus = tr("Could not create the standalone RPM: %1").arg(message);
                    if (m_standaloneBundleUpdateBuild)
                        m_bundleInstall.standaloneRpmFailed(m_standaloneRpmStatus);
                    else
                        m_externalInstall.standaloneRpmFailed(m_standaloneRpmStatus);
                    if (validOutput && !QDir(dir.filePath()).removeRecursively())
                        qWarning("Could not remove the temporary standalone RPM directory.");
                } else {
                    if (m_standaloneBundleUpdateBuild)
                        m_bundleInstall.standaloneRpmBuilt(path);
                    else
                        m_externalInstall.standaloneRpmBuilt(path);
                }
                m_standaloneBundleUpdateBuild = false;
                emit standaloneRpmChanged();
                scheduleAutomaticRpm();
                return;
            }
            if (m_standaloneCanceled) {
                m_standaloneCanceled = false;
                m_standaloneOperationSucceeded = false;
                m_standaloneRpmStatus = tr("RPM preparation was canceled.");
                emit standaloneRpmChanged();
                emit automaticRpmPrepared(m_standalonePackage, false);
                scheduleAutomaticRpm();
                return;
            }
            if (status != QProcess::NormalExit || exitCode != 0 ||
                parseError.error != QJsonParseError::NoError || !doc.isObject() ||
                apk.isEmpty() || !result.value(QStringLiteral("ok")).toBool() ||
                QFileInfo(root).isSymLink() || !file.isFile() || file.isSymLink() ||
                QDir::cleanPath(file.absolutePath()) != QDir::cleanPath(root)) {
                QString message = m_standaloneTimedOut ? tr("The RPM builder timed out.")
                                                       : result.value(QStringLiteral("error")).toString();
                if (message.isEmpty()) message = diagnostic;
                if (message.isEmpty()) message = tr("The RPM builder exited unexpectedly.");
                m_standaloneRpmStatus = tr("Could not create the standalone RPM: %1").arg(message);
                m_standaloneOperationSucceeded = false;
                ErrorLog::record(QStringLiteral("RPM"), m_standaloneRpmStatus, true);
            } else {
                if (m_standaloneAutomatic && m_automaticRpmAnimationHolds.contains(m_standalonePackage)) {
                    m_automaticRpmPendingHandoffs.insert(m_standalonePackage, path);
                    m_standaloneRpmStatus = tr("Standalone RPM is ready to install.");
                    m_standaloneOperationSucceeded = true;
                } else if (!m_standaloneInstallAfterBuild && !(m_standaloneAutomatic && autoInstallRpm())) {
                    m_standaloneRpmStatus = tr("Standalone RPM is ready to install.");
                    m_standaloneOperationSucceeded = true;
                } else {
                    m_standaloneRpmStatus = tr("Preparing the RPM for the system installer...");
                    m_standaloneOperationSucceeded = true;
                    startStandaloneRpmHandoff(path, m_standalonePackage, m_standaloneAutomatic);
                }
            }
            emit standaloneRpmChanged();
            if (!m_standaloneOperationSucceeded)
                emit standaloneRpmError(m_standalonePackage, m_standaloneRpmStatus);
            if (m_standaloneAutomatic)
                emit automaticRpmPrepared(m_standalonePackage, m_standaloneOperationSucceeded);
            scheduleAutomaticRpm();
        });
        connect(&m_standaloneRpm, &WorkerProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart) return;
            m_standaloneBuildInProgress = false;
            logStandaloneRpmEvent("failed-to-start");
            m_standaloneTimeout.stop();
            if (m_standaloneUpdateBuild) {
                m_standaloneUpdateBuild = false;
                if (!m_standaloneUpdateCanceled) {
                    m_standaloneRpmStatus = tr("Could not start the RPM builder: %1").arg(m_standaloneRpm.errorString());
                    if (m_standaloneBundleUpdateBuild)
                        m_bundleInstall.standaloneRpmFailed(m_standaloneRpmStatus);
                    else
                        m_externalInstall.standaloneRpmFailed(m_standaloneRpmStatus);
                } else if (m_standaloneBundleUpdateBuild) {
                    m_bundleInstall.standaloneRpmFailed(tr("Installation was canceled."));
                }
                m_standaloneBundleUpdateBuild = false;
                m_standaloneUpdateCanceled = false;
                emit standaloneRpmChanged();
                scheduleAutomaticRpm();
                return;
            }
            if (m_standaloneCanceled) {
                m_standaloneCanceled = false;
                m_standaloneOperationSucceeded = false;
                m_standaloneRpmStatus = tr("RPM preparation was canceled.");
                emit standaloneRpmChanged();
                emit automaticRpmPrepared(m_standalonePackage, false);
                scheduleAutomaticRpm();
                return;
            }
            m_standaloneRpmStatus = tr("Could not start the RPM builder: %1").arg(m_standaloneRpm.errorString());
            m_standaloneOperationSucceeded = false;
            ErrorLog::record(QStringLiteral("RPM"), m_standaloneRpmStatus, true);
            emit standaloneRpmChanged();
            emit standaloneRpmError(m_standalonePackage, m_standaloneRpmStatus);
            if (m_standaloneAutomatic) emit automaticRpmPrepared(m_standalonePackage, false);
            scheduleAutomaticRpm();
        });
        connect(&m_bundleInstall, &ApkBundleInstall::confirmationRequested, this,
                [this](const QString &, const QString &, quint32) {
            m_bundleInstall.decision(true);
        });
        connect(&m_bundleInstall, &ApkBundleInstall::versionBlocked, this, [this](const QString &message) {
            if (!m_playStorePendingHandoff) emit managerError(message);
        });
        connect(&m_bundleInstall, &ApkBundleInstall::finished, this, [this](bool installed, const QString &message, const QString &package, const QByteArray &fingerprint, bool allowAutomaticRpm) {
            const bool canceled = m_cancelingLocalImport;
            m_cancelingLocalImport = false;
            const bool storeHandoff = m_storeHandoff;
            const bool retryHandoff = m_storeHandoffRetry;
            const bool playStoreHandoff = m_playStorePendingHandoff;
            const bool playStoreUpdate = playStoreHandoff && m_playStoreUpdating;
            m_storeHandoff = false;
            m_storeHandoffRetry = false;
            m_playStorePendingHandoff = false;
            if (storeHandoff) emit storeHandoffFinished(retryHandoff, installed, fingerprint);
            if (playStoreHandoff) finishPlayStoreHandoff(installed, message);
            m_result = canceled ? tr("APK import was canceled.") : message;
            if (installed) {
                if (!canceled && !storeHandoff && !playStoreHandoff) emit libraryImportCommitting(package);
                libraryAppAdded(package, allowAutomaticRpm && !canceled && !playStoreUpdate);
            }
            else if (!canceled) qWarning().noquote() << "APK bundle:" << message;
            emit resultChanged();
            emit externalInstallBusyChanged();
        });
        connect(&m_microgInstall, &MicrogInstall::downloadProgress, this, [this](int percent) {
            m_microgProgress = percent;
            m_microgStatus = tr("Downloading the microG APK from GitHub...");
            emit microgChanged();
            emit microgDownloadNotification(m_microgStatus, percent, false);
        });
        connect(&m_microgInstall, &MicrogInstall::validatingDownload, this, [this]() {
            m_microgProgress = -1;
            m_microgStatus = tr("Checking and installing the microG APK...");
            emit microgChanged();
            emit microgDownloadNotification(m_microgStatus, -1, false);
        });
        connect(&m_microgInstall, &MicrogInstall::finished, this, [this](bool installed, const QString &message) {
            const bool open = m_microgOpenAfter;
            m_microgOpenAfter = false;
            m_microgStatus = message;
            if (installed) {
                if (!RuntimeSettings::save(QStringLiteral("googleServices/gmsApkPath"), microgApkPath())) {
                    m_microgStatus = tr("microG was downloaded, but its path could not be saved.");
                    installed = false;
                } else if (open) {
                    if (RuntimeSettings::save(QStringLiteral("googleServices/provider"), QStringLiteral("microg"))) {
                        launchMicrog(microgApkPath());
                    } else {
                        m_microgStatus = tr("microG was downloaded, but could not be enabled.");
                        installed = false;
                    }
                }
                emit runtimeSettingsChanged();
                emit googleServicesConfigurationChanged();
            }
            if (m_microgOnline) {
                m_microgOnline = false;
                emit microgDownloadNotification(m_microgStatus, -1, true);
            }
            if (!installed) {
                const QString error = m_microgStatus;
                m_microgStatus.clear();
                if (!error.isEmpty()) {
                    qWarning().noquote() << error;
                    emit managerError(error);
                }
            } else if (m_microgStatus == message) {
                m_microgStatus.clear();
            }
            emit microgChanged();
        });
        if (m_diagnosticLog && m_diagnosticLog->available()) {
            m_sessions.setDiagnosticLog(m_diagnosticLog);
            connect(m_diagnosticLog, &DiagnosticLog::changed, this, &Probe::coreLogChanged);
        }
        connect(&m_externalInstall, &ExternalApkInstall::confirmationRequested, this,
                [this](const QString &, const QString &, quint32) {
            m_externalInstall.decision(true);
        });
        connect(&m_externalInstall, &ExternalApkInstall::versionBlocked, this, [this](const QString &message) {
            if (!m_playStorePendingHandoff) emit managerError(message);
        });
        connect(&m_externalInstall, &ExternalApkInstall::standaloneRpmRequested, this,
                [this](const QString &package, int snapshotFd) {
            if (standaloneRpmBusy()) {
                m_externalInstall.standaloneRpmFailed(tr("Installation is unavailable or busy."));
                return;
            }
            m_standalonePackage = package;
            m_standaloneErrorBuffer.clear();
            m_standaloneDiagnostic.clear();
            m_standaloneTimedOut = false;
            m_standaloneUpdateBuild = true;
            m_standaloneUpdateCanceled = false;
            m_standaloneBuildInProgress = true;
            m_standaloneRpmStatus = tr("Preparing to create the RPM...");
            m_standaloneRpm.start(ApplicationExecutables::worker(),
                QStringList() << QStringLiteral("--build-standalone") << package
                              << QStringLiteral("--snapshot-fd") << QString::number(snapshotFd),
                snapshotFd);
            m_standaloneTimeout.start(15 * 60 * 1000);
            emit standaloneRpmChanged();
        });
        connect(&m_bundleInstall, &ApkBundleInstall::standaloneRpmRequested, this,
                [this](const QString &package, int snapshotFd, const QString &splitDirectory) {
            if (standaloneRpmBusy()) {
                m_bundleInstall.standaloneRpmFailed(tr("Installation is unavailable or busy."));
                return;
            }
            m_standalonePackage = package;
            m_standaloneErrorBuffer.clear();
            m_standaloneDiagnostic.clear();
            m_standaloneTimedOut = false;
            m_standaloneUpdateBuild = true;
            m_standaloneBundleUpdateBuild = true;
            m_standaloneUpdateCanceled = false;
            m_standaloneBuildInProgress = true;
            m_standaloneRpmStatus = tr("Preparing to create the RPM...");
            m_standaloneRpm.start(ApplicationExecutables::worker(),
                QStringList() << QStringLiteral("--build-standalone") << package
                              << QStringLiteral("--snapshot-fd") << QString::number(snapshotFd)
                              << QStringLiteral("--splits-dir") << splitDirectory,
                snapshotFd);
            m_standaloneTimeout.start(15 * 60 * 1000);
            emit standaloneRpmChanged();
        });
        connect(&m_externalInstall, &ExternalApkInstall::standaloneRpmCanceled, this, [this]() {
            if (m_standaloneUpdateBuild) m_standaloneUpdateCanceled = true;
        });
        connect(&m_bundleInstall, &ApkBundleInstall::standaloneRpmCanceled, this, [this]() {
            if (m_standaloneUpdateBuild) m_standaloneUpdateCanceled = true;
        });
        connect(&m_externalInstall, &ExternalApkInstall::standaloneRpmReady, this,
                [this](const QString &package, const QString &path) {
            if (m_rpmInstallerHandoffs.contains(package)) {
                if (m_externalInstall.standaloneRpmHandoffFailed(tr("Installation is unavailable or busy.")))
                    removeTemporaryStandaloneRpm(path);
                return;
            }
            startStandaloneRpmHandoff(path, package, false, true);
        });
        connect(&m_externalInstall, &ExternalApkInstall::standaloneRpmDiscard,
                this, &Probe::removeTemporaryStandaloneRpm);
        connect(&m_bundleInstall, &ApkBundleInstall::standaloneRpmReady, this,
                [this](const QString &package, const QString &path) {
            if (m_rpmInstallerHandoffs.contains(package)) {
                if (m_bundleInstall.standaloneRpmHandoffFailed(tr("Installation is unavailable or busy.")))
                    removeTemporaryStandaloneRpm(path);
                return;
            }
            startStandaloneRpmHandoff(path, package, false, true, false, true);
        });
        connect(&m_bundleInstall, &ApkBundleInstall::standaloneRpmDiscard,
                this, &Probe::removeTemporaryStandaloneRpm);
        connect(&m_externalInstall, &ExternalApkInstall::finished, this,
                [this](bool installed, const QString &message, const QString &package, const QByteArray &fingerprint) {
            const bool canceled = m_cancelingLocalImport;
            m_cancelingLocalImport = false;
            const bool storeHandoff = m_storeHandoff;
            const bool retryHandoff = m_storeHandoffRetry;
            const bool playStoreHandoff = m_playStorePendingHandoff;
            const bool playStoreUpdate = playStoreHandoff && m_playStoreUpdating;
            m_storeHandoff = false;
            m_storeHandoffRetry = false;
            m_playStorePendingHandoff = false;
            if (storeHandoff) emit storeHandoffFinished(retryHandoff, installed, fingerprint);
            if (playStoreHandoff) finishPlayStoreHandoff(installed, message);
            if (installed) {
                m_result = canceled ? tr("APK was already added; RPM preparation was canceled.") : message;
                if (!canceled && !storeHandoff && !playStoreHandoff) emit libraryImportCommitting(package);
                libraryAppAdded(package, !canceled && !playStoreUpdate && !m_externalInstall.installedStandaloneRpm());
                emit resultChanged();
            } else if (canceled) {
                m_result = message.isEmpty() ? tr("APK import was canceled.") : message;
                emit resultChanged();
            } else {
                externalInstallError(message);
            }
            emit externalInstallBusyChanged();
        });
        connect(&m_sessions, &PreviewSessions::runningChanged, this, [this]() {
            emit previewRunningChanged();
            emit coreLogChanged();
        });
        connect(&m_sessions, &PreviewSessions::started, this, [this](const QString &) {
            emit coreLogChanged();
        });
        connect(&m_sessions, &PreviewSessions::installed, this, [this](const QString &package) { libraryAppAdded(package); });
        connect(&m_sessions, &PreviewSessions::versionBlocked, this, &Probe::managerError);
        connect(&m_sessions, &PreviewSessions::activationFinished, this,
                [this](const QString &, const QString &key, bool activated, const QString &error) {
            if (activated) {
                m_appResult = tr("%1 is open.").arg(key);
            } else
                m_appResult = tr("Could not switch to %1: %2. Use the system app switcher.").arg(key, error);
            if (key == QLatin1String("com.aurora.store")) {
                m_officialStoreStatus = m_appResult;
                if (!activated) emit officialStoreLaunchFailed(m_officialStoreStatus);
            } else if (!activated) emit managerError(m_appResult);
            emit appResultChanged();
        });
        connect(&m_sessions, &PreviewSessions::logUnavailable, this, [this](const QString &key) {
            m_logFailed = true;
            qWarning().noquote() << tr("In-app log unavailable for %1; output remains in the IDE.").arg(key);
            emit coreLogChanged();
        });
        connect(&m_sessions, &PreviewSessions::logChanged, this,
                [this](const QString &instance, const QString &key, const QString &text) {
            recordPreviewLog(instance, key, text);
        });
        connect(&m_sessions, &PreviewSessions::confirmationRequested, this,
                [this](const QString &token, const QString &, const QString &, quint32) {
            m_sessions.decision(token, true);
        });
        connect(&m_sessions, &PreviewSessions::confirmationCanceled, this, [this](const QString &token) {
            if (m_installToken == token && !m_externalPrompt) {
                clearConfirmation();
            } else {
                for (int i = m_pendingInstalls.size() - 1; i >= 0; --i)
                    if (m_pendingInstalls.at(i).token == token) m_pendingInstalls.removeAt(i);
            }
        });
        connect(&m_sessions, &PreviewSessions::finished, this,
                [this](const QString &, const QString &key, int code, bool crashed, const QString &error) {
            const bool forcedClose = m_forcedClosing.remove(key);
            if (forcedClose)
                m_appResult = tr("%1 was force closed.").arg(key);
            else if (!error.isEmpty())
                m_appResult = tr("Could not start %1: %2").arg(key, error);
            else if (!crashed && code == 0)
                m_appResult = key == QLatin1String("__microg__") ? QString() : tr("%1 closed.").arg(key);
            else
                m_appResult = tr("%1 failed (exit code %2). See the application log.").arg(key).arg(code);
            if (key == QLatin1String("__microg__")) {
                if (!error.isEmpty())
                    reportMicrogError(tr("Could not start microG: %1").arg(error));
                else if (crashed || code != 0)
                    reportMicrogError(tr("microG failed to start or exited with an error. See the app log."));
                else
                    m_microgStatus.clear();
                emit microgChanged();
            }
            if (key == QLatin1String("com.aurora.store")) {
                m_officialStoreStatus = m_appResult;
                if (!error.isEmpty() || crashed || code != 0)
                    emit officialStoreLaunchFailed(m_officialStoreStatus);
            } else if (!forcedClose && key != QLatin1String("__microg__") &&
                       (!error.isEmpty() || crashed || code != 0)) {
                emit managerError(m_appResult);
            }
            emit appResultChanged();
        });
    }
    QString result() const { return m_result; }
    QString appResult() const { return m_appResult; }
    bool previewRunning() const { return m_sessions.count() != 0 || m_embeddedStoreRunning; }
    Q_INVOKABLE bool isAppRunning(const QString &package) const {
        return m_sessions.running(package) ||
                (package == QLatin1String("com.aurora.store") && m_embeddedStoreRunning);
    }
    bool externalInstallBusy() const { return m_externalInstall.busy() || m_bundleInstall.busy(); }
    bool libraryImportActive() const { return externalInstallBusy(); }
    void refreshAfterStandaloneCleanup(const QStringList &removed = {}) {
        for (const QString &package : removed) m_standaloneVisibility.forget(package);
        notifyInstalledAppsChanged();
    }
    void refreshUninstalledStandaloneStates() {
        for (const QString &package : m_standaloneVisibility.hiddenPackages())
            standaloneInstallState(package);
    }
    QVariantList installedApps() const {
        if (!m_installedAppsValid) {
            m_cachedInstalledApps = m_store.apps();
            for (auto it = m_cachedInstalledApps.begin(); it != m_cachedInstalledApps.end();) {
                if (m_standaloneVisibility.hidden(it->toMap().value(QStringLiteral("package")).toString()))
                    it = m_cachedInstalledApps.erase(it);
                else
                    ++it;
            }
            m_installedAppsValid = true;
        }
        return m_cachedInstalledApps;
    }
    QString deviceOperatingSystem() const { return QSysInfo::prettyProductName(); }
    QString deviceCpuArchitecture() const { return QSysInfo::currentCpuArchitecture(); }
    int renderSizeCap() const { return RuntimeSettings::renderCap(); }
    bool standaloneRpmBusy() const {
        return m_standaloneRpm.state() != QProcess::NotRunning || !m_rpmInstallerHandoffs.isEmpty();
    }
    bool standaloneRpmBuilding() const {
        return m_standaloneBuildInProgress && m_standaloneRpm.state() != QProcess::NotRunning;
    }
    Q_INVOKABLE bool standaloneRpmChecking(const QString &package) const {
        return m_rpmInstallerHandoffs.contains(package) ||
            (m_standaloneRpm.state() != QProcess::NotRunning &&
             m_standalonePackage == package && !m_standaloneBuildInProgress);
    }
    bool standaloneLaunchBusy() const { return !m_standaloneStart.isNull(); }
    QString standaloneRpmStatus() const { return m_standaloneRpmStatus; }
    bool standaloneRpmOpened() const { return m_standaloneRpmOpened; }
    QString standaloneRpmPackage() const { return m_standalonePackage; }
    QString appResultPackage() const { return m_appResultPackage; }
    bool autoInstallRpm() const { return QSettings().value(QStringLiteral("rpm/autoInstallStandalone"), true).toBool(); }
    Q_INVOKABLE bool automaticRpmPending(const QString &package) const
    {
        return m_automaticRpmQueue.contains(package);
    }
    Q_INVOKABLE int standaloneRpmFileState(const QString &package) const
    {
        const QString appPath = m_store.appPath(package);
        const QString id = StandaloneDiagnosticRegistry::idForPackage(package);
        const QFileInfo app(appPath);
        if (appPath.isEmpty() || id.isEmpty() || app.isSymLink() || !app.isDir() || !app.isReadable()) {
            qWarning("Cannot inspect the standalone RPM directory.");
            return 0;
        }
        const QString path = QDir(appPath).filePath(QStringLiteral("standalone-rpm"));
        const QFileInfo directory(path);
        if (directory.isSymLink() || (directory.exists() && (!directory.isDir() || !directory.isReadable()))) {
            qWarning("Cannot inspect the standalone RPM directory.");
            return 0;
        }
        if (!directory.exists()) return 1;
        const QDir rpmDirectory(path);
        for (const QString &name : rpmDirectory.entryList(QDir::Files | QDir::Hidden | QDir::System)) {
            if (!StandaloneAppMapping::validRpmFilename(name, id)) continue;
            const QFileInfo rpm(rpmDirectory.filePath(name));
            if (rpm.isSymLink()) {
                qWarning("Cannot inspect a symbolic-link standalone RPM.");
                return 0;
            }
            if (rpm.isFile()) return 2;
        }
        return 1;
    }
    Q_INVOKABLE int standaloneInstallState(const QString &package)
    {
        std::string error, certificate;
        StandaloneInstallStatus::RpmVersion installedVersion;
        const std::string root = SharedPackageRoot::current(&error, &certificate);
        const auto state = root.empty() ? StandaloneInstallStatus::State::Unknown :
            StandaloneInstallStatus::query(package, QFileInfo(QString::fromStdString(root)).dir().path(),
                                            QByteArray::fromStdString(certificate), kTestCertPem, &installedVersion);
        if (state == StandaloneInstallStatus::State::Installed && installedVersion.known() &&
            !standaloneRpmBusy() && !automaticRpmPending(package)) {
            const QString appPath = m_store.appPath(package);
            const QString lockPath = m_store.lockPath(package);
            if (!appPath.isEmpty() && !lockPath.isEmpty()) {
                QLockFile lock(lockPath);
                lock.setStaleLockTime(0);
                if (lock.tryLock(0) && !appStorageHasPendingUpdate(appPath)) {
                    QString cleanupError;
                    if (!StandaloneInstallStatus::removeConfirmedRpmCache(appPath, package, installedVersion,
                                                                          &cleanupError))
                        qWarning().noquote() << cleanupError;
                }
            }
        }
        if (m_standaloneVisibility.observe(package, state)) {
            qInfo("Standalone library: %s", state == StandaloneInstallStatus::State::Absent
                  ? "uninstall detected" : "installation detected again");
            QTimer::singleShot(0, this, [this, package]() { notifyInstalledAppsChanged(package); });
        }
        const int value = static_cast<int>(state);
        if (m_lastStandaloneStatusPackage != package || m_lastStandaloneStatus != value) {
            m_lastStandaloneStatusPackage = package;
            m_lastStandaloneStatus = value;
            qInfo("ACL standalone status: %s", state == StandaloneInstallStatus::State::Installed ? "installed" :
                  state == StandaloneInstallStatus::State::Absent ? "absent" : "unavailable");
        }
        return value;
    }
    Q_INVOKABLE QVariantList appPermissionGroups(const QString &package, const QVariantMap &app)
    {
        m_appResultPackage = package;
        m_appResult.clear();
        emit appResultChanged();
        const QString apk = m_store.apkPath(package);
        const QString appPath = m_store.appPath(package);
        if (apk.isEmpty() || !QFileInfo(apk).isFile()) {
            m_appResult = tr("The saved APK was not found.");
            emit appResultChanged();
            return QVariantList();
        }
        QStringList denied;
        QString error;
        if (!PermissionSettings::read(appPath, &denied, &error)) {
            m_appResult = error;
            emit appResultChanged();
            return QVariantList();
        }
        if (app.value(QStringLiteral("package")).toString() != package ||
            !app.contains(QStringLiteral("permissions")) || !app.contains(QStringLiteral("permissionMaxSdk"))) {
            m_appResult = tr("Could not inspect the saved APK permissions.");
            emit appResultChanged();
            return QVariantList();
        }
        return PermissionSettings::requested(app.value(QStringLiteral("permissions")).toList(),
                                             app.value(QStringLiteral("permissionMaxSdk")).toList(), denied);
    }

    Q_INVOKABLE bool setAppPermission(const QString &package, const QString &group, bool allowed)
    {
        m_appResultPackage = package;
        const QString apk = m_store.apkPath(package);
        const QString appPath = m_store.appPath(package);
        const QString lockPath = m_store.lockPath(package);
        if (standaloneRpmBusy() || apk.isEmpty() || lockPath.isEmpty() ||
            !QFileInfo(apk).isFile() || !PermissionSettings::known(group)) {
            m_appResult = tr("Cannot change the app's permission settings.");
            emit appResultChanged();
            return false;
        }
        QLockFile lock(lockPath);
        lock.setStaleLockTime(0);
        QStringList denied;
        QString error;
        const QString directory = appPath;
        bool ok = lock.tryLock(0);
        if (!ok) error = tr("The app data is in use.");
        if (ok) ok = PermissionSettings::read(directory, &denied, &error);
        if (ok) {
            denied.removeAll(group);
            if (!allowed) denied.append(group);
            ok = PermissionSettings::save(directory, denied, &error);
        }
        m_appResult = ok ? QString() : error;
        emit appResultChanged();
        return ok;
    }
    Q_INVOKABLE void installStandaloneRpm(const QString &package)
    {
        const QString appPath = m_store.appPath(package);
        const QString lockPath = m_store.lockPath(package);
        if (!appPath.isEmpty() && !lockPath.isEmpty()) {
            QLockFile lock(lockPath);
            lock.setStaleLockTime(0);
            if (lock.tryLock(0) && appStorageHasPendingUpdate(appPath)) {
                const QString rpm = QDir(appPath).filePath(QStringLiteral(".standalone-update/update.rpm"));
                const QFileInfo pending(QDir(appPath).filePath(QStringLiteral(".standalone-update")));
                const QFileInfo file(rpm);
                lock.unlock();
                if (standaloneRpmBusy() || pending.isSymLink() || !pending.isDir() ||
                    file.isSymLink() || !file.isFile()) {
                    emit standaloneRpmError(package, tr("The pending RPM is unavailable or cannot be installed."));
                    return;
                }
                m_standalonePackage = package;
                m_standaloneRpmStatus = tr("Preparing the RPM for the system installer...");
                startStandaloneRpmHandoff(rpm, package, false, true, true);
                return;
            }
        }
        startStandaloneRpmOperation(package, true, true);
    }
    Q_INVOKABLE void buildStandaloneRpm(const QString &package)
    {
        startStandaloneRpmOperation(package, false, false);
    }

    Q_INVOKABLE void holdAutomaticRpmForAnimation(const QString &package)
    {
        if (!package.isEmpty()) m_automaticRpmAnimationHolds.insert(package);
    }

    Q_INVOKABLE void releaseAutomaticRpmAfterAnimation(const QString &package)
    {
        if (!m_automaticRpmAnimationHolds.remove(package)) return;
        const QString path = m_automaticRpmPendingHandoffs.take(package);
        if (path.isEmpty() || !autoInstallRpm()) return;
        if (m_standalonePackage == package && m_standaloneRpm.state() == QProcess::NotRunning)
            m_standaloneRpmStatus = tr("Preparing the RPM for the system installer...");
        startStandaloneRpmHandoff(path, package, true);
    }

    Q_INVOKABLE void discardAutomaticRpmHandoff(const QString &package)
    {
        m_automaticRpmAnimationHolds.remove(package);
        m_automaticRpmPendingHandoffs.remove(package);
    }

    Q_INVOKABLE bool cancelLocalApkImport(const QString &package)
    {
        if (package.isEmpty()) {
            if (m_cancelingLocalImport) return false;
            if (m_externalInstall.busy()) {
                m_cancelingLocalImport = true;
                m_externalInstall.cancel();
                return true;
            }
            if (m_bundleInstall.busy()) {
                m_cancelingLocalImport = true;
                m_bundleInstall.cancel();
                return true;
            }
            emit managerError(tr("Could not stop the APK import."));
            return false;
        }
        if (!m_automaticRpmAnimationHolds.contains(package)) {
            emit managerError(tr("Could not stop the APK import."));
            return false;
        }
        if (m_automaticRpmQueue.removeOne(package)) {
            emit standaloneRpmChanged();
            emit automaticRpmPrepared(package, false);
            return true;
        }
        if (m_standaloneAutomatic && m_standalonePackage == package &&
                m_standaloneRpm.state() != QProcess::NotRunning) {
            m_standaloneCanceled = true;
            m_standaloneRpm.kill();
            return true;
        }
        emit managerError(tr("Could not stop the APK import."));
        return false;
    }

    void startStandaloneRpmOperation(const QString &package, bool installAfterBuild, bool reuseCache,
                                     bool automatic = false)
    {
        qInfo("Standalone RPM: requested");
        if (standaloneRpmBusy()) {
            logStandaloneRpmEvent("ignored-busy");
            return;
        }
        static quint64 nextRequest = 0;
        m_standaloneRequest = ++nextRequest;
        logStandaloneRpmEvent("accepted");
        m_standaloneRpmOpened = false;
        m_standaloneOperationSucceeded = false;
        m_standaloneBuildInProgress = false;
        m_standaloneInstallAfterBuild = installAfterBuild;
        m_standaloneAutomatic = automatic;
        m_standalonePackage = package;
        m_standaloneErrorBuffer.clear();
        m_standaloneDiagnostic.clear();
        bool preflightFailed = true;
        if (isAppRunning(package)) {
            m_standaloneRpmStatus = tr("Close the Android app before creating its RPM.");
        } else if (m_store.apkPath(package).isEmpty() || !QFileInfo(m_store.apkPath(package)).isFile()) {
            m_standaloneRpmStatus = tr("The installed APK was not found.");
        } else {
            preflightFailed = false;
            m_standaloneBuildInProgress = !reuseCache || standaloneRpmFileState(package) != 2;
            m_standaloneTimedOut = false;
            m_standaloneCanceled = false;
            m_standaloneRpmStatus = tr("Preparing to create the RPM...");
            QStringList arguments = QStringList() << QStringLiteral("--build-standalone") << package;
            if (!reuseCache) arguments << QStringLiteral("--fresh");
            m_standaloneRpm.start(ApplicationExecutables::worker(), arguments);
            m_standaloneTimeout.start(15 * 60 * 1000);
        }
        emit standaloneRpmChanged();
        if (preflightFailed) {
            qWarning("Standalone RPM: preflight failed");
            logStandaloneRpmEvent("preflight-failed");
            emit standaloneRpmError(m_standalonePackage, m_standaloneRpmStatus);
            if (m_standaloneAutomatic) emit automaticRpmPrepared(m_standalonePackage, false);
        }
    }
    QString androidLocale() const { return RuntimeSettings::selectedLocale(); }
    QString systemAndroidLocale() const { return RuntimeSettings::systemLocaleTag(QLocale::system()); }
    QString androidTheme() const { return RuntimeSettings::theme(); }
    bool nativeUiEnabled() const { return RuntimeSettings::nativeUi(); }
    QString androidLocation() const { return RuntimeSettings::location(); }
    QString googleServicesProvider() const
    {
        QSettings settings;
        QString provider, error, apk;
        if (GoogleServicesProvider::read(settings, &provider, &error, m_sharedMicrogModuleRoot, &apk))
            return apk.isEmpty() ? QStringLiteral("none") : provider;
        qWarning("Cannot read Google services provider: %s", qPrintable(error));
        return QStringLiteral("none");
    }
    QString googleServicesGmsApkPath() const { return QSettings().value(QStringLiteral("googleServices/gmsApkPath")).toString(); }
    QString googleServicesCompanionApkPath() const
    {
        const QString path = SharedMicrogModule::path(m_sharedMicrogModuleRoot, SharedMicrogModule::Module::Companion);
        return QFileInfo::exists(path) || QFileInfo(path).isSymLink() ? path : QString();
    }
    bool microgBusy() const { return m_microgInstall.busy(); }
    QString microgStatus() const { return m_microgStatus; }
    bool microgDownloadActive() const { return m_microgOnline && microgBusy(); }
    int microgDownloadProgress() const { return m_microgProgress; }
    QStringList microgAccounts() const { return m_microgAccounts; }
    QVariantList microgAccountProfiles() const { return m_microgAccountProfiles; }
    QString microgAccountsError() const { return m_microgAccountsError; }
    QString officialStoreStatus() const { return m_officialStoreStatus; }
    bool playStoreBusy() const { return m_playStoreBusy; }
    bool playStoreBrowsingBusy() const {
        return !m_playStoreBrowseRequestId.isEmpty() ||
            (m_playStoreBusy && (m_playStoreRequestAction == QLatin1String("search") ||
                                 m_playStoreRequestAction == QLatin1String("popular")));
    }
    QString playStoreBrowsingStatus() const {
        return m_playStoreRequestAction == QLatin1String("search") ||
               m_playStoreRequestAction == QLatin1String("popular")
            ? m_playStoreStatus : m_playStoreBrowsingStatus;
    }
    QString playStoreStatus() const { return m_playStoreStatus; }
    int playStoreProgress() const { return m_playStoreProgress; }
    QString playStoreDownloadPackage() const { return m_playStoreBusy ? m_playStoreDownloadPackage : QString(); }
    bool playStoreCanCancelDownload() const {
        return m_playStoreBusy && !m_playStoreDownloadPackage.isEmpty() &&
            !m_playStorePendingHandoff && m_playStoreCancelRequestId.isEmpty() &&
            (!m_playStorePendingRequest.isEmpty() ||
             (m_nativeStoreHelperRunning && m_embeddedStoreHelper && !m_playStoreRequestId.isEmpty()));
    }
    bool playStoreCanPauseDownload() const {
        return m_playStoreBusy && !m_playStoreDownloadPackage.isEmpty() &&
            m_playStoreRequestAction == QLatin1String("download") && !m_playStorePendingHandoff &&
            (!m_playStorePendingRequest.isEmpty() ||
             (m_playStoreCancelRequestId.isEmpty() && m_nativeStoreHelperRunning && m_embeddedStoreHelper &&
              !m_embeddedStoreHelper->stopping() && !m_playStoreRequestId.isEmpty()));
    }
    bool playStoreDownloadPaused() const { return m_playStoreDownloadPaused; }
    bool playStoreCanPauseUpdate() const { return m_playStoreUpdating && playStoreCanPauseDownload(); }
    bool playStoreUpdatePaused() const { return m_playStoreUpdating && m_playStoreDownloadPaused; }
    QVariantList playStoreResults() const { return m_playStoreResults; }
    QVariantMap playStoreUpdates() const { return m_playStoreUpdates; }
    bool playStoreHasUpdates() const { return !m_playStoreUpdates.isEmpty(); }
    bool playStoreUpdatesAllCurrent() const { return m_playStoreUpdatesAllCurrent; }
    QString playStoreUpdatesStatus() const { return m_playStoreUpdatesStatus; }
    bool playStoreUpdatesBusy() const { return m_playStoreUpdatesBusy; }
    QString playStoreUpdatingPackage() const { return m_playStoreUpdating ? m_playStoreDownloadPackage : QString(); }
    QVariantList playStoreScreenshots() const { return m_playStoreScreenshots; }
    QString playStoreScreenshotsPackage() const { return m_playStoreScreenshotsPackage; }
    QString playStoreScreenshotsError() const { return m_playStoreScreenshotsError; }
    bool playStoreScreenshotsBusy() const { return m_playStoreScreenshotsBusy; }
    QString managerVersion() const { return QCoreApplication::applicationVersion(); }
    QString runtimeSettingsError() const { return m_runtimeSettingsError; }
    QString coreLog() const
    {
        return m_detailedLogEnabled ? m_detailedLogText : QString();
    }
    QString logStorageError() const { return ErrorLog::persistenceError(); }
    Q_INVOKABLE QString diagnosticReport() const {
        if (!m_detailedLogEnabled) return QString();
        QString text, error;
        if (!ErrorLog::detailedReport(&text, &error))
            return tr("Could not read the detailed log: %1").arg(error);
        return text;
    }
    bool detailedLogEnabled() const { return m_detailedLogEnabled; }
    bool detailedLogPaused() const { return m_detailedLogPaused; }
    QString detailedLogError() const { return m_detailedLogError; }
    Q_INVOKABLE void setDetailedLogPaused(bool paused)
    {
        if (!ErrorLog::setDetailedPaused(paused)) {
            m_detailedLogError = tr("Cannot pause logging while it is disabled.");
        } else {
            m_detailedLogPaused = paused;
            m_detailedLogError.clear();
        }
        emit detailedLogChanged();
    }
    Q_INVOKABLE void setDetailedLogEnabled(bool enabled)
    {
        const quint64 cleanupGeneration = ++m_logCleanupGeneration;
        QString error;
        if (!ErrorLog::setDetailedEnabled(enabled, &error)) {
            QString stateError;
            ErrorLog::detailedEnabled(&m_detailedLogEnabled, &stateError);
            if (!m_detailedLogEnabled) m_detailedLogPaused = false;
            m_detailedLogText.clear();
            if (m_detailedLogEnabled) refreshDetailedLog();
            m_detailedLogError = tr("Detailed logging changed, but saving its state failed: %1").arg(error);
            if (!enabled && !m_detailedLogEnabled) clearSharedLogsAfterDisable(cleanupGeneration);
            emit detailedLogChanged();
            emit coreLogChanged();
            return;
        }
        m_detailedLogEnabled = enabled;
        m_detailedLogPaused = false;
        m_detailedLogError.clear();
        m_detailedLogText.clear();
        if (enabled) {
            refreshDetailedLog();
        } else {
            clearSharedLogsAfterDisable(cleanupGeneration);
        }
        emit detailedLogChanged();
        emit coreLogChanged();
    }
    bool coreLogAvailable() const {
        return m_diagnosticLog ? m_diagnosticLog->available() : m_logChannel.available() && !m_logFailed;
    }
    Q_INVOKABLE bool lastLogSaveFailed() const { return m_lastLogSaveFailed; }
    Q_INVOKABLE QString saveCoreLog()
    {
        m_lastLogSaveFailed = true;
        if (coreLog().isEmpty())
            return tr("The log is empty or unavailable.");
        QString path, error;
        bool partial = false;
        QString cleanupWarning;
        if (!ErrorLog::saveDetailedReport(&path, &error, &partial, &cleanupWarning))
            return tr("Could not save the log: %1").arg(error);
        m_lastLogSaveFailed = false;
        QString message = tr("Log saved to %1.").arg(path);
        if (partial)
            message += QLatin1Char('\n') +
                tr("The export is partial: some standalone snapshots were unavailable and remain in the organization folder.");
        if (!cleanupWarning.isEmpty())
            message += QLatin1Char('\n') + cleanupWarning;
        return message;
    }
    Q_INVOKABLE QString clearSavedLogs()
    {
        QString error;
        const bool currentCleared = ErrorLog::clearCurrentLog(&error);
        int removed = 0;
        const bool filesCleared = ErrorLog::clearSavedLogs(removed);
        if (m_detailedLogEnabled) refreshDetailedLog();
        emit coreLogChanged();
        if (!currentCleared || !filesCleared)
            return tr("Could not clear the current log or all saved files. Files deleted: %1.").arg(removed);
        return tr("Current log cleared. Files deleted: %1.").arg(removed);
    }
    QUrl yandexLogFormUrl() const
    {
        return QUrl(QStringLiteral("https://forms.yandex.ru/u/6b006dde2c4f89816ddbc8a3"));
    }
    void setReportWebViewAvailable(bool available) { m_reportWebViewAvailable = available; }
    Q_INVOKABLE QString openYandexLogForm()
    {
        if (!m_detailedLogEnabled)
            return tr("The log is empty or unavailable.");
        if (!m_reportWebViewAvailable) {
            qWarning("Yandex form: WebView is not linked into this executable.");
            return tr("The report form is unavailable: the system WebView could not start.");
        }
        return QString();
    }
    Q_INVOKABLE void setRenderSizeCap(int value)
    {
        if (!RuntimeSettings::validRenderCap(value)) {
            m_runtimeSettingsError = tr("Invalid render size.");
        } else if (!RuntimeSettings::save(QStringLiteral("runtime/renderCap"), value)) {
            m_runtimeSettingsError = tr("Could not save the render size.");
        } else {
            m_runtimeSettingsError.clear();
        }
        emit runtimeSettingsChanged();
    }
    Q_INVOKABLE void setAutoInstallRpm(bool enabled)
    {
        if (RuntimeSettings::save(QStringLiteral("rpm/autoInstallStandalone"), enabled))
            m_runtimeSettingsError.clear();
        else
            m_runtimeSettingsError = tr("Could not save automatic RPM installation.");
        emit runtimeSettingsChanged();
    }
    Q_INVOKABLE void setAndroidLocale(const QString &input)
    {
        QString value = input.trimmed();
        value.replace(QLatin1Char('_'), QLatin1Char('-'));
        if (!value.isEmpty() && !RuntimeSettings::validLocale(value)) {
            m_runtimeSettingsError = tr("Enter a language tag such as en-US or de-DE.");
        } else if (!RuntimeSettings::save(QStringLiteral("runtime/locale"), value)) {
            m_runtimeSettingsError = tr("Could not save the language and region.");
        } else {
            m_runtimeSettingsError.clear();
        }
        emit runtimeSettingsChanged();
    }
    Q_INVOKABLE void setNativeUiEnabled(bool enabled)
    {
        if (RuntimeSettings::saveNativeUi(enabled))
            m_runtimeSettingsError.clear();
        else
            m_runtimeSettingsError = tr("Could not save the native elements setting.");
        emit runtimeSettingsChanged();
    }
    Q_INVOKABLE void setAndroidTheme(const QString &value)
    {
        if (!RuntimeSettings::validTheme(value))
            m_runtimeSettingsError = tr("Invalid theme.");
        else if (!RuntimeSettings::save(QStringLiteral("runtime/theme"), value))
            m_runtimeSettingsError = tr("Could not save the theme.");
        else
            m_runtimeSettingsError.clear();
        emit runtimeSettingsChanged();
    }
    Q_INVOKABLE bool validAndroidLocation(const QString &input) const
    {
        return RuntimeSettings::parseLocation(input.trimmed(), nullptr, nullptr);
    }
    Q_INVOKABLE void setAndroidLocation(const QString &input)
    {
        const QString value = input.trimmed();
        if (!value.isEmpty() && !RuntimeSettings::parseLocation(value, nullptr, nullptr))
            m_runtimeSettingsError = tr("Enter a valid latitude and longitude.");
        else if (!RuntimeSettings::save(QStringLiteral("runtime/location"), value))
            m_runtimeSettingsError = tr("Could not save the location.");
        else
            m_runtimeSettingsError.clear();
        emit runtimeSettingsChanged();
    }
    Q_INVOKABLE void setGoogleServicesProvider(const QString &value)
    {
        if (value != QLatin1String("none") && value != QLatin1String("microg")) {
            m_runtimeSettingsError = tr("Invalid Google services provider.");
            emit runtimeSettingsChanged();
            return;
        }
        saveGoogleSetting(QStringLiteral("googleServices/provider"), QStringLiteral("microg"));
    }
    Q_INVOKABLE void setGoogleServicesGmsApkPath(const QString &value)
    {
        saveGoogleSetting(QStringLiteral("googleServices/gmsApkPath"), value);
    }
    Q_INVOKABLE void setGoogleServicesCompanionApkPath(const QString &value)
    {
        m_runtimeSettingsError.clear();
        if (value.isEmpty()) {
            const QString copy = googleServicesCompanionApkPath();
            if (!copy.isEmpty() && (QFileInfo(QFileInfo(copy).absolutePath()).isSymLink() || !QFile::remove(copy)))
                m_runtimeSettingsError = tr("Could not remove the managed copy of microG Companion.");
        } else if (!GoogleServicesRuntime::companionPackage(value, nullptr)) {
            m_runtimeSettingsError = tr("Choose a standalone microG Companion APK (com.android.vending).");
        } else {
            QString error;
            if (!SharedMicrogModule::publish(value, m_sharedMicrogModuleRoot, &error, nullptr,
                                              SharedMicrogModule::Module::Companion))
                m_runtimeSettingsError = tr("Could not import microG Companion: %1").arg(error);
        }
        emit runtimeSettingsChanged();
        emit googleServicesConfigurationChanged();
    }
    Q_INVOKABLE void refreshMicrogAccounts()
    {
        constexpr qint64 maxBytes = 1024 * 1024;
        QStringList accounts;
        QString error;
        const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (base.isEmpty()) {
            error = tr("Could not read microG account list.");
        } else {
            const QDir dataRoot(base);
            const QStringList directories = {
                QStringLiteral("services"),
                QStringLiteral("services/data"),
                QStringLiteral("services/data/services"),
                QStringLiteral("services/data/services/data-microg"),
                QStringLiteral("services/data/services/data-microg/accounts")
            };
            for (const QString &relativePath : directories) {
                const QFileInfo info(dataRoot.filePath(relativePath));
                if ((info.exists() || info.isSymLink()) && (info.isSymLink() || !info.isDir())) {
                    error = tr("Could not read microG account list.");
                    break;
                }
            }

            const QString path = dataRoot.filePath(
                QStringLiteral("services/data/services/data-microg/accounts/accounts.json"));
            const QFileInfo info(path);
            if (error.isEmpty() && (info.exists() || info.isSymLink())) {
                if (info.isSymLink() || !info.isFile() || info.size() > maxBytes) {
                    error = tr("microG account data is invalid.");
                } else {
                    QFile file(path);
                    if (!file.open(QIODevice::ReadOnly)) {
                        error = tr("Could not read microG account list.");
                    } else {
                        const QByteArray contents = file.read(maxBytes + 1);
                        if (file.error() != QFileDevice::NoError) {
                            error = tr("Could not read microG account list.");
                        } else if (contents.size() > maxBytes) {
                            error = tr("microG account data is invalid.");
                        } else {
                            QJsonParseError parseError;
                            const QJsonDocument document = QJsonDocument::fromJson(contents, &parseError);
                            const QJsonValue listValue = document.isObject()
                                ? document.object().value(QStringLiteral("accounts")) : QJsonValue();
                            if (parseError.error != QJsonParseError::NoError ||
                                !listValue.isArray() || listValue.toArray().size() > 128) {
                                error = tr("microG account data is invalid.");
                            } else {
                                const QJsonArray entries = listValue.toArray();
                                for (const QJsonValue &entry : entries) {
                                    if (!entry.isObject()) {
                                        error = tr("microG account data is invalid.");
                                        break;
                                    }
                                    const QJsonObject object = entry.toObject();
                                    const QJsonValue nameValue = object.value(QStringLiteral("name"));
                                    const QJsonValue typeValue = object.value(QStringLiteral("type"));
                                    if (!nameValue.isString() || !typeValue.isString()) {
                                        error = tr("microG account data is invalid.");
                                        break;
                                    }
                                    const QString name = nameValue.toString();
                                    const QString type = typeValue.toString();
                                    bool validName = !name.trimmed().isEmpty() && name.size() <= 512 &&
                                        !type.isEmpty() && type.size() <= 256;
                                    for (const QChar character : name + type)
                                        if (character.category() == QChar::Other_Control) validName = false;
                                    if (!validName) {
                                        error = tr("microG account data is invalid.");
                                        break;
                                    }
                                    if (type == QLatin1String("com.google") && !accounts.contains(name))
                                        accounts.append(name);
                                }
                            }
                        }
                    }
                }
            }
        }
        if (!error.isEmpty()) accounts.clear();
        bool profileFailed = false;
        const QVariantList profiles = MicrogAccountProfiles::read(base, accounts, &profileFailed);
        if (profileFailed != m_microgProfilesFailed) {
            m_microgProfilesFailed = profileFailed;
            if (profileFailed) qWarning() << "microG account profiles: could not read local profiles";
        }
        if (m_microgAccounts != accounts || m_microgAccountProfiles != profiles || m_microgAccountsError != error) {
            m_microgAccounts = accounts;
            m_microgAccountProfiles = profiles;
            m_microgAccountsError = error;
            emit microgAccountsChanged();
        }
    }
    Q_INVOKABLE void openMicrog()
    {
        if (microgBusy()) return;
        const QString selected = googleServicesGmsApkPath();
        const QString path = SharedMicrogModule::selectedGmsCore(selected, m_sharedMicrogModuleRoot);
        const QFileInfo file(path);
        if (path.isEmpty() || (selected.isEmpty() && !file.exists() && !file.isSymLink())) {
            startMicrogUpdate(QString(), true);
            return;
        }
        mg_apk_info info = {};
        const QByteArray apk = path.toUtf8();
        if (!file.isFile() ||
            (path == microgApkPath() && (file.isSymLink() || QFileInfo(file.absolutePath()).isSymLink()))) {
            reportMicrogError(tr("The selected microG APK is missing. Update microG or choose a local APK."));
        } else if (!mg_apk_read_info(apk.constData(), &info) || !mg_apk_gms_name(info.package) ||
                   !mg_apk_is_microg(apk.constData()) || info.split[0] || info.config_for_split[0] ||
                   info.feature_split || info.split_required || info.required_split_types[0]) {
            reportMicrogError(tr("The selected APK is not a supported standalone microG package."));
        } else if (path != selected &&
                   !RuntimeSettings::save(QStringLiteral("googleServices/gmsApkPath"), path)) {
            reportMicrogError(tr("Could not save the microG APK path."));
        } else if (!RuntimeSettings::save(QStringLiteral("googleServices/provider"), QStringLiteral("microg"))) {
            reportMicrogError(tr("Could not enable microG."));
        } else {
            launchMicrog(path);
        }
        emit runtimeSettingsChanged();
        emit googleServicesConfigurationChanged();
        emit microgChanged();
    }
    Q_INVOKABLE void updateMicrog(const QString &path) { startMicrogUpdate(path, false); }
    Q_INVOKABLE bool removeMicrog()
    {
        if (microgBusy() || previewRunning()) {
            reportMicrogError(tr("Close all Android apps before removing microG."));
            return false;
        }
        QString error;
        if (!m_pauseSharedMicrogVault || !m_resumeSharedMicrogVault ||
            !m_pauseSharedMicrogVault(&error)) {
            reportMicrogError(error.isEmpty() ? tr("Could not stop microG before removal.")
                                             : tr("Could not stop microG: %1").arg(error));
            return false;
        }
        QSettings settings;
        const bool removed = SharedMicrogModule::remove(m_sharedMicrogModuleRoot, settings, &error);
        if (removed) {
            m_microgStatus.clear();
            emit runtimeSettingsChanged();
            emit googleServicesConfigurationChanged();
            emit microgChanged();
        }
        m_resumeSharedMicrogVault();
        if (!removed) reportMicrogError(tr("Could not remove microG: %1").arg(error));
        return removed;
    }
    Q_INVOKABLE void installGoogleServicesApk(const QString &path)
    {
        if (microgBusy()) {
            reportMicrogError(tr("Wait for the current microG operation to finish."));
        } else {
            QString error, localPath;
            if (!externalApkPath(path, &localPath, &error)) {
                reportMicrogError(tr("Could not import the selected APK: %1").arg(error));
                emit microgChanged();
                return;
            }
            const auto kind = GoogleServicesRuntime::selectedApk(localPath, &error);
            if (kind == GoogleServicesRuntime::SelectedApk::Microg) {
                qInfo("Google services APK import: microG");
                startMicrogUpdate(localPath, false);
                return;
            }
            if (kind == GoogleServicesRuntime::SelectedApk::Companion) {
                qInfo("Google services APK import: Companion");
                setGoogleServicesCompanionApkPath(localPath);
                if (m_runtimeSettingsError.isEmpty())
                    m_microgStatus = tr("microG Companion imported. It will be available when apps next start.");
                else
                    reportMicrogError(m_runtimeSettingsError);
            } else {
                qWarning("Google services APK import: unsupported APK");
                reportMicrogError(tr("Could not import the selected APK: %1").arg(error));
            }
        }
        emit microgChanged();
    }
    Q_INVOKABLE void openOfficialStore()
    {
        if (externalInstallBusy()) return;
        const QString package = QStringLiteral("com.aurora.store");
        if (QFileInfo(m_store.apkPath(package)).isFile()) {
            launchOfficialStore();
            return;
        }
        m_officialStoreStatus = tr("Aurora Store is not installed. Add its APK to open it.");
        emit officialStoreLaunchFailed(m_officialStoreStatus);
    }
    Q_INVOKABLE void activateManager()
    {
        if (!m_confirmationWindow) return;
        m_confirmationWindow->show();
        m_confirmationWindow->raise();
        m_confirmationWindow->requestActivate();
    }
    bool installConfirmationVisible() const { return m_installVisible; }
    QString installConfirmationToken() const { return m_installToken; }
    QString installConfirmationLabel() const { return m_installLabel; }
    QString installConfirmationPackage() const { return m_installPackage; }
    quint32 installConfirmationVersion() const { return m_installVersion; }
    bool installConfirmationIsUpdate() const { return m_externalPrompt && m_externalInstall.isUpdate(); }
    bool installConfirmationIsBundle() const { return m_bundlePrompt; }

    void setConfirmationWindow(QQuickView *view)
    {
        m_confirmationWindow = view;
        connect(view, &QWindow::activeChanged, this, [this]() {
            if (m_installVisible && m_confirmationWindow && !m_confirmationWindow->isActive())
                unavailableConfirmation();
        });
    }

    Q_INVOKABLE void answerInstall(const QString &token, bool accepted)
    {
        if (!m_installVisible || token != m_installToken) return;
        if (!m_confirmationWindow || !m_confirmationWindow->isActive() || !m_confirmationWindow->isVisible()) {
            unavailableConfirmation();
            return;
        }
        const bool external = m_externalPrompt;
        const bool bundle = m_bundlePrompt;
        clearConfirmation();
        if (bundle) m_bundleInstall.decision(accepted);
        else if (external) m_externalInstall.decision(accepted);
        else m_sessions.decision(token, accepted);
    }

    Q_INVOKABLE void setInstallUiReady(bool ready)
    {
        m_installUiReady = ready;
        if (!ready && !m_installToken.isEmpty()) unavailableConfirmation();
    }

    void externalInstallError(const QString &message)
    {
        m_result = message;
        qWarning().noquote() << "External APK:" << message;
        emit resultChanged();
        emit externalInstallNotice();
        if (m_confirmationWindow && m_installUiReady) {
            m_confirmationWindow->show();
            m_confirmationWindow->raise();
            m_confirmationWindow->requestActivate();
        }
    }

    void requestExternalInstall(const QString &path)
    {
        qInfo("APK import: source=external");
        QString error;
        if (externalInstallBusy()) {
            externalInstallError(tr("Another installation is in progress."));
            return;
        }
        const QString suffix = QFileInfo(path).suffix().toLower();
        if (suffix == QLatin1String("apks") || suffix == QLatin1String("xapk")) {
            installApk(path);
            return;
        }
        if (!m_externalInstall.start(path, &error, QString(), true)) {
            externalInstallError(error);
            return;
        }
        m_result = tr("Inspecting the selected APK...");
        emit resultChanged();
        emit externalInstallBusyChanged();
    }

    bool requestStoreHandoff(const QString &path, QString *error)
    {
        return requestStoreHandoff(path, QString(), error);
    }

    bool requestStoreHandoff(const QString &path, const QString &expectedPackage, QString *error)
    {
        if (externalInstallBusy()) {
            if (error) *error = tr("Another installation is in progress.");
            return false;
        }
        m_storeHandoff = true;
        const bool bundle = path.endsWith(QLatin1String(".apks"), Qt::CaseInsensitive) ||
                            path.endsWith(QLatin1String(".xapk"), Qt::CaseInsensitive);
        if (bundle) m_bundleInstall.setLanguages(RuntimeSettings::locale());
        const bool started = bundle ? m_bundleInstall.start(path, error, true, expectedPackage)
                                    : m_externalInstall.start(path, error, expectedPackage, true, true);
        if (!started) {
            m_storeHandoff = false;
            return false;
        }
        m_result = tr("Inspecting the selected APK...");
        emit resultChanged();
        emit externalInstallBusyChanged();
        return true;
    }

    Q_INVOKABLE bool handoffStoreDownload(const QString &path, const QString &expectedPackage)
    {
        QString error;
        if (requestStoreHandoff(path, expectedPackage, &error)) return true;
        m_result = error;
        qWarning().noquote() << error;
        emit resultChanged();
        emit externalInstallNotice();
        return false;
    }

    Q_INVOKABLE void loadPopularPlayStoreApps()
    {
        requestPopularPlayStoreApps(false);
    }

    Q_INVOKABLE void refreshPopularPlayStoreApps()
    {
        requestPopularPlayStoreApps(true);
    }

    void requestPopularPlayStoreApps(bool refresh)
    {
        if (playStoreBrowsingBusy()) {
            setPlayStoreBusyNotice(tr("Another installation or store request is in progress."));
            return;
        }
        if (!refresh && m_playStorePopularLoaded) {
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: popular cache reused"), false);
            m_playStoreResults = m_playStorePopularResults;
            m_playStoreBrowsingStatus = m_playStoreResults.isEmpty()
                ? tr("No popular apps are available.") : QString();
            emit playStoreChanged();
            return;
        }
        m_playStoreResults.clear();
        QJsonObject request;
        request.insert(QStringLiteral("action"), QStringLiteral("popular"));
        if (refresh)
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: popular refresh requested"), false);
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: loading popular apps"), false);
        m_playStoreBrowsingStatus.clear();
        beginConcurrentStoreRequest(QStringLiteral("browse"), request);
    }

    Q_INVOKABLE void searchPlayStore(const QString &query)
    {
        const QString normalized = query.trimmed();
        if (normalized.isEmpty() || normalized.size() > 128) {
            m_playStoreBrowsingStatus = tr("Enter a search query of 1–128 characters.");
            emit managerError(m_playStoreBrowsingStatus);
            emit playStoreChanged();
            return;
        }
        const bool replacingPopular = !m_playStoreBrowseRequestId.isEmpty() &&
            m_playStoreBrowseActive.value(QStringLiteral("action")).toString() == QLatin1String("popular");
        if (playStoreBrowsingBusy() && !replacingPopular) {
            setPlayStoreBusyNotice(tr("Another installation or store request is in progress."));
            return;
        }
        if (replacingPopular)
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: search replaces popular"), false);
        m_playStoreResults.clear();
        QJsonObject request;
        request.insert(QStringLiteral("action"), QStringLiteral("search"));
        request.insert(QStringLiteral("query"), normalized);
        m_playStoreBrowsingStatus = tr("Searching Google Play...");
        beginConcurrentStoreRequest(QStringLiteral("browse"), request);
    }

    Q_INVOKABLE void cancelPlayStoreBrowsing()
    {
        if (!m_playStoreBrowseRequestId.isEmpty()) {
            if (!cancelConcurrentStoreRequest(QStringLiteral("browse"))) return;
            m_playStoreBrowsingStatus.clear();
            emit playStoreChanged();
            return;
        }
        if (!m_playStoreBusy ||
            (m_playStoreRequestAction != QLatin1String("search") &&
             m_playStoreRequestAction != QLatin1String("popular")))
            return;
        const bool queued = !m_playStorePendingRequest.isEmpty();
        if (!queued && (!m_nativeStoreHelperRunning || !m_embeddedStoreHelper || m_playStoreRequestId.isEmpty())) {
            emit managerError(tr("Could not stop the store request."));
            return;
        }
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: browsing cancellation requested"), false);
        m_playStoreBrowsingStatus.clear();
        m_playStoreRequestAction.clear();
        m_playStoreStatus.clear();
        m_playStoreProgress = -1;
        if (queued) {
            m_playStorePendingRequest = QJsonObject();
            m_playStorePendingStatus.clear();
            m_playStoreBusy = false;
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: browsing canceled"), false);
        } else {
            m_playStoreRequestId.clear();
            m_playStoreBrowseCancelPending = true;
            m_embeddedStoreHelper->stop();
        }
        emit playStoreChanged();
    }

    Q_INVOKABLE void checkPlayStoreUpdates()
    {
        if (m_playStoreUpdatesBusy) {
            setPlayStoreBusyNotice(tr("Another installation or store request is in progress."));
            return;
        }
        m_playStoreUpdates.clear();
        m_playStoreUpdatesAllCurrent = false;
        m_playStoreUpdateVersions.clear();
        m_playStoreUpdatesStatus.clear();
        m_playStoreUpdateInstallUnknown = 0;
        m_playStoreUpdateVersions = PlayStoreUpdates::installedVersions(
            installedApps(), [this](const QString &package) {
                return static_cast<StandaloneInstallStatus::State>(standaloneInstallState(package));
            }, &m_playStoreUpdateInstallUnknown);
        QJsonArray packages;
        for (auto it = m_playStoreUpdateVersions.constBegin(); it != m_playStoreUpdateVersions.constEnd(); ++it)
            if (it.value().toLongLong() > 0) packages.append(it.key());
        if (m_playStoreUpdateVersions.isEmpty()) {
            m_playStoreUpdatesStatus = m_playStoreUpdateInstallUnknown > 0
                ? tr("Could not check apps: %1.").arg(m_playStoreUpdateInstallUnknown)
                : tr("There are no installed standalone apps to check.");
            if (m_playStoreUpdateInstallUnknown > 0) emit managerError(m_playStoreUpdatesStatus);
            emit playStoreChanged();
            return;
        }
        if (packages.isEmpty()) {
            m_playStoreUpdatesStatus = tr("Could not check apps: %1.")
                .arg(m_playStoreUpdateVersions.size() + m_playStoreUpdateInstallUnknown);
            emit managerError(m_playStoreUpdatesStatus);
            emit playStoreChanged();
            return;
        }
        QJsonObject request;
        request.insert(QStringLiteral("action"), QStringLiteral("updates"));
        request.insert(QStringLiteral("packages"), packages);
        m_playStoreUpdatesBusy = true;
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: checking app updates"), false);
        beginConcurrentStoreRequest(QStringLiteral("updates"), request);
    }

    Q_INVOKABLE void cancelPlayStoreUpdatesCheck()
    {
        if (!m_playStoreUpdatesBusy) return;
        if (!m_playStoreConcurrentUpdatesId.isEmpty()) {
            if (!cancelConcurrentStoreRequest(QStringLiteral("updates"))) return;
            m_playStoreUpdatesBusy = false;
            m_playStoreUpdatesStatus.clear();
            m_playStoreUpdateVersions.clear();
            m_playStoreUpdateInstallUnknown = 0;
            emit playStoreChanged();
            return;
        }
        const bool queued = !m_playStorePendingRequest.isEmpty();
        if (!queued && (!m_nativeStoreHelperRunning || !m_embeddedStoreHelper || m_playStoreRequestId.isEmpty())) {
            emit managerError(tr("Could not stop the update check."));
            return;
        }
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: update check cancellation requested"), false);
        m_playStoreUpdatesBusy = false;
        m_playStoreUpdatesStatus.clear();
        m_playStoreUpdateVersions.clear();
        m_playStoreUpdateInstallUnknown = 0;
        m_playStoreProgress = -1;
        m_playStoreStatus.clear();
        if (queued) {
            m_playStorePendingRequest = QJsonObject();
            m_playStorePendingStatus.clear();
        } else {
            m_playStoreRequestId.clear();
            m_playStoreUpdatesCancelPending = true;
            m_embeddedStoreHelper->stop();
            emit playStoreChanged();
            return;
        }
        m_playStoreBusy = false;
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: update check canceled"), false);
        emit playStoreChanged();
    }

    Q_INVOKABLE void downloadPlayStoreUpdate(const QString &packageName)
    {
        if (m_playStoreBusy || externalInstallBusy() || standaloneRpmBusy()) {
            emit managerError(tr("Another installation or store request is in progress."));
            return;
        }
        if (!m_playStoreUpdates.contains(packageName)) {
            emit managerError(tr("Check for updates again before downloading."));
            return;
        }
        const int installState = standaloneInstallState(packageName);
        if (installState != static_cast<int>(StandaloneInstallStatus::State::Installed)) {
            m_playStoreUpdates.remove(packageName);
            emit playStoreChanged();
            emit managerError(installState == static_cast<int>(StandaloneInstallStatus::State::Absent)
                ? tr("The standalone app is not installed.")
                : tr("Standalone status is unavailable; the update was not downloaded."));
            return;
        }
        bool matches = false;
        for (const QVariant &entry : installedApps()) {
            const QVariantMap app = entry.toMap();
            if (app.value(QStringLiteral("package")).toString() == packageName &&
                app.value(QStringLiteral("versionCode")).toLongLong() ==
                    m_playStoreUpdateVersions.value(packageName).toLongLong()) {
                matches = true;
                break;
            }
        }
        if (!matches) {
            m_playStoreUpdates.remove(packageName);
            emit playStoreChanged();
            emit managerError(tr("The app changed. Check for updates again."));
            return;
        }
        m_playStoreUpdating = true;
        m_playStoreDownloadVersion = m_playStoreUpdateVersions.value(packageName).toLongLong();
        m_playStoreDownloadPaused = false;
        m_playStoreDownloadPackage = packageName;
        QJsonObject request;
        request.insert(QStringLiteral("action"), QStringLiteral("download"));
        request.insert(QStringLiteral("packageName"), packageName);
        request.insert(QStringLiteral("minimumVersionCode"),
                       m_playStoreUpdateVersions.value(packageName).toString());
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: downloading app update"), false);
        beginNativeStoreRequest(request, tr("Preparing the app download..."));
    }

    Q_INVOKABLE void loadPlayStoreScreenshots(const QString &packageName)
    {
        bool found = false;
        for (const QVariant &item : m_playStoreResults) {
            if (item.toMap().value(QStringLiteral("packageName")).toString() == packageName) {
                found = true;
                break;
            }
        }
        m_playStoreScreenshots.clear();
        m_playStoreScreenshotsPackage = packageName;
        m_playStoreScreenshotsError.clear();
        m_playStoreScreenshotsRequestId.clear();
        m_playStoreScreenshotsPending = false;
        m_playStoreScreenshotFailureLogged = false;
        if (!found) {
            finishPlayStoreScreenshots(false);
            return;
        }
        m_playStoreScreenshotsBusy = true;
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: loading screenshots"), false);
        beginNativeStoreScreenshots();
    }

    Q_INVOKABLE void reportPlayStoreScreenshotFailure()
    {
        if (m_playStoreScreenshotFailureLogged) return;
        m_playStoreScreenshotFailureLogged = true;
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: screenshot image failed"), true);
    }

    Q_INVOKABLE void downloadPlayStoreApp(const QString &packageName)
    {
        if (m_playStoreBusy || externalInstallBusy()) {
            setPlayStoreBusyNotice(tr("Another installation or store request is in progress."));
            return;
        }
        bool found = false;
        QString title;
        for (const QVariant &item : m_playStoreResults) {
            const QVariantMap app = item.toMap();
            if (!packageName.isEmpty() &&
                app.value(QStringLiteral("packageName")).toString() == packageName) {
                found = true;
                title = app.value(QStringLiteral("title")).toString().trimmed();
                break;
            }
        }
        if (!found) {
            setPlayStoreError(tr("Select an app from the current search results."));
            return;
        }
        if (title.isEmpty() || title == packageName) {
            setPlayStoreError(tr("The app name is unavailable. Refresh the store and try again."));
            return;
        }
        m_playStoreUpdating = false;
        m_playStoreDownloadPaused = false;
        m_playStoreDownloadPackage = packageName;
        QJsonObject request;
        request.insert(QStringLiteral("action"), QStringLiteral("download"));
        request.insert(QStringLiteral("packageName"), packageName);
        beginNativeStoreRequest(request, tr("Preparing the app download..."));
    }

    Q_INVOKABLE void cancelPlayStoreDownload()
    {
        if (!playStoreCanCancelDownload()) return;
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: download cancellation requested"), false);
        if (!m_playStorePendingRequest.isEmpty()) {
            m_playStorePendingRequest = QJsonObject();
            m_playStorePendingStatus.clear();
            m_playStoreBusy = false;
            m_playStoreUpdating = false;
            m_playStoreDownloadPaused = false;
            m_playStoreDownloadPackage.clear();
            m_playStoreProgress = -1;
            m_playStoreStatus.clear();
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: download canceled"), false);
            emit playStoreChanged();
            return;
        }
        m_playStoreCancelRequestId = m_playStoreRequestId;
        m_playStoreRequestId.clear();
        m_playStoreDownloadPaused = false;
        m_playStoreProgress = -1;
        m_playStoreStatus = tr("Canceling download...");
        m_embeddedStoreHelper->cancelDownload();
        emit playStoreChanged();
    }

    bool writeNativeStoreDownloadPauseState(bool paused)
    {
        QJsonObject control;
        control.insert(QStringLiteral("requestId"), m_playStoreRequestId);
        control.insert(QStringLiteral("paused"), paused);
        const QByteArray contents = QJsonDocument(control).toJson(QJsonDocument::Compact);
        QSaveFile file(QDir(nativeStoreHelperProtocolDirectory()).filePath(QStringLiteral("download-control.json")));
        return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.commit();
    }

    Q_INVOKABLE void togglePlayStoreDownloadPause()
    {
        if (!playStoreCanPauseDownload()) return;
        const bool paused = !m_playStoreDownloadPaused;
        if (m_playStorePendingRequest.isEmpty() && !writeNativeStoreDownloadPauseState(paused)) {
            emit managerError(tr("Could not change the download state."));
            return;
        }
        m_playStoreDownloadPaused = paused;
        const QString event = m_playStoreUpdating
            ? (paused ? QStringLiteral("Store helper: update pause requested")
                      : QStringLiteral("Store helper: update resume requested"))
            : (paused ? QStringLiteral("Store helper: download pause requested")
                      : QStringLiteral("Store helper: download resume requested"));
        ErrorLog::record(QStringLiteral("Android"), event, false);
        emit playStoreChanged();
    }

    Q_INVOKABLE void togglePlayStoreUpdatePause()
    {
        if (playStoreCanPauseUpdate()) togglePlayStoreDownloadPause();
    }

    Q_INVOKABLE void installApk(const QString &path)
    {
        qInfo("APK import: source=manager");
        if (externalInstallBusy()) {
            externalInstallError(tr("Another installation is in progress."));
            return;
        }
        const QString suffix = QFileInfo(path).suffix().toLower();
        if (suffix == QLatin1String("apks") || suffix == QLatin1String("xapk")) {
            qInfo("APK import: format=bundle");
            QString error;
            m_bundleInstall.setLanguages(RuntimeSettings::locale());
            if (!m_bundleInstall.start(path, &error)) {
                externalInstallError(error);
                return;
            }
            m_result = tr("Importing the split APK bundle...");
            emit resultChanged();
            emit externalInstallBusyChanged();
            return;
        }
        qInfo("APK import: format=single");
        requestExternalInstall(path);
    }

    Q_INVOKABLE bool removeApp(const QString &package)
    {
        m_appResultPackage = package;
        if (m_removingPackages.contains(package)) {
            m_appResult = tr("This app is already being removed.");
            emit managerError(m_appResult);
            emit appResultChanged();
            return false;
        }
        const int installState = standaloneInstallState(package);
        if (installState != static_cast<int>(StandaloneInstallStatus::State::Absent)) {
            m_appResult = installState == static_cast<int>(StandaloneInstallStatus::State::Installed)
                ? tr("Uninstall the standalone RPM before deleting this app.")
                : tr("Standalone status is unavailable; this app was not deleted.");
            emit managerError(m_appResult);
            emit appResultChanged();
            return false;
        }
        if ((standaloneRpmBusy() && m_standalonePackage == package) ||
            m_automaticRpmQueue.contains(package) || m_rpmInstallerHandoffs.contains(package) ||
            m_automaticRpmPendingHandoffs.contains(package)) {
            m_appResult = tr("Wait for RPM creation to finish before removing an app.");
            emit managerError(m_appResult);
            emit appResultChanged();
            return false;
        }
        if (m_playStoreBusy && m_playStoreDownloadPackage == package) {
            m_appResult = tr("Wait for the app download to finish before removing it.");
            emit managerError(m_appResult);
            emit appResultChanged();
            return false;
        }
        if (isAppRunning(package)) {
            m_appResult = tr("Close the app before removing it.");
            emit managerError(m_appResult);
            emit appResultChanged();
            return false;
        }
        m_removingPackages.insert(package);
        auto *worker = new LibraryStoreWorker(appStoragePath(), LibraryStoreWorker::Remove, {package});
        connect(worker, &QThread::finished, this, [this, worker, package]() {
            m_removingPackages.remove(package);
            if (!worker->removed) emit managerError(worker->message);
            if (m_appResultPackage == package) {
                m_appResult = worker->removed ? QString() : worker->message;
                emit appResultChanged();
            }
            notifyInstalledAppsChanged(package);
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
        return true;
    }

    Q_INVOKABLE void forceCloseApp(const QString &package)
    {
        m_appResultPackage = package;
        m_forcedClosing.insert(package);
        m_appResult = tr("Stopping %1...").arg(package);
        if (package == QLatin1String("com.aurora.store") && m_embeddedStoreRunning && m_embeddedStore) {
            m_embeddedStore->stop();
            m_forcedClosing.remove(package);
        } else if (!m_sessions.kill(package)) {
            m_forcedClosing.remove(package);
            m_appResult = tr("%1 is not running.").arg(package);
            emit managerError(m_appResult);
        }
        emit appResultChanged();
    }

    Q_INVOKABLE void runInstalled(const QString &package)
    {
        if (standaloneLaunchBusy()) return;
        const QString appPath = m_store.appPath(package);
        const QString lockPath = m_store.lockPath(package);
        if (!appPath.isEmpty() && !lockPath.isEmpty()) {
            QLockFile lock(lockPath);
            lock.setStaleLockTime(0);
            if (lock.tryLock(0) && appStorageHasPendingUpdate(appPath)) {
                emit standaloneInstallOffered(
                    package, tr("The APK update is waiting for its RPM. Retry installation to finish it."));
                return;
            }
        }
        m_appResultPackage = package;
        const int installState = standaloneInstallState(package);
        QString error;
        if (installState != static_cast<int>(StandaloneInstallStatus::State::Installed)) {
            error = installState == static_cast<int>(StandaloneInstallStatus::State::Absent)
                ? tr("The standalone app is not installed.")
                : tr("Standalone status is unavailable; the app was not started.");
        } else {
            const QString rpmDirectory = QDir(m_store.appPath(package)).filePath(QStringLiteral("standalone-rpm"));
            const QString appId = StandaloneAppMapping::read(rpmDirectory);
            if (appId.isEmpty()) {
                error = tr("The standalone app mapping was not found.");
            } else {
                StandaloneStart *start = new StandaloneStart(this);
                m_standaloneStart = start;
                connect(start, &StandaloneStart::finished, this,
                        [this, start, package](bool accepted, const QString &message) {
                    m_appResultPackage = package;
                    m_appResult = accepted ? QString()
                        : tr("Could not start the standalone app: %1").arg(message);
                    if (!accepted) emit managerError(m_appResult);
                    m_standaloneStart.clear();
                    start->deleteLater();
                    emit standaloneLaunchChanged();
                    emit appResultChanged();
                });
                if (start->start(appId, &error)) {
                    m_appResult.clear();
                    emit standaloneLaunchChanged();
                    emit appResultChanged();
                    return;
                }
                m_standaloneStart.clear();
                start->deleteLater();
            }
        }
        m_appResult = error;
        qWarning().noquote() << m_appResult;
        emit managerError(m_appResult);
        emit appResultChanged();
    }

signals:
    void storeHandoffFinished(bool retry, bool installed, const QByteArray &fingerprint);
    void standaloneRpmChanged();
    void standaloneLaunchChanged();
    void standaloneRpmError(const QString &appPackage, const QString &message);
    void automaticRpmPrepared(const QString &appPackage, bool success);
    void standaloneInstallOffered(const QString &appPackage, const QString &message);
    void runtimeSettingsChanged();
    void googleServicesConfigurationChanged();
    void coreLogChanged();
    void detailedLogChanged();
    void resultChanged();
    void appResultChanged();
    void previewRunningChanged();
    void externalInstallBusyChanged();
    void externalInstallNotice();
    void installedAppsChanged();
    void libraryImportCommitting(const QString &appPackage);
    void libraryAppAddedNotice(const QString &appPackage);
    void microgChanged();
    void microgAccountsChanged();
    void microgPreviewRequested();
    void officialStorePreviewRequested();
    void playStoreChanged();
    void officialStoreLaunchFailed(const QString &message);
    void microgDownloadNotification(const QString &message, int percent, bool complete);
    void managerError(const QString &message);
    void installConfirmationChanged();

private:
    void recoverStandaloneUpdates()
    {
        if (m_standaloneRecoveryWorker || appStoragePath().isEmpty()) return;
        auto *worker = new StandaloneUpdateRecoveryWorker(appStoragePath());
        m_standaloneRecoveryWorker = worker;
        connect(worker, &QThread::finished, this, [this, worker]() {
            m_standaloneRecoveryWorker = nullptr;
            for (const QString &package : worker->completed) {
                m_externalInstall.standaloneRpmPublished(package);
                m_bundleInstall.standaloneRpmPublished(package);
                m_standaloneVisibility.forget(package);
                notifyInstalledAppsChanged(package);
                const bool trackedHandoff = m_pendingStandaloneHandoffs.remove(package);
                if (m_standalonePackage == package && (trackedHandoff ||
                    m_standaloneRpmStatus == standaloneRpmInstallTimeoutMessage())) {
                    m_standaloneOperationSucceeded = true;
                    m_standaloneRpmStatus = tr("The APK update completed.");
                    emit standaloneRpmChanged();
                }
            }
            for (auto it = worker->errors.cbegin(); it != worker->errors.cend(); ++it) {
                if (m_standaloneRecoveryErrors.value(it.key()) == it.value()) continue;
                const QString message = tr("Could not recover the APK update for %1: %2").arg(it.key(), it.value());
                ErrorLog::record(QStringLiteral("APK"), message, true);
                emit managerError(message);
            }
            m_standaloneRecoveryErrors = worker->errors;
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

#ifdef ACL_PROBE_TESTING
    friend struct ProbeStoreDownloadTest;
#endif
    QString nativeStoreHelperPackage() const
    {
        return QStringLiteral("ru.androidcompatibilitylayer.storehelper");
    }

    QString nativeStoreHelperApk() const
    {
        return Aurora::Application::pathTo(QStringLiteral("native-store-helper.apk")).toLocalFile();
    }

    QString nativeStoreHelperProtocolDirectory() const
    {
        const QString package = nativeStoreHelperPackage();
        const QString apps = appStoragePath();
        return apps.isEmpty() ? QString() : QDir(apps).filePath(
            QStringLiteral("%1/sdcard/Android/data/%1/files/native-store").arg(package));
    }

    bool writeConcurrentStoreRequest(const QString &channel, const QJsonObject &request)
    {
        QSaveFile file(QDir(nativeStoreHelperProtocolDirectory()).filePath(channel + QStringLiteral("-request.json")));
        const QByteArray contents = QJsonDocument(request).toJson(QJsonDocument::Compact);
        return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.commit();
    }

    void beginConcurrentStoreRequest(const QString &channel, QJsonObject request)
    {
        QString &id = channel == QLatin1String("browse")
            ? m_playStoreBrowseRequestId : m_playStoreConcurrentUpdatesId;
        QJsonObject &pending = channel == QLatin1String("browse")
            ? m_playStoreBrowsePending : m_playStoreConcurrentUpdatesPending;
        QJsonObject &active = channel == QLatin1String("browse")
            ? m_playStoreBrowseActive : m_playStoreConcurrentUpdatesActive;
        if (m_playStoreBusy && !m_playStoreDownloadPackage.isEmpty())
            ErrorLog::record(QStringLiteral("Android"), channel == QLatin1String("browse")
                ? QStringLiteral("Store helper: browsing during download")
                : QStringLiteral("Store helper: checking updates during download"), false);
        id = QUuid::createUuid().toString().mid(1, 36);
        request.insert(QStringLiteral("requestId"), id);
        active = request;
        if (!m_nativeStoreHelperRunning) {
            QString error;
            if (!startNativeStoreHelper(&error)) {
                id.clear();
                active = QJsonObject();
                if (channel == QLatin1String("updates")) {
                    m_playStoreUpdatesBusy = false;
                    m_playStoreUpdatesStatus = error;
                } else {
                    m_playStoreBrowsingStatus = error;
                }
                emit managerError(error);
                emit playStoreChanged();
                return;
            }
        }
        if (m_embeddedStoreHelper && m_embeddedStoreHelper->stopping()) {
            pending = request;
        } else if (!writeConcurrentStoreRequest(channel, request)) {
            id.clear();
            active = QJsonObject();
            const QString error = tr("Could not send a request to the native store helper.");
            if (channel == QLatin1String("updates")) {
                m_playStoreUpdatesBusy = false;
                m_playStoreUpdatesStatus = error;
            } else {
                m_playStoreBrowsingStatus = error;
            }
            emit managerError(error);
        }
        emit playStoreChanged();
    }

    bool cancelConcurrentStoreRequest(const QString &channel)
    {
        QString &id = channel == QLatin1String("browse")
            ? m_playStoreBrowseRequestId : m_playStoreConcurrentUpdatesId;
        QJsonObject &pending = channel == QLatin1String("browse")
            ? m_playStoreBrowsePending : m_playStoreConcurrentUpdatesPending;
        QJsonObject &active = channel == QLatin1String("browse")
            ? m_playStoreBrowseActive : m_playStoreConcurrentUpdatesActive;
        if (pending.isEmpty()) {
            QJsonObject cancel;
            cancel.insert(QStringLiteral("requestId"), QUuid::createUuid().toString().mid(1, 36));
            cancel.insert(QStringLiteral("action"), QStringLiteral("cancel"));
            if (!writeConcurrentStoreRequest(channel, cancel)) {
                emit managerError(tr("Could not stop the store request."));
                return false;
            }
        }
        pending = QJsonObject();
        active = QJsonObject();
        id.clear();
        ErrorLog::record(QStringLiteral("Android"), channel == QLatin1String("browse")
            ? QStringLiteral("Store helper: browsing cancellation requested")
            : QStringLiteral("Store helper: update check cancellation requested"), false);
        return true;
    }

    void flushConcurrentStoreRequests()
    {
        for (const QString &channel : {QStringLiteral("browse"), QStringLiteral("updates")}) {
            QJsonObject &pending = channel == QLatin1String("browse")
                ? m_playStoreBrowsePending : m_playStoreConcurrentUpdatesPending;
            QString &id = channel == QLatin1String("browse")
                ? m_playStoreBrowseRequestId : m_playStoreConcurrentUpdatesId;
            QJsonObject &active = channel == QLatin1String("browse")
                ? m_playStoreBrowseActive : m_playStoreConcurrentUpdatesActive;
            if (pending.isEmpty()) continue;
            if (!m_nativeStoreHelperRunning || !writeConcurrentStoreRequest(channel, pending)) {
                id.clear();
                active = QJsonObject();
                const QString error = tr("Could not send a request to the native store helper.");
                if (channel == QLatin1String("updates")) {
                    m_playStoreUpdatesBusy = false;
                    m_playStoreUpdatesStatus = error;
                } else {
                    m_playStoreBrowsingStatus = error;
                }
                emit managerError(error);
            }
            pending = QJsonObject();
        }
        emit playStoreChanged();
    }

    void failInterruptedConcurrentStoreRequests()
    {
        bool interrupted = false;
        if (!m_playStoreBrowseRequestId.isEmpty() && m_playStoreBrowsePending.isEmpty()) {
            m_playStoreBrowseRequestId.clear();
            m_playStoreBrowseActive = QJsonObject();
            m_playStoreBrowsingStatus = tr("The native store helper stopped unexpectedly.");
            interrupted = true;
        }
        if (!m_playStoreConcurrentUpdatesId.isEmpty() && m_playStoreConcurrentUpdatesPending.isEmpty()) {
            m_playStoreConcurrentUpdatesId.clear();
            m_playStoreConcurrentUpdatesActive = QJsonObject();
            m_playStoreUpdatesBusy = false;
            m_playStoreUpdatesStatus = tr("Could not check app updates.");
            interrupted = true;
        }
        if (interrupted) emit managerError(tr("The native store helper stopped unexpectedly."));
    }

    bool startNativeStoreHelper(QString *error)
    {
        if (m_nativeStoreHelperRunning) return true;
        if (!m_embeddedStoreHelper) {
            if (error) *error = tr("The Android runtime helper is unavailable.");
            return false;
        }
        const QString package = nativeStoreHelperPackage();
        const QString apk = nativeStoreHelperApk();
        const QFileInfo apkInfo(apk);
        mg_apk_info info = {};
        const QByteArray apkPath = apk.toUtf8();
        const bool invalidApk = !apkInfo.isFile() || apkInfo.isSymLink() ||
            !mg_apk_read_info(apkPath.constData(), &info) ||
            QString::fromUtf8(info.package) != package || info.split[0] || info.config_for_split[0] ||
            info.feature_split || info.split_required || info.required_split_types[0];
        mg_apk_info_free(&info);
        if (invalidApk) {
            if (error) *error = tr("The native store helper APK is unavailable or invalid.");
            return false;
        }
        const QString directory = nativeStoreHelperProtocolDirectory();
        const QString output = QDir(directory).filePath(QStringLiteral("output"));
        if (directory.isEmpty() || !QDir().mkpath(output) ||
            QFileInfo(directory).isSymLink() || QFileInfo(output).isSymLink()) {
            if (error) *error = tr("Cannot access the native store helper storage.");
            return false;
        }
        const QStringList protocolFiles = {
            QStringLiteral("request.json"), QStringLiteral("progress.json"), QStringLiteral("result.json"),
            QStringLiteral("download-control.json"),
            QStringLiteral("details-request.json"), QStringLiteral("details-result.json"),
            QStringLiteral("browse-request.json"), QStringLiteral("browse-progress.json"),
            QStringLiteral("browse-result.json"), QStringLiteral("updates-request.json"),
            QStringLiteral("updates-progress.json"), QStringLiteral("updates-result.json")
        };
        for (const QString &name : protocolFiles) {
            const QFileInfo stale(QDir(directory).filePath(name));
            if ((stale.exists() || stale.isSymLink()) &&
                (stale.isSymLink() || !stale.isFile() || !QFile::remove(stale.absoluteFilePath()))) {
                if (error) *error = tr("Cannot clear stale native store helper state.");
                return false;
            }
        }
        QStringList arguments;
        arguments << QStringLiteral("--store-helper-preview") << m_androidRoot
                  << m_store.dataPath(package) << apk << QString() << QString() << QString();
        const QPointer<Probe> self(this);
        const QString instance = QUuid::createUuid().toString();
        m_nativeStoreHelperRunning = true;
        QString startError;
        if (!m_embeddedStoreHelper->start(arguments, m_diagnosticLog,
                [self](int code, bool crashed) {
                    if (!self) return;
                    Probe *probe = self.data();
                    probe->pollNativeStoreHelper();
                    probe->m_nativeStoreHelperRunning = false;
                    probe->m_playStorePollTimer.stop();
                    const bool canceledRequest = probe->m_playStoreUpdatesCancelPending ||
                        probe->m_playStoreBrowseCancelPending || !probe->m_playStoreCancelRequestId.isEmpty();
                    if (probe->m_playStoreUpdatesCancelPending) {
                        probe->m_playStoreUpdatesCancelPending = false;
                        if (probe->m_playStorePendingRequest.isEmpty())
                            probe->m_playStoreBusy = false;
                        ErrorLog::record(QStringLiteral("Android"),
                                         QStringLiteral("Store helper: update check canceled"), false);
                    }
                    if (probe->m_playStoreBrowseCancelPending) {
                        probe->m_playStoreBrowseCancelPending = false;
                        if (probe->m_playStorePendingRequest.isEmpty())
                            probe->m_playStoreBusy = false;
                        ErrorLog::record(QStringLiteral("Android"),
                                         QStringLiteral("Store helper: browsing canceled"), false);
                    }
                    if (!probe->m_playStoreCancelRequestId.isEmpty()) {
                        if (!probe->m_playStoreBrowseRequestId.isEmpty() &&
                            probe->m_playStoreBrowsePending.isEmpty())
                            probe->m_playStoreBrowsePending = probe->m_playStoreBrowseActive;
                        if (!probe->m_playStoreConcurrentUpdatesId.isEmpty() &&
                            probe->m_playStoreConcurrentUpdatesPending.isEmpty())
                            probe->m_playStoreConcurrentUpdatesPending = probe->m_playStoreConcurrentUpdatesActive;
                        const QString output = QDir(probe->nativeStoreHelperProtocolDirectory())
                            .filePath(QStringLiteral("output"));
                        const bool cleaned = removeNativeStoreDownloadFiles(output, probe->m_playStoreCancelRequestId);
                        probe->m_playStoreCancelRequestId.clear();
                        if (probe->m_playStorePendingRequest.isEmpty()) {
                            probe->m_playStoreBusy = false;
                            probe->m_playStoreUpdating = false;
                            probe->m_playStoreDownloadPaused = false;
                            probe->m_playStoreDownloadPackage.clear();
                            probe->m_playStoreProgress = -1;
                            probe->m_playStoreStatus.clear();
                        }
                        ErrorLog::record(QStringLiteral("Android"), cleaned
                            ? QStringLiteral("Store helper: download canceled")
                            : QStringLiteral("Store helper: canceled download cleanup failed"), !cleaned);
                        if (!cleaned)
                            emit probe->managerError(probe->tr("Could not remove the canceled download's temporary files."));
                    }
                    if (probe->m_playStoreScreenshotsBusy && !probe->m_playStoreScreenshotsPending)
                        probe->finishPlayStoreScreenshots(false);
                    probe->failInterruptedConcurrentStoreRequests();
                    if (!probe->m_playStorePendingRequest.isEmpty() || probe->m_playStoreScreenshotsPending ||
                        !probe->m_playStoreBrowsePending.isEmpty() ||
                        !probe->m_playStoreConcurrentUpdatesPending.isEmpty()) {
                        emit probe->playStoreChanged();
                        QTimer::singleShot(0, probe, [self]() {
                            if (!self) return;
                            const QJsonObject request = self->m_playStorePendingRequest;
                            const QString status = self->m_playStorePendingStatus;
                            self->m_playStorePendingRequest = QJsonObject();
                            self->m_playStorePendingStatus.clear();
                            if (!request.isEmpty()) {
                                ErrorLog::record(QStringLiteral("Android"),
                                                 QStringLiteral("Store helper: restarting for pending request"), false);
                                self->beginNativeStoreRequest(request, status);
                            }
                            if ((!self->m_playStoreBrowsePending.isEmpty() ||
                                 !self->m_playStoreConcurrentUpdatesPending.isEmpty()) &&
                                !self->m_nativeStoreHelperRunning) {
                                QString error;
                                if (!self->startNativeStoreHelper(&error))
                                    emit self->managerError(error);
                            }
                            self->flushConcurrentStoreRequests();
                            if (self->m_playStoreScreenshotsPending) {
                                self->m_playStoreScreenshotsPending = false;
                                self->beginNativeStoreScreenshots();
                            }
                        });
                        return;
                    }
                    if (!canceledRequest && probe->m_playStoreBusy && !probe->m_playStorePendingHandoff) {
                        probe->m_playStoreBusy = false;
                        probe->m_playStoreProgress = -1;
                        const bool checkingUpdates = probe->m_playStoreUpdatesBusy &&
                            probe->m_playStoreConcurrentUpdatesId.isEmpty();
                        if (checkingUpdates) {
                            probe->m_playStoreUpdatesBusy = false;
                            probe->m_playStoreUpdatesStatus = probe->tr("Could not check app updates.");
                        }
                        probe->m_playStoreUpdating = false;
                        probe->m_playStoreDownloadPaused = false;
                        probe->m_playStoreDownloadPackage.clear();
                        if (crashed || code != 0) {
                            probe->m_playStoreStatus.clear();
                            emit probe->managerError(probe->tr("The native store helper stopped unexpectedly."));
                        } else {
                            probe->m_playStoreStatus = probe->tr("The native store helper closed.");
                            if (checkingUpdates) emit probe->managerError(probe->m_playStoreUpdatesStatus);
                        }
                    }
                    emit probe->playStoreChanged();
                },
                [self, instance, package](const QString &text) {
                    if (self) self->recordPreviewLog(instance, package, text);
                },
                [self, package]() {
                    if (!self) return;
                    self->m_logFailed = true;
                    qWarning().noquote() << self->tr("In-app log unavailable for %1; output remains in the IDE.")
                                                .arg(package);
                    emit self->coreLogChanged();
                }, &startError)) {
            m_nativeStoreHelperRunning = false;
            if (error) *error = tr("Could not start the native store helper: %1").arg(startError);
            return false;
        }
        m_playStorePollTimer.start();
        return true;
    }

    void beginNativeStoreRequest(const QJsonObject &request, const QString &status)
    {
        m_playStoreRequestAction = request.value(QStringLiteral("action")).toString();
        if (m_nativeStoreHelperRunning && m_embeddedStoreHelper && m_embeddedStoreHelper->stopping()) {
            ErrorLog::record(QStringLiteral("Android"),
                             QStringLiteral("Store helper: request queued during shutdown"), false);
            m_playStorePendingRequest = request;
            m_playStorePendingStatus = status;
            m_playStoreBusy = true;
            m_playStoreProgress = -1;
            m_playStoreStatus = status;
            emit playStoreChanged();
            return;
        }
        QString error;
        if (!startNativeStoreHelper(&error)) {
            setPlayStoreError(error);
            return;
        }
        postNativeStoreRequest(request, status);
    }

    void postNativeStoreRequest(QJsonObject request, const QString &status)
    {
        const QString directory = nativeStoreHelperProtocolDirectory();
        QSaveFile file(QDir(directory).filePath(QStringLiteral("request.json")));
        const QDir output(QDir(directory).filePath(QStringLiteral("output")));
        m_playStoreRequestId.clear();
        for (int attempt = 0; attempt < 10; ++attempt) {
            const QString candidate = QUuid::createUuid().toString().mid(1, 36);
            bool exists = false;
            for (const QString &suffix : {QStringLiteral(".apks"), QStringLiteral(".apks.part"),
                                          QStringLiteral(".xapk"), QStringLiteral(".xapk.part")}) {
                const QFileInfo target(output.filePath(candidate + suffix));
                if (target.exists() || target.isSymLink()) { exists = true; break; }
            }
            if (!exists) { m_playStoreRequestId = candidate; break; }
        }
        if (m_playStoreRequestId.isEmpty()) {
            setPlayStoreError(tr("Could not allocate a temporary download name."));
            return;
        }
        if (request.value(QStringLiteral("action")).toString() == QLatin1String("download") &&
            m_playStoreDownloadPaused && !writeNativeStoreDownloadPauseState(true)) {
            m_playStoreRequestId.clear();
            setPlayStoreError(tr("Could not change the download state."));
            return;
        }
        request.insert(QStringLiteral("requestId"), m_playStoreRequestId);
        const QByteArray contents = QJsonDocument(request).toJson(QJsonDocument::Compact);
        if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit()) {
            m_playStoreRequestId.clear();
            setPlayStoreError(tr("Could not send a request to the native store helper."));
            return;
        }
        m_playStoreBusy = true;
        m_playStoreProgress = -1;
        m_playStoreStatus = status;
        emit playStoreChanged();
    }

    void beginNativeStoreScreenshots()
    {
        if (m_nativeStoreHelperRunning && m_embeddedStoreHelper && m_embeddedStoreHelper->stopping()) {
            m_playStoreScreenshotsPending = true;
            emit playStoreChanged();
            return;
        }
        QString error;
        if (!startNativeStoreHelper(&error)) {
            finishPlayStoreScreenshots(false);
            return;
        }
        QSaveFile file(QDir(nativeStoreHelperProtocolDirectory()).filePath(QStringLiteral("details-request.json")));
        m_playStoreScreenshotsRequestId = QUuid::createUuid().toString().mid(1, 36);
        QJsonObject request;
        request.insert(QStringLiteral("requestId"), m_playStoreScreenshotsRequestId);
        request.insert(QStringLiteral("packageName"), m_playStoreScreenshotsPackage);
        const QByteArray contents = QJsonDocument(request).toJson(QJsonDocument::Compact);
        if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size() || !file.commit()) {
            finishPlayStoreScreenshots(false);
            return;
        }
        emit playStoreChanged();
    }

    void finishPlayStoreScreenshots(bool success)
    {
        m_playStoreScreenshotsRequestId.clear();
        m_playStoreScreenshotsBusy = false;
        m_playStoreScreenshotsError = success ? QString() : tr("Could not load app screenshots.");
        ErrorLog::record(QStringLiteral("Android"), success
            ? QStringLiteral("Store helper: screenshots received")
            : QStringLiteral("Store helper: screenshots request failed"), !success);
        emit playStoreChanged();
    }

    void pollNativeStoreScreenshots()
    {
        if (m_playStoreScreenshotsRequestId.isEmpty()) return;
        QFile file(QDir(nativeStoreHelperProtocolDirectory()).filePath(QStringLiteral("details-result.json")));
        if (!file.open(QIODevice::ReadOnly)) return;
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) return;
        const QJsonObject result = document.object();
        if (result.value(QStringLiteral("requestId")).toString() != m_playStoreScreenshotsRequestId) return;
        if (!result.value(QStringLiteral("ok")).toBool() ||
            result.value(QStringLiteral("packageName")).toString() != m_playStoreScreenshotsPackage ||
            !result.value(QStringLiteral("screenshots")).isArray()) {
            finishPlayStoreScreenshots(false);
            return;
        }
        m_playStoreScreenshots.clear();
        const QJsonArray screenshots = result.value(QStringLiteral("screenshots")).toArray();
        for (const QJsonValue &value : screenshots) {
            const QString address = value.toString();
            const QUrl url(address);
            if (m_playStoreScreenshots.size() >= 20) break;
            if (address.size() <= 2048 && url.isValid() && url.scheme() == QLatin1String("https") &&
                !url.host().isEmpty() && url.userInfo().isEmpty())
                m_playStoreScreenshots.append(address);
        }
        finishPlayStoreScreenshots(true);
    }

    void pollConcurrentStoreRequest(const QString &channel)
    {
        QString &id = channel == QLatin1String("browse")
            ? m_playStoreBrowseRequestId : m_playStoreConcurrentUpdatesId;
        if (id.isEmpty()) return;
        const QDir directory(nativeStoreHelperProtocolDirectory());
        if (channel == QLatin1String("browse")) {
            QFile progress(directory.filePath(QStringLiteral("browse-progress.json")));
            if (progress.open(QIODevice::ReadOnly)) {
                const QJsonObject state = QJsonDocument::fromJson(progress.readAll()).object();
                if (state.value(QStringLiteral("requestId")).toString() == id) {
                    m_playStoreBrowsingStatus = state.value(QStringLiteral("status")).toString();
                    emit playStoreChanged();
                }
            }
        }
        QFile file(directory.filePath(channel + QStringLiteral("-result.json")));
        if (!file.open(QIODevice::ReadOnly)) return;
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) return;
        const QJsonObject result = document.object();
        if (result.value(QStringLiteral("requestId")).toString() != id) return;
        id.clear();
        if (channel == QLatin1String("browse")) m_playStoreBrowseActive = QJsonObject();
        else m_playStoreConcurrentUpdatesActive = QJsonObject();
        const QString action = result.value(QStringLiteral("action")).toString();
        const bool browse = channel == QLatin1String("browse");
        const bool validAction = browse
            ? (action == QLatin1String("search") || action == QLatin1String("popular"))
            : action == QLatin1String("updates");
        if (!result.value(QStringLiteral("ok")).toBool() || !validAction ||
            !(browse ? result.value(QStringLiteral("apps")).isArray()
                     : result.value(QStringLiteral("updates")).isArray())) {
            const QString message = result.value(QStringLiteral("error")).toString().isEmpty()
                ? tr("The native store request failed.") : result.value(QStringLiteral("error")).toString();
            if (browse) m_playStoreBrowsingStatus = message;
            else {
                m_playStoreUpdatesBusy = false;
                m_playStoreUpdatesStatus = tr("Could not check app updates.");
            }
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: request failed"), true);
            emit managerError(message);
            emit playStoreChanged();
            return;
        }
        if (browse) {
            m_playStoreResults.clear();
            const QJsonArray apps = result.value(QStringLiteral("apps")).toArray();
            for (const QJsonValue &value : apps)
                if (value.isObject()) m_playStoreResults.append(value.toObject().toVariantMap());
            if (action == QLatin1String("popular")) {
                m_playStorePopularResults = m_playStoreResults;
                m_playStorePopularLoaded = true;
            }
            m_playStoreBrowsingStatus = m_playStoreResults.isEmpty()
                ? (action == QLatin1String("popular") ? tr("No popular apps are available.")
                                                       : tr("No apps were found.")) : QString();
            ErrorLog::record(QStringLiteral("Android"), action == QLatin1String("popular")
                ? QStringLiteral("Store helper: popular apps received")
                : QStringLiteral("Store helper: search response received"), false);
        } else {
            int currentUnavailable = 0;
            const QVariantMap currentVersions = PlayStoreUpdates::installedVersions(
                installedApps(), [this](const QString &package) {
                    return static_cast<StandaloneInstallStatus::State>(standaloneInstallState(package));
                }, &currentUnavailable, &m_playStoreUpdateVersions);
            int unchecked = 0;
            if (!PlayStoreUpdates::compare(m_playStoreUpdateVersions, currentVersions,
                                           result.value(QStringLiteral("updates")).toArray(),
                                           &m_playStoreUpdates, &unchecked)) {
                m_playStoreUpdatesBusy = false;
                m_playStoreUpdatesStatus = tr("Invalid update check response.");
                emit managerError(m_playStoreUpdatesStatus);
                emit playStoreChanged();
                return;
            }
            m_playStoreUpdatesBusy = false;
            const int uncheckedTotal = unchecked + m_playStoreUpdateInstallUnknown;
            const int total = m_playStoreUpdateVersions.size() + m_playStoreUpdateInstallUnknown;
            m_playStoreUpdatesAllCurrent = PlayStoreUpdates::allCurrent(total, uncheckedTotal, m_playStoreUpdates);
            m_playStoreUpdatesStatus.clear();
            if (PlayStoreUpdates::allUnchecked(total, uncheckedTotal)) {
                m_playStoreUpdatesStatus = tr("Could not check apps: %1.").arg(uncheckedTotal);
                emit managerError(m_playStoreUpdatesStatus);
            } else if (uncheckedTotal > 0) {
                qWarning("Could not check updates for %d of %d apps.", uncheckedTotal, total);
            }
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: app update check completed"), false);
        }
        emit playStoreChanged();
    }

    void pollNativeStoreHelper()
    {
        if (!m_nativeStoreHelperRunning) return;
        pollNativeStoreScreenshots();
        pollConcurrentStoreRequest(QStringLiteral("browse"));
        pollConcurrentStoreRequest(QStringLiteral("updates"));
        if (m_playStoreRequestId.isEmpty()) return;
        const QString directory = nativeStoreHelperProtocolDirectory();
        QJsonParseError parseError;
        QFile progressFile(QDir(directory).filePath(QStringLiteral("progress.json")));
        if (progressFile.open(QIODevice::ReadOnly)) {
            const QJsonDocument progress = QJsonDocument::fromJson(progressFile.readAll(), &parseError);
            const QJsonObject object = progress.object();
            if (parseError.error == QJsonParseError::NoError &&
                object.value(QStringLiteral("requestId")).toString() == m_playStoreRequestId) {
                const int value = object.value(QStringLiteral("progress")).toInt(-1);
                m_playStoreProgress = value < 0 ? -1 : qBound(0, value, 100);
                m_playStoreStatus = object.value(QStringLiteral("status")).toString();
                emit playStoreChanged();
            }
        }
        QFile resultFile(QDir(directory).filePath(QStringLiteral("result.json")));
        if (!resultFile.open(QIODevice::ReadOnly)) return;
        const QJsonDocument resultDocument = QJsonDocument::fromJson(resultFile.readAll(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !resultDocument.isObject()) return;
        const QJsonObject result = resultDocument.object();
        if (result.value(QStringLiteral("requestId")).toString() != m_playStoreRequestId) return;
        const QString action = result.value(QStringLiteral("action")).toString();
        if (m_playStoreDownloadPaused &&
            action == QLatin1String("download") && result.value(QStringLiteral("ok")).toBool()) return;
        m_playStoreRequestId.clear();
        m_playStoreRequestAction.clear();
        if (!result.value(QStringLiteral("ok")).toBool()) {
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: request failed"), true);
            if (action == QLatin1String("search") || action == QLatin1String("popular"))
                m_playStoreBrowsingStatus = result.value(QStringLiteral("error")).toString().isEmpty()
                    ? tr("The native store request failed.") : result.value(QStringLiteral("error")).toString();
            setPlayStoreError(result.value(QStringLiteral("error")).toString());
            return;
        }
        if (m_playStoreUpdatesBusy && m_playStoreConcurrentUpdatesId.isEmpty() &&
            action != QLatin1String("updates")) {
            setPlayStoreError(tr("Invalid update check response."));
            return;
        }
        if (action == QLatin1String("updates") && m_playStoreUpdatesBusy) {
            if (!result.value(QStringLiteral("updates")).isArray()) {
                setPlayStoreError(tr("Invalid update check response."));
                return;
            }
            int currentUnavailable = 0;
            const QVariantMap currentVersions = PlayStoreUpdates::installedVersions(
                installedApps(), [this](const QString &package) {
                    return static_cast<StandaloneInstallStatus::State>(standaloneInstallState(package));
                }, &currentUnavailable, &m_playStoreUpdateVersions);
            int unchecked = 0;
            const QJsonArray updates = result.value(QStringLiteral("updates")).toArray();
            if (!PlayStoreUpdates::compare(m_playStoreUpdateVersions, currentVersions, updates,
                                           &m_playStoreUpdates, &unchecked)) {
                setPlayStoreError(tr("Invalid update check response."));
                return;
            }
            m_playStoreUpdatesBusy = false;
            m_playStoreBusy = false;
            m_playStoreProgress = -1;
            m_playStoreStatus.clear();
            const int uncheckedTotal = unchecked + m_playStoreUpdateInstallUnknown;
            const int total = m_playStoreUpdateVersions.size() + m_playStoreUpdateInstallUnknown;
            m_playStoreUpdatesAllCurrent = PlayStoreUpdates::allCurrent(total, uncheckedTotal, m_playStoreUpdates);
            m_playStoreUpdatesStatus.clear();
            if (PlayStoreUpdates::allUnchecked(total, uncheckedTotal)) {
                m_playStoreUpdatesStatus = tr("Could not check apps: %1.").arg(uncheckedTotal);
                emit managerError(m_playStoreUpdatesStatus);
            } else if (uncheckedTotal > 0) {
                qWarning("Could not check updates for %d of %d apps.", uncheckedTotal, total);
            }
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: app update check completed"), false);
            emit playStoreChanged();
            return;
        }
        if (result.contains(QStringLiteral("apps"))) {
            ErrorLog::record(QStringLiteral("Android"),
                             action == QLatin1String("popular")
                                 ? QStringLiteral("Store helper: popular apps received")
                                 : QStringLiteral("Store helper: search response received"), false);
            const QJsonArray apps = result.value(QStringLiteral("apps")).toArray();
            m_playStoreResults.clear();
            for (const QJsonValue &value : apps)
                if (value.isObject()) m_playStoreResults.append(value.toObject().toVariantMap());
            if (action == QLatin1String("popular")) {
                m_playStorePopularResults = m_playStoreResults;
                m_playStorePopularLoaded = true;
            }
            m_playStoreBusy = false;
            m_playStoreProgress = -1;
            m_playStoreStatus = m_playStoreResults.isEmpty()
                ? (action == QLatin1String("popular") ? tr("No popular apps are available.")
                                                       : tr("No apps were found.")) : QString();
            m_playStoreBrowsingStatus = m_playStoreStatus;
            emit playStoreChanged();
            return;
        }
        const QString package = result.value(QStringLiteral("packageName")).toString();
        const QString archive = result.value(QStringLiteral("archivePath")).toString();
        const QString archiveType = result.value(QStringLiteral("archiveType")).toString();
        const QString output = QDir(directory).filePath(QStringLiteral("output"));
        QString archivePath;
        if (action != QLatin1String("download") || package != m_playStoreDownloadPackage ||
            !nativeStoreHelperArchivePath(archive, archiveType, output, &archivePath)) {
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: invalid bundle path"), true);
            setPlayStoreError(tr("The native store helper returned an invalid app bundle."));
            return;
        }
        m_playStoreArchivePath = archivePath;
        if (m_playStoreUpdating) {
            const int installState = standaloneInstallState(package);
            if (installState != static_cast<int>(StandaloneInstallStatus::State::Installed)) {
                m_playStoreUpdates.remove(package);
                setPlayStoreError(installState == static_cast<int>(StandaloneInstallStatus::State::Absent)
                    ? tr("The standalone app is not installed.")
                    : tr("Standalone status is unavailable; the update was not downloaded."));
                return;
            }
            bool unchanged = false;
            for (const QVariant &entry : installedApps()) {
                const QVariantMap app = entry.toMap();
                if (app.value(QStringLiteral("package")).toString() == package &&
                    app.value(QStringLiteral("versionCode")).toLongLong() ==
                        m_playStoreDownloadVersion) {
                    unchanged = true;
                    break;
                }
            }
            if (!unchanged) {
                setPlayStoreError(tr("The app changed. Check for updates again."));
                return;
            }
        }
        m_playStorePendingHandoff = true;
        m_playStoreDownloadPaused = false;
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: starting library import"), false);
        QString error;
        if (!requestStoreHandoff(m_playStoreArchivePath, package, &error)) {
            m_playStorePendingHandoff = false;
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: library import failed"), true);
            setPlayStoreError(error);
            return;
        }
        m_playStoreStatus = tr("Checking and installing the downloaded app...");
        m_playStoreProgress = -1;
        emit playStoreChanged();
    }

    void finishPlayStoreHandoff(bool installed, const QString &message)
    {
        ErrorLog::record(QStringLiteral("Android"), installed
            ? QStringLiteral("Store helper: library import completed")
            : QStringLiteral("Store helper: library import failed"), !installed);
        if (!m_playStoreArchivePath.isEmpty() && !QFile::remove(m_playStoreArchivePath))
            qWarning("Could not remove the temporary native store bundle.");
        m_playStoreArchivePath.clear();
        m_playStoreBusy = false;
        m_playStoreProgress = -1;
        m_playStoreStatus = installed ? tr("The app was added to the library.") : QString();
        if (installed && m_playStoreUpdating) {
            m_playStoreUpdates.remove(m_playStoreDownloadPackage);
            m_playStoreUpdatesStatus.clear();
        }
        m_playStoreDownloadPackage.clear();
        m_playStoreUpdating = false;
        m_playStoreDownloadPaused = false;
        if (!installed && !message.isEmpty()) emit managerError(message);
        emit playStoreChanged();
    }

    void setPlayStoreError(const QString &message)
    {
        m_playStoreRequestAction.clear();
        if (!m_playStoreArchivePath.isEmpty() && !QFile::remove(m_playStoreArchivePath))
            qWarning("Could not remove the rejected native store bundle.");
        m_playStoreArchivePath.clear();
        m_playStoreDownloadPackage.clear();
        m_playStoreUpdating = false;
        m_playStoreDownloadPaused = false;
        if (m_playStoreUpdatesBusy && m_playStoreConcurrentUpdatesId.isEmpty()) {
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Store helper: app update check failed"), true);
            m_playStoreUpdatesBusy = false;
            m_playStoreUpdates.clear();
            m_playStoreUpdatesStatus = tr("Could not check app updates.");
        }
        m_playStoreBusy = false;
        m_playStoreProgress = -1;
        const QString error = message.isEmpty() ? tr("The native store request failed.") : message;
        m_playStoreStatus.clear();
        qWarning().noquote() << error;
        emit managerError(error);
        emit playStoreChanged();
    }

    void setPlayStoreBusyNotice(const QString &message)
    {
        m_playStoreStatus = message;
        qWarning().noquote() << message;
        emit playStoreChanged();
    }

    static void removeTemporaryStandaloneRpm(const QString &path)
    {
        const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (base.isEmpty() || path.isEmpty()) return;
        const QString root = QDir(base).filePath(QStringLiteral("standalone-rpm-staging"));
        const QFileInfo file(path), directory(file.absolutePath()), rootInfo(root);
        if (!directory.isDir() || directory.isSymLink() || rootInfo.isSymLink() ||
            !directory.fileName().startsWith(QStringLiteral("build-")) ||
            QDir::cleanPath(directory.absolutePath()) != QDir::cleanPath(root))
            return;
        if (!QDir(directory.filePath()).removeRecursively())
            qWarning("Could not remove the temporary standalone RPM directory.");
    }

    void startStandaloneRpmHandoff(const QString &path, const QString &package, bool automatic,
                                   bool standaloneUpdate = false, bool manualRetry = false,
                                   bool bundleUpdate = false)
    {
        if (m_rpmInstallerHandoffs.contains(package)) return;
        m_rpmInstallerHandoffs.insert(package);
        if (standaloneUpdate) m_pendingStandaloneHandoffs.insert(package);
        const QString appPath = m_store.appPath(package);
        const QString lockPath = m_store.lockPath(package);
        auto *worker = new RpmHandoffWorker([path, package, appPath, lockPath, standaloneUpdate](QString *error) {
            if (appPath.isEmpty() || lockPath.isEmpty()) {
                *error = QObject::tr("The app storage is unavailable.");
                return QString();
            }
            QLockFile lock(lockPath);
            lock.setStaleLockTime(0);
            if (!lock.tryLock(0)) {
                *error = QObject::tr("The app is running or its data is in use.");
                return QString();
            }
            if (appStorageHasPendingUpdate(appPath) != standaloneUpdate) {
                *error = QObject::tr("The app has an unfinished update.");
                return QString();
            }
            if (standaloneUpdate) {
                const StandaloneInstallStatus::Directory app(
                    ::open(QFile::encodeName(appPath).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
                const StandaloneInstallStatus::Directory pending(app.get() < 0 ? -1 :
                    ::openat(app.get(), ".standalone-update", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
                const StandaloneInstallStatus::Directory ready(pending.get() < 0 ? -1 :
                    ::openat(pending.get(), "ready", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
                const StandaloneInstallStatus::Directory candidate(pending.get() < 0 ? -1 :
                    ::openat(pending.get(), "candidate", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
                const StandaloneInstallStatus::Directory rpm(pending.get() < 0 ? -1 :
                    ::openat(pending.get(), "update.rpm", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
                struct stat info, markerInfo, candidateInfo;
                if (rpm.get() < 0 || ::fstat(rpm.get(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0) {
                    *error = QObject::tr("The pending RPM is unavailable or cannot be installed.");
                    return QString();
                }
                if (ready.get() < 0 || ::fstat(ready.get(), &markerInfo) != 0 ||
                    !S_ISREG(markerInfo.st_mode) || markerInfo.st_size != 0 || markerInfo.st_nlink != 1 ||
                    candidate.get() < 0 || ::fstat(candidate.get(), &candidateInfo) != 0 ||
                    !S_ISREG(candidateInfo.st_mode)) {
                    *error = QObject::tr("The pending RPM is unavailable or cannot be installed.");
                    return QString();
                }
                return prepareStandaloneRpmForInstaller(
                    QStringLiteral("/proc/self/fd/") + QString::number(rpm.get()), package, error);
            }
            return prepareStandaloneRpmForInstaller(path, package, error);
        });
        connect(worker, &QThread::finished, this, [this, worker, package, automatic, standaloneUpdate,
                                                   manualRetry, bundleUpdate, path]() {
            m_rpmInstallerHandoffs.remove(package);
            QString error;
            bool opened = false;
            bool removeStaging = !worker->path.isEmpty();
            if (worker->path.isEmpty()) {
                error = tr("Could not prepare the RPM for the system installer: %1").arg(worker->error);
                if (standaloneUpdate)
                    removeStaging = bundleUpdate ? m_bundleInstall.standaloneRpmHandoffFailed(error)
                                                 : m_externalInstall.standaloneRpmHandoffFailed(error);
                if (standaloneUpdate) m_pendingStandaloneHandoffs.remove(package);
            } else if ((!standaloneUpdate || manualRetry ||
                        (bundleUpdate ? m_bundleInstall.waitingForStandaloneRpm(package)
                                      : m_externalInstall.waitingForStandaloneRpm(package))) &&
                       (!automatic || autoInstallRpm())) {
                opened = QDesktopServices::openUrl(QUrl::fromLocalFile(worker->path));
                if (!opened)
                    error = tr("RPM is available at %1, but the installer could not be opened.").arg(worker->path);
                watchStandaloneRpmInstallTimeout(package);
            }
            if (standaloneUpdate && removeStaging) removeTemporaryStandaloneRpm(path);
            if (!error.isEmpty()) {
                ErrorLog::record(QStringLiteral("RPM"), error, true);
                emit standaloneRpmError(package, error);
            }
            if (m_standalonePackage == package && m_standaloneRpm.state() == QProcess::NotRunning) {
                m_standaloneOperationSucceeded = error.isEmpty();
                m_standaloneRpmOpened = opened;
                m_standaloneRpmStatus = !error.isEmpty() ? error :
                    opened ? tr("Confirm installation in the system installer.") :
                             tr("Standalone RPM is ready to install.");
            }
            emit standaloneRpmChanged();
            scheduleAutomaticRpm();
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
        emit standaloneRpmChanged();
    }

    static QString standaloneRpmInstallTimeoutMessage()
    {
        return tr("The RPM update has not completed within 30 seconds. "
                  "The APK remains blocked until the update finishes.");
    }

    void watchStandaloneRpmInstallTimeout(const QString &package)
    {
        const QString appPath = m_store.appPath(package);
        if (appPath.isEmpty()) return;
        const QString marker = QDir(appPath).filePath(QStringLiteral(".standalone-update/ready"));
        struct stat original;
        const QByteArray path = QFile::encodeName(marker);
        if (::lstat(path.constData(), &original) != 0 || !S_ISREG(original.st_mode)) return;
        const quint64 generation = ++m_standaloneHandoffGenerations[package];
        QTimer::singleShot(30000, this, [this, package, path, original, generation]() {
            if (m_standaloneHandoffGenerations.value(package) != generation) return;
            m_standaloneHandoffGenerations.remove(package);
            struct stat current;
            if (::lstat(path.constData(), &current) != 0 || !S_ISREG(current.st_mode) ||
                current.st_dev != original.st_dev || current.st_ino != original.st_ino)
                return;
            const QString message = standaloneRpmInstallTimeoutMessage();
            const bool reported = m_externalInstall.standaloneRpmWaitTimedOut(package, message) ||
                m_bundleInstall.standaloneRpmWaitTimedOut(package, message);
            if (m_standalonePackage == package) {
                m_standaloneOperationSucceeded = false;
                m_standaloneRpmStatus = message;
                emit standaloneRpmChanged();
            }
            if (!reported) emit standaloneRpmError(package, message);
        });
    }

    static QString prepareStandaloneRpmForInstaller(const QString &path, const QString &package, QString *error)
    {
        const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        const QString directory = QDir(downloads).filePath(QStringLiteral(".androidcompatibilitylayer-rpm"));
        if (downloads.isEmpty() || !QFileInfo(downloads).isDir() ||
            QFileInfo(directory).isSymLink() || !QDir().mkpath(directory) ||
            !QFileInfo(directory).isDir()) {
            *error = tr("The Downloads directory is unavailable.");
            return {};
        }
        const QString name = QString::fromLatin1(QCryptographicHash::hash(package.toUtf8(), QCryptographicHash::Sha256).toHex())
            + QStringLiteral(".rpm");
        const QString destination = QDir(directory).filePath(name);
        if (QFileInfo(destination).isSymLink()) {
            *error = tr("The destination is a symbolic link.");
            return {};
        }
        QFile input(path);
        QSaveFile output(destination);
        if (!input.open(QIODevice::ReadOnly)) {
            *error = input.errorString();
            return {};
        }
        if (!output.open(QIODevice::WriteOnly)) {
            *error = output.errorString();
            return {};
        }
        char buffer[65536];
        for (;;) {
            const qint64 count = input.read(buffer, sizeof(buffer));
            if (count < 0) {
                *error = input.errorString();
                return {};
            }
            if (count == 0) break;
            if (output.write(buffer, count) != count) {
                *error = output.errorString();
                return {};
            }
        }
        if (!output.commit()) {
            *error = output.errorString();
            return {};
        }
        return destination;
    }

    void clearSharedLogsAfterDisable(quint64 generation)
    {
        int removed = 0;
        if (!ErrorLog::clearSavedLogs(removed, false)) {
            if (!m_detailedLogError.isEmpty()) m_detailedLogError += QLatin1Char(' ');
            m_detailedLogError += tr("Some shared log files could not be deleted.");
        }
        QTimer::singleShot(2000, this, [this, generation]() {
            if (generation != m_logCleanupGeneration || m_detailedLogEnabled) return;
            int removed = 0;
            if (!ErrorLog::clearSavedLogs(removed, false)) {
                if (!m_detailedLogError.isEmpty()) m_detailedLogError += QLatin1Char(' ');
                m_detailedLogError += tr("Some shared log files could not be deleted.");
                emit detailedLogChanged();
            }
        });
    }
    void libraryAppAdded(const QString &package, bool allowAutomaticRpm = true)
    {
        m_standaloneVisibility.forget(package);
        notifyInstalledAppsChanged(package);
        emit libraryAppAddedNotice(package);
        if (allowAutomaticRpm) {
            m_automaticRpmQueue.enqueue(package);
            emit standaloneRpmChanged();
            scheduleAutomaticRpm();
        }
    }

    void scheduleAutomaticRpm()
    {
        QTimer::singleShot(0, this, [this]() {
            if (standaloneRpmBusy() || m_automaticRpmQueue.isEmpty()) return;
            const QString package = m_automaticRpmQueue.dequeue();
            startStandaloneRpmOperation(package, false, true, true);
            if (!standaloneRpmBusy()) scheduleAutomaticRpm();
        });
    }

    void refreshDetailedLog()
    {
        QString text, error;
        bool more = false;
        if (!ErrorLog::recentLines(QString(), 200, &text, &more, &error))
            text = tr("Could not read the detailed log: %1").arg(error);
        (void)more;
        if (m_detailedLogText != text) {
            m_detailedLogText = text;
            emit coreLogChanged();
        }
    }

    void notifyInstalledAppsChanged(const QString &package = QString())
    {
        ++m_libraryRefreshGeneration;
        if (package.isEmpty() || !m_installedAppsValid)
            m_libraryFullRefreshPending = true;
        else
            m_libraryPackagesPending.insert(package);
        m_installedAppsValid = true;
        startLibraryRefresh();
    }

    void startLibraryRefresh()
    {
        if (m_libraryRefreshRunning) return;
        m_libraryRefreshRunning = true;
        const quint64 generation = m_libraryRefreshGeneration;
        const bool full = m_libraryFullRefreshPending;
        const QStringList packages = full ? QStringList() : m_libraryPackagesPending.values();
        m_libraryFullRefreshPending = false;
        m_libraryPackagesPending.clear();
        auto *worker = new LibraryStoreWorker(appStoragePath(), LibraryStoreWorker::Refresh, packages);
        connect(worker, &QThread::finished, this, [this, worker, generation, full, packages]() {
            m_libraryRefreshRunning = false;
            if (generation != m_libraryRefreshGeneration) {
                if (full) m_libraryFullRefreshPending = true;
                else for (const QString &package : packages) m_libraryPackagesPending.insert(package);
                startLibraryRefresh();
                return;
            }
            if (full) {
                m_cachedInstalledApps = worker->apps;
            } else {
                for (auto it = m_cachedInstalledApps.begin(); it != m_cachedInstalledApps.end();) {
                    if (packages.contains(it->toMap().value(QStringLiteral("package")).toString()))
                        it = m_cachedInstalledApps.erase(it);
                    else
                        ++it;
                }
                m_cachedInstalledApps.append(worker->apps);
                std::sort(m_cachedInstalledApps.begin(), m_cachedInstalledApps.end(),
                          [](const QVariant &left, const QVariant &right) {
                    const QVariantMap a = left.toMap(), b = right.toMap();
                    const int order = QString::localeAwareCompare(
                        a.value(QStringLiteral("label")).toString().toCaseFolded(),
                        b.value(QStringLiteral("label")).toString().toCaseFolded());
                    return order != 0 ? order < 0 : a.value(QStringLiteral("package")).toString() <
                                                    b.value(QStringLiteral("package")).toString();
                });
            }
            for (auto it = m_cachedInstalledApps.begin(); it != m_cachedInstalledApps.end();) {
                if (m_standaloneVisibility.hidden(it->toMap().value(QStringLiteral("package")).toString()))
                    it = m_cachedInstalledApps.erase(it);
                else
                    ++it;
            }
            updateLibraryAfterRefresh();
        });
        connect(worker, &QThread::finished, worker, &QObject::deleteLater);
        worker->start();
    }

    void updateLibraryAfterRefresh()
    {
        if (!m_playStoreUpdates.isEmpty()) {
            const int previousCount = m_playStoreUpdates.size();
            QVariantMap current;
            for (const QVariant &entry : installedApps()) {
                const QVariantMap app = entry.toMap();
                current.insert(app.value(QStringLiteral("package")).toString(),
                               app.value(QStringLiteral("versionCode")));
            }
            for (auto it = m_playStoreUpdates.begin(); it != m_playStoreUpdates.end();) {
                if (!current.contains(it.key()) ||
                    current.value(it.key()).toLongLong() != m_playStoreUpdateVersions.value(it.key()).toLongLong())
                    it = m_playStoreUpdates.erase(it);
                else
                    ++it;
            }
            if (previousCount != m_playStoreUpdates.size()) m_playStoreUpdatesStatus.clear();
            emit playStoreChanged();
        }
        emit installedAppsChanged();
    }


    void logStandaloneRpmEvent(const char *event) const
    {
        qInfo("Standalone RPM: pid=%lld request=%llu event=%s",
              static_cast<long long>(QCoreApplication::applicationPid()),
              static_cast<unsigned long long>(m_standaloneRequest), event);
    }

    void readStandaloneRpmDiagnostics(bool final)
    {
        m_standaloneErrorBuffer += m_standaloneRpm.readAllStandardError();
        for (;;) {
            const int newline = m_standaloneErrorBuffer.indexOf('\n');
            if (newline < 0 && !final) break;
            if (newline < 0 && m_standaloneErrorBuffer.isEmpty()) break;
            const QByteArray line = newline < 0 ? m_standaloneErrorBuffer
                                                : m_standaloneErrorBuffer.left(newline);
            m_standaloneErrorBuffer = newline < 0 ? QByteArray()
                                                 : m_standaloneErrorBuffer.mid(newline + 1);
            QString stage;
            const char *event = nullptr;
            if (line == "ANDROID_COMPATIBILITY_LAYER_RPM_STAGE:inspect") {
                stage = tr("Inspecting the app and preparing the package..."); event = "stage-inspect";
            } else if (line == "ANDROID_COMPATIBILITY_LAYER_RPM_STAGE:build") {
                m_standaloneBuildInProgress = true;
                stage = tr("Building the RPM with the app and runtime..."); event = "stage-build";
            } else if (line == "ANDROID_COMPATIBILITY_LAYER_RPM_STAGE:sign") {
                stage = tr("Signing the RPM..."); event = "stage-sign";
            } else if (line == "ANDROID_COMPATIBILITY_LAYER_RPM_STAGE:save") {
                stage = tr("Saving the RPM in the library..."); event = "stage-save";
            }
            if (!stage.isEmpty()) {
                logStandaloneRpmEvent(event);
                m_standaloneRpmStatus = stage;
                emit standaloneRpmChanged();
            } else {
                static const struct { const char *message; bool warning; } iconMessages[] = {
                    {"RPM icon style: translucent white artwork rendered", false},
                    {"RPM icon style: opacity levels applied", false},
                    {"RPM icon style: white elements removed", false},
                    {"RPM icon style: white backing zoomed", false},
                    {"RPM icon style: gradient grouped", false},
                    {"RPM icon style: independent components", false},
                    {"RPM icon style: render failed", true}
                };
                bool forwarded = false;
                for (const auto &icon : iconMessages) {
                    if (line == QByteArray("ANDROID_COMPATIBILITY_LAYER_RPM_ICON:") + icon.message) {
                        if (icon.warning) qWarning("%s", icon.message);
                        else qInfo("%s", icon.message);
                        forwarded = true;
                        break;
                    }
                }
                if (!forwarded) {
                    m_standaloneDiagnostic += line + '\n';
                    if (m_standaloneDiagnostic.size() > 65536)
                        m_standaloneDiagnostic = m_standaloneDiagnostic.right(65536);
                }
            }
        }
        if (m_standaloneErrorBuffer.size() > 65536) {
            m_standaloneDiagnostic = (m_standaloneDiagnostic + m_standaloneErrorBuffer).right(65536);
            m_standaloneErrorBuffer.clear();
        }
    }

    void launchOfficialStore()
    {
        const QString package = QStringLiteral("com.aurora.store");
        if (m_embeddedStore) {
            if (m_embeddedStoreRunning) {
                if (m_embeddedStore->stopping()) {
                    m_officialStoreStatus = tr("Aurora Store is still closing.");
                    emit officialStoreLaunchFailed(m_officialStoreStatus);
                } else {
                    emit officialStorePreviewRequested();
                }
                return;
            }
            QStringList args;
            args << QStringLiteral("--preview") << m_androidRoot << m_store.dataPath(package)
                 << m_store.apkPath(package) << QString() << QString() << QString();
            m_embeddedStoreRunning = true;
            QString error;
            QPointer<Probe> self(this);
            const QString instance = QUuid::createUuid().toString();
            if (!m_embeddedStore->start(args, m_diagnosticLog, [self](int code, bool crashed) {
                if (!self) return;
                Probe *probe = self.data();
                probe->m_embeddedStoreRunning = false;
                probe->m_officialStoreStatus = crashed || code != 0
                        ? probe->tr("Aurora Store failed. See the app log.")
                        : probe->tr("Aurora Store closed.");
                if (crashed || code != 0) emit probe->officialStoreLaunchFailed(probe->m_officialStoreStatus);
                emit probe->previewRunningChanged();
            }, [self, instance, package](const QString &text) {
                if (self) self->recordPreviewLog(instance, package, text);
            }, [self, package]() {
                if (!self) return;
                self->m_logFailed = true;
                qWarning().noquote() << self->tr("In-app log unavailable for %1; output remains in the IDE.").arg(package);
                emit self->coreLogChanged();
            }, &error)) {
                m_embeddedStoreRunning = false;
                m_officialStoreStatus = tr("Could not start Aurora Store: %1").arg(error);
                qWarning().noquote() << m_officialStoreStatus;
                emit officialStoreLaunchFailed(m_officialStoreStatus);
                return;
            }
            m_officialStoreStatus.clear();
            emit previewRunningChanged();
            emit officialStorePreviewRequested();
            return;
        }
        if (m_sessions.running(package)) {
            QString error;
            if (!m_sessions.activate(package, 3000, &error)) {
                m_officialStoreStatus = tr("Could not switch to Aurora Store: %1").arg(error);
                emit officialStoreLaunchFailed(m_officialStoreStatus);
            }
            else
                m_officialStoreStatus = tr("Switching to Aurora Store...");
            return;
        }
        QString error;
        if (!m_sessions.start(package, m_androidRoot, m_store.dataPath(package),
                              m_store.apkPath(package), appStoragePath(), &error)) {
            m_officialStoreStatus = tr("Could not start Aurora Store: %1").arg(error);
            qWarning().noquote() << m_officialStoreStatus;
            emit officialStoreLaunchFailed(m_officialStoreStatus);
            return;
        }
        m_officialStoreStatus.clear();
    }
    void recordPreviewLog(const QString &instance, const QString &key, const QString &text)
    {
        if (!m_logTexts.contains(instance)) {
            if (m_logOrder.size() >= 16) {
                const QString oldest = m_logOrder.takeFirst();
                m_logTexts.remove(oldest);
                m_logKeys.remove(oldest);
            }
            m_logOrder.append(instance);
            m_logKeys.insert(instance, key);
        }
        m_logTexts.insert(instance, text);
        emit coreLogChanged();
    }
    void reportMicrogError(const QString &message)
    {
        m_microgStatus.clear();
        if (!message.isEmpty()) emit managerError(message);
    }
    void startMicrogUpdate(const QString &path, bool openAfter)
    {
        QString error;
        if (!m_microgInstall.start(path, [this]() { return !previewRunning(); }, &error)) {
            reportMicrogError(error);
        } else {
            m_microgOnline = path.isEmpty();
            m_microgProgress = -1;
            m_microgOpenAfter = openAfter;
            m_microgStatus = path.isEmpty() ? tr("Checking the latest microG release...")
                                             : tr("Inspecting the selected microG APK...");
            if (m_microgOnline) emit microgDownloadNotification(m_microgStatus, -1, false);
        }
        emit microgChanged();
    }
    void launchMicrog(const QString &path)
    {
        mg_apk_info info = {};
        const QByteArray apk = path.toUtf8();
        if (!mg_apk_read_info(apk.constData(), &info) || !info.runnable) {
            reportMicrogError(tr("microG is enabled, but this APK has no supported launchable settings screen."));
            return;
        }
        const QString key = QStringLiteral("__microg__");
        if (m_sessions.running(key)) {
            if (m_embeddedMicrog) {
                if (m_embeddedMicrog->stopping())
                    reportMicrogError(tr("microG is still closing. Try again when it has stopped."));
                else
                    emit microgPreviewRequested();
                return;
            }
            QString error;
            if (!m_sessions.activate(key, 3000, &error))
                reportMicrogError(tr("Could not switch to microG: %1").arg(error));
            return;
        }
        bool vaultPaused = false;
        if (m_pauseSharedMicrogVault) {
            QString error;
            if (!m_pauseSharedMicrogVault(&error)) {
                reportMicrogError(error.isEmpty()
                    ? tr("Close all Android apps before opening microG settings.")
                    : tr("Could not open microG settings: %1").arg(error));
                emit microgChanged();
                return;
            }
            vaultPaused = true;
        }
        const QString base = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (base.isEmpty() ||
            !startMicrogPreview(QDir(base).filePath(QStringLiteral("services/data")), path)) {
            if (vaultPaused && m_resumeSharedMicrogVault) m_resumeSharedMicrogVault();
            reportMicrogError(tr("Could not start microG. See the app log."));
            return;
        }
        m_microgVaultPausedForPreview = vaultPaused;
        m_microgStatus = tr("Starting microG; compatibility is not guaranteed.");
        if (m_embeddedMicrog) emit microgPreviewRequested();
    }
    QString microgApkPath() const
    {
        return SharedMicrogModule::path(m_sharedMicrogModuleRoot);
    }
    void saveGoogleSetting(const QString &key, const QString &value)
    {
        const bool saved = RuntimeSettings::save(key, value);
        if (saved) m_runtimeSettingsError.clear();
        else m_runtimeSettingsError = tr("Could not save Google services settings.");
        emit runtimeSettingsChanged();
        if (saved) emit googleServicesConfigurationChanged();
    }
    QString m_runtimeSettingsError;
    QString m_sharedMicrogModuleRoot;
    void clearConfirmation()
    {
        m_externalPrompt = false;
        m_bundlePrompt = false;
        m_installVisible = false;
        m_installToken.clear();
        emit installConfirmationChanged();
        QTimer::singleShot(0, this, [this]() { showNextConfirmation(); });
    }

    void unavailableConfirmation()
    {
        const QString token = m_installToken;
        const bool external = m_externalPrompt;
        const bool bundle = m_bundlePrompt;
        if ((external || bundle) && m_storeHandoff) m_storeHandoffRetry = true;
        clearConfirmation();
        if (bundle) m_bundleInstall.unavailable();
        else if (external) m_externalInstall.unavailable();
        else if (!token.isEmpty()) m_sessions.unavailable(token);
    }

    void enqueueConfirmation(const QString &token, const QString &label, const QString &package,
                             quint32 version, bool external, bool bundle = false)
    {
        m_pendingInstalls.enqueue(PendingInstall{token, label, package, version, external, bundle});
        showNextConfirmation();
    }

    void showNextConfirmation()
    {
        if (!m_installToken.isEmpty() || m_pendingInstalls.isEmpty()) return;
        const PendingInstall pending = m_pendingInstalls.dequeue();
        m_installToken = pending.token;
        m_installLabel = pending.label;
        m_installPackage = pending.package;
        m_installVersion = pending.version;
        m_externalPrompt = pending.external;
        m_bundlePrompt = pending.bundle;
        const QString token = m_installToken;
        if (!m_confirmationWindow || !m_installUiReady || m_confirmationWindow->status() != QQuickView::Ready) {
            unavailableConfirmation();
            return;
        }
        m_confirmationWindow->show();
        m_confirmationWindow->raise();
        m_confirmationWindow->requestActivate();
        QTimer::singleShot(1500, this, [this, token]() {
            if (m_installToken != token) return;
            if (!m_confirmationWindow || !m_installUiReady || m_confirmationWindow->status() != QQuickView::Ready ||
                !m_confirmationWindow->isActive() || !m_confirmationWindow->isVisible()) {
                unavailableConfirmation();
                return;
            }
            m_installVisible = true;
            emit installConfirmationChanged();
        });
    }

    bool startMicrogPreview(const QString &data, const QString &apk)
    {
        if (microgBusy()) {
            m_appResult = tr("Wait for the microG update to finish before starting an app.");
            return false;
        }
        const QString key = QStringLiteral("__microg__");
        QString error;
        if (m_sessions.start(key, m_androidRoot, data, apk, appStoragePath(), &error, m_embeddedMicrog)) return true;
        m_appResult = tr("Could not start %1: %2").arg(key, error);
        qWarning().noquote() << m_appResult;
        return false;
    }

    static int bundleDensityDpi()
    {
        QScreen *screen = QGuiApplication::primaryScreen();
        if (!screen) return 160;
        return previewViewport(screen->size().width(), screen->size().height(),
                               screen->devicePixelRatio(), RuntimeSettings::renderCap()).density;
    }

    static QString appStoragePath()
    {
        const QString base = Aurora::Application::organizationFilesDir(false).path();
        return base.isEmpty() ? QString() : QDir(base).filePath(QStringLiteral("apps"));
    }
    QString m_androidRoot;
    QTimer m_standaloneRecoveryTimer;
    QPointer<StandaloneUpdateRecoveryWorker> m_standaloneRecoveryWorker;
    QMap<QString, QString> m_standaloneRecoveryErrors;
    EmbeddedEndpoint *m_embeddedMicrog = nullptr;
    std::function<bool(QString *)> m_pauseSharedMicrogVault;
    std::function<void()> m_resumeSharedMicrogVault;
    bool m_microgVaultPausedForPreview = false;
    EmbeddedStoreEndpoint *m_embeddedStore = nullptr;
    EmbeddedStoreEndpoint *m_embeddedStoreHelper = nullptr;
    bool m_embeddedStoreRunning = false;
    bool m_nativeStoreHelperRunning = false;
    bool m_playStoreBusy = false;
    bool m_playStorePendingHandoff = false;
    QString m_playStoreStatus;
    QString m_playStoreRequestId;
    QString m_playStoreRequestAction;
    QString m_playStoreCancelRequestId;
    QJsonObject m_playStorePendingRequest;
    QString m_playStorePendingStatus;
    QString m_playStoreBrowseRequestId;
    QString m_playStoreBrowsingStatus;
    QJsonObject m_playStoreBrowsePending;
    QJsonObject m_playStoreBrowseActive;
    QString m_playStoreConcurrentUpdatesId;
    QJsonObject m_playStoreConcurrentUpdatesPending;
    QJsonObject m_playStoreConcurrentUpdatesActive;
    QString m_playStoreDownloadPackage;
    qlonglong m_playStoreDownloadVersion = 0;
    QString m_playStoreArchivePath;
    int m_playStoreProgress = -1;
    QVariantList m_playStoreResults;
    QVariantList m_playStorePopularResults;
    bool m_playStorePopularLoaded = false;
    QVariantMap m_playStoreUpdates;
    bool m_playStoreUpdatesAllCurrent = false;
    QVariantMap m_playStoreUpdateVersions;
    int m_playStoreUpdateInstallUnknown = 0;
    QString m_playStoreUpdatesStatus;
    bool m_playStoreUpdatesBusy = false;
    bool m_playStoreUpdatesCancelPending = false;
    bool m_playStoreBrowseCancelPending = false;
    bool m_playStoreUpdating = false;
    bool m_playStoreDownloadPaused = false;
    QVariantList m_playStoreScreenshots;
    QString m_playStoreScreenshotsPackage;
    QString m_playStoreScreenshotsRequestId;
    QString m_playStoreScreenshotsError;
    bool m_playStoreScreenshotsBusy = false;
    bool m_playStoreScreenshotsPending = false;
    bool m_playStoreScreenshotFailureLogged = false;
    QTimer m_playStorePollTimer;
    WorkerProcess m_standaloneRpm;
    QPointer<StandaloneStart> m_standaloneStart;
    quint64 m_standaloneRequest = 0;
    QQueue<QString> m_automaticRpmQueue;
    QSet<QString> m_automaticRpmAnimationHolds;
    QMap<QString, QString> m_automaticRpmPendingHandoffs;
    QSet<QString> m_rpmInstallerHandoffs;
    QSet<QString> m_pendingStandaloneHandoffs;
    QMap<QString, quint64> m_standaloneHandoffGenerations;
    QString m_standalonePackage;
    QString m_appResultPackage;
    QByteArray m_standaloneErrorBuffer;
    QByteArray m_standaloneDiagnostic;
    QTimer m_standaloneTimeout;
    bool m_standaloneTimedOut = false;
    bool m_standaloneUpdateBuild = false;
    bool m_standaloneBundleUpdateBuild = false;
    bool m_standaloneUpdateCanceled = false;
    bool m_standaloneCanceled = false;
    bool m_cancelingLocalImport = false;
    bool m_standaloneBuildInProgress = false;
    bool m_standaloneRpmOpened = false;
    bool m_standaloneInstallAfterBuild = true;
    bool m_standaloneAutomatic = false;
    bool m_standaloneOperationSucceeded = false;
    QString m_standaloneRpmStatus;
    QString m_lastStandaloneStatusPackage;
    int m_lastStandaloneStatus = -1;
    StandaloneInstallStatus::UninstallVisibility m_standaloneVisibility;
    ApkStore m_store;
    mutable QVariantList m_cachedInstalledApps;
    mutable bool m_installedAppsValid = false;
    bool m_libraryRefreshRunning = false;
    quint64 m_libraryRefreshGeneration = 0;
    bool m_libraryFullRefreshPending = false;
    QSet<QString> m_libraryPackagesPending;
    QSet<QString> m_removingPackages;
    ExternalApkInstall m_externalInstall;
    bool m_storeHandoff = false;
    bool m_storeHandoffRetry = false;
    ApkBundleInstall m_bundleInstall;
    MicrogInstall m_microgInstall;
    DiagnosticLog *m_diagnosticLog;
    PreviewSessions m_sessions;
    LogChannel m_logChannel;
    QPointer<QQuickView> m_confirmationWindow;
    QQueue<PendingInstall> m_pendingInstalls;
    QSet<QString> m_forcedClosing;
    QStringList m_logOrder;
    QMap<QString, QString> m_logKeys, m_logTexts;
    quint32 m_installVersion = 0;
    bool m_installVisible = false;
    bool m_externalPrompt = false;
    bool m_bundlePrompt = false;
    bool m_installUiReady = false;
    bool m_logFailed = false;
    bool m_detailedLogEnabled = false;
    bool m_detailedLogPaused = false;
    quint64 m_logCleanupGeneration = 0;
    bool m_reportWebViewAvailable = false;
    QString m_detailedLogError;
    QString m_detailedLogText;
    QTimer m_detailedLogTimer;
    QString m_installToken, m_installLabel, m_installPackage;
    QString m_result;
    QString m_appResult;
    QString m_microgStatus;
    QStringList m_microgAccounts;
    QVariantList m_microgAccountProfiles;
    bool m_microgProfilesFailed = false;
    QString m_microgAccountsError;
    bool m_microgOnline = false;
    int m_microgProgress = -1;
    bool m_lastLogSaveFailed = false;
    bool m_microgOpenAfter = false;
    QString m_officialStoreStatus;
};

#endif
