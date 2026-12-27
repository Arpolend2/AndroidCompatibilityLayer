#ifndef ANDROID_COMPATIBILITY_LAYER_PLAY_STORE_UPDATES_H
#define ANDROID_COMPATIBILITY_LAYER_PLAY_STORE_UPDATES_H

#include "standalone_install_status.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QVariantMap>

namespace PlayStoreUpdates {

inline bool allUnchecked(int total, int unchecked)
{
    return total > 0 && unchecked >= total;
}

inline bool allCurrent(int total, int unchecked, const QVariantMap &updates)
{
    return total > 0 && unchecked == 0 && updates.isEmpty();
}

template <typename Query>
QVariantMap installedVersions(const QVariantList &apps, Query query, int *unavailable,
                              const QVariantMap *requested = nullptr)
{
    QVariantMap versions;
    *unavailable = 0;
    for (const QVariant &entry : apps) {
        const QVariantMap app = entry.toMap();
        const QString package = app.value(QStringLiteral("package")).toString();
        if (package.isEmpty() || (requested && !requested->contains(package))) continue;
        const auto state = query(package);
        if (state == StandaloneInstallStatus::State::Unknown) {
            ++*unavailable;
        } else if (state == StandaloneInstallStatus::State::Installed) {
            versions.insert(package, app.value(QStringLiteral("versionCode")).toLongLong());
        }
    }
    return versions;
}

inline bool compare(const QVariantMap &requested, const QVariantMap &current,
                    const QJsonArray &response, QVariantMap *updates, int *unchecked)
{
    QVariantMap found;
    QSet<QString> seen;
    int failures = 0;
    for (const QJsonValue &value : response) {
        const QJsonObject item = value.toObject();
        const QString package = item.value(QStringLiteral("packageName")).toString();
        if (!requested.contains(package) || seen.contains(package) ||
            requested.value(package).toLongLong() <= 0)
            return false;
        seen.insert(package);
        bool valid = false;
        const qint64 latest = item.value(QStringLiteral("versionCode")).toString().toLongLong(&valid);
        const qint64 original = requested.value(package).toLongLong();
        if (!valid || latest <= 0 || !current.contains(package) ||
            current.value(package).toLongLong() != original) {
            ++failures;
        } else if (latest > original) {
            found.insert(package, latest);
        }
    }
    for (auto it = requested.constBegin(); it != requested.constEnd(); ++it) {
        if (it.value().toLongLong() <= 0 || !seen.contains(it.key())) ++failures;
    }
    *updates = found;
    *unchecked = failures;
    return true;
}

}
#endif
