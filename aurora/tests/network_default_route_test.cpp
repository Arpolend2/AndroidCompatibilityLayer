#include "../network_default_route.h"

#include <cassert>

int main()
{
    const QByteArray first = QSysInfo::ByteOrder == QSysInfo::LittleEndian ? "010200C0" : "C0000201";
    const QByteArray second = QSysInfo::ByteOrder == QSysInfo::LittleEndian ? "020200C0" : "C0000202";
    const QByteArray prefix = "wlan1 00000000 ";
    const QByteArray ipv4 = "Iface Destination Gateway Flags RefCnt Use Metric Mask MTU Window IRTT\n" +
        prefix + second + " 0003 0 0 120 00000000 0 0 0\n" +
        prefix + first + " 0003 0 0 50 00000000 0 0 0\n";
    assert(auroraDefaultGateway(ipv4, "wlan1", false) == QByteArray::fromHex("c0000201"));
    assert(auroraDefaultGateway(ipv4, "wlan0", false).isEmpty());
    assert(auroraDefaultGateway(ipv4 + prefix + second + " 0003 0 0 50 00000000 0 0 0\n", "wlan1", false).isEmpty());
    assert(auroraDefaultGateway(prefix + first + " 0201 0 0 0 00000000 0 0 0\n", "wlan1", false).isEmpty());
    assert(auroraDefaultGateway(prefix + "00000000 0001 0 0 0 00000000 0 0 0\n", "wlan1", false) == QByteArray(4, '\0'));

    const QByteArray zero(32, '0'), source = "20010db8000000000000000000000000";
    const QByteArray local = "fe800000000000000000000000000001";
    const QByteArray ipv6 = zero + " 00 " + source + " 40 " + local + " 00000001 0 0 00000001 wlan1\n" +
                          zero + " 00 " + zero + " 00 " + local + " 00000032 0 0 00000003 wlan1\n";
    assert(auroraDefaultGateway(ipv6, "wlan1", true) == QByteArray::fromHex(local));
    assert(auroraDefaultGateway(zero + " 00 " + source + " 40 " + local +
                               " 00000001 0 0 00000001 wlan1\n", "wlan1", true).isEmpty());
}
