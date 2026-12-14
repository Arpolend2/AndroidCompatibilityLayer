#include "../wifi_host.h"

#include <QCoreApplication>
#include <QDBusVariant>
#include <QStringList>
#include <cstdio>
#include <cstring>

static int failures;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            failures++;                                                             \
        }                                                                           \
    } while (0)

static QVariantMap service(const char *type)
{
    QVariantMap p;
    p.insert(QStringLiteral("Type"), QString::fromLatin1(type));
    p.insert(QStringLiteral("Name"), QStringLiteral("MIWIFI_xXk6"));
    p.insert(QStringLiteral("BSSID"), QStringLiteral("72:81:75:1e:dc:5d"));
    p.insert(QStringLiteral("Strength"), QVariant::fromValue(uchar(79)));
    p.insert(QStringLiteral("Frequency"), QVariant::fromValue(ushort(5180)));
    p.insert(QStringLiteral("Security"), QStringList() << QStringLiteral("psk"));
    p.insert(QStringLiteral("EncryptionMode"), QVariant::fromValue(QDBusVariant(QStringLiteral("aes"))));
    return p;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString path = QStringLiteral("/net/connman/service/wifi_5478c9453ed2_4d49574946495f78586b36_managed_psk");

    CHECK(connmanWifiSsid(path) == QByteArray("MIWIFI_xXk6"));
    CHECK(connmanWifiSsid(QStringLiteral("/net/connman/service/wifi_5478c9453ed2_hidden_managed_psk")).isEmpty());
    CHECK(connmanWifiSsid(QStringLiteral("/net/connman/service/cellular_214012503366060_context1")).isEmpty());
    /* Bytes that are not UTF-8 come from the path, not the name. */
    CHECK(connmanWifiSsid(QStringLiteral("/net/connman/service/wifi_aa_ff00c3_managed_none")) == QByteArray("\xff\x00\xc3", 3));

    megler_wifi_network net;
    CHECK(connmanWifiNetwork(path, service("wifi"), &net));
    CHECK(net.ssid_size == 11 && std::memcmp(net.ssid, "MIWIFI_xXk6", 11) == 0);
    CHECK(net.bssid == 0x7281751edc5dull);
    CHECK(net.rssi_dbm == -41);
    CHECK(net.frequency_mhz == 5180);
    CHECK(net.security == MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_RSNA_PSK, MEGLER_WIFI_CIPHER_CCMP));
    CHECK(net.adhoc == 0);
    CHECK(!connmanWifiNetwork(QStringLiteral("/net/connman/service/cellular_1_context1"), service("cellular"), &net));

    QVariantMap open = service("wifi");
    open.insert(QStringLiteral("Security"), QStringList() << QStringLiteral("none"));
    open.insert(QStringLiteral("EncryptionMode"), QStringLiteral("none"));
    open.insert(QStringLiteral("BSSID"), QStringLiteral("zz:81:75:1e:dc:5d"));
    CHECK(connmanWifiNetwork(QStringLiteral("/net/connman/service/wifi_aa_hidden_managed_none"), open, &net));
    CHECK(net.security == MEGLER_WIFI_SECURITY(MEGLER_WIFI_AUTH_OPEN, MEGLER_WIFI_CIPHER_NONE));
    CHECK(net.bssid == 0);
    CHECK(net.ssid_size == 11); /* the name stands in where the path has no SSID */

    CHECK(connmanJoinResult(QStringLiteral("net.connman.Error.AlreadyConnected"), QString()) == MEGLER_WIFI_JOIN_OK);
    CHECK(connmanJoinResult(QStringLiteral("net.connman.Error.PermissionDenied"), QString()) == MEGLER_WIFI_JOIN_DENIED);
    CHECK(connmanJoinResult(QStringLiteral("net.connman.Error.Failed"), QStringLiteral("invalid-key")) == MEGLER_WIFI_JOIN_BAD_PASSWORD);
    CHECK(connmanJoinResult(QStringLiteral("net.connman.Error.OperationTimeout"), QString()) == MEGLER_WIFI_JOIN_TIMEOUT);
    CHECK(connmanJoinResult(QStringLiteral("org.freedesktop.DBus.Error.NoReply"), QString()) == MEGLER_WIFI_JOIN_TIMEOUT);
    CHECK(connmanJoinResult(QStringLiteral("net.connman.Error.Failed"), QStringLiteral("connect-failed")) == MEGLER_WIFI_JOIN_FAILED);

    megler_wifi_host host = auroraWifiHost();
    CHECK(host.state && host.scan && host.connection && host.join && host.power);

    if (failures) return 1;
    std::printf("wifi_host_test: all passed\n");
    return 0;
}
