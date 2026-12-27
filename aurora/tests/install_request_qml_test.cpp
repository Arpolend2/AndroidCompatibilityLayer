#include <QAccessible>
#include <QColor>
#include <QDateTime>
#include <QDir>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QLineF>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QPointer>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <QTemporaryDir>
#include <QTranslator>
#include <QUrl>
#include <QVariant>

#include "../side_mouse_buttons.h"
#include "../runtime_settings.h"
#include "../preview_scene_composition.h"
#include "../preview_scene_transform.h"

#include <cstdio>

class FakeLibraryIconProvider : public QQuickImageProvider
{
public:
    FakeLibraryIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const QImage image = QImage::fromData(QByteArray::fromBase64(id.toLatin1(), QByteArray::Base64UrlEncoding));
        if (size) *size = image.size();
        return image;
    }
};

class FakeSurface : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *player MEMBER player)
    Q_PROPERTY(qreal edgeZoneWidth MEMBER edgeZoneWidth)
    Q_PROPERTY(int pageOrientation MEMBER pageOrientation)
    Q_PROPERTY(bool backPreview MEMBER backPreview)
public:
    QObject *player = nullptr;
    qreal edgeZoneWidth = 0;
    int pageOrientation = 0;
    bool backPreview = false;
};

class FakeAuthSurface : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *host MEMBER host)
    Q_PROPERTY(int pageOrientation MEMBER pageOrientation)
    Q_PROPERTY(qreal keyboardInset MEMBER keyboardInset)
public:
    QObject *host = nullptr;
    int pageOrientation = 0;
    qreal keyboardInset = 0;
};

class FakeAuth : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool authenticationUiActive READ uiActive NOTIFY authenticationUiChanged)
    Q_PROPERTY(bool authenticationFrameAvailable READ sceneAvailable NOTIFY authenticationFrameChanged)
    Q_PROPERTY(bool authenticationSceneAvailable READ sceneAvailable NOTIFY authenticationFrameChanged)
    Q_PROPERTY(int authenticationSceneWidth READ sceneWidth NOTIFY authenticationFrameChanged)
    Q_PROPERTY(int authenticationSceneHeight READ sceneHeight NOTIFY authenticationFrameChanged)
    Q_PROPERTY(bool microgSettingsUi READ settingsUi NOTIFY authenticationUiChanged)
    Q_PROPERTY(bool microgUiRequestPending READ inactive CONSTANT)
public:
    bool inactive() const { return false; }
    bool sceneAvailable() const { return !sceneSize.isEmpty(); }
    int sceneWidth() const { return sceneSize.width(); }
    int sceneHeight() const { return sceneSize.height(); }
    void setSceneSize(const QSize &size) { sceneSize = size; emit authenticationFrameChanged(); }
    bool uiActive() const { return active; }
    bool settingsUi() const { return settings; }
    void setUi(bool shown, bool isSettings) {
        active = shown;
        settings = isSettings;
        emit authenticationUiChanged();
    }
    Q_INVOKABLE QString requestGoogleAccount() { ++accountRequestCount; return accountRequestError; }
    Q_INVOKABLE QString requestMicrogSettings() { ++settingsRequestCount; return accountRequestError; }
    Q_INVOKABLE void setAuthenticationSurface(QObject *, qreal, qreal) {}
    Q_INVOKABLE void attachNativeSceneComposition(QObject *item) { composition = item; }
    Q_INVOKABLE void detachNativeSceneComposition(QObject *item) { if (composition == item) composition = nullptr; }
    Q_INVOKABLE void authenticationBack() { ++backCount; }
    Q_INVOKABLE bool cancelAuthentication() { ++cancelCount; return cancelSucceeds; }
    Q_INVOKABLE bool closeMicrogSettings() { ++closeSettingsCount; return closeSettingsSucceeds; }
    bool active = false;
    bool settings = false;
    bool closeSettingsSucceeds = true;
    bool cancelSucceeds = true;
    int backCount = 0;
    int cancelCount = 0;
    int closeSettingsCount = 0;
    int accountRequestCount = 0;
    int settingsRequestCount = 0;
    QString accountRequestError;
    QSize sceneSize;
    QPointer<QObject> composition;
signals:
    void authenticationUiChanged();
    void authenticationFrameChanged();
};

class FakeMicrog : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool showStatus READ showStatus CONSTANT)
    Q_PROPERTY(QString status READ status CONSTANT)
    Q_PROPERTY(int backGestureEdgeDp READ edge CONSTANT)
    Q_PROPERTY(bool closeOnBackGesture READ no CONSTANT)
    Q_PROPERTY(bool backLeaveToManager READ yes CONSTANT)
    Q_PROPERTY(bool hasBackPreview READ hasBackPreview NOTIFY backPreviewChanged)
    Q_PROPERTY(bool hasCurrentBackFrame READ hasCurrentBackFrame NOTIFY backPreviewChanged)
    Q_PROPERTY(bool nativeSceneAvailable READ no CONSTANT)
    Q_PROPERTY(int nativeSceneWidth READ sceneDimension CONSTANT)
    Q_PROPERTY(int nativeSceneHeight READ sceneDimension CONSTANT)
    Q_PROPERTY(bool splashPresented READ yes CONSTANT)
    Q_PROPERTY(bool screenAwakeRequested READ no CONSTANT)
    Q_PROPERTY(QVariantList storeDownloads MEMBER downloads NOTIFY storeDownloadsChanged)
public:
    bool showStatus() const { return false; }
    QString status() const { return QString(); }
    int edge() const { return 32; }
    bool no() const { return false; }
    bool yes() const { return true; }
    bool hasBackPreview() const { return previousFrame; }
    bool hasCurrentBackFrame() const { return currentFrame; }
    int sceneDimension() const { return 0; }
    void setBackPreview(bool available) { previousFrame = available; emit backPreviewChanged(); }
    void setCurrentBackFrame(bool available) { currentFrame = available; emit backPreviewChanged(); }
    Q_INVOKABLE bool setStorePageActive(bool active) { paused = !active; ++activityChanges; return true; }
    Q_INVOKABLE void closeStoreWhenIdle() { ++autoCloseRequests; }
    Q_INVOKABLE void cancelStoreCloseWhenIdle() { ++autoCloseCancels; }
    Q_INVOKABLE bool requestGestureBack() { ++backs; return true; }
    Q_INVOKABLE bool hasFrameAfterGestureBack() const { return false; }
    Q_INVOKABLE void endGestureFrameWait() {}
    Q_INVOKABLE void stop() { ++stops; }
    Q_INVOKABLE void setUiReady(bool) {}
    Q_INVOKABLE void canceled(const QString &token) { canceledToken = token; }
    Q_INVOKABLE void selected(const QString &, const QString &) {}
    Q_INVOKABLE void showFailed(const QString &) {}
    Q_INVOKABLE void attachNativeSceneComposition(QObject *) {}
    Q_INVOKABLE void detachNativeSceneComposition(QObject *) {}
    int stops = 0;
    int backs = 0;
    int activityChanges = 0;
    int autoCloseRequests = 0;
    int autoCloseCancels = 0;
    bool paused = false;
    QString canceledToken;
    bool previousFrame = false;
    bool currentFrame = false;
    QVariantList downloads;
signals:
    void storeDownloadsChanged();
    void backPreviewChanged();
    void showPicker(const QString &token, const QStringList &filters, bool multiple);
    void frameChanged();
    void gestureBackResult(int result);
    void appBackgrounded();
    void storeAutoCloseInterrupted();
};

class FakeProbe : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool previewRunning READ previewRunning NOTIFY previewRunningChanged)
    Q_PROPERTY(bool externalInstallBusy READ busy NOTIFY externalInstallBusyChanged)
    Q_PROPERTY(bool libraryImportActive READ busy NOTIFY externalInstallBusyChanged)
    Q_PROPERTY(QVariantList installedApps READ apps NOTIFY installedAppsChanged)
    Q_PROPERTY(QString result READ text CONSTANT)
    Q_PROPERTY(QString appResult READ appResult NOTIFY appResultChanged)
    Q_PROPERTY(QString appResultPackage READ appResultPackage NOTIFY appResultChanged)
    Q_PROPERTY(bool installConfirmationVisible READ visible NOTIFY visibilityChanged)
    Q_PROPERTY(QString installConfirmationToken READ text CONSTANT)
    Q_PROPERTY(QString installConfirmationLabel READ text CONSTANT)
    Q_PROPERTY(QString installConfirmationPackage READ text CONSTANT)
    Q_PROPERTY(quint32 installConfirmationVersion READ version CONSTANT)
    Q_PROPERTY(bool installConfirmationIsUpdate READ disabled CONSTANT)
    Q_PROPERTY(bool installConfirmationIsBundle READ disabled CONSTANT)
    Q_PROPERTY(QString deviceOperatingSystem READ text CONSTANT)
    Q_PROPERTY(QString deviceCpuArchitecture READ text CONSTANT)
    Q_PROPERTY(int renderSizeCap READ renderSizeCap NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(bool standaloneRpmBusy READ rpmBusy NOTIFY rpmChanged)
    Q_PROPERTY(bool standaloneRpmBuilding READ rpmBuilding NOTIFY rpmChanged)
    Q_PROPERTY(QString standaloneRpmStatus READ rpmStatus NOTIFY rpmChanged)
    Q_PROPERTY(bool standaloneRpmOpened READ rpmOpened NOTIFY rpmChanged)
    Q_PROPERTY(QString standaloneRpmPackage READ rpmTarget NOTIFY rpmChanged)
    Q_PROPERTY(bool standaloneLaunchBusy READ launchBusy NOTIFY standaloneLaunchChanged)
    Q_PROPERTY(bool autoInstallRpm READ autoInstallRpm NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString androidLocale READ androidLocale NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString systemAndroidLocale READ systemAndroidLocale CONSTANT)
    Q_PROPERTY(QString androidTheme READ androidTheme NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(bool nativeUiEnabled READ nativeUiEnabled NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString androidLocation READ androidLocation NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesProvider READ googleServicesProvider NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesGmsApkPath READ googleServicesGmsApkPath NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesCompanionApkPath READ empty CONSTANT)
    Q_PROPERTY(QStringList microgAccounts READ microgAccounts NOTIFY microgAccountsChanged)
    Q_PROPERTY(QVariantList microgAccountProfiles READ microgAccountProfiles NOTIFY microgAccountsChanged)
    Q_PROPERTY(QString microgAccountsError READ microgAccountsError NOTIFY microgAccountsChanged)
    Q_PROPERTY(bool microgBusy READ disabled CONSTANT)
    Q_PROPERTY(QString microgStatus READ microgStatus NOTIFY microgChanged)
    Q_PROPERTY(bool microgDownloadActive READ microgDownloadActive NOTIFY microgChanged)
    Q_PROPERTY(int microgDownloadProgress READ microgDownloadProgress NOTIFY microgChanged)
    Q_PROPERTY(bool playStoreBusy READ playStoreBusy NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreStatus READ playStoreStatus NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreBrowsingBusy READ playStoreBrowsingBusy NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreBrowsingStatus READ playStoreBrowsingStatus NOTIFY playStoreChanged)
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
    Q_PROPERTY(QString playStoreUpdatesStatus READ empty CONSTANT)
    Q_PROPERTY(bool playStoreUpdatesBusy READ playStoreUpdatesBusy NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreUpdatingPackage READ playStoreUpdatingPackage NOTIFY playStoreChanged)
    Q_PROPERTY(QVariantList playStoreScreenshots READ playStoreScreenshots NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreScreenshotsPackage READ playStoreScreenshotsPackage NOTIFY playStoreChanged)
    Q_PROPERTY(QString playStoreScreenshotsError READ playStoreScreenshotsError NOTIFY playStoreChanged)
    Q_PROPERTY(bool playStoreScreenshotsBusy READ playStoreScreenshotsBusy NOTIFY playStoreChanged)
    Q_PROPERTY(QString managerVersion READ managerVersion CONSTANT)
    Q_PROPERTY(QString runtimeSettingsError READ empty CONSTANT)
    Q_PROPERTY(QString coreLog READ coreLog NOTIFY coreLogChanged)
    Q_PROPERTY(bool coreLogAvailable READ yes CONSTANT)
    Q_PROPERTY(bool detailedLogEnabled READ detailedLogEnabled NOTIFY detailedLogChanged)
    Q_PROPERTY(bool detailedLogPaused READ detailedLogPaused NOTIFY detailedLogChanged)
    Q_PROPERTY(QString detailedLogError READ empty CONSTANT)
public:
    bool previewRunning() const { return m_previewRunning; }
    void setPreviewRunning(bool running) { m_previewRunning = running; emit previewRunningChanged(); }
    Q_INVOKABLE bool isAppRunning(const QString &package) const { return package == QLatin1String("org.example.other"); }
    bool busy() const { return m_busy; }
    void setBusy(bool busy) { m_busy = busy; emit externalInstallBusyChanged(); }
    bool yes() const { return true; }
    bool disabled() const { return false; }
    QString microgStatus() const { return m_microgStatus; }
    bool microgDownloadActive() const { return m_microgDownloadActive; }
    int microgDownloadProgress() const { return m_microgDownloadProgress; }
    void setMicrogDownloadProgress(int progress) { m_microgDownloadProgress = progress; emit microgChanged(); }
    void setMicrogDownloadState(bool active, const QString &status) {
        m_microgDownloadActive = active;
        m_microgStatus = status;
        emit microgChanged();
    }
    QString managerVersion() const { return QStringLiteral("0.3.2-1"); }
    bool rpmBusy() const { return m_rpmBusy; }
    bool rpmBuilding() const { return m_rpmBuilding; }
    bool launchBusy() const { return m_launchBusy; }
    void setLaunchBusy(bool busy) { m_launchBusy = busy; emit standaloneLaunchChanged(); }
    bool autoInstallRpm() const { return m_autoInstallRpm; }
    Q_INVOKABLE void setAutoInstallRpm(bool enabled) { m_autoInstallRpm = enabled; emit runtimeSettingsChanged(); }
    QString rpmStatus() const { return m_rpmStatus; }
    bool rpmOpened() const { return m_rpmOpened; }
    QString rpmTarget() const { return rpmPackage; }
    void setRpmState(bool busy, const QString &status, bool opened = false) {
        m_rpmBusy = busy;
        m_rpmBuilding = busy;
        m_rpmStatus = status;
        m_rpmOpened = opened;
        emit rpmChanged();
        emit standaloneRpmChanged();
    }
    void setRpmBuilding(bool building) {
        m_rpmBuilding = building;
        emit rpmChanged();
        emit standaloneRpmChanged();
    }
    int unknownProgress() const { return -1; }
    int renderSizeCap() const { return m_renderSizeCap; }
    QString androidLocale() const { return m_androidLocale; }
    QString systemAndroidLocale() const { return QStringLiteral("ru-RU"); }
    QString androidTheme() const { return m_androidTheme; }
    bool nativeUiEnabled() const { return !m_androidUiOnly; }
    QString androidLocation() const { return m_androidLocation; }
    QString googleServicesProvider() const { return m_googleServicesProvider; }
    QString googleServicesGmsApkPath() const { return m_googleServicesGmsApkPath; }
    QStringList microgAccounts() const { return m_microgAccounts; }
    QVariantList microgAccountProfiles() const { return m_microgAccountProfiles; }
    QString microgAccountsError() const { return m_microgAccountsError; }
    QString empty() const { return QString(); }
    QString appResult() const { return m_appResult; }
    QString appResultPackage() const { return m_appResultPackage; }
    void setAppResult(const QString &package, const QString &result) {
        m_appResultPackage = package;
        m_appResult = result;
        emit appResultChanged();
    }
    QVariantList playStoreResults() const {
        QVariantList results;
        for (int i = 0; i < m_catalogResultCount; ++i) {
            results.append(QVariantMap{{QStringLiteral("packageName"), QStringLiteral("org.example.catalog")},
                                       {QStringLiteral("title"), QStringLiteral("Catalog app")},
                                       {QStringLiteral("developer"), QStringLiteral("Developer")},
                                       {QStringLiteral("description"), m_catalogDescription},
                                       {QStringLiteral("iconUrl"), m_catalogIconUrl}});
        }
        return results;
    }
    void setCatalogResults(int count, const QString &description) {
        m_catalogResultCount = count;
        m_catalogDescription = description;
        emit playStoreChanged();
    }
    void setCatalogIconUrl(const QString &url) { m_catalogIconUrl = url; emit playStoreChanged(); }
    Q_INVOKABLE void loadPopularPlayStoreApps() { ++catalogPopularCount; catalogRequestAction = QStringLiteral("popular"); }
    Q_INVOKABLE void refreshPopularPlayStoreApps() { ++catalogPopularRefreshCount; catalogRequestAction = QStringLiteral("popular"); }
    Q_INVOKABLE void searchPlayStore(const QString &query) {
        ++catalogSearchCount;
        catalogSearch = query;
        catalogRequestAction = QStringLiteral("search");
    }
    Q_INVOKABLE void cancelPlayStoreBrowsing() {
        if (m_playStoreBrowsingBusy && (catalogRequestAction == QLatin1String("popular") ||
                                        catalogRequestAction == QLatin1String("search"))) {
            ++catalogBrowsingCancelCount;
            catalogRequestAction.clear();
        }
    }
    QVariantList playStoreScreenshots() const { return m_playStoreScreenshots; }
    QString playStoreScreenshotsPackage() const { return m_playStoreScreenshotsPackage; }
    QString playStoreScreenshotsError() const { return m_playStoreScreenshotsError; }
    bool playStoreScreenshotsBusy() const { return m_playStoreScreenshotsBusy; }
    void setPlayStoreScreenshotsBusy(bool busy) { m_playStoreScreenshotsBusy = busy; emit playStoreChanged(); }
    Q_INVOKABLE void loadPlayStoreScreenshots(const QString &package) {
        m_playStoreScreenshotsPackage = package;
        m_playStoreScreenshots = {QStringLiteral("image://theme/icon-m-file-apk"),
                                  QStringLiteral("image://theme/icon-m-file-apk"),
                                  QStringLiteral("image://theme/icon-m-file-apk")};
        m_playStoreScreenshotsError.clear();
        emit playStoreChanged();
    }
    Q_INVOKABLE void reportPlayStoreScreenshotFailure() {}
    void setPlayStoreScreenshots(const QString &package, const QVariantList &screenshots,
                                 const QString &error = QString()) {
        m_playStoreScreenshotsPackage = package;
        m_playStoreScreenshots = screenshots;
        m_playStoreScreenshotsError = error;
        emit playStoreChanged();
    }
    bool playStoreBusy() const { return m_playStoreBusy; }
    bool playStoreBrowsingBusy() const { return m_playStoreBrowsingBusy; }
    QString playStoreBrowsingStatus() const { return m_playStoreBrowsingStatus; }
    void setPlayStoreBrowsingBusy(bool busy) { m_playStoreBrowsingBusy = busy; emit playStoreChanged(); }
    void setPlayStoreBrowsingStatus(const QString &status) { m_playStoreBrowsingStatus = status; emit playStoreChanged(); }
    int playStoreProgress() const { return m_playStoreProgress; }
    QString playStoreDownloadPackage() const { return m_playStoreDownloadPackage; }
    bool playStoreCanCancelDownload() const { return m_playStoreCanCancelDownload; }
    bool playStoreCanPauseDownload() const { return m_playStoreCanPauseUpdate; }
    bool playStoreDownloadPaused() const { return m_playStoreUpdatePaused; }
    bool playStoreCanPauseUpdate() const { return m_playStoreCanPauseUpdate; }
    bool playStoreUpdatePaused() const { return m_playStoreUpdatePaused; }
    Q_INVOKABLE void togglePlayStoreDownloadPause() {
        if (!m_playStoreCanPauseUpdate) return;
        m_playStoreUpdatePaused = !m_playStoreUpdatePaused;
        emit playStoreChanged();
    }
    Q_INVOKABLE void togglePlayStoreUpdatePause() {
        if (!m_playStoreCanPauseUpdate) return;
        m_playStoreUpdatePaused = !m_playStoreUpdatePaused;
        emit playStoreChanged();
    }
    void setPlayStoreCanCancelDownload(bool canCancel) {
        m_playStoreCanCancelDownload = canCancel;
        emit playStoreChanged();
    }
    Q_INVOKABLE void cancelPlayStoreDownload() { ++catalogCancelCount; }
    QString playStoreUpdatingPackage() const { return m_playStoreUpdatingPackage; }
    void setPlayStoreUpdatingPackage(const QString &package) {
        m_playStoreUpdatingPackage = package;
        emit playStoreChanged();
    }
    void setPlayStoreDownload(const QString &package, int progress) {
        m_playStoreDownloadPackage = package;
        m_playStoreProgress = progress;
        emit playStoreChanged();
    }
    QVariantMap playStoreUpdates() const { return m_playStoreUpdates; }
    bool playStoreHasUpdates() const { return !m_playStoreUpdates.isEmpty(); }
    bool playStoreUpdatesAllCurrent() const { return m_playStoreUpdatesAllCurrent; }
    void setPlayStoreUpdatesAllCurrent(bool value) { m_playStoreUpdatesAllCurrent = value; emit playStoreChanged(); }
    bool playStoreUpdatesBusy() const { return m_playStoreUpdatesBusy; }
    void setPlayStoreUpdatesBusy(bool busy) { m_playStoreUpdatesBusy = busy; emit playStoreChanged(); }
    void setPlayStoreUpdates(const QVariantMap &updates) { m_playStoreUpdates = updates; emit playStoreChanged(); }
    Q_INVOKABLE void checkPlayStoreUpdates() { ++updatesCheckCount; }
    Q_INVOKABLE void cancelPlayStoreUpdatesCheck() {
        ++updatesCancelCount;
        m_playStoreUpdatesBusy = false;
        emit playStoreChanged();
    }
    Q_INVOKABLE void downloadPlayStoreUpdate(const QString &package) { updatePackage = package; }
    int updatesCheckCount = 0;
    int updatesCancelCount = 0;
    int catalogCancelCount = 0;
    QString updatePackage;
    void setPlayStoreBusy(bool busy) { m_playStoreBusy = busy; emit playStoreChanged(); }
    QString playStoreStatus() const { return m_playStoreStatus; }
    void setPlayStoreStatus(const QString &status) { m_playStoreStatus = status; emit playStoreChanged(); }
    Q_INVOKABLE void downloadPlayStoreApp(const QString &package) {
        catalogDownload = package;
        catalogRequestAction = QStringLiteral("download");
        ++catalogDownloadCount;
        m_playStoreDownloadPackage = package;
        m_playStoreProgress = -1;
        setPlayStoreBusy(true);
    }
    Q_INVOKABLE void stopPlayStoreHelper() { ++catalogStopCount; }
    QString coreLog() const { return m_coreLog; }
    bool detailedLogEnabled() const { return m_detailedLogEnabled; }
    bool detailedLogPaused() const { return m_detailedLogPaused; }
    Q_INVOKABLE void setDetailedLogEnabled(bool enabled)
    {
        m_detailedLogEnabled = enabled;
        m_detailedLogPaused = false;
        emit detailedLogChanged();
        if (!enabled && !m_coreLog.isEmpty()) setCoreLog(QString());
    }
    Q_INVOKABLE void setDetailedLogPaused(bool paused) { m_detailedLogPaused = paused; emit detailedLogChanged(); }
    Q_INVOKABLE QString diagnosticReport() const { return QStringLiteral("Safe test report"); }
    Q_INVOKABLE QString saveCoreLog() { ++saveLogCount; return saveLogResult; }
    Q_INVOKABLE QString clearSavedLogs() { ++clearLogsCount; setCoreLog(QString()); return QStringLiteral("Current log cleared. Files deleted: 2."); }
    int saveLogCount = 0;
    int clearLogsCount = 0;
    QString saveLogResult = QStringLiteral("Saved for test");
    void setCoreLog(const QString &text) { m_coreLog = text; emit coreLogChanged(); }
    bool visible() const { return m_visible; }
    void setVisible(bool visible) { m_visible = visible; emit visibilityChanged(); }
    QVariantList apps() const {
        QVariantList result = {QVariantMap{{QStringLiteral("label"), QStringLiteral("Example")},
                            {QStringLiteral("displayLabel"), QStringLiteral("Example")},
                            {QStringLiteral("package"), QStringLiteral("org.example.other")},
                            {QStringLiteral("permissions"), QVariantList{QStringLiteral("android.permission.CAMERA")}},
                            {QStringLiteral("permissionMaxSdk"), QVariantList{0}},
                            {QStringLiteral("icon"), QStringLiteral("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAYAAAAf8/9hAAAAIklEQVR42mNgoAb438DwHxdmWOCAG48aMGrAqAFUNoASAAC0gKuqwY9yQwAAAABJRU5ErkJggg==")},
                            {QStringLiteral("launchCount"), 1}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("A very long application name that should fade instead of overflowing its cover column")},
                            {QStringLiteral("displayLabel"), QStringLiteral("A very long application name that should fade instead of overflowing its cover column")},
                            {QStringLiteral("package"), QStringLiteral("org.example.second")},
                            {QStringLiteral("launchCount"), 4}},
                QVariantMap{{QStringLiteral("label"), QString::fromUtf8("Три")},
                            {QStringLiteral("displayLabel"), QString::fromUtf8("Три")},
                            {QStringLiteral("package"), QStringLiteral("org.example.three")},
                            {QStringLiteral("launchCount"), 3}},
                QVariantMap{{QStringLiteral("label"), QString()},
                            {QStringLiteral("package"), QStringLiteral("org.example.four")},
                            {QStringLiteral("launchCount"), 2}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Five")},
                            {QStringLiteral("displayLabel"), QStringLiteral("Five")},
                            {QStringLiteral("package"), QStringLiteral("org.example.five")},
                            {QStringLiteral("launchCount"), 1}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Six")},
                            {QStringLiteral("displayLabel"), QStringLiteral("Six")},
                            {QStringLiteral("package"), QStringLiteral("org.example.six")},
                            {QStringLiteral("launchCount"), 1}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Unused")},
                            {QStringLiteral("displayLabel"), QStringLiteral("Unused")},
                            {QStringLiteral("package"), QStringLiteral("org.example.unused")},
                            {QStringLiteral("launchCount"), 0}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Aurora Store")},
                            {QStringLiteral("displayLabel"), QStringLiteral("Aurora Store")},
                            {QStringLiteral("package"), QStringLiteral("com.aurora.store")},
                            {QStringLiteral("launchCount"), 100}}};
        return result + addedApps;
    }
    void addApp(const QString &package, const QString &name = QStringLiteral("New app")) {
        addedApps.append(QVariantMap{{QStringLiteral("label"), name},
                                    {QStringLiteral("displayLabel"), name},
                                    {QStringLiteral("package"), package},
                                    {QStringLiteral("launchCount"), 0}});
        emit installedAppsChanged();
    }
    QString text() const { return QStringLiteral("test"); }
    quint32 version() const { return 1; }
    Q_INVOKABLE void setInstallUiReady(bool ready) { uiReady = ready; }
    Q_INVOKABLE void answerInstall(const QString &token, bool accepted) {
        answerToken = token;
        answer = accepted ? 1 : 0;
        setVisible(false);
    }
    Q_INVOKABLE void setRenderSizeCap(int value) { m_renderSizeCap = value; emit runtimeSettingsChanged(); }
    Q_INVOKABLE void installStandaloneRpm(const QString &package) { rpmPackage = package; rpmAction = QStringLiteral("install"); emit rpmChanged(); }
    Q_INVOKABLE void buildStandaloneRpm(const QString &package) { rpmPackage = package; rpmAction = QStringLiteral("build"); emit rpmChanged(); }
    Q_INVOKABLE void holdAutomaticRpmForAnimation(const QString &package) { heldAutomaticRpm = package; }
    Q_INVOKABLE void releaseAutomaticRpmAfterAnimation(const QString &package) {
        if (heldAutomaticRpm == package) heldAutomaticRpm.clear();
        releasedAutomaticRpm = package;
        ++automaticRpmReleaseCount;
        if (m_autoInstallRpm) ++automaticRpmInstallCount;
    }
    Q_INVOKABLE void discardAutomaticRpmHandoff(const QString &package) {
        if (heldAutomaticRpm == package) heldAutomaticRpm.clear();
        discardedAutomaticRpm = package;
    }
    Q_INVOKABLE bool cancelLocalApkImport(const QString &package) {
        canceledLocalImport = package;
        ++localImportCancelCount;
        return true;
    }
    QString heldAutomaticRpm;
    QString releasedAutomaticRpm;
    QString discardedAutomaticRpm;
    QString canceledLocalImport;
    int automaticRpmReleaseCount = 0;
    int automaticRpmInstallCount = 0;
    int localImportCancelCount = 0;
    Q_INVOKABLE int standaloneInstallState(const QString &package) {
        standaloneStatusPackage = package;
        return standaloneStatusState;
    }
    Q_INVOKABLE int standaloneRpmFileState(const QString &) const { return rpmFileState; }
    Q_INVOKABLE bool automaticRpmPending(const QString &) const { return rpmQueued; }
    Q_INVOKABLE bool standaloneRpmChecking(const QString &package) const {
        return m_rpmBusy && !m_rpmBuilding && package == rpmPackage;
    }
    Q_INVOKABLE int standaloneRpmCacheState(const QString &package) {
        cacheStatusPackage = package;
        return rpmCacheState;
    }
    Q_INVOKABLE void refreshStandaloneRpmCacheState(const QString &package) {
        cacheStatusPackage = package;
        rpmCacheState = 1;
        emit standaloneRpmCacheStateChanged(package, rpmCacheState);
    }
    Q_INVOKABLE QVariantList appPermissionGroups(const QString &package, const QVariantMap &app) {
        permissionInfoPackage = package;
        permissionInfo = app;
        return QVariantList() << QVariantMap{{QStringLiteral("group"), QStringLiteral("camera")},
                                             {QStringLiteral("title"), QStringLiteral("Camera")},
                                             {QStringLiteral("allowed"), true}};
    }
    Q_INVOKABLE bool setAppPermission(const QString &package, const QString &group, bool allowed) {
        permissionPackage = package;
        permissionGroup = group;
        permissionAllowed = allowed;
        return true;
    }
    Q_INVOKABLE void setAndroidLocale(const QString &value) { m_androidLocale = value; emit runtimeSettingsChanged(); }
    Q_INVOKABLE void setAndroidTheme(const QString &value) { m_androidTheme = value; emit runtimeSettingsChanged(); }
    Q_INVOKABLE void setNativeUiEnabled(bool enabled) { m_androidUiOnly = !enabled; emit runtimeSettingsChanged(); }
    Q_INVOKABLE bool validAndroidLocation(const QString &value) const {
        return RuntimeSettings::parseLocation(value.trimmed(), nullptr, nullptr);
    }
    Q_INVOKABLE void setAndroidLocation(const QString &value) { m_androidLocation = value; emit runtimeSettingsChanged(); }
    Q_INVOKABLE void setGoogleServicesProvider(const QString &value) { m_googleServicesProvider = value; emit runtimeSettingsChanged(); }
    Q_INVOKABLE void setGoogleServicesGmsApkPath(const QString &value) { m_googleServicesGmsApkPath = value; emit runtimeSettingsChanged(); }
    Q_INVOKABLE void refreshMicrogAccounts() { ++microgAccountsRefreshCount; }
    void setAccountPhoto(const QUrl &photo) { m_accountPhoto = photo; }
    void setMicrogAccounts(const QStringList &accounts, const QString &error = QString()) {
        m_microgAccounts = accounts;
        m_microgAccountProfiles.clear();
        for (const QString &email : accounts) {
            QVariantMap profile;
            profile.insert(QStringLiteral("email"), email);
            profile.insert(QStringLiteral("displayName"),
                           email.startsWith(QStringLiteral("alice")) ? QStringLiteral("Alice Example") : QString());
            profile.insert(QStringLiteral("photo"),
                           email.startsWith(QStringLiteral("alice")) ? m_accountPhoto : QUrl());
            m_microgAccountProfiles.append(profile);
        }
        m_microgAccountsError = error;
        emit microgAccountsChanged();
    }
    Q_INVOKABLE void openMicrog() { ++microgOpenCount; setGoogleServicesProvider(QStringLiteral("microg")); }
    Q_INVOKABLE bool removeMicrog() { ++microgRemoveCount; setGoogleServicesProvider(QStringLiteral("none")); return true; }
    Q_INVOKABLE void updateMicrog(const QString &path) { updatePath = path; updateCalled = true; }
    Q_INVOKABLE void installGoogleServicesApk(const QString &path) { updatePath = path; updateCalled = true; }
    Q_INVOKABLE void installApk(const QString &path) { pickerInstallPath = path; ++pickerInstallCount; }
    Q_INVOKABLE void openOfficialStore() { ++storeOpenCount; activationAtStoreOpen = activationCount; }
    Q_INVOKABLE void activateManager() { ++activationCount; }
    Q_INVOKABLE bool removeApp(const QString &package) {
        ++removeAppCount;
        if (removeAppResult) removedPackage = package;
        return removeAppResult;
    }
    Q_INVOKABLE void runInstalled(const QString &package) { openedPackage = package; }
    bool uiReady = false;
    QString answerToken;
    int answer = -1;
    QString removedPackage;
    int removeAppCount = 0;
    bool removeAppResult = true;
    QString openedPackage;
    QString catalogDownload;
    QString catalogSearch;
    int catalogPopularCount = 0;
    int catalogPopularRefreshCount = 0;
    int catalogSearchCount = 0;
    int catalogBrowsingCancelCount = 0;
    QString catalogRequestAction;
    int catalogDownloadCount = 0;
    int catalogStopCount = 0;
    QString rpmPackage;
    QString rpmAction;
    QString standaloneStatusPackage;
    QString cacheStatusPackage;
    int standaloneStatusState = 1;
    int rpmFileState = 2;
    bool rpmQueued = false;
    int rpmCacheState = 3;
    QString permissionPackage;
    QString permissionInfoPackage;
    QVariantMap permissionInfo;
    QString permissionGroup;
    bool permissionAllowed = true;
    QString updatePath;
    QString pickerInstallPath;
    int pickerInstallCount = 0;
    bool updateCalled = false;
    int microgOpenCount = 0;
    int microgRemoveCount = 0;
    int microgAccountsRefreshCount = 0;
    int storeOpenCount = 0;
    int activationCount = 0;
    int activationAtStoreOpen = 0;
    QVariantList addedApps;
signals:
    void appResultChanged();
    void standaloneRpmCacheStateChanged(const QString &appPackage, int state);
    void installedAppsChanged();
    void standaloneRpmError(const QString &appPackage, const QString &message);
    void automaticRpmPrepared(const QString &appPackage, bool success);
    void standaloneLaunchChanged();
    void standaloneInstallOffered(const QString &appPackage, const QString &message);
    void libraryImportCommitting(const QString &appPackage);
    void libraryAppAddedNotice(const QString &appPackage);
    void visibilityChanged();
    void externalInstallNotice();
    void controllerCloseBlocked();
    void externalInstallBusyChanged();
    void coreLogChanged();
    void detailedLogChanged();
    void runtimeSettingsChanged();
    void microgChanged();
    void microgAccountsChanged();
    void previewRunningChanged();
    void rpmChanged();
    void standaloneRpmChanged();
    void microgDownloadNotification(const QString &message, int percent, bool complete);
    void microgPreviewRequested();
    void officialStorePreviewRequested();
    void officialStoreLaunchFailed(const QString &message);
    void playStoreChanged();
private:
    bool m_visible = true;
    bool m_busy = false;
    bool m_previewRunning = false;
    QString m_appResult;
    QString m_appResultPackage;
    bool m_playStoreBusy = false;
    bool m_playStoreBrowsingBusy = false;
    QString m_playStoreBrowsingStatus;
    bool m_playStoreCanCancelDownload = true;
    bool m_playStoreCanPauseUpdate = true;
    bool m_playStoreUpdatePaused = false;
    bool m_playStoreUpdatesBusy = false;
    bool m_playStoreUpdatesAllCurrent = false;
    int m_playStoreProgress = -1;
    QString m_playStoreDownloadPackage;
    QString m_catalogIconUrl;
    int m_catalogResultCount = 1;
    QString m_catalogDescription = QStringLiteral("An app description");
    QString m_playStoreUpdatingPackage;
    bool m_microgDownloadActive = false;
    int m_microgDownloadProgress = -1;
    QString m_microgStatus;
    QString m_playStoreStatus;
    QVariantMap m_playStoreUpdates;
    QVariantList m_playStoreScreenshots;
    QString m_playStoreScreenshotsPackage;
    QString m_playStoreScreenshotsError;
    bool m_playStoreScreenshotsBusy = false;
    bool m_detailedLogEnabled = false;
    bool m_detailedLogPaused = false;
    bool m_rpmBusy = false;
    bool m_rpmBuilding = false;
    bool m_launchBusy = false;
    bool m_autoInstallRpm = true;
    bool m_rpmOpened = false;
    QString m_rpmStatus;
    int m_renderSizeCap = 0;
    QString m_androidLocale = QStringLiteral("en-US");
    QString m_androidTheme;
    bool m_androidUiOnly = true;
    QString m_androidLocation;
    QString m_googleServicesProvider = QStringLiteral("none");
    QString m_googleServicesGmsApkPath;
    QStringList m_microgAccounts;
    QVariantList m_microgAccountProfiles;
    QUrl m_accountPhoto;
    QString m_microgAccountsError;
    QString m_coreLog;
};

