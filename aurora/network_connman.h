#ifndef AURORA_NETWORK_CONNMAN_H
#define AURORA_NETWORK_CONNMAN_H

#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QList>
#include <QStringList>
#include <QVariantMap>

struct ConnmanService {
    QDBusObjectPath path;
    QVariantMap properties;
};
typedef QList<ConnmanService> ConnmanServices;
Q_DECLARE_METATYPE(ConnmanService)
Q_DECLARE_METATYPE(ConnmanServices)

inline QDBusArgument &operator<<(QDBusArgument &argument, const ConnmanService &service)
{
    argument.beginStructure();
    argument << service.path << service.properties;
    argument.endStructure();
    return argument;
}

inline const QDBusArgument &operator>>(const QDBusArgument &argument, ConnmanService &service)
{
    argument.beginStructure();
    argument >> service.path >> service.properties;
    argument.endStructure();
    return argument;
}

struct ConnmanRoute {
    bool valid = false;
    bool online = false;
    bool favorite = false;
    QVariant metered;
    QVariant roaming;
    QString type;
    QString interfaceName;
    QStringList dnsServers;
};

inline ConnmanRoute connmanRoute(const ConnmanServices &services)
{
    ConnmanRoute route;
    for (const ConnmanService &service : services) {
        const QString state = service.properties.value(QStringLiteral("State")).toString();
        if (state != QLatin1String("ready") && state != QLatin1String("online"))
            continue;
        if (route.valid)
            return ConnmanRoute();
        route.valid = true;
        route.online = state == QLatin1String("online");
        route.favorite = service.properties.value(QStringLiteral("Favorite")).toBool();
        route.metered = service.properties.value(QStringLiteral("Metered"));
        route.roaming = service.properties.value(QStringLiteral("Roaming"));
        route.type = service.properties.value(QStringLiteral("Type")).toString();
        const QVariantMap ethernet = qdbus_cast<QVariantMap>(service.properties.value(QStringLiteral("Ethernet")));
        route.interfaceName = ethernet.value(QStringLiteral("Interface")).toString();
        route.dnsServers = service.properties.value(QStringLiteral("Nameservers")).toStringList();
    }
    return route;
}

#endif
