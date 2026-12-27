#include "../probe.h"
#include "../../core/src/apk/mg_apk.h"

#include <QEventLoop>
#include <QElapsedTimer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSet>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <atomic>

static void check(bool ok, const char *description)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}

static QStringList rpmEvents;
static QStringList iconEvents;
static QList<QtMsgType> iconEventTypes;
class FakeStoreEndpoint : public EmbeddedStoreEndpoint
{
public:
    bool start(const QStringList &arguments, DiagnosticLog *,
               const std::function<void(int, bool)> &finished,
               const std::function<void(const QString &)> &logChanged,
               const std::function<void()> &logUnavailable, QString *error) override
    {
        args = arguments;
        callback = finished;
        logCallback = logChanged;
        unavailableCallback = logUnavailable;
        ++starts;
        if (failStart) {
            if (error) *error = QStringLiteral("test start failure");
            return false;
        }
        return true;
    }
    bool stopping() const override { return closing; }
    void stop() override { closing = true; }
    void cancelDownload() override { ++downloadCancels; closing = true; }
    QStringList args;
    std::function<void(int, bool)> callback;
    std::function<void(const QString &)> logCallback;
    std::function<void()> unavailableCallback;
    int starts = 0;
    int downloadCancels = 0;
    bool closing = false;
    bool failStart = false;
};

static void captureRpmEvents(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (message.startsWith(QLatin1String("Standalone RPM: pid="))) rpmEvents.append(message);
    if (message.startsWith(QLatin1String("RPM icon style:"))) {
        iconEvents.append(message);
        iconEventTypes.append(type);
    }
}

class RpmUrlReceiver : public QObject
{
    Q_OBJECT
public:
    QUrl received;
public slots:
    void open(const QUrl &url) { received = url; }
};

extern "C" bool mg_apk_read_info(const char *path, mg_apk_info *info)
{
    std::memset(info, 0, sizeof(*info));
    QFile file(QString::fromUtf8(path));
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray input = file.readAll();
    const char *package = input == "external" ? "org.install.external" :
                          input == "external1" ? "org.install.external1" :
                          input == "external2" ? "org.install.external2" :
                          input == "external3" ? "org.install.external3" :
                          input == "external4" ? "org.install.external4" :
                          input == "external5" ? "org.install.external5" :
                          input == "microg" ? "com.google.android.gms" :
                          input == "companion" ? "com.android.vending" :
                          input == "store" || input == "store2" ? "com.aurora.store" : nullptr;
    if (!package) return false;
    std::strcpy(info->package, package);
    std::strcpy(info->label, "Example");
    info->runnable = true;
    return true;
}
extern "C" bool mg_apk_is_microg(const char *path)
{
    QFile file(QString::fromUtf8(path));
    return file.open(QIODevice::ReadOnly) && file.readAll() == "microg";
}
extern "C" void mg_apk_info_free(mg_apk_info *) {}
extern "C" bool mg_apk_gms_name(const char *package)
{
    return std::strcmp(package, "com.google.android.gms") == 0;
}

static std::atomic<int> reportCalls{0};
static std::atomic<bool> reportOnMainThread{false};
static std::atomic<int> reportDelayMs{0};
static bool libraryReportTest = false;
extern "C" char *megler_apk_report(const char *path)
{
    ++reportCalls;
    if (!libraryReportTest) return nullptr;
    if (QThread::currentThread() == QCoreApplication::instance()->thread()) reportOnMainThread = true;
    const int delay = reportDelayMs.load();
    if (delay > 0) QThread::msleep(static_cast<unsigned long>(delay));
    QFile file(QString::fromUtf8(path));
    if (!file.open(QIODevice::ReadOnly)) return nullptr;
    const QByteArray contents = file.readAll();
    const char *package = contents == "external" ? "org.install.external" :
                          contents == "external1" ? "org.install.external1" :
                          contents == "external2" ? "org.install.external2" :
                          contents == "external3" ? "org.install.external3" :
                          contents == "external4" ? "org.install.external4" :
                          contents == "external5" ? "org.install.external5" : nullptr;
    if (!package) return nullptr;
    const QByteArray json = QByteArray("{\"ok\":true,\"runnable\":true,\"package\":\"") + package +
                            "\",\"label\":\"Example\"}";
    return ::strdup(json.constData());
}
extern "C" bool megler_apk_icon(const char *, uint8_t **, size_t *) { return false; }
extern "C" char *megler_apk_report_splits(const char *, const char *) { return nullptr; }
extern "C" bool megler_apk_icon_splits(const char *, const char *, uint8_t **, size_t *) { return false; }
extern "C" void megler_free(void *p) { std::free(p); }

static void writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    check(file.open(QIODevice::WriteOnly), "open input");
    check(file.write(contents) == contents.size(), "write input");
}

struct ProbeStoreDownloadTest
{
    static void allowUpdates(Probe &manager)
    {
        const auto allow = [](const QString &, const QString &, QString *, bool *) { return true; };
        manager.m_externalInstall.setUpdateGuard(allow);
        manager.m_bundleInstall.setUpdateGuard(allow);
    }
    static void blockUpdates(Probe &manager)
    {
        const auto block = [](const QString &, const QString &, QString *error, bool *) {
            if (error) *error = QStringLiteral("RPM installation was not confirmed");
            return false;
        };
        manager.m_externalInstall.setUpdateGuard(block);
        manager.m_bundleInstall.setUpdateGuard(block);
    }
    static void blockDowngrade(Probe &manager)
    {
        manager.m_bundleInstall.setUpdateGuard([](const QString &, const QString &, QString *error, bool *downgrade) {
            if (error) *error = QStringLiteral("A newer version is installed");
            if (downgrade) *downgrade = true;
            return false;
        });
    }
    static void blockSameVersion(Probe &manager)
    {
        manager.m_bundleInstall.setUpdateGuard([](const QString &, const QString &, QString *error, bool *versionRejected) {
            if (error) *error = QStringLiteral("The same version is installed");
            if (versionRejected) *versionRejected = true;
            return false;
        });
    }

    static void verifyBrowsingDuringImport(Probe &manager)
    {
        FakeStoreEndpoint helper;
        manager.setEmbeddedStoreHelper(&helper);
        manager.m_nativeStoreHelperRunning = true;
        check(QDir().mkpath(manager.nativeStoreHelperProtocolDirectory()), "create store protocol directory");
        check(manager.externalInstallBusy(), "import is active for concurrent store test");
        manager.loadPopularPlayStoreApps();
        check(manager.playStoreBrowsingBusy() && manager.externalInstallBusy(),
              "popular apps load during APK import");
        manager.cancelPlayStoreBrowsing();
        manager.searchPlayStore(QStringLiteral("example"));
        check(manager.playStoreBrowsingBusy() && manager.externalInstallBusy(),
              "search starts during APK import");
        manager.cancelPlayStoreBrowsing();
        manager.checkPlayStoreUpdates();
        check((manager.playStoreUpdatesBusy() || !manager.playStoreUpdatesStatus().isEmpty()) &&
              manager.externalInstallBusy(), "update check runs during APK import");
        if (manager.playStoreUpdatesBusy()) manager.cancelPlayStoreUpdatesCheck();
        check(manager.externalInstallBusy() && !helper.closing,
              "store requests do not stop the APK import");
        manager.m_nativeStoreHelperRunning = false;
        manager.setEmbeddedStoreHelper(nullptr);
    }

