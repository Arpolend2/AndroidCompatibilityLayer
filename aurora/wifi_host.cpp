#include "wifi_host.h"
#include "network_connman.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusVariant>
#include <QDateTime>
#include <QDebug>
#include <QMutex>
#include <QStringList>
#include <cstring>

namespace {

const char connmanService[] = "net.connman";
const char wifiTechnology[] = "/net/connman/technology/wifi";
const int scanTimeoutMs = 15000;
const int joinTimeoutMs = 30000;

QVariant plain(QVariant value)
{
    while (value.userType() == qMetaTypeId<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    return value;
}

void registerTypes()
{
    static QMutex lock;
    static bool registered = false;
    QMutexLocker hold(&lock);
    if (registered) return;
    qDBusRegisterMetaType<ConnmanService>();
    qDBusRegisterMetaType<ConnmanServices>();
    registered = true;
}

QDBusMessage call(const QString &path, const QString &interface, const QString &method, const QVariantList &args = QVariantList(),
                  int timeoutMs = 5000)
{
    QDBusMessage message = QDBusMessage::createMethodCall(QString::fromLatin1(connmanService), path, interface, method);
    message.setArguments(args);
    return QDBusConnection::systemBus().call(message, QDBus::Block, timeoutMs);
}

bool failed(const QDBusMessage &reply) { return reply.type() == QDBusMessage::ErrorMessage; }

bool deniedError(const QString &name)
{
    return name == QLatin1String("org.freedesktop.DBus.Error.AccessDenied") || name.endsWith(QLatin1String(".PermissionDenied"));
}

void sayOnce(const QString &key, const QString &what)
{
    static QMutex lock;
    static QStringList said;
    QMutexLocker hold(&lock);
    if (said.contains(key)) return;
    said << key;
    qInfo().noquote() << "ACL wifi:" << what;
}

ConnmanServices services(bool *ok)
{
    registerTypes();
    QDBusMessage message = QDBusMessage::createMethodCall(QString::fromLatin1(connmanService), QStringLiteral("/"),
                                                          QStringLiteral("net.connman.Manager"), QStringLiteral("GetServices"));
    QDBusReply<ConnmanServices> reply = QDBusConnection::systemBus().call(message, QDBus::Block, 5000);
    *ok = reply.isValid();
    if (!reply.isValid()) {
        sayOnce(QStringLiteral("services"), QStringLiteral("ConnMan GetServices failed: %1").arg(reply.error().name()));
        return ConnmanServices();
    }
    return reply.value();
}

int strengthToDbm(int strength)
{
    /* ConnMan's strength is the RSSI plus 120, at most 100. */
    if (strength <= 0) return -120;
    return strength - 120;
}

int security(const QVariantMap &properties)
{
    const QStringList kinds = plain(properties.value(QStringLiteral("Security"))).toStringList();
    const QString mode = plain(properties.value(QStringLiteral("EncryptionMode"))).toString();
    int cipher = MEGLER_WIFI_CIPHER_UNKNOWN;
    if (mode == QLatin1String("aes") || mode == QLatin1String("mixed")) cipher = MEGLER_WIFI_CIPHER_CCMP;
    else if (mode == QLatin1String("tkip")) cipher = MEGLER_WIFI_CIPHER_TKIP;
    else if (mode == QLatin1String("wep")) cipher = MEGLER_WIFI_CIPHER_WEP;
    else if (mode == QLatin1String("none")) cipher = MEGLER_WIFI_CIPHER_NONE;
    if (kinds.contains(QStringLiteral("sae"))) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_WPA3_SAE, cipher ? cipher : MEGLER_WIFI_CIPHER_CCMP);
    if (kinds.contains(QStringLiteral("ieee8021x"))) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_RSNA, cipher ? cipher : MEGLER_WIFI_CIPHER_CCMP);
    if (kinds.contains(QStringLiteral("psk"))) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_RSNA_PSK, cipher ? cipher : MEGLER_WIFI_CIPHER_CCMP);
    if (kinds.contains(QStringLiteral("wep"))) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_OPEN, MEGLER_WIFI_CIPHER_WEP);
    if (kinds.contains(QStringLiteral("none"))) return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_OPEN, MEGLER_WIFI_CIPHER_NONE);
    return MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_UNKNOWN, cipher);
}

bool connected(const QVariantMap &properties)
{
    const QString state = plain(properties.value(QStringLiteral("State"))).toString();
    return state == QLatin1String("ready") || state == QLatin1String("online");
}

