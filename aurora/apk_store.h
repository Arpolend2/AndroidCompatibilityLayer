#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_APK_STORE_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_APK_STORE_H

#include <QString>
#include <QVariantList>

class ApkStore
{
public:
    explicit ApkStore(const QString &root);
    bool install(const QString &source, QString *message, QString *installedPackage = nullptr);
    bool addSplits(const QString &package, quint32 version, const QString &incoming, QString *error) const;
    bool remove(const QString &package, QString *message);
    bool recordLaunch(const QString &package, QString *message);
    bool permissions(const QString &package, QVariantList *names, QVariantList *maxSdk, QString *error) const;
    static bool permissionsFromApk(const QString &package, const QString &apk, QVariantList *names,
                                   QVariantList *maxSdk, QString *error,
                                   const QString &splitDirectory = QString());
    QVariantList apps(const QString &onlyPackage = QString()) const;
    QString apkPath(const QString &package) const;
    QString appPath(const QString &package) const;
    QString dataPath(const QString &package) const;
    QString lockPath(const QString &package) const;
    static bool prepareSharedStore(const QString &sharedRoot, QString *error);
    static bool validSplitDirectory(const QString &path, QString *error);
    static bool validSplitName(const QString &name);

private:
    QString m_root;
};

#endif