    static void run()
    {
        Probe manager(QStringLiteral("/runtime"));
        check(!manager.playStoreUpdatesAllCurrent(), "update check status starts unknown each session");
        QString downloadError;
        QObject::connect(&manager, &Probe::managerError, &manager,
                         [&downloadError](const QString &message) { downloadError = message; });
        for (const QString &title : {QString(), QStringLiteral("  "),
                                     QStringLiteral("org.example.unnamed")}) {
            downloadError.clear();
            manager.m_playStoreResults = {QVariantMap{
                {QStringLiteral("packageName"), QStringLiteral("org.example.unnamed")},
                {QStringLiteral("title"), title}}};
            manager.downloadPlayStoreApp(QStringLiteral("org.example.unnamed"));
            check(!manager.playStoreBusy() && manager.playStoreDownloadPackage().isEmpty() &&
                  manager.m_playStorePendingRequest.isEmpty() &&
                  !downloadError.isEmpty(),
                  "unnamed store downloads are rejected before starting");
        }
        manager.m_playStoreResults.clear();
        FakeStoreEndpoint helper;
        helper.closing = true;
        manager.setEmbeddedStoreHelper(&helper);
        manager.m_nativeStoreHelperRunning = true;
        manager.m_playStoreDownloadPackage = QStringLiteral("org.example.app");
        const QJsonObject request{{QStringLiteral("action"), QStringLiteral("download")},
                                  {QStringLiteral("packageName"), manager.m_playStoreDownloadPackage}};
        const QString directory = manager.nativeStoreHelperProtocolDirectory();
        check(QDir().mkpath(directory), "create store protocol directory");
        manager.beginNativeStoreRequest(request, QStringLiteral("Preparing"));
        check(manager.playStoreCanPauseDownload() && !manager.playStoreCanPauseUpdate(),
              "queued store download supports pause");
        manager.togglePlayStoreDownloadPause();
        check(manager.playStoreDownloadPaused(), "queued store download pauses");

        helper.closing = false;
        manager.m_playStorePendingRequest = QJsonObject();
        manager.postNativeStoreRequest(request, QStringLiteral("Preparing"));
        QFile control(QDir(directory).filePath(QStringLiteral("download-control.json")));
        check(control.open(QIODevice::ReadOnly), "read initial pause control");
        QJsonObject state = QJsonDocument::fromJson(control.readAll()).object();
        control.close();
        check(state.value(QStringLiteral("paused")).toBool() &&
              state.value(QStringLiteral("requestId")).toString() == manager.m_playStoreRequestId,
              "queued pause is published with the download request");

        const QJsonObject result{{QStringLiteral("requestId"), manager.m_playStoreRequestId},
                                 {QStringLiteral("action"), QStringLiteral("download")},
                                 {QStringLiteral("ok"), true},
                                 {QStringLiteral("packageName"), manager.m_playStoreDownloadPackage}};
        const QString resultPath = QDir(directory).filePath(QStringLiteral("result.json"));
        writeFile(resultPath, QJsonDocument(result).toJson(QJsonDocument::Compact));
        manager.pollNativeStoreHelper();
        check(manager.playStoreBusy() && !manager.m_playStoreRequestId.isEmpty(),
              "successful download result waits while paused");
        manager.togglePlayStoreDownloadPause();
        check(!manager.playStoreDownloadPaused() && control.open(QIODevice::ReadOnly),
              "active store download resumes");
        state = QJsonDocument::fromJson(control.readAll()).object();
        control.close();
        check(!state.value(QStringLiteral("paused")).toBool(), "resume is published to helper");
        manager.pollNativeStoreHelper();
        check(!manager.playStoreBusy() && manager.m_playStoreRequestId.isEmpty(),
              "resumed result is processed");
        check(QFile::remove(resultPath), "remove store test result");

        manager.m_playStoreDownloadPackage = QStringLiteral("org.example.app");
        manager.m_playStoreRequestAction = QStringLiteral("download");
        manager.postNativeStoreRequest(request, QStringLiteral("Preparing"));
        manager.togglePlayStoreDownloadPause();
        const QJsonObject failure{{QStringLiteral("requestId"), manager.m_playStoreRequestId},
                                  {QStringLiteral("action"), QStringLiteral("download")},
                                  {QStringLiteral("ok"), false},
                                  {QStringLiteral("error"), QStringLiteral("test failure")}};
        QString reportedError;
        QObject::connect(&manager, &Probe::managerError,
                         [&reportedError](const QString &error) { reportedError = error; });
        writeFile(resultPath, QJsonDocument(failure).toJson(QJsonDocument::Compact));
        manager.pollNativeStoreHelper();
        check(!manager.playStoreBusy() && !manager.playStoreDownloadPaused() &&
              reportedError == QLatin1String("test failure"),
              "download error is surfaced and clears pause while paused");
        check(QFile::remove(resultPath), "remove store failure result");

        helper.closing = true;
        manager.m_playStoreUpdating = true;
        manager.m_playStoreDownloadPackage = QStringLiteral("org.example.app");
        manager.beginNativeStoreRequest(request, QStringLiteral("Preparing"));
        check(manager.playStoreCanPauseUpdate(), "update pause API remains available");
        manager.togglePlayStoreUpdatePause();
        check(manager.playStoreUpdatePaused() && manager.playStoreDownloadPaused(),
              "update pause API controls shared pause");
        manager.cancelPlayStoreDownload();
        check(!manager.playStoreUpdatePaused() && !manager.playStoreDownloadPaused(),
              "canceling queued update clears pause");

        helper.closing = false;
        manager.m_playStoreDownloadPackage = QStringLiteral("org.example.app");
        manager.m_playStoreRequestAction = QStringLiteral("download");
        manager.postNativeStoreRequest(request, QStringLiteral("Downloading"));
        const QString downloadId = manager.m_playStoreRequestId;
        manager.loadPopularPlayStoreApps();
        check(manager.playStoreBrowsingBusy() && manager.playStoreBusy() &&
              manager.m_playStoreRequestId == downloadId, "catalog starts alongside download");
        const QString browseId = manager.m_playStoreBrowseRequestId;
        const QString browseResultPath = QDir(directory).filePath(QStringLiteral("browse-result.json"));
        const QJsonArray apps{QJsonObject{{QStringLiteral("packageName"), QStringLiteral("org.example.popular")},
                                          {QStringLiteral("title"), QStringLiteral("Popular")}}};
        writeFile(browseResultPath, QJsonDocument(QJsonObject{
            {QStringLiteral("requestId"), browseId}, {QStringLiteral("action"), QStringLiteral("popular")},
            {QStringLiteral("ok"), true}, {QStringLiteral("apps"), apps}}).toJson(QJsonDocument::Compact));
        manager.pollNativeStoreHelper();
        check(!manager.playStoreBrowsingBusy() && manager.playStoreBusy() &&
              manager.m_playStoreRequestId == downloadId && manager.playStoreResults().size() == 1,
              "catalog result does not interrupt download");
        manager.m_playStoreResults.clear();
        manager.loadPopularPlayStoreApps();
        check(!manager.playStoreBrowsingBusy() && manager.playStoreResults().size() == 1,
              "popular apps are restored from session cache");
        manager.refreshPopularPlayStoreApps();
        const QString replacedPopularId = manager.m_playStoreBrowseRequestId;
        manager.searchPlayStore(QStringLiteral("example"));
        const QString searchId = manager.m_playStoreBrowseRequestId;
        check(manager.playStoreBrowsingBusy() && searchId != replacedPopularId &&
              manager.m_playStoreBrowseActive.value(QStringLiteral("action")).toString() == QLatin1String("search") &&
              manager.playStoreBusy() && manager.m_playStoreRequestId == downloadId && !helper.closing,
              "search replaces loading popular apps without stopping download");
        QFile browseRequest(QDir(directory).filePath(QStringLiteral("browse-request.json")));
        check(browseRequest.open(QIODevice::ReadOnly), "open replacement search request");
        const QJsonObject searchRequest = QJsonDocument::fromJson(browseRequest.readAll()).object();
        browseRequest.close();
        check(searchRequest.value(QStringLiteral("requestId")).toString() == searchId &&
              searchRequest.value(QStringLiteral("query")).toString() == QLatin1String("example"),
              "replacement search is sent to helper");
        writeFile(browseResultPath, QJsonDocument(QJsonObject{
            {QStringLiteral("requestId"), replacedPopularId}, {QStringLiteral("action"), QStringLiteral("popular")},
            {QStringLiteral("ok"), true}, {QStringLiteral("apps"), apps}}).toJson(QJsonDocument::Compact));
        manager.pollNativeStoreHelper();
        check(manager.m_playStoreBrowseRequestId == searchId && manager.playStoreResults().isEmpty(),
              "late popular result cannot replace active search");
        writeFile(browseResultPath, QJsonDocument(QJsonObject{
            {QStringLiteral("requestId"), searchId}, {QStringLiteral("action"), QStringLiteral("search")},
            {QStringLiteral("ok"), true}, {QStringLiteral("apps"), apps}}).toJson(QJsonDocument::Compact));
        manager.pollNativeStoreHelper();
        check(!manager.playStoreBrowsingBusy() && manager.playStoreResults().size() == 1 &&
              manager.m_playStoreRequestId == downloadId, "replacement search completes alongside download");
        manager.refreshPopularPlayStoreApps();
        check(manager.playStoreBrowsingBusy() && manager.m_playStoreBrowseRequestId != browseId,
              "explicit refresh requests popular apps again");
        manager.cancelPlayStoreBrowsing();
        check(!manager.playStoreBrowsingBusy() && manager.playStoreBusy() &&
              manager.m_playStoreRequestId == downloadId,
              "canceling catalog does not stop download");
        manager.m_playStoreResults.clear();
        manager.loadPopularPlayStoreApps();
        check(manager.playStoreResults().size() == 1 && !manager.playStoreBrowsingBusy(),
              "canceling refresh preserves the last successful popular list");
        check(QFile::remove(browseResultPath), "remove concurrent store result");

        manager.m_playStoreUpdatesBusy = true;
        manager.beginConcurrentStoreRequest(QStringLiteral("updates"),
            QJsonObject{{QStringLiteral("action"), QStringLiteral("updates")},
                        {QStringLiteral("packages"), QJsonArray()}});
        const QString updatesResultPath = QDir(directory).filePath(QStringLiteral("updates-result.json"));
        writeFile(updatesResultPath, QJsonDocument(QJsonObject{
            {QStringLiteral("requestId"), manager.m_playStoreConcurrentUpdatesId},
            {QStringLiteral("action"), QStringLiteral("updates")},
            {QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("update failure")}
        }).toJson(QJsonDocument::Compact));
        manager.pollNativeStoreHelper();
        check(!manager.playStoreUpdatesBusy() && manager.playStoreBusy() &&
              manager.m_playStoreRequestId == downloadId,
              "failed parallel update check does not stop download");
        check(QFile::remove(updatesResultPath), "remove concurrent update result");
        manager.m_playStoreUpdatesBusy = true;
        manager.beginConcurrentStoreRequest(QStringLiteral("updates"),
            QJsonObject{{QStringLiteral("action"), QStringLiteral("updates")},
                        {QStringLiteral("packages"), QJsonArray()}});
        manager.cancelPlayStoreUpdatesCheck();
        check(!manager.playStoreUpdatesBusy() && manager.playStoreBusy() && !helper.closing &&
              manager.m_playStoreRequestId == downloadId,
              "canceling parallel update check does not stop download");
        manager.cancelPlayStoreDownload();
        check(helper.downloadCancels == 1 && helper.closing && manager.playStoreBusy() &&
              manager.m_playStoreRequestId.isEmpty() && manager.m_playStoreCancelRequestId == downloadId &&
              !manager.playStoreCanCancelDownload(),
              "download cancellation stops the helper and waits for its exit");
        writeFile(resultPath, QJsonDocument(QJsonObject{
            {QStringLiteral("requestId"), downloadId}, {QStringLiteral("action"), QStringLiteral("download")},
            {QStringLiteral("ok"), true}, {QStringLiteral("packageName"), QStringLiteral("org.example.app")}
        }).toJson(QJsonDocument::Compact));
        manager.pollNativeStoreHelper();
        check(manager.playStoreBusy() && !manager.m_playStorePendingHandoff,
              "a late canceled download result cannot start an import");
        check(QFile::remove(resultPath), "remove canceled store test result");
    }
};

