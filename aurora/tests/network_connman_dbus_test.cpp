#include "../network_connman.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QEventLoop>
#include <QTimer>
#include <cassert>

class ConnmanTestService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "net.connman.Manager")
public slots:
    ConnmanServices GetServices() const
    {
        ConnmanService service;
        service.path = QDBusObjectPath(QStringLiteral("/service/test"));
        service.properties.insert(QStringLiteral("State"), QStringLiteral("online"));
        service.properties.insert(QStringLiteral("Type"), QStringLiteral("wifi"));
        service.properties.insert(QStringLiteral("Favorite"), true);
        service.properties.insert(QStringLiteral("Metered"), true);
        service.properties.insert(QStringLiteral("Roaming"), false);
        service.properties.insert(QStringLiteral("Nameservers"),
                                  QStringList{QStringLiteral("192.0.2.53"), QStringLiteral("2001:4860:4860::8888")});
        service.properties.insert(QStringLiteral("Ethernet"),
                                  QVariantMap{{QStringLiteral("Interface"), QStringLiteral("wlp1s0")}});
        return ConnmanServices() << service;
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<ConnmanService>();
    qDBusRegisterMetaType<ConnmanServices>();
    QDBusConnection bus = QDBusConnection::sessionBus();
    assert(bus.isConnected());
    const bool registeredService = bus.registerService(QStringLiteral("ru.androidcompatibilitylayer.NetworkTest"));
    assert(registeredService);
    ConnmanTestService service;
    const bool registeredObject = bus.registerObject(QStringLiteral("/"), &service, QDBusConnection::ExportAllSlots);
    assert(registeredObject);
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("ru.androidcompatibilitylayer.NetworkTest"), QStringLiteral("/"),
        QStringLiteral("net.connman.Manager"), QStringLiteral("GetServices"));
    QDBusPendingCallWatcher watcher(bus.asyncCall(message, 3000));
    QEventLoop loop;
    QObject::connect(&watcher, &QDBusPendingCallWatcher::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(4000, &loop, &QEventLoop::quit);
    if (!watcher.isFinished()) loop.exec();
    assert(watcher.isFinished());
    QDBusPendingReply<ConnmanServices> reply = watcher;
    assert(!reply.isError());
    assert(reply.value().size() == 1);
    const ConnmanRoute route = connmanRoute(reply.value());
    assert(route.valid && route.online && route.favorite && route.type == QLatin1String("wifi"));
    assert(route.metered.type() == QVariant::Bool && route.metered.toBool());
    assert(route.roaming.type() == QVariant::Bool && !route.roaming.toBool());
    assert(route.interfaceName == QLatin1String("wlp1s0"));
    assert(route.dnsServers == (QStringList() << QStringLiteral("192.0.2.53")
                                               << QStringLiteral("2001:4860:4860::8888")));
}

#include "network_connman_dbus_test.moc"
