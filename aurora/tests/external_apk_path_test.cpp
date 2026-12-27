#include "../external_apk_path.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cstdio>

static QStringList messages;

static void captureMessage(QtMsgType, const QMessageLogContext &, const QString &message)
{
    messages.append(message);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    struct Case { const char *input; const char *expected; };
    const Case cases[] = {
        {"/home/user/Downloads/My app.apk", "/home/user/Downloads/My app.apk"},
        {"file:///home/user/Downloads/My%20app.APK", "/home/user/Downloads/My app.APK"},
        {"file:///home/user/Downloads/My app.APK", "/home/user/Downloads/My app.APK"},
        {"file:///home/user/Downloads/\xd1\x84\xd0\xb0\xd0\xb9\xd0\xbb.apk",
         "/home/user/Downloads/\xd1\x84\xd0\xb0\xd0\xb9\xd0\xbb.apk"},
        {"file:///home/user/Downloads/%D1%84%D0%B0%D0%B9%D0%BB.apk", "/home/user/Downloads/\xd1\x84\xd0\xb0\xd0\xb9\xd0\xbb.apk"},
        {"https://example.com/app.apk", nullptr},
        {"file://otherhost/home/user/app.apk", nullptr},
        {"file:///home/user/app.apk?query", nullptr},
        {"file:///home/user/app.apk#fragment", nullptr},
        {"file:///home/user/%00evil.apk", nullptr},
        {"file:///home/user/%2e%2e/app.apk", nullptr},
        {"file:///home/user/%GG.apk", nullptr},
        {"/home/user/app.xapk", nullptr},
        {"relative.apk", nullptr},
        {"//otherhost/app.apk", nullptr},
        {"/app.apk", nullptr},
    };
    for (const Case &test : cases) {
        QString path, error;
        const bool ok = externalApkPath(QString::fromUtf8(test.input), &path, &error);
        if (ok != (test.expected != nullptr) ||
            (ok && path != QString::fromUtf8(test.expected)) || (!ok && error.isEmpty())) {
            std::fprintf(stderr, "Unexpected result for %s\n", test.input);
            return 1;
        }
        for (const char *name : {"file:///home/user/My%20app.XAPK", "/home/user/app.apks"}) {
            QString path, error;
            if (!externalApkPath(QString::fromUtf8(name), &path, &error, true) || path.isEmpty()) return 1;
        }
        for (const char *name : {"file://otherhost/home/app.xapk", "/home/user/../app.apks",
                                 "/home/user/app.apkm", "https://example.com/app.xapk"}) {
            QString path, error;
            if (externalApkPath(QString::fromUtf8(name), &path, &error, true) || error.isEmpty()) return 1;
        }
    }
    const QtMessageHandler previous = qInstallMessageHandler(captureMessage);
    QString path, error;
    externalApkPath(QStringLiteral("content://private.example/secret.apk"), &path, &error);
    externalApkPath(QStringLiteral("file://remote/private/secret.apk"), &path, &error);
    externalApkPath(QStringLiteral("/private/../secret.apk"), &path, &error);
    externalApkPath(QStringLiteral("file:///private/secret%GG.apk"), &path, &error);
    qInstallMessageHandler(previous);
    const QString output = messages.join(QLatin1Char('\n'));
    if (!output.contains(QStringLiteral("reason=content-uri")) ||
        !output.contains(QStringLiteral("reason=file-url-has-host")) ||
        !output.contains(QStringLiteral("reason=unclean-path")) ||
        !output.contains(QStringLiteral("malformed shape=file-uri whitespace=0 invalid-escape=1 non-ascii=0")) ||
        output.contains(QStringLiteral("secret")) || output.contains(QStringLiteral("private"))) return 1;
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    const QString prefix = QStringLiteral(
        "/storage/emulated/0/Android/data/ru.androidcompatibilitylayer.storehelper/files/native-store/output/");
    const QString name = QStringLiteral("a08ed80e-d4ab-47d9-bba3-8af170f95458.apks");
    const QString host = QDir(directory.path()).filePath(name);
    QFile archive(host);
    if (!archive.open(QIODevice::WriteOnly) || archive.write("bundle") != 6) return 1;
    archive.close();
    if (!nativeStoreHelperArchivePath(prefix + name, QStringLiteral("apks"), directory.path(), &path) ||
        path != host) return 1;
    const QString xapkName = QStringLiteral("a08ed80e-d4ab-47d9-bba3-8af170f95458.xapk");
    QFile xapk(QDir(directory.path()).filePath(xapkName));
    if (!xapk.open(QIODevice::WriteOnly) || xapk.write("bundle") != 6) return 1;
    xapk.close();
    if (!nativeStoreHelperArchivePath(prefix + xapkName, QStringLiteral("xapk"), directory.path(), &path) ||
        path != xapk.fileName()) return 1;
    for (const QString &invalid : {prefix + QStringLiteral("../") + name,
                                   prefix + QStringLiteral("nested/") + name,
                                   QStringLiteral("/tmp/") + name,
                                   prefix + QStringLiteral("not-a-uuid.apks")}) {
        if (nativeStoreHelperArchivePath(invalid, QStringLiteral("apks"), directory.path(), &path) ||
            !path.isEmpty()) return 1;
    }
    if (nativeStoreHelperArchivePath(prefix + name, QStringLiteral("xapk"), directory.path(), &path)) return 1;
    if (nativeStoreHelperArchivePath(prefix + name, QStringLiteral("apks"), directory.path(), nullptr)) return 1;
    const QString linkName = QStringLiteral("12345678-1234-1234-1234-123456789abc.apks");
    if (!QFile::link(host, QDir(directory.path()).filePath(linkName)) ||
        nativeStoreHelperArchivePath(prefix + linkName, QStringLiteral("apks"), directory.path(), &path)) return 1;
    const QString requestId = QStringLiteral("a08ed80e-d4ab-47d9-bba3-8af170f95458");
    QFile partial(QDir(directory.path()).filePath(requestId + QStringLiteral(".apks.part")));
    if (!partial.open(QIODevice::WriteOnly) || partial.write("partial") != 7) return 1;
    partial.close();
    if (removeNativeStoreDownloadFiles(directory.path(), QStringLiteral("../invalid")) ||
        !QFile::exists(host) ||
        !removeNativeStoreDownloadFiles(directory.path(), requestId) ||
        QFile::exists(host) || QFile::exists(partial.fileName()) || QFile::exists(xapk.fileName()) ||
        !QFileInfo(QDir(directory.path()).filePath(linkName)).isSymLink()) return 1;
    if (removeNativeStoreDownloadFiles(directory.path(), linkName.left(36)) ||
        !QFileInfo(QDir(directory.path()).filePath(linkName)).isSymLink()) return 1;
    std::puts("External APK path validation OK");
    return 0;
}
