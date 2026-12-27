#include "picker_host.h"
#include "standalone_diagnostic_registry.h"
#include "shared_package_root.h"
#include "rpm_test_keys.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QMimeDatabase>
#include <QMimeType>
#include <QMutexLocker>
#include <QThread>
#include <QTemporaryDir>
#include <QDateTime>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUuid>
#include <QUrl>
#include <RuntimeManager/IntentsInvoker>

#include <cstring>

namespace {
QUrl guestExternalUrl(const char *uri)
{
    if (!uri) return QUrl();
    const size_t size = strnlen(uri, 8193);
    if (!size || size > 8192) return QUrl();
    for (size_t i = 0; i < size; ++i) {
        const unsigned char ch = static_cast<unsigned char>(uri[i]);
        if (ch <= 0x20 || ch == 0x7f) return QUrl();
    }
    const QUrl url = QUrl::fromEncoded(QByteArray(uri, static_cast<int>(size)), QUrl::StrictMode);
    const QString scheme = url.scheme();
    if (!url.isValid()) return QUrl();
    if (scheme == QLatin1String("http") || scheme == QLatin1String("https"))
        return !url.host().isEmpty() && !url.authority(QUrl::FullyEncoded).contains(QLatin1Char('@')) ? url : QUrl();
    if (scheme == QLatin1String("mailto") || scheme == QLatin1String("sms") || scheme == QLatin1String("tel")) {
        const char *path = uri + scheme.size() + 1;
        return *path != '/' ? url : QUrl();
    }
    return QUrl();
}

QString publishImage(const QString &path, const QString &requestedMime, const QString &pictures, QString *error)
{
    const qint64 maxImage = 64LL * 1024 * 1024;
    const qint64 maxCache = 256LL * 1024 * 1024;
    const QFileInfo source(path);
    if (!source.isAbsolute() || !source.isFile() || source.isSymLink() ||
        source.size() <= 0 || source.size() > maxImage) {
        *error = QStringLiteral("Invalid or oversized image");
        return QString();
    }
    QMimeDatabase database;
    const QMimeType mime = database.mimeTypeForFile(path, QMimeDatabase::MatchContent);
    const QMimeType requested = database.mimeTypeForName(requestedMime);
    if (!mime.name().startsWith(QStringLiteral("image/")) || mime.preferredSuffix().isEmpty() ||
        (requestedMime != QLatin1String("image/*") && (!requested.isValid() || !mime.inherits(requested.name())))) {
        *error = QStringLiteral("Image contents do not match the requested MIME type");
        return QString();
    }
    const QString root = QFileInfo(pictures).canonicalFilePath();
    if (root.isEmpty() || !QFileInfo(root).isDir()) {
        *error = QStringLiteral("Pictures directory is unavailable");
        return QString();
    }
    const QString directory = QDir(root).filePath(QStringLiteral(".androidcompatibilitylayer-viewer"));
    if (QFileInfo(directory).isSymLink() || !QDir().mkpath(directory) ||
        QFileInfo(directory).canonicalFilePath() != directory ||
        !QFile::setPermissions(directory, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) {
        *error = QStringLiteral("Cannot create a private image sharing directory");
        return QString();
    }
    qint64 bytes = 0;
    int count = 0;
    const QDateTime expires = QDateTime::currentDateTimeUtc().addDays(-1);
    const QRegularExpression managed(QStringLiteral("^image-[0-9a-f-]{36}\\.[a-z0-9]+$"));
    for (const QFileInfo &file : QDir(directory).entryInfoList(QDir::Files | QDir::Hidden)) {
        if (!managed.match(file.fileName()).hasMatch() || file.isSymLink()) continue;
        if (file.lastModified().toUTC() < expires) {
            if (!QFile::remove(file.absoluteFilePath())) {
                *error = QStringLiteral("Cannot remove an expired shared image");
                return QString();
            }
        } else {
            bytes += file.size();
            ++count;
        }
    }
    if (count >= 64 || bytes > maxCache - source.size()) {
        *error = QStringLiteral("Native image viewer cache is full");
        return QString();
    }
    QString unique = QUuid::createUuid().toString();
    unique.remove(QLatin1Char('{'));
    unique.remove(QLatin1Char('}'));
    const QString destination = QDir(directory).filePath(
        QStringLiteral("image-") + unique + QLatin1Char('.') + mime.preferredSuffix());
    QFile input(path);
    QSaveFile output(destination);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly) ||
        !output.setPermissions(QFile::ReadOwner | QFile::WriteOwner)) {
        *error = QStringLiteral("Cannot read or publish the selected image");
        return QString();
    }
    qint64 total = 0;
    while (!input.atEnd()) {
        const QByteArray data = input.read(64 * 1024);
        if (data.isEmpty() || (total += data.size()) > maxImage || bytes + total > maxCache ||
            output.write(data) != data.size()) {
            *error = QStringLiteral("Cannot copy the selected image");
            return QString();
        }
    }
    if (!total || !output.commit()) {
        *error = QStringLiteral("Cannot commit the shared image");
        return QString();
    }
    return destination;
}

