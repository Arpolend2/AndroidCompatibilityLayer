#include "network_host.h"
#include "network_default_route.h"
#include "network_snapshot.h"

#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QFile>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QThread>
#include <cstring>

namespace {
int transport(QNetworkConfiguration::BearerType bearer)
{
    switch (bearer) {
    case QNetworkConfiguration::BearerWLAN: return ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI;
    case QNetworkConfiguration::BearerEthernet: return ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_ETHERNET;
    case QNetworkConfiguration::BearerBluetooth: return ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_BLUETOOTH;
    case QNetworkConfiguration::Bearer2G:
    case QNetworkConfiguration::BearerCDMA2000:
    case QNetworkConfiguration::BearerWCDMA:
    case QNetworkConfiguration::BearerHSPA:
    case QNetworkConfiguration::BearerEVDO:
    case QNetworkConfiguration::BearerLTE:
    case QNetworkConfiguration::Bearer3G:
    case QNetworkConfiguration::Bearer4G: return ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_CELLULAR;
    default: return 0;
    }
}

int connmanTransport(const QString &type)
{
    if (type == QLatin1String("wifi")) return ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_WIFI;
    if (type == QLatin1String("cellular")) return ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_CELLULAR;
    if (type == QLatin1String("ethernet")) return ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_ETHERNET;
    if (type == QLatin1String("bluetooth")) return ANDROID_COMPATIBILITY_LAYER_NETWORK_TRANSPORT_BLUETOOTH;
    return 0;
}

QByteArray defaultGateway(const QString &iface, bool ipv6)
{
    QFile file(ipv6 ? QStringLiteral("/proc/net/ipv6_route") : QStringLiteral("/proc/net/route"));
    if (!file.open(QIODevice::ReadOnly)) return QByteArray();
    return auroraDefaultGateway(file.readAll(), iface.toLocal8Bit(), ipv6);
}
}

AuroraNetworkHost::AuroraNetworkHost(QObject *parent)
    : QObject(parent)
{
    qDBusRegisterMetaType<ConnmanService>();
    qDBusRegisterMetaType<ConnmanServices>();
    connect(&m_manager, &QNetworkConfigurationManager::onlineStateChanged,
            this, [this](bool) { invalidateRoute(); });
    connect(&m_manager, &QNetworkConfigurationManager::configurationAdded,
            this, [this](const QNetworkConfiguration &) { invalidateRoute(); });
    connect(&m_manager, &QNetworkConfigurationManager::configurationRemoved,
            this, [this](const QNetworkConfiguration &) { invalidateRoute(); });
    connect(&m_manager, &QNetworkConfigurationManager::configurationChanged,
            this, [this](const QNetworkConfiguration &) { invalidateRoute(); });
    connect(&m_routeTimer, &QTimer::timeout, this, [this]() { requestRoute(); });
    m_routeTimer.start(2000);
    refresh();
    requestRoute();
}

AuroraNetworkHost::~AuroraNetworkHost() { shutdown(); }

void AuroraNetworkHost::shutdown()
{
    Q_ASSERT(QThread::currentThread() == thread());
    if (m_stopped) return;
    m_stopped = true;
    m_routeTimer.stop();
    android_compatibility_layer_network_publish(ANDROID_COMPATIBILITY_LAYER_NETWORK_UNKNOWN);
}

void AuroraNetworkHost::invalidateRoute()
{
    if (m_stopped) return;
    ++m_routeGeneration;
    m_route = ConnmanRoute();
    refresh();
    requestRoute();
}

