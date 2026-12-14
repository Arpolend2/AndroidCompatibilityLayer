#ifndef AURORA_NETWORK_DEFAULT_ROUTE_H
#define AURORA_NETWORK_DEFAULT_ROUTE_H

#include <QByteArray>
#include <QList>
#include <QSysInfo>
#include <algorithm>

// An empty result means no unambiguous default in this table on this interface.
inline QByteArray auroraDefaultGateway(const QByteArray &table, const QByteArray &iface, bool ipv6)
{
    const QByteArray zero(ipv6 ? 32 : 8, '0');
    const int flagsColumn = ipv6 ? 8 : 3, metricColumn = ipv6 ? 5 : 6, gatewayColumn = ipv6 ? 4 : 2;
    QByteArray gateway;
    uint bestMetric = 0;
    bool ambiguous = false;
    for (const QByteArray &line : table.split('\n')) {
        const QList<QByteArray> fields = line.simplified().split(' ');
        if (ipv6) {
            if (fields.size() != 10 || fields[9] != iface || fields[0] != zero || fields[1] != "00"
                    || fields[2] != zero || fields[3] != "00") continue;
        } else if (fields.size() < 8 || fields[0] != iface || fields[1] != zero || fields[7] != zero) {
            continue;
        }
        bool flagsOk, metricOk;
        const uint flags = fields[flagsColumn].toUInt(&flagsOk, 16);
        const uint metric = fields[metricColumn].toUInt(&metricOk, ipv6 ? 16 : 10);
        if (!flagsOk || !metricOk || !(flags & 1u) || (flags & (0x0200u | 0x01000000u))) continue; // Reject or cache.
        const QByteArray raw = fields[gatewayColumn].toLower();
        if (raw.size() != zero.size()) continue;
        if (std::any_of(raw.constBegin(), raw.constEnd(), [](char c) {
                return !(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f');
            })) continue;
        QByteArray candidate = QByteArray::fromHex(raw);
        // /proc/net/route prints IPv4 addresses as host-endian integers.
        if (!ipv6 && QSysInfo::ByteOrder == QSysInfo::LittleEndian)
            std::reverse(candidate.begin(), candidate.end());
        if (gateway.isEmpty() || metric < bestMetric) {
            gateway = candidate;
            bestMetric = metric;
            ambiguous = false;
        } else if (metric == bestMetric && gateway != candidate) {
            ambiguous = true;
        }
    }
    return ambiguous ? QByteArray() : gateway;
}

#endif