bool matchesType(const QString &name, const QStringList &types)
{
    if (types.isEmpty() || types.contains(QStringLiteral("*/*"))) return true;
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
    for (const QString &type : types) {
        if (type.endsWith(QStringLiteral("/*"))) {
            if (mime.name().startsWith(type.left(type.size() - 1))) return true;
        } else if (mime.inherits(type) || mime.name() == type) {
            return true;
        }
    }
    return false;
}

bool filtersFor(const QStringList &types, QStringList *filters)
{
    if (types.isEmpty() || types.contains(QStringLiteral("*/*"))) {
        *filters = QStringList(QStringLiteral("*"));
        return true;
    }
    QMimeDatabase db;
    for (const QString &type : types) {
        bool known = false;
        const QList<QMimeType> all = type.endsWith(QStringLiteral("/*"))
                ? db.allMimeTypes() : QList<QMimeType>() << db.mimeTypeForName(type);
        for (const QMimeType &mime : all) {
            if (!mime.isValid() || mime.isDefault()) continue;
            if (type.endsWith(QStringLiteral("/*")) &&
                !mime.name().startsWith(type.left(type.size() - 1))) continue;
            const QStringList patterns = mime.globPatterns();
            if (!patterns.isEmpty()) known = true;
            for (const QString &pattern : patterns) {
                if (!filters->contains(pattern)) filters->append(pattern);
            }
        }
        if (!known) return false;
    }
    return !filters->isEmpty();
}
}

class PickerCopyThread : public QThread
{
public:
    PickerCopyThread(const QStringList &paths, const QString &folder, const QStringList &types)
        : m_paths(paths), m_folder(folder), m_types(types) {}

    QList<QByteArray> names;
    QStringList destinations;

    void removeCopies()
    {
        for (const QString &destination : destinations)
            if (!QFile::remove(destination)) qWarning() << "Picker: could not remove canceled copy";
        destinations.clear();
        names.clear();
    }

protected:
    void run() override
    {
        for (const QString &path : m_paths) {
            const QFileInfo source(path);
            const QString base = source.fileName();
            if (!source.isAbsolute() || !source.isFile() || base.isEmpty() ||
                base == QStringLiteral(".") || base == QStringLiteral("..") ||
                base.contains(QLatin1Char('\n')) || base.contains(QLatin1Char('\r')) ||
                base.contains(QLatin1Char('\\')) || !matchesType(base, m_types)) {
                qWarning() << "Picker: selected file is invalid or does not match the requested MIME types";
                removeCopies();
                return;
            }
            const QDir folder(m_folder);
            if (!folder.isAbsolute() || !folder.exists()) {
                qWarning() << "Picker: request folder is unavailable";
                removeCopies();
                return;
            }
            QString candidate = base;
            for (int i = 1; QFileInfo::exists(folder.filePath(candidate)); ++i) {
                if (i > 10000) {
                    qWarning() << "Picker: cannot find a unique destination name";
                    removeCopies();
                    return;
                }
                candidate = QString::number(i) + QLatin1Char('_') + base;
            }
            const QString destination = folder.filePath(candidate);
            if (!QFile::copy(path, destination)) {
                qWarning() << "Picker: copying selected file failed";
                removeCopies();
                return;
            }
            destinations.append(destination);
            names.append(candidate.toUtf8());
        }
    }

private:
    QStringList m_paths;
    QString m_folder;
    QStringList m_types;
};