int MEGLER_CB wifiState(void *, bool)
{
    QDBusMessage reply = call(QString::fromLatin1(wifiTechnology), QStringLiteral("net.connman.Technology"), QStringLiteral("GetProperties"));
    if (failed(reply)) {
        const QString name = reply.errorName();
        sayOnce(QStringLiteral("state ") + name, QStringLiteral("ConnMan wifi technology unavailable: %1").arg(name));
        if (deniedError(name)) return MEGLER_WIFI_DENIED;
        return MEGLER_WIFI_NONE;
    }
    if (reply.arguments().isEmpty()) return MEGLER_WIFI_NONE;
    const QVariantMap properties = qdbus_cast<QVariantMap>(reply.arguments().first());
    return plain(properties.value(QStringLiteral("Powered"))).toBool() ? MEGLER_WIFI_ON : MEGLER_WIFI_OFF;
}

int MEGLER_CB wifiScan(void *user, megler_wifi_network *out, int max, long long *timeNs)
{
    if (wifiState(user, false) != MEGLER_WIFI_ON) return -1;
    QDBusMessage scan = call(QString::fromLatin1(wifiTechnology), QStringLiteral("net.connman.Technology"), QStringLiteral("Scan"),
                             QVariantList(), scanTimeoutMs);
    if (failed(scan))
        sayOnce(QStringLiteral("scan ") + scan.errorName(), QStringLiteral("ConnMan scan failed (%1); the last services are used").arg(scan.errorName()));
    bool ok = false;
    const ConnmanServices list = services(&ok);
    if (!ok) return -1;
    *timeNs = QDateTime::currentMSecsSinceEpoch() * 1000000LL;
    int n = 0;
    for (const ConnmanService &service : list) {
        if (n >= max) break;
        if (connmanWifiNetwork(service.path.path(), service.properties, &out[n])) n++;
    }
    sayOnce(QStringLiteral("scanned"), QStringLiteral("first scan heard %1 Wi-Fi networks").arg(n));
    return n;
}

bool MEGLER_CB wifiConnection(void *, megler_wifi_network *out)
{
    bool ok = false;
    const ConnmanServices list = services(&ok);
    for (const ConnmanService &service : list)
        if (connected(service.properties) && connmanWifiNetwork(service.path.path(), service.properties, out)) return true;
    return false;
}

/* The strongest wifi service of that SSID, empty when none was heard. */
QString findService(const QByteArray &ssid)
{
    bool ok = false;
    const ConnmanServices list = services(&ok);
    QString best;
    int bestStrength = -1;
    for (const ConnmanService &service : list) {
        megler_wifi_network net;
        if (!connmanWifiNetwork(service.path.path(), service.properties, &net)) continue;
        if (QByteArray(reinterpret_cast<const char *>(net.ssid), net.ssid_size) != ssid) continue;
        const int strength = plain(service.properties.value(QStringLiteral("Strength"))).toInt();
        if (strength > bestStrength) {
            bestStrength = strength;
            best = service.path.path();
        }
    }
    return best;
}

int MEGLER_CB wifiJoin(void *user, const unsigned char *ssid, int ssidSize, const char *password)
{
    if (!ssid || ssidSize <= 0 || ssidSize > 32) return MEGLER_WIFI_JOIN_FAILED;
    const QByteArray wanted(reinterpret_cast<const char *>(ssid), ssidSize);
    QString path = findService(wanted);
    if (path.isEmpty()) {
        megler_wifi_network scratch[64];
        long long time = 0;
        wifiScan(user, scratch, 64, &time);
        path = findService(wanted);
    }
    if (path.isEmpty()) return MEGLER_WIFI_JOIN_NOT_HEARD;
    const QString service = QStringLiteral("net.connman.Service");
    if (password && *password) {
        QDBusMessage set = call(path, service, QStringLiteral("SetProperty"),
                                QVariantList() << QStringLiteral("Passphrase") << QVariant::fromValue(QDBusVariant(QString::fromUtf8(password))));
        if (failed(set)) {
            if (deniedError(set.errorName())) return MEGLER_WIFI_JOIN_DENIED;
            qInfo().noquote() << "ACL wifi: passphrase was not taken:" << set.errorName();
        }
    }
    QDBusMessage reply = call(path, service, QStringLiteral("Connect"), QVariantList(), joinTimeoutMs);
    const int result = failed(reply) ? connmanJoinResult(reply.errorName(), reply.errorMessage()) : MEGLER_WIFI_JOIN_OK;
    qInfo().noquote() << "ACL wifi: joined a network for the app:" << (result == MEGLER_WIFI_JOIN_OK ? QStringLiteral("ok") : reply.errorName());
    return result;
}