int main(int argc, char **argv)
{
    {
        const QVariantMap requested{{QStringLiteral("new"), 2}, {QStringLiteral("same"), 3},
                                    {QStringLiteral("unknown"), 0}, {QStringLiteral("failed"), 4}};
        QVariantMap current = requested;
        const QJsonArray response{
            QJsonObject{{QStringLiteral("packageName"), QStringLiteral("new")},
                        {QStringLiteral("versionCode"), QStringLiteral("9223372036854775807")}},
            QJsonObject{{QStringLiteral("packageName"), QStringLiteral("same")},
                        {QStringLiteral("versionCode"), QStringLiteral("3")}},
            QJsonObject{{QStringLiteral("packageName"), QStringLiteral("failed")}}};
        QVariantMap updates;
        int unchecked = -1;
        check(PlayStoreUpdates::compare(requested, current, response, &updates, &unchecked) &&
              updates.size() == 1 && updates.contains(QStringLiteral("new")) && unchecked == 2,
              "update comparison handles newer, equal and uncheckable versions");
        check(!PlayStoreUpdates::allUnchecked(requested.size(), unchecked) &&
              PlayStoreUpdates::allUnchecked(requested.size(), requested.size()) &&
              !PlayStoreUpdates::allUnchecked(0, 0),
              "only a completely unsuccessful check reports an error");
        check(!PlayStoreUpdates::allCurrent(requested.size(), unchecked, updates) &&
              PlayStoreUpdates::allCurrent(1, 0, QVariantMap()) &&
              !PlayStoreUpdates::allCurrent(0, 0, QVariantMap()) &&
              !PlayStoreUpdates::allCurrent(2, 1, QVariantMap()) &&
              !PlayStoreUpdates::allCurrent(1, 0, updates),
              "only a complete check without updates reports all apps current");
        current[QStringLiteral("new")] = 9;
        check(PlayStoreUpdates::compare(requested, current, response, &updates, &unchecked) &&
              updates.isEmpty() && unchecked == 3,
              "changed local version invalidates the update result");
        QJsonArray malformedVersion = response;
        malformedVersion[0] = QJsonObject{{QStringLiteral("packageName"), QStringLiteral("new")},
                                         {QStringLiteral("versionCode"), QStringLiteral("9223372036854775808")}};
        check(PlayStoreUpdates::compare(requested, requested, malformedVersion, &updates, &unchecked) &&
              updates.isEmpty() && unchecked == 3,
              "out of range remote version is not treated as an update");
        QJsonArray duplicate = response;
        duplicate.append(response.at(0));
        check(!PlayStoreUpdates::compare(requested, current, duplicate, &updates, &unchecked),
              "duplicate update response is rejected");
        QJsonArray foreign = response;
        foreign.append(QJsonObject{{QStringLiteral("packageName"), QStringLiteral("foreign")}});
        check(!PlayStoreUpdates::compare(requested, current, foreign, &updates, &unchecked),
              "unrequested package in update response is rejected");
    }
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary root");
    const bool rpmGuardTest = argc == 2 && QByteArray(argv[1]) == "--rpm-guard-test";
    const bool rpmProgressTest = argc == 2 && QByteArray(argv[1]) == "--rpm-progress-test";
    const bool rpmCacheInstallerTest = argc == 2 && QByteArray(argv[1]) == "--rpm-cache-installer-test";
    const bool microgLifecycleTest = argc == 2 && QByteArray(argv[1]) == "--microg-lifecycle-test";
    const bool libraryRefreshTest = argc == 2 && QByteArray(argv[1]) == "--library-refresh-test";
    const bool autoRpmSettingTest = argc == 2 && QByteArray(argv[1]) == "--auto-rpm-setting-test";
    const bool microgRemovalTest = argc == 2 && QByteArray(argv[1]) == "--microg-removal-test";
    const bool microgAccountsTest = argc == 2 && QByteArray(argv[1]) == "--microg-accounts-test";
    const bool settingsNotificationsTest = argc == 2 && QByteArray(argv[1]) == "--settings-notifications-test";
    const bool googleApkTest = argc == 2 && QByteArray(argv[1]) == "--google-apk-test";
    if (argc == 1 || rpmGuardTest || rpmProgressTest || rpmCacheInstallerTest || microgLifecycleTest || libraryRefreshTest || autoRpmSettingTest || microgRemovalTest || microgAccountsTest || settingsNotificationsTest || googleApkTest)
        qputenv("XDG_DATA_HOME", QFile::encodeName(temporary.path()));
    if (rpmCacheInstallerTest || libraryRefreshTest) {
        qputenv("HOME", QFile::encodeName(temporary.path()));
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(temporary.path() + QStringLiteral("/config")));
    }
    if (argc == 1 || libraryRefreshTest || autoRpmSettingTest || microgRemovalTest || microgAccountsTest || settingsNotificationsTest || googleApkTest)
        qputenv("XDG_CONFIG_HOME", QFile::encodeName(temporary.path()));
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setOrganizationName(QStringLiteral("org.test"));
    app.setApplicationName(QStringLiteral("multitask"));
    if (argc == 1 || microgAccountsTest) {
        Probe manager(QStringLiteral("/runtime"));
        const QDir base(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
        const QString workerDir = base.filePath(QStringLiteral("services/data/services/data-microg/accounts"));
        const QString otherDir = base.filePath(QStringLiteral("services/data/accounts"));
        check(QDir().mkpath(workerDir) && QDir().mkpath(otherDir), "create account directories");
        const QString workerFile = QDir(workerDir).filePath(QStringLiteral("accounts.json"));
        const QString otherFile = QDir(otherDir).filePath(QStringLiteral("accounts.json"));
        writeFile(otherFile, R"({"accounts":[{"name":"wrong@example.test","type":"com.google"}]})");
        writeFile(workerFile, R"({"accounts":[{"name":"user@example.test","type":"com.google"},{"name":"user@example.test","type":"com.google"},{"name":"other","type":"example"}]})");
        manager.refreshMicrogAccounts();
        check(manager.microgAccounts() == QStringList{QStringLiteral("user@example.test")} &&
              manager.microgAccountsError().isEmpty() && manager.microgAccountProfiles().size() == 1 &&
              manager.microgAccountProfiles().first().toMap().value(QStringLiteral("email")).toString() ==
                  QStringLiteral("user@example.test"),
              "read Google accounts from the worker storage");
        writeFile(workerFile, "invalid");
        manager.refreshMicrogAccounts();
        check(manager.microgAccounts().isEmpty() && !manager.microgAccountsError().isEmpty(),
              "invalid worker accounts are reported");
        check(QFile::remove(workerFile), "remove worker account fixture");
        manager.refreshMicrogAccounts();
        check(manager.microgAccounts().isEmpty() && manager.microgAccountsError().isEmpty(),
              "missing worker accounts do not use another storage");
        check(QFile::remove(otherFile), "remove other account fixture");
        if (microgAccountsTest) return 0;
    }
    if (argc == 1) ProbeStoreDownloadTest::run();
    if (microgRemovalTest) {
        Probe manager(QStringLiteral("/runtime"));
        const QString root = QDir(temporary.path()).filePath(QStringLiteral("shared"));
        manager.setSharedMicrogModuleRoot(root);
        const QString apk = SharedMicrogModule::path(root);
        check(QDir().mkpath(QFileInfo(apk).absolutePath()), "create shared microG directory");
        writeFile(apk, "installed");
        manager.setGoogleServicesGmsApkPath(apk);
        bool allowPause = false;
        bool resumed = false;
        manager.setSharedMicrogVaultPreviewHandlers(
            [&](QString *error) {
                if (!allowPause && error) *error = QStringLiteral("worker active");
                return allowPause;
            },
            [&]() { resumed = true; });
        check(!manager.removeMicrog() && QFileInfo::exists(apk) && !resumed,
              "failed worker pause preserves microG");
        allowPause = true;
        check(manager.removeMicrog() && resumed && !QFileInfo::exists(apk) &&
              manager.googleServicesProvider() == QStringLiteral("none"),
              "removal stops worker, removes managed APK and disables provider");
        return 0;
    }
    if (autoRpmSettingTest) {
        Probe manager(QStringLiteral("/runtime"));
        check(manager.autoInstallRpm(), "automatic RPM installation defaults to on");
        manager.setAutoInstallRpm(false);
        Probe reloaded(QStringLiteral("/runtime"));
        check(!reloaded.autoInstallRpm(), "explicitly disabled automatic RPM setting persists");
        reloaded.setAutoInstallRpm(true);
        check(manager.autoInstallRpm(), "automatic RPM setting can be re-enabled");
        return 0;
    }
    if (googleApkTest) {
        Probe manager(QStringLiteral("/runtime"));
        QString managerError;
        QObject::connect(&manager, &Probe::managerError, &app, [&](const QString &message) {
            managerError = message;
        });
        manager.setSharedMicrogModuleRoot(QDir(temporary.path()).filePath(QStringLiteral("shared")));
        const QString companion = QDir(temporary.path()).filePath(QStringLiteral("companion.apk"));
        const QString microg = QDir(temporary.path()).filePath(QStringLiteral("microg.apk"));
        const QString other = QDir(temporary.path()).filePath(QStringLiteral("other.apk"));
        writeFile(companion, "companion");
        writeFile(microg, "microg");
        writeFile(other, "external");
        manager.installGoogleServicesApk(QUrl::fromLocalFile(companion).toString());
        check(QFileInfo(manager.googleServicesCompanionApkPath()).isFile() &&
              manager.microgStatus().contains(QStringLiteral("Companion imported")),
              "selected Companion is imported");
        manager.installGoogleServicesApk(other);
        check(managerError.contains(QStringLiteral("Could not import")) && !manager.microgBusy(),
              "unsupported APK is rejected");
        manager.installGoogleServicesApk(microg);
        check(manager.microgBusy(), "selected microG starts the existing installer");
        for (int i = 0; i < 500 && manager.microgBusy(); ++i) {
            QCoreApplication::processEvents();
            QThread::msleep(10);
        }
        check(!manager.microgBusy() && manager.googleServicesProvider() == QLatin1String("microg") &&
              QFileInfo(manager.googleServicesGmsApkPath()).isFile(),
              "successful microG import is available to the provider");
        return 0;
    }
    if (settingsNotificationsTest) {
        Probe manager(QStringLiteral("/runtime"));
        int settingsNotifications = 0;
        int googleNotifications = 0;
        QObject::connect(&manager, &Probe::runtimeSettingsChanged, &app, [&]() { ++settingsNotifications; });
        QObject::connect(&manager, &Probe::googleServicesConfigurationChanged, &app, [&]() { ++googleNotifications; });
        manager.setNativeUiEnabled(true);
        manager.setNativeUiEnabled(false);
        check(settingsNotifications == 2 && googleNotifications == 0,
              "Android UI setting must not reconfigure shared microG");
        manager.setGoogleServicesProvider(QStringLiteral("microg"));
        manager.setGoogleServicesGmsApkPath(QStringLiteral("/example/GmsCore.apk"));
        check(settingsNotifications == 4 && googleNotifications == 2,
              "provider and APK changes must reconfigure shared microG");
        manager.setGoogleServicesProvider(QStringLiteral("invalid"));
        check(settingsNotifications == 5 && googleNotifications == 2,
              "invalid provider must not reconfigure shared microG");
        return 0;
    }
    if ((argc == 3 || argc == 4) && QByteArray(argv[1]) == "--build-standalone") {
        if (argc != 3 && QByteArray(argv[3]) != "--fresh") return 2;
        const QString cachedPath = QString::fromLocal8Bit(qgetenv("ACL_TEST_CACHED_RPM"));
        if (!cachedPath.isEmpty() && argc == 3) {
            std::fputs("ANDROID_COMPATIBILITY_LAYER_RPM_STAGE:inspect\n", stderr);
            std::fflush(stderr);
            QThread::msleep(40);
            QJsonObject result;
            result.insert(QStringLiteral("ok"), true);
            result.insert(QStringLiteral("path"), cachedPath);
            std::puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
            return 0;
        }
        const QString builtPath = QString::fromLocal8Bit(qgetenv("ACL_TEST_BUILT_RPM"));
        if (!builtPath.isEmpty()) {
            std::fputs("ANDROID_COMPATIBILITY_LAYER_RPM_STAGE:build\n", stderr);
            std::fflush(stderr);
            QThread::msleep(40);
            QJsonObject result;
            result.insert(QStringLiteral("ok"), true);
            result.insert(QStringLiteral("path"), builtPath);
            std::puts(QJsonDocument(result).toJson(QJsonDocument::Compact).constData());
            return 0;
        }
        std::fputs("ANDROID_COMPATIBILITY_LAYER_RPM_STAGE:in", stderr);
        std::fflush(stderr);
        QThread::msleep(40);
        std::fputs("spect\n", stderr);
        std::fflush(stderr);
        for (const char *stage : {"build", "sign", "save"}) {
            QThread::msleep(40);
            std::fprintf(stderr, "ANDROID_COMPATIBILITY_LAYER_RPM_STAGE:%s\n", stage);
            std::fflush(stderr);
        }
        for (const char *message : {"RPM icon style: translucent white artwork rendered",
                                    "RPM icon style: opacity levels applied",
                                    "RPM icon style: white elements removed",
                                    "RPM icon style: white backing zoomed",
                                    "RPM icon style: gradient grouped",
                                    "RPM icon style: independent components",
                                    "RPM icon style: render failed"})
            std::fprintf(stderr, "ANDROID_COMPATIBILITY_LAYER_RPM_ICON:%s\n", message);
        std::fputs("ANDROID_COMPATIBILITY_LAYER_RPM_ICON:RPM icon style: translucent white artwork rendered PRIVATE\n", stderr);
        std::fputs("ANDROID_COMPATIBILITY_LAYER_RPM_ICON:RPM icon style: original background retained\n", stderr);
        std::fputs("ANDROID_COMPATIBILITY_LAYER_RPM_ICON:RPM icon style: unknown message\n", stderr);
        QThread::msleep(40);
        std::fputs("test build failure", stderr);
        std::puts("{\"ok\":false}");
        return 1;
    }
    if (argc == 10 && QByteArray(argv[1]) == "--unpack-bundle") {
        writeFile(QString::fromLocal8Bit(argv[6]), "external");
        check(QDir().mkpath(QString::fromLocal8Bit(argv[7])), "create mock splits");
        writeFile(QDir(QString::fromLocal8Bit(argv[7])).filePath(QStringLiteral("bundle.json")), "{}");
        std::puts("{\"ok\":true,\"package\":\"org.install.bundle\",\"versionCode\":42}");
        return 0;
    }
    if (argc == 10 && (QByteArray(argv[1]) == "--unpack-store-bundle" ||
                       QByteArray(argv[1]) == "--unpack-store-xapk")) {
        QFile input(QString::fromLocal8Bit(argv[4]));
        check(input.open(QIODevice::ReadOnly), "open store bundle snapshot");
        const QByteArray payload = input.readAll();
        writeFile(QString::fromLocal8Bit(argv[6]), payload);
        check(QDir().mkpath(QString::fromLocal8Bit(argv[7])), "create mock store splits");
        writeFile(QDir(QString::fromLocal8Bit(argv[7])).filePath(QStringLiteral("config.apk")),
                  payload + " split");
        writeFile(QDir(QString::fromLocal8Bit(argv[7])).filePath(QStringLiteral("bundle.json")), "{}");
        if (QByteArray(argv[1]) == "--unpack-store-xapk") {
            const QString dataRoot = QString::fromLocal8Bit(argv[3]);
            const QString obb = dataRoot + QStringLiteral(
                "/apps/org.install.storexapk/sdcard/Android/obb/org.install.storexapk");
            const QString externalData = dataRoot + QStringLiteral(
                "/apps/org.install.storexapk/sdcard/Android/data/org.install.storexapk");
            check(QDir().mkpath(obb), "create imported OBB directory");
            check(QDir().mkpath(externalData), "create imported external data directory");
            writeFile(obb + QStringLiteral("/main.obb"), payload);
            writeFile(externalData + QStringLiteral("/existing"), payload);
            if (payload == "updated XAPK") {
                writeFile(obb + QStringLiteral("/patch.obb"), "new OBB");
                writeFile(externalData + QStringLiteral("/added"), "new data");
            }
            if (payload == "linked XAPK")
                writeFile(obb + QStringLiteral("/linked.obb"), "unsafe");
            if (payload == "unsupported XAPK") {
                writeFile(obb + QStringLiteral("/third.obb"), "not committed");
                writeFile(externalData + QStringLiteral("/temporary"), "not committed");
                const QString otherData = dataRoot + QStringLiteral(
                    "/apps/org.install.storexapk/sdcard/Android/data/org.other.app");
                check(QDir().mkpath(otherData), "create another app's expansion directory");
                writeFile(otherData + QStringLiteral("/file"), "unsafe");
            }
        }
        std::puts(QByteArray(argv[1]) == "--unpack-store-xapk"
            ? "{\"ok\":true,\"package\":\"org.install.storexapk\",\"versionCode\":42}"
            : "{\"ok\":true,\"package\":\"org.install.storebundle\",\"versionCode\":42}");
        return 0;
    }
    if (argc == 8 && QByteArray(argv[1]) == "--preview") {
        const QString data = QString::fromLocal8Bit(argv[3]);
        check(QDir().mkpath(data), "create preview data directory");
        writeFile(data + QStringLiteral("/started"), QByteArray(argv[4]));
        QTimer::singleShot(300, &app, &QCoreApplication::quit);
        return app.exec();
    }

    if (libraryRefreshTest) {
        libraryReportTest = true;
        Probe manager(QStringLiteral("/runtime"));
        const auto waitForImport = [&]() {
            if (!manager.externalInstallBusy()) return;
            QEventLoop loop;
            QTimer timer;
            timer.setSingleShot(true);
            QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
            QObject::connect(&manager, &Probe::externalInstallBusyChanged, &loop,
                             [&]() { if (!manager.externalInstallBusy()) loop.quit(); });
            timer.start(10000);
            loop.exec();
            check(timer.isActive(), "APK import timed out");
        };
        const auto waitForRpm = [&](const QString &package) {
            QEventLoop loop;
            QTimer poll;
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&poll, &QTimer::timeout, &loop, [&]() {
                if (!manager.standaloneRpmBusy() && !manager.automaticRpmPending(package)) loop.quit();
            });
            QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            poll.start(20);
            timeout.start(10000);
            loop.exec();
            check(timeout.isActive(), "automatic RPM preparation timed out");
        };
        QStringList added;
        QStringList rpmErrors;
        QMap<QString, bool> automaticRpmResults;
        RpmUrlReceiver installer;
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &installer, "open");
        check(QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)),
              "create isolated downloads directory");
        QObject::connect(&manager, &Probe::libraryAppAddedNotice, &app,
                         [&](const QString &package) {
            added.append(package);
            if (package != QLatin1String("org.install.external") &&
                package != QLatin1String("org.install.external2") &&
                package != QLatin1String("org.install.external3")) return;
            const QString dir = QDir(Aurora::Application::organizationFilesDir(false).path())
                .filePath(QStringLiteral("apps/") + package + QStringLiteral("/standalone-rpm"));
            check(QDir().mkpath(dir), "create automatic RPM test directory");
            const QString rpm = QDir(dir).filePath(StandaloneDiagnosticRegistry::idForPackage(package) +
                                                   QStringLiteral("-1.0.0-1.aarch64.rpm"));
            writeFile(rpm, "test rpm");
            qputenv("ACL_TEST_BUILT_RPM", QFile::encodeName(rpm));
        });
        QObject::connect(&manager, &Probe::standaloneRpmError, &app,
                         [&](const QString &package, const QString &) { rpmErrors.append(package); });
        QObject::connect(&manager, &Probe::automaticRpmPrepared, &app,
                         [&](const QString &package, bool success) { automaticRpmResults.insert(package, success); });
        check(manager.autoInstallRpm(), "automatic RPM installation defaults to on");
        manager.setAutoInstallRpm(false);
        QQmlEngine engine;
        engine.rootContext()->setContextProperty(QStringLiteral("probe"), &manager);
        QQmlComponent component(&engine);
        component.setData("import QtQuick 2.0\nQtObject { property var apps: probe.installedApps; property int count: apps.length }",
                          QUrl());
        QObject *binding = component.create();
        check(binding != nullptr, "create QML library binding");
        check(binding->property("count").toInt() == 0, "library initially empty");
        const auto waitForLibraryCount = [&](int expected) {
            QElapsedTimer timer;
            timer.start();
            while (binding->property("count").toInt() != expected && timer.elapsed() < 10000) {
                QEventLoop wait;
                QTimer::singleShot(10, &wait, &QEventLoop::quit);
                wait.exec();
            }
            check(binding->property("count").toInt() == expected, "library refresh timed out");
        };
        const QString apk = temporary.path() + QStringLiteral("/library.apk");
        writeFile(apk, "external");
        reportDelayMs = 300;
        manager.installApk(apk);
        waitForImport();
        waitForRpm(QStringLiteral("org.install.external"));
        waitForLibraryCount(1);
        reportDelayMs = 0;
        check(!reportOnMainThread.load(), "APK metadata refresh stays off the main thread");
        check(binding->property("count").toInt() == 1, "first import updates QML library");
        check(added == QStringList{QStringLiteral("org.install.external")} && !manager.standaloneRpmBusy() &&
              manager.standaloneRpmFileState(QStringLiteral("org.install.external")) == 2 &&
              rpmErrors.isEmpty() && installer.received.isEmpty(),
              "RPM is prepared without opening the installer when automatic installation is disabled");
        qunsetenv("ACL_TEST_BUILT_RPM");
        const int firstReadCalls = reportCalls;
        manager.installedApps();
        manager.installedApps();
        check(reportCalls == firstReadCalls, "library metadata is cached after refresh");
        writeFile(apk, "external1");
        const int beforeSecondImport = reportCalls;
        manager.installApk(apk);
        waitForImport();
        waitForRpm(QStringLiteral("org.install.external1"));
        waitForLibraryCount(2);
        check(reportCalls == beforeSecondImport + 1, "import inspects only the changed app");
        check(manager.standaloneRpmFileState(QStringLiteral("org.install.external1")) == 1,
              "failed preparation leaves the RPM file absent");
        rpmErrors.clear();
        check(binding->property("count").toInt() == 2, "second import updates QML library");
        writeFile(apk, "invalid");
        manager.installApk(apk);
        waitForImport();
        check(added.size() == 2, "failed import emits no notice");
        manager.buildStandaloneRpm(QStringLiteral("org.install.external1"));
        check(manager.standaloneRpmBusy(), "other app RPM builder started");
        check(!manager.removeApp(QStringLiteral("org.install.external1")),
              "cannot remove the app whose RPM is being built");
        const int beforeRemoval = reportCalls;
        check(manager.removeApp(QStringLiteral("org.install.external")),
              "start removing another app while RPM builder is active");
        waitForLibraryCount(1);
        check(reportCalls == beforeRemoval, "removal does not inspect unrelated APKs");
        check(manager.appResult().isEmpty(), "successful removal leaves no library message");
        check(binding->property("count").toInt() == 1, "removal updates QML library");
        {
            QEventLoop rpmWait;
            QTimer rpmTimeout;
            rpmTimeout.setSingleShot(true);
            QObject::connect(&rpmTimeout, &QTimer::timeout, &rpmWait, &QEventLoop::quit);
            QObject::connect(&manager, &Probe::standaloneRpmChanged, &rpmWait, [&]() {
                if (!manager.standaloneRpmBusy()) rpmWait.quit();
            });
            if (manager.standaloneRpmBusy()) {
                rpmTimeout.start(10000);
                rpmWait.exec();
                check(rpmTimeout.isActive(), "other app RPM build timed out");
            }
            rpmErrors.clear();
        }
        writeFile(apk, "external");
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&manager, &Probe::externalInstallBusyChanged, &wait, [&]() {
            if (!manager.externalInstallBusy()) wait.quit();
        });
        manager.requestExternalInstall(apk);
        check(manager.externalInstallBusy(), "external import started");
        ProbeStoreDownloadTest::verifyBrowsingDuringImport(manager);
        timeout.start(10000);
        wait.exec();
        check(timeout.isActive(), "external import timed out");
        waitForRpm(QStringLiteral("org.install.external"));
        waitForLibraryCount(2);
        qunsetenv("ACL_TEST_BUILT_RPM");
        rpmErrors.clear();
        check(binding->property("count").toInt() == 2, "external import updates QML library");
        check(added.last() == QStringLiteral("org.install.external"), "external import reports its package");
        manager.setAutoInstallRpm(true);
        check(manager.autoInstallRpm(), "automatic RPM setting saved");
        {
            Probe reloaded(QStringLiteral("/runtime"));
            check(reloaded.autoInstallRpm(), "automatic RPM setting persists across instances");
        }
        writeFile(apk, "external2");
        manager.holdAutomaticRpmForAnimation(QStringLiteral("org.install.external2"));
        manager.installApk(apk);
        waitForImport();
        check(added.last() == QStringLiteral("org.install.external2"), "direct import reports its package");
        waitForRpm(QStringLiteral("org.install.external2"));
        qunsetenv("ACL_TEST_BUILT_RPM");
        check(!manager.standaloneRpmBusy() && rpmErrors.isEmpty() && installer.received.isEmpty() &&
              manager.standaloneRpmFileState(QStringLiteral("org.install.external2")) == 2 &&
              automaticRpmResults.value(QStringLiteral("org.install.external2"), false),
              "RPM is prepared during the animation without opening the installer");
        manager.releaseAutomaticRpmAfterAnimation(QStringLiteral("org.install.external2"));
        waitForRpm(QStringLiteral("org.install.external2"));
        check(!installer.received.isEmpty(), "installer opens after the animation finishes");
        writeFile(apk, "invalid");
        manager.installApk(apk);
        waitForImport();
        check(added.size() == 4, "failed direct import does not queue RPM");
        writeFile(apk, "external3");
        installer.received = QUrl();
        manager.holdAutomaticRpmForAnimation(QStringLiteral("org.install.external3"));
        manager.requestExternalInstall(apk);
        if (manager.externalInstallBusy()) {
            timeout.start(10000);
            wait.exec();
            check(timeout.isActive(), "automatic external import timed out");
        }
        check(added.last() == QStringLiteral("org.install.external3"), "automatic external import reports its package");
        manager.releaseAutomaticRpmAfterAnimation(QStringLiteral("org.install.external3"));
        waitForRpm(QStringLiteral("org.install.external3"));
        qunsetenv("ACL_TEST_BUILT_RPM");
        check(rpmErrors.isEmpty() && !installer.received.isEmpty(),
              "installer opens when preparation finishes after the animation");
        const QString bundle = temporary.path() + QStringLiteral("/test.xapk");
        writeFile(bundle, "bundle");
        manager.installApk(bundle);
        if (manager.externalInstallBusy()) {
            timeout.start(10000);
            wait.exec();
            check(timeout.isActive(), "bundle import timed out");
        }
        check(added.last() == QStringLiteral("org.install.bundle"), "bundle import reports its package");
        writeFile(apk, "external4");
        bool handoffFinished = false;
        {
            QEventLoop handoffWait;
            QTimer handoffTimeout;
            handoffTimeout.setSingleShot(true);
            QObject::connect(&handoffTimeout, &QTimer::timeout, &handoffWait, &QEventLoop::quit);
            QObject::connect(&manager, &Probe::storeHandoffFinished, &handoffWait,
                             [&](bool retry, bool installed, const QByteArray &fingerprint) {
                check(!retry && installed &&
                      fingerprint == QCryptographicHash::hash(QByteArray("external4"), QCryptographicHash::Sha256).toHex(),
                      "headless store import reports the actual snapshot");
                handoffFinished = true;
                handoffWait.quit();
            });
            QString error;
            check(manager.requestStoreHandoff(apk, &error), "start headless automatic store import");
            handoffTimeout.start(10000);
            handoffWait.exec();
            check(handoffFinished && handoffTimeout.isActive(), "headless store import completed");
        }
        check(added.last() == QStringLiteral("org.install.external4"),
              "headless store import queues automatic RPM");
        if (rpmErrors.size() < 2) {
            QEventLoop rpmWait;
            QTimer rpmTimeout;
            rpmTimeout.setSingleShot(true);
            QObject::connect(&rpmTimeout, &QTimer::timeout, &rpmWait, &QEventLoop::quit);
            QObject::connect(&manager, &Probe::standaloneRpmError, &rpmWait,
                             [&]() { if (rpmErrors.size() >= 2) rpmWait.quit(); });
            rpmTimeout.start(10000);
            rpmWait.exec();
            check(rpmTimeout.isActive(), "automatic RPM queue timed out");
        }
        check(rpmErrors == (QStringList() << QStringLiteral("org.install.bundle")
                                         << QStringLiteral("org.install.external4")),
              "automatic RPM queue attempts each successful import and reports builder failures");
        check(automaticRpmResults.contains(QStringLiteral("org.install.bundle")) &&
              !automaticRpmResults.value(QStringLiteral("org.install.bundle")),
              "failed automatic RPM preparation is reported");
        const QString canceledPackage = QStringLiteral("org.install.external5");
        writeFile(apk, "external5");
        const int beforeCanceledImport = added.size();
        manager.installApk(apk);
        check(manager.cancelLocalApkImport(QString()), "cancel local APK preparation");
        waitForImport();
        check(added.size() == beforeCanceledImport, "canceled APK is not added");
        manager.holdAutomaticRpmForAnimation(canceledPackage);
        manager.installApk(apk);
        waitForImport();
        check(added.last() == canceledPackage, "RPM cancellation keeps the imported APK");
        installer.received = QUrl();
        const int errorsBeforeCancel = rpmErrors.size();
        check(manager.cancelLocalApkImport(canceledPackage), "cancel queued or running automatic RPM");
        waitForRpm(canceledPackage);
        check(automaticRpmResults.contains(canceledPackage) && !automaticRpmResults.value(canceledPackage) &&
              rpmErrors.size() == errorsBeforeCancel && installer.received.isEmpty(),
              "canceled RPM reports no error and never opens the installer");
        manager.discardAutomaticRpmHandoff(canceledPackage);
        manager.setAutoInstallRpm(false);
        check(!manager.autoInstallRpm(), "automatic RPM can be disabled");
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
        delete binding;
        return 0;
    }

    const QString store = QDir(Aurora::Application::organizationFilesDir(false).path())
        .filePath(QStringLiteral("apps"));
    const QString first = store + QStringLiteral("/org.example.runner1");
    check(QDir().mkpath(first + QStringLiteral("/active")) &&
          QDir().mkpath(first + QStringLiteral("/data")), "create app root");
    writeFile(first + QStringLiteral("/active/base.apk"), "placeholder");
    const QString external = temporary.path() + QStringLiteral("/external.apk");
    writeFile(external, "external");

    QSettings().setValue(QStringLiteral("rpm/alwaysInstall"), true);
    Probe probe(QStringLiteral("/runtime"));
    ProbeStoreDownloadTest::allowUpdates(probe);
    probe.installedApps();
    const int firstReadCalls = reportCalls;
    probe.installedApps();
    check(firstReadCalls > 0 && reportCalls == firstReadCalls, "library metadata is cached");
    const QVariantMap permissionApp{
        {QStringLiteral("package"), QStringLiteral("org.example.runner1")},
        {QStringLiteral("permissions"), QVariantList{QStringLiteral("android.permission.CAMERA")}},
        {QStringLiteral("permissionMaxSdk"), QVariantList{0}}
    };
    QVariantList permissionGroups = probe.appPermissionGroups(QStringLiteral("org.example.runner1"), permissionApp);
    check(permissionGroups.size() == 1 && permissionGroups.first().toMap().value(QStringLiteral("allowed")).toBool(),
          "permissions use selected app metadata without rescanning the library");
    check(probe.setAppPermission(QStringLiteral("org.example.runner1"), QStringLiteral("camera"), false),
          "save app permission");
    permissionGroups = probe.appPermissionGroups(QStringLiteral("org.example.runner1"), permissionApp);
    check(permissionGroups.size() == 1 && !permissionGroups.first().toMap().value(QStringLiteral("allowed")).toBool(),
          "saved permission is reloaded");
    check(probe.appPermissionGroups(QStringLiteral("org.example.runner1"), QVariantMap()).isEmpty() &&
          !probe.appResult().isEmpty(), "missing app metadata reports an error");
    check(probe.metaObject()->indexOfProperty("alwaysInstallRpm") < 0 &&
          probe.metaObject()->indexOfMethod("setAlwaysInstallRpm(bool)") < 0 &&
          probe.metaObject()->indexOfMethod("installAsRpm(QString)") < 0,
          "obsolete automatic RPM interface removed");
    QCoreApplication::processEvents();
    check(QSettings().value(QStringLiteral("rpm/alwaysInstall")).toBool(),
          "legacy preference preserved but ignored");
    check(!QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                + QStringLiteral("/shortcut-rpm")).exists(), "no shortcut RPM directory created");
    if (rpmGuardTest) return 0;
    if (rpmCacheInstallerTest) {
        const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
        check(QDir().mkpath(downloads), "create isolated Downloads directory");
        const QString cacheDir = first + QStringLiteral("/standalone-rpm");
        check(QDir().mkpath(cacheDir), "create RPM cache");
        const QString cached = cacheDir + QLatin1Char('/') +
            StandaloneDiagnosticRegistry::idForPackage(QStringLiteral("org.example.runner1")) +
            QStringLiteral("-1.0.0-1.aarch64.rpm");
        writeFile(cached, "cached package");
        qputenv("ACL_TEST_CACHED_RPM", QFile::encodeName(cached));
        RpmUrlReceiver receiver;
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &receiver, "open");
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        bool observedBusyWithoutBuild = false;
        bool observedBuild = false;
        bool observedChecking = false;
        bool observedHandoff = false;
        QObject::connect(&probe, &Probe::standaloneRpmChanged, &wait, [&]() {
            if (probe.standaloneRpmBusy()) {
                if (probe.standaloneRpmBuilding()) observedBuild = true;
                else observedBusyWithoutBuild = true;
                if (probe.standaloneRpmChecking(QStringLiteral("org.example.runner1"))) {
                    if (probe.standaloneRpmStatus().contains(QStringLiteral("Inspecting")))
                        observedChecking = true;
                    if (probe.standaloneRpmStatus().contains(QStringLiteral("system installer")))
                        observedHandoff = true;
                }
            }
            if (!probe.standaloneRpmBusy()) wait.quit();
        });
        probe.installStandaloneRpm(QStringLiteral("org.example.runner1"));
        timeout.start(10000);
        wait.exec();
        const QString handoff = receiver.received.toLocalFile();
        QFile staged(handoff);
        check(timeout.isActive() && probe.standaloneRpmOpened() &&
              handoff.startsWith(downloads + QStringLiteral("/.androidcompatibilitylayer-rpm/")) &&
              handoff != cached && staged.open(QIODevice::ReadOnly) &&
              staged.readAll() == QByteArray("cached package"), "installer receives the complete shared copy");
        check(observedBusyWithoutBuild && !observedBuild,
              "checking and handing off a cached RPM do not show a build");
        check(observedChecking && observedHandoff &&
              !probe.standaloneRpmChecking(QStringLiteral("org.example.runner1")) &&
              !probe.standaloneRpmChecking(QStringLiteral("org.example.other")),
              "checking animation state covers inspection and handoff and clears afterward");
        staged.close();
        check(QFile::remove(handoff), "remove staged test file");
        const QString unrelated = temporary.path() + QStringLiteral("/unrelated");
        writeFile(unrelated, "untouched");
        check(QFile::link(unrelated, handoff), "create destination symlink");
        receiver.received = QUrl();
        probe.installStandaloneRpm(QStringLiteral("org.example.runner1"));
        timeout.start(10000);
        wait.exec();
        QFile untouched(unrelated);
        check(timeout.isActive() && !probe.standaloneRpmOpened() && receiver.received.isEmpty() &&
              probe.standaloneRpmStatus().contains(QStringLiteral("symbolic link")) &&
              untouched.open(QIODevice::ReadOnly) && untouched.readAll() == QByteArray("untouched"),
              "unsafe destination is rejected without opening installer or overwriting another file");
        qunsetenv("ACL_TEST_CACHED_RPM");
        check(QFile::remove(handoff), "remove rejected destination symlink");
        const QString built = cacheDir + QStringLiteral("/built.rpm");
        writeFile(built, "new package");
        qputenv("ACL_TEST_BUILT_RPM", QFile::encodeName(built));
        receiver.received = QUrl();
        probe.installStandaloneRpm(QStringLiteral("org.example.runner1"));
        timeout.start(10000);
        wait.exec();
        QFile builtHandoff(receiver.received.toLocalFile());
        check(timeout.isActive() && probe.standaloneRpmOpened() &&
              builtHandoff.open(QIODevice::ReadOnly) && builtHandoff.readAll() == QByteArray("new package"),
              "cache miss builds and opens the selected app's RPM");
        check(observedBuild, "cache miss shows the build even when an older RPM exists");
        builtHandoff.close();
        qunsetenv("ACL_TEST_BUILT_RPM");
        receiver.received = QUrl();
        probe.installStandaloneRpm(QStringLiteral("org.example.runner1"));
        timeout.start(10000);
        wait.exec();
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
        check(timeout.isActive() && !probe.standaloneRpmOpened() && receiver.received.isEmpty() &&
              probe.standaloneRpmStatus().contains(QStringLiteral("test build failure")),
              "failed build after cache miss reports an error without opening the installer");
        return 0;
    }
    if (rpmProgressTest) {
        QtMessageHandler previousHandler = qInstallMessageHandler(captureRpmEvents);
        QSet<QString> stages;
        int errorCount = 0;
        QString errorPackage;
        QString errorMessage;
        QObject::connect(&probe, &Probe::standaloneRpmError, &app, [&](const QString &package, const QString &message) {
            ++errorCount;
            errorPackage = package;
            errorMessage = message;
        });
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&probe, &Probe::standaloneRpmChanged, &wait, [&]() {
            stages.insert(probe.standaloneRpmStatus());
            if (!probe.standaloneRpmBusy()) wait.quit();
        });
        probe.buildStandaloneRpm(QStringLiteral("org.example.runner1"));
        check(probe.standaloneRpmBusy(), "RPM builder started");
        probe.buildStandaloneRpm(QStringLiteral("org.example.other-private-package"));
        timeout.start(10000);
        wait.exec();
        qInstallMessageHandler(previousHandler);
        check(timeout.isActive(), "RPM progress test timed out");
        check(iconEvents == (QStringList() << QStringLiteral("RPM icon style: translucent white artwork rendered")
                             << QStringLiteral("RPM icon style: opacity levels applied")
                             << QStringLiteral("RPM icon style: white elements removed")
                             << QStringLiteral("RPM icon style: white backing zoomed")
                             << QStringLiteral("RPM icon style: gradient grouped")
                             << QStringLiteral("RPM icon style: independent components")
                             << QStringLiteral("RPM icon style: render failed")) &&
              iconEventTypes == (QList<QtMsgType>() << QtInfoMsg << QtInfoMsg << QtInfoMsg << QtInfoMsg << QtInfoMsg << QtInfoMsg << QtWarningMsg),
              "only fixed RPM icon diagnostics are forwarded");
        const QString prefix = QStringLiteral("Standalone RPM: pid=%1 request=1 event=")
                                   .arg(QCoreApplication::applicationPid());
        check(rpmEvents.size() == 8 &&
              rpmEvents.at(0) == prefix + QStringLiteral("accepted") &&
              rpmEvents.at(1) == prefix + QStringLiteral("ignored-busy") &&
              rpmEvents.at(2).startsWith(prefix + QStringLiteral("started worker=")) &&
              rpmEvents.at(3) == prefix + QStringLiteral("stage-inspect") &&
              rpmEvents.at(4) == prefix + QStringLiteral("stage-build") &&
              rpmEvents.at(5) == prefix + QStringLiteral("stage-sign") &&
              rpmEvents.at(6) == prefix + QStringLiteral("stage-save") &&
              rpmEvents.at(7) == prefix + QStringLiteral("finished exit=1 normal=1 timed-out=0"),
              "RPM lifecycle events correlate stages, ignored requests and completion without package data");
        check(stages.contains(QStringLiteral("Inspecting the app and preparing the package...")) &&
              stages.contains(QStringLiteral("Building the RPM with the app and runtime...")) &&
              stages.contains(QStringLiteral("Signing the RPM...")) &&
              stages.contains(QStringLiteral("Saving the RPM in the library...")),
              "all RPM stages reported");
        check(probe.standaloneRpmStatus().contains(QStringLiteral("test build failure")) &&
              !probe.standaloneRpmOpened(), "builder diagnostic preserved on failure");
        check(errorCount == 1 && errorPackage == QStringLiteral("org.example.runner1") &&
              errorMessage == probe.standaloneRpmStatus(), "RPM error emitted once with the package and diagnostic");
        check(probe.standaloneRpmStatus().contains(QStringLiteral("test build failure")),
              "RPM generation is independent of detailed logging state");
        probe.setDetailedLogEnabled(true);
        probe.buildStandaloneRpm(QStringLiteral("org.example.runner1"));
        check(probe.standaloneRpmBusy(), "diagnostic RPM builder started");
        timeout.start(10000);
        wait.exec();
        check(timeout.isActive() &&
              probe.standaloneRpmStatus().contains(QStringLiteral("test build failure")),
              "RPM generation uses the same snapshot configuration while logging is enabled");
        probe.setDetailedLogEnabled(false);
        probe.buildStandaloneRpm(QStringLiteral("org.example.missing"));
        check(errorCount == 3 && errorPackage == QStringLiteral("org.example.missing") &&
              errorMessage == probe.standaloneRpmStatus(), "missing APK emits an RPM error");
        return 0;
    }

    QQuickView view;
    view.setSource(QUrl(QStringLiteral("data:text/plain,import QtQuick 2.0%0AItem %7B%7D")));
    check(view.status() == QQuickView::Ready, "controller view ready");
    probe.setConfirmationWindow(&view);
    probe.setInstallUiReady(true);
    view.show();
    view.requestActivate();
    QCoreApplication::processEvents();
    check(view.isActive(), "controller active");
    const QString storeBundle = temporary.path() + QStringLiteral("/handoff.apks");
    int promptCount = 0;
    QObject::connect(&probe, &Probe::installConfirmationChanged, &app, [&]() {
        if (!probe.installConfirmationVisible()) return;
        ++promptCount;
        check(false, "unexpected library import confirmation");
    });
    QString launchError;
    QObject::connect(&probe, &Probe::managerError, &view, [&](const QString &message) {
        launchError = message;
    });
    probe.runInstalled(QStringLiteral("org.example.runner1"));
    check(!probe.previewRunning() && !probe.isAppRunning(QStringLiteral("org.example.runner1")) &&
          probe.appResult().contains(QStringLiteral("standalone RPM")) &&
          launchError == probe.appResult(), "ordinary app launch failure is reported");

    const QString microg = temporary.path() + QStringLiteral("/microg.apk");
    const QString microgData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
        + QStringLiteral("/services/data");
    writeFile(microg, "microg");
    probe.setGoogleServicesGmsApkPath(microg);
    int libraryChanges = 0;
    QObject::connect(&probe, &Probe::installedAppsChanged, &probe, [&libraryChanges]() { ++libraryChanges; });
    probe.openMicrog();
    check(probe.previewRunning() && probe.isAppRunning(QStringLiteral("__microg__")),
          "microG settings launch remains available");
    view.close();
    check(!view.isVisible() && probe.previewRunning(), "controller closes without stopping microG");
    view.show();
    check(view.isVisible(), "controller can be reopened while microG runs");
    QEventLoop microgLoop;
    QTimer poll;
    QObject::connect(&poll, &QTimer::timeout, &microgLoop, [&]() {
        if (!probe.previewRunning()) microgLoop.quit();
    });
    poll.start(20);
    QTimer::singleShot(15000, &microgLoop, &QEventLoop::quit);
    microgLoop.exec();
    check(!probe.previewRunning(), "microG preview finished");
    check(probe.microgStatus().isEmpty() && probe.appResult().isEmpty(),
          "normal microG exit does not leave a closed status on any page");
    check(libraryChanges == 0, "microG lifecycle does not refresh unchanged APK library");
    QFile marker(microgData + QStringLiteral("/started"));
    check(marker.open(QIODevice::ReadOnly) && marker.readAll() == QFile::encodeName(microg),
          "microG preview received the selected APK");
    if (microgLifecycleTest) return 0;

    auto importExternal = [&]() {
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&probe, &Probe::externalInstallBusyChanged, &wait, [&]() {
            if (!probe.externalInstallBusy()) wait.quit();
        });
        probe.requestExternalInstall(external);
        if (probe.externalInstallBusy()) {
            timeout.start(15000);
            wait.exec();
            check(timeout.isActive(), "external import timed out");
        }
    };
    importExternal();
    if (!QFile::exists(store + QStringLiteral("/org.install.external/active/base.apk")))
        std::fprintf(stderr, "External import: %s\n", qPrintable(probe.result()));
    check(promptCount == 0 &&
          QFile::exists(store + QStringLiteral("/org.install.external/active/base.apk")),
          "external APK added without a confirmation");
    importExternal();
    check(promptCount == 0 && QFileInfo(store + QStringLiteral("/org.install.external/active/base.apk")).size() == 8,
          "duplicate external APK does not replace the library entry");
    const QString bundle = temporary.path() + QStringLiteral("/bundle.xapk");
    writeFile(bundle, "bundle");
    const QString bundleApk = store + QStringLiteral("/org.install.bundle/active/base.apk");
    const QString existingBundleData = store + QStringLiteral("/org.install.bundle/sdcard/saved");
    check(QDir().mkpath(QFileInfo(existingBundleData).absolutePath()), "create existing bundle data directory");
    writeFile(existingBundleData, "saved");
    auto importBundle = [&]() {
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&probe, &Probe::externalInstallBusyChanged, &wait, [&]() {
            if (!probe.externalInstallBusy()) wait.quit();
        });
        probe.requestExternalInstall(bundle);
        if (probe.externalInstallBusy()) {
            timeout.start(15000);
            wait.exec();
            check(timeout.isActive(), "bundle import timed out");
        }
    };
    importBundle();
    check(promptCount == 0 && QFile::exists(bundleApk),
          "external bundle added without a confirmation");
    QFile existingBundle(existingBundleData);
    check(existingBundle.open(QIODevice::ReadOnly) && existingBundle.readAll() == "saved",
          "bundle install preserves pre-existing shared data");
    existingBundle.close();
    importBundle();
    check(promptCount == 0 && QFile::exists(bundleApk),
          "duplicate bundle does not replace the library entry");
    const QString handoffApk = store + QStringLiteral("/org.install.storebundle/active/base.apk");
    auto importStoreBundle = [&](bool expectedSuccess, const QByteArray &payload) {
        writeFile(storeBundle, payload);
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        bool completed = false;
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&probe, &Probe::storeHandoffFinished, &wait,
                         [&](bool retry, bool installed, const QByteArray &fingerprint) {
            check(!retry, "store bundle does not retry");
            check(installed == expectedSuccess, "store bundle status reflects import");
            const QByteArray expected = expectedSuccess
                ? QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex()
                : QByteArray();
            check(fingerprint == expected, "store bundle status identifies the immutable snapshot");
            completed = true;
            wait.quit();
        });
        QString error;
        check(probe.requestStoreHandoff(storeBundle, &error), "start store bundle import");
        timeout.start(15000);
        wait.exec();
        check(completed && timeout.isActive(), "store bundle import finished");
    };
    probe.setInstallUiReady(false);
    importStoreBundle(true, "original bundle");
    QFile importedHandoff(handoffApk);
    check(promptCount == 0 && importedHandoff.open(QIODevice::ReadOnly) &&
          importedHandoff.readAll() == "original bundle", "store bundle imported without confirmation UI");
    importedHandoff.close();
    const QString handoffSplit = store + QStringLiteral("/org.install.storebundle/active/splits/config.apk");
    check(QFile::exists(handoffSplit), "complete split set is published with the base APK");
    const QString handoffRecord = store + QStringLiteral("/org.install.storebundle/active/splits/bundle.json");
    check(QFile::exists(handoffRecord), "bundle metadata is published with the APK set");
    const QString handoffData = store + QStringLiteral("/org.install.storebundle/data/user");
    writeFile(handoffData, "preserved user data");
    ProbeStoreDownloadTest::blockUpdates(probe);
    importStoreBundle(false, "blocked bundle");
    check(importedHandoff.open(QIODevice::ReadOnly) && importedHandoff.readAll() == "original bundle" &&
          QFile::exists(handoffSplit) && QFile::exists(handoffRecord),
          "unconfirmed RPM leaves the original bundle installed");
    importedHandoff.close();
    {
        QObject observer;
        int notices = 0;
        QObject::connect(&probe, &Probe::managerError, &observer, [&](const QString &message) {
            if (message == QLatin1String("A newer version is installed")) ++notices;
        });
        ProbeStoreDownloadTest::blockDowngrade(probe);
        importStoreBundle(false, "older bundle");
        check(notices == 1, "a bundle downgrade displays one error notification");
        check(importedHandoff.open(QIODevice::ReadOnly) && importedHandoff.readAll() == "original bundle",
              "a bundle downgrade preserves the installed APK");
        importedHandoff.close();
        int sameVersionNotices = 0;
        QObject::connect(&probe, &Probe::managerError, &observer, [&](const QString &message) {
            if (message == QLatin1String("The same version is installed")) ++sameVersionNotices;
        });
        ProbeStoreDownloadTest::blockSameVersion(probe);
        importStoreBundle(false, "same version bundle");
        check(sameVersionNotices == 1, "same-version bundle displays one error notification");
        check(importedHandoff.open(QIODevice::ReadOnly) && importedHandoff.readAll() == "original bundle",
              "same-version bundle preserves the installed APK");
        importedHandoff.close();
    }
    ProbeStoreDownloadTest::allowUpdates(probe);
    importStoreBundle(true, "updated bundle");
    check(importedHandoff.open(QIODevice::ReadOnly) && importedHandoff.readAll() == "updated bundle" &&
          QFile::exists(handoffSplit) && QFile::exists(handoffRecord),
          "store bundle update atomically replaces the complete APK set and metadata");
    importedHandoff.close();
    QFile preservedData(handoffData);
    check(preservedData.open(QIODevice::ReadOnly) && preservedData.readAll() == "preserved user data",
          "bundle update preserves existing app data");
    check(!QFile::exists(store + QStringLiteral("/org.install.storebundle/.store-source.apks")),
          "temporary store bundle is not retained in the library");
    const QString storeXapk = temporary.path() + QStringLiteral("/handoff.xapk");
    const QString handoffXapk = store + QStringLiteral("/org.install.storexapk/active/base.apk");
    auto importStoreXapk = [&](const QByteArray &payload, bool expectedSuccess) {
        writeFile(storeXapk, payload);
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        bool completed = false;
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&probe, &Probe::storeHandoffFinished, &wait,
                         [&](bool retry, bool installed, const QByteArray &fingerprint) {
            check(!retry && installed == expectedSuccess, "store XAPK import reports its result");
            check(fingerprint == (expectedSuccess ? QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex()
                                                  : QByteArray()),
                  "store XAPK result identifies the immutable snapshot");
            completed = true;
            wait.quit();
        });
        QString error;
        check(probe.requestStoreHandoff(storeXapk, &error), "start store XAPK import");
        timeout.start(15000);
        wait.exec();
        check(completed && timeout.isActive(), "store XAPK reaches the bundle importer");
        check(!QFile::exists(store + QStringLiteral("/org.install.storexapk/.store-source.xapk")),
              "temporary store XAPK is not retained in the library");
    };
    importStoreXapk("original XAPK", true);
    const QString sharedObb = store + QStringLiteral(
        "/org.install.storexapk/sdcard/Android/obb/org.install.storexapk");
    const QString sharedData = store + QStringLiteral(
        "/org.install.storexapk/sdcard/Android/data/org.install.storexapk");
    QFile mainObb(sharedObb + QStringLiteral("/main.obb"));
    QFile existingExternalData(sharedData + QStringLiteral("/existing"));
    check(mainObb.open(QIODevice::ReadOnly) && mainObb.readAll() == "original XAPK",
          "XAPK OBB is published where the runtime finds shared storage");
    mainObb.close();
    check(existingExternalData.open(QIODevice::ReadOnly) && existingExternalData.readAll() == "original XAPK" &&
          QFileInfo(existingExternalData.fileName()).permissions().testFlag(QFile::WriteGroup),
          "XAPK external data is published with shared write access");
    existingExternalData.close();
    check(QFile::setPermissions(existingExternalData.fileName(), QFile::ReadOwner | QFile::WriteOwner),
          "restrict an existing external data file");
    const QString xapkData = store + QStringLiteral("/org.install.storexapk/data/saved");
    check(QDir().mkpath(QFileInfo(xapkData).absolutePath()), "create XAPK app data");
    writeFile(xapkData, "saved");
    importStoreXapk("updated XAPK", true);
    QFile importedXapk(handoffXapk);
    QFile patchObb(sharedObb + QStringLiteral("/patch.obb"));
    QFile addedExternalData(sharedData + QStringLiteral("/added"));
    QFile savedXapkData(xapkData);
    check(importedXapk.open(QIODevice::ReadOnly) && importedXapk.readAll() == "updated XAPK" &&
          mainObb.open(QIODevice::ReadOnly) && mainObb.readAll() == "original XAPK" &&
          patchObb.open(QIODevice::ReadOnly) && patchObb.readAll() == "new OBB" &&
          existingExternalData.open(QIODevice::ReadOnly) && existingExternalData.readAll() == "original XAPK" &&
          !QFileInfo(existingExternalData.fileName()).permissions().testFlag(QFile::ReadGroup) &&
          addedExternalData.open(QIODevice::ReadOnly) && addedExternalData.readAll() == "new data" &&
          savedXapkData.open(QIODevice::ReadOnly) && savedXapkData.readAll() == "saved",
          "XAPK update retains existing files and publishes new OBB and external data");
    importedXapk.close();
    mainObb.close();
    patchObb.close();
    existingExternalData.close();
    addedExternalData.close();
    savedXapkData.close();
    importStoreXapk("unsupported XAPK", false);
    check(importedXapk.open(QIODevice::ReadOnly) && importedXapk.readAll() == "updated XAPK" &&
          !QFile::exists(sharedObb + QStringLiteral("/third.obb")) &&
          !QFile::exists(sharedData + QStringLiteral("/temporary")),
          "another package's expansion data leaves the previous APK and expansion set unchanged");
    importedXapk.close();
    check(QFile::link(mainObb.fileName(), sharedObb + QStringLiteral("/linked.obb")),
          "create unsafe linked OBB destination");
    importStoreXapk("linked XAPK", false);
    check(importedXapk.open(QIODevice::ReadOnly) && importedXapk.readAll() == "updated XAPK" &&
          mainObb.open(QIODevice::ReadOnly) && mainObb.readAll() == "original XAPK",
          "linked OBB destination is rejected without changing the app or link target");
    importedXapk.close();
    mainObb.close();
    const QString storeSingle = temporary.path() + QStringLiteral("/handoff.apk");
    writeFile(storeSingle, "external3");
    {
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        bool completed = false;
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&probe, &Probe::storeHandoffFinished, &wait,
                         [&](bool retry, bool installed, const QByteArray &fingerprint) {
            check(!retry && installed, "store APK import succeeds without confirmation UI");
            check(fingerprint == QCryptographicHash::hash(QByteArray("external3"), QCryptographicHash::Sha256).toHex(),
                  "store APK result identifies the imported snapshot");
            completed = true;
            wait.quit();
        });
        QString error;
        check(probe.requestStoreHandoff(storeSingle, &error), "start store APK import");
        timeout.start(15000);
        wait.exec();
        check(completed && timeout.isActive() && promptCount == 0 &&
              QFile::exists(store + QStringLiteral("/org.install.external3/active/base.apk")),
              "store APK added without confirmation");
    }
    const QString handoffApkData = store + QStringLiteral("/org.install.external3/data/user");
    writeFile(handoffApkData, "preserved");
    writeFile(storeSingle, "updated external3");
    {
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        bool completed = false;
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&probe, &Probe::storeHandoffFinished, &wait,
                         [&](bool retry, bool installed, const QByteArray &fingerprint) {
            check(!retry && installed, "store APK update succeeds without confirmation UI");
            check(fingerprint == QCryptographicHash::hash(QByteArray("updated external3"),
                                                          QCryptographicHash::Sha256).toHex(),
                  "store APK update identifies the imported snapshot");
            completed = true;
            wait.quit();
        });
        QString error;
        check(probe.requestStoreHandoff(storeSingle, &error), "start store APK update");
        timeout.start(15000);
        wait.exec();
        QFile updatedApk(store + QStringLiteral("/org.install.external3/active/base.apk"));
        QFile savedData(handoffApkData);
        check(completed && timeout.isActive() && updatedApk.open(QIODevice::ReadOnly) &&
              updatedApk.readAll() == "updated external3" &&
              savedData.open(QIODevice::ReadOnly) && savedData.readAll() == "preserved",
              "store APK update replaces the base APK and preserves app data");
    }
    const QString storeApk = store + QStringLiteral("/com.aurora.store/active/base.apk");
    check(QDir().mkpath(QFileInfo(storeApk).absolutePath()), "create installed store directory");
    writeFile(storeApk, "store");
    {
        FakeStoreEndpoint embedded;
        int requests = 0;
        int failures = 0;
        QObject::connect(&probe, &Probe::officialStorePreviewRequested, &app, [&]() { ++requests; });
        QObject::connect(&probe, &Probe::officialStoreLaunchFailed, &app, [&](const QString &) { ++failures; });
        probe.setEmbeddedStore(&embedded);
        probe.openOfficialStore();
        check(embedded.starts == 1 && requests == 1 && probe.previewRunning() &&
              probe.isAppRunning(QStringLiteral("com.aurora.store")) &&
              embedded.args.size() == 7 && embedded.args.at(3) == storeApk,
              "embedded store starts with the installed APK and is tracked");
        check(probe.officialStoreStatus().isEmpty(), "store launch does not leave a settings status");
        int logChanges = 0;
        QObject logContext;
        QObject::connect(&probe, &Probe::coreLogChanged, &logContext, [&]() { ++logChanges; });
        embedded.logCallback(QStringLiteral("store log line"));
        check(logChanges == 1, "embedded store log callback notifies the manager");
        probe.openOfficialStore();
        check(embedded.starts == 1 && requests == 2, "reopening store reuses the running worker");
        check(!probe.removeApp(QStringLiteral("com.aurora.store")), "running store cannot be removed");
        probe.forceCloseApp(QStringLiteral("com.aurora.store"));
        probe.openOfficialStore();
        check(embedded.closing && requests == 2 && failures == 1, "closing store is not reopened");
        embedded.callback(0, false);
        check(!probe.previewRunning() && !probe.isAppRunning(QStringLiteral("com.aurora.store")),
              "finished store is no longer tracked");
        embedded.failStart = true;
        probe.openOfficialStore();
        check(!probe.previewRunning() && !probe.isAppRunning(QStringLiteral("com.aurora.store")) &&
              requests == 2 && failures == 2 &&
              probe.officialStoreStatus().contains(QStringLiteral("test start failure")),
              "failed embedded store start is reported and not tracked");
        probe.setEmbeddedStore(nullptr);
        QObject::disconnect(&probe, &Probe::officialStorePreviewRequested, &app, nullptr);
        QObject::disconnect(&probe, &Probe::officialStoreLaunchFailed, &app, nullptr);
    }
    probe.openOfficialStore();
    check(probe.previewRunning() && probe.isAppRunning(QStringLiteral("com.aurora.store")),
          "installed store starts in a separate preview process");
    check(probe.officialStoreStatus().isEmpty(), "separate store launch does not leave a settings status");
    const QString storeData = store + QStringLiteral("/com.aurora.store/data");
    {
        QEventLoop wait;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect(&timeout, &QTimer::timeout, &wait, &QEventLoop::quit);
        QObject::connect(&probe, &Probe::previewRunningChanged, &wait, [&]() {
            if (!probe.previewRunning()) wait.quit();
        });
        timeout.start(15000);
        wait.exec();
        check(timeout.isActive() && QFile::exists(storeData + QStringLiteral("/started")),
              "store preview process receives the library data directory");
    }
    check(QDir().mkpath(storeData), "create store data");
    writeFile(storeData + QStringLiteral("/saved"), "saved");
    const QString missingStoreApk = storeApk + QStringLiteral(".temporarily-hidden");
    check(QFile::rename(storeApk, missingStoreApk), "hide installed store APK for missing-store test");
    QString missingStoreMessage;
    QObject::connect(&probe, &Probe::officialStoreLaunchFailed, &app,
                     [&](const QString &message) { missingStoreMessage = message; });
    probe.openOfficialStore();
    check(missingStoreMessage.contains(QStringLiteral("Add its APK")) && !probe.previewRunning(),
          "missing Aurora Store APK is reported without starting a download");
    check(QFile::rename(missingStoreApk, storeApk), "restore installed store APK after missing-store test");
    view.close();
    check(!view.isVisible(), "controller closes after guests exit");
    std::puts("Probe RPM-only launch and import OK");
    return 0;
}

#include "probe_multitask_test.moc"