AuroraPickerHost::AuroraPickerHost(QObject *parent) : QObject(parent) {}

AuroraPickerHost::~AuroraPickerHost()
{
    stop();
}

megler_system_host AuroraPickerHost::host()
{
    megler_system_host result = {};
    result.user = this;
    result.open_url = openUrl;
    result.uninstall_app = uninstall;
    result.pick = pick;
    result.permission = permission;
    result.open_image = openImage;
    return result;
}

void AuroraPickerHost::setUninstallContext(const QString &resultsDirectory)
{
    std::string error, certificate;
    const std::string root = SharedPackageRoot::current(&error, &certificate);
    if (root.empty()) qWarning("ACL uninstall: package identity unavailable: %s", error.c_str());
    setUninstallContext(resultsDirectory,
                        root.empty() ? QString() : QFileInfo(QString::fromStdString(root)).dir().path(),
                        QByteArray::fromStdString(certificate));
}

void AuroraPickerHost::setUninstallContext(const QString &resultsDirectory,
                                            const QString &organizationRoot,
                                            const QByteArray &certificateId)
{
    QMutexLocker lock(&m_mutex);
    m_uninstallResultsDirectory = resultsDirectory;
    m_uninstallOrganizationRoot = organizationRoot;
    m_uninstallCertificate = certificateId;
}

bool AuroraPickerHost::writeUninstallResult(const char *state)
{
    const QString path = QDir(m_uninstallResultsDirectory).filePath(
        QStringLiteral("installs/") + m_uninstallPackage + QStringLiteral(".uninstall.txt"));
    QSaveFile file(path);
    const QByteArray value = QByteArray("ACL_UNINSTALL_V1\t") + m_uninstallToken.toLatin1() + '\t' + state;
    if (!file.open(QIODevice::WriteOnly) || file.write(value) != value.size() || !file.commit()) {
        qWarning("ACL uninstall: cannot write result: %s", qPrintable(file.errorString()));
        return false;
    }
    return true;
}

void AuroraPickerHost::clearAcknowledgedUninstall()
{
    if (m_uninstallPackage.isEmpty() || !m_uninstallFinished) return;
    const QString ack = QDir(m_uninstallResultsDirectory).filePath(
        QStringLiteral("installs/") + m_uninstallToken + QStringLiteral(".ack"));
    if (QFileInfo::exists(ack) && QFile::remove(ack)) {
        m_uninstallPackage.clear();
        m_uninstallToken.clear();
        m_uninstallFinished = false;
    }
}

bool AuroraPickerHost::hasPendingUninstall()
{
    QMutexLocker lock(&m_mutex);
    clearAcknowledgedUninstall();
    return !m_uninstallPackage.isEmpty();
}

bool MEGLER_CB AuroraPickerHost::uninstall(void *user, const char *package)
{
    AuroraPickerHost *self = static_cast<AuroraPickerHost *>(user);
    const size_t size = package ? strnlen(package, 256) : 0;
    const QString name = size && size < 241 ? QString::fromUtf8(package, static_cast<int>(size)) : QString();
    if (!self || !StandaloneDiagnosticRegistry::validPackage(name)) {
        qWarning("ACL uninstall: invalid package request");
        return false;
    }
    QMutexLocker lock(&self->m_mutex);
    self->clearAcknowledgedUninstall();
    const QFileInfo results(QDir(self->m_uninstallResultsDirectory).filePath(QStringLiteral("installs")));
    if (!self->m_ready || !self->m_uninstallPackage.isEmpty() ||
        self->m_uninstallResultsDirectory.isEmpty() || results.isSymLink() || !results.isDir()) {
        qWarning("ACL uninstall: cannot show removal instructions");
        return false;
    }
    self->m_uninstallPackage = name;
    self->m_uninstallToken = QStringLiteral("request_") +
        QString::fromLatin1(QUuid::createUuid().toRfc4122().toHex());
    self->m_uninstallBefore = StandaloneInstallStatus::query(
        name, self->m_uninstallOrganizationRoot, self->m_uninstallCertificate, kTestCertPem);
    if (!self->writeUninstallResult("pending")) {
        self->m_uninstallPackage.clear();
        self->m_uninstallToken.clear();
        return false;
    }
    if (!QMetaObject::invokeMethod(self, "uninstallOnUi", Qt::QueuedConnection, Q_ARG(QString, name),
                                   Q_ARG(qulonglong, self->m_uiSerial))) {
        qWarning("ACL uninstall: cannot dispatch removal instructions");
        self->m_uninstallPackage.clear();
        self->m_uninstallToken.clear();
        return false;
    }
    return true;
}