static QList<QQuickItem *> microgAccountItems(QObject *root)
{
    QList<QQuickItem *> items;
    QObject *repeater = root->findChild<QObject *>(QStringLiteral("microgAccountsRepeater"));
    if (!repeater) return items;
    const int count = repeater->property("count").toInt();
    for (int i = 0; i < count; ++i) {
        QQuickItem *item = nullptr;
        if (QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, i)) && item)
            items.append(item);
    }
    return items;
}

static bool fits(const QQuickItem *item, const QQuickItem *parent)
{
    const QPointF topLeft = item->mapToItem(parent, QPointF());
    return item->isVisible() && item->width() > 0 && item->height() > 0 &&
           topLeft.x() >= 0 && topLeft.y() >= 0 &&
           topLeft.x() + item->width() <= parent->width() &&
           topLeft.y() + item->height() <= parent->height();
}

static bool fitsHorizontally(const QQuickItem *item, const QQuickItem *parent)
{
    const QPointF topLeft = item->mapToItem(parent, QPointF());
    return item->isVisible() && item->width() > 0 && item->height() > 0 &&
           topLeft.x() >= 0 && topLeft.x() + item->width() <= parent->width();
}

static bool splitActionBarFits(QQuickItem *bar)
{
    if (!bar) return false;
    auto *cancel = bar->findChild<QQuickItem *>(QStringLiteral("splitActionCancelLabel"));
    auto *action = bar->findChild<QQuickItem *>(QStringLiteral("splitActionConfirmLabel"));
    if (!cancel || !action || !fitsHorizontally(cancel, bar) || !fitsHorizontally(action, bar) ||
        !cancel->property("highlighted").toBool() || !action->property("highlighted").toBool() ||
        cancel->property("text").toString().isEmpty() || action->property("text").toString().isEmpty())
        return false;
    const QFont cancelFont = cancel->property("font").value<QFont>();
    const QFont actionFont = action->property("font").value<QFont>();
    return cancelFont.family() == actionFont.family() && cancelFont.pixelSize() == actionFont.pixelSize() &&
           cancelFont.weight() == actionFont.weight() &&
           cancel->property("color").value<QColor>() == action->property("color").value<QColor>() &&
           cancel->mapToItem(bar, QPointF()).x() + cancel->width() <=
               action->mapToItem(bar, QPointF()).x() + 1;
}

static bool scrollKeepsHeaderFixed(QQuickItem *scroll, QQuickItem *header, QQuickItem *control,
                                   QQuickItem *reference)
{
    if (!scroll || !header || !control || !reference || !scroll->clip() ||
        !fitsHorizontally(control, header)) return false;
    auto *content = scroll->property("contentItem").value<QQuickItem *>();
    const qreal maxScroll = scroll->property("contentHeight").toReal() - scroll->height();
    if (!content || maxScroll < 10 || !scroll->setProperty("contentY", 0)) return false;
    QCoreApplication::processEvents();
    const QPointF headerBefore = header->mapToItem(reference, QPointF());
    const QPointF controlBefore = control->mapToItem(reference, QPointF());
    const QPointF contentBefore = content->mapToItem(reference, QPointF());
    const QPointF scrollTop = scroll->mapToItem(reference, QPointF());
    if (headerBefore.y() + header->height() > scrollTop.y() + 1 ||
        controlBefore.y() + control->height() > scrollTop.y() + 1 ||
        !scroll->setProperty("contentY", qMin(qreal(100), maxScroll))) return false;
    QCoreApplication::processEvents();
    const bool fixed = qAbs(header->mapToItem(reference, QPointF()).y() - headerBefore.y()) < 1 &&
                       qAbs(control->mapToItem(reference, QPointF()).y() - controlBefore.y()) < 1 &&
                       content->mapToItem(reference, QPointF()).y() < contentBefore.y() - 5;
    scroll->setProperty("contentY", 0);
    QCoreApplication::processEvents();
    return fixed;
}

static bool pageInsideClippedPane(QQuickItem *pane)
{
    if (!pane || !pane->clip()) return false;
    for (auto *item = pane->property("currentPage").value<QQuickItem *>(); item; item = item->parentItem())
        if (item == pane) return true;
    return false;
}

static bool click(QQuickItem *button)
{
    const QMetaObject *meta = button->metaObject();
    for (int i = 0; i < meta->methodCount(); ++i) {
        const QMetaMethod method = meta->method(i);
        if (method.methodType() == QMetaMethod::Signal && method.name() == "clicked"
            && method.parameterCount() == 1) {
            void *event = nullptr;
            const QByteArray type = method.parameterTypes().at(0);
            return method.invoke(button, Qt::DirectConnection, QGenericArgument(type.constData(), &event));
        }
    }
    return false;
}

static bool selectLibraryAction(QObject *root, QQuickItem *card, const QString &name)
{
    auto *menu = root->findChild<QObject *>(QStringLiteral("libraryAppActionsMenu"));
    auto *action = root->findChild<QQuickItem *>(name);
    if (!card || !menu || !action || !QMetaObject::invokeMethod(card, "openContextMenu")) return false;
    QTest::qWait(250);
    if (!menu->property("active").toBool() || !action->isVisible() ||
        !action->isEnabled() || !QMetaObject::invokeMethod(action, "clicked") ||
        !QMetaObject::invokeMethod(menu, "close")) return false;
    QTest::qWait(250);
    return true;
}

static QQuickItem *libraryGroup(QObject *root, const QString &letter)
{
    QObject *groups = root->findChild<QObject *>(QStringLiteral("libraryGroupsRepeater"));
    if (!groups) return nullptr;
    for (int i = 0; i < groups->property("count").toInt(); ++i) {
        QQuickItem *group = nullptr;
        if (QMetaObject::invokeMethod(groups, "itemAt", Q_RETURN_ARG(QQuickItem *, group), Q_ARG(int, i)) &&
            group && group->property("letter").toString() == letter) return group;
    }
    return nullptr;
}

static QList<QQuickItem *> libraryApps(QObject *root)
{
    QList<QQuickItem *> result;
    QObject *groups = root->findChild<QObject *>(QStringLiteral("libraryGroupsRepeater"));
    if (!groups) return result;
    for (int i = 0; i < groups->property("count").toInt(); ++i) {
        QQuickItem *group = nullptr;
        if (!QMetaObject::invokeMethod(groups, "itemAt", Q_RETURN_ARG(QQuickItem *, group), Q_ARG(int, i)) ||
            !group) continue;
        QObject *apps = group->findChild<QObject *>(QStringLiteral("installedAppsRepeater"));
        if (!apps) continue;
        for (int j = 0; j < apps->property("count").toInt(); ++j) {
            QQuickItem *item = nullptr;
            if (QMetaObject::invokeMethod(apps, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, j)) && item)
                result.append(item);
        }
    }
    return result;
}

static QQuickItem *libraryApp(QObject *root, const QString &package)
{
    for (auto *item : libraryApps(root))
        if (item->property("appPackage").toString() == package) return item;
    return nullptr;
}

static void coverItemsNamed(QQuickItem *parent, const QString &name, QList<QQuickItem *> *items)
{
    for (QQuickItem *child : parent->childItems()) {
        if (child->objectName() == name) items->append(child);
        coverItemsNamed(child, name, items);
    }
}

static bool containsText(QObject *parent, const QString &text)
{
    if (parent->property("text").isValid() && parent->property("text").toString() == text)
        return true;
    for (QObject *child : parent->children())
        if (containsText(child, text)) return true;
    return false;
}