bool MEGLER_CB wifiPower(void *, bool on)
{
    QDBusMessage reply = call(QString::fromLatin1(wifiTechnology), QStringLiteral("net.connman.Technology"), QStringLiteral("SetProperty"),
                              QVariantList() << QStringLiteral("Powered") << QVariant::fromValue(QDBusVariant(on)));
    const bool done = !failed(reply) || reply.errorName().endsWith(on ? QLatin1String(".AlreadyEnabled") : QLatin1String(".AlreadyDisabled"));
    qInfo().noquote() << "ACL wifi: turned the radio" << (on ? "on" : "off") << "for the app:" << (done ? QStringLiteral("done") : reply.errorName());
    return done;
}

} // namespace

QByteArray connmanWifiSsid(const QString &path)
{
    const QString name = path.section(QLatin1Char('/'), -1);
    const QStringList parts = name.split(QLatin1Char('_'));
    if (parts.size() < 5 || parts.first() != QLatin1String("wifi") || parts.at(2) == QLatin1String("hidden")) return QByteArray();
    const QByteArray hex = parts.at(2).toLatin1();
    if (hex.size() % 2) return QByteArray();
    const QByteArray bytes = QByteArray::fromHex(hex);
    return bytes.size() == hex.size() / 2 ? bytes.left(32) : QByteArray();
}

bool connmanWifiNetwork(const QString &path, const QVariantMap &properties, megler_wifi_network *out)
{
    if (plain(properties.value(QStringLiteral("Type"))).toString() != QLatin1String("wifi")) return false;
    std::memset(out, 0, sizeof(*out));
    QByteArray ssid = connmanWifiSsid(path);
    if (ssid.isEmpty()) ssid = plain(properties.value(QStringLiteral("Name"))).toString().toUtf8().left(32);
    std::memcpy(out->ssid, ssid.constData(), size_t(ssid.size()));
    out->ssid_size = ssid.size();
    const QStringList octets = plain(properties.value(QStringLiteral("BSSID"))).toString().split(QLatin1Char(':'));
    if (octets.size() == 6) {
        unsigned long long bssid = 0;
        bool ok = true;
        for (const QString &octet : octets) {
            const unsigned value = octet.toUInt(&ok, 16);
            if (!ok || value > 0xff) {
                ok = false;
                break;
            }
            bssid = bssid << 8 | value;
        }
        if (ok) out->bssid = bssid;
    }
    out->rssi_dbm = strengthToDbm(plain(properties.value(QStringLiteral("Strength"))).toInt());
    out->frequency_mhz = plain(properties.value(QStringLiteral("Frequency"))).toInt();
    out->security = security(properties);
    out->phy = MEGLER_WIFI_PHY_UNKNOWN;
    out->adhoc = path.contains(QLatin1String("_adhoc_")) ? 1 : 0;
    return true;
}

int connmanJoinResult(const QString &errorName, const QString &errorMessage)
{
    if (errorName.endsWith(QLatin1String(".AlreadyConnected")) || errorName.endsWith(QLatin1String(".InProgress"))) return MEGLER_WIFI_JOIN_OK;
    if (deniedError(errorName)) return MEGLER_WIFI_JOIN_DENIED;
    if (errorName.endsWith(QLatin1String(".InvalidProperty")) || errorName.endsWith(QLatin1String(".PassphraseRequired")) ||
        errorMessage.contains(QLatin1String("invalid-key"), Qt::CaseInsensitive) ||
        errorMessage.contains(QLatin1String("passphrase"), Qt::CaseInsensitive))
        return MEGLER_WIFI_JOIN_BAD_PASSWORD;
    if (errorName.endsWith(QLatin1String(".OperationTimeout")) || errorName == QLatin1String("org.freedesktop.DBus.Error.NoReply") ||
        errorName == QLatin1String("org.freedesktop.DBus.Error.Timeout"))
        return MEGLER_WIFI_JOIN_TIMEOUT;
    if (errorName.endsWith(QLatin1String(".NotFound")) || errorName.endsWith(QLatin1String(".InvalidService"))) return MEGLER_WIFI_JOIN_NOT_HEARD;
    return MEGLER_WIFI_JOIN_FAILED;
}

megler_wifi_host auroraWifiHost()
{
    megler_wifi_host host;
    std::memset(&host, 0, sizeof(host));
    host.state = wifiState;
    host.scan = wifiScan;
    host.connection = wifiConnection;
    host.join = wifiJoin;
    host.power = wifiPower;
    return host;
}