void AuroraPickerHost::uninstallOnUi(const QString &packageName, qulonglong uiSerial)
{
    {
        QMutexLocker lock(&m_mutex);
        if (!m_ready || uiSerial != m_uiSerial) {
            qWarning("ACL uninstall: window closed before instructions");
            return;
        }
    }
    emit showUninstallInstructions(packageName);
}

bool AuroraPickerHost::completeUninstall(const QString &packageName)
{
    QMutexLocker lock(&m_mutex);
    if (packageName != m_uninstallPackage || m_uninstallFinished) {
        qWarning("ACL uninstall: invalid or stale dialog completion");
        return false;
    }
    const auto after = StandaloneInstallStatus::query(
        packageName, m_uninstallOrganizationRoot, m_uninstallCertificate, kTestCertPem);
    const char *result = m_uninstallBefore != StandaloneInstallStatus::State::Installed ||
                         after == StandaloneInstallStatus::State::Unknown ? "unknown" :
                         after == StandaloneInstallStatus::State::Absent ? "removed" : "declined";
    if (writeUninstallResult(result)) {
        m_uninstallFinished = true;
        qInfo("ACL uninstall: checked manual removal: %s", result);
        return true;
    }
    return false;
}

void MEGLER_CB AuroraPickerHost::openUrl(void *user, const char *uri)
{
    AuroraPickerHost *self = static_cast<AuroraPickerHost *>(user);
    const QUrl url = guestExternalUrl(uri);
    if (!self || url.isEmpty()) {
        qWarning() << "OpenURI: rejected invalid or unsupported guest link";
        return;
    }
    QMutexLocker lock(&self->m_mutex);
    if (!self->m_ready || self->m_urlPending) {
        qWarning() << "OpenURI: guest window unavailable or another link is pending";
        return;
    }
    self->m_urlPending = true;
    const qulonglong serial = ++self->m_urlSerial;
    if (!QMetaObject::invokeMethod(self, "openUrlOnUi", Qt::QueuedConnection,
                                   Q_ARG(QString, url.toString(QUrl::FullyEncoded)), Q_ARG(qulonglong, serial))) {
        self->m_urlPending = false;
        qWarning() << "OpenURI: could not dispatch guest link";
    }
}

void AuroraPickerHost::openUrlOnUi(const QString &uri, qulonglong serial)
{
    {
        QMutexLocker lock(&m_mutex);
        if (!m_urlPending || serial != m_urlSerial) return;
    }
    auto *invoker = new RuntimeManager::IntentsInvoker(this);
    m_urlInvoker = invoker;
    connect(invoker, &RuntimeManager::IntentsInvoker::replyReceived, this,
            [this, invoker](const QJsonObject &, const RuntimeManager::Error &reply) {
        if (m_urlInvoker != invoker) return;
        if (reply.isError()) qWarning() << "OpenURI: system rejected guest link:" << int(reply.code());
        else qInfo("ACL intent: Aurora accepted a guest link");
        finishUrl();
    });
    QTimer::singleShot(15000, invoker, [this, invoker] {
        if (m_urlInvoker != invoker) return;
        qWarning() << "OpenURI: guest link request timed out";
        finishUrl();
    });
    QJsonObject parameters;
    parameters.insert(QStringLiteral("uri"), uri);
    invoker->invoke(QStringLiteral("OpenURI"), QJsonObject(), parameters);
}