void AuroraNetworkHost::requestRoute()
{
    if (m_stopped || m_routeRequestPending) return;
    m_routeRequestPending = true;
    const unsigned int generation = m_routeGeneration;
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("net.connman"), QStringLiteral("/"),
        QStringLiteral("net.connman.Manager"), QStringLiteral("GetServices"));
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(message, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, generation](QDBusPendingCallWatcher *call) {
        QDBusPendingReply<ConnmanServices> reply = *call;
        call->deleteLater();
        m_routeRequestPending = false;
        if (m_stopped) return;
        if (generation != m_routeGeneration) {
            requestRoute();
            return;
        }
        if (reply.isError()) {
            const QString error = reply.error().name();
            if (m_routeError != error)
                qWarning() << "AndroidCompatibilityLayer network: ConnMan GetServices failed:" << error;
            m_routeError = error;
            m_route = ConnmanRoute();
        } else {
            if (!m_routeError.isEmpty())
                qInfo() << "AndroidCompatibilityLayer network: ConnMan GetServices recovered";
            m_routeError.clear();
            m_route = connmanRoute(reply.value());
        }
        refresh();
    });
}

void AuroraNetworkHost::refresh()
{
    if (m_stopped) return;
    const QList<QNetworkConfiguration> configs = m_manager.allConfigurations();
    int active = 0;
    int activeTransport = 0;
    bool known = false;
    for (const QNetworkConfiguration &config : configs) {
        if (!config.isValid() || config.type() != QNetworkConfiguration::InternetAccessPoint) continue;
        known = true;
        if ((config.state() & QNetworkConfiguration::Active) != QNetworkConfiguration::Active) continue;
        ++active;
        activeTransport = transport(config.bearerType());
    }
    const bool online = m_manager.isOnline();
    const int snapshot = auroraNetworkCapabilities(
        auroraNetworkSnapshot(known, active, activeTransport, online),
        m_route.valid, m_route.valid, connmanTransport(m_route.type),
        m_route.online, m_route.favorite,
        m_route.metered.type() == QVariant::Bool ? int(m_route.metered.toBool()) : -1,
        m_route.roaming.type() == QVariant::Bool ? int(m_route.roaming.toBool()) : -1);
    if (snapshot != m_lastSnapshot) {
        qInfo() << "AndroidCompatibilityLayer network: snapshot" << snapshot << "active configurations" << active
                << "online probe" << online << "ConnMan unique connected route valid" << m_route.valid;
        m_lastSnapshot = snapshot;
    }
    android_compatibility_layer_link link{};
    if (active == 1 && activeTransport && m_route.valid && connmanTransport(m_route.type) == activeTransport
            && !m_route.interfaceName.isEmpty()) {
        const QNetworkInterface iface = QNetworkInterface::interfaceFromName(m_route.interfaceName);
        if (iface.isValid() && iface.index() > 0 && iface.flags().testFlag(QNetworkInterface::IsUp)) {
            link.interface_index = static_cast<unsigned int>(iface.index());
            const QByteArray gateway4 = defaultGateway(iface.name(), false);
            const QByteArray gateway6 = defaultGateway(iface.name(), true);
            link.has_default_ipv4 = gateway4.size() == static_cast<int>(sizeof(link.gateway4));
            link.has_default_ipv6 = gateway6.size() == static_cast<int>(sizeof(link.gateway6));
            if (link.has_default_ipv4) std::memcpy(link.gateway4, gateway4.constData(), sizeof(link.gateway4));
            if (link.has_default_ipv6) std::memcpy(link.gateway6, gateway6.constData(), sizeof(link.gateway6));
            for (const QString &server : m_route.dnsServers) {
                if (link.dns_server_count >= 8) break;
                QHostAddress address;
                if (!address.setAddress(server)) continue;
                const QByteArray text = address.toString().toUtf8();
                if (text.isEmpty() || text.size() >= static_cast<int>(sizeof(link.dns_servers[0]))) continue;
                char *destination = link.dns_servers[link.dns_server_count++];
                std::memcpy(destination, text.constData(), static_cast<size_t>(text.size()));
                destination[text.size()] = '\0';
            }
        }
    }
    android_compatibility_layer_network_publish_link(snapshot, link.interface_index ? &link : nullptr);
}
