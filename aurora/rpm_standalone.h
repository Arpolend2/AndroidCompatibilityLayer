#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_RPM_STANDALONE_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_RPM_STANDALONE_H

#include <QByteArray>
#include <QImage>
#include <QString>
#include <functional>

namespace RpmStandalone {

QString appIdForPackage(const QString &package);
QByteArray cacheFingerprint(const QString &package, const QString &label, const QImage &icon,
                            const QString &storeRoot, const QString &runtimeRoot,
                            const QString &qmlRoot, const QString &executable,
                            const QString &webViewExecutable, bool fileDiagnostics,
                            const QString &managerVersion);
QString cachedRpm(const QString &directory, const QByteArray &fingerprint);
bool saveCache(const QString &directory, const QString &rpm, const QByteArray &fingerprint);
bool reuseOrGenerate(const std::function<QString()> &lookup,
                     const std::function<bool(QString *)> &generate,
                     QString *output, bool *cacheHit);

// `executable` is the CEF-free launcher payload. Apps whose code uses android.webkit.WebView (scanned once here)
// instead get `webViewExecutable`, the manager's own CEF-linked binary, which starts the system WebView engine.
bool createUnsigned(const QString &package, const QString &label, const QImage &icon,
                    const QString &storeRoot, const QString &runtimeRoot,
                    const QString &qmlRoot, const QString &executable, const QString &webViewExecutable,
                    const QString &outputDirectory, QString *output, QString *error,
                    bool fileDiagnostics = false);

// The snapshot must be a sealed, single-APK file descriptor in this process and stay open until return.
bool createUnsignedFromSnapshot(const QString &package, const QString &label, const QImage &icon,
                                const QString &storeRoot, const QString &runtimeRoot,
                                const QString &qmlRoot, const QString &executable, const QString &webViewExecutable,
                                const QString &snapshot, const QString &outputDirectory,
                                QString *output, QString *error, bool fileDiagnostics = false,
                                const QString &splitDirectory = QString());

}

#endif