void AuroraPickerHost::finishUrl()
{
    {
        QMutexLocker lock(&m_mutex);
        m_urlPending = false;
    }
    // Cancel callbacks and the timeout before another link is dispatched.
    if (m_urlInvoker) {
        m_urlInvoker->disconnect(this);
        m_urlInvoker->deleteLater();
        m_urlInvoker = nullptr;
    }
}

int MEGLER_CB AuroraPickerHost::permission(void *user, const char *group, bool)
{
    const AuroraPickerHost *self = static_cast<AuroraPickerHost *>(user);
    if (!self || !group) return MEGLER_PERMISSION_DENIED_FIXED;
    return self->m_deniedPermissions.contains(QString::fromUtf8(group))
        ? MEGLER_PERMISSION_DENIED_FIXED : MEGLER_PERMISSION_GRANTED;
}

bool MEGLER_CB AuroraPickerHost::openImage(void *user, unsigned id, const char *path, const char *mime)
{
    AuroraPickerHost *self = static_cast<AuroraPickerHost *>(user);
    if (!self || !path || !mime) return false;
    QMutexLocker lock(&self->m_mutex);
    if (!self->m_ready || self->m_imageActive) {
        qWarning() << "Gallery: unavailable or busy";
        return false;
    }
    QString error;
    const QString image = publishImage(QString::fromUtf8(path), QString::fromUtf8(mime),
        QStandardPaths::writableLocation(QStandardPaths::PicturesLocation), &error);
    if (image.isEmpty()) {
        qWarning().noquote() << "Gallery: cannot share image:" << error;
        return false;
    }
    self->m_imageActive = true;
    self->m_imageId = id;
    self->m_imagePath = image;
    const QString token = QString::number(++self->m_imageSerial);
    if (!QMetaObject::invokeMethod(self, "openImageOnUi", Qt::QueuedConnection, Q_ARG(QString, token))) {
        self->m_imageActive = false;
        if (!QFile::remove(image)) qWarning() << "Gallery: cannot remove rejected shared image";
        qWarning() << "Gallery: cannot dispatch image request";
        return false;
    }
    return true;
}

void AuroraPickerHost::openImageOnUi(const QString &token)
{
    QString path;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_imageActive || token != QString::number(m_imageSerial)) return;
        path = m_imagePath;
    }
    m_imageInvoker = new RuntimeManager::IntentsInvoker(this);
    connect(m_imageInvoker, &RuntimeManager::IntentsInvoker::replyReceived, this,
            [this, token](const QJsonObject &, const RuntimeManager::Error &error) {
        {
            QMutexLocker lock(&m_mutex);
            if (!m_imageActive || token != QString::number(m_imageSerial)) return;
        }
        if (error.isError()) qWarning() << "Gallery: open failed:" << int(error.code());
        finishImage(token, error.isError() ? MEGLER_PICK_FAILED : MEGLER_PICK_OK);
    });
    QTimer::singleShot(15000, this, [this, token] {
        {
            QMutexLocker lock(&m_mutex);
            if (!m_imageActive || token != QString::number(m_imageSerial)) return;
        }
        qWarning() << "Gallery: open timed out";
        finishImage(token, MEGLER_PICK_FAILED);
    });
    QJsonObject parameters;
    parameters.insert(QStringLiteral("uri"), QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded));
    m_imageInvoker->invoke(QStringLiteral("OpenURI"), QJsonObject(), parameters);
}

void AuroraPickerHost::finishImage(const QString &token, int status)
{
    unsigned id;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_imageActive || token != QString::number(m_imageSerial)) return;
        m_imageActive = false;
        id = m_imageId;
        m_imagePath.clear();
    }
    if (m_imageInvoker) {
        m_imageInvoker->disconnect(this);
        m_imageInvoker->deleteLater();
        m_imageInvoker = nullptr;
    }
    // A timeout or app shutdown does not prove the external gallery stopped reading the copy.
    megler_pick_done(id, status, 0, nullptr);
}

