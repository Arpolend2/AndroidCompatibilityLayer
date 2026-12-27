#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_GOOGLE_SERVICES_RUNTIME_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_GOOGLE_SERVICES_RUNTIME_H

#include "../core/include/megler.h"
#include "../core/src/apk/mg_apk.h"
#include "shared_microg_module.h"
#include "google_services_provider.h"

#include <QByteArray>
#include <QDir>
#include <QFileInfo>
#include <QSettings>
#include <QString>

class GoogleServicesRuntime
{
public:
    explicit GoogleServicesRuntime(const QString &androidRoot, const QString &sharedRoot = QString())
        : m_androidRoot(androidRoot), m_sharedRoot(sharedRoot) {}

    // Call after megler_init(); the returned paths remain alive for this object's lifetime.
    bool apply(megler_run_config &run, QString *error = nullptr, bool *notInstalled = nullptr)
    {
        run.gms_apk_path = nullptr;
        run.vending_apk_path = nullptr;
        run.gms_splits_dir = nullptr;
        run.gsf_apk_path = nullptr;
        run.gms_package = nullptr;
        m_gmsApk.clear();
        m_vendingApk.clear();
        m_gmsPackage.clear();
        if (error) error->clear();
        if (notInstalled) *notInstalled = false;

        QSettings settings;
        QString provider, gmsPath;
        if (!GoogleServicesProvider::read(settings, &provider, error, m_sharedRoot, &gmsPath)) return false;
        if (provider == QLatin1String("none") || gmsPath.isEmpty()) {
            if (notInstalled) *notInstalled = true;
            return fail(error, QStringLiteral("microG is not installed; select a trusted microG APK."));
        }
        QString gmsPackage;
        bool isMicroG = false;
        if (!servicePackage(gmsPath, &gmsPackage, &isMicroG, error)) return false;

        if (!isMicroG || !(gmsPackage == QStringLiteral("com.google.android.gms") ||
                           gmsPackage.endsWith(QStringLiteral(".android.gms")))) {
            return fail(error, QStringLiteral("The selected APK is not a supported microG services package."));
        }

        if (!applyCompanion(run, error)) return false;
        m_gmsApk = gmsPath.toUtf8();
        if (gmsPackage != QStringLiteral("com.google.android.gms"))
            m_gmsPackage = gmsPackage.toUtf8();
        run.gms_apk_path = m_gmsApk.constData();
        run.gms_package = m_gmsPackage.isEmpty() ? nullptr : m_gmsPackage.constData();

        return true;
    }

    bool applySharedModule(megler_run_config &run, const QString &path, QString *error = nullptr)
    {
        run.gms_apk_path = nullptr;
        run.vending_apk_path = nullptr;
        run.gms_splits_dir = nullptr;
        run.gms_package = nullptr;
        m_gmsApk.clear();
        m_vendingApk.clear();
        m_gmsPackage.clear();
        if (error) error->clear();
        const QFileInfo file(path);
        QString package;
        bool isMicroG = false;
        if (!file.isAbsolute() || file.isSymLink() ||
            !servicePackage(path, &package, &isMicroG, error))
            return fail(error, error && !error->isEmpty() ? *error :
                        QStringLiteral("The shared microG module APK is unavailable."));
        if (!isMicroG || package != QLatin1String("com.google.android.gms"))
            return fail(error, QStringLiteral("The shared module APK is not standalone microG."));
        if (!applyCompanion(run, error)) return false;
        m_gmsApk = path.toUtf8();
        run.gms_apk_path = m_gmsApk.constData();
        return true;
    }

private:
    static bool fail(QString *error, const QString &message)
    {
        if (error) *error = message;
        return false;
    }

    static bool servicePackage(const QString &path, QString *package, bool *microG, QString *error)
    {
        const QFileInfo file(path);
        if (path.isEmpty() || !file.isFile() || !file.isReadable())
            return fail(error, QStringLiteral("A selected Google services APK is missing or unreadable."));

        const QByteArray pathBytes = path.toUtf8();
        mg_apk_info info = {};
        if (!mg_apk_read_info(pathBytes.constData(), &info)) {
            const QString detail = QString::fromUtf8(info.error);
            mg_apk_info_free(&info);
            return fail(error, detail.isEmpty() ? QStringLiteral("Could not inspect a selected Google services APK.")
                                                : QStringLiteral("Could not inspect a selected Google services APK: %1").arg(detail));
        }
        if (info.split[0] || info.config_for_split[0] || info.feature_split ||
            info.split_required || info.required_split_types[0]) {
            mg_apk_info_free(&info);
            return fail(error, QStringLiteral("Split microG APKs are not supported."));
        }

        *package = QString::fromUtf8(info.package);
        *microG = mg_apk_gms_name(info.package) && mg_apk_is_microg(pathBytes.constData());
        mg_apk_info_free(&info);
        return true;
    }

    bool applyCompanion(megler_run_config &run, QString *error)
    {
        QString path = SharedMicrogModule::path(m_sharedRoot, SharedMicrogModule::Module::Companion);
        if (path.isEmpty() || (!QFileInfo::exists(path) && !QFileInfo(path).isSymLink())) {
            path = QDir(m_androidRoot).filePath(QStringLiteral("services/Companion.apk"));
            if (!QFileInfo::exists(path) && !QFileInfo(path).isSymLink()) return true;
        }
        if (!companionPackage(path, error)) return false;
        m_vendingApk = path.toUtf8();
        run.vending_apk_path = m_vendingApk.constData();
        return true;
    }

public:
    enum class SelectedApk { Invalid, Microg, Companion };

    static SelectedApk selectedApk(const QString &path, QString *error)
    {
        if (error) error->clear();
        if (companionPackage(path, nullptr))
            return SelectedApk::Companion;
        QString package;
        bool isMicroG = false;
        QString detail;
        if (servicePackage(path, &package, &isMicroG, &detail) && isMicroG &&
            package == QLatin1String("com.google.android.gms"))
            return SelectedApk::Microg;
        if (error) *error = detail.isEmpty()
            ? QStringLiteral("The selected APK is not a supported microG or Companion package.")
            : detail;
        return SelectedApk::Invalid;
    }

    static bool companionPackage(const QString &path, QString *error)
    {
        const QFileInfo file(path);
        if (!file.isAbsolute() || file.isSymLink() || !file.isFile() || !file.isReadable())
            return fail(error, QStringLiteral("The selected microG Companion APK is missing or unreadable."));
        if (file.size() > 512LL * 1024 * 1024)
            return fail(error, QStringLiteral("The selected microG Companion APK is too large."));

        const QByteArray pathBytes = path.toUtf8();
        mg_apk_info info = {};
        if (!mg_apk_read_info(pathBytes.constData(), &info)) {
            const QString detail = QString::fromUtf8(info.error);
            mg_apk_info_free(&info);
            return fail(error, detail.isEmpty() ? QStringLiteral("Could not inspect the microG Companion APK.")
                                                : QStringLiteral("Could not inspect the microG Companion APK: %1").arg(detail));
        }
        const bool valid = QString::fromUtf8(info.package) == QLatin1String("com.android.vending") &&
            !info.split[0] && !info.config_for_split[0] && !info.feature_split &&
            !info.split_required && !info.required_split_types[0];
        mg_apk_info_free(&info);
        return valid || fail(error, QStringLiteral("The selected APK is not a standalone microG Companion package."));
    }

private:
    QString m_androidRoot, m_sharedRoot;
    QByteArray m_gmsApk;
    QByteArray m_vendingApk;
    QByteArray m_gmsPackage;
};

#endif
