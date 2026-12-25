#include <QColor>
#include <QGuiApplication>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickView>
#include <QTest>
#include <QTranslator>
#include <QVariant>

#include "../side_mouse_buttons.h"
#include "../runtime_settings.h"
#include "../preview_scene_composition.h"
#include "../preview_scene_transform.h"

#include <cstdio>

class FakeSurface : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *player MEMBER player)
    Q_PROPERTY(qreal edgeZoneWidth MEMBER edgeZoneWidth)
    Q_PROPERTY(int pageOrientation MEMBER pageOrientation)
    Q_PROPERTY(bool backPreview MEMBER backPreview)
    Q_PROPERTY(bool frozenBackBlur MEMBER frozenBackBlur)
public:
    QObject *player = nullptr;
    qreal edgeZoneWidth = 0;
    int pageOrientation = 0;
    bool backPreview = false;
    bool frozenBackBlur = false;
};

class FakeAuthSurface : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *host MEMBER host)
    Q_PROPERTY(int pageOrientation MEMBER pageOrientation)
public:
    QObject *host = nullptr;
    int pageOrientation = 0;
};

class FakeAuth : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool authenticationUiActive READ inactive CONSTANT)
    Q_PROPERTY(bool authenticationFrameAvailable READ inactive CONSTANT)
public:
    bool inactive() const { return false; }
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
    Q_PROPERTY(bool hasBlurredCurrentFrame READ hasBlurredCurrentFrame NOTIFY backPreviewChanged)
    Q_PROPERTY(bool nativeSceneAvailable READ no CONSTANT)
    Q_PROPERTY(int nativeSceneWidth READ sceneDimension CONSTANT)
    Q_PROPERTY(int nativeSceneHeight READ sceneDimension CONSTANT)
    Q_PROPERTY(bool splashPresented READ yes CONSTANT)
    Q_PROPERTY(QVariantList storeDownloads MEMBER downloads NOTIFY storeDownloadsChanged)
