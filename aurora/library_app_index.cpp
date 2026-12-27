#include "library_app_index.h"
#include "../core/include/megler.h"
#include "../core/src/apk/mg_apk.h"

#include <QDir>
#include <QFileInfo>
#include <QDateTime>
#include <QSaveFile>
#include <QRegularExpression>

namespace {
bool copyFile(const QString &source, const QString &destination)
{
    QFile input(source);
    QSaveFile output(destination);
    if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly)) return false;
    while (!input.atEnd()) {
        const QByteArray bytes = input.read(65536);
        if (bytes.isEmpty() || output.write(bytes) != bytes.size()) return false;
    }
    return input.error() == QFile::NoError && output.commit();
}

bool writeFile(const QString &path, const QByteArray &bytes)
{
    QSaveFile output(path);
    return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
}
}

bool LibraryAppIndex::copyDescriptions(const QString &sharedRoot, const QString &destination,
                                       const QString &list, QString *error)
{
    if (error) error->clear();
    static const QRegularExpression packageName(
        QStringLiteral("\\A[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+\\z"));
    static const QRegularExpression iconName(QStringLiteral("\\A[0-9a-fA-F]{8}\\.png\\z"));
    for (const QString &line : list.split(QLatin1Char('\n'))) {
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 5) continue;
        const QString package = fields.first();
        if (package.size() > 159 || !packageName.match(package).hasMatch()) {
            if (error) *error = QStringLiteral("Invalid package in library description.");
            return false;
        }
        const QString source = QDir(sharedRoot).filePath(package);
        if (!QFileInfo(source).isDir()) continue;
        const QString target = QDir(destination).filePath(package);
        if (QFileInfo(source).isSymLink() || QFileInfo(target).isSymLink() || !QDir().mkpath(target)) {
            if (error) *error = QStringLiteral("Cannot access package description.");
            return false;
        }
        QStringList files{QStringLiteral("activities.json"), QStringLiteral("services.json"), QStringLiteral("source.txt")};
        for (const QString &icon : QDir(source).entryList(QStringList() << QStringLiteral("*.png"),
                                                        QDir::Files | QDir::NoSymLinks))
            if (iconName.match(icon).hasMatch()) files.append(icon);
        for (const QString &name : files) {
            const QString input = QDir(source).filePath(name), output = QDir(target).filePath(name);
            if (!QFileInfo(input).exists()) {
                if (QFileInfo(output).exists() && !QFile::remove(output)) {
                    if (error) *error = QStringLiteral("Cannot remove an obsolete package description.");
                    return false;
                }
                continue;
            }
            if (QFileInfo(input).isSymLink() || !copyFile(input, output)) {
                if (error) *error = QStringLiteral("Cannot copy package description.");
                return false;
            }
        }
    }
    return true;
}

void LibraryAppIndex::run()
{
    static const QRegularExpression packageName(
        QStringLiteral("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$"));
    if (m_root.isEmpty() || !QDir().mkpath(m_root) || QFileInfo(m_root).isSymLink() ||
        !QFileInfo(m_root).isReadable()) {
        error = tr("Cannot read the app library.");
        return;
    }
    if (!m_sharedRoot.isEmpty() && (QFileInfo(m_sharedRoot).isSymLink() || !QDir().mkpath(m_sharedRoot))) {
        error = tr("Cannot create the company shared app library.");
        return;
    }
    const QFileInfoList directories = QDir(m_root).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name);
    if (directories.size() > 4096) {
        error = tr("The app library is too large to list.");
        return;
    }
    QString list = QStringLiteral("MEGLER_INSTALL_STATUS_V1\n");
    for (const QFileInfo &directory : directories) {
        const QString package = directory.fileName();
        if (package.size() > 159 || !packageName.match(package).hasMatch()) continue;
        const QFileInfo active(QDir(directory.filePath()).filePath(QStringLiteral("active")));
        if (!active.exists() && !active.isSymLink()) continue;
        const QString path = QDir(directory.filePath()).filePath(QStringLiteral("active/base.apk"));
        const QFileInfo apk(path);
        mg_apk_info info = {};
        if (!active.isDir() || active.isSymLink() || !apk.isFile() || apk.isSymLink() ||
            !mg_apk_read_info(QFile::encodeName(path).constData(), &info) ||
            QString::fromUtf8(info.package) != package) {
            error = tr("Cannot inspect app %1 in the library.").arg(package);
            return;
        }
        if (!m_sharedRoot.isEmpty()) {
            const QString described = QDir(m_sharedRoot).filePath(package);
            const QString sharedApk = path;
            const QByteArray source = (QStringLiteral("description 3\n") + sharedApk + QLatin1Char('\n') +
                QString::number(apk.size()) + QLatin1Char('\n') + QString::number(info.version_code) + QLatin1Char('\n') +
                path + QLatin1Char('\n') + QString::number(apk.lastModified().toMSecsSinceEpoch()) + QLatin1Char('\n')).toUtf8();
            QFile previous(QDir(described).filePath(QStringLiteral("source.txt")));
            const bool current = previous.open(QIODevice::ReadOnly) && previous.readAll() == source &&
                QFileInfo(sharedApk).isFile() && QFileInfo(QDir(described).filePath(QStringLiteral("activities.json"))).isFile();
            if (QFileInfo(m_sharedRoot).isSymLink() || QFileInfo(described).isSymLink() || !QDir().mkpath(described) ||
                    (!current && (!megler_apk_describe_activities(QFile::encodeName(path).constData(),
                         QDir(QFileInfo(path).absolutePath()).exists(QStringLiteral("splits"))
                             ? QFile::encodeName(QDir(QFileInfo(path).absolutePath()).filePath(QStringLiteral("splits"))).constData() : nullptr,
                         QFile::encodeName(described).constData()) ||
                     !writeFile(QDir(described).filePath(QStringLiteral("source.txt")), source)))) {
                error = tr("Cannot publish the shared APK and components of %1.").arg(package);
                return;
            }
            const QString duplicate = QDir(described).filePath(QStringLiteral("base.apk"));
            if (QFileInfo(duplicate).isSymLink() || (QFileInfo(duplicate).exists() && !QFile::remove(duplicate))) {
                error = tr("Cannot remove the obsolete APK copy for %1.").arg(package);
                return;
            }
        }
        QString label = QString::fromUtf8(info.label);
        QString version = QString::fromUtf8(info.version_name);
        QString activity = QString::fromUtf8(info.activity);
        if (label.contains(QLatin1Char('\n')) || label.contains(QLatin1Char('\r')) || label.contains(QLatin1Char('\t')))
            label = package;
        if (version.contains(QLatin1Char('\n')) || version.contains(QLatin1Char('\r')) || version.contains(QLatin1Char('\t')))
            version.clear();
        if (activity.contains(QLatin1Char('\n')) || activity.contains(QLatin1Char('\r')) || activity.contains(QLatin1Char('\t')))
            activity.clear();
        list += package + QLatin1Char('\t') + activity + QLatin1Char('\t') + label + QLatin1Char('\t') +
                version + QLatin1Char('\t') + QString::number(static_cast<quint32>(info.version_code)) + QLatin1Char('\n');
        if (list.size() > 1024 * 1024) {
            error = tr("The app library is too large to list.");
            return;
        }
    }
    if (!m_sharedRoot.isEmpty() && !writeFile(QDir(m_sharedRoot).filePath(QStringLiteral("apps.txt")), list.toUtf8())) {
        error = tr("Cannot publish the shared app list.");
        return;
    }
    contents = list;
}