static bool checkDetailedLog(QObject *root, FakeProbe &probe, QQuickView &view, bool switchOnly = false)
{
    auto *hold = root->findChild<QQuickItem *>(QStringLiteral("holdDetailedLog"));
    auto *save = root->findChild<QQuickItem *>(QStringLiteral("saveLog"));
    auto *send = root->findChild<QQuickItem *>(QStringLiteral("reportToYandex"));
    auto *menu = root->findChild<QQuickItem *>(QStringLiteral("logActionsMenu"));
    auto *logButton = root->findChild<QQuickItem *>(QStringLiteral("openLogSection"));
    auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
    auto *splitView = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
    auto *libraryPane = root->findChild<QQuickItem *>(QStringLiteral("libraryPane"));
    if (!hold || !save || !send || !menu || !logButton || !launcher || !splitView || !libraryPane ||
        root->findChild<QObject *>(QStringLiteral("toggleDetailedLog")) ||
        root->findChild<QObject *>(QStringLiteral("logContent")) ||
        root->findChild<QObject *>(QStringLiteral("logSearch")) ||
        root->findChild<QObject *>(QStringLiteral("coreLogText")) ||
        root->findChild<QObject *>(QStringLiteral("mainPulleyMenu")) ||
        root->findChild<QObject *>(QStringLiteral("clearLogFolder"))) {
        std::fprintf(stderr, "Log controls are unavailable or obsolete controls are present\n");
        return false;
    }
    if (probe.detailedLogEnabled()) probe.setDetailedLogEnabled(false);
    if (!launcher->setProperty("section", 1)) return false;
    QTest::qWait(500);
    auto *settings = launcher->property("settingsPage").value<QQuickItem *>();
    auto *enableLog = settings ? settings->findChild<QQuickItem *>(QStringLiteral("enableDetailedLog")) : nullptr;
    if (!settings || !enableLog || containsText(settings, QStringLiteral("Log")) ||
        enableLog->property("checked").toBool() ||
        !enableLog->property("description").toString().contains(QStringLiteral("passwords")) ||
        !enableLog->property("description").toString().contains(QStringLiteral("other apps in the organization")) ||
        !enableLog->property("description").toString().contains(QStringLiteral("Turning logging off clears")) ||
        logButton->isVisible() || enableLog->parentItem()->objectName() != QStringLiteral("settingsContent")) {
        std::fprintf(stderr, "Log switch or warning invalid: settings=%d switch=%d visible=%d checked=%d logButton=%d section=%d count=%d parent=%s description=%s\n",
                     settings != nullptr, enableLog != nullptr, enableLog && enableLog->isVisible(),
                     enableLog && enableLog->property("checked").toBool(), logButton->isVisible(),
                     launcher->property("section").toInt(), splitView->property("count").toInt(),
                     enableLog && enableLog->parentItem() ? qPrintable(enableLog->parentItem()->objectName()) : "",
                     enableLog ? qPrintable(enableLog->property("description").toString()) : "");
        return false;
    }
    const int initialSection = launcher->property("section").toInt();
    QQmlExpression depth(qmlContext(root), root, QStringLiteral("pageStack.depth"));
    const int initialDepth = depth.evaluate().toInt();
    if (depth.hasError()) {
        std::fprintf(stderr, "Cannot read page stack depth: %s\n", qPrintable(depth.error().toString()));
        return false;
    }
    view.resize(2400, 854);
    launcher->setSize(QSizeF(2400, 854));
    QTest::qWait(100);
    if (!click(enableLog) || !probe.detailedLogEnabled() ||
        !enableLog->property("checked").toBool() ||
        root->findChild<QObject *>(QStringLiteral("detailedLogDialog")) ||
        splitView->property("count").toInt() != 1 ||
        depth.evaluate().toInt() != initialDepth) {
        std::fprintf(stderr, "Log switch did not enable logging directly in landscape\n");
        return false;
    }
    view.resize(480, 854);
    launcher->setSize(QSizeF(480, 854));
    QTest::qWait(100);
    if (!click(enableLog) || probe.detailedLogEnabled() ||
        enableLog->property("checked").toBool() ||
        !click(enableLog) || !probe.detailedLogEnabled() ||
        !enableLog->property("checked").toBool()) {
        std::fprintf(stderr, "Log switch did not toggle logging in portrait\n");
        return false;
    }
    QTest::qWait(500);
    if (splitView->property("count").toInt() != 1 ||
        launcher->property("section").toInt() != initialSection ||
        root->findChild<QObject *>(QStringLiteral("detailedLogDialog"))) {
        std::fprintf(stderr, "Settings state changed unexpectedly after toggling\n");
        return false;
    }
    if (switchOnly) return true;
    if (!launcher->setProperty("section", 0)) return false;
    QTest::qWait(500);
    if (!logButton->isVisible() || !click(logButton)) {
        std::fprintf(stderr, "Journal button unavailable after returning to library\n");
        return false;
    }
    QTest::qWait(500);
    if (!menu->property("opened").toBool()) {
        std::fprintf(stderr, "Enabled journal button did not open its dropdown\n");
        return false;
    }
    QCoreApplication::processEvents();
    QList<QQuickItem *> items;
    for (auto *item : hold->parentItem()->childItems()) {
        if (item->isVisible() && item->metaObject()->indexOfMethod("clicked()") >= 0)
            items.append(item);
    }
    if (launcher->property("section").toInt() != 0 ||
        !save->isVisible() || !send->isVisible() ||
        items.size() != 3 || containsText(menu, QStringLiteral("Disable and clear logs")) ||
        !hold->isVisible() || items.indexOf(hold) != 0 ||
        items.indexOf(send) <= items.indexOf(hold) || items.indexOf(save) <= items.indexOf(send)) {
        std::fprintf(stderr, "Enabled journal dropdown or order is incorrect (visible entries: %d; hold=%d send=%d save=%d)\n",
                     items.size(), items.indexOf(hold), items.indexOf(send), items.indexOf(save));
        return false;
    }
    auto *message = root->findChild<QObject *>(QStringLiteral("logActionMessage"));
    auto *banner = root->findChild<QObject *>(QStringLiteral("coverActionBanner"));
    if (!message || !banner || save->isEnabled() || !send->isEnabled() ||
        probe.saveLogCount != 0 || !message->property("text").toString().isEmpty()) {
        std::fprintf(stderr, "Initial log actions state incorrect\n");
        return false;
    }
    probe.setCoreLog(QStringLiteral("Manager first line\nStandalone second line\n"));
    if (!QMetaObject::invokeMethod(hold, "clicked") || !probe.detailedLogPaused() ||
        hold->property("text").toString() != QStringLiteral("Resume logs") ||
        !QMetaObject::invokeMethod(hold, "clicked") || probe.detailedLogPaused()) {
        std::fprintf(stderr, "Log pause/resume failed\n");
        return false;
    }
    if (root->findChild<QObject *>(QStringLiteral("coreLogText")) ||
        root->findChild<QObject *>(QStringLiteral("logSearch")) ||
        !save->isEnabled() || !QMetaObject::invokeMethod(save, "clicked") ||
        probe.saveLogCount != 1 || !message->property("text").toString().isEmpty() ||
        message->property("visible").toBool() ||
        banner->property("previewBody").toString() != probe.saveLogResult ||
        !send->isEnabled() || probe.saveLogCount != 1) {
        std::fprintf(stderr, "Log viewing controls or save action incorrect (save=%d; calls=%d; message=%s)\n",
                     save->isEnabled(), probe.saveLogCount,
                     qPrintable(message->property("text").toString()));
        return false;
    }
    view.resize(854, 480);
    QCoreApplication::processEvents();
    if (root->findChild<QObject *>(QStringLiteral("logSearch")) ||
        root->findChild<QObject *>(QStringLiteral("coreLogText"))) {
        std::fprintf(stderr, "Journal viewing controls remained after rotation\n");
        return false;
    }
    view.resize(480, 854);
    launcher->setSize(QSizeF(480, 854));
    QCoreApplication::processEvents();
    QMetaObject::invokeMethod(menu, "close");
    QTest::qWait(300);
    if (!launcher->setProperty("section", 1)) return false;
    QTest::qWait(500);
    settings = launcher->property("settingsPage").value<QQuickItem *>();
    enableLog = settings ? settings->findChild<QQuickItem *>(QStringLiteral("enableDetailedLog")) : nullptr;
    if (!enableLog || !enableLog->property("checked").toBool() || probe.coreLog().isEmpty() ||
        !click(enableLog) || probe.detailedLogEnabled() || enableLog->property("checked").toBool() ||
        !probe.coreLog().isEmpty()) {
        std::fprintf(stderr, "Settings switch did not disable and clear logs\n");
        return false;
    }
    if (!launcher->setProperty("section", 0)) return false;
    QTest::qWait(500);
    return !logButton->isVisible() && !menu->property("opened").toBool() &&
           launcher->property("section").toInt() == 0;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    qmlRegisterType<SideMouseButtons>("AndroidCompatibilityLayer.Navigation", 1, 0, "SideMouseButtons");
    qmlRegisterType<FakeSurface>("AndroidCompatibilityLayer.Preview", 1, 0, "PreviewSurface");
    qmlRegisterType<PreviewSceneComposition>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneComposition");
    qmlRegisterType<PreviewSceneClipMask>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneClipMask");
    qmlRegisterType<PreviewSceneTransform>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneMatrixTransform");
    qmlRegisterType<FakeAuthSurface>("AndroidCompatibilityLayer.MicroG", 1, 0, "SharedMicrogAuthSurface");
    if (argc != 2 && !(argc == 3 && (QByteArray(argv[2]) == "--library-alphabet-only" ||
                                     QByteArray(argv[2]) == "--library-insertion-only" ||
                                     QByteArray(argv[2]) == "--appbar-layout-only" ||
                                     QByteArray(argv[2]) == "--apk-import-animation-only" ||
                                     QByteArray(argv[2]) == "--download-card-only" ||
                                     QByteArray(argv[2]) == "--mouse-buttons-only" ||
                                     QByteArray(argv[2]) == "--projects-only" ||
                                     QByteArray(argv[2]) == "--library-icon-only" ||
                                     QByteArray(argv[2]) == "--permissions-only" ||
                                     QByteArray(argv[2]) == "--standalone-status-only" ||
                                     QByteArray(argv[2]) == "--rpm-build-card-only" ||
                                     QByteArray(argv[2]) == "--microg-download-status-only" ||
                                     QByteArray(argv[2]) == "--rpm-menu-only" ||
                                     QByteArray(argv[2]) == "--gesture-setting-only" ||
                                     QByteArray(argv[2]) == "--detailed-log-only" ||
                                     QByteArray(argv[2]) == "--microg-accounts-only" ||
                                     QByteArray(argv[2]) == "--auto-rpm-only" ||
                                     QByteArray(argv[2]) == "--launch-install-only" ||
                                     QByteArray(argv[2]) == "--load-only" ||
                                     QByteArray(argv[2]) == "--log-switch-only" ||
                                     QByteArray(argv[2]) == "--cover-only" ||
                                     QByteArray(argv[2]) == "--microg-only" ||
                                     QByteArray(argv[2]) == "--microg-settings-back-only" ||
                                     QByteArray(argv[2]) == "--store-only" ||
                                     QByteArray(argv[2]) == "--catalog-only" ||
                                     QByteArray(argv[2]) == "--file-picker-only" ||
                                     QByteArray(argv[2]) == "--android-ui-only" ||
                                     QByteArray(argv[2]) == "--manager-about-only" ||
                                     QByteArray(argv[2]) == "--translation-only"))) return 2;
    QTranslator translator;
    if (argc == 3 && QByteArray(argv[2]) == "--translation-only" &&
        (!translator.load(QString::fromLocal8Bit(qgetenv("ANDROID_COMPATIBILITY_LAYER_TRANSLATION_QM"))) ||
         !app.installTranslator(&translator))) return 1;
    FakeProbe probe;
    FakeMicrog microg;
    FakeMicrog store;
    FakeAuth auth;
    QTemporaryDir accountFixture;
    if (argc == 2 || (argc == 3 && (QByteArray(argv[2]) == "--microg-only" ||
                                    QByteArray(argv[2]) == "--microg-accounts-only"))) {
        QImage photo(24, 24, QImage::Format_ARGB32);
        photo.fill(Qt::blue);
        const QString path = QDir(accountFixture.path()).filePath(QStringLiteral("avatar.png"));
        if (!accountFixture.isValid() || !photo.save(path)) return 1;
        probe.setAccountPhoto(QUrl::fromLocalFile(path));
        probe.setMicrogAccounts({QStringLiteral("alice@example.com"), QStringLiteral("bob@example.com")});
    }
    {
        QQuickView view;
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.engine()->addImageProvider(QStringLiteral("library-aurora"), new FakeLibraryIconProvider);
        view.rootContext()->setContextProperty(QStringLiteral("probe"), &probe);
        view.rootContext()->setContextProperty(QStringLiteral("microgPreview"), &microg);
        view.rootContext()->setContextProperty(QStringLiteral("storePreview"), &store);
        view.rootContext()->setContextProperty(QStringLiteral("sharedMicrogAuth"), &auth);
        view.resize(480, 854);
        view.setSource(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
        if (view.status() != QQuickView::Ready) {
            for (const QQmlError &error : view.errors())
                std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
            return 1;
        }
        QTest::qWait(100);

        QObject *root = view.rootObject();
        if (argc == 3 && QByteArray(argv[2]) == "--load-only")
            return root && root->findChild<QObject *>(QStringLiteral("launcherPage")) ? 0 : 1;
        if (argc == 3 && QByteArray(argv[2]) == "--microg-accounts-only") {
            probe.setVisible(false);
            probe.setGoogleServicesProvider(QStringLiteral("microg"));
            auto *page = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            if (!page || !page->setProperty("section", 1)) return 1;
            QTest::qWait(900);
            const auto items = microgAccountItems(root);
            QList<QQuickItem *> names, emails, photos, icons, avatars;
            for (QQuickItem *item : items) {
                names.append(item->findChild<QQuickItem *>(QStringLiteral("microgAccountName")));
                emails.append(item->findChild<QQuickItem *>(QStringLiteral("microgAccountEmail")));
                photos.append(item->findChild<QQuickItem *>(QStringLiteral("microgAccountPhoto")));
                icons.append(item->findChild<QQuickItem *>(QStringLiteral("microgAccountFallbackIcon")));
                avatars.append(item->findChild<QQuickItem *>(QStringLiteral("microgAccountAvatar")));
            }
            if (items.size() != 2 || names.size() != 2 || emails.size() != 2 ||
                photos.size() != 2 || icons.size() != 2 || !names.at(0) || !names.at(1) ||
                !emails.at(0) || !emails.at(1) || !photos.at(0) || !icons.at(0) || !icons.at(1) ||
                !avatars.at(0) || !avatars.at(1) ||
                names.at(0)->property("text").toString() != QStringLiteral("Alice Example") ||
                names.at(1)->property("text").toString() != QStringLiteral("Google account") ||
                emails.at(0)->property("text").toString() != QStringLiteral("alice@example.com") ||
                emails.at(1)->property("text").toString() != QStringLiteral("bob@example.com") ||
                photos.at(0)->property("status").toInt() != 1 ||
                avatars.at(0)->property("usingFallback").toBool() ||
                !avatars.at(1)->property("usingFallback").toBool() || icons.at(1)->property("source").toUrl() !=
                    QUrl(QStringLiteral("image://theme/icon-l-user-light"))) {
                std::fprintf(stderr, "microG profile fixture: items=%d names=%d emails=%d photos=%d icons=%d\n",
                             items.size(), names.size(), emails.size(), photos.size(), icons.size());
                std::fprintf(stderr, "section=%d settings=%d microg=%d profiles=%d refreshes=%d\n",
                             page->property("section").toInt(),
                             root->findChild<QObject *>(QStringLiteral("settingsPage")) != nullptr,
                             root->findChild<QObject *>(QStringLiteral("microgSection")) != nullptr,
                             probe.microgAccountProfiles().size(), probe.microgAccountsRefreshCount);
                QObject *repeater = root->findChild<QObject *>(QStringLiteral("microgAccountsRepeater"));
                std::fprintf(stderr, "repeater=%d count=%d\n", repeater != nullptr,
                             repeater ? repeater->property("count").toInt() : -1);
                if (names.size() == 2 && emails.size() == 2 && photos.size() == 2 && icons.size() == 2 &&
                    names.at(0) && names.at(1) && emails.at(0) && emails.at(1) && photos.at(0) &&
                    icons.at(0) && icons.at(1)) {
                    std::fprintf(stderr, "names=%s,%s emails=%s,%s photoStatus=%d iconsVisible=%d,%d icon=%s\n",
                                 qPrintable(names.at(0)->property("text").toString()),
                                 qPrintable(names.at(1)->property("text").toString()),
                                 qPrintable(emails.at(0)->property("text").toString()),
                                 qPrintable(emails.at(1)->property("text").toString()),
                                 photos.at(0)->property("status").toInt(), icons.at(0)->isVisible(),
                                 icons.at(1)->isVisible(), qPrintable(icons.at(1)->property("source").toString()));
                }
                return 1;
            }
            auto *settings = root->findChild<QQuickItem *>(QStringLiteral("googleServicesSettings"));
            if (!settings) return 1;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                page->setSize(size);
                view.resize(size);
                settings->setWidth(size.width());
                QTest::qWait(100);
                QQuickItem *avatar = items.at(0)->findChild<QQuickItem *>(QStringLiteral("microgAccountAvatar"));
                if (!avatar || names.at(0)->x() < avatar->x() + avatar->width() ||
                    emails.at(0)->x() < avatar->x() + avatar->width() || names.at(0)->width() <= 0 ||
                    names.at(0)->y() + names.at(0)->height() > emails.at(0)->y() + 0.1 ||
                    emails.at(0)->y() + emails.at(0)->height() > items.at(0)->height() + 0.1) {
                    std::fprintf(stderr, "microG account layout %dx%d: height=%.1f avatar=%.1f/%.1f name=%.1f/%.1f/%.1f/%.1f email=%.1f/%.1f/%.1f/%.1f\n",
                                 size.width(), size.height(), items.at(0)->height(),
                                 avatar ? avatar->x() : -1.0, avatar ? avatar->width() : -1.0,
                                 names.at(0)->x(), names.at(0)->y(), names.at(0)->width(), names.at(0)->height(),
                                 emails.at(0)->x(), emails.at(0)->y(), emails.at(0)->width(), emails.at(0)->height());
                    return 1;
                }
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--mouse-buttons-only") {
            probe.setVisible(false);
            auto *card = libraryApp(root, QStringLiteral("org.example.other"));
            auto *menu = root->findChild<QObject *>(QStringLiteral("libraryAppActionsMenu"));
            auto *touch = card ? card->findChild<QQuickItem *>(QStringLiteral("libraryAppTouchArea")) : nullptr;
            if (!card || !menu || !touch) {
                std::fprintf(stderr, "Mouse fixture missing: card=%d menu=%d touch=%d\n",
                             bool(card), bool(menu), bool(touch));
                return 1;
            }
            card->setParentItem(view.contentItem());
            card->setPosition(QPointF(0, 0));
            const QPoint point = touch->mapToScene(QPointF(touch->width() / 2, touch->height() / 2)).toPoint();
            QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, point);
            QTest::qWait(250);
            if (!menu->property("active").toBool() || !probe.openedPackage.isEmpty() ||
                !probe.rpmAction.isEmpty() || !QMetaObject::invokeMethod(menu, "close")) {
                std::fprintf(stderr, "Right click did not open the app menu safely\n");
                return 1;
            }
            QTest::qWait(250);
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, point);
            QTest::qWait(1200);
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, point);
            QTest::qWait(250);
            if (!menu->property("active").toBool() || !probe.openedPackage.isEmpty() ||
                !probe.rpmAction.isEmpty() || !QMetaObject::invokeMethod(menu, "close")) {
                std::fprintf(stderr, "Left hold did not open the app menu safely\n");
                return 1;
            }
            QTest::qWait(250);
            probe.standaloneStatusState = 2;
            if (!QMetaObject::invokeMethod(card, "refreshStandaloneState")) return 1;
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, point);
            if (probe.openedPackage != QStringLiteral("org.example.other")) {
                std::fprintf(stderr, "Left click did not launch the app\n");
                return 1;
            }
            card->setVisible(false);
            probe.setCatalogResults(1, QString());
            probe.setPlayStoreBusy(true);
            probe.setPlayStoreDownload(QStringLiteral("org.example.catalog"), 25);
            QCoreApplication::processEvents();
            auto *download = root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"));
            if (!download) {
                std::fprintf(stderr, "Download card fixture missing\n");
                return 1;
            }
            auto *downloadTouch = download->findChild<QQuickItem *>(QStringLiteral("libraryAppTouchArea"));
            if (!downloadTouch) return 1;
            download->setParentItem(view.contentItem());
            download->setPosition(QPointF(0, 0));
            const QPoint downloadPoint = downloadTouch->mapToScene(
                QPointF(downloadTouch->width() / 2, downloadTouch->height() / 2)).toPoint();
            QTest::mouseClick(&view, Qt::RightButton, Qt::NoModifier, downloadPoint);
            QTest::qWait(250);
            if (!menu->property("active").toBool() || probe.playStoreDownloadPaused() ||
                !QMetaObject::invokeMethod(menu, "close")) {
                std::fprintf(stderr, "Right click did not open the download menu safely\n");
                return 1;
            }
            QTest::qWait(250);
            QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, downloadPoint);
            if (!probe.playStoreDownloadPaused()) {
                std::fprintf(stderr, "Left click did not pause the download\n");
                return 1;
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--apk-import-animation-only") {
            probe.setVisible(false);
            probe.setAutoInstallRpm(false);
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            auto *animation = root->findChild<QQuickItem *>(QStringLiteral("apkImportAnimation"));
            auto *flight = root->findChild<QQuickItem *>(QStringLiteral("libraryArrivalFlight"));
            auto *bar = root->findChild<QQuickItem *>(QStringLiteral("managerAppBar"));
            auto *apkButton = root->findChild<QQuickItem *>(QStringLiteral("installApk"));
            auto *plus = animation ? animation->findChild<QObject *>(QStringLiteral("apkImportPlus")) : nullptr;
            auto *grid = animation ? animation->findChild<QObject *>(QStringLiteral("apkImportGrid")) : nullptr;
            auto *transformation = animation ? animation->findChild<QObject *>(QStringLiteral("apkImportTransformation")) : nullptr;
            auto *imports = root->findChild<QObject *>(QStringLiteral("libraryImportRepeater"));
            auto *split = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
            if (!launcher || !animation || !plus || !grid || !transformation ||
                flight || !bar || !apkButton || !split || imports ||
                animation->parentItem() != bar->parentItem() || animation->z() <= bar->z() ||
                !QMetaObject::invokeMethod(launcher, "openApkPicker")) return 1;
            if (plus->property("source").toUrl().toString() != QStringLiteral("image://theme/icon-m-add")) return 1;
            const QString package = QStringLiteral("org.example.arrival");
            QTest::qWait(500);
            if (split->property("count").toInt() != 2) return 1;
            launcher->setProperty("localApkImport", true);
            launcher->setProperty("importAnimationPhase", QStringLiteral("loading"));
            probe.setBusy(true);
            emit probe.libraryImportCommitting(package);
            if (probe.heldAutomaticRpm != package || !probe.releasedAutomaticRpm.isEmpty()) return 1;
            probe.addApp(package, QStringLiteral("Near end"));
            emit probe.libraryAppAddedNotice(package);
            probe.setBusy(false);
            QTest::qWait(250);
            QQuickItem *card = libraryApp(root, package);
            if (card || root->property("localImportDeferredPackage").toString() != package ||
                launcher->property("importAnimationPhase").toString() != QStringLiteral("loading")) {
                std::fprintf(stderr, "New card appeared before the picker closed\n");
                return 1;
            }
            QQmlExpression closePicker(qmlContext(launcher), launcher,
                                       QStringLiteral("managerSplitView.pop(libraryPane, Aurora.SplitView.Animated)"));
            closePicker.evaluate();
            if (closePicker.hasError()) return 1;
            QTest::qWait(500);
            if (!animation->isVisible() ||
                !transformation->property("running").toBool() ||
                launcher->property("importAnimationPhase").toString() != QStringLiteral("loading")) {
                std::fprintf(stderr, "AppBar animation was not visible after closing the picker\n");
                return 1;
            }
            QQmlExpression iconAligned(qmlContext(launcher), launcher, QStringLiteral(
                "Math.abs(importIconSlot.x - apkButton.icon.mapToItem(libraryPane, 0, 0).x) < 1 && "
                "importIconSlot.width > 0 && Math.abs(importIconSlot.width - apkButton.icon.width) < 1"));
            for (const QSize size : {QSize(854, 480), QSize(480, 854)}) {
                view.resize(size);
                launcher->setSize(size);
                QTest::qWait(100);
                if (!iconAligned.evaluate().toBool() || iconAligned.hasError() ||
                    launcher->property("importAnimationPhase").toString() != QStringLiteral("loading")) {
                    std::fprintf(stderr, "Import animation did not track the AppBar at %dx%d\n",
                                 size.width(), size.height());
                    return 1;
                }
            }
            QTest::qWait(2200);
            if (libraryApp(root, package) ||
                launcher->property("importAnimationPhase").toString() != QStringLiteral("loading") ||
                probe.heldAutomaticRpm != package || !probe.releasedAutomaticRpm.isEmpty()) {
                std::fprintf(stderr, "APK card arrived before RPM preparation finished\n");
                return 1;
            }
            emit probe.automaticRpmPrepared(QStringLiteral("org.example.other"), true);
            if (launcher->property("importAnimationPhase").toString() != QStringLiteral("loading") ||
                probe.heldAutomaticRpm != package) return 1;
            emit probe.automaticRpmPrepared(package, true);
            for (int i = 0; i < 40 && !libraryApp(root, package); ++i) QTest::qWait(50);
            card = libraryApp(root, package);
            if (!card || card->opacity() != 1 ||
                !root->property("localImportDeferredPackage").toString().isEmpty() ||
                !probe.heldAutomaticRpm.isEmpty() || probe.releasedAutomaticRpm != package ||
                probe.automaticRpmReleaseCount != 1 || probe.automaticRpmInstallCount != 0 ||
                launcher->property("importAnimationPhase").toString() != QStringLiteral("idle"))
                return 1;
            const QString failedPackage = QStringLiteral("org.example.rpmfailure");
            launcher->setProperty("localApkImport", true);
            launcher->setProperty("importAnimationPhase", QStringLiteral("loading"));
            probe.setBusy(true);
            emit probe.libraryImportCommitting(failedPackage);
            probe.addApp(failedPackage, QStringLiteral("Failed RPM"));
            emit probe.libraryAppAddedNotice(failedPackage);
            probe.setBusy(false);
            emit probe.automaticRpmPrepared(failedPackage, false);
            if (launcher->property("importAnimationPhase").toString() != QStringLiteral("idle") ||
                !root->property("localImportDeferredPackage").toString().isEmpty() ||
                !probe.heldAutomaticRpm.isEmpty() ||
                probe.discardedAutomaticRpm != failedPackage || probe.releasedAutomaticRpm != package ||
                probe.automaticRpmReleaseCount != 1) {
                std::fprintf(stderr, "Failed RPM preparation left the APK arrival waiting\n");
                return 1;
            }
            const QString automaticPackage = QStringLiteral("org.example.autoinstall");
            probe.setAutoInstallRpm(true);
            launcher->setProperty("localApkImport", true);
            launcher->setProperty("importAnimationPhase", QStringLiteral("loading"));
            probe.setBusy(true);
            emit probe.libraryImportCommitting(automaticPackage);
            probe.addApp(automaticPackage, QStringLiteral("Automatic RPM"));
            emit probe.libraryAppAddedNotice(automaticPackage);
            probe.setBusy(false);
            emit probe.automaticRpmPrepared(automaticPackage, true);
            if (launcher->property("importAnimationPhase").toString() != QStringLiteral("idle") ||
                !root->property("localImportDeferredPackage").toString().isEmpty() ||
                !probe.heldAutomaticRpm.isEmpty() ||
                probe.releasedAutomaticRpm != automaticPackage || probe.automaticRpmReleaseCount != 2 ||
                probe.automaticRpmInstallCount != 1) {
                std::fprintf(stderr, "Automatic RPM installation waited for the card flight\n");
                return 1;
            }
            const QString toggledPackage = QStringLiteral("org.example.rpmtoggle");
            probe.setAutoInstallRpm(false);
            launcher->setProperty("localApkImport", true);
            launcher->setProperty("importAnimationPhase", QStringLiteral("loading"));
            probe.setBusy(true);
            emit probe.libraryImportCommitting(toggledPackage);
            probe.addApp(toggledPackage, QStringLiteral("Toggled RPM"));
            emit probe.libraryAppAddedNotice(toggledPackage);
            probe.setBusy(false);
            probe.setAutoInstallRpm(true);
            emit probe.automaticRpmPrepared(toggledPackage, true);
            if (launcher->property("importAnimationPhase").toString() != QStringLiteral("idle") ||
                !probe.heldAutomaticRpm.isEmpty() ||
                probe.releasedAutomaticRpm != toggledPackage || probe.automaticRpmReleaseCount != 3 ||
                probe.automaticRpmInstallCount != 2) {
                std::fprintf(stderr, "Enabling automatic installation did not release a ready RPM\n");
                return 1;
            }
            launcher->setProperty("localApkImport", true);
            launcher->setProperty("importAnimationPhase", QStringLiteral("loading"));
            probe.setBusy(true);
            if (!apkButton->isEnabled() ||
                (apkButton->property("text").toString() != QStringLiteral("Stop import") &&
                 apkButton->property("context").toString() != QStringLiteral("Stop import")) ||
                !QMetaObject::invokeMethod(launcher, "openApkPicker") ||
                probe.localImportCancelCount != 1 || !probe.canceledLocalImport.isEmpty() ||
                apkButton->isEnabled()) return 1;
            probe.setBusy(false);
            if (launcher->property("importAnimationPhase").toString() != QStringLiteral("idle"))
                return 1;
            const QString canceledPackage = QStringLiteral("org.example.cancel");
            launcher->setProperty("localApkImport", true);
            launcher->setProperty("importAnimationPhase", QStringLiteral("loading"));
            emit probe.libraryImportCommitting(canceledPackage);
            if (!QMetaObject::invokeMethod(launcher, "openApkPicker") ||
                probe.localImportCancelCount != 2 || probe.canceledLocalImport != canceledPackage)
                return 1;
            emit probe.automaticRpmPrepared(canceledPackage, false);
            if (launcher->property("importAnimationPhase").toString() != QStringLiteral("idle") ||
                !probe.heldAutomaticRpm.isEmpty() || probe.discardedAutomaticRpm != canceledPackage ||
                probe.automaticRpmInstallCount != 2) return 1;
            launcher->setProperty("localApkImport", true);
            launcher->setProperty("importAnimationPhase", QStringLiteral("loading"));
            emit probe.libraryImportCommitting(package);
            if (probe.heldAutomaticRpm != package ||
                !root->property("localImportDeferredPackage").toString().isEmpty() ||
                !libraryApp(root, package)) return 1;
            if (!QMetaObject::invokeMethod(launcher, "openApkPicker") ||
                probe.canceledLocalImport != package) return 1;
            emit probe.automaticRpmPrepared(package, false);
            if (launcher->property("importAnimationPhase").toString() != QStringLiteral("idle") ||
                !libraryApp(root, package)) return 1;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--appbar-layout-only") {
            probe.setVisible(false);
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            auto *bar = root->findChild<QQuickItem *>(QStringLiteral("managerAppBar"));
            auto *store = root->findChild<QQuickItem *>(QStringLiteral("openOfficialStore"));
            auto *updates = root->findChild<QQuickItem *>(QStringLiteral("checkPlayStoreUpdates"));
            auto *updatesBadge = root->findChild<QQuickItem *>(QStringLiteral("checkPlayStoreUpdatesBadge"));
            auto *apk = root->findChild<QQuickItem *>(QStringLiteral("installApk"));
            auto *log = root->findChild<QQuickItem *>(QStringLiteral("openLogSection"));
            auto *settings = root->findChild<QQuickItem *>(QStringLiteral("openSettingsSection"));
            if (!launcher || !bar || !store || !updates || !updatesBadge || !apk || !log || !settings ||
                updatesBadge->isVisible()) return 1;
            probe.setPlayStoreUpdates({{QStringLiteral("org.example.update"), 2}});
            if (!updatesBadge->isVisible()) return 1;
            probe.setPlayStoreUpdatesBusy(true);
            if (updatesBadge->isVisible()) return 1;
            probe.setPlayStoreUpdatesBusy(false);
            if (!updatesBadge->isVisible()) return 1;
            QQmlExpression iconRight(qmlContext(updates), updates,
                QStringLiteral("icon.mapToItem(checkUpdatesButton, icon.width, 0).x"));
            QQmlExpression iconTop(qmlContext(updates), updates,
                QStringLiteral("icon.mapToItem(checkUpdatesButton, icon.width, 0).y"));
            for (bool logging : {false, true}) {
                probe.setDetailedLogEnabled(logging);
                QCoreApplication::processEvents();
                const int navigation = int(bar->property("navigationLabelsWidth").toReal());
                const int all = int(bar->property("allLabelsWidth").toReal());
                if (navigation <= 0 || all <= navigation) return 1;
                for (int width : {navigation - 1, navigation + 2, all - 1, all + 2}) {
                    for (int height : {480, 854}) {
                        view.resize(width, height);
                        launcher->setSize(QSizeF(width, height));
                        QTest::qWait(50);
                        const QPointF badge = updatesBadge->mapToItem(updates, QPointF());
                        if (!updatesBadge->isVisible() || updatesBadge->width() <= 0 ||
                            qAbs(badge.x() + updatesBadge->width() - iconRight.evaluate().toReal()) > 1 ||
                            qAbs(badge.y() - iconTop.evaluate().toReal()) > 1 ||
                            iconRight.hasError() || iconTop.hasError()) {
                            std::fprintf(stderr, "Update badge misplaced at %dx%d\n", width, height);
                            return 1;
                        }
                        const bool showNavigation = width >= bar->property("navigationLabelsWidth").toReal();
                        const bool showAll = width >= bar->property("allLabelsWidth").toReal();
                        qreal right = 0;
                        for (QQuickItem *button : {store, updates, apk, log, settings}) {
                            if (button == log && !logging) continue;
                            const bool showLabel = button == log || button == settings ? showNavigation : showAll;
                            const bool hasText = !button->property("text").toString().isEmpty();
                            const bool hasContext = !button->property("context").toString().isEmpty();
                            const qreal left = button->mapToItem(bar, QPointF()).x();
                            if (hasText != showLabel || hasContext == showLabel ||
                                !fitsHorizontally(button, bar) || left + 1 < right) {
                                std::fprintf(stderr, "AppBar layout failed: width=%d height=%d logging=%d button=%s\n",
                                             width, height, logging, qPrintable(button->objectName()));
                                return 1;
                            }
                            right = left + button->width();
                        }
                    }
                }
                QQuickItem *heading = nullptr;
                for (QQuickItem *item : bar->findChildren<QQuickItem *>()) {
                    if (item->property("text").toString() == bar->property("headerText").toString()) {
                        heading = item;
                        break;
                    }
                }
                if (!heading || !heading->isVisible() || heading->width() <= 0) return 1;
                const qreal wideHeadingWidth = heading->width();
                const int tightWidth = int(2 * bar->property("iconButtonWidth").toReal());
                view.resize(tightWidth, 854);
                launcher->setSize(QSizeF(tightWidth, 854));
                QTest::qWait(100);
                if (!heading->isVisible() || heading->width() <= 0 ||
                    heading->width() >= wideHeadingWidth) {
                    std::fprintf(stderr, "AppBar heading disappeared or did not shrink at width=%d\n", tightWidth);
                    return 1;
                }
            }
            probe.setPlayStoreUpdates({});
            if (updatesBadge->isVisible()) return 1;
            probe.setPlayStoreUpdatesAllCurrent(true);
            if (!updatesBadge->isVisible() ||
                updatesBadge->property("color").value<QColor>() != QColor(QStringLiteral("#32c76c"))) return 1;
            probe.setPlayStoreUpdatesBusy(true);
            if (updatesBadge->isVisible()) return 1;
            probe.setPlayStoreUpdatesBusy(false);
            if (!updatesBadge->isVisible()) return 1;
            probe.setPlayStoreUpdates({{QStringLiteral("org.example.update"), 2}});
            if (!updatesBadge->isVisible() ||
                updatesBadge->property("color").value<QColor>() != QColor(QStringLiteral("#ff9f1c"))) return 1;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--library-insertion-only") {
            probe.setVisible(false);
            QStringList qmlErrors;
            QObject warningContext;
            QObject::connect(view.engine(), &QQmlEngine::warnings, &warningContext,
                             [&qmlErrors](const QList<QQmlError> &warnings) {
                for (const QQmlError &warning : warnings)
                    if (warning.toString().contains(QStringLiteral("TypeError")) ||
                        warning.toString().contains(QStringLiteral("ReferenceError")))
                        qmlErrors.append(warning.toString());
            });
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            auto *library = root->findChild<QQuickItem *>(QStringLiteral("libraryPane"));
            if (!launcher || !library) return 1;
            int index = 0;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                launcher->setSize(size);
                QTest::qWait(150);
                auto *existing = libraryApp(root, QStringLiteral("org.example.other"));
                if (!existing) return 1;
                const QPointF oldPosition = existing->mapToItem(library, QPointF());
                const QString package = QStringLiteral("org.example.insert%1").arg(index);
                probe.addApp(package, index++ == 0 ? QStringLiteral("Exampla") : QStringLiteral("Examplb"));
                QTest::qWait(100);
                auto *added = libraryApp(root, package);
                existing = libraryApp(root, QStringLiteral("org.example.other"));
                const QPointF motion = existing
                        ? QPointF(existing->property("motionX").toReal(), existing->property("motionY").toReal())
                        : QPointF();
                if (!qmlErrors.isEmpty() || !added || !existing || added->opacity() <= 0 || added->opacity() >= 1 ||
                    QLineF(QPointF(), motion).length() < 1 ||
                    QLineF(existing->mapToItem(library, QPointF()), oldPosition).length() >=
                            QLineF(QPointF(), motion).length()) {
                    std::fprintf(stderr, "Library insertion did not animate at %dx%d\n",
                                 size.width(), size.height());
                    return 1;
                }
                QTest::qWait(1000);
                if (qAbs(added->opacity() - 1) > 0.01 ||
                    qAbs(existing->property("motionX").toReal()) > 0.01 ||
                    qAbs(existing->property("motionY").toReal()) > 0.01 || !qmlErrors.isEmpty()) return 1;
            }
            auto *existing = libraryApp(root, QStringLiteral("org.example.other"));
            if (!existing) return 1;
            const QPointF oldPosition = existing->mapToItem(library, QPointF());
            const QString package = QStringLiteral("org.example.newgroup");
            probe.addApp(package, QStringLiteral("Beta"));
            QTest::qWait(100);
            auto *added = libraryApp(root, package);
            existing = libraryApp(root, QStringLiteral("org.example.other"));
            if (!qmlErrors.isEmpty() || !added || !existing || added->opacity() <= 0 ||
                added->opacity() >= 1 || qAbs(existing->property("motionY").toReal()) < 1 ||
                QLineF(existing->mapToItem(library, QPointF()), oldPosition).length() >=
                        qAbs(existing->property("motionY").toReal())) {
                std::fprintf(stderr, "Library insertion with a new group did not animate\n");
                return 1;
            }
            QTest::qWait(1000);
            if (qAbs(added->opacity() - 1) > 0.01 ||
                qAbs(existing->property("motionY").toReal()) > 0.01 || !qmlErrors.isEmpty()) return 1;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--library-alphabet-only") {
            probe.setVisible(false);
            probe.addApp(QStringLiteral("org.example.number"), QStringLiteral("1 app"));
            probe.addApp(QStringLiteral("org.example.symbol"), QStringLiteral("! app"));
            probe.addApp(QStringLiteral("org.example.lower"), QString::fromUtf8("тест"));
            QCoreApplication::processEvents();
            auto *number = libraryGroup(root, QStringLiteral("#"));
            auto *symbol = libraryGroup(root, QStringLiteral("&"));
            auto *latin = libraryGroup(root, QStringLiteral("A"));
            auto *cyrillic = libraryGroup(root, QString::fromUtf8("Т"));
            auto *lower = libraryApp(root, QStringLiteral("org.example.lower"));
            if (!number || !symbol || !latin || !cyrillic ||
                !(symbol->y() < number->y() && number->y() < latin->y() && latin->y() < cyrillic->y()) ||
                !lower || !lower->parentItem() || lower->parentItem()->parentItem() != cyrillic) {
                std::fprintf(stderr, "Library groups or ordering are incorrect\n");
                return 1;
            }
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            auto *scroll = root->findChild<QQuickItem *>(QStringLiteral("mainScroll"));
            if (!launcher || !scroll) return 1;
            bool addedBeta = false;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                launcher->setSize(size);
                QTest::qWait(100);
                latin = libraryGroup(root, QStringLiteral("A"));
                auto *heading = latin ? latin->findChild<QQuickItem *>(QStringLiteral("libraryGroupHeading")) : nullptr;
                if (!heading || !click(heading)) return 1;
                QCoreApplication::processEvents();
                QQmlExpression current(qmlContext(root), root, QStringLiteral("pageStack.currentPage"));
                auto *alphabet = launcher->findChild<QQuickItem *>(QStringLiteral("libraryAlphabetOverlay"));
                auto *panel = launcher->findChild<QQuickItem *>(QStringLiteral("libraryAlphabetPanel"));
                auto *alphabetScroll = launcher->findChild<QQuickItem *>(QStringLiteral("libraryAlphabetScroll"));
                auto *dismiss = launcher->findChild<QQuickItem *>(QStringLiteral("dismissLibraryAlphabet"));
                if (current.hasError() || current.evaluate().value<QQuickItem *>() != launcher ||
                    !alphabet || !alphabet->isVisible() || !panel || !fits(panel, launcher) ||
                    panel->property("color").value<QColor>().alpha() != 255 ||
                    !alphabetScroll || !alphabetScroll->clip() || alphabetScroll->height() <= 0 || !dismiss)
                    return 1;
                QTest::qWait(300);
                if (qAbs(alphabet->opacity() - 1) > 0.01 ||
                    qAbs(alphabetScroll->height() - panel->height()) > 1) return 1;
                auto findLetter = [alphabet](const QString &letter) -> QQuickItem * {
                    auto *repeater = alphabet->findChild<QObject *>(QStringLiteral("libraryAlphabetRepeater"));
                    if (!repeater) return nullptr;
                    for (int i = 0; i < repeater->property("count").toInt(); ++i) {
                        QQuickItem *item = nullptr;
                        if (QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, item), Q_ARG(int, i)) &&
                            item && item->property("letter").toString() == letter) return item;
                    }
                    return nullptr;
                };
                auto *first = findLetter(QStringLiteral("A"));
                auto *available = findLetter(QString::fromUtf8("Т"));
                auto *beta = findLetter(QStringLiteral("B"));
                auto *firstText = first ? first->findChild<QQuickItem *>(QStringLiteral("libraryAlphabetLetterText")) : nullptr;
                auto *availableText = available ? available->findChild<QQuickItem *>(QStringLiteral("libraryAlphabetLetterText")) : nullptr;
                if (!first || !firstText || firstText->property("text").toString() != QStringLiteral("A") ||
                    !fits(first, alphabetScroll) || !available || !availableText ||
                    availableText->property("text").toString() != QString::fromUtf8("Т") || !available->isEnabled() ||
                    !beta || beta->isEnabled() != addedBeta ||
                    !fitsHorizontally(available, alphabet)) return 1;
                if (!click(dismiss) || !alphabet->isVisible() ||
                    alphabet->property("opened").toBool() ||
                    current.evaluate().value<QQuickItem *>() != launcher) return 1;
                QTest::qWait(50);
                if (!QMetaObject::invokeMethod(launcher, "openAlphabet")) return 1;
                QTest::qWait(300);
                if (!alphabet->isVisible() || qAbs(alphabet->opacity() - 1) > 0.01 ||
                    !click(dismiss)) return 1;
                QTest::qWait(300);
                if (alphabet->isVisible() || !click(heading) || !alphabet->isVisible()) return 1;
                QTest::qWait(300);
                if (!addedBeta) {
                    probe.addApp(QStringLiteral("org.example.beta"), QStringLiteral("Beta"));
                    QCoreApplication::processEvents();
                    addedBeta = true;
                    beta = findLetter(QStringLiteral("B"));
                    available = findLetter(QString::fromUtf8("Т"));
                    if (!beta || !beta->isEnabled() || !available) return 1;
                }
                auto *alphabetContent = alphabetScroll->property("contentItem").value<QQuickItem *>();
                if (!alphabetContent) return 1;
                const qreal letterY = available->mapToItem(alphabetContent, QPointF()).y();
                const qreal alphabetMax = qMax(qreal(0), alphabetScroll->property("contentHeight").toReal() -
                                                alphabetScroll->height());
                alphabetScroll->setProperty("contentY", qBound(qreal(0), letterY, alphabetMax));
                QCoreApplication::processEvents();
                if (!fits(available, alphabetScroll)) return 1;
                if (!click(available)) return 1;
                QTest::qWait(500);
                cyrillic = libraryGroup(root, QString::fromUtf8("Т"));
                auto *contentItem = scroll->property("contentItem").value<QQuickItem *>();
                if (!cyrillic || !contentItem || alphabet->isVisible() ||
                    current.evaluate().value<QQuickItem *>() != launcher ||
                    current.hasError()) return 1;
                const qreal target = cyrillic->mapToItem(contentItem, QPointF()).y();
                const qreal maxScroll = qMax(qreal(0), scroll->property("contentHeight").toReal() - scroll->height());
                if (qAbs(scroll->property("contentY").toReal() - qBound(qreal(0), target, maxScroll)) > 1)
                    return 1;
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--download-card-only") {
            probe.setVisible(false);
            QObject *imports = root->findChild<QObject *>(QStringLiteral("libraryImportRepeater"));
            QQuickItem *appItem = libraryApp(root, QStringLiteral("org.example.other"));
            if (!appItem || imports || root->findChild<QObject *>(QStringLiteral("playStoreDownloadRepeater"))) {
                std::fprintf(stderr, "Download fixture missing: app=%d imports=%d\n",
                             bool(appItem), bool(imports));
                return 1;
            }
            auto *background = appItem->findChild<QObject *>(QStringLiteral("libraryAppBackground"));
            if (!background) return 1;
            QQmlExpression cardBorder(qmlContext(background), background, QStringLiteral("border.width"));
            if (cardBorder.evaluate().toReal() != 0 || cardBorder.hasError()) return 1;
            QQuickItem *update = appItem ? appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppUpdate")) : nullptr;
            if (!update || probe.updatesCheckCount != 0) {
                std::fprintf(stderr, "Initial update/download state invalid: button=%d checks=%d\n",
                             bool(update), probe.updatesCheckCount);
                return 1;
            }
            appItem->setParentItem(view.contentItem());
            const QString package = probe.apps().first().toMap().value(QStringLiteral("package")).toString();
            probe.setAppResult(package, QStringLiteral("Saved APK not found"));
            if (containsText(appItem, QStringLiteral("Saved APK not found"))) return 1;
            probe.setPlayStoreUpdates({{package, 2}});
            for (int state : {1, 0, 2, 1}) {
                probe.standaloneStatusState = state;
                if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState") ||
                    update->property("visible").toBool() != (state == 2)) {
                    std::fprintf(stderr, "Update visibility invalid: state=%d visible=%d available=%d parent=%d\n",
                                 state, update->property("visible").toBool(),
                                 appItem->property("updateAvailable").toBool(), appItem->isVisible());
                    return 1;
                }
            }
            probe.standaloneStatusState = 2;
            if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState")) return 1;
            auto *updating = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppUpdating"));
            QObject *animation = appItem->findChild<QObject *>(QStringLiteral("libraryAppUpdateAnimation"));
            QQuickItem *updateIcon = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppUpdateAnimationIcon"));
            QQuickItem *updateFill = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppUpdateFill"));
            if (!updating || !animation || !updateIcon || !updateFill ||
                root->findChild<QObject *>(QStringLiteral("playStoreUpdatesStatus")) ||
                updating->property("visible").toBool() ||
                animation->property("running").toBool()) return 1;
            probe.setPlayStoreUpdatingPackage(QStringLiteral("org.example.different"));
            if (updating->property("visible").toBool() || !update->property("visible").toBool() ||
                animation->property("running").toBool()) return 1;
            probe.setPlayStoreUpdatingPackage(QStringLiteral("org.example.other"));
            probe.setPlayStoreBusy(true);
            probe.setPlayStoreDownload(QStringLiteral("org.example.other"), 0);
            if (!updateFill->property("visible").toBool() || updateFill->width() != 0) return 1;
            probe.setPlayStoreDownload(QStringLiteral("org.example.other"), 25);
            QCoreApplication::processEvents();
            if (!updating->property("visible").toBool() || !animation->property("running").toBool() ||
                update->property("visible").toBool() ||
                updateIcon->property("source").toUrl().toString() != QStringLiteral("image://theme/icon-m-sync") ||
                appItem->findChild<QObject *>(QStringLiteral("libraryAppUpdateStatus"))) {
                std::fprintf(stderr, "Update did not replace the status text with an animated icon\n");
                return 1;
            }
            auto *cardTouch = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppTouchArea"));
            auto *infoAction = root->findChild<QQuickItem *>(QStringLiteral("libraryAppInfo"));
            auto *cancelAction = root->findChild<QQuickItem *>(QStringLiteral("libraryAppCancelUpdate"));
            if (!cardTouch || !infoAction || !cancelAction ||
                !QMetaObject::invokeMethod(appItem, "openContextMenu")) return 1;
            QTest::qWait(250);
            if (infoAction->isVisible() || !cancelAction->isVisible() || !cancelAction->isEnabled() ||
                !QMetaObject::invokeMethod(root->findChild<QObject *>(QStringLiteral("libraryAppActionsMenu")),
                                           "close")) return 1;
            QTest::qWait(250);
            if (!click(cardTouch) || !probe.playStoreUpdatePaused() ||
                animation->property("running").toBool() ||
                !click(cardTouch) || probe.playStoreUpdatePaused() ||
                !animation->property("running").toBool() ||
                !selectLibraryAction(root, appItem, QStringLiteral("libraryAppCancelUpdate")) ||
                probe.catalogCancelCount != 1) return 1;
            probe.catalogCancelCount = 0;
            QTest::qWait(250);
            if (!updateFill->property("visible").toBool() ||
                qAbs(updateFill->property("progress").toReal() - 0.25) > 0.001 ||
                qAbs(updateFill->width() - appItem->width() * 0.25) > 1) return 1;
            probe.setPlayStoreDownload(QStringLiteral("org.example.other"), 100);
            QTest::qWait(250);
            if (qAbs(updateFill->width() - appItem->width()) > 1) return 1;
            probe.setPlayStoreDownload(QStringLiteral("org.example.other"), -1);
            if (updateFill->property("visible").toBool()) return 1;
            probe.setPlayStoreUpdates({});
            if (!updating->property("visible").toBool() || !animation->property("running").toBool()) return 1;
            probe.standaloneStatusState = 0;
            if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState") ||
                !updating->property("visible").toBool() || !animation->property("running").toBool()) return 1;
            probe.setPlayStoreUpdatingPackage(QString());
            probe.setPlayStoreDownload(QString(), -1);
            probe.setPlayStoreBusy(false);
            if (updating->property("visible").toBool() || animation->property("running").toBool()) return 1;
            probe.standaloneStatusState = 2;
            if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState")) return 1;
            probe.setPlayStoreUpdates({{package, 2}});
            if (!update->property("visible").toBool()) return 1;
            probe.setPlayStoreBusy(true);
            probe.addApp(QStringLiteral("org.example.alpha"), QStringLiteral("Catalog alpha"));
            probe.addApp(QStringLiteral("org.example.zulu"), QStringLiteral("Catalog zulu"));
            const QString iconUrl = QStringLiteral("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAYAAAAf8/9hAAAAIklEQVR42mNgoAb438DwHxdmWOCAG48aMGrAqAFUNoASAAC0gKuqwY9yQwAAAABJRU5ErkJggg==");
            probe.setCatalogIconUrl(iconUrl);
            probe.setPlayStoreDownload(QStringLiteral("org.example.catalog"), -1);
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                QCoreApplication::processEvents();
                QQuickItem *card = root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"));
                QObject *title = card ? card->findChild<QObject *>(QStringLiteral("libraryAppTitle")) : nullptr;
                QObject *icon = card ? card->findChild<QObject *>(QStringLiteral("libraryAppIcon")) : nullptr;
                auto *indicator = card ? card->findChild<QQuickItem *>(QStringLiteral("libraryDownloadIndicator")) : nullptr;
                auto *downloadAnimation = indicator ? indicator->findChild<QObject *>(QStringLiteral("libraryDownloadAnimation")) : nullptr;
                if (!title || title->property("text").toString() != QLatin1String("Catalog app") ||
                    !icon ||
                    !indicator || !indicator->isVisible() || !fits(indicator, card) ||
                    !downloadAnimation || !downloadAnimation->property("running").toBool() ||
                    card->findChild<QObject *>(QStringLiteral("libraryDownloadCancel")) ||
                    icon->property("source").toUrl().toString() != iconUrl ||
                    qAbs(icon->property("opacity").toReal() - 0.45) > 0.001 ||
                    card->findChild<QObject *>(QStringLiteral("libraryDownloadProgress")) ||
                    card->findChild<QObject *>(QStringLiteral("libraryDownloadSpinner"))) {
                    std::fprintf(stderr, "Download card invalid at %dx%d\n", size.width(), size.height());
                    return 1;
                }
            }
            auto *downloadCard = root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"));
            auto *downloadIndicator = downloadCard ? downloadCard->findChild<QQuickItem *>(QStringLiteral("libraryDownloadIndicator")) : nullptr;
            auto *downloadAnimation = downloadIndicator ? downloadIndicator->findChild<QObject *>(QStringLiteral("libraryDownloadAnimation")) : nullptr;
            auto *mainScroll = root->findChild<QQuickItem *>(QStringLiteral("mainScroll"));
            auto *scrollContent = mainScroll ? mainScroll->property("contentItem").value<QQuickItem *>() : nullptr;
            if (!downloadCard || !downloadIndicator || !downloadAnimation || !mainScroll || !scrollContent ||
                downloadCard->findChild<QQuickItem *>(QStringLiteral("libraryDownloadPaused"))) return 1;
            const auto bringIntoView = [mainScroll, scrollContent](QQuickItem *item) {
                const qreal target = item->mapToItem(scrollContent, QPointF()).y();
                const qreal maxScroll = qMax(qreal(0), mainScroll->property("contentHeight").toReal() - mainScroll->height());
                mainScroll->setProperty("contentY", qBound(qreal(0), target, maxScroll));
                QTest::qWait(100);
            };
            const auto tap = [&view](QQuickItem *item) {
                QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                                  item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
                QCoreApplication::processEvents();
            };
            const auto hold = [&view](QQuickItem *item) {
                const QPoint point = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
                QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, point);
                QTest::qWait(1200);
                QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, point);
                QTest::qWait(250);
            };
            auto *menu = root->findChild<QObject *>(QStringLiteral("libraryAppActionsMenu"));
            auto *indicatorIcon = downloadIndicator->findChild<QQuickItem *>(QStringLiteral("libraryDownloadIndicatorIcon"));
            if (!menu || !indicatorIcon ||
                qAbs(indicatorIcon->width() - downloadIndicator->width()) > 1 ||
                qAbs(indicatorIcon->height() - downloadIndicator->height()) > 1 ||
                indicatorIcon->property("source").toUrl().toString() != QStringLiteral("image://theme/icon-m-download")) return 1;
            bringIntoView(downloadCard);
            auto *downloadIcon = downloadCard->findChild<QQuickItem *>(QStringLiteral("libraryAppIcon"));
            if (!downloadIcon) return 1;
            qreal minOffset = downloadIndicator->property("offset").toReal();
            qreal maxOffset = minOffset;
            for (int i = 0; i < 8; ++i) {
                QTest::qWait(100);
                const qreal offset = downloadIndicator->property("offset").toReal();
                minOffset = qMin(minOffset, offset);
                maxOffset = qMax(maxOffset, offset);
            }
            if (maxOffset - minOffset < 1) return 1;
            hold(downloadIcon);
            if (!menu->property("active").toBool() || probe.playStoreDownloadPaused() ||
                !QMetaObject::invokeMethod(menu, "close")) return 1;
            QTest::qWait(250);
            tap(downloadIcon);
            QQmlExpression pauseIconSize(qmlContext(indicatorIcon), indicatorIcon, QStringLiteral("Theme.iconSizeSmall"));
            const qreal expectedPauseIconSize = pauseIconSize.evaluate().toReal();
            if (!probe.playStoreDownloadPaused() ||
                pauseIconSize.hasError() || qAbs(indicatorIcon->width() - expectedPauseIconSize) > 1 ||
                qAbs(indicatorIcon->height() - expectedPauseIconSize) > 1 ||
                downloadAnimation->property("running").toBool() ||
                indicatorIcon->property("source").toUrl().toString() != QStringLiteral("image://theme/icon-cover-pause")) return 1;
            if (!selectLibraryAction(root, downloadCard, QStringLiteral("libraryDownloadCancel")) ||
                probe.catalogCancelCount != 1 || !probe.playStoreDownloadPaused()) return 1;
            tap(downloadIcon);
            if (probe.playStoreDownloadPaused() ||
                qAbs(indicatorIcon->width() - downloadIndicator->width()) > 1 ||
                qAbs(indicatorIcon->height() - downloadIndicator->height()) > 1 ||
                !downloadAnimation->property("running").toBool()) return 1;
            probe.setPlayStoreCanCancelDownload(false);
            if (!QMetaObject::invokeMethod(downloadCard, "openContextMenu")) return 1;
            QTest::qWait(250);
            auto *cardCancel = root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadCancel"));
            if (!cardCancel || !cardCancel->isVisible() || cardCancel->isEnabled() ||
                !QMetaObject::invokeMethod(cardCancel, "clicked") || probe.catalogCancelCount != 1 ||
                !QMetaObject::invokeMethod(root->findChild<QObject *>(QStringLiteral("libraryAppActionsMenu")), "close")) return 1;
            QTest::qWait(250);
            probe.setPlayStoreCanCancelDownload(true);
            auto *launcher = root->findChild<QObject *>(QStringLiteral("launcherPage"));
            if (!launcher) return 1;
            QQmlExpression sorted(qmlContext(launcher), launcher, QStringLiteral(
                "appGroups.some(function(g) { return g.letter === 'C' && g.apps.length === 3 && "
                "g.apps[0].package === 'org.example.alpha' && g.apps[1].package === 'org.example.catalog' && "
                "g.apps[2].package === 'org.example.zulu' })"));
            if (!sorted.evaluate().toBool() || sorted.hasError()) return 1;
            probe.setPlayStoreDownload(QString(), -1);
            QCoreApplication::processEvents();
            if (root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem")) ||
                !libraryApp(root, QStringLiteral("org.example.alpha")) ||
                !libraryApp(root, QStringLiteral("org.example.zulu"))) return 1;
            probe.setPlayStoreDownload(QStringLiteral("org.example.catalog"), 25);
            QCoreApplication::processEvents();
            QQuickItem *card = root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"));
            QObject *status = card ? card->findChild<QObject *>(QStringLiteral("libraryDownloadStatus")) : nullptr;
            auto *fill = card ? card->findChild<QQuickItem *>(QStringLiteral("libraryAppUpdateFill")) : nullptr;
            QTest::qWait(250);
            if (status || !fill || !fill->property("visible").toBool() ||
                qAbs(fill->property("progress").toReal() - 0.25) > 0.001 ||
                qAbs(fill->width() - card->width() * 0.25) > 1) {
                std::fprintf(stderr, "Download fill or progress is incorrect\n");
                return 1;
            }
            for (int value : {0, 100}) {
                probe.setPlayStoreDownload(QStringLiteral("org.example.catalog"), value);
                QCoreApplication::processEvents();
                card = root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"));
                fill = card ? card->findChild<QQuickItem *>(QStringLiteral("libraryAppUpdateFill")) : nullptr;
                if (!fill || !fill->property("visible").toBool() ||
                    qAbs(fill->width() - card->width() * value / 100.0) > 1) return 1;
            }
            probe.setBusy(true);
            if (root->findChild<QObject *>(QStringLiteral("libraryImportRepeater"))) return 1;
            probe.addApp(QStringLiteral("org.example.catalog"), QStringLiteral("Catalog app"));
            QCoreApplication::processEvents();
            if (root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"))) return 1;
            auto *installed = libraryApp(root, QStringLiteral("org.example.catalog"));
            auto *installedIcon = installed ? installed->findChild<QQuickItem *>(QStringLiteral("libraryAppIcon")) : nullptr;
            if (!installedIcon || qAbs(installedIcon->opacity() - 0.45) > 0.001) return 1;
            probe.setPlayStoreDownload(QString(), -1);
            probe.setBusy(false);
            QCoreApplication::processEvents();
            installed = libraryApp(root, QStringLiteral("org.example.catalog"));
            installedIcon = installed ? installed->findChild<QQuickItem *>(QStringLiteral("libraryAppIcon")) : nullptr;
            if (!installedIcon || qAbs(installedIcon->opacity() - 1.0) > 0.001) return 1;
            probe.setPlayStoreDownload(QStringLiteral("org.example.unknown"), 25);
            QCoreApplication::processEvents();
            if (root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem")) ||
                root->findChild<QObject *>(QStringLiteral("playStoreDownloadRepeater"))) return 1;
            probe.setPlayStoreDownload(QString(), -1);
            QCoreApplication::processEvents();
            if (root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"))) return 1;
            probe.setPlayStoreDownload(QStringLiteral("org.example.unknown"), 25);
            QCoreApplication::processEvents();
            if (root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"))) return 1;
            probe.setPlayStoreDownload(QString(), -1);
            QCoreApplication::processEvents();
            if (root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem")) ||
                !libraryApp(root, QStringLiteral("org.example.catalog"))) return 1;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--library-icon-only") {
            QQuickItem *card = libraryApp(root, QStringLiteral("org.example.other"));
            QQuickItem *original = card ? card->findChild<QQuickItem *>(QStringLiteral("libraryAppIcon")) : nullptr;
            QQuickItem *styled = card ? card->findChild<QQuickItem *>(QStringLiteral("libraryAppStyledIcon")) : nullptr;
            if (!original || !styled || !styled->property("source").toUrl().isEmpty()) return 1;
            probe.setNativeUiEnabled(true);
            for (int i = 0; i < 100 && styled->property("status").toInt() != 1; ++i) QTest::qWait(10);
            if (styled->property("status").toInt() != 1 || !styled->isVisible() ||
                styled->property("source").toUrl().scheme() != QLatin1String("image") ||
                !original->property("source").toUrl().toString().startsWith(QLatin1String("data:image/"))) return 1;
            probe.setNativeUiEnabled(false);
            QCoreApplication::processEvents();
            return styled->property("source").toUrl().isEmpty() && !styled->isVisible() ? 0 : 1;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--microg-settings-back-only") {
            QObject *returnPage = root->property("launcherPage").value<QObject *>();
            if (!returnPage) return 1;
            int expectedCloses = 0;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                auth.setUi(true, true);
                QTest::qWait(500);
                auto *page = root->property("authenticationPage").value<QQuickItem *>();
                auto *surface = page ? page->findChild<QQuickItem *>(
                                          QStringLiteral("sharedMicrogAuthenticationSurface")) : nullptr;
                auto *cancel = page ? page->findChild<QQuickItem *>(
                                         QStringLiteral("cancelMicrogAuthentication")) : nullptr;
                auto *waiting = page ? page->findChild<QQuickItem *>(
                                          QStringLiteral("googleSignInWaiting")) : nullptr;
                if (!page || !surface || !cancel || cancel->isVisible() ||
                    !waiting || waiting->isVisible() ||
                    !page->property("backNavigation").toBool()) return 1;
                auth.setSceneSize(size);
                QCoreApplication::processEvents();
                auto *scene = page->findChild<QQuickItem *>(QStringLiteral("sharedMicrogNativeScene"));
                auto *content = scene ? scene->findChild<QQuickItem *>(QStringLiteral("nativeSceneContent")) : nullptr;
                if (!scene || !content || !auth.composition || !scene->isVisible() ||
                    scene->parentItem() != surface->parentItem() ||
                    qAbs(scene->width() - surface->width()) > 1 ||
                    qAbs(scene->height() - surface->height()) > 1 ||
                    content->width() != size.width() || content->height() != size.height() ||
                    content->scale() <= 0 ||
                    content->width() * content->scale() > scene->width() + 1 ||
                    content->height() * content->scale() > scene->height() + 1)
                    return 1;
                auth.setSceneSize(QSize());
                QQmlExpression back(qmlContext(root), root, QStringLiteral("pageStack.navigateBack()"));
                back.evaluate();
                if (back.hasError()) return 1;
                QTest::qWait(800);
                if (++expectedCloses != auth.closeSettingsCount || auth.backCount != 0 ||
                    root->property("authenticationPage").value<QObject *>()) return 1;
                auth.setUi(false, false);
                QTest::qWait(200);
                QQmlExpression current(qmlContext(root), root, QStringLiteral("pageStack.currentPage"));
                if (current.evaluate().value<QObject *>() != returnPage || current.hasError()) return 1;
                QQmlExpression next(qmlContext(root), root, QStringLiteral("pageStack.nextPage()"));
                if (next.evaluate().value<QObject *>() == page || next.hasError()) return 1;
            }
            int expectedCancels = 0;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                auth.setUi(true, false);
                QTest::qWait(500);
                auto *page = root->property("authenticationPage").value<QQuickItem *>();
                auto *cancel = page ? page->findChild<QQuickItem *>(
                                         QStringLiteral("cancelMicrogAuthentication")) : nullptr;
                auto *surface = page ? page->findChild<QQuickItem *>(
                                          QStringLiteral("sharedMicrogAuthenticationSurface")) : nullptr;
                if (!page || !cancel || !surface || !cancel->isVisible() ||
                    cancel->property("text").toString() != QStringLiteral("Cancel sign-in") ||
                    cancel->property("backgroundColor").value<QColor>().alpha() != 0 ||
                    cancel->property("highlightBackgroundColor").value<QColor>().alpha() != 0 ||
                    !page->property("backNavigation").toBool() || !fitsHorizontally(cancel, page) ||
                    qAbs(surface->height() + surface->y() - page->height()) > 1)
                    return 1;
                if (size.width() < size.height()) {
                    if (!click(cancel)) return 1;
                } else {
                    QQmlExpression back(qmlContext(root), root, QStringLiteral("pageStack.navigateBack()"));
                    back.evaluate();
                    if (back.hasError()) return 1;
                }
                QTest::qWait(800);
                if (++expectedCancels != auth.cancelCount || auth.backCount != 0 ||
                    root->property("authenticationPage").value<QObject *>()) return 1;
                auth.setUi(false, false);
                QTest::qWait(200);
                QQmlExpression current(qmlContext(root), root, QStringLiteral("pageStack.currentPage"));
                if (current.evaluate().value<QObject *>() != returnPage || current.hasError()) return 1;
            }
            auth.cancelSucceeds = false;
            auth.setUi(true, false);
            QTest::qWait(500);
            auto *page = root->property("authenticationPage").value<QQuickItem *>();
            auto *cancel = page ? page->findChild<QQuickItem *>(
                                     QStringLiteral("cancelMicrogAuthentication")) : nullptr;
            if (!cancel || !click(cancel)) return 1;
            QTest::qWait(800);
            if (auth.cancelCount != expectedCancels + 1 ||
                !root->property("authenticationPage").value<QObject *>()) return 1;
            auth.setUi(false, false);
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--seasonal-icicles-only") {
            probe.setVisible(false);
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            auto *scroll = root->findChild<QQuickItem *>(QStringLiteral("mainScroll"));
            auto *bar = root->findChild<QQuickItem *>(QStringLiteral("managerAppBar"));
            auto *icicles = root->findChild<QQuickItem *>(QStringLiteral("managerSeasonalIcicles"));
            if (!launcher || !scroll || !bar || !icicles) return 1;
            QQmlExpression stackExpression(qmlContext(root), root, QStringLiteral("pageStack"));
            QObject *stack = stackExpression.evaluate().value<QObject *>();
            QQuickItem *overlay = icicles->parentItem();
            if (stackExpression.hasError() || !stack || !overlay || overlay->parentItem() != stack) return 1;
            auto iciclesOnOverlay = [&]() {
                return icicles->parentItem() == overlay && overlay->parentItem() == stack;
            };
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                launcher->setSize(size);
                launcher->setRotation(size.width() > size.height() ? 90 : 0);
                icicles->setProperty("currentDate", QDateTime(QDate(2025, 12, 24), QTime(12, 0)));
                QTest::qWait(100);
                const qreal originalY = scroll->y();
                const qreal originalHeight = scroll->height();
                if (icicles->isVisible()) return 1;
                icicles->setProperty("currentDate", QDateTime(QDate(2025, 12, 25), QTime(12, 0)));
                QTest::qWait(100);
                const QPointF iciclesDirection = icicles->mapToScene(QPointF(1, 0)) -
                                                 icicles->mapToScene(QPointF(0, 0));
                const QPointF barDirection = bar->mapToScene(QPointF(1, 0)) -
                                            bar->mapToScene(QPointF(0, 0));
                if (!icicles->isVisible() || !iciclesOnOverlay() ||
                    qAbs(icicles->x()) > 0.5 || qAbs(icicles->y()) > 0.5 ||
                    qAbs(icicles->width() - icicles->parentItem()->width()) > 0.5 ||
                    qAbs(iciclesDirection.x() - barDirection.x()) > 0.01 ||
                    qAbs(iciclesDirection.y() - barDirection.y()) > 0.01 ||
                    qAbs(scroll->y() - (bar->y() + bar->height())) > 0.5 ||
                    qAbs(scroll->y() - originalY) > 0.5 ||
                    qAbs(scroll->height() - originalHeight) > 0.5) {
                    std::fprintf(stderr, "Seasonal icicles moved the library at %dx%d\n",
                                 size.width(), size.height());
                    return 1;
                }
            }
            launcher->setRotation(0);
            QTest::qWait(100);
            const QPointF beforeTransition = icicles->mapToScene(QPointF(0, 0));
            if (!launcher->setProperty("section", 1)) return 1;
            for (int i = 0; i < 10; ++i) {
                QTest::qWait(50);
                const QPointF position = icicles->mapToScene(QPointF(0, 0));
                if (!icicles->isVisible() || !iciclesOnOverlay() ||
                    qAbs(position.x() - beforeTransition.x()) > 1 ||
                    qAbs(position.y() - beforeTransition.y()) > 1) {
                    std::fprintf(stderr, "Seasonal icicles moved or disappeared during page transition\n");
                    return 1;
                }
            }
            if (!icicles->isVisible() || !iciclesOnOverlay() ||
                !launcher->property("settingsPage").value<QQuickItem *>()) return 1;
            if (!launcher->setProperty("section", 0)) return 1;
            QTest::qWait(500);
            auto *store = root->findChild<QQuickItem *>(QStringLiteral("openOfficialStore"));
            if (!store || !click(store)) return 1;
            QTest::qWait(500);
            if (!icicles->isVisible() || !iciclesOnOverlay() ||
                !root->findChild<QQuickItem *>(QStringLiteral("playStorePage"))) return 1;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--file-picker-only") {
            probe.setVisible(false);
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            auto *split = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
            auto *library = root->findChild<QQuickItem *>(QStringLiteral("libraryPane"));
            auto *libraryScroll = root->findChild<QQuickItem *>(QStringLiteral("mainScroll"));
            auto *appBar = root->findChild<QQuickItem *>(QStringLiteral("managerAppBar"));
            auto *add = root->findChild<QQuickItem *>(QStringLiteral("installApk"));
            if (!launcher || !split || !library || !libraryScroll || !appBar || !add) return 1;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                launcher->setSize(size);
                QTest::qWait(100);
                if (!click(add)) return 1;
                QTest::qWait(500);
                auto *pane = split->property("lastActiveItem").value<QQuickItem *>();
                auto *picker = pane ? pane->findChild<QQuickItem *>(QStringLiteral("managerApkPicker")) : nullptr;
                const bool multiPanel = split->property("multiPanel").toBool();
                if (!pane || pane->objectName() != QStringLiteral("apkPickerPane") || !picker ||
                    split->property("count").toInt() != 2 ||
                    split->property("maxActiveItems").toInt() != (multiPanel ? 2 : 1) ||
                    split->property("lastActiveItem").value<QQuickItem *>() != pane ||
                    qAbs(pane->mapToItem(launcher, QPointF()).y()) > 0.5 ||
                    qAbs(pane->height() - launcher->height()) > 1 ||
                    appBar->parentItem() != library ||
                    qAbs(libraryScroll->y() - (appBar->y() + appBar->height())) > 0.5 ||
                    (multiPanel && (!libraryScroll->isVisible() || libraryScroll->height() <= 0 ||
                        qAbs(library->width() - 2 * pane->width()) > 3 ||
                        library->mapToItem(launcher, QPointF(library->width(), 0)).x() >
                        pane->mapToItem(launcher, QPointF()).x() + 0.5)) ||
                    pane->property("depth").toInt() != 1 ||
                    picker->property("pageStack").value<QObject *>() != pane ||
                    !fitsHorizontally(picker, pane)) {
                    std::fprintf(stderr, "APK picker invalid: pane=%s picker=%d count=%d depth=%d fits=%d\n",
                                 pane ? qPrintable(pane->objectName()) : "", picker != nullptr,
                                 split->property("count").toInt(), pane ? pane->property("depth").toInt() : -1,
                                 picker && pane && fitsHorizontally(picker, pane));
                    return 1;
                }
                QQmlExpression cancel(qmlContext(pane), pane, QStringLiteral("navigateBack()"));
                cancel.evaluate();
                if (cancel.hasError()) return 1;
                QTest::qWait(500);
                if (split->property("count").toInt() != 1 ||
                    split->property("lastActiveItem").value<QQuickItem *>() != library ||
                    probe.pickerInstallCount != 0) return 1;
            }
            if (!click(add)) return 1;
            QTest::qWait(500);
            auto *pane = split->property("lastActiveItem").value<QQuickItem *>();
            auto *picker = pane ? pane->findChild<QObject *>(QStringLiteral("managerApkPicker")) : nullptr;
            const QVariantMap apk{{QStringLiteral("filePath"), QStringLiteral("/tmp/library-test.apk")},
                                  {QStringLiteral("url"), QUrl(QStringLiteral("file:///tmp/library-test.apk"))}};
            if (!picker || !QMetaObject::invokeMethod(picker, "_filePicked", Q_ARG(QVariant, apk))) return 1;
            QTest::qWait(500);
            if (probe.pickerInstallCount != 1 || probe.pickerInstallPath != QStringLiteral("/tmp/library-test.apk") ||
                split->property("count").toInt() != 1 ||
                split->property("lastActiveItem").value<QQuickItem *>() != library ||
                root->findChild<QObject *>(QStringLiteral("apkPickerPane"))) return 1;

            if (!launcher->setProperty("section", 1)) return 1;
            QTest::qWait(500);
            auto *settings = launcher->property("settingsPage").value<QQuickItem *>();
            auto *settingsSplit = settings ? settings->findChild<QObject *>(QStringLiteral("settingsSplitView")) : nullptr;
            auto *settingsPane = settings ? settings->findChild<QQuickItem *>(QStringLiteral("settingsPane")) : nullptr;
            auto *settingsBar = settings ? settings->findChild<QQuickItem *>(QStringLiteral("settingsAppBar")) : nullptr;
            auto *settingsScroll = settings ? settings->findChild<QQuickItem *>(QStringLiteral("settingsScroll")) : nullptr;
            auto *select = settings ? settings->findChild<QObject *>(QStringLiteral("selectGoogleServicesApk")) : nullptr;
            if (!settingsSplit || !settingsPane || !settingsBar || !settingsScroll || !select ||
                !QMetaObject::invokeMethod(select, "clicked")) return 1;
            QTest::qWait(500);
            pane = settingsSplit->property("lastActiveItem").value<QQuickItem *>();
            auto *microgPicker = pane ? pane->findChild<QObject *>(QStringLiteral("microgApkPicker")) : nullptr;
            if (!pane || pane->objectName() != QStringLiteral("microgApkPickerPane") || !microgPicker ||
                !pane->clip() ||
                split->property("count").toInt() != 1 ||
                settingsSplit->property("count").toInt() != 2 ||
                microgPicker->property("pageStack").value<QObject *>() != pane) return 1;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                settings->setSize(size);
                QTest::qWait(100);
                if (qAbs(pane->mapToItem(settings, QPointF()).y()) > 0.5 ||
                    qAbs(pane->height() - settings->height()) > 1 ||
                    settingsBar->parentItem() != settingsPane ||
                    settingsScroll->parentItem() != settingsPane ||
                    qAbs(settingsScroll->y() - (settingsBar->y() + settingsBar->height())) > 0.5)
                    return 1;
            }
            if (!QMetaObject::invokeMethod(microgPicker, "_filePicked", Q_ARG(QVariant, apk))) return 1;
            QTest::qWait(500);
            auto *confirmation = pane->findChild<QObject *>(QStringLiteral("microgApkImportDialog"));
            auto *warning = pane->findChild<QQuickItem *>(QStringLiteral("microgApkImportWarning"));
            if (!confirmation || !warning || !pane->property("forwardNavigation").toBool() ||
                !pane->property("_pageStackIndicator").value<QQuickItem *>() ||
                confirmation->property("pageStack").value<QObject *>() != pane) return 1;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                settings->setSize(size);
                QTest::qWait(100);
                if (!fitsHorizontally(warning, pane) ||
                    !splitActionBarFits(pane->findChild<QQuickItem *>(QStringLiteral("microgApkImportBar")))) return 1;
            }
            const QVariantMap replacement{{QStringLiteral("filePath"), QStringLiteral("/tmp/microg-test.apk")},
                                          {QStringLiteral("url"), QUrl(QStringLiteral("file:///tmp/microg-test.apk"))}};
            if (!confirmation || pane->property("depth").toInt() != 2 ||
                !QMetaObject::invokeMethod(microgPicker, "_filePicked", Q_ARG(QVariant, replacement)) ||
                confirmation->property("apkPath").toString() != QStringLiteral("/tmp/library-test.apk") ||
                probe.updateCalled || pane->property("depth").toInt() != 2) return 1;
            auto *cancelImport = pane->findChild<QQuickItem *>(QStringLiteral("cancelMicrogApkImport"));
            if (!cancelImport || !click(cancelImport)) return 1;
            QTest::qWait(500);
            if (pane->property("depth").toInt() != 1 || probe.updateCalled ||
                !QMetaObject::invokeMethod(microgPicker, "_filePicked", Q_ARG(QVariant, replacement))) return 1;
            QTest::qWait(500);
            confirmation = pane->findChild<QObject *>(QStringLiteral("microgApkImportDialog"));
            if (!confirmation || confirmation->property("apkPath").toString() != QStringLiteral("/tmp/microg-test.apk")) return 1;
            auto *confirmImport = pane->findChild<QQuickItem *>(QStringLiteral("confirmMicrogApkImport"));
            if (!confirmImport || !click(confirmImport)) return 1;
            QTest::qWait(1100);
            if (!probe.updateCalled || probe.updatePath != QStringLiteral("/tmp/microg-test.apk") ||
                settingsSplit->property("count").toInt() != 1 ||
                settingsSplit->property("lastActiveItem").value<QQuickItem *>() != settingsPane ||
                root->findChild<QObject *>(QStringLiteral("microgApkPickerPane"))) return 1;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--catalog-only") {
            probe.setVisible(false);
            auto *storeButton = root->findChild<QQuickItem *>(QStringLiteral("openOfficialStore"));
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            auto *splitView = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
            probe.setPlayStoreDownload(QStringLiteral("org.example.downloading"), 25);
            probe.setPlayStoreStatus(QStringLiteral("Downloading another app..."));
            probe.setPlayStoreBusy(true);
            probe.setBusy(true);
            if (!storeButton || !launcher || !splitView || !storeButton->isEnabled() || !click(storeButton)) return 1;
            QTest::qWait(500);
            auto *page = launcher->property("catalogPage").value<QQuickItem *>();
            if (!page || page->findChild<QObject *>(QStringLiteral("catalogHeader")) ||
                splitView->property("count").toInt() != 2) {
                std::fprintf(stderr, "Catalog pane missing or SplitView count invalid\n");
                return 1;
            }
            auto *search = page->findChild<QQuickItem *>(QStringLiteral("playStoreSearch"));
            auto *popularHeading = page->findChild<QQuickItem *>(QStringLiteral("playStorePopularHeading"));
            if (!popularHeading || !popularHeading->isVisible() || probe.catalogPopularCount != 1) {
                std::fprintf(stderr, "Catalog heading invalid: present=%d visible=%d requests=%d\n",
                             popularHeading != nullptr, popularHeading && popularHeading->isVisible(),
                             probe.catalogPopularCount);
                return 1;
            }
            auto *status = page->findChild<QQuickItem *>(QStringLiteral("playStoreStatus"));
            auto *progress = page->findChild<QQuickItem *>(QStringLiteral("playStoreProgress"));
            if (!search || !status || !progress || status->isVisible() ||
                progress->isVisible() || progress->property("running").toBool() ||
                !search->setProperty("text", QStringLiteral("during download"))) return 1;
            QQmlExpression canSearch(qmlContext(page), page, QStringLiteral("searchField.EnterKey.enabled"));
            QQmlExpression searchDuringDownload(qmlContext(page), page, QStringLiteral("submitSearch()"));
            QQmlExpression pullRefresh(qmlContext(page), page,
                                       QStringLiteral("storeScroll.Aurora.PullToRefresh.fireRefresh()"));
            pullRefresh.evaluate();
            if (pullRefresh.hasError() || probe.catalogPopularRefreshCount != 1 || !probe.playStoreBusy()) return 1;
            QCoreApplication::processEvents();
            if (!canSearch.evaluate().toBool() || canSearch.hasError()) return 1;
            searchDuringDownload.evaluate();
            if (searchDuringDownload.hasError() || probe.catalogSearch != QStringLiteral("during download") ||
                !probe.playStoreBusy()) return 1;
            if (!search->setProperty("text", QStringLiteral("unsubmitted draft"))) return 1;
            pullRefresh.evaluate();
            if (pullRefresh.hasError() || probe.catalogSearchCount != 2 ||
                probe.catalogSearch != QStringLiteral("during download") || !probe.playStoreBusy()) return 1;
            QCoreApplication::processEvents();
            page->setProperty("showingPopular", true);
            search->setProperty("text", QString());
            probe.setPlayStoreBusy(false);
            probe.setBusy(false);
            probe.setPlayStoreDownload(QString(), -1);
            probe.setPlayStoreStatus(QString());
            probe.setPlayStoreBrowsingStatus(QStringLiteral("Loading popular apps..."));
            probe.setPlayStoreBrowsingBusy(true);
            if (status->isVisible() || !progress->isVisible() || !progress->property("running").toBool()) return 1;
            if (!search->setProperty("text", QStringLiteral("search while popular loads")) ||
                !canSearch.evaluate().toBool() || canSearch.hasError()) return 1;
            searchDuringDownload.evaluate();
            if (searchDuringDownload.hasError() ||
                probe.catalogSearch != QStringLiteral("search while popular loads") ||
                page->property("showingPopular").toBool()) return 1;
            if (canSearch.evaluate().toBool() || canSearch.hasError()) return 1;
            page->setProperty("showingPopular", true);
            search->setProperty("text", QString());
            const QSize originalSize = view.size();
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                QTest::qWait(100);
                if (!fitsHorizontally(progress, page) ||
                    progress->mapToItem(page, QPointF()).y() <
                        popularHeading->mapToItem(page, QPointF()).y() + popularHeading->height()) {
                    std::fprintf(stderr, "Catalog loading indicator is not below the heading\n");
                    return 1;
                }
            }
            view.resize(originalSize);
            QTest::qWait(100);
            QQmlExpression popCatalog(qmlContext(launcher), launcher,
                                      QStringLiteral("managerSplitView.pop(libraryPane, Aurora.SplitView.Animated)"));
            popCatalog.evaluate();
            if (popCatalog.hasError() || probe.catalogBrowsingCancelCount != 1) return 1;
            probe.setPlayStoreBrowsingBusy(false);
            QTest::qWait(500);
            if (probe.catalogPopularCount != 1 || !click(storeButton)) return 1;
            QTest::qWait(500);
            page = launcher->property("catalogPage").value<QQuickItem *>();
            if (!page || probe.catalogPopularCount != 2) return 1;
            status = page->findChild<QQuickItem *>(QStringLiteral("playStoreStatus"));
            progress = page->findChild<QQuickItem *>(QStringLiteral("playStoreProgress"));
            if (!status || !progress) return 1;
            probe.setPlayStoreBrowsingStatus(QStringLiteral("Network error"));
            probe.setPlayStoreBrowsingBusy(false);
            if (!status->isVisible() || progress->isVisible() || progress->property("running").toBool()) return 1;
            probe.setPlayStoreBrowsingStatus(QString());
            QQmlExpression closeCatalog(qmlContext(launcher), launcher,
                                        QStringLiteral("closeCatalogPage()"));
            closeCatalog.evaluate();
            if (closeCatalog.hasError()) return 1;
            QTest::qWait(500);
            if (probe.catalogStopCount != 0 || !click(storeButton)) return 1;
            QTest::qWait(500);
            page = launcher->property("catalogPage").value<QQuickItem *>();
            if (!page || probe.catalogPopularCount != 3 || probe.catalogStopCount != 0) return 1;
            search = page->findChild<QQuickItem *>(QStringLiteral("playStoreSearch"));
            popularHeading = page->findChild<QQuickItem *>(QStringLiteral("playStorePopularHeading"));
            if (!popularHeading || !popularHeading->isVisible()) return 1;
            if (!search || !search->setProperty("text", QStringLiteral("example"))) return 1;
            QQmlExpression submit(qmlContext(page), page, QStringLiteral("submitSearch()"));
            submit.evaluate();
            if (submit.hasError() || popularHeading->isVisible() ||
                probe.catalogSearch != QStringLiteral("example")) return 1;
            status = page->findChild<QQuickItem *>(QStringLiteral("playStoreStatus"));
            if (!status) return 1;
            probe.setPlayStoreBrowsingStatus(QStringLiteral("Searching Google Play..."));
            probe.setPlayStoreBrowsingBusy(true);
            if (status->isVisible()) return 1;
            popCatalog.evaluate();
            if (popCatalog.hasError() || probe.catalogBrowsingCancelCount != 2) return 1;
            probe.setPlayStoreBrowsingBusy(false);
            QTest::qWait(500);
            if (!click(storeButton)) return 1;
            QTest::qWait(500);
            page = launcher->property("catalogPage").value<QQuickItem *>();
            if (!page || probe.catalogPopularCount != 4) return 1;
            search = page->findChild<QQuickItem *>(QStringLiteral("playStoreSearch"));
            status = page->findChild<QQuickItem *>(QStringLiteral("playStoreStatus"));
            if (!search || !status || !search->setProperty("text", QStringLiteral("example"))) return 1;
            QQmlExpression submitAgain(qmlContext(page), page, QStringLiteral("submitSearch()"));
            submitAgain.evaluate();
            if (submitAgain.hasError()) return 1;
            probe.setPlayStoreBrowsingStatus(QStringLiteral("Network error"));
            probe.setPlayStoreBrowsingBusy(false);
            if (!status->isVisible()) return 1;
            probe.setPlayStoreBrowsingStatus(QString());
            const QString longDescription = QStringLiteral("An app description. ").repeated(80);
            probe.setCatalogResults(20, longDescription);
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                launcher->setSize(size);
                QTest::qWait(100);
                progress = page->findChild<QQuickItem *>(QStringLiteral("playStoreProgress"));
                if (!progress) return 1;
                probe.setPlayStoreBrowsingBusy(true);
                QCoreApplication::processEvents();
                const QPointF searchTop = search->mapToItem(page, QPointF(0, 0));
                const QPointF progressTop = progress->mapToItem(page, QPointF(0, 0));
                if (!progress->isVisible() ||
                    progressTop.y() < searchTop.y() + search->height() ||
                    qAbs(progressTop.x() + progress->width() / 2 - page->width() / 2) > 1) return 1;
                probe.setPlayStoreBrowsingBusy(false);
                if (!scrollKeepsHeaderFixed(
                        page->findChild<QQuickItem *>(QStringLiteral("playStoreSearchScroll")),
                        page->findChild<QQuickItem *>(QStringLiteral("playStoreSearchAppBar")),
                        search, page)) return 1;
                auto *result = page->findChild<QQuickItem *>(QStringLiteral("playStoreResultTap"));
                auto *icon = page->findChild<QQuickItem *>(QStringLiteral("playStoreResultIcon"));
                if (!result || !icon || !click(result)) return 1;
                QTest::qWait(500);
                auto *dialog = page->property("detailsPage").value<QQuickItem *>();
                auto *details = page->findChild<QQuickItem *>(QStringLiteral("playStoreAppPage"));
                auto *downloadButton = dialog ? dialog->findChild<QQuickItem *>(QStringLiteral("playStoreDownloadButton")) : nullptr;
                auto *description = details ? details->findChild<QQuickItem *>(QStringLiteral("playStoreDescription")) : nullptr;
                auto *detailsStatus = details ? details->findChild<QQuickItem *>(QStringLiteral("playStoreDetailsStatus")) : nullptr;
                auto *detailsProgress = details ? details->findChild<QQuickItem *>(QStringLiteral("playStoreDetailsProgress")) : nullptr;
                auto *gallery = details ? details->findChild<QQuickItem *>(QStringLiteral("playStoreScreenshots")) : nullptr;
                auto *screenshotsError = details ? details->findChild<QQuickItem *>(QStringLiteral("playStoreScreenshotsError")) : nullptr;
                auto *library = root->findChild<QQuickItem *>(QStringLiteral("libraryPane"));
                const bool multiPanel = splitView->property("multiPanel").toBool();
                if (!details || !library || splitView->property("count").toInt() != 2 ||
                    splitView->property("lastActiveItem").value<QQuickItem *>() != page ||
                    !dialog || details->property("depth").toInt() != 2 ||
                    details->property("currentPage").value<QQuickItem *>() != dialog ||
                    details->property("forwardNavigation").toBool() ||
                    (multiPanel && (!library->isVisible() ||
                        qAbs(library->width() - 2 * page->width()) > 3)) ||
                    !dialog->property("canAccept").toBool() || !downloadButton ||
                    !downloadButton->isEnabled() || !fitsHorizontally(downloadButton, details) ||
                    !description || description->property("text").toString() != longDescription ||
                    details->findChild<QObject *>(QStringLiteral("playStoreDownloadTitle")) ||
                    !fitsHorizontally(description, details) ||
                    icon->property("source").toString() != QStringLiteral("image://theme/icon-m-file-apk") ||
                    details->findChild<QObject *>(QStringLiteral("playStoreDownload")) ||
                    root->findChild<QObject *>(QStringLiteral("playStoreBack")) ||
                    root->findChild<QObject *>(QStringLiteral("playStoreClose"))) return 1;
                if (!scrollKeepsHeaderFixed(
                        dialog->findChild<QQuickItem *>(QStringLiteral("playStoreDetailsScroll")),
                        dialog->findChild<QQuickItem *>(QStringLiteral("playStoreDownloadHeader")),
                        downloadButton, dialog)) return 1;
                if (!splitActionBarFits(dialog->findChild<QQuickItem *>(QStringLiteral("playStoreDownloadHeader"))))
                    return 1;
                if (!gallery || !screenshotsError || gallery->property("screenshotCount").toInt() != 3 ||
                    gallery->height() <= 0 || !fitsHorizontally(gallery, details) || screenshotsError->isVisible() ||
                    gallery->property("contentWidth").toDouble() <= gallery->width())
                    return 1;
                probe.setPlayStoreScreenshotsBusy(true);
                if (!dialog->property("canAccept").toBool()) return 1;
                probe.setPlayStoreScreenshotsBusy(false);
                probe.setPlayStoreScreenshots(QStringLiteral("org.example.other"),
                                              {QStringLiteral("image://theme/icon-m-file-apk")});
                QCoreApplication::processEvents();
                if (gallery->property("screenshotCount").toInt() != 0 || gallery->height() != 0) return 1;
                probe.setPlayStoreScreenshots(QStringLiteral("org.example.catalog"), {});
                QCoreApplication::processEvents();
                if (gallery->property("screenshotCount").toInt() != 0 || gallery->height() != 0) return 1;
                probe.setPlayStoreScreenshots(QStringLiteral("org.example.catalog"), {},
                                              QStringLiteral("Network error"));
                QCoreApplication::processEvents();
                if (!screenshotsError->isVisible() ||
                    screenshotsError->property("text").toString() != QStringLiteral("Network error")) return 1;
                if (!detailsStatus || !detailsProgress || detailsProgress->isVisible()) return 1;
                probe.setPlayStoreBrowsingStatus(QStringLiteral("Searching Google Play..."));
                probe.setPlayStoreBrowsingBusy(true);
                if (detailsStatus->isVisible() || !detailsProgress->isVisible() ||
                    !detailsProgress->property("running").toBool()) return 1;
                probe.setPlayStoreBrowsingStatus(QStringLiteral("Network error"));
                probe.setPlayStoreBrowsingBusy(false);
                if (!detailsStatus->isVisible() || detailsProgress->isVisible() ||
                    detailsProgress->property("running").toBool()) return 1;
                probe.setPlayStoreBrowsingStatus(QString());
                auto *cancelDownload = dialog->findChild<QQuickItem *>(QStringLiteral("cancelPlayStoreDownload"));
                if (!cancelDownload || !click(cancelDownload)) return 1;
                QTest::qWait(500);
                if (splitView->property("count").toInt() != 2 ||
                    splitView->property("lastActiveItem").value<QQuickItem *>() != page ||
                    search->property("text").toString() != QStringLiteral("example") ||
                    probe.catalogDownloadCount != 0) return 1;
            }
            probe.setCatalogResults(1, QStringLiteral("An app description"));
            QCoreApplication::processEvents();
            auto *result = page->findChild<QQuickItem *>(QStringLiteral("playStoreResultTap"));
            if (!result || !click(result)) return 1;
            QTest::qWait(500);
            auto *dialog = page->property("detailsPage").value<QQuickItem *>();
            auto *details = page->findChild<QQuickItem *>(QStringLiteral("playStoreAppPage"));
            auto *downloadButton = dialog ? dialog->findChild<QQuickItem *>(QStringLiteral("playStoreDownloadButton")) : nullptr;
            auto *downloadLabel = downloadButton ? downloadButton->findChild<QQuickItem *>(QStringLiteral("splitActionConfirmLabel")) : nullptr;
            if (!details || !dialog || !downloadButton || !downloadLabel) return 1;
            for (bool storeBusy : {true, false}) {
                if (storeBusy) probe.setPlayStoreBusy(true);
                else probe.setBusy(true);
                QCoreApplication::processEvents();
                auto *accessible = QAccessible::queryAccessibleInterface(downloadButton);
                downloadButton->forceActiveFocus();
                if (dialog->property("canAccept").toBool() || downloadButton->isEnabled() ||
                    downloadLabel->opacity() != 1 || downloadButton->hasActiveFocus() ||
                    !accessible || !accessible->state().disabled) return 1;
                if (!click(downloadButton) || probe.catalogDownloadCount != 0 ||
                    splitView->property("count").toInt() != 2) return 1;
                probe.setPlayStoreBusy(false);
                probe.setBusy(false);
            }
            QCoreApplication::processEvents();
            if (!dialog->property("canAccept").toBool() || !downloadButton->isEnabled()) return 1;
            auto *nativeFlight = root->findChild<QQuickItem *>(QStringLiteral("nativeStoreArrivalFlight"));
            auto *flightViewport = root->findChild<QQuickItem *>(QStringLiteral("nativeStoreArrivalViewport"));
            auto *managerBar = root->findChild<QQuickItem *>(QStringLiteral("managerAppBar"));
            if (!nativeFlight || !flightViewport || !managerBar) return 1;
            QQmlExpression storeRotation(qmlContext(launcher), launcher, QStringLiteral("storeButton.icon.rotation"));
            QQmlExpression storeCenterX(qmlContext(launcher), launcher, QStringLiteral(
                "storeButton.icon.mapToItem(nativeFlightViewport, storeButton.icon.width / 2, "
                "storeButton.icon.height / 2).x"));
            QObject flightObserver;
            QPointF flightStart;
            qreal flightStoreCenterX = 0;
            qreal flightStartScale = -1;
            qreal flightStartRotation = 0;
            bool flightStarted = false;
            QObject::connect(nativeFlight, &QQuickItem::visibleChanged, &flightObserver, [&]() {
                if (nativeFlight->isVisible() && nativeFlight->parentItem()) {
                    flightStart = nativeFlight->position();
                    flightStoreCenterX = storeCenterX.evaluate().toDouble();
                    flightStartScale = nativeFlight->scale();
                    flightStartRotation = storeRotation.evaluate().toDouble();
                    flightStarted = true;
                }
            });
            if (!click(downloadButton) || probe.catalogDownloadCount != 1 ||
                !root->findChild<QObject *>(QStringLiteral("playStorePage"))) return 1;
            if (root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"))) {
                std::fprintf(stderr, "Download card appeared before the catalog closed\n");
                return 1;
            }
            auto *library = root->findChild<QQuickItem *>(QStringLiteral("libraryPane"));
            auto *libraryScroll = root->findChild<QQuickItem *>(QStringLiteral("mainScroll"));
            if (!library) return 1;
            bool rotationObserved = false;
            for (int i = 0; i < 400 && !nativeFlight->isVisible(); ++i) {
                QTest::qWait(10);
                if (storeRotation.evaluate().toDouble() > 90) rotationObserved = true;
            }
            if (!library || splitView->property("count").toInt() != 1 ||
                splitView->property("lastActiveItem").value<QQuickItem *>() != library ||
                !libraryScroll || !libraryScroll->isVisible() ||
                libraryScroll->width() <= 0 || libraryScroll->height() <= 0 ||
                root->findChild<QObject *>(QStringLiteral("playStorePage")) ||
                probe.catalogDownload != QStringLiteral("org.example.catalog") ||
                probe.catalogDownloadCount != 1 || !probe.playStoreBusy() ||
                probe.catalogStopCount != 0 || probe.catalogBrowsingCancelCount != 2) return 1;
            if (!nativeFlight->isVisible() ||
                nativeFlight->property("titleText").toString() != QStringLiteral("Catalog app") ||
                launcher->property("nativeArrivalPhase").toString() != QStringLiteral("flying") ||
                storeRotation.hasError() || storeCenterX.hasError() || !rotationObserved || !flightStarted ||
                qAbs(flightStart.x() + nativeFlight->width() / 2 - flightStoreCenterX) > 1 ||
                qAbs(flightStart.y() + nativeFlight->height()) > 1 || flightStartScale != 1 ||
                qAbs(flightStartRotation - 180) > 1 || !flightViewport->clip() ||
                nativeFlight->parentItem() != flightViewport ||
                flightViewport->z() <= managerBar->z() ||
                qAbs(flightViewport->mapToItem(library, QPointF()).y() -
                     managerBar->mapToItem(library, QPointF(0, managerBar->height())).y()) > 1) {
                std::fprintf(stderr, "Download card did not fly from the catalog into the library\n");
                return 1;
            }
            QTest::qWait(1100);
            auto *downloadCard = root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"));
            if (nativeFlight->isVisible() || !downloadCard || downloadCard->opacity() != 1 ||
                qAbs(storeRotation.evaluate().toDouble()) > 1 || storeRotation.hasError() ||
                !launcher->property("nativeArrivalPhase").toString().isEmpty()) return 1;
            probe.setCatalogResults(0, QString());
            QCoreApplication::processEvents();
            downloadCard = root->findChild<QQuickItem *>(QStringLiteral("libraryDownloadItem"));
            auto *downloadTitle = downloadCard
                ? downloadCard->findChild<QObject *>(QStringLiteral("libraryAppTitle")) : nullptr;
            if (!downloadTitle || downloadTitle->property("text").toString() != QStringLiteral("Catalog app"))
                return 1;
            return 0;
        }
        if (argc == 3 && (QByteArray(argv[2]) == "--standalone-status-only" ||
                          QByteArray(argv[2]) == "--rpm-build-card-only")) {
            probe.setVisible(false);
            QQuickItem *appItem = libraryApp(root, QStringLiteral("org.example.other"));
            if (!appItem) {
                std::fprintf(stderr, "Standalone status test could not find the first library app\n");
                return 1;
            }
            auto *primary = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppPrimaryAction"));
            auto *primaryIcon = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppPrimaryActionIcon"));
            auto *buildIcon = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppRpmBuildIcon"));
            auto *checkingIcon = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppRpmCheckingIcon"));
            auto *checkingAnimation = appItem->findChild<QObject *>(QStringLiteral("libraryAppRpmCheckingAnimation"));
            auto *hammer = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppRpmHammer"));
            auto *hammerAnimation = appItem->findChild<QObject *>(QStringLiteral("libraryAppRpmHammerAnimation"));
            if (!primary || !primaryIcon || !buildIcon || !checkingIcon || !checkingAnimation ||
                !hammer || !hammerAnimation || buildIcon->isVisible() || checkingIcon->isVisible() ||
                hammerAnimation->property("running").toBool() ||
                checkingAnimation->property("running").toBool()) return 1;
            probe.rpmFileState = 1;
            if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState") ||
                !primaryIcon->isVisible() ||
                !primaryIcon->property("source").toUrl().fileName().startsWith(QStringLiteral("rpm-build-"))) return 1;
            probe.rpmQueued = true;
            emit probe.rpmChanged();
            if (!buildIcon->isVisible() || primaryIcon->isVisible()) return 1;
            probe.rpmQueued = false;
            emit probe.rpmChanged();
            if (buildIcon->isVisible() || !primaryIcon->isVisible()) return 1;
            probe.rpmPackage = QStringLiteral("org.example.other");
            probe.setRpmState(true, QStringLiteral("Building"));
            QCoreApplication::processEvents();
            if (primaryIcon->isVisible() || !buildIcon->isVisible() ||
                !hammerAnimation->property("running").toBool() || primary->property("enabled").toBool()) {
                std::fprintf(stderr, "RPM build animation or action state is incorrect\n");
                return 1;
            }
            const qreal initialSwing = hammer->property("swing").toReal();
            for (int i = 0; i < 20 && qAbs(hammer->property("swing").toReal() - initialSwing) < 0.1; ++i)
                QTest::qWait(50);
            if (qAbs(hammer->property("swing").toReal() - initialSwing) < 0.1) {
                std::fprintf(stderr, "RPM hammer did not move\n");
                return 1;
            }
            probe.setRpmState(false, QString());
            probe.rpmFileState = 2;
            if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState")) return 1;
            QCoreApplication::processEvents();
            if (buildIcon->isVisible() || hammerAnimation->property("running").toBool() ||
                !primaryIcon->isVisible() || !primary->isEnabled() ||
                primary->property("actionIconSource").toString() != QStringLiteral("image://theme/icon-m-add-to-grid")) {
                std::fprintf(stderr, "Install action did not return to normal after RPM build\n");
                return 1;
            }
            probe.rpmQueued = true;
            emit probe.rpmChanged();
            if (buildIcon->isVisible() || hammerAnimation->property("running").toBool()) return 1;
            probe.rpmQueued = false;
            probe.rpmPackage = QStringLiteral("org.example.different");
            probe.setRpmState(true, QStringLiteral("Checking another app"));
            probe.setRpmBuilding(false);
            if (checkingIcon->isVisible()) return 1;
            probe.rpmPackage = QStringLiteral("org.example.other");
            probe.setRpmState(true, QStringLiteral("Preparing installer"));
            probe.setRpmBuilding(false);
            if (buildIcon->isVisible() || hammerAnimation->property("running").toBool() ||
                !checkingIcon->isVisible() || !checkingAnimation->property("running").toBool() ||
                primaryIcon->isVisible() || primary->isEnabled()) return 1;
            const qreal initialProgress = checkingIcon->property("progress").toReal();
            QTest::qWait(250);
            if (checkingIcon->property("progress").toReal() <= initialProgress) {
                std::fprintf(stderr, "RPM checking animation did not advance\n");
                return 1;
            }
            probe.setRpmState(true, QStringLiteral("Building"));
            if (!buildIcon->isVisible() || !hammerAnimation->property("running").toBool() ||
                checkingIcon->isVisible() || checkingAnimation->property("running").toBool()) return 1;
            probe.setRpmState(false, QString());
            if (checkingIcon->isVisible() || checkingAnimation->property("running").toBool() ||
                !primaryIcon->isVisible()) return 1;
            probe.standaloneStatusState = 2;
            probe.rpmFileState = 1;
            emit probe.standaloneRpmChanged();
            if (primaryIcon->isVisible() || buildIcon->isVisible() || !primary->isEnabled() ||
                primary->property("actionIconSource").toString() != QStringLiteral("image://theme/icon-m-play")) {
                std::fprintf(stderr, "Installed app still shows a build action without a cached RPM\n");
                return 1;
            }
            probe.rpmQueued = true;
            emit probe.rpmChanged();
            if (buildIcon->isVisible() || hammerAnimation->property("running").toBool()) {
                std::fprintf(stderr, "Installed app still shows the queued build animation\n");
                return 1;
            }
            probe.rpmQueued = false;
            probe.rpmFileState = 2;
            probe.standaloneStatusState = 1;
            emit probe.standaloneRpmChanged();
            if (QByteArray(argv[2]) == "--rpm-build-card-only") return 0;
            if (!selectLibraryAction(root, appItem, QStringLiteral("libraryAppInfo"))) {
                std::fprintf(stderr, "Standalone status test could not open app details\n");
                return 1;
            }
            QTest::qWait(500);
            auto *split = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
            auto *details = split ? split->property("lastActiveItem").value<QQuickItem *>() : nullptr;
            auto *status = details ? details->findChild<QQuickItem *>(QStringLiteral("standaloneInstallStatus")) : nullptr;
            auto *header = details ? details->findChild<QObject *>(QStringLiteral("appDetailsHeader")) : nullptr;
            auto *package = details ? details->findChild<QQuickItem *>(QStringLiteral("appDetailsPackageId")) : nullptr;
            if (!details || details->objectName() != QStringLiteral("appDetailsPage") || !status || !header || !package ||
                header->property("title").toString() != QStringLiteral("About") ||
                package->y() < qobject_cast<QQuickItem *>(header)->y() + qobject_cast<QQuickItem *>(header)->height() ||
                status->property("label").toString() != QStringLiteral("Status") ||
                package->property("label").toString() != QStringLiteral("Package ID") ||
                package->property("value").toString() != QStringLiteral("org.example.other") ||
                containsText(details, QStringLiteral("In library")) ||
                containsText(details, QStringLiteral("Uninstall the standalone RPM before deleting its APK and cached RPM.")) ||
                containsText(details, QStringLiteral("Standalone status is unavailable; removal is disabled for safety.")) ||
                probe.standaloneStatusPackage != QStringLiteral("org.example.other")) {
                std::fprintf(stderr, "Standalone details are missing or incorrect: details=%d status=%d header=%d package=%d requested=%s\n",
                             bool(details), bool(status), bool(header), bool(package),
                             qPrintable(probe.standaloneStatusPackage));
                return 1;
            }
            const char *labels[] = {"Status unavailable", "Not installed", "Installed"};
            for (int state = 0; state < 3; ++state) {
                probe.standaloneStatusState = state;
                if (!QMetaObject::invokeMethod(details, "refreshStandaloneState") ||
                    status->property("value").toString() != QString::fromLatin1(labels[state])) {
                    std::fprintf(stderr, "Standalone status state %d did not render its expected label\n", state);
                    return 1;
                }
            }
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                details->setSize(size);
                QTest::qWait(100);
                if (status->width() != details->width() ||
                    package->width() != details->width() ||
                    status->property("value").toString() != QStringLiteral("Installed")) {
                    std::fprintf(stderr, "Standalone details do not fit at %dx%d: page=%gx%g status=%gx%g visible=%d x=%g package=%gx%g visible=%d x=%g\n",
                                 size.width(), size.height(), details->width(), details->height(),
                                 status->width(), status->height(), status->isVisible(),
                                 status->mapToItem(details, QPointF()).x(),
                                 package->width(), package->height(), package->isVisible(),
                                 package->mapToItem(details, QPointF()).x());
                    return 1;
                }
            }
            auto *add = root->findChild<QQuickItem *>(QStringLiteral("installApk"));
            auto *storeButton = root->findChild<QQuickItem *>(QStringLiteral("openOfficialStore"));
            if (!add || !storeButton || !click(add)) return 1;
            QTest::qWait(100);
            auto *picker = split->property("lastActiveItem").value<QQuickItem *>();
            if (!picker || picker->objectName() != QStringLiteral("apkPickerPane") ||
                !picker->clip() || split->property("count").toInt() != 2) {
                std::fprintf(stderr, "APK picker did not replace details or clip its transitions\n");
                return 1;
            }
            QQmlExpression forward(qmlContext(picker), picker, QStringLiteral(
                "push(Qt.createQmlObject('import QtQuick 2.0; import Sailfish.Silica 1.0; Page { objectName: \"pickerTransitionPage\" }', pickerStack), {}, PageStackAction.Animated)"));
            auto *nextPage = forward.evaluate().value<QQuickItem *>();
            bool insidePicker = false;
            for (auto *item = nextPage; item; item = item->parentItem())
                if (item == picker) insidePicker = true;
            if (forward.hasError() || !nextPage || !insidePicker || !click(storeButton)) {
                std::fprintf(stderr, "Picker transition page is not contained by the clipped pane\n");
                return 1;
            }
            QTest::qWait(100);
            auto *catalog = split->property("lastActiveItem").value<QQuickItem *>();
            if (!catalog || catalog->objectName() != QStringLiteral("playStorePage") ||
                split->property("count").toInt() != 2) {
                std::fprintf(stderr, "Catalog did not replace the APK picker\n");
                return 1;
            }
            auto *catalogStack = catalog->findChild<QQuickItem *>(QStringLiteral("playStoreAppPage"));
            if (!pageInsideClippedPane(catalogStack) ||
                !QMetaObject::invokeMethod(appItem, "openDetails")) {
                std::fprintf(stderr, "Catalog transitions are not clipped to their pane\n");
                return 1;
            }
            QTest::qWait(100);
            auto *reopenedDetails = split->property("lastActiveItem").value<QQuickItem *>();
            if (!reopenedDetails || reopenedDetails->objectName() != QStringLiteral("appDetailsPage") ||
                split->property("count").toInt() != 2) {
                std::fprintf(stderr, "Details did not replace the catalog\n");
                return 1;
            }
            probe.standaloneStatusState = 1;
            if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState")) return 1;
            if (!QMetaObject::invokeMethod(appItem, "removeFromLibrary")) return 1;
            QTest::qWait(100);
            auto *removal = split->property("lastActiveItem").value<QQuickItem *>();
            auto *title = removal ? removal->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryTitle")) : nullptr;
            QQmlExpression style(title ? qmlContext(title) : nullptr, title,
                                 QStringLiteral("font.pixelSize === Theme.fontSizeLarge && font.weight === Font.Medium && color === palette.primaryColor"));
            if (!removal || removal->objectName() != QStringLiteral("removeFromLibraryPane") ||
                !pageInsideClippedPane(removal) || split->property("count").toInt() != 2 || !title ||
                !style.evaluate().toBool() || style.hasError()) {
                std::fprintf(stderr, "Removal did not replace details with an APK-picker styled title\n");
                return 1;
            }
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            if (!launcher || !launcher->setProperty("section", 1)) {
                std::fprintf(stderr, "Cannot open settings for picker clipping check\n");
                return 1;
            }
            QTest::qWait(500);
            auto *settings = launcher->property("settingsPage").value<QQuickItem *>();
            auto *settingsSplit = settings ? settings->findChild<QObject *>(QStringLiteral("settingsSplitView")) : nullptr;
            auto *select = settings ? settings->findChild<QQuickItem *>(QStringLiteral("selectGoogleServicesApk")) : nullptr;
            if (!settingsSplit || !select || !click(select)) {
                std::fprintf(stderr, "Cannot open Google services picker: settings=%d split=%d select=%d\n",
                             bool(settings), bool(settingsSplit), bool(select));
                return 1;
            }
            QTest::qWait(100);
            auto *microgPane = settingsSplit->property("lastActiveItem").value<QQuickItem *>();
            if (!microgPane || microgPane->objectName() != QStringLiteral("microgApkPickerPane") ||
                !pageInsideClippedPane(microgPane)) {
                std::fprintf(stderr, "Google services picker transitions are not clipped\n");
                return 1;
            }
            emit probe.standaloneInstallOffered(QStringLiteral("org.example.second"), QStringLiteral("Launch failed"));
            QTest::qWait(100);
            auto *banner = root->findChild<QQuickItem *>(QStringLiteral("launchInstallBanner"));
            auto *offerSplit = banner ? banner->findChild<QObject *>(QStringLiteral("launchInstallSplitView")) : nullptr;
            auto *offer = offerSplit ? offerSplit->property("lastActiveItem").value<QQuickItem *>() : nullptr;
            if (!offer || offer->objectName() != QStringLiteral("launchInstallPane") ||
                !pageInsideClippedPane(offer)) {
                std::fprintf(stderr, "RPM offer transitions are not clipped\n");
                return 1;
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--android-ui-only") {
            auto *prompt = root->findChild<QQuickItem *>(QStringLiteral("installConfirmation"));
            if (!prompt || !prompt->parentItem() || !prompt->parentItem()->setProperty("section", 1)) return 1;
            QCoreApplication::processEvents();
            auto *toggle = root->findChild<QQuickItem *>(QStringLiteral("nativeUiEnabled"));
            auto *settings = root->findChild<QQuickItem *>(QStringLiteral("settingsContent"));
            if (!toggle || !settings ||
                toggle->property("text").toString() != QStringLiteral("Additional Aurora elements") ||
                toggle->property("description").toString().contains(QStringLiteral("WebView"))) return 1;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                QCoreApplication::processEvents();
                if (!fitsHorizontally(toggle, settings) ||
                    toggle->property("checked").toBool() || probe.nativeUiEnabled() ||
                    !click(toggle) || !probe.nativeUiEnabled() || !toggle->property("checked").toBool() ||
                    !click(toggle) || probe.nativeUiEnabled() || toggle->property("checked").toBool()) return 1;
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--cover-only") {
            probe.setVisible(false);
            QQmlExpression createCover(qmlContext(root), root,
                QStringLiteral("cover.createObject(contentItem)"));
            QObject *cover = createCover.evaluate().value<QObject *>();
            if (createCover.hasError() || !cover) {
                std::fprintf(stderr, "Cannot create cover: %s\n", qPrintable(createCover.error().toString()));
                return 1;
            }
            auto coverItem = qobject_cast<QQuickItem *>(cover);
            if (!coverItem) return 1;
            QObject *apps = cover->findChild<QObject *>(QStringLiteral("coverAppsRepeater"));
            QObject *install = cover->findChild<QObject *>(QStringLiteral("coverInstallApk"));
            QObject *save = cover->findChild<QObject *>(QStringLiteral("coverSaveLog"));
            QObject *store = cover->findChild<QObject *>(QStringLiteral("coverOpenOfficialStore"));
            QObject *storeWithoutLogs = cover->findChild<QObject *>(QStringLiteral("coverOpenOfficialStoreWithoutLogs"));
            QObject *withLogs = cover->findChild<QObject *>(QStringLiteral("coverActionsWithLogs"));
            QObject *withoutLogs = cover->findChild<QObject *>(QStringLiteral("coverActionsWithoutLogs"));
            QObject *banner = root->findChild<QObject *>(QStringLiteral("coverActionBanner"));
            QObject *storeMenu = root->findChild<QObject *>(QStringLiteral("openOfficialStore"));
            QObject *launcher = root->findChild<QObject *>(QStringLiteral("launcherPage"));
            QObject *split = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
            if (!apps || apps->property("count").toInt() != 8 || !install || !save || !store || !storeWithoutLogs || !banner ||
                !store->property("iconSource").toUrl().toString().contains(QStringLiteral("cover-aurora-store-")) ||
                save->property("iconSource").toUrl().toString() != QStringLiteral("image://theme/icon-s-export") ||
                !launcher || !split || !storeMenu || !QMetaObject::invokeMethod(storeMenu, "clicked") ||
                probe.storeOpenCount != 0 ||
                probe.activationCount != 0)
                return 1;
            QTest::qWait(500);
            auto *catalog = root->findChild<QQuickItem *>(QStringLiteral("playStorePage"));
            if (!catalog || split->property("lastActiveItem").value<QQuickItem *>() != catalog) return 1;
            if (!QMetaObject::invokeMethod(storeWithoutLogs, "triggered") ||
                probe.storeOpenCount != 0 || probe.activationCount != 1 ||
                split->property("lastActiveItem").value<QQuickItem *>() != catalog)
                return 1;
            QQmlExpression closeCatalog(qmlContext(launcher), launcher, QStringLiteral("closeCatalogPage()"));
            closeCatalog.evaluate();
            if (closeCatalog.hasError()) return 1;
            QTest::qWait(500);
            if (!launcher->setProperty("section", 1)) return 1;
            QTest::qWait(500);
            probe.setBusy(true);
            if (!QMetaObject::invokeMethod(storeWithoutLogs, "triggered") ||
                probe.storeOpenCount != 0 || probe.activationCount != 1 ||
                launcher->property("section").toInt() != 1)
                return 1;
            probe.setBusy(false);
            auto grid = qobject_cast<QQuickItem *>(apps);
            if (!grid) return 1;
            coverItem->setWidth(480);
            coverItem->setHeight(854);
            QCoreApplication::processEvents();
            if (apps->property("columnCount").toInt() != 1) {
                std::fprintf(stderr, "Portrait cover did not use one column\n");
                return 1;
            }
            QList<QQuickItem *> coverNames;
            coverItemsNamed(grid, QStringLiteral("coverAppName"), &coverNames);
            QQuickItem *firstName = nullptr;
            for (QQuickItem *name : coverNames) {
                if (name->property("text").toString() == QStringLiteral("Example")) firstName = name;
            }
            QQuickItem *firstRow = firstName ? firstName->parentItem() : nullptr;
            QQuickItem *firstIcon = firstRow ? firstRow->findChild<QQuickItem *>(QStringLiteral("coverAppIcon")) : nullptr;
            if (!firstRow || !firstIcon ||
                firstIcon->property("source").toString() !=
                    QStringLiteral("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAYAAAAf8/9hAAAAIklEQVR42mNgoAb438DwHxdmWOCAG48aMGrAqAFUNoASAAC0gKuqwY9yQwAAAABJRU5ErkJggg==")) {
                std::fprintf(stderr, "Cover did not show an app icon\n");
                return 1;
            }
            coverItem->setWidth(854);
            coverItem->setHeight(480);
            QTest::qWait(100);
            if (apps->property("columnCount").toInt() != 2) {
                std::fprintf(stderr, "Landscape cover did not use two columns\n");
                return 1;
            }
            apps->setProperty("contentY", grid->property("cellHeight"));
            QTest::qWait(100);
            coverNames.clear();
            coverItemsNamed(grid, QStringLiteral("coverAppName"), &coverNames);
            QQuickItem *secondName = nullptr;
            for (QQuickItem *name : coverNames) {
                if (name->property("text").toString().startsWith(QStringLiteral("A very long"))) secondName = name;
            }
            QQuickItem *secondRow = secondName ? secondName->parentItem() : nullptr;
            QQuickItem *secondIcon = secondRow ? secondRow->findChild<QQuickItem *>(QStringLiteral("coverAppIcon")) : nullptr;
            if (!secondIcon || !secondName || secondName->width() <= 0 ||
                secondIcon->property("source").toString() != QStringLiteral("image://theme/icon-m-file-apk")) {
                std::fprintf(stderr, "Long name or missing-icon fallback was not handled (name=%s icon=%s width=%.1f names=%d)\n",
                             secondName ? qPrintable(secondName->property("text").toString()) : "",
                             secondIcon ? qPrintable(secondIcon->property("source").toString()) : "",
                             secondName ? secondName->width() : 0, coverNames.size());
                return 1;
            }
            if (qAbs(grid->property("cellWidth").toReal() * 2 - grid->width()) > 1 ||
                apps->property("count").toInt() != 8) {
                std::fprintf(stderr, "Landscape columns or app count is incorrect\n");
                return 1;
            }
            probe.setCoreLog(QStringLiteral("log"));
            if (!withLogs || !withoutLogs || withLogs->property("enabled").toBool() ||
                !withoutLogs->property("enabled").toBool() ||
                !QMetaObject::invokeMethod(save, "triggered") || probe.saveLogCount != 0) return 1;
            probe.setDetailedLogEnabled(true);
            if (!withLogs->property("enabled").toBool() || withoutLogs->property("enabled").toBool() ||
                !QMetaObject::invokeMethod(save, "triggered") || probe.saveLogCount != 1 ||
                banner->property("previewBody").toString() != probe.saveLogResult) return 1;
            if (!QMetaObject::invokeMethod(store, "triggered") ||
                probe.storeOpenCount != 0 || probe.activationCount != 2)
                return 1;
            QTest::qWait(500);
            catalog = root->findChild<QQuickItem *>(QStringLiteral("playStorePage"));
            if (!catalog || launcher->property("section").toInt() != 0 ||
                split->property("lastActiveItem").value<QQuickItem *>() != catalog) return 1;
            probe.setDetailedLogEnabled(false);
            if (withLogs->property("enabled").toBool() || !withoutLogs->property("enabled").toBool() ||
                !QMetaObject::invokeMethod(save, "triggered") || probe.saveLogCount != 1) return 1;
            if (!QMetaObject::invokeMethod(install, "triggered") || probe.activationCount != 3) return 1;
            QQmlExpression picker(qmlContext(root), root,
                                  QStringLiteral("launcherPage.currentSplitPage.currentPage.title"));
            if (picker.evaluate().toString() != QStringLiteral("Select APK or bundle") || picker.hasError() ||
                !root->findChild<QObject *>(QStringLiteral("apkPickerPane"))) return 1;
            delete cover;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--launch-install-only") {
            probe.setVisible(false);
            QQuickItem *banner = root->findChild<QQuickItem *>(QStringLiteral("launchInstallBanner"));
            QQuickItem *page = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            if (!banner || !page || banner->isVisible()) return 1;
            emit probe.standaloneInstallOffered(QStringLiteral("org.example.second"), QStringLiteral("Launch failed"));
            QTest::qWait(500);
            auto *split = banner->findChild<QQuickItem *>(QStringLiteral("launchInstallSplitView"));
            auto *pane = split ? split->property("lastActiveItem").value<QQuickItem *>() : nullptr;
            auto *dialog = pane ? pane->findChild<QQuickItem *>(QStringLiteral("launchInstallDialog")) : nullptr;
            auto *message = pane ? pane->findChild<QQuickItem *>(QStringLiteral("launchInstallMessage")) : nullptr;
            auto *installButton = pane ? pane->findChild<QQuickItem *>(QStringLiteral("launchInstallButton")) : nullptr;
            if (!banner->property("visible").toBool() ||
                banner->property("appPackage").toString() != QStringLiteral("org.example.second") ||
                banner->property("errorMessage").toString() != QStringLiteral("Launch failed") ||
                !split || !pane || pane->objectName() != QStringLiteral("launchInstallPane") || !pane->clip() || !dialog || !message || !installButton ||
                split->property("count").toInt() != 2 ||
                split->property("lastActiveItem").value<QQuickItem *>() != pane ||
                pane->property("depth").toInt() != 1 ||
                pane->property("forwardNavigation").toBool() ||
                !splitActionBarFits(dialog->findChild<QQuickItem *>(QStringLiteral("launchInstallBar"))) ||
                dialog->property("pageStack").value<QObject *>() != pane) {
                std::fprintf(stderr, "RPM offer SplitView not shown\n");
                return 1;
            }
            if (banner->parentItem() != page ||
                root->property("allowedOrientations") != page->property("allowedOrientations") ||
                page->property("_allowedOrientations") != page->property("allowedOrientations")) {
                std::fprintf(stderr, "RPM offer is not attached to the rotating page\n");
                return 1;
            }
            for (const QSize size : {QSize(480, 854), QSize(854, 480), QSize(1280, 800)}) {
                view.resize(size);
                page->setSize(size);
                QTest::qWait(100);
                if (!fits(banner, page) || !fitsHorizontally(message, dialog) || !fitsHorizontally(installButton, dialog) ||
                    !splitActionBarFits(dialog->findChild<QQuickItem *>(QStringLiteral("launchInstallBar")))) {
                    std::fprintf(stderr, "RPM offer geometry invalid at %dx%d: banner=%gx%g page=%gx%g message=%gx%g dialog=%gx%g\n",
                                 size.width(), size.height(), banner->width(), banner->height(),
                                 page->width(), page->height(), message->width(), message->height(),
                                 dialog->width(), dialog->height());
                    return 1;
                }
            }
            probe.setRpmState(true, QString());
            if (dialog->property("canAccept").toBool() || installButton->isEnabled()) {
                std::fprintf(stderr, "Install enabled during RPM operation\n");
                return 1;
            }
            if (!click(installButton) || !probe.rpmPackage.isEmpty()) return 1;
            probe.setRpmState(false, QString());
            QQmlExpression allOrientations(qmlContext(root), root,
                                           QStringLiteral("window.auroraOrientations()"));
            bool orientationValueOk = false;
            const int expectedAuroraOrientations =
                allOrientations.evaluate().toInt(&orientationValueOk);
            if (!dialog->property("canAccept").toBool() || !installButton->isEnabled() ||
                !click(installButton)) return 1;
            QTest::qWait(500);
            if (probe.rpmPackage != QStringLiteral("org.example.second") ||
                banner->property("visible").toBool() ||
                !orientationValueOk ||
                root->property("allowedOrientations").toInt() != expectedAuroraOrientations) {
                std::fprintf(stderr, "Install action failed\n");
                return 1;
            }
            emit probe.standaloneInstallOffered(QStringLiteral("org.example.other"), QString());
            QTest::qWait(500);
            pane = split->property("lastActiveItem").value<QQuickItem *>();
            if (!banner->property("visible").toBool() || !pane) return 1;
            QQmlExpression cancel(qmlContext(pane), pane, QStringLiteral("navigateBack()"));
            cancel.evaluate();
            QTest::qWait(500);
            if (cancel.hasError() ||
                banner->property("visible").toBool() ||
                probe.rpmPackage != QStringLiteral("org.example.second")) {
                std::fprintf(stderr, "Dismiss action failed\n");
                return 1;
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--microg-download-status-only") {
            QQmlComponent component(view.engine(), QUrl::fromLocalFile(
                QFileInfo(QString::fromLocal8Bit(argv[1])).dir().filePath(QStringLiteral("GoogleServicesSettings.qml"))));
            QScopedPointer<QObject> settings(component.create(qmlContext(root)));
            auto *item = qobject_cast<QQuickItem *>(settings.data());
            if (!item) {
                std::fprintf(stderr, "Cannot create Google services settings: %s\n", qPrintable(component.errorString()));
                return 1;
            }
            item->setParentItem(view.contentItem());
            item->setWidth(480);
            auto *status = settings->findChild<QQuickItem *>(QStringLiteral("microgStatus"));
            auto *progress = settings->findChild<QQuickItem *>(QStringLiteral("microgDownloadProgress"));
            auto *download = settings->findChild<QQuickItem *>(QStringLiteral("downloadGoogleServices"));
            QQuickItem *progressAncestor = progress;
            while (progressAncestor && progressAncestor != download)
                progressAncestor = progressAncestor->parentItem();
            if (!status || !progress || !download || !progressAncestor) {
                std::fprintf(stderr, "microG controls unavailable: status=%d progress=%d download=%d\n",
                             bool(status), bool(progress), bool(download));
                return 1;
            }
            probe.setMicrogDownloadProgress(40);
            probe.setMicrogDownloadState(true, QStringLiteral("Downloading microG"));
            QTest::qWait(300);
            if (status->isVisible() || !progress->isVisible() ||
                qAbs(progress->width() - download->width() * 0.4) > 1 ||
                qAbs(progress->height() - download->height()) > 0.1) {
                std::fprintf(stderr, "Download state incorrect: status=%d progress=%d width=%.1f button=%.1f\n",
                             status->isVisible(), progress->isVisible(), progress->width(), download->width());
                return 1;
            }
            probe.setMicrogDownloadProgress(-1);
            QTest::qWait(300);
            if (qAbs(progress->width() - download->width()) > 1) {
                std::fprintf(stderr, "Indeterminate microG progress does not fill the button\n");
                return 1;
            }
            probe.setMicrogDownloadState(false, QStringLiteral("Download failed"));
            QCoreApplication::processEvents();
            if (!status->isVisible() || progress->isVisible() ||
                status->property("text").toString() != QStringLiteral("Download failed")) {
                std::fprintf(stderr, "Completed state incorrect: status=%d progress=%d\n",
                             status->isVisible(), progress->isVisible());
                return 1;
            }
            auto *configure = settings->findChild<QQuickItem *>(QStringLiteral("openGoogleServices"));
            auto *removeMicrog = settings->findChild<QQuickItem *>(QStringLiteral("removeMicrog"));
            auto *addAccount = settings->findChild<QQuickItem *>(QStringLiteral("addMicrogAccount"));
            if (!configure || !removeMicrog || !addAccount || configure->isVisible() ||
                removeMicrog->isVisible() || addAccount->isVisible()) return 1;
            probe.setGoogleServicesProvider(QStringLiteral("microg"));
            QCoreApplication::processEvents();
            if (!configure->isVisible() || !removeMicrog->isVisible() || !addAccount->isVisible()) return 1;
            for (const int width : {320, 480, 854}) {
                item->setWidth(width);
                QCoreApplication::processEvents();
                if (!fits(configure, configure->parentItem()) ||
                    !fits(removeMicrog, removeMicrog->parentItem()) ||
                    removeMicrog->x() < configure->x() + configure->width() ||
                    removeMicrog->y() != configure->y()) {
                    std::fprintf(stderr, "microG removal action layout incorrect at width %d\n", width);
                    return 1;
                }
            }
            QQmlComponent splitComponent(view.engine());
            splitComponent.setData("import QtQuick 2.0\n"
                                   "import Aurora.Controls 1.0 as Aurora\n"
                                   "Aurora.SplitView { width: 854; height: 480; "
                                   "Component.onCompleted: push(Qt.createQmlObject('import QtQuick 2.0; Item {}', this), {}, Aurora.SplitView.Immediate) }",
                                   QUrl());
            QScopedPointer<QObject> splitObject(splitComponent.create(qmlContext(root)));
            auto *split = qobject_cast<QQuickItem *>(splitObject.data());
            if (!split) {
                std::fprintf(stderr, "Cannot create settings SplitView: %s\n", qPrintable(splitComponent.errorString()));
                return 1;
            }
            split->setParentItem(view.contentItem());
            settings->setProperty("navigationView", QVariant::fromValue(static_cast<QObject *>(split)));
            if (!click(removeMicrog)) {
                std::fprintf(stderr, "Cannot invoke microG removal action\n");
                return 1;
            }
            QTest::qWait(100);
            auto *pane = split->property("lastActiveItem").value<QQuickItem *>();
            auto *confirm = pane ? pane->findChild<QQuickItem *>(QStringLiteral("confirmRemoveMicrog")) : nullptr;
            const int countBeforeConfirmation = probe.microgRemoveCount;
            if (!pane || !splitActionBarFits(pane->findChild<QQuickItem *>(QStringLiteral("removeMicrogBar"))))
                return 1;
            const bool confirmed = confirm && click(confirm);
            if (!pane || pane->objectName() != QStringLiteral("removeMicrogPane") ||
                !confirm || countBeforeConfirmation != 0 || !confirmed ||
                probe.microgRemoveCount != 1 || probe.googleServicesProvider() != QStringLiteral("none")) {
                std::fprintf(stderr, "microG SplitView confirmation failed: pane=%s confirm=%d invoked=%d count=%d\n",
                             pane ? qPrintable(pane->objectName()) : "null", bool(confirm),
                             confirmed, probe.microgRemoveCount);
                return 1;
            }
            return 0;
        }
        if (argc == 3 && (QByteArray(argv[2]) == "--manager-about-only" ||
                          QByteArray(argv[2]) == "--projects-only")) {
            probe.setVisible(false);
            QQuickItem *page = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            if (!page || !page->setProperty("section", 1)) return 1;
            QTest::qWait(500);
            QQuickItem *about = root->findChild<QQuickItem *>(QStringLiteral("managerAboutVersion"));
            QQuickItem *description = root->findChild<QQuickItem *>(QStringLiteral("managerAboutDescription"));
            QQuickItem *header = root->findChild<QQuickItem *>(QStringLiteral("managerAboutHeader"));
            QQuickItem *googleServices = root->findChild<QQuickItem *>(QStringLiteral("googleServicesSettings"));
            QQuickItem *aboutHeading = root->findChild<QQuickItem *>(QStringLiteral("managerAboutHeading"));
            QQuickItem *notes = root->findChild<QQuickItem *>(QStringLiteral("managerReleaseNotes"));
            QQuickItem *icon = root->findChild<QQuickItem *>(QStringLiteral("managerAboutIcon"));
            QList<QQuickItem *> usedLinks, optionalLinks;
            if (aboutHeading && aboutHeading->parentItem()) {
                coverItemsNamed(aboutHeading->parentItem(), QStringLiteral("usedProjectLink"), &usedLinks);
                coverItemsNamed(aboutHeading->parentItem(), QStringLiteral("optionalProjectLink"), &optionalLinks);
            }
            if (usedLinks.size() != 21 || optionalLinks.size() != 2) {
                std::fprintf(stderr, "Project links missing: used=%d optional=%d\n",
                             usedLinks.size(), optionalLinks.size());
                return 1;
            }
            for (const QString &name : {QStringLiteral("FFmpeg"), QStringLiteral("ffmpeg_aurora"),
                                        QStringLiteral("libxaac"), QStringLiteral("OpenSSL")}) {
                bool found = false;
                for (QQuickItem *link : usedLinks)
                    if (containsText(link, name)) found = true;
                if (!found) {
                    std::fprintf(stderr, "Missing used project: %s\n", qPrintable(name));
                    return 1;
                }
            }
            if (QByteArray(argv[2]) == "--projects-only") return 0;
            if (!about || !description || !header || !notes || !icon ||
                !googleServices || !aboutHeading ||
                !root->findChild<QObject *>(QStringLiteral("managerProjectLink")) ||
                !about->property("text").toString().contains(QStringLiteral("0.3.2-1")) ||
                !notes->property("visible").toBool() ||
                icon->property("status").toInt() != 1 ||
                icon->property("sourceSize").toSize() != QSize(512, 512) ||
                notes->property("releaseNotes").toString() != QString::fromUtf8(
                    "- added a built-in store: search and download apps from Google Play🛒\n"
                    "- a completely new design💅\n"
                    "- update and remove apps without reinstalling .rpm packages🥳\n"
                    "- seems faster (c)") ||
                !notes->property("text").toString().contains(QStringLiteral("emoji_u1f6d2.png")) ||
                !notes->property("text").toString().contains(QStringLiteral("emoji_u1f485.png")) ||
                !notes->property("text").toString().contains(QStringLiteral("emoji_u1f973.png"))) {
                std::fprintf(stderr, "About section missing: about=%d project=%d used=%d optional=%d\n",
                             bool(about),
                             bool(root->findChild<QObject *>(QStringLiteral("managerProjectLink"))),
                             usedLinks.size(), optionalLinks.size());
                return 1;
            }
            const QList<QQuickItem *> settingsItems = aboutHeading->parentItem()->childItems();
            if (googleServices->parentItem() != aboutHeading->parentItem() ||
                settingsItems.indexOf(googleServices) >= settingsItems.indexOf(aboutHeading)) {
                std::fprintf(stderr, "Google services and About sections are out of order\n");
                return 1;
            }
            if (root->findChild<QObject *>(QStringLiteral("checkManagerUpdate")) ||
                root->findChild<QObject *>(QStringLiteral("autoCheckManagerUpdate")) ||
                root->findChild<QObject *>(QStringLiteral("managerUpdateHeading")) ||
                root->findChild<QObject *>(QStringLiteral("managerUpdateProgress"))) {
                std::fprintf(stderr, "Removed manager update controls remain in settings\n");
                return 1;
            }
            for (const QSize size : {QSize(480, 854), QSize(854, 480), QSize(320, 240)}) {
                view.resize(size);
                page->setSize(size);
                QTest::qWait(100);
                if (!fitsHorizontally(notes, notes->parentItem()) ||
                    !fits(icon, header) || !fits(about, header) || !fits(description, header) ||
                    !fitsHorizontally(usedLinks.first(), usedLinks.first()->parentItem()) ||
                    qAbs(icon->width() - icon->height()) > 0.01 ||
                    icon->mapToItem(header, QPointF(icon->width(), 0)).x() >
                        about->mapToItem(header, QPointF()).x() ||
                    icon->mapToItem(header, QPointF(icon->width(), 0)).x() >
                        description->mapToItem(header, QPointF()).x()) {
                    std::fprintf(stderr, "Settings horizontal layout invalid at %dx%d\n",
                                 size.width(), size.height());
                    return 1;
                }
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--auto-rpm-only") {
            probe.setVisible(false);
            QObject *page = root->findChild<QObject *>(QStringLiteral("launcherPage"));
            if (!page || root->findChild<QObject *>(QStringLiteral("libraryAddedBanner")) ||
                root->findChild<QObject *>(QStringLiteral("standaloneRpmNotification"))) {
                std::fprintf(stderr, "Automatic RPM controls unavailable or removed notifications present\n");
                return 1;
            }
            const bool sectionSet = page->setProperty("section", 1);
            QTest::qWait(100);
            QQuickItem *toggle = root->findChild<QQuickItem *>(QStringLiteral("autoInstallRpm"));
            if (!toggle) {
                std::fprintf(stderr, "Automatic RPM toggle unavailable\n");
                return 1;
            }
            const bool initiallyChecked = toggle->property("checked").toBool();
            const bool invoked = click(toggle);
            if (!sectionSet || !initiallyChecked || !invoked || probe.autoInstallRpm() ||
                toggle->property("checked").toBool()) {
                std::fprintf(stderr, "Automatic RPM toggle failed: section=%d initial=%d invoked=%d setting=%d checked=%d\n",
                             sectionSet, initiallyChecked, invoked, probe.autoInstallRpm(), toggle->property("checked").toBool());
                return 1;
            }
            emit probe.libraryAppAddedNotice(QStringLiteral("org.example.new"));
            probe.setVisible(true);
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--microg-only") {
            probe.setVisible(false);
            emit probe.microgPreviewRequested();
            QTest::qWait(700);
            QQmlExpression check(qmlContext(root), root,
                                 QStringLiteral("microgPage && microgBackPage && pageStack.currentPage === microgPage"));
            if (!check.evaluate().toBool() || check.hasError()) {
                std::fprintf(stderr, "microG preview did not open: %s\n", qPrintable(check.error().toString()));
                return 1;
            }
            view.resize(854, 480);
            if (QQuickItem *rootItem = qobject_cast<QQuickItem *>(root))
                rootItem->setSize(QSizeF(854, 480));
            QTest::qWait(200);
            QQmlExpression landscape(qmlContext(root), root,
                                     QStringLiteral("microgPage.width > microgPage.height"));
            if (!landscape.evaluate().toBool() || landscape.hasError()) {
                std::fprintf(stderr, "microG page is not landscape: %s\n", qPrintable(landscape.error().toString()));
                return 1;
            }
            QQmlExpression back(qmlContext(root), root, QStringLiteral("pageStack.navigateBack(PageStackAction.Animated)"));
            back.evaluate();
            if (back.hasError() || microg.stops) return 1;
            QTest::qWait(800);
            if (microg.backs != 1 || microg.stops) {
                std::fprintf(stderr, "microG first Back: backs=%d stops=%d\n", microg.backs, microg.stops);
                return 1;
            }
            emit microg.gestureBackResult(0);
            QTest::qWait(800);
            if (!check.evaluate().toBool() || microg.stops) {
                std::fprintf(stderr, "Handled microG Back did not return to preview\n");
                return 1;
            }
            back.evaluate();
            QTest::qWait(800);
            if (microg.backs != 2 || microg.stops) {
                std::fprintf(stderr, "microG second Back: backs=%d stops=%d\n", microg.backs, microg.stops);
                return 1;
            }
            emit microg.gestureBackResult(1);
            QTest::qWait(800);
            QQmlExpression returned(qmlContext(root), root, QStringLiteral("!microgPage && !microgBackPage && pageStack.depth === 1"));
            if (!returned.evaluate().toBool() || returned.hasError() || microg.stops != 1) {
                std::fprintf(stderr, "microG did not return to manager: stops=%d %s\n",
                             microg.stops, qPrintable(returned.error().toString()));
                return 1;
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--store-only") {
            probe.setVisible(false);
            emit probe.officialStorePreviewRequested();
            QTest::qWait(700);
            QQmlExpression check(qmlContext(root), root,
                                 QStringLiteral("storePage && pageStack.currentPage === storePage && pageStack.depth === 3"));
            if (!check.evaluate().toBool() || check.hasError() || store.paused || !store.activityChanges) {
                std::fprintf(stderr, "Store page did not open: %s\n", qPrintable(check.error().toString()));
                return 1;
            }
            QObject *backPage = root->property("storeBackPage").value<QObject *>();
            auto *glass = backPage ? backPage->findChild<QQuickItem *>(QStringLiteral("storeBackFallbackGlass")) : nullptr;
            QObject *backLoader = backPage ? backPage->findChild<QObject *>(QStringLiteral("storeBackPreviewLoader")) : nullptr;
            const auto glassFillsPage = [&]() {
                return glass && glass->property("requested").toBool() && glass->parentItem() &&
                       glass->width() > 0 && glass->height() > 0 &&
                       glass->width() == glass->parentItem()->width() &&
                       glass->height() == glass->parentItem()->height();
            };
            if (!backLoader || backLoader->property("active").toBool() || !glassFillsPage() ||
                glass->height() <= glass->width()) {
                std::fprintf(stderr, "Store must use full-page glass without a saved portrait frame\n");
                return 1;
            }
            store.setBackPreview(true);
            QCoreApplication::processEvents();
            QObject *savedSurface = backLoader->property("item").value<QObject *>();
            auto *backSurface = qobject_cast<FakeSurface *>(savedSurface);
            if (glass->property("requested").toBool() || !backLoader->property("active").toBool() ||
                !backSurface || !backSurface->backPreview || backSurface->player != &store) {
                std::fprintf(stderr, "Store glass replaced the saved previous frame\n");
                return 1;
            }
            store.setCurrentBackFrame(true);
            store.setBackPreview(false);
            QCoreApplication::processEvents();
            if (glass->property("requested").toBool() ||
                backLoader->property("item").value<QObject *>() != savedSurface) {
                std::fprintf(stderr, "Store current frame must retain the preview surface\n");
                return 1;
            }
            store.setCurrentBackFrame(false);
            QCoreApplication::processEvents();
            if (!glassFillsPage() || backLoader->property("active").toBool()) return 1;
            backPage->setProperty("navigationError", true);
            QCoreApplication::processEvents();
            if (glass->property("requested").toBool() || backLoader->property("active").toBool()) return 1;
            backPage->setProperty("navigationError", false);
            emit probe.officialStorePreviewRequested();
            QTest::qWait(100);
            if (!check.evaluate().toBool() || check.hasError() || store.stops) {
                std::fprintf(stderr, "Store page did not reopen: %s, stops=%d\n",
                             qPrintable(check.error().toString()), store.stops);
                return 1;
            }
            emit store.showPicker(QStringLiteral("store-picker"), QStringList(), false);
            QTest::qWait(700);
            QQmlExpression picker(qmlContext(root), root,
                                  QStringLiteral("pageStack.depth === 4 && pageStack.currentPage !== storePage"));
            if (!picker.evaluate().toBool() || picker.hasError()) {
                std::fprintf(stderr, "Store picker did not open: %s\n", qPrintable(picker.error().toString()));
                return 1;
            }
            emit probe.officialStorePreviewRequested();
            QTest::qWait(700);
            if (!check.evaluate().toBool() || store.canceledToken != QLatin1String("store-picker")) {
                std::fprintf(stderr, "Store picker was not canceled on return\n");
                return 1;
            }
            view.resize(854, 480);
            if (QQuickItem *rootItem = qobject_cast<QQuickItem *>(root))
                rootItem->setSize(QSizeF(854, 480));
            QObject *storePage = root->property("storePage").value<QObject *>();
            QQuickItem *pageItem = qobject_cast<QQuickItem *>(storePage);
            if (!pageItem) return 1;
            QTest::qWait(100);
            QQmlExpression landscape(qmlContext(root), root,
                QStringLiteral("storePage.width > storePage.height && "
                               "storePage.allowedOrientations === window.auroraOrientations()"));
            auto *surface = storePage->findChild<QQuickItem *>(QStringLiteral("embeddedPreviewSurface"));
            if (!landscape.evaluate().toBool() || landscape.hasError() || !surface ||
                surface->width() != pageItem->width() || surface->height() != pageItem->height()) {
                std::fprintf(stderr, "Store page did not adapt to landscape: %s\n",
                             qPrintable(landscape.error().toString()));
                return 1;
            }
            emit store.showPicker(QStringLiteral("landscape-picker"), QStringList(), false);
            QTest::qWait(700);
            QQmlExpression landscapePicker(qmlContext(root), root,
                QStringLiteral("pageStack.depth === 4 && pageStack.currentPage !== storePage && "
                               "pageStack.currentPage.width > pageStack.currentPage.height && "
                               "pageStack.currentPage.allowedOrientations === window.auroraOrientations()"));
            if (!landscapePicker.evaluate().toBool() || landscapePicker.hasError()) {
                QQmlExpression details(qmlContext(root), root,
                    QStringLiteral("pageStack.depth + ' ' + pageStack.currentPage.width + 'x' + "
                                   "pageStack.currentPage.height + ' orientations=' + allowedOrientations"));
                std::fprintf(stderr, "Store picker did not adapt to landscape: %s (%s)\n",
                             qPrintable(landscapePicker.error().toString()), qPrintable(details.evaluate().toString()));
                return 1;
            }
            emit probe.officialStorePreviewRequested();
            QTest::qWait(700);
            if (!check.evaluate().toBool() || store.canceledToken != QLatin1String("landscape-picker")) {
                std::fprintf(stderr, "Landscape Store picker was not canceled on return\n");
                return 1;
            }
            QQmlExpression back(qmlContext(root), root, QStringLiteral("pageStack.navigateBack(PageStackAction.Animated)"));
            back.evaluate();
            if (back.hasError() || store.stops) {
                std::fprintf(stderr, "Store page stopped during back transition: %s, stops=%d\n",
                             qPrintable(back.error().toString()), store.stops);
                return 1;
            }
            QTest::qWait(800);
            if (store.backs != 1 || store.stops || store.paused) {
                std::fprintf(stderr, "Store Back was not sent, or stopped Store: backs=%d stops=%d\n",
                             store.backs, store.stops);
                return 1;
            }
            if (!glassFillsPage() || !glass->isVisible() || glass->width() <= glass->height()) {
                std::fprintf(stderr, "Store fallback glass did not fill the visible landscape Back page\n");
                return 1;
            }
            emit store.gestureBackResult(0);
            emit store.frameChanged();
            QTest::qWait(5500);
            if (!check.evaluate().toBool() || store.stops || store.paused) {
                std::fprintf(stderr, "Handled Store Back did not return to Store\n");
                return 1;
            }
            back.evaluate();
            QTest::qWait(800);
            if (store.backs != 2 || back.hasError()) return 1;
            emit store.gestureBackResult(1);
            QTest::qWait(800);
            QQmlExpression returned(qmlContext(root), root,
                                    QStringLiteral("!storePage && !storeBackPage && pageStack.depth === 1"));
            if (!returned.evaluate().toBool() || returned.hasError() || store.stops || !store.paused ||
                store.autoCloseRequests != 1) {
                std::fprintf(stderr, "Store did not return to manager: %s, stops=%d paused=%d\n",
                             qPrintable(returned.error().toString()), store.stops, store.paused);
                return 1;
            }
            store.downloads = {QVariantMap{{QStringLiteral("title"), QStringLiteral("Example")},
                                           {QStringLiteral("text"), QStringLiteral("Downloading")},
                                           {QStringLiteral("max"), 100}, {QStringLiteral("progress"), 25},
                                           {QStringLiteral("indeterminate"), false}}};
            emit store.storeDownloadsChanged();
            QCoreApplication::processEvents();
            if (root->findChild<QObject *>(QStringLiteral("libraryDownloadItem"))) {
                std::fprintf(stderr, "Third-party store download showed a temporary card\n");
                return 1;
            }
            store.downloads = {QVariantMap{{QStringLiteral("title"), QStringLiteral("Example")},
                                           {QStringLiteral("text"), QString()},
                                           {QStringLiteral("max"), 0}, {QStringLiteral("progress"), 0},
                                           {QStringLiteral("indeterminate"), true}}};
            emit store.storeDownloadsChanged();
            QCoreApplication::processEvents();
            if (root->findChild<QObject *>(QStringLiteral("libraryDownloadItem"))) {
                std::fprintf(stderr, "Indeterminate third-party download showed a temporary card\n");
                return 1;
            }
            store.downloads = {QVariantMap{{QStringLiteral("title"), QStringLiteral("Example")},
                                           {QStringLiteral("text"), QStringLiteral("Complete")},
                                           {QStringLiteral("max"), 100}, {QStringLiteral("progress"), 100},
                                           {QStringLiteral("indeterminate"), false}}};
            emit store.storeDownloadsChanged();
            store.downloads.clear();
            emit store.storeDownloadsChanged();
            QCoreApplication::processEvents();
            probe.setBusy(true);
            QCoreApplication::processEvents();
            if (root->findChild<QObject *>(QStringLiteral("libraryDownloadItem"))) return 1;
            const int installedBefore = libraryApps(root).size();
            probe.addApp(QStringLiteral("org.example.new"));
            if (libraryApps(root).size() != installedBefore + 1 ||
                root->findChild<QObject *>(QStringLiteral("libraryDownloadItem"))) {
                std::fprintf(stderr, "Installed card did not appear without a temporary card\n");
                return 1;
            }
            emit probe.libraryAppAddedNotice(QStringLiteral("org.example.new"));
            probe.setBusy(false);
            QCoreApplication::processEvents();
            if (root->findChild<QObject *>(QStringLiteral("libraryDownloadItem"))) return 1;
            emit probe.officialStorePreviewRequested();
            QTest::qWait(700);
            if (!check.evaluate().toBool() || store.stops || store.paused || store.autoCloseCancels < 2) {
                std::fprintf(stderr, "Store did not resume after returning to manager\n");
                return 1;
            }
            const int opensBeforeRestart = probe.storeOpenCount;
            emit store.storeAutoCloseInterrupted();
            probe.setPreviewRunning(false);
            if (probe.storeOpenCount != opensBeforeRestart + 1) {
                std::fprintf(stderr, "Reopening Store during shutdown did not restart it\n");
                return 1;
            }
            back.evaluate();
            QTest::qWait(800);
            emit store.showPicker(QStringLiteral("during-back"), QStringList(), false);
            QTest::qWait(700);
            if (!picker.evaluate().toBool() || store.backs != 3) {
                std::fprintf(stderr, "Store picker did not interrupt Back frame wait\n");
                return 1;
            }
            emit store.gestureBackResult(0);
            emit probe.officialStorePreviewRequested();
            QTest::qWait(700);
            if (!check.evaluate().toBool() || store.canceledToken != QLatin1String("during-back") ||
                store.backs != 3) {
                std::fprintf(stderr, "Returning from Store picker incorrectly sent Back\n");
                return 1;
            }
            emit store.showPicker(QStringLiteral("background-picker"), QStringList(), false);
            QTest::qWait(700);
            emit store.appBackgrounded();
            QTest::qWait(800);
            if (!returned.evaluate().toBool() || store.stops || !store.paused || store.autoCloseRequests != 2 ||
                store.canceledToken != QLatin1String("background-picker")) {
                std::fprintf(stderr, "Late Store background did not dismiss picker and return to manager\n");
                return 1;
            }
            QObject *launcher = root->findChild<QObject *>(QStringLiteral("launcherPage"));
            if (!launcher || !launcher->setProperty("section", 1)) return 1;
            emit probe.officialStorePreviewRequested();
            QTest::qWait(700);
            emit store.appBackgrounded();
            QTest::qWait(800);
            if (!returned.evaluate().toBool() || store.autoCloseRequests != 2) {
                std::fprintf(stderr, "Store close was requested outside the library\n");
                return 1;
            }
            if (!launcher->setProperty("section", 0)) return 1;
            QTest::qWait(100);
            if (store.autoCloseRequests != 3) {
                std::fprintf(stderr, "Store close was not requested after opening the library\n");
                return 1;
            }
            return 0;
        }
        if (argc == 3 && (QByteArray(argv[2]) == "--detailed-log-only" ||
                          QByteArray(argv[2]) == "--log-switch-only")) {
            auto prompt = root->findChild<QQuickItem *>(QStringLiteral("installConfirmation"));
            if (!prompt || !prompt->parentItem()) return 1;
            probe.setVisible(false);
            if (!prompt->parentItem()->setProperty("section", 0)) return 1;
            return checkDetailedLog(root, probe, view, QByteArray(argv[2]) == "--log-switch-only") ? 0 : 1;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--translation-only") {
            QObject *button = root->findChild<QObject *>(QStringLiteral("installApk"));
            auto *bar = root->findChild<QQuickItem *>(QStringLiteral("managerAppBar"));
            auto *launcher = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            if (!bar || !launcher) return 1;
            const int wideWidth = int(bar->property("allLabelsWidth").toReal()) + 2;
            view.resize(wideWidth, 854);
            launcher->setSize(QSizeF(wideWidth, 854));
            QCoreApplication::processEvents();
            QObject *notes = root->findChild<QObject *>(QStringLiteral("managerReleaseNotes"));
            QObject *nativeUi = root->findChild<QObject *>(QStringLiteral("nativeUiEnabled"));
            if (!button || button->property("text").toString() !=
                QString::fromUtf8("Добавить APK") || !nativeUi ||
                nativeUi->property("text").toString() != QString::fromUtf8("Дополнительные элементы Авроры") ||
                !nativeUi->property("description").toString().startsWith(
                    QString::fromUtf8("Использовать дополнительные элементы управления")) ||
                nativeUi->property("description").toString().contains(QStringLiteral("WebView")) || !notes ||
                notes->property("releaseNotes").toString() != QString::fromUtf8(
                    "- добавлен встроенный магазин: поиск и загрузка приложений из Google Play🛒\n"
                    "- полностью новый дизайн💅\n"
                    "- обновление и удаление приложений, больше не нужно переустанавливать пакеты .rpm🥳\n"
                    "- seems faster (c)")) return 1;
            return 0;
        }
        auto prompt = root->findChild<QQuickItem *>(QStringLiteral("installConfirmation"));
        auto cancel = root->findChild<QQuickItem *>(QStringLiteral("cancelInstall"));
        auto confirm = root->findChild<QQuickItem *>(QStringLiteral("confirmInstall"));
        auto scroll = root->findChild<QQuickItem *>(QStringLiteral("installConfirmationScroll"));
        auto warning = root->findChild<QQuickItem *>(QStringLiteral("installWarning"));
        auto confirmationSplit = root->findChild<QQuickItem *>(QStringLiteral("installConfirmationSplitView"));
        auto confirmationPane = root->findChild<QQuickItem *>(QStringLiteral("installConfirmationPane"));
        auto confirmationDialog = root->findChild<QQuickItem *>(QStringLiteral("installConfirmationDialog"));
        if (!probe.uiReady || !prompt || !cancel || !confirm || !scroll || !warning ||
            !confirmationSplit || !confirmationPane || !confirmationDialog ||
            !prompt->isVisible() || !prompt->parentItem() ||
            !prompt->parentItem()->property("__silica_page").isValid() ||
            confirmationSplit->property("count").toInt() != 2 ||
            confirmationSplit->property("lastActiveItem").value<QQuickItem *>() != confirmationPane ||
            confirmationDialog->property("forwardNavigation").toBool() ||
            !splitActionBarFits(confirmationDialog->findChild<QQuickItem *>(QStringLiteral("installConfirmationBar"))) ||
            warning->property("text").toString().isEmpty()) {
            std::fprintf(stderr, "Confirmation or current page not ready\n");
            return 1;
        }

        QQuickItem *page = prompt->parentItem();
        QObject *addApk = root->findChild<QObject *>(QStringLiteral("installApk"));
        if (!addApk || root->findChild<QObject *>(QStringLiteral("addApkToLibrary")) ||
            !root->findChild<QObject *>(QStringLiteral("managerAppBar"))) {
            std::fprintf(stderr, "Library add action is missing from the AppBar\n");
            return 1;
        }
        QQuickItem *mainScroll = root->findChild<QQuickItem *>(QStringLiteral("mainScroll"));
        QQuickItem *appBar = root->findChild<QQuickItem *>(QStringLiteral("managerAppBar"));
        QQuickItem *store = root->findChild<QQuickItem *>(QStringLiteral("openOfficialStore"));
        QQuickItem *checkUpdates = root->findChild<QQuickItem *>(QStringLiteral("checkPlayStoreUpdates"));
        QObject *updatesAnimation = root->findChild<QObject *>(QStringLiteral("checkPlayStoreUpdatesAnimation"));
        QQuickItem *logButton = root->findChild<QQuickItem *>(QStringLiteral("openLogSection"));
        QQuickItem *settingsButton = root->findChild<QQuickItem *>(QStringLiteral("openSettingsSection"));
        if (!mainScroll || !mainScroll->clip() || !appBar || !store || !checkUpdates || !updatesAnimation || !logButton ||
            !settingsButton ||
            root->findChild<QObject *>(QStringLiteral("checkPlayStoreUpdatesBlocker")) ||
            root->findChild<QObject *>(QStringLiteral("navigationBackground")) ||
            root->findChild<QObject *>(QStringLiteral("mainPulleyMenu"))) {
            std::fprintf(stderr, "App bar layout or content clipping is missing\n");
            return 1;
        }
        const int narrowBarWidth = int(appBar->property("navigationLabelsWidth").toReal()) - 1;
        view.resize(narrowBarWidth, 854);
        page->setSize(QSizeF(narrowBarWidth, 854));
        QTest::qWait(50);
        if (!QMetaObject::invokeMethod(checkUpdates, "clicked") || probe.updatesCheckCount != 1) return 1;
        if (!fitsHorizontally(store, appBar) || !fitsHorizontally(checkUpdates, appBar) ||
            checkUpdates->mapToItem(appBar, QPointF()).x() <= store->mapToItem(appBar, QPointF()).x())
            return 1;
        probe.setPlayStoreBusy(true);
        probe.setBusy(true);
        auto *apkItem = qobject_cast<QQuickItem *>(addApk);
        auto *apkAccessible = QAccessible::queryAccessibleInterface(addApk);
        QQmlExpression apkOpacity(qmlContext(addApk), addApk, QStringLiteral("icon.parent.parent.opacity"));
        if (!apkItem || apkItem->isEnabled() || apkOpacity.evaluate().toReal() != 1 ||
            apkOpacity.hasError() || !apkAccessible || !apkAccessible->state().disabled) return 1;
        apkItem->forceActiveFocus();
        if (apkItem->hasActiveFocus() || !click(apkItem) ||
            root->findChild<QObject *>(QStringLiteral("apkPickerPane"))) return 1;
        if (!store->isEnabled() || !checkUpdates->isEnabled() ||
            !QMetaObject::invokeMethod(checkUpdates, "clicked") || probe.updatesCheckCount != 2) return 1;
        probe.setPlayStoreUpdatesBusy(true);
        QTest::qWait(50);
        if (!checkUpdates->isEnabled() ||
            !updatesAnimation->property("running").toBool() ||
            !QMetaObject::invokeMethod(checkUpdates, "clicked") || probe.updatesCheckCount != 2 ||
            probe.updatesCancelCount != 1) return 1;
        if (!checkUpdates->isEnabled() || updatesAnimation->property("running").toBool()) return 1;
        probe.setPlayStoreBusy(false);
        probe.setBusy(false);
        if (!checkUpdates->isEnabled() || updatesAnimation->property("running").toBool() ||
            !QMetaObject::invokeMethod(checkUpdates, "clicked") || probe.updatesCheckCount != 3 ||
            probe.updatesCancelCount != 1) return 1;
        if (addApk->property("text").toString().length() != 0 ||
            addApk->property("context").toString() != QStringLiteral("Add APK") ||
            store->property("text").toString().length() != 0 ||
            store->property("context").toString() != QStringLiteral("Store") ||
            !settingsButton->property("text").toString().isEmpty() ||
            settingsButton->property("context").toString() != QStringLiteral("Settings")) {
            std::fprintf(stderr, "App bar labels and contexts are incorrect at narrow width\n");
            return 1;
        }
        const int wideBarWidth = int(appBar->property("allLabelsWidth").toReal()) + 2;
        view.resize(wideBarWidth, 480);
        page->setSize(QSizeF(wideBarWidth, 480));
        QTest::qWait(50);
        if (!fitsHorizontally(store, appBar) || !fitsHorizontally(checkUpdates, appBar) ||
            checkUpdates->mapToItem(appBar, QPointF()).x() <= store->mapToItem(appBar, QPointF()).x())
            return 1;
        if (addApk->property("text").toString() != QStringLiteral("Add APK") ||
            !addApk->property("context").toString().isEmpty() ||
            store->property("text").toString() != QStringLiteral("Store") ||
            !store->property("context").toString().isEmpty() ||
            settingsButton->property("text").toString() != QStringLiteral("Settings") ||
            !settingsButton->property("context").toString().isEmpty()) {
            std::fprintf(stderr, "App bar labels and contexts are incorrect at wide width\n");
            return 1;
        }
        view.resize(480, 854);
        QCoreApplication::processEvents();
        probe.setBusy(true);
        if (!page->property("busy").toBool()) return 1;
        probe.setBusy(false);
        if (page->property("busy").toBool()) return 1;
        if (root->property("allowedOrientations") != page->property("allowedOrientations") ||
            page->property("_allowedOrientations") != page->property("allowedOrientations")) {
            std::fprintf(stderr, "Confirmation is restricted by window orientation\n");
            return 1;
        }
        struct LayoutCase { int angle; int width; int height; };
        for (const LayoutCase &layout : {
                 LayoutCase{0, 480, 854}, LayoutCase{90, 854, 480},
                 LayoutCase{180, 480, 854}, LayoutCase{270, 854, 480},
                 LayoutCase{90, 320, 240}}) {
            page->setRotation(layout.angle);
            page->setWidth(layout.width);
            page->setHeight(layout.height);
            QCoreApplication::processEvents();
            if (prompt->parentItem() != page || prompt->width() != page->width() ||
                prompt->height() != page->height() || !fits(cancel, confirmationPane) ||
                !fits(confirm, confirmationPane) || scroll->height() <= 0 ||
                !splitActionBarFits(confirmationDialog->findChild<QQuickItem *>(QStringLiteral("installConfirmationBar"))) ||
                (layout.width > layout.height
                    ? confirmationPane->width() >= prompt->width() || confirmationPane->width() <= 0
                    : qAbs(confirmationPane->width() - prompt->width()) > 1)) {
                std::fprintf(stderr, "Invalid confirmation geometry at %d degrees\n", layout.angle);
                return 1;
            }
        }
        for (const auto &decision : {qMakePair(QStringLiteral("confirmInstall"), 1),
                                     qMakePair(QStringLiteral("cancelInstall"), 0)}) {
            auto *button = root->findChild<QQuickItem *>(decision.first);
            probe.answer = -1;
            if (!button || !click(button)) return 1;
            QTest::qWait(100);
            if (probe.answer != decision.second || probe.answerToken != QStringLiteral("test") ||
                prompt->isVisible()) {
                std::fprintf(stderr, "Installation decision was not delivered\n");
                return 1;
            }
            probe.setVisible(true);
            QTest::qWait(100);
        }
        confirmationSplit = root->findChild<QQuickItem *>(QStringLiteral("installConfirmationSplitView"));
        if (!confirmationSplit) return 1;
        probe.answer = -1;
        QQmlExpression dismissConfirmation(qmlContext(confirmationSplit), confirmationSplit,
                                           QStringLiteral("pop()"));
        dismissConfirmation.evaluate();
        QTest::qWait(500);
        if (dismissConfirmation.hasError() || probe.answer != 0 ||
            probe.answerToken != QStringLiteral("test") || prompt->isVisible()) {
            std::fprintf(stderr, "Back navigation did not cancel installation\n");
            return 1;
        }
        probe.setVisible(true);
        QTest::qWait(100);
        QQmlExpression push(qmlContext(root), root,
            QStringLiteral("pageStack.push(Qt.createQmlObject('import QtQuick 2.0; import Sailfish.Silica 1.0; Page { allowedOrientations: Orientation.All }', pageStack), {}, PageStackAction.Immediate)"));
        push.evaluate();
        if (push.hasError()) {
            std::fprintf(stderr, "%s\n", qPrintable(push.error().toString()));
            return 1;
        }
        QCoreApplication::processEvents();
        if (!prompt->parentItem() || prompt->parentItem() == page ||
            !prompt->parentItem()->property("__silica_page").isValid()) {
            std::fprintf(stderr, "Confirmation did not follow the current page\n");
            return 1;
        }
        emit probe.externalInstallNotice();
        QCoreApplication::processEvents();
        QObject *installNotice = root->findChild<QObject *>(QStringLiteral("coverActionBanner"));
        if (prompt->parentItem() != page || !installNotice ||
            installNotice->property("previewBody").toString() != QStringLiteral("test")) {
            std::fprintf(stderr, "Error notice did not return to the library page\n");
            return 1;
        }
        probe.setVisible(false);
        QQmlExpression allOrientations(qmlContext(root), root,
                                       QStringLiteral("window.auroraOrientations()"));
        bool orientationValueOk = false;
        const int expectedAuroraOrientations =
            allOrientations.evaluate().toInt(&orientationValueOk);
        if (prompt->isVisible() || !orientationValueOk ||
            root->property("allowedOrientations").toInt() != expectedAuroraOrientations) return 1;
        QQuickItem *appItem = libraryApp(root, QStringLiteral("org.example.other"));
        if (!appItem) {
            std::fprintf(stderr, "Library list does not contain the example app\n");
            return 1;
        }
        QObject *storeMenu = root->findChild<QObject *>(QStringLiteral("openOfficialStore"));
        bool hasAuroraStore = false;
        const int previousStoreOpenCount = probe.storeOpenCount;
        const QVariantList libraryModels = page->property("apps").toList();
        for (const QVariant &app : libraryModels)
            if (app.toMap().value(QStringLiteral("package")).toString() == QLatin1String("com.aurora.store"))
                hasAuroraStore = true;
        if (libraryModels.size() != 8 || !hasAuroraStore ||
            libraryApps(root).size() != 8 || !storeMenu ||
            !QMetaObject::invokeMethod(storeMenu, "clicked") || probe.storeOpenCount != previousStoreOpenCount) {
            std::fprintf(stderr, "Library list is incorrect\n");
            return 1;
        }
        QObject *catalogSplitView = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
        if (!catalogSplitView || catalogSplitView->property("count").toInt() != 2 ||
            !root->findChild<QQuickItem *>(QStringLiteral("playStorePage"))) {
            std::fprintf(stderr, "Store action did not open the catalog in SplitView\n");
            return 1;
        }
        QQmlExpression closeCatalog(qmlContext(page), page,
                                   QStringLiteral("closeCatalogPage(Aurora.SplitView.Immediate)"));
        closeCatalog.evaluate();
        if (closeCatalog.hasError() || catalogSplitView->property("count").toInt() != 1) return 1;
        QObject *icon = appItem->findChild<QObject *>(QStringLiteral("libraryAppIcon"));
        QObject *title = appItem->findChild<QObject *>(QStringLiteral("libraryAppTitle"));
        QTest::qWait(100);
        if (!icon || icon->property("status").toInt() != 1 || !title ||
            title->property("text").toString() != QStringLiteral("Example") ||
            containsText(appItem, QStringLiteral("org.example.other")) ||
            containsText(appItem, QStringLiteral("In library"))) {
            std::fprintf(stderr, "Library card still shows the package ID or library status\n");
            return 1;
        }
        auto grid = root->findChild<QQuickItem *>(QStringLiteral("libraryGrid"));
        auto *group = libraryGroup(root, QStringLiteral("A"));
        auto *appsRepeater = group ? group->findChild<QObject *>(QStringLiteral("installedAppsRepeater")) : nullptr;
        QQuickItem *first = nullptr;
        QQuickItem *second = nullptr;
        QQuickItem *third = nullptr;
        if (appsRepeater) {
            QMetaObject::invokeMethod(appsRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, first), Q_ARG(int, 0));
            QMetaObject::invokeMethod(appsRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, second), Q_ARG(int, 1));
            QMetaObject::invokeMethod(appsRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, third), Q_ARG(int, 2));
        }
        QQmlExpression expectedColumns(qmlContext(page), page,
            QStringLiteral("Math.max(1, Math.floor((libraryGrid.width + libraryGrid.spacing) / "
                           "(libraryGrid.minimumCardWidth + libraryGrid.spacing)))"));
        if (!grid || !first || !second || !third || expectedColumns.hasError() ||
            grid->property("columns").toInt() != expectedColumns.evaluate().toInt() ||
            grid->x() <= 0 || grid->width() >= page->width()) {
            std::fprintf(stderr, "Library grid layout is incorrect (x=%.0f y=%.0f width=%.0f page=%.0f)\n",
                         grid ? grid->x() : -1, grid ? grid->y() : -1,
                         grid ? grid->width() : -1, page->width());
            return 1;
        }
        const qreal originalGridWidth = grid->width();
        const qreal spacing = grid->property("spacing").toReal();
        const qreal minimumCardWidth = grid->property("minimumCardWidth").toReal();
        QQmlExpression expectedSpacing(qmlContext(page), page, QStringLiteral("2 * Theme.paddingLarge"));
        QQmlExpression expectedCardWidth(qmlContext(page), page,
            QStringLiteral("(Theme.iconSizeMedium + Theme.paddingMedium + importWidthLabel.implicitWidth + "
                           "3 * Theme.itemSizeExtraSmall + 5 * Theme.paddingSmall) / (1.75 * 1.25)"));
        const qreal spacingValue = expectedSpacing.evaluate().toReal();
        const qreal cardWidthValue = expectedCardWidth.evaluate().toReal();
        if (expectedSpacing.hasError() || expectedCardWidth.hasError() ||
            qAbs(spacing - spacingValue) > 0.1 || qAbs(minimumCardWidth - cardWidthValue) > 0.1) {
            std::fprintf(stderr, "Library card spacing or width is incorrect\n");
            return 1;
        }
        const int originalColumns = grid->property("columns").toInt();
        grid->setWidth(originalGridWidth + minimumCardWidth + spacing);
        QCoreApplication::processEvents();
        const int widerColumns = grid->property("columns").toInt();
        grid->setWidth(originalGridWidth);
        QCoreApplication::processEvents();
        if (widerColumns <= originalColumns ||
            grid->property("columns").toInt() != expectedColumns.evaluate().toInt()) {
            std::fprintf(stderr, "Library grid did not add columns as page width increased\n");
            return 1;
        }
        const qreal wideGridWidth = 2 * minimumCardWidth + spacing;
        grid->setWidth(wideGridWidth);
        QTest::qWait(100);
        if (spacing <= 0 || grid->property("columns").toInt() != 2 ||
            qAbs(first->width() - minimumCardWidth) > 1 ||
            second->x() <= first->x() || second->y() != first->y() ||
            qAbs(second->x() - first->x() - first->width() - spacing) > 1 ||
            third->x() != first->x() ||
            qAbs(third->y() - first->y() - qMax(first->height(), second->height()) - spacing) > 1) {
            std::fprintf(stderr, "Wide library grid layout is incorrect\n");
            return 1;
        }
        QObject *gridMenu = root->findChild<QObject *>(QStringLiteral("libraryAppActionsMenu"));
        const qreal thirdInitialY = third->y();
        if (!gridMenu || !QMetaObject::invokeMethod(first, "openContextMenu")) return 1;
        QTest::qWait(300);
        if (!gridMenu->property("active").toBool() || third->y() <= thirdInitialY + 1 ||
            !QMetaObject::invokeMethod(gridMenu, "close")) {
            std::fprintf(stderr, "Context menu did not expand the library grid\n");
            return 1;
        }
        QTest::qWait(300);
        if (qAbs(third->y() - thirdInitialY) > 1) return 1;
        const qreal narrowGridWidth = minimumCardWidth + spacing / 2;
        grid->setWidth(narrowGridWidth);
        QTest::qWait(100);
        if (grid->property("columns").toInt() != 1 ||
            qAbs(first->width() - minimumCardWidth) > 1 ||
            second->x() != first->x() || second->y() <= first->y()) {
            std::fprintf(stderr, "Narrow library grid layout is incorrect\n");
            return 1;
        }
        grid->setWidth(3 * minimumCardWidth + 2 * spacing);
        QTest::qWait(100);
        if (grid->property("columns").toInt() != 3 ||
            qAbs(appItem->width() - minimumCardWidth) > 1) {
            std::fprintf(stderr, "Library cards stretched to the full panel width\n");
            return 1;
        }
        grid->setWidth(narrowGridWidth - spacing);
        QTest::qWait(100);
        if (qAbs(appItem->width() - minimumCardWidth) > 1) {
            std::fprintf(stderr, "Library card size changed in a narrow panel\n");
            return 1;
        }
        grid->setWidth(originalGridWidth);
        QCoreApplication::processEvents();
        QQuickItem *primaryAction = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppPrimaryAction"));
        QQuickItem *deleteAction = root->findChild<QQuickItem *>(QStringLiteral("libraryAppDelete"));
        QQuickItem *infoAction = root->findChild<QQuickItem *>(QStringLiteral("libraryAppInfo"));
        QQuickItem *cardTouch = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppTouchArea"));
        QObject *actionsMenu = root->findChild<QObject *>(QStringLiteral("libraryAppActionsMenu"));
        QQuickItem *updateAction = appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppUpdate"));
        QQuickItem *iconItem = qobject_cast<QQuickItem *>(icon);
        QQuickItem *titleItem = qobject_cast<QQuickItem *>(title);
        QObject *background = appItem->findChild<QObject *>(QStringLiteral("libraryAppBackground"));
        if (!primaryAction || !deleteAction || !infoAction || !cardTouch || !actionsMenu ||
            !updateAction || updateAction->isVisible() ||
            primaryAction->property("backgroundColor").value<QColor>().alpha() != 0 ||
            !titleItem || !iconItem || !background || background->property("color").value<QColor>().alpha() != 0 ||
            !fits(iconItem, primaryAction) || !fits(titleItem, primaryAction) ||
            qAbs(titleItem->mapToItem(appItem, QPointF(0, titleItem->height() / 2)).y() -
                 primaryAction->mapToItem(appItem, QPointF(0, primaryAction->height() / 2)).y()) > 1 ||
            QMetaObject::invokeMethod(appItem, "clicked") ||
            !primaryAction->property("text").toString().isEmpty() ||
            primaryAction->property("actionIconSource").toString() != QStringLiteral("image://theme/icon-m-add-to-grid") ||
            deleteAction->property("text").toString() != QStringLiteral("Delete") ||
            infoAction->property("text").toString() != QStringLiteral("App info")) {
            std::fprintf(stderr, "Library action buttons or initial Install state are missing\n");
            return 1;
        }
        const QString updatePackage = libraryModels.first().toMap().value(QStringLiteral("package")).toString();
        probe.setPlayStoreUpdates({{updatePackage, 2}});
        QCoreApplication::processEvents();
        if (updateAction->isVisible()) return 1;
        probe.standaloneStatusState = 0;
        if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState") || updateAction->isVisible()) return 1;
        probe.standaloneStatusState = 2;
        if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState")) return 1;
        probe.updatePackage.clear();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                          updateAction->mapToScene(QPointF(updateAction->width() / 2,
                                                           updateAction->height() / 2)).toPoint());
        QCoreApplication::processEvents();
        if (!updateAction->isVisible() || !fits(updateAction, appItem) || probe.updatePackage != updatePackage) {
            std::fprintf(stderr, "Library update action is missing or targets the wrong app\n");
            return 1;
        }
        view.resize(854, 480);
        QCoreApplication::processEvents();
        if (!fits(updateAction, appItem) || !fits(primaryAction, appItem)) {
            std::fprintf(stderr, "Library update actions do not fit in landscape\n");
            return 1;
        }
        view.resize(480, 854);
        QCoreApplication::processEvents();
        if (!fits(updateAction, appItem) || !fits(primaryAction, appItem)) {
            std::fprintf(stderr, "Library update actions do not fit in portrait\n");
            return 1;
        }
        probe.setPlayStoreBusy(true);
        if (updateAction->isEnabled()) return 1;
        probe.setPlayStoreBusy(false);
        probe.standaloneStatusState = 1;
        if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState") || updateAction->isVisible()) return 1;
        probe.setPlayStoreUpdates({});
        probe.standaloneStatusState = 0;
        if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState") ||
            primaryAction->isEnabled() ||
            primaryAction->property("actionIconSource").toString() != QStringLiteral("image://theme/icon-m-warning")) {
            std::fprintf(stderr, "Delete was visible despite an unknown standalone status\n");
            return 1;
        }
        probe.rpmAction.clear();
        probe.openedPackage.clear();
        QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier,
                          iconItem->mapToScene(QPointF(iconItem->width() / 2, iconItem->height() / 2)).toPoint());
        QCoreApplication::processEvents();
        if (!probe.rpmAction.isEmpty() || !probe.openedPackage.isEmpty()) return 1;
        probe.standaloneStatusState = 1;
        if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState")) return 1;
        mainScroll->setProperty("contentY", 0);
        for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
            view.resize(size);
            QTest::qWait(100);
            if (!fits(iconItem, primaryAction) || !fits(titleItem, primaryAction)) return 1;
            probe.rpmAction.clear();
            const QPoint holdPosition = titleItem->mapToScene(
                QPointF(titleItem->width() / 2, titleItem->height() / 2)).toPoint();
            QTest::mousePress(&view, Qt::LeftButton, Qt::NoModifier, holdPosition);
            QCoreApplication::processEvents();
            if (background->property("color").value<QColor>().alpha() == 0) {
                std::fprintf(stderr, "Library card is not highlighted while pressed\n");
                return 1;
            }
            QTest::qWait(1200);
            QTest::mouseRelease(&view, Qt::LeftButton, Qt::NoModifier, holdPosition);
            QCoreApplication::processEvents();
            if (background->property("color").value<QColor>().alpha() != 0 ||
                !actionsMenu->property("active").toBool() || !deleteAction->isVisible() ||
                !infoAction->isVisible() || !probe.rpmAction.isEmpty() ||
                !QMetaObject::invokeMethod(actionsMenu, "close")) {
                std::fprintf(stderr, "Long press did not open the library actions without launching\n");
                return 1;
            }
            QTest::qWait(300);
            for (QQuickItem *target : {iconItem, titleItem}) {
                probe.rpmAction.clear();
                probe.rpmPackage.clear();
                const QPoint position = target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
                QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, position);
                QCoreApplication::processEvents();
                if (probe.rpmAction != QStringLiteral("install") ||
                    probe.rpmPackage != QStringLiteral("org.example.other")) {
                    std::fprintf(stderr, "App icon or title did not trigger Install\n");
                    return 1;
                }
            }
        }
        view.resize(480, 854);
        if (!probe.cacheStatusPackage.isEmpty()) {
            std::fprintf(stderr, "Library checked the RPM cache without an install request\n");
            return 1;
        }
        if (!QMetaObject::invokeMethod(primaryAction, "clicked") ||
            probe.rpmAction != QStringLiteral("install") || probe.rpmPackage != QStringLiteral("org.example.other")) {
            std::fprintf(stderr, "Install action was not selected for an uninstalled app\n");
            return 1;
        }
        probe.standaloneStatusState = 2;
        if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState") ||
            primaryAction->property("actionIconSource").toString() != QStringLiteral("image://theme/icon-m-play") ||
            appItem->findChild<QQuickItem *>(QStringLiteral("libraryAppPrimaryActionIcon"))->isVisible()) {
            std::fprintf(stderr, "Installed standalone action did not switch to Launch or hide Delete\n");
            return 1;
        }
        if (!QMetaObject::invokeMethod(appItem, "openContextMenu")) return 1;
        QTest::qWait(300);
        if (!actionsMenu->property("active").toBool() || !infoAction->isVisible() ||
            deleteAction->isVisible() || !QMetaObject::invokeMethod(actionsMenu, "close")) return 1;
        QTest::qWait(300);
        for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
            view.resize(size);
            QTest::qWait(100);
            for (QQuickItem *target : {iconItem, titleItem}) {
                probe.openedPackage.clear();
                const QPoint position = target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint();
                QTest::mouseClick(&view, Qt::LeftButton, Qt::NoModifier, position);
                QCoreApplication::processEvents();
                if (probe.openedPackage != QStringLiteral("org.example.other")) {
                    std::fprintf(stderr, "App icon or title did not trigger Launch\n");
                    return 1;
                }
            }
        }
        view.resize(480, 854);
        probe.standaloneStatusState = 1;
        probe.openedPackage.clear();
        if (!QMetaObject::invokeMethod(appItem, "refreshStandaloneState")) return 1;
        {
            auto *split = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
            auto *library = root->findChild<QQuickItem *>(QStringLiteral("libraryPane"));
            auto *manager = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            if (!split || !library || !manager) return 1;
            for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
                view.resize(size);
                manager->setSize(size);
                QTest::qWait(100);
                if (!selectLibraryAction(root, appItem, QStringLiteral("libraryAppDelete"))) return 1;
                QTest::qWait(500);
                auto *pane = root->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryPane"));
                auto *dialog = pane ? pane->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryDialog")) : nullptr;
                auto *warning = pane ? pane->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryWarning")) : nullptr;
                auto *removeButton = pane ? pane->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryButton")) : nullptr;
                if (!pane || !dialog || !warning || !removeButton || split->property("count").toInt() != 2 ||
                    split->property("lastActiveItem").value<QQuickItem *>() != pane ||
                    pane->property("depth").toInt() != 1 ||
                    pane->property("forwardNavigation").toBool() ||
                    dialog->property("pageStack").value<QObject *>() != pane ||
                    !fitsHorizontally(warning, pane) || !fitsHorizontally(removeButton, pane) ||
                    !removeButton->isEnabled() || !dialog->property("canAccept").toBool() ||
                    !splitActionBarFits(dialog->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryBar")))) return 1;
                auto *cancelRemoval = pane->findChild<QQuickItem *>(QStringLiteral("cancelRemoveFromLibrary"));
                if (!cancelRemoval || !click(cancelRemoval)) return 1;
                QTest::qWait(500);
                if (split->property("count").toInt() != 1 ||
                    split->property("lastActiveItem").value<QQuickItem *>() != library ||
                    probe.removeAppCount != 0 ||
                    root->findChild<QObject *>(QStringLiteral("removeFromLibraryPane"))) return 1;
            }
            view.resize(480, 854);
            manager->setSize(QSize(480, 854));
        }
        if (!selectLibraryAction(root, appItem, QStringLiteral("libraryAppInfo"))) {
            std::fprintf(stderr, "App library item could not be opened\n");
            return 1;
        }
        QTest::qWait(500);
        auto *installedDetails = root->findChild<QQuickItem *>(QStringLiteral("appDetailsPage"));
        if (!root->findChild<QObject *>(QStringLiteral("appDetailsScroll")) ||
            !installedDetails ||
            installedDetails->property("appPackage").toString() != QStringLiteral("org.example.other") ||
            catalogSplitView->property("count").toInt() != 2 ||
            catalogSplitView->property("lastActiveItem").value<QQuickItem *>() != installedDetails ||
            !probe.openedPackage.isEmpty()) {
            std::fprintf(stderr, "Opening an app from the library did not show its details\n");
            return 1;
        }
        if (root->findChild<QObject *>(QStringLiteral("appDetailsPulleyMenu")) ||
            root->findChild<QObject *>(QStringLiteral("installAsRpm")) ||
            root->findChild<QObject *>(QStringLiteral("removeFromLibrary")) ||
            root->findChild<QObject *>(QStringLiteral("appPermissions")) ||
            root->findChild<QObject *>(QStringLiteral("permissionsRepeater")) ||
            root->findChild<QObject *>(QStringLiteral("permissionSwitch")) ||
            !probe.permissionInfoPackage.isEmpty() || !probe.permissionPackage.isEmpty()) {
            std::fprintf(stderr, "Installed app details still contain actions or permission controls\n");
            return 1;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--permissions-only") return 0;
        probe.setRpmState(true, QStringLiteral("Creating standalone RPM..."));
        QCoreApplication::processEvents();
        QObject *rpmStatus = root->findChild<QObject *>(QStringLiteral("detailRpmStatus"));
        QObject *rpmProgress = root->findChild<QObject *>(QStringLiteral("detailRpmProgress"));
        view.resize(854, 480);
        QTest::qWait(100);
        if (!rpmStatus ||
            !rpmStatus->property("visible").toBool() || !rpmProgress ||
            !rpmProgress->property("visible").toBool() || !rpmProgress->property("indeterminate").toBool() ||
            rpmProgress->property("width").toReal() > view.width()) {
            std::fprintf(stderr, "RPM creation status is not visible on the app information page\n");
            return 1;
        }
        view.resize(480, 854);
        probe.setRpmState(false, QStringLiteral("Could not create RPM"));
        QCoreApplication::processEvents();
        if (!rpmStatus->property("visible").toBool() ||
            rpmStatus->property("text").toString() != QStringLiteral("Could not create RPM")) {
            std::fprintf(stderr, "RPM error is not visible on the app page\n");
            return 1;
        }
        QObject *rpmBanner = root->findChild<QObject *>(QStringLiteral("rpmErrorBanner"));
        if (!rpmBanner) return 1;
        QQmlExpression rpmVisibility(qmlContext(root), root,
            QStringLiteral("rpmDetailsAreVisible(currentManagerPage(), true, 'org.example.other')"));
        QQmlExpression rpmInactive(qmlContext(root), root,
            QStringLiteral("rpmDetailsAreVisible(currentManagerPage(), false, 'org.example.other')"));
        QQmlExpression rpmDifferent(qmlContext(root), root,
            QStringLiteral("rpmDetailsAreVisible(currentManagerPage(), true, 'org.example.different')"));
        QQmlExpression rpmLibrary(qmlContext(root), root,
            QStringLiteral("rpmDetailsAreVisible(launcherPage, true, 'org.example.other')"));
        if (!rpmVisibility.evaluate().toBool() || rpmInactive.evaluate().toBool() ||
            rpmDifferent.evaluate().toBool() || rpmLibrary.evaluate().toBool() ||
            rpmVisibility.hasError() || rpmInactive.hasError() ||
            rpmDifferent.hasError() || rpmLibrary.hasError()) {
            std::fprintf(stderr, "RPM visibility did not distinguish the app page, background and another app\n");
            return 1;
        }
        probe.setVisible(true);
        if (rpmVisibility.evaluate().toBool()) {
            std::fprintf(stderr, "RPM details treated as visible under the install confirmation\n");
            return 1;
        }
        probe.setVisible(false);
        const QString originalBanner = rpmBanner->property("previewBody").toString();
        emit probe.standaloneRpmError(QStringLiteral("org.example.other"), QStringLiteral("Visible on app page"));
        if (QGuiApplication::applicationState() == Qt::ApplicationActive &&
            rpmBanner->property("previewBody").toString() != originalBanner) {
            std::fprintf(stderr, "RPM banner shown on the matching app page\n");
            return 1;
        }
        if (QGuiApplication::applicationState() != Qt::ApplicationActive &&
            rpmBanner->property("previewBody").toString() != QStringLiteral("Visible on app page")) {
            std::fprintf(stderr, "RPM error missing while the manager is in the background\n");
            return 1;
        }
        emit probe.standaloneRpmError(QStringLiteral("org.example.different"), QStringLiteral("Different app error"));
        if (rpmBanner->property("previewBody").toString() != QStringLiteral("Different app error")) {
            std::fprintf(stderr, "RPM banner missing for a different app\n");
            return 1;
        }
        probe.setRpmState(false, QString());
        QTest::qWait(100);
        if (argc == 3 && QByteArray(argv[2]) == "--rpm-menu-only") return 0;
        probe.setPreviewRunning(true);
        QTest::qWait(100);
        if (root->findChild<QObject *>(QStringLiteral("forceCloseFromLibrary")) ||
            root->findChild<QObject *>(QStringLiteral("appInfoFromLibrary"))) {
            std::fprintf(stderr, "Running app actions are incorrect\n");
            return 1;
        }
        probe.setPreviewRunning(false);
        QCoreApplication::processEvents();
        if (root->findChild<QQuickItem *>(QStringLiteral("edgeOnlyBack"))) {
            std::fprintf(stderr, "Per-app back gesture setting is still present\n");
            return 1;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--gesture-setting-only") return 0;
        auto *split = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
        auto *library = root->findChild<QQuickItem *>(QStringLiteral("libraryPane"));
        if (!split || !library) return 1;
        QQmlExpression backToLibrary(qmlContext(page), page, QStringLiteral("managerSplitView.pop()"));
        backToLibrary.evaluate();
        if (backToLibrary.hasError()) return 1;
        QTest::qWait(500);
        if (split->property("count").toInt() != 1 ||
            split->property("lastActiveItem").value<QQuickItem *>() != library ||
            root->findChild<QObject *>(QStringLiteral("appDetailsPage"))) return 1;
        for (bool removalSucceeds : {false, true}) {
            probe.rpmPackage = QStringLiteral("org.example.different");
            probe.setRpmState(true, QStringLiteral("Creating standalone RPM..."));
            probe.setLaunchBusy(true);
            probe.setBusy(true);
            QCoreApplication::processEvents();
            if (!selectLibraryAction(root, appItem, QStringLiteral("libraryAppDelete"))) return 1;
            QTest::qWait(500);
            auto *pane = root->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryPane"));
            auto *dialog = pane ? pane->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryDialog")) : nullptr;
            auto *removeButton = pane ? pane->findChild<QQuickItem *>(QStringLiteral("removeFromLibraryButton")) : nullptr;
            if (!pane || !dialog || !removeButton || split->property("count").toInt() != 2 ||
                split->property("lastActiveItem").value<QQuickItem *>() != pane) return 1;
            probe.removeAppResult = removalSucceeds;
            if (removalSucceeds) {
                probe.rpmPackage = QStringLiteral("org.example.other");
                probe.setRpmState(true, QStringLiteral("Creating standalone RPM..."));
                QCoreApplication::processEvents();
                if (dialog->property("canAccept").toBool() ||
                    removeButton->isEnabled()) return 1;
                if (!click(removeButton) || probe.removeAppCount != 1 ||
                    split->property("count").toInt() != 2) return 1;
                probe.rpmPackage = QStringLiteral("org.example.different");
                probe.setRpmState(true, QStringLiteral("Creating standalone RPM..."));
                probe.setPlayStoreDownload(QStringLiteral("org.example.other"), 25);
                probe.setPlayStoreBusy(true);
                QCoreApplication::processEvents();
                if (dialog->property("canAccept").toBool() ||
                    removeButton->isEnabled()) return 1;
                probe.setPlayStoreDownload(QString(), -1);
                probe.setPlayStoreBusy(false);
                QCoreApplication::processEvents();
            }
            if (!probe.rpmBusy() || !probe.launchBusy() || !probe.busy() ||
                !dialog->property("canAccept").toBool() || !removeButton->isEnabled() ||
                !click(removeButton)) return 1;
            probe.setRpmState(false, QString());
            probe.setLaunchBusy(false);
            probe.setBusy(false);
            QTest::qWait(500);
            if (split->property("count").toInt() != 1 ||
                split->property("lastActiveItem").value<QQuickItem *>() != library ||
                root->findChild<QObject *>(QStringLiteral("removeFromLibraryPane")) ||
                (!removalSucceeds && (probe.removeAppCount != 1 || !probe.removedPackage.isEmpty()))) return 1;
        }
        if (probe.removedPackage != QStringLiteral("org.example.other") || probe.removeAppCount != 2 ||
            split->property("count").toInt() != 1 ||
            split->property("lastActiveItem").value<QQuickItem *>() != library ||
            root->findChild<QObject *>(QStringLiteral("appDetailsPage")) ||
            root->findChild<QObject *>(QStringLiteral("removeFromLibraryPane")) ||
            prompt->parentItem() != page) {
            std::fprintf(stderr, "Removal did not return to the library\n");
            return 1;
        }
        if (root->findChild<QObject *>(QStringLiteral("standaloneRpmStatus"))) {
            std::fprintf(stderr, "RPM status is present in the library\n");
            return 1;
        }
        emit probe.standaloneRpmError(QStringLiteral("org.example.other"), QStringLiteral("Library error"));
        if (rpmBanner->property("previewBody").toString() != QStringLiteral("Library error")) {
            std::fprintf(stderr, "RPM banner missing on the library page\n");
            return 1;
        }
        QObject *managerSplitView = root->findChild<QObject *>(QStringLiteral("managerSplitView"));
        QQuickItem *libraryPane = root->findChild<QQuickItem *>(QStringLiteral("libraryPane"));
        if (!appBar || !managerSplitView || !libraryPane || appBar->parentItem() != libraryPane ||
            mainScroll->parentItem() != libraryPane ||
            !mainScroll->isVisible() || mainScroll->height() <= 0 ||
            root->findChild<QObject *>(QStringLiteral("mainPulleyMenu")) ||
            root->findChild<QObject *>(QStringLiteral("logContent")) ||
            root->findChild<QObject *>(QStringLiteral("logSearch"))) {
            std::fprintf(stderr, "Library and settings AppBar sections are incorrect\n");
            return 1;
        }
        if (!appBar->property("monochrome").toBool() ||
            !appBar->isVisible() || !store->isVisible() ||
                                  !addApk->property("visible").toBool() ||
                                  logButton->isVisible() != probe.detailedLogEnabled() ||
            !settingsButton->isVisible() || !click(settingsButton)) {
            std::fprintf(stderr, "Library AppBar actions are unavailable\n");
            return 1;
        }
        QTest::qWait(500);
        QQuickItem *settingsPage = root->findChild<QQuickItem *>(QStringLiteral("settingsPage"));
        QQuickItem *settingsAppBar = root->findChild<QQuickItem *>(QStringLiteral("settingsAppBar"));
        QQuickItem *settingsContent = root->findChild<QQuickItem *>(QStringLiteral("settingsContent"));
        QQmlExpression settingsIsCurrent(qmlContext(page), page,
                                        QStringLiteral("pageStack.currentPage === settingsPage"));
        if (!settingsPage || !settingsPage->isVisible() || !settingsAppBar || !settingsAppBar->isVisible() ||
            settingsAppBar->property("headerText").toString() != QStringLiteral("Settings") ||
            !settingsAppBar->property("monochrome").toBool() ||
            !settingsContent || !settingsContent->isVisible() ||
            managerSplitView->property("count").toInt() != 1 ||
            !settingsIsCurrent.evaluate().toBool() || settingsIsCurrent.hasError() ||
            appBar->isVisible() ||
            appBar->property("headerText").toString() != QStringLiteral("Library")) {
            std::fprintf(stderr, "Settings did not open as a separate page\n");
            return 1;
        }
        QQmlExpression backFromSettings(qmlContext(page), page, QStringLiteral("pageStack.navigateBack()"));
        backFromSettings.evaluate();
        if (backFromSettings.hasError()) return 1;
        QTest::qWait(500);
        if (managerSplitView->property("count").toInt() != 1 ||
            page->property("section").toInt() != 0 ||
            !appBar->isVisible() || appBar->property("headerText").toString() != QStringLiteral("Library")) {
            std::fprintf(stderr, "Returning to the library did not restore its AppBar\n");
            return 1;
        }
        view.resize(480, 854);
        page->setWidth(480);
        page->setHeight(854);
        if (!page->setProperty("section", 1)) return 1;
        QTest::qWait(500);
        QQuickItem *autoRpm = root->findChild<QQuickItem *>(QStringLiteral("autoInstallRpm"));
        if (!autoRpm || !autoRpm->property("checked").toBool()) return 1;
        if (!click(autoRpm) || probe.autoInstallRpm()) return 1;
        if (root->findChild<QObject *>(QStringLiteral("renderSize")) ||
            root->findChild<QObject *>(QStringLiteral("androidLocation")) ||
            root->findChild<QObject *>(QStringLiteral("androidLocale")) ||
            root->findChild<QObject *>(QStringLiteral("androidTheme"))) {
            std::fprintf(stderr, "Removed settings are still present\n");
            return 1;
        }
        probe.setAndroidTheme(QStringLiteral("dark"));
        QCoreApplication::processEvents();
        QQuickItem *nativeUi = root->findChild<QQuickItem *>(QStringLiteral("nativeUiEnabled"));
        if (!nativeUi || nativeUi->property("checked").toBool() || probe.nativeUiEnabled() ||
            !click(nativeUi) || !probe.nativeUiEnabled() ||
            !nativeUi->property("checked").toBool() ||
            !click(nativeUi) || probe.nativeUiEnabled() ||
            nativeUi->property("checked").toBool()) {
            std::fprintf(stderr, "Additional Aurora elements switch failed\n");
            return 1;
        }
        QQmlExpression darkTheme(qmlContext(page), page,
                                 QStringLiteral("window.palette.colorScheme === Theme.LightOnDark"));
        if (!darkTheme.evaluate().toBool() || darkTheme.hasError()) {
            std::fprintf(stderr, "Manager theme did not follow the selected theme\n");
            return 1;
        }
        QColor darkBackground = page->property("backgroundColor").value<QColor>();
        if (darkBackground.alpha() != 255 ||
            prompt->parentItem()->property("backgroundColor").value<QColor>() != darkBackground) {
            std::fprintf(stderr, "Dark theme does not set an opaque dialog and page background\n");
            return 1;
        }
        probe.setAndroidTheme(QStringLiteral("light"));
        QCoreApplication::processEvents();
        const QColor lightBackground = page->property("backgroundColor").value<QColor>();
        if (lightBackground.alpha() != 255 || lightBackground == darkBackground ||
            qGray(lightBackground.rgb()) <= qGray(darkBackground.rgb())) {
            std::fprintf(stderr, "Light and dark page backgrounds are incorrect\n");
            return 1;
        }
        probe.setAndroidTheme(QString());
        QCoreApplication::processEvents();
        if (page->property("backgroundColor").value<QColor>().alpha() != 0) {
            std::fprintf(stderr, "System theme did not retain the transparent background\n");
            return 1;
        }
        probe.setAndroidTheme(QStringLiteral("dark"));
        probe.setAndroidLocale(QStringLiteral("fr-FR"));
        QTest::qWait(100);
        QQuickItem *storeEdgeSwitch = root->findChild<QQuickItem *>(QStringLiteral("storeEdgeOnlyBack"));
        if (storeEdgeSwitch) {
            std::fprintf(stderr, "Aurora Store must not expose an edge navigation setting\n");
            return 1;
        }
        if (root->findChild<QObject *>(QStringLiteral("updateOfficialStoreOnline")) ||
            root->findChild<QObject *>(QStringLiteral("updateOfficialStoreLocal")) ||
            root->findChild<QObject *>(QStringLiteral("officialStoreDownloadProgress")) ||
            root->findChild<QObject *>(QStringLiteral("favoriteAppLimit")) ||
            root->findChild<QObject *>(QStringLiteral("alwaysInstallRpm"))) return 1;
        page->setRotation(0);
        page->setWidth(480);
        page->setHeight(854);
        view.resize(480, 854);
        QTest::qWait(100);
        QQuickItem *microgSection = root->findChild<QQuickItem *>(QStringLiteral("microgSection"));
        QQuickItem *addAccount = root->findChild<QQuickItem *>(QStringLiteral("addMicrogAccount"));
        QQuickItem *openMicrog = root->findChild<QQuickItem *>(QStringLiteral("openGoogleServices"));
        if (!microgSection || !microgSection->isVisible() ||
            root->findChild<QObject *>(QStringLiteral("googleServicesProvider")) ||
            root->findChild<QObject *>(QStringLiteral("selectGoogleServicesCompanionApk")) ||
            !addAccount || !openMicrog || addAccount->isVisible() || openMicrog->isVisible() ||
            probe.microgOpenCount != 0 || probe.updateCalled) {
            std::fprintf(stderr, "microG settings visibility is incorrect\n");
            return 1;
        }
        probe.setGoogleServicesProvider(QStringLiteral("microg"));
        QCoreApplication::processEvents();
        if (!addAccount->isVisible() || !openMicrog->isVisible()) {
            std::fprintf(stderr, "microG actions are not shown when microG is installed\n");
            return 1;
        }
        QQuickItem *microgDescription = nullptr;
        for (QQuickItem *child : microgSection->childItems()) {
            if (child->property("text").toString().startsWith(QStringLiteral("microG is an open-source")))
                microgDescription = child;
        }
        if (!microgDescription ||
            addAccount->y() + addAccount->height() > microgDescription->y() + 0.1) {
            std::fprintf(stderr, "microG accounts are not above the description\n");
            return 1;
        }
        const auto accountItems = microgAccountItems(root);
        QList<QObject *> accountNames, accountEmails, accountIcons, accountPhotos;
        for (QQuickItem *account : accountItems) {
            accountNames.append(account->findChild<QObject *>(QStringLiteral("microgAccountName")));
            accountEmails.append(account->findChild<QObject *>(QStringLiteral("microgAccountEmail")));
            accountIcons.append(account->findChild<QObject *>(QStringLiteral("microgAccountFallbackIcon")));
            accountPhotos.append(account->findChild<QObject *>(QStringLiteral("microgAccountPhoto")));
        }
        QTest::qWait(200);
        QQuickItem *addAccountLabel = root->findChild<QQuickItem *>(QStringLiteral("addMicrogAccountLabel"));
        QQuickItem *addAccountIcon = root->findChild<QQuickItem *>(QStringLiteral("addMicrogAccountIcon"));
        QQuickItem *configureIcon = openMicrog
            ? openMicrog->findChild<QQuickItem *>(QStringLiteral("actionIcon")) : nullptr;
        if (accountItems.size() != 2 || accountNames.size() != 2 || accountEmails.size() != 2 ||
            accountIcons.size() != 2 || accountPhotos.size() != 2 || !accountNames.at(0) ||
            !accountNames.at(1) || !accountEmails.at(0) || !accountEmails.at(1) ||
            !accountIcons.at(0) || !accountIcons.at(1) || !accountPhotos.at(0) ||
            accountNames.at(0)->property("text").toString() != QStringLiteral("Alice Example") ||
            accountNames.at(1)->property("text").toString() != QStringLiteral("Google account") ||
            accountEmails.at(0)->property("text").toString() != QStringLiteral("alice@example.com") ||
            accountEmails.at(1)->property("text").toString() != QStringLiteral("bob@example.com") ||
            accountIcons.at(0)->property("source").toUrl() != QUrl(QStringLiteral("image://theme/icon-l-user-light")) ||
            accountPhotos.at(0)->property("status").toInt() != 1 ||
            accountItems.at(0)->findChild<QObject *>(QStringLiteral("microgAccountAvatar"))->property("usingFallback").toBool() ||
            !accountItems.at(1)->findChild<QObject *>(QStringLiteral("microgAccountAvatar"))->property("usingFallback").toBool() ||
            !addAccount || !addAccountLabel || !addAccountIcon || !configureIcon ||
            addAccountIcon->property("source").toUrl() != QUrl(QStringLiteral("image://theme/icon-m-add")) ||
            qAbs(addAccountIcon->width() - configureIcon->width()) > 0.1 ||
            addAccountLabel->x() < addAccountIcon->x() + addAccountIcon->width() ||
            addAccountLabel->property("verticalAlignment").toInt() != int(Qt::AlignVCenter) ||
            qAbs(addAccountLabel->y() + addAccountLabel->height() / 2 -
                 addAccountIcon->y() - addAccountIcon->height() / 2) > 0.1 ||
            addAccountLabel->property("text").toString() != QStringLiteral("Add Google account") ||
            root->findChild<QObject *>(QStringLiteral("microgAccountsEmpty")) ||
            probe.microgAccountsRefreshCount == 0 || !click(addAccount) ||
            auth.accountRequestCount != 1) {
            std::fprintf(stderr, "microG account list or direct add-account action failed\n");
            return 1;
        }
        for (const QSize size : {QSize(480, 854), QSize(854, 480)}) {
            page->setWidth(size.width());
            page->setHeight(size.height());
            view.resize(size);
            QCoreApplication::processEvents();
            QQuickItem *account = qobject_cast<QQuickItem *>(accountItems.at(0));
            QQuickItem *avatar = account ? account->findChild<QQuickItem *>(QStringLiteral("microgAccountAvatar")) : nullptr;
            QQuickItem *name = qobject_cast<QQuickItem *>(accountNames.at(0));
            QQuickItem *email = qobject_cast<QQuickItem *>(accountEmails.at(0));
            if (!account || !avatar || !name || !email || name->x() < avatar->x() + avatar->width() ||
                email->x() < avatar->x() + avatar->width() || name->width() <= 0 ||
                name->y() + name->height() > email->y() + 0.1 ||
                email->y() + email->height() > account->height() + 0.1) {
                std::fprintf(stderr, "microG account layout failed for orientation\n");
                return 1;
            }
        }
        page->setWidth(480);
        page->setHeight(854);
        view.resize(480, 854);
        QCoreApplication::processEvents();
        probe.setMicrogAccounts({}, QStringLiteral("Account data is unavailable."));
        QTest::qWait(200);
        QObject *accountsError = root->findChild<QObject *>(QStringLiteral("microgAccountsError"));
        if (!accountsError || accountsError->property("visible").toBool() ||
            accountsError->property("lastPublished").toString() != QStringLiteral("Account data is unavailable.")) {
            std::fprintf(stderr, "microG account read error was not sent as a notification\n");
            return 1;
        }
        probe.setMicrogAccounts({QStringLiteral("alice@example.com"), QStringLiteral("bob@example.com")});
        auth.accountRequestError = QStringLiteral("Sign-in could not be started.");
        if (!click(addAccount) || auth.accountRequestCount != 2) {
            std::fprintf(stderr, "microG account request retry was not sent\n");
            return 1;
        }
        QTest::qWait(200);
        QObject *accountRequestError = root->findChild<QObject *>(QStringLiteral("microgAccountRequestError"));
        if (!accountRequestError || accountRequestError->property("visible").toBool() ||
            accountRequestError->property("lastPublished").toString() != auth.accountRequestError) {
            std::fprintf(stderr, "microG account request error was not sent as a notification\n");
            return 1;
        }
        QQuickItem *updateMicrog = root->findChild<QQuickItem *>(QStringLiteral("downloadGoogleServices"));
        QQuickItem *selectMicrog = root->findChild<QQuickItem *>(QStringLiteral("selectGoogleServicesApk"));
        QObject *configureLabel = openMicrog ? openMicrog->findChild<QObject *>(QStringLiteral("actionLabel")) : nullptr;
        QObject *downloadLabel = updateMicrog ? updateMicrog->findChild<QObject *>(QStringLiteral("actionLabel")) : nullptr;
        QObject *selectLabel = selectMicrog ? selectMicrog->findChild<QObject *>(QStringLiteral("actionLabel")) : nullptr;
        if (!openMicrog || !updateMicrog || !selectMicrog ||
            openMicrog->parentItem() != updateMicrog->parentItem() ||
            selectMicrog->parentItem() != updateMicrog->parentItem() ||
            !configureLabel || configureLabel->property("text").toString() != QStringLiteral("Configure") ||
            !downloadLabel || downloadLabel->property("text").toString() != QStringLiteral("Download from GitHub") ||
            !selectLabel || selectLabel->property("text").toString() != QStringLiteral("Choose APK file") ||
            root->findChild<QObject *>(QStringLiteral("updateOfficialStoreOnline")) ||
            root->findChild<QObject *>(QStringLiteral("updateOfficialStoreLocal")) ||
            !click(openMicrog) || auth.settingsRequestCount != 1 || probe.microgOpenCount != 0) {
            std::fprintf(stderr, "microG actions are not in the same row or open failed\n");
            return 1;
        }
        if (!updateMicrog || !click(updateMicrog) || !probe.updateCalled || !probe.updatePath.isEmpty()) {
            std::fprintf(stderr, "microG download was not requested\n");
            return 1;
        }
        view.resize(320, 854);
        page->setRotation(0);
        page->setWidth(320);
        page->setHeight(854);
        QTest::qWait(100);
        for (const char *name : {"openGoogleServices", "downloadGoogleServices", "selectGoogleServicesApk"}) {
            QQuickItem *button = root->findChild<QQuickItem *>(QString::fromLatin1(name));
            if (!button || !button->parentItem() || !fits(button, button->parentItem())) {
                std::fprintf(stderr, "Settings action does not fit: %s x=%g width=%g height=%g parent=%gx%g visible=%d\n",
                             name, button ? button->x() : -1, button ? button->width() : -1,
                             button ? button->height() : -1,
                             button && button->parentItem() ? button->parentItem()->width() : -1,
                             button && button->parentItem() ? button->parentItem()->height() : -1,
                             button && button->isVisible());
                return 1;
            }
            QQuickItem *label = button->findChild<QQuickItem *>(QStringLiteral("actionLabel"));
            QQuickItem *icon = button->findChild<QQuickItem *>(QStringLiteral("actionIcon"));
            if (!icon || icon->property("source").toUrl().isEmpty() || !fits(icon, button)) {
                std::fprintf(stderr, "microG action icon is missing or clipped: %s\n", name);
                return 1;
            }
            QQmlExpression mediumIconSize(qmlContext(icon), icon, QStringLiteral("Theme.iconSizeMedium"));
            const qreal expectedIconSize = mediumIconSize.evaluate().toReal();
            if (mediumIconSize.hasError() || qAbs(icon->width() - expectedIconSize) > 0.1 ||
                qAbs(icon->height() - expectedIconSize) > 0.1) {
                std::fprintf(stderr, "microG action icon has the wrong size: %s\n", name);
                return 1;
            }
            if (!label || label->width() + 0.1 < label->property("paintedWidth").toReal() ||
                label->height() + 0.1 < label->property("paintedHeight").toReal()) {
                std::fprintf(stderr, "Settings action text is clipped: %s (%gx%g / %gx%g)\n", name,
                             label ? label->width() : -1, label ? label->height() : -1,
                             label ? label->property("paintedWidth").toReal() : -1,
                             label ? label->property("paintedHeight").toReal() : -1);
                return 1;
            }
            if (label->property("horizontalAlignment").toInt() != int(Qt::AlignLeft) ||
                label->x() < icon->x() + icon->width() ||
                qAbs(label->y() + label->height() / 2 - icon->y() - icon->height() / 2) > 0.1) {
                std::fprintf(stderr, "microG action icon and label are not in one row: %s\n", name);
                return 1;
            }
        }
        if (openMicrog->y() + openMicrog->height() > updateMicrog->y() ||
            updateMicrog->y() + updateMicrog->height() > selectMicrog->y() ||
            qAbs(openMicrog->width() - openMicrog->parentItem()->width()) > 0.1) {
            std::fprintf(stderr, "microG actions are not stacked at narrow width\n");
            return 1;
        }
        if (qAbs(openMicrog->width() - updateMicrog->width()) > 0.1 ||
            qAbs(openMicrog->width() - selectMicrog->width()) > 0.1 ||
            qAbs(openMicrog->height() - updateMicrog->height()) > 0.1 ||
            qAbs(openMicrog->height() - selectMicrog->height()) > 0.1) {
            std::fprintf(stderr, "microG actions have different sizes\n");
            return 1;
        }
        view.resize(854, 480);
        page->setWidth(854);
        page->setHeight(480);
        QTest::qWait(100);
        if (openMicrog->x() + openMicrog->width() > updateMicrog->x() ||
            updateMicrog->x() + updateMicrog->width() > selectMicrog->x() ||
            qAbs(openMicrog->y() - updateMicrog->y()) > 0.1 ||
            qAbs(updateMicrog->y() - selectMicrog->y()) > 0.1) {
            std::fprintf(stderr, "microG actions are not in one row at wide width\n");
            return 1;
        }
        view.resize(480, 854);
        page->setWidth(480);
        page->setHeight(854);
        QCoreApplication::processEvents();
        if (!page->setProperty("section", 1)) return 1;
        if (!checkDetailedLog(root, probe, view)) return 1;
    }
    if (probe.uiReady) return 1;
    std::puts("Install confirmation QML OK");
    return 0;
}

#include "install_request_qml_test.moc"