public:
    bool showStatus() const { return false; }
    QString status() const { return QString(); }
    int edge() const { return 32; }
    bool no() const { return false; }
    bool yes() const { return true; }
    bool hasBackPreview() const { return previousFrame; }
    bool hasBlurredCurrentFrame() const { return blurredFrame; }
    int sceneDimension() const { return 0; }
    void setBackPreview(bool available) { previousFrame = available; emit backPreviewChanged(); }
    void setBlurredCurrentFrame(bool available) { blurredFrame = available; emit backPreviewChanged(); }
    Q_INVOKABLE bool setStorePageActive(bool active) { paused = !active; ++activityChanges; return true; }
    Q_INVOKABLE void closeStoreWhenIdle() { ++autoCloseRequests; }
    Q_INVOKABLE void cancelStoreCloseWhenIdle() { ++autoCloseCancels; }
    Q_INVOKABLE bool requestGestureBack() { ++backs; return true; }
    Q_INVOKABLE bool captureBackBlurFade() { return blurredFrame && !previousFrame; }
    Q_INVOKABLE bool hasBackBlurFade() const { return blurredFrame && !previousFrame; }
    Q_INVOKABLE void clearBackBlurFade() {}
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
    bool blurredFrame = false;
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
    Q_PROPERTY(QString appResult READ empty CONSTANT)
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
    Q_PROPERTY(QString standaloneRpmStatus READ rpmStatus NOTIFY rpmChanged)
    Q_PROPERTY(bool standaloneRpmOpened READ rpmOpened NOTIFY rpmChanged)
    Q_PROPERTY(QString standaloneRpmPackage READ rpmTarget NOTIFY rpmChanged)
    Q_PROPERTY(bool autoInstallRpm READ autoInstallRpm NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString androidLocale READ androidLocale NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString systemAndroidLocale READ systemAndroidLocale CONSTANT)
    Q_PROPERTY(QString androidTheme READ androidTheme NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(bool nativeUiEnabled READ nativeUiEnabled NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString androidLocation READ androidLocation NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesProvider READ googleServicesProvider NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesGmsApkPath READ googleServicesGmsApkPath NOTIFY runtimeSettingsChanged)
    Q_PROPERTY(QString googleServicesCompanionApkPath READ empty CONSTANT)
    Q_PROPERTY(bool googleServicesBundled READ disabled CONSTANT)
    Q_PROPERTY(bool microgBusy READ disabled CONSTANT)
    Q_PROPERTY(QString microgStatus READ empty CONSTANT)
    Q_PROPERTY(bool microgDownloadActive READ disabled CONSTANT)
    Q_PROPERTY(int microgDownloadProgress READ unknownProgress CONSTANT)
    Q_PROPERTY(bool officialStoreBusy MEMBER officialStoreBusy)
    Q_PROPERTY(QString officialStoreStatus READ empty CONSTANT)
    Q_PROPERTY(bool officialStoreDownloadActive READ disabled CONSTANT)
    Q_PROPERTY(int officialStoreDownloadProgress READ unknownProgress CONSTANT)
    Q_PROPERTY(bool managerUpdateBusy READ managerUpdateBusy NOTIFY managerUpdateChanged)
    Q_PROPERTY(QString managerUpdateStatus READ managerUpdateStatus NOTIFY managerUpdateChanged)
    Q_PROPERTY(int managerUpdateProgress READ managerUpdateProgress NOTIFY managerUpdateChanged)
    Q_PROPERTY(QString managerVersion READ managerVersion CONSTANT)
    Q_PROPERTY(bool autoCheckManagerUpdate READ autoCheckManagerUpdate NOTIFY managerUpdateChanged)
    Q_PROPERTY(QString runtimeSettingsError READ empty CONSTANT)
    Q_PROPERTY(QString coreLog READ coreLog NOTIFY coreLogChanged)
    Q_PROPERTY(bool coreLogHasMore READ coreLogHasMore NOTIFY coreLogChanged)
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
    bool managerUpdateBusy() const { return m_managerUpdateBusy; }
    QString managerUpdateStatus() const { return m_managerUpdateStatus; }
    int managerUpdateProgress() const { return m_managerUpdateProgress; }
    QString managerVersion() const { return QStringLiteral("0.3.2-1"); }
    bool autoCheckManagerUpdate() const { return m_autoCheckManagerUpdate; }
    Q_INVOKABLE void setAutoCheckManagerUpdate(bool enabled) { m_autoCheckManagerUpdate = enabled; emit managerUpdateChanged(); }
    Q_INVOKABLE void checkManagerUpdateAtStart() {}
    Q_INVOKABLE void checkManagerUpdate() { setManagerUpdate(true, -1); }
    void setManagerUpdate(bool busy, int progress) {
        m_managerUpdateBusy = busy;
        m_managerUpdateProgress = progress;
        m_managerUpdateStatus = busy ? QStringLiteral("Checking") : QStringLiteral("Done");
        emit managerUpdateChanged();
    }
    bool rpmBusy() const { return m_rpmBusy; }
    bool autoInstallRpm() const { return m_autoInstallRpm; }
    Q_INVOKABLE void setAutoInstallRpm(bool enabled) { m_autoInstallRpm = enabled; emit runtimeSettingsChanged(); }
    QString rpmStatus() const { return m_rpmStatus; }
    bool rpmOpened() const { return m_rpmOpened; }
    QString rpmTarget() const { return rpmPackage; }
    void setRpmState(bool busy, const QString &status, bool opened = false) {
        m_rpmBusy = busy;
        m_rpmStatus = status;
        m_rpmOpened = opened;
        emit rpmChanged();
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
    QString empty() const { return QString(); }
    QString coreLog() const
    {
        if (m_logQuery.isEmpty()) return m_coreLog;
        QStringList result;
        for (const QString &line : m_coreLog.split(QLatin1Char('\n')))
            if (line.contains(m_logQuery, Qt::CaseInsensitive)) result.append(line);
        return result.join(QLatin1Char('\n'));
    }
    bool coreLogHasMore() const { return false; }
    Q_INVOKABLE void setLogQuery(const QString &query) { m_logQuery = query; emit coreLogChanged(); }
    Q_INVOKABLE void loadMoreLog() {}
    QString m_logQuery;
    bool detailedLogEnabled() const { return m_detailedLogEnabled; }
    bool detailedLogPaused() const { return m_detailedLogPaused; }
    Q_INVOKABLE void setDetailedLogEnabled(bool enabled) { m_detailedLogEnabled = enabled; m_detailedLogPaused = false; emit detailedLogChanged(); }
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
                            {QStringLiteral("package"), QStringLiteral("org.example.other")},
                            {QStringLiteral("permissions"), QVariantList{QStringLiteral("android.permission.CAMERA")}},
                            {QStringLiteral("permissionMaxSdk"), QVariantList{0}},
                            {QStringLiteral("icon"), QStringLiteral("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAABAAAAAQCAYAAAAf8/9hAAAAIklEQVR42mNgoAb438DwHxdmWOCAG48aMGrAqAFUNoASAAC0gKuqwY9yQwAAAABJRU5ErkJggg==")},
                            {QStringLiteral("launchCount"), 1}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("A very long application name that should fade instead of overflowing its cover column")},
                            {QStringLiteral("package"), QStringLiteral("org.example.second")},
                            {QStringLiteral("launchCount"), 4}},
                QVariantMap{{QStringLiteral("label"), QString::fromUtf8("Три")},
                            {QStringLiteral("package"), QStringLiteral("org.example.three")},
                            {QStringLiteral("launchCount"), 3}},
                QVariantMap{{QStringLiteral("label"), QString()},
                            {QStringLiteral("package"), QStringLiteral("org.example.four")},
                            {QStringLiteral("launchCount"), 2}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Five")},
                            {QStringLiteral("package"), QStringLiteral("org.example.five")},
                            {QStringLiteral("launchCount"), 1}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Six")},
                            {QStringLiteral("package"), QStringLiteral("org.example.six")},
                            {QStringLiteral("launchCount"), 1}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Unused")},
                            {QStringLiteral("package"), QStringLiteral("org.example.unused")},
                            {QStringLiteral("launchCount"), 0}},
                QVariantMap{{QStringLiteral("label"), QStringLiteral("Aurora Store")},
                            {QStringLiteral("package"), QStringLiteral("com.aurora.store")},
                            {QStringLiteral("launchCount"), 100}}};
        return result + addedApps;
    }
    void addApp(const QString &package) {
        addedApps.append(QVariantMap{{QStringLiteral("label"), QStringLiteral("New app")},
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
    }
    Q_INVOKABLE void setRenderSizeCap(int value) { m_renderSizeCap = value; emit runtimeSettingsChanged(); }
    Q_INVOKABLE void installStandaloneRpm(const QString &package) { rpmPackage = package; emit rpmChanged(); }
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
    Q_INVOKABLE void openMicrog() { ++microgOpenCount; setGoogleServicesProvider(QStringLiteral("microg")); }
    Q_INVOKABLE void updateMicrog(const QString &path) { updatePath = path; updateCalled = true; }
    Q_INVOKABLE void installGoogleServicesApk(const QString &path) { updatePath = path; updateCalled = true; }
    Q_INVOKABLE void openOfficialStore() { ++storeOpenCount; activationAtStoreOpen = activationCount; }
    Q_INVOKABLE void activateManager() { ++activationCount; }
    Q_INVOKABLE void updateOfficialStore() {}
    Q_INVOKABLE void updateOfficialStoreFromLocal(const QString &) {}
    Q_INVOKABLE bool removeApp(const QString &package) { removedPackage = package; return true; }
    Q_INVOKABLE void runInstalled(const QString &package) { openedPackage = package; }
    bool uiReady = false;
    QString answerToken;
    int answer = -1;
    QString removedPackage;
    QString openedPackage;
    QString rpmPackage;
    QString permissionPackage;
    QString permissionInfoPackage;
    QVariantMap permissionInfo;
    QString permissionGroup;
    bool permissionAllowed = true;
    QString updatePath;
    bool updateCalled = false;
    int microgOpenCount = 0;
    bool officialStoreBusy = false;
    int storeOpenCount = 0;
    int activationCount = 0;
    int activationAtStoreOpen = 0;
    QVariantList addedApps;
signals:
    void installedAppsChanged();
    void standaloneRpmError(const QString &appPackage, const QString &message);
    void standaloneInstallOffered(const QString &appPackage, const QString &message);
    void libraryAppAddedNotice(const QString &appPackage);
    void signatureReminder();
    void visibilityChanged();
    void externalInstallNotice();
    void controllerCloseBlocked();
    void externalInstallBusyChanged();
    void coreLogChanged();
    void detailedLogChanged();
    void runtimeSettingsChanged();
    void previewRunningChanged();
    void rpmChanged();
    void microgDownloadNotification(const QString &message, int percent, bool complete);
    void microgPreviewRequested();
    void officialStorePreviewRequested();
    void officialStoreDownloadNotification(const QString &message, int percent, bool complete);
    void officialStoreLaunchFailed(const QString &message);
    void managerUpdateChanged();
    void managerUpdateAvailable(const QString &message);
private:
    bool m_managerUpdateBusy = false;
    bool m_autoCheckManagerUpdate = false;
    int m_managerUpdateProgress = -1;
    QString m_managerUpdateStatus;
    bool m_visible = true;
    bool m_busy = false;
    bool m_previewRunning = false;
    bool m_detailedLogEnabled = false;
    bool m_detailedLogPaused = false;
    bool m_rpmBusy = false;
    bool m_autoInstallRpm = false;
    bool m_rpmOpened = false;
    QString m_rpmStatus;
    int m_renderSizeCap = 0;
    QString m_androidLocale = QStringLiteral("en-US");
    QString m_androidTheme;
    bool m_androidUiOnly = true;
    QString m_androidLocation;
    QString m_googleServicesProvider = QStringLiteral("none");
    QString m_googleServicesGmsApkPath;
    QString m_coreLog;
};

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

static void coverItemsNamed(QQuickItem *parent, const QString &name, QList<QQuickItem *> *items)
{
    for (QQuickItem *child : parent->childItems()) {
        if (child->objectName() == name) items->append(child);
        coverItemsNamed(child, name, items);
    }
}

static bool checkDetailedLog(QObject *root, FakeProbe &probe, QQuickView &view)
{
    auto *toggle = root->findChild<QQuickItem *>(QStringLiteral("toggleDetailedLog"));
    auto *hold = root->findChild<QQuickItem *>(QStringLiteral("holdDetailedLog"));
    auto *save = root->findChild<QQuickItem *>(QStringLiteral("saveLog"));
    auto *send = root->findChild<QQuickItem *>(QStringLiteral("reportToYandex"));
    auto *clear = root->findChild<QQuickItem *>(QStringLiteral("clearLogFolder"));
    auto *content = root->findChild<QQuickItem *>(QStringLiteral("logContent"));
    auto *menu = root->findChild<QQuickItem *>(QStringLiteral("mainPulleyMenu"));
    if (!menu || !menu->setProperty("active", true)) return false;
    QCoreApplication::processEvents();
    if (!toggle || !hold || !save || !send || !clear || !content || hold->isVisible() || save->isVisible() || send->isVisible() ||
        clear->isVisible() ||
        !toggle->isVisible() || content->isVisible() ||
        toggle->property("text").toString() != QStringLiteral("Enable logs")) return false;
    menu->setProperty("active", false);
    if (!QMetaObject::invokeMethod(toggle, "clicked")) return false;
    QTest::qWait(100);
    QObject *dialog = root->findChild<QObject *>(QStringLiteral("detailedLogDialog"));
    QObject *warning = root->findChild<QObject *>(QStringLiteral("detailedLogWarning"));
    if (!dialog || !warning || probe.detailedLogEnabled() ||
        !warning->property("text").toString().contains(QStringLiteral("passwords")) ||
        !warning->property("text").toString().contains(QStringLiteral("tokens"))) {
        std::fprintf(stderr, "Detailed logging did not require a privacy warning\n");
        return false;
    }
    QQmlExpression cancelDialog(qmlContext(root), root,
        QStringLiteral("pageStack.pop(null, PageStackAction.Immediate)"));
    cancelDialog.evaluate();
    if (cancelDialog.hasError() || probe.detailedLogEnabled()) return false;
    QTest::qWait(100);
    if (!QMetaObject::invokeMethod(toggle, "clicked")) return false;
    QTest::qWait(100);
    dialog = root->findChild<QObject *>(QStringLiteral("detailedLogDialog"));
    if (!dialog) return false;
    if (!QMetaObject::invokeMethod(dialog, "accepted") || !probe.detailedLogEnabled()) return false;
    QQmlExpression popDialog(qmlContext(root), root,
        QStringLiteral("pageStack.pop(null, PageStackAction.Immediate)"));
    popDialog.evaluate();
    if (popDialog.hasError()) return false;
    QTest::qWait(100);
    menu->setProperty("active", true);
    QCoreApplication::processEvents();
    QList<QQuickItem *> items;
    for (auto *item : toggle->parentItem()->childItems()) {
        if (item->isVisible() && item->metaObject()->indexOfMethod("clicked()") >= 0)
            items.append(item);
    }
    if (!content->isVisible() || !save->isVisible() || !send->isVisible() ||
        toggle->property("text").toString() != QStringLiteral("Disable and clear logs") ||
        !hold->isVisible() || items.indexOf(hold) != items.indexOf(toggle) + 1 ||
        !clear->isVisible() || items.indexOf(clear) != items.indexOf(hold) + 1 ||
        items.indexOf(send) <= items.indexOf(clear) || items.indexOf(save) <= items.indexOf(send)) {
        std::fprintf(stderr, "Enabled journal menu or order is incorrect (visible entries: %d; toggle=%d clear=%d send=%d save=%d)\n",
                     items.size(), items.indexOf(toggle), items.indexOf(clear), items.indexOf(send), items.indexOf(save));
        return false;
    }
    auto *message = root->findChild<QObject *>(QStringLiteral("logActionMessage"));
    if (!message || save->isEnabled() || !send->isEnabled() ||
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
    auto *logText = root->findChild<QQuickItem *>(QStringLiteral("coreLogText"));
    auto *search = root->findChild<QQuickItem *>(QStringLiteral("logSearch"));
    if (!logText ||
        !search || logText->property("text").toString() != QStringLiteral("Manager first line\nStandalone second line\n") ||
        !save->isEnabled() || !QMetaObject::invokeMethod(save, "clicked") ||
        probe.saveLogCount != 1 || message->property("text").toString() != probe.saveLogResult ||
        !send->isEnabled() || probe.saveLogCount != 1) {
        std::fprintf(stderr, "Log text or save action incorrect (text=%s; save=%d; calls=%d; message=%s)\n",
                     logText ? qPrintable(logText->property("text").toString()) : "(missing)",
                     save->isEnabled(), probe.saveLogCount,
                     qPrintable(message->property("text").toString()));
        return false;
    }
    search->setProperty("text", QStringLiteral("sTaNdAlOnE"));
    search->setProperty("submitted", QStringLiteral("sTaNdAlOnE"));
    probe.setLogQuery(QStringLiteral("sTaNdAlOnE"));
    QCoreApplication::processEvents();
    if (logText->property("text").toString() != QStringLiteral("Standalone second line")) return false;
    view.resize(854, 480);
    QCoreApplication::processEvents();
    if (search->width() <= 0 || search->width() > view.width() || !search->isVisible() ||
        logText->property("text").toString() != QStringLiteral("Standalone second line")) {
        std::fprintf(stderr, "Landscape log search layout incorrect (visible=%d, width=%g)\n",
                     search->isVisible(), search->width());
        return false;
    }
    view.resize(480, 854);
    QCoreApplication::processEvents();
    search->setProperty("text", QStringLiteral("not present"));
    search->setProperty("submitted", QStringLiteral("not present"));
    probe.setLogQuery(QStringLiteral("not present"));
    QCoreApplication::processEvents();
    if (logText->property("text").toString() != QStringLiteral("No matching log lines.")) return false;
    search->setProperty("text", QString());
    menu->setProperty("active", false);
    QTest::qWait(100);
    if (!QMetaObject::invokeMethod(clear, "clicked")) return false;
    QQmlExpression currentPage(qmlContext(root), root, QStringLiteral("pageStack.currentPage"));
    auto activePage = [&]() { return currentPage.evaluate().value<QObject *>(); };
    auto waitForCleanupDialog = [&]() -> QObject * {
        for (int i = 0; i < 50; ++i) {
            QObject *page = activePage();
            if (page && page->objectName() == QStringLiteral("clearLogFolderDialog")) return page;
            QTest::qWait(20);
        }
        return nullptr;
    };
    if (!waitForCleanupDialog() || probe.clearLogsCount != 0) {
        std::fprintf(stderr, "Cleanup did not wait for confirmation\n");
        return false;
    }
    cancelDialog.evaluate();
    if (cancelDialog.hasError() || probe.clearLogsCount != 0) {
        std::fprintf(stderr, "Cleanup cancellation failed\n");
        return false;
    }
    QTest::qWait(100);
    if (!QMetaObject::invokeMethod(clear, "clicked")) return false;
    auto *clearDialog = waitForCleanupDialog();
    if (!clearDialog || !QMetaObject::invokeMethod(clearDialog, "accepted") ||
        probe.clearLogsCount != 1 || !probe.coreLog().isEmpty() ||
        message->property("text").toString() != QStringLiteral("Current log cleared. Files deleted: 2.")) {
        std::fprintf(stderr, "Cleanup confirmation failed (dialog: %d; calls: %d; message: %s)\n",
                     clearDialog != nullptr, probe.clearLogsCount, qPrintable(message->property("text").toString()));
        return false;
    }
    popDialog.evaluate();
    if (popDialog.hasError()) return false;
    QTest::qWait(100);
    const bool disabled = QMetaObject::invokeMethod(toggle, "clicked") && !probe.detailedLogEnabled() &&
                          !content->isVisible() && !save->isVisible() && !send->isVisible() && !clear->isVisible();
    menu->setProperty("active", false);
    return disabled;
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
    if (argc != 2 && !(argc == 3 && (QByteArray(argv[2]) == "--permissions-only" ||
                                     QByteArray(argv[2]) == "--rpm-menu-only" ||
                                     QByteArray(argv[2]) == "--gesture-setting-only" ||
                                     QByteArray(argv[2]) == "--detailed-log-only" ||
                                     QByteArray(argv[2]) == "--log-search-only" ||
                                     QByteArray(argv[2]) == "--auto-rpm-only" ||
                                     QByteArray(argv[2]) == "--launch-install-only" ||
                                     QByteArray(argv[2]) == "--cover-only" ||
                                     QByteArray(argv[2]) == "--microg-only" ||
                                     QByteArray(argv[2]) == "--store-only" ||
                                     QByteArray(argv[2]) == "--android-ui-only" ||
                                     QByteArray(argv[2]) == "--manager-update-only" ||
                                     QByteArray(argv[2]) == "--translation-only"))) return 2;
    QTranslator translator;
    if (argc == 3 && QByteArray(argv[2]) == "--translation-only" &&
        (!translator.load(QString::fromLocal8Bit(qgetenv("ANDROID_COMPATIBILITY_LAYER_TRANSLATION_QM"))) ||
         !app.installTranslator(&translator))) return 1;
    FakeProbe probe;
    FakeMicrog microg;
    FakeMicrog store;
    FakeAuth auth;
    {
        QQuickView view;
        view.setResizeMode(QQuickView::SizeRootObjectToView);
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
        if (argc == 3 && QByteArray(argv[2]) == "--android-ui-only") {
            auto *prompt = root->findChild<QQuickItem *>(QStringLiteral("installConfirmation"));
            if (!prompt || !prompt->parentItem() || !prompt->parentItem()->setProperty("section", 2)) return 1;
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
        if (argc == 3 && QByteArray(argv[2]) == "--log-search-only") {
            auto *prompt = root->findChild<QQuickItem *>(QStringLiteral("installConfirmation"));
            if (!prompt || !prompt->parentItem() || !prompt->parentItem()->setProperty("section", 1)) return 1;
            probe.setDetailedLogEnabled(true);
            probe.setCoreLog(QStringLiteral("Manager first line\nStandalone second line\n"));
            QCoreApplication::processEvents();
            auto *log = root->findChild<QQuickItem *>(QStringLiteral("coreLogText"));
            auto *search = root->findChild<QQuickItem *>(QStringLiteral("logSearch"));
            if (!log || !search || !search->isVisible() ||
                log->property("text").toString() != probe.coreLog()) return 1;
            search->setProperty("text", QStringLiteral("sTaNdAlOnE"));
            search->setProperty("submitted", QStringLiteral("sTaNdAlOnE"));
            probe.setLogQuery(QStringLiteral("sTaNdAlOnE"));
            QCoreApplication::processEvents();
            if (log->property("text").toString() != QStringLiteral("Standalone second line")) return 1;
            view.resize(854, 480);
            QCoreApplication::processEvents();
            if (!search->isVisible() || search->width() <= 0 || search->width() > view.width() ||
                log->property("text").toString() != QStringLiteral("Standalone second line")) return 1;
            search->setProperty("text", QStringLiteral("not present"));
            search->setProperty("submitted", QStringLiteral("not present"));
            probe.setLogQuery(QStringLiteral("not present"));
            QCoreApplication::processEvents();
            if (log->property("text").toString() != QStringLiteral("No matching log lines.")) return 1;
            search->setProperty("text", QString());
            QCoreApplication::processEvents();
            return log->property("text").toString() == probe.coreLog() ? 0 : 1;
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
            if (!apps || apps->property("count").toInt() != 7 || !install || !save || !store || !storeWithoutLogs || !banner ||
                !store->property("iconSource").toUrl().toString().contains(QStringLiteral("cover-aurora-store-")) ||
                save->property("iconSource").toUrl().toString() != QStringLiteral("image://theme/icon-s-export") ||
                !storeMenu || !QMetaObject::invokeMethod(storeMenu, "clicked") || probe.storeOpenCount != 1 ||
                probe.activationCount != 0)
                return 1;
            if (!QMetaObject::invokeMethod(storeWithoutLogs, "triggered") ||
                probe.storeOpenCount != 2 || probe.activationCount != 1 || probe.activationAtStoreOpen != 1)
                return 1;
            probe.officialStoreBusy = true;
            if (!QMetaObject::invokeMethod(storeWithoutLogs, "triggered") ||
                probe.storeOpenCount != 2 || probe.activationCount != 1)
                return 1;
            probe.officialStoreBusy = false;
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
                apps->property("count").toInt() != 7) {
                std::fprintf(stderr, "Landscape columns or odd app count is incorrect\n");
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
                probe.storeOpenCount != 3 || probe.activationCount != 2 || probe.activationAtStoreOpen != 2)
                return 1;
            probe.setDetailedLogEnabled(false);
            if (withLogs->property("enabled").toBool() || !withoutLogs->property("enabled").toBool() ||
                !QMetaObject::invokeMethod(save, "triggered") || probe.saveLogCount != 1) return 1;
            if (!QMetaObject::invokeMethod(install, "triggered") || probe.activationCount != 3) return 1;
            QQmlExpression picker(qmlContext(root), root,
                                  QStringLiteral("pageStack.currentPage.title"));
            if (picker.evaluate().toString() != QStringLiteral("Select APK or bundle") || picker.hasError()) return 1;
            delete cover;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--launch-install-only") {
            probe.setVisible(false);
            QQuickItem *banner = root->findChild<QQuickItem *>(QStringLiteral("launchInstallBanner"));
            QQuickItem *page = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            QQuickItem *install = root->findChild<QQuickItem *>(QStringLiteral("confirmLaunchInstall"));
            QQuickItem *dismiss = root->findChild<QQuickItem *>(QStringLiteral("dismissLaunchInstall"));
            if (!banner || !page || !install || !dismiss || banner->isVisible()) {
                std::fprintf(stderr, "Initial banner state: banner=%d install=%d dismiss=%d visible=%d\n",
                             bool(banner), bool(install), bool(dismiss),
                             banner && banner->property("visible").toBool());
                return 1;
            }
            emit probe.standaloneInstallOffered(QStringLiteral("org.example.second"), QStringLiteral("Launch failed"));
            if (!banner->property("visible").toBool() ||
                banner->property("appPackage").toString() != QStringLiteral("org.example.second") ||
                banner->property("errorMessage").toString() != QStringLiteral("Launch failed")) {
                std::fprintf(stderr, "Offer banner not shown\n");
                return 1;
            }
            if (banner->parentItem() != page ||
                root->property("allowedOrientations") != page->property("allowedOrientations") ||
                page->property("_allowedOrientations") != page->property("allowedOrientations")) {
                std::fprintf(stderr, "RPM offer is not attached to the rotating page\n");
                return 1;
            }
            struct Layout { int rotation; int width; int height; };
            for (const Layout &layout : {
                     Layout{0, 480, 854}, Layout{90, 854, 480}, Layout{270, 320, 240}}) {
                page->setRotation(layout.rotation);
                page->setWidth(layout.width);
                page->setHeight(layout.height);
                QCoreApplication::processEvents();
                if (!fits(banner, page) || !fits(install, banner) || !fits(dismiss, banner)) {
                    std::fprintf(stderr, "RPM offer geometry invalid at %d degrees (%dx%d)\n",
                                 layout.rotation, layout.width, layout.height);
                    return 1;
                }
            }
            probe.setRpmState(true, QString());
            if (install->property("enabled").toBool()) {
                std::fprintf(stderr, "Install enabled during RPM operation\n");
                return 1;
            }
            probe.setRpmState(false, QString());
            QQmlExpression allOrientations(qmlContext(root), root,
                                           QStringLiteral("window.auroraOrientations()"));
            bool orientationValueOk = false;
            const int expectedAuroraOrientations =
                allOrientations.evaluate().toInt(&orientationValueOk);
            if (!install->property("enabled").toBool() || !click(install) ||
                probe.rpmPackage != QStringLiteral("org.example.second") ||
                banner->property("visible").toBool() ||
                !orientationValueOk ||
                root->property("allowedOrientations").toInt() != expectedAuroraOrientations) {
                std::fprintf(stderr, "Install action failed\n");
                return 1;
            }
            emit probe.standaloneInstallOffered(QStringLiteral("org.example.other"), QString());
            if (!banner->property("visible").toBool() || !click(dismiss) ||
                banner->property("visible").toBool() ||
                probe.rpmPackage != QStringLiteral("org.example.second")) {
                std::fprintf(stderr, "Dismiss action failed\n");
                return 1;
            }
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--manager-update-only") {
            probe.setVisible(false);
            QQuickItem *page = root->findChild<QQuickItem *>(QStringLiteral("launcherPage"));
            QQuickItem *action = root->findChild<QQuickItem *>(QStringLiteral("checkManagerUpdate"));
            QQuickItem *progress = root->findChild<QQuickItem *>(QStringLiteral("managerUpdateProgress"));
            QQuickItem *automatic = root->findChild<QQuickItem *>(QStringLiteral("autoCheckManagerUpdate"));
            QQuickItem *about = root->findChild<QQuickItem *>(QStringLiteral("managerAboutVersion"));
            QQuickItem *description = root->findChild<QQuickItem *>(QStringLiteral("managerAboutDescription"));
            QQuickItem *header = root->findChild<QQuickItem *>(QStringLiteral("managerAboutHeader"));
            QQuickItem *updateHeading = root->findChild<QQuickItem *>(QStringLiteral("managerUpdateHeading"));
            QQuickItem *updateDescription = root->findChild<QQuickItem *>(QStringLiteral("managerUpdateDescription"));
            QQuickItem *googleServices = root->findChild<QQuickItem *>(QStringLiteral("googleServicesSettings"));
            QQuickItem *aboutHeading = root->findChild<QQuickItem *>(QStringLiteral("managerAboutHeading"));
            QQuickItem *notes = root->findChild<QQuickItem *>(QStringLiteral("managerReleaseNotes"));
            QQuickItem *icon = root->findChild<QQuickItem *>(QStringLiteral("managerAboutIcon"));
            QList<QQuickItem *> usedLinks, optionalLinks;
            if (page) {
                coverItemsNamed(page, QStringLiteral("usedProjectLink"), &usedLinks);
                coverItemsNamed(page, QStringLiteral("optionalProjectLink"), &optionalLinks);
            }
            if (!page || !action || !progress || !automatic || !about || !description || !header || !notes || !icon ||
                !updateHeading || !updateDescription || !googleServices || !aboutHeading ||
                !root->findChild<QObject *>(QStringLiteral("managerProjectLink")) ||
                usedLinks.size() != 16 || optionalLinks.size() != 2 ||
                !page->setProperty("section", 2) ||
                !about->property("text").toString().contains(QStringLiteral("0.3.2-1")) ||
                !notes->property("visible").toBool() ||
                icon->property("status").toInt() != 1 ||
                icon->property("sourceSize").toSize() != QSize(512, 512) ||
                !notes->property("text").toString().contains(QStringLiteral("integrated Megler updates")) ||
                !notes->property("text").toString().contains(QStringLiteral("reduced the package size by about 5 times")) ||
                !notes->property("text").toString().startsWith(QStringLiteral("- games work!!!1!;")) ||
                notes->property("text").toString().count(QLatin1Char('\n')) != 5) {
                std::fprintf(stderr, "Update or about section missing: page=%d action=%d progress=%d auto=%d about=%d project=%d used=%d optional=%d\n",
                             bool(page), bool(action), bool(progress), bool(automatic), bool(about),
                             bool(root->findChild<QObject *>(QStringLiteral("managerProjectLink"))),
                             usedLinks.size(), optionalLinks.size());
                return 1;
            }
            const QList<QQuickItem *> settingsItems = updateHeading->parentItem()->childItems();
            if (updateDescription->parentItem() != updateHeading->parentItem() ||
                googleServices->parentItem() != updateHeading->parentItem() ||
                aboutHeading->parentItem() != updateHeading->parentItem() ||
                settingsItems.indexOf(updateHeading) >= settingsItems.indexOf(updateDescription) ||
                settingsItems.indexOf(updateDescription) + 1 != settingsItems.indexOf(googleServices) ||
                settingsItems.indexOf(googleServices) >= settingsItems.indexOf(aboutHeading)) {
                std::fprintf(stderr, "Update section is not directly before Google services\n");
                return 1;
            }
            if (!click(automatic) || !probe.autoCheckManagerUpdate()) {
                std::fprintf(stderr, "Automatic update check setting failed\n");
                return 1;
            }
            for (const QSize size : {QSize(480, 854), QSize(854, 480), QSize(320, 240)}) {
                view.resize(size);
                page->setSize(size);
                QTest::qWait(100);
                if (!fitsHorizontally(action, action->parentItem()) ||
                    !fitsHorizontally(notes, notes->parentItem()) ||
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
            if (progress->isVisible() || !click(action)) {
                std::fprintf(stderr, "Update action could not be invoked\n"); return 1;
            }
            QCoreApplication::processEvents();
            if (!probe.managerUpdateBusy() || !progress->isVisible() ||
                !progress->property("indeterminate").toBool() || action->property("enabled").toBool()) {
                std::fprintf(stderr, "Update check indicator state is incorrect: busy=%d visible=%d indeterminate=%d enabled=%d\n",
                             probe.managerUpdateBusy(), progress->isVisible(),
                             progress->property("indeterminate").toBool(), action->property("enabled").toBool()); return 1;
            }
            probe.setManagerUpdate(true, 42);
            QCoreApplication::processEvents();
            if (progress->property("indeterminate").toBool() ||
                qAbs(progress->property("value").toReal() - 0.42) > 0.001) {
                std::fprintf(stderr, "Update percentage state is incorrect\n"); return 1;
            }
            probe.setManagerUpdate(false, -1);
            QCoreApplication::processEvents();
            if (progress->isVisible() || !action->property("enabled").toBool()) return 1;
            return 0;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--auto-rpm-only") {
            probe.setVisible(false);
            QObject *page = root->findChild<QObject *>(QStringLiteral("launcherPage"));
            QQuickItem *toggle = root->findChild<QQuickItem *>(QStringLiteral("autoInstallRpm"));
            QObject *banner = root->findChild<QObject *>(QStringLiteral("libraryAddedBanner"));
            if (!page || !toggle || !banner) {
                std::fprintf(stderr, "Automatic RPM controls unavailable: page=%d toggle=%d banner=%d\n",
                             bool(page), bool(toggle), bool(banner));
                return 1;
            }
            const bool sectionSet = page->setProperty("section", 2);
            const bool initiallyChecked = toggle->property("checked").toBool();
            const bool invoked = click(toggle);
            if (!sectionSet || initiallyChecked || !invoked || !probe.autoInstallRpm() ||
                !toggle->property("checked").toBool()) {
                std::fprintf(stderr, "Automatic RPM toggle failed: section=%d initial=%d invoked=%d setting=%d checked=%d\n",
                             sectionSet, initiallyChecked, invoked, probe.autoInstallRpm(), toggle->property("checked").toBool());
                return 1;
            }
            emit probe.libraryAppAddedNotice(QStringLiteral("org.example.new"));
            if (banner->property("previewBody").toString() != QStringLiteral("Added org.example.new to the library.")) {
                std::fprintf(stderr, "Library banner missing\n");
                return 1;
            }
            QQmlExpression visible(qmlContext(root), root,
                                  QStringLiteral("libraryIsVisible(pageStack.currentPage, true)"));
            if (visible.evaluate().toBool() || visible.hasError() || !page->setProperty("section", 0) ||
                !visible.evaluate().toBool() || visible.hasError()) {
                std::fprintf(stderr, "Library visibility detection failed: %s\n", qPrintable(visible.error().toString()));
                return 1;
            }
            QQmlExpression background(qmlContext(root), root,
                                     QStringLiteral("libraryIsVisible(pageStack.currentPage, false)"));
            if (background.evaluate().toBool() || background.hasError()) return 1;
            probe.setVisible(true);
            if (visible.evaluate().toBool() || visible.hasError()) return 1;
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
            store.setBlurredCurrentFrame(true);
            store.setBackPreview(false);
            QCoreApplication::processEvents();
            if (glass->property("requested").toBool() ||
                backLoader->property("item").value<QObject *>() != savedSurface) {
                std::fprintf(stderr, "Store blurred current frame must retain the preview surface\n");
                return 1;
            }
            store.setBlurredCurrentFrame(false);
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
            QObject *repeater = root->findChild<QObject *>(QStringLiteral("storeDownloadsRepeater"));
            QQuickItem *download = nullptr;
            if (!repeater || !QMetaObject::invokeMethod(repeater, "itemAt",
                    Q_RETURN_ARG(QQuickItem *, download), Q_ARG(int, 0))) return 1;
            auto *progress = download ? download->findChild<QQuickItem *>(QStringLiteral("libraryDownloadProgress")) : nullptr;
            if (!download || !progress || qAbs(progress->property("value").toReal() - 0.25) > 0.001 ||
                download->width() <= 0 || !download->parentItem() || download->width() > download->parentItem()->width()) {
                std::fprintf(stderr, "Download card or landscape progress is invalid: repeater=%p count=%d item=%p progress=%p value=%f width=%f parent=%f\n",
                             static_cast<void *>(repeater), repeater ? repeater->property("count").toInt() : -1,
                             static_cast<void *>(download), static_cast<void *>(progress),
                             progress ? progress->property("value").toReal() : -1,
                             download ? download->width() : -1,
                             download && download->parentItem() ? download->parentItem()->width() : -1);
                return 1;
            }
            store.downloads = {QVariantMap{{QStringLiteral("title"), QStringLiteral("Example")},
                                           {QStringLiteral("text"), QString()},
                                           {QStringLiteral("max"), 0}, {QStringLiteral("progress"), 0},
                                           {QStringLiteral("indeterminate"), true}}};
            emit store.storeDownloadsChanged();
            QCoreApplication::processEvents();
            download = nullptr;
            if (!QMetaObject::invokeMethod(repeater, "itemAt",
                    Q_RETURN_ARG(QQuickItem *, download), Q_ARG(int, 0))) return 1;
            auto *spinner = download ? download->findChild<QQuickItem *>(QStringLiteral("libraryDownloadSpinner")) : nullptr;
            if (!spinner || !spinner->property("running").toBool()) {
                std::fprintf(stderr, "Indeterminate download did not show a spinner\n");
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
            if (repeater->property("count").toInt() != 1) {
                std::fprintf(stderr, "Download card disappeared before import began\n");
                return 1;
            }
            download = nullptr;
            if (!QMetaObject::invokeMethod(repeater, "itemAt",
                    Q_RETURN_ARG(QQuickItem *, download), Q_ARG(int, 0))) return 1;
            spinner = download ? download->findChild<QQuickItem *>(QStringLiteral("libraryDownloadSpinner")) : nullptr;
            if (!spinner || !spinner->property("running").toBool()) {
                std::fprintf(stderr, "Completed download did not show import spinner\n");
                return 1;
            }
            probe.setBusy(true);
            QCoreApplication::processEvents();
            if (repeater->property("count").toInt() != 1) return 1;
            QObject *installedRepeater = root->findChild<QObject *>(QStringLiteral("installedAppsRepeater"));
            if (!installedRepeater) return 1;
            const int installedBefore = installedRepeater->property("count").toInt();
            probe.addApp(QStringLiteral("org.example.new"));
            if (installedRepeater->property("count").toInt() != installedBefore + 1 ||
                repeater->property("count").toInt() != 1) {
                std::fprintf(stderr, "Installed card did not appear before the loading card was removed\n");
                return 1;
            }
            emit probe.libraryAppAddedNotice(QStringLiteral("org.example.new"));
            if (installedRepeater->property("count").toInt() != installedBefore + 1 ||
                repeater->property("count").toInt() != 0) {
                std::fprintf(stderr, "Loading card did not transition to the installed card\n");
                return 1;
            }
            probe.setBusy(false);
            QCoreApplication::processEvents();
            if (repeater->property("count").toInt() != 0) return 1;
            QObject *importRepeater = root->findChild<QObject *>(QStringLiteral("libraryImportRepeater"));
            probe.setBusy(true);
            QCoreApplication::processEvents();
            if (!importRepeater || importRepeater->property("count").toInt() != 1) {
                std::fprintf(stderr, "Local APK import did not show a loading card\n");
                return 1;
            }
            emit probe.libraryAppAddedNotice(QStringLiteral("org.example.local"));
            probe.setBusy(false);
            QCoreApplication::processEvents();
            if (importRepeater->property("count").toInt() != 0) return 1;
            probe.setBusy(true);
            QCoreApplication::processEvents();
            if (importRepeater->property("count").toInt() != 1) return 1;
            probe.setBusy(false);
            QCoreApplication::processEvents();
            if (importRepeater->property("count").toInt() != 0) return 1;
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
        if (argc == 3 && QByteArray(argv[2]) == "--detailed-log-only") {
            auto prompt = root->findChild<QQuickItem *>(QStringLiteral("installConfirmation"));
            if (!prompt || !prompt->parentItem()) return 1;
            probe.setVisible(false);
            if (!prompt->parentItem()->setProperty("section", 1)) return 1;
            return checkDetailedLog(root, probe, view) ? 0 : 1;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--translation-only") {
            QObject *button = root->findChild<QObject *>(QStringLiteral("installApk"));
            QObject *notes = root->findChild<QObject *>(QStringLiteral("managerReleaseNotes"));
            QObject *nativeUi = root->findChild<QObject *>(QStringLiteral("nativeUiEnabled"));
            if (!button || button->property("text").toString() !=
                QString::fromUtf8("Добавить установочный пакет") || !nativeUi ||
                nativeUi->property("text").toString() != QString::fromUtf8("Дополнительные элементы Авроры") ||
                !nativeUi->property("description").toString().startsWith(
                    QString::fromUtf8("Использовать дополнительные элементы управления")) ||
                nativeUi->property("description").toString().contains(QStringLiteral("WebView")) || !notes ||
                !notes->property("text").toString().contains(
                    QString::fromUtf8("интегрировали обновления Megler")) ||
                !notes->property("text").toString().endsWith(
                    QString::fromUtf8("уменьшили пакет в ~5 раз")) ||
                !notes->property("text").toString().startsWith(QString::fromUtf8("- работают игры!!!1!;")) ||
                notes->property("text").toString().count(QLatin1Char('\n')) != 5) return 1;
            return 0;
        }
        auto prompt = root->findChild<QQuickItem *>(QStringLiteral("installConfirmation"));
        auto cancel = root->findChild<QQuickItem *>(QStringLiteral("cancelInstall"));
        auto confirm = root->findChild<QQuickItem *>(QStringLiteral("confirmInstall"));
        auto scroll = root->findChild<QQuickItem *>(QStringLiteral("installConfirmationScroll"));
        auto warning = root->findChild<QQuickItem *>(QStringLiteral("installWarning"));
        if (!probe.uiReady || !prompt || !cancel || !confirm || !scroll || !warning ||
            !prompt->isVisible() || !prompt->parentItem() ||
            !prompt->parentItem()->property("__silica_page").isValid() ||
            warning->property("text").toString().isEmpty()) {
            std::fprintf(stderr, "Confirmation or current page not ready\n");
            return 1;
        }

        QQuickItem *page = prompt->parentItem();
        QObject *addApk = root->findChild<QObject *>(QStringLiteral("installApk"));
        if (!addApk || root->findChild<QObject *>(QStringLiteral("addApkToLibrary")) ||
            addApk->property("text").toString() != QStringLiteral("Add APK or bundle")) {
            std::fprintf(stderr, "Library add action is not confined to the pulley menu\n");
            return 1;
        }
        QQuickItem *mainScroll = root->findChild<QQuickItem *>(QStringLiteral("mainScroll"));
        QQuickItem *navigationBackground = root->findChild<QQuickItem *>(QStringLiteral("navigationBackground"));
        if (!mainScroll || !mainScroll->clip() || !navigationBackground ||
            navigationBackground->property("color").value<QColor>().alpha() != 255) {
            std::fprintf(stderr, "Navigation background or content clipping is missing\n");
            return 1;
        }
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
                prompt->height() != page->height() || !fits(cancel, prompt) ||
                !fits(confirm, prompt) || scroll->height() <= 0) {
                std::fprintf(stderr, "Invalid confirmation geometry at %d degrees\n", layout.angle);
                std::fprintf(stderr, "page %.0fx%.0f prompt %.0fx%.0f cancel %d confirm %d scroll %.0f content %.0f warning %.0f\n",
                             page->width(), page->height(), prompt->width(), prompt->height(),
                             fits(cancel, prompt), fits(confirm, prompt), scroll->height(),
                             scroll->property("contentHeight").toReal(), warning->height());
                const QPointF pos = cancel->mapToItem(prompt, QPointF());
                std::fprintf(stderr, "visible page %d prompt %d cancel %d, cancel %.0f,%.0f %.0fx%.0f\n",
                             page->isVisible(), prompt->isVisible(), cancel->isVisible(), pos.x(), pos.y(),
                             cancel->width(), cancel->height());
                std::fprintf(stderr, "probe %d prompt property %d\n", probe.visible(), prompt->property("visible").toBool());
                return 1;
            }
            for (QQuickItem *button : {cancel, confirm}) {
                probe.answer = -1;
                if (!click(button) || probe.answer != (button == confirm ? 1 : 0) ||
                    probe.answerToken != QStringLiteral("test")) {
                    std::fprintf(stderr, "Button did not answer at %d degrees\n", layout.angle);
                    return 1;
                }
            }
        }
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
        if (prompt->parentItem() != page) {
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
        QObject *appsRepeater = root->findChild<QObject *>(QStringLiteral("installedAppsRepeater"));
        QQuickItem *appItem = nullptr;
        if (appsRepeater)
            QMetaObject::invokeMethod(appsRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, appItem), Q_ARG(int, 0));
        if (!appItem) {
            std::fprintf(stderr, "Library list does not contain its first app (repeater=%d count=%d)\n",
                         appsRepeater != nullptr, appsRepeater ? appsRepeater->property("count").toInt() : -1);
            return 1;
        }
        QObject *storeMenu = root->findChild<QObject *>(QStringLiteral("openOfficialStore"));
        if (page->property("apps").toList().size() != 7 ||
            appsRepeater->property("count").toInt() != 7 || !storeMenu ||
            !QMetaObject::invokeMethod(storeMenu, "clicked") || probe.storeOpenCount != 1) {
            std::fprintf(stderr, "Library list is incorrect\n");
            return 1;
        }
        QObject *icon = appItem->findChild<QObject *>(QStringLiteral("libraryAppIcon"));
        QTest::qWait(100);
        if (!icon || icon->property("status").toInt() != 1) {
            std::fprintf(stderr, "APK icon did not load\n");
            return 1;
        }
        auto grid = root->findChild<QQuickItem *>(QStringLiteral("libraryGrid"));
        QQuickItem *second = nullptr;
        QQuickItem *third = nullptr;
        QMetaObject::invokeMethod(appsRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, second), Q_ARG(int, 1));
        QMetaObject::invokeMethod(appsRepeater, "itemAt", Q_RETURN_ARG(QQuickItem *, third), Q_ARG(int, 2));
        QQmlExpression expectedColumns(qmlContext(page), page,
            QStringLiteral("Screen.sizeCategory >= Screen.Large ? 2 : 1"));
        if (!grid || !second || !third || expectedColumns.hasError() ||
            grid->property("columns").toInt() != expectedColumns.evaluate().toInt() ||
            grid->x() <= 0 || grid->width() >= page->width()) {
            std::fprintf(stderr, "Library grid layout is incorrect (x=%.0f y=%.0f width=%.0f page=%.0f)\n",
                         grid ? grid->x() : -1, grid ? grid->y() : -1,
                         grid ? grid->width() : -1, page->width());
            return 1;
        }
        if (!grid->setProperty("columns", 2)) return 1;
        QTest::qWait(100);
        const qreal spacing = grid->property("spacing").toReal();
        if (spacing <= 0 || qAbs(appItem->width() * 2 + spacing - grid->width()) > 1 ||
            second->x() <= appItem->x() || second->y() != appItem->y() ||
            third->x() != appItem->x() || third->y() <= appItem->y()) {
            std::fprintf(stderr, "Tablet library layout is incorrect\n");
            return 1;
        }
        if (!grid->setProperty("columns", 1)) return 1;
        QTest::qWait(100);
        if (qAbs(appItem->width() - grid->width()) > 1 ||
            second->x() != appItem->x() || second->y() <= appItem->y()) {
            std::fprintf(stderr, "Phone library layout is incorrect\n");
            return 1;
        }
        if (!click(appItem)) {
            std::fprintf(stderr, "App library item could not be opened\n");
            return 1;
        }
        QTest::qWait(500);
        if (!root->findChild<QObject *>(QStringLiteral("appDetailsScroll")) ||
            prompt->parentItem()->property("appPackage").toString() != QStringLiteral("org.example.other") ||
            !probe.openedPackage.isEmpty()) {
            std::fprintf(stderr, "Opening an app from the library did not show its details\n");
            return 1;
        }
        if (argc == 3 && QByteArray(argv[2]) == "--permissions-only") {
            if (root->findChild<QObject *>(QStringLiteral("appPermissions")) ||
                probe.permissionInfoPackage != QStringLiteral("org.example.other") ||
                probe.permissionInfo.value(QStringLiteral("permissions")).toList().value(0).toString() !=
                    QStringLiteral("android.permission.CAMERA")) {
                std::fprintf(stderr, "Permissions were not loaded from the app details\n");
                return 1;
            }
            QObject *repeater = root->findChild<QObject *>(QStringLiteral("permissionsRepeater"));
            QQuickItem *toggle = nullptr;
            if (repeater)
                QMetaObject::invokeMethod(repeater, "itemAt", Q_RETURN_ARG(QQuickItem *, toggle), Q_ARG(int, 0));
            if (!toggle || !toggle->property("checked").toBool()) {
                std::fprintf(stderr, "Permission switch missing or not enabled\n");
                return 1;
            }
            if (!click(toggle)) {
                std::fprintf(stderr, "Could not change permission switch\n");
                return 1;
            }
            if (probe.permissionPackage != QStringLiteral("org.example.other") ||
                probe.permissionGroup != QStringLiteral("camera") || probe.permissionAllowed) {
                std::fprintf(stderr, "Permission action was not forwarded: package=%s group=%s allowed=%d checked=%d\n",
                             qPrintable(probe.permissionPackage), qPrintable(probe.permissionGroup),
                             probe.permissionAllowed, toggle->property("checked").toBool());
                return 1;
            }
            return 0;
        }
        QQuickItem *rpmItem = root->findChild<QQuickItem *>(QStringLiteral("installAsRpm"));
        QObject *detailsMenu = root->findChild<QObject *>(QStringLiteral("appDetailsPulleyMenu"));
        QQuickItem *remove = root->findChild<QQuickItem *>(QStringLiteral("removeFromLibrary"));
        if (!detailsMenu || !rpmItem || !remove ||
            detailsMenu->findChild<QObject *>(QStringLiteral("installAsRpm")) != rpmItem ||
            detailsMenu->findChild<QObject *>(QStringLiteral("removeFromLibrary")) != remove ||
            detailsMenu->findChild<QObject *>(QStringLiteral("appPermissions")) ||
            !rpmItem->property("enabled").toBool() || !QMetaObject::invokeMethod(rpmItem, "clicked") ||
            probe.rpmPackage != QStringLiteral("org.example.other")) {
            std::fprintf(stderr, "RPM action did not select the app\n");
            return 1;
        }
        probe.setRpmState(true, QStringLiteral("Creating standalone RPM..."));
        QCoreApplication::processEvents();
        QObject *rpmStatus = root->findChild<QObject *>(QStringLiteral("detailRpmStatus"));
        QObject *rpmProgress = root->findChild<QObject *>(QStringLiteral("detailRpmProgress"));
        view.resize(854, 480);
        QTest::qWait(100);
        if (rpmItem->property("enabled").toBool() || remove->property("enabled").toBool() || !rpmStatus ||
            !rpmStatus->property("visible").toBool() || !rpmProgress ||
            !rpmProgress->property("visible").toBool() || !rpmProgress->property("indeterminate").toBool() ||
            rpmProgress->property("width").toReal() > view.width()) {
            std::fprintf(stderr, "RPM creation status is not visible or the button remains enabled\n");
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
            QStringLiteral("rpmDetailsAreVisible(pageStack.currentPage, true, 'org.example.other')"));
        QQmlExpression rpmInactive(qmlContext(root), root,
            QStringLiteral("rpmDetailsAreVisible(pageStack.currentPage, false, 'org.example.other')"));
        QQmlExpression rpmDifferent(qmlContext(root), root,
            QStringLiteral("rpmDetailsAreVisible(pageStack.currentPage, true, 'org.example.different')"));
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
        if (!remove || remove->property("enabled").toBool() ||
            root->findChild<QObject *>(QStringLiteral("forceCloseFromLibrary")) ||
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
        if (!remove->property("enabled").toBool() || !QMetaObject::invokeMethod(remove, "clicked")) return 1;
        QTest::qWait(500);
        QObject *dialog = prompt->parentItem();
        if (!dialog || !QMetaObject::invokeMethod(dialog, "accept") ||
            probe.removedPackage != QStringLiteral("org.example.other")) {
            std::fprintf(stderr, "Library removal was not confirmed for the selected package\n");
            return 1;
        }
        QTest::qWait(500);
        if (prompt->parentItem() != page) {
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
        QQuickItem *mainMenu = root->findChild<QQuickItem *>(QStringLiteral("mainPulleyMenu"));
        if (!mainMenu || !mainMenu->isVisible() ||
            !page->setProperty("section", 1) || !mainMenu->isVisible() ||
            !page->setProperty("section", 2) || mainMenu->isVisible()) {
            std::fprintf(stderr, "Page menu visibility is incorrect\n");
            return 1;
        }
        QQuickItem *autoRpm = root->findChild<QQuickItem *>(QStringLiteral("autoInstallRpm"));
        QObject *addedBanner = root->findChild<QObject *>(QStringLiteral("libraryAddedBanner"));
        if (!autoRpm || !addedBanner || autoRpm->property("checked").toBool()) return 1;
        if (!click(autoRpm) || !probe.autoInstallRpm()) return 1;
        emit probe.libraryAppAddedNotice(QStringLiteral("org.example.new"));
        if (addedBanner->property("previewBody").toString() != QStringLiteral("Added org.example.new to the library.")) return 1;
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
        if (root->findChild<QObject *>(QStringLiteral("favoriteAppLimit")) ||
            root->findChild<QObject *>(QStringLiteral("alwaysInstallRpm"))) return 1;
        page->setRotation(0);
        page->setWidth(480);
        page->setHeight(854);
        view.resize(480, 854);
        QTest::qWait(100);
        QQuickItem *microgSection = root->findChild<QQuickItem *>(QStringLiteral("microgSection"));
        if (!microgSection || !microgSection->isVisible() ||
            root->findChild<QObject *>(QStringLiteral("googleServicesProvider")) ||
            root->findChild<QObject *>(QStringLiteral("selectGoogleServicesCompanionApk")) ||
            probe.microgOpenCount != 0 || probe.updateCalled) {
            std::fprintf(stderr, "microG settings visibility is incorrect\n");
            return 1;
        }
        QQuickItem *updateMicrog = root->findChild<QQuickItem *>(QStringLiteral("downloadGoogleServices"));
        QQuickItem *openMicrog = root->findChild<QQuickItem *>(QStringLiteral("openGoogleServices"));
        QQuickItem *selectMicrog = root->findChild<QQuickItem *>(QStringLiteral("selectGoogleServicesApk"));
        QObject *configureLabel = openMicrog ? openMicrog->findChild<QObject *>(QStringLiteral("actionLabel")) : nullptr;
        QObject *downloadLabel = updateMicrog ? updateMicrog->findChild<QObject *>(QStringLiteral("actionLabel")) : nullptr;
        QObject *selectLabel = selectMicrog ? selectMicrog->findChild<QObject *>(QStringLiteral("actionLabel")) : nullptr;
        QObject *storeOnline = root->findChild<QObject *>(QStringLiteral("updateOfficialStoreOnline"));
        QObject *storeLocal = root->findChild<QObject *>(QStringLiteral("updateOfficialStoreLocal"));
        QObject *storeDownloadLabel = storeOnline ? storeOnline->findChild<QObject *>(QStringLiteral("actionLabel")) : nullptr;
        QObject *storeSelectLabel = storeLocal ? storeLocal->findChild<QObject *>(QStringLiteral("actionLabel")) : nullptr;
        if (!openMicrog || !updateMicrog || !selectMicrog ||
            openMicrog->parentItem() != updateMicrog->parentItem() ||
            selectMicrog->parentItem() != updateMicrog->parentItem() ||
            !configureLabel || configureLabel->property("text").toString() != QStringLiteral("Configure") ||
            !downloadLabel || downloadLabel->property("text").toString() != QStringLiteral("Download from GitHub") ||
            !selectLabel || selectLabel->property("text").toString() != QStringLiteral("Choose APK file") ||
            !storeDownloadLabel || storeDownloadLabel->property("text").toString() != QStringLiteral("Download from GitLab") ||
            !storeSelectLabel || storeSelectLabel->property("text").toString() != QStringLiteral("Choose APK file") ||
            !click(openMicrog) || probe.microgOpenCount != 1) {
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
        for (const char *name : {"openGoogleServices", "downloadGoogleServices", "selectGoogleServicesApk",
                                 "updateOfficialStoreOnline", "updateOfficialStoreLocal"}) {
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
            if (!label || label->width() + 0.1 < label->property("paintedWidth").toReal() ||
                label->height() + 0.1 < label->property("paintedHeight").toReal()) {
                std::fprintf(stderr, "Settings action text is clipped: %s (%gx%g / %gx%g)\n", name,
                             label ? label->width() : -1, label ? label->height() : -1,
                             label ? label->property("paintedWidth").toReal() : -1,
                             label ? label->property("paintedHeight").toReal() : -1);
                return 1;
            }
        }
        if (openMicrog->x() + openMicrog->width() > updateMicrog->x() ||
            updateMicrog->x() + updateMicrog->width() > selectMicrog->x()) {
            std::fprintf(stderr, "microG actions overlap\n");
            return 1;
        }
        if (qAbs(openMicrog->width() - updateMicrog->width()) > 0.1 ||
            qAbs(openMicrog->width() - selectMicrog->width()) > 0.1 ||
            qAbs(openMicrog->height() - updateMicrog->height()) > 0.1 ||
            qAbs(openMicrog->height() - selectMicrog->height()) > 0.1) {
            std::fprintf(stderr, "microG actions have different sizes\n");
            return 1;
        }
        view.resize(480, 854);
        QCoreApplication::processEvents();
        if (!page->setProperty("section", 1)) return 1;
        if (!mainMenu->isVisible()) {
            std::fprintf(stderr, "Log menu visibility is incorrect\n");
            return 1;
        }
        if (!checkDetailedLog(root, probe, view)) return 1;
    }
    if (probe.uiReady) return 1;
    std::puts("Install confirmation QML OK");
    return 0;
}

#include "install_request_qml_test.moc"