bool MEGLER_CB AuroraPickerHost::pick(void *user, const megler_pick_request *request)
{
    AuroraPickerHost *self = static_cast<AuroraPickerHost *>(user);
    if (!self || !request) return false;
    QMutexLocker lock(&self->m_mutex);
    if (!self->m_ready || self->m_active ||
        (request->kind != MEGLER_PICK_FILES && request->kind != MEGLER_PICK_PHOTO) ||
        (request->kind == MEGLER_PICK_FILES && request->multiple && !self->m_supportsMultiple) ||
        (request->kind == MEGLER_PICK_PHOTO && !self->m_supportsPhoto) ||
        (request->kind == MEGLER_PICK_PHOTO && self->m_deniedPermissions.contains(QStringLiteral("camera"))) ||
        !request->folder || !request->folder[0] || request->max < 0) {
        qWarning() << "Picker: unavailable, busy, or unsupported request";
        return false;
    }
    self->m_active = true;
    ++self->m_serial;
    self->m_id = request->id;
    self->m_kind = request->kind;
    self->m_multiple = request->multiple;
    self->m_max = request->max;
    self->m_folder = QString::fromUtf8(request->folder);
    self->m_types = QString::fromUtf8(request->types ? request->types : "")
            .split(QLatin1Char('\n'), QString::SkipEmptyParts);
    if (!QMetaObject::invokeMethod(self, "dispatch", Qt::QueuedConnection,
                                   Q_ARG(QString, QString::number(self->m_serial)))) {
        self->m_active = false;
        qWarning() << "Picker: cannot dispatch request";
        return false;
    }
    return true;
}

void AuroraPickerHost::setPickerCapabilities(bool multiple, bool photo)
{
    QMutexLocker lock(&m_mutex);
    m_supportsMultiple = multiple;
    m_supportsPhoto = photo;
}

void AuroraPickerHost::dispatch(const QString &token)
{
    QStringList types;
    bool multiple;
    int kind;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_active || !m_ready || token != QString::number(m_serial)) return;
        types = m_types;
        multiple = m_multiple;
        kind = m_kind;
    }
    if (kind == MEGLER_PICK_PHOTO) {
        if (receivers(SIGNAL(showPhoto(QString,QString))) == 0) {
            qWarning() << "Picker: photo UI is not connected";
            finish(MEGLER_PICK_FAILED);
            return;
        }
        m_photoTemp = new QTemporaryDir;
        if (!m_photoTemp->isValid()) {
            qWarning() << "Picker: cannot create private camera directory";
            delete m_photoTemp;
            m_photoTemp = nullptr;
            finish(MEGLER_PICK_FAILED);
            return;
        }
        const QString privateDir = QFileInfo(m_photoTemp->path()).canonicalFilePath();
        if (privateDir.isEmpty()) {
            qWarning() << "Picker: cannot resolve private camera directory";
            finish(MEGLER_PICK_FAILED);
            return;
        }
        m_photoPath = QDir(privateDir).absoluteFilePath(QStringLiteral("photo.jpg"));
        m_photoSaved = false;
        emit showPhoto(token, m_photoPath);
        return;
    }
    QStringList filters;
    if (!filtersFor(types, &filters)) {
        qWarning() << "Picker: MIME filter is not supported";
        finish(MEGLER_PICK_FAILED);
        return;
    }
    emit showPicker(token, filters, multiple);
}

void AuroraPickerHost::setUiReady(bool ready)
{
    if (!ready) {
        stop();
        return;
    }
    QMutexLocker lock(&m_mutex);
    m_ready = true;
}

void AuroraPickerHost::selected(const QString &token, const QString &path)
{
    selectedMany(token, QStringList() << path);
}

void AuroraPickerHost::selectedMany(const QString &token, const QStringList &paths)
{
    QString folder;
    QStringList types;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_active || m_kind != MEGLER_PICK_FILES || token != QString::number(m_serial) || m_copy) return;
        if (paths.isEmpty() || (!m_multiple && paths.size() != 1) ||
            (m_max > 0 && paths.size() > m_max)) {
            qWarning() << "Picker: invalid selection count";
            lock.unlock();
            finish(MEGLER_PICK_FAILED);
            return;
        }
        folder = m_folder;
        types = m_types;
    }
    m_copy = new PickerCopyThread(paths, folder, types);
    connect(m_copy, &QThread::finished, this, &AuroraPickerHost::copyFinished);
    m_copy->start();
}

void AuroraPickerHost::validatePhoto(const QString &token, const QString &path)
{
    bool valid = false;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_active || m_kind != MEGLER_PICK_PHOTO || token != QString::number(m_serial) ||
            !m_photoTemp || m_copy) return;
        const QFileInfo file(path);
        if (path == m_photoPath && file.isFile() && !file.isSymLink() &&
            file.canonicalFilePath() == m_photoPath) {
            QFile input(path);
            valid = input.open(QIODevice::ReadOnly) && input.read(3) == QByteArray::fromHex("ffd8ff");
        }
        m_photoSaved = valid;
    }
    emit photoValidated(token, valid);
}

void AuroraPickerHost::confirmPhoto(const QString &token)
{
    QString path, folder;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_active || m_kind != MEGLER_PICK_PHOTO || token != QString::number(m_serial) ||
            !m_photoSaved || !m_photoTemp || m_copy) return;
        path = m_photoPath;
        folder = m_folder;
    }
    m_copy = new PickerCopyThread(QStringList() << path, folder, QStringList() << QStringLiteral("image/jpeg"));
    connect(m_copy, &QThread::finished, this, &AuroraPickerHost::copyFinished);
    m_copy->start();
}

void AuroraPickerHost::canceled(const QString &token)
{
    {
        QMutexLocker lock(&m_mutex);
        if (!m_active || token != QString::number(m_serial) || m_copy) return;
    }
    finish(MEGLER_PICK_CANCELED);
}

void AuroraPickerHost::showFailed(const QString &token)
{
    {
        QMutexLocker lock(&m_mutex);
        if (!m_active || token != QString::number(m_serial) || m_copy) return;
    }
    qWarning() << "Picker: cannot show picker page";
    finish(MEGLER_PICK_FAILED);
}

void AuroraPickerHost::copyFinished()
{
    if (!m_copy || sender() != m_copy) return;
    const QList<QByteArray> names = m_copy->names;
    delete m_copy;
    m_copy = nullptr;
    finish(names.isEmpty() ? MEGLER_PICK_FAILED : MEGLER_PICK_OK, names);
}

void AuroraPickerHost::finish(int status, const QList<QByteArray> &names)
{
    unsigned id;
    {
        QMutexLocker lock(&m_mutex);
        if (!m_active) return;
        id = m_id;
        m_active = false;
    }
    delete m_photoTemp;
    m_photoTemp = nullptr;
    m_photoPath.clear();
    m_photoSaved = false;
    QVector<const char *> pointers;
    if (status == MEGLER_PICK_OK)
        for (const QByteArray &name : names) pointers.append(name.constData());
    megler_pick_done(id, status, pointers.size(), pointers.isEmpty() ? nullptr : pointers.constData());
}

void AuroraPickerHost::stop()
{
    QString photoToken;
    QString imageToken;
    {
        QMutexLocker lock(&m_mutex);
        m_ready = false;
        ++m_uiSerial;
        if (!m_uninstallPackage.isEmpty() && !m_uninstallFinished) {
            if (writeUninstallResult("failed")) m_uninstallFinished = true;
        }
        if (m_active && m_kind == MEGLER_PICK_PHOTO)
            photoToken = QString::number(m_serial);
        if (m_imageActive) imageToken = QString::number(m_imageSerial);
    }
    finishUrl();
    if (!imageToken.isEmpty()) finishImage(imageToken, MEGLER_PICK_CANCELED);
    if (!photoToken.isEmpty()) emit closePhoto(photoToken);
    if (m_copy) {
        m_copy->wait();
        m_copy->removeCopies();
        delete m_copy;
        m_copy = nullptr;
    }
    finish(MEGLER_PICK_CANCELED);
}
