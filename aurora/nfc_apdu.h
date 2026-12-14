#pragma once

#include <QByteArray>
#include <QtGlobal>

namespace AuroraNfc {
struct Apdu {
    quint8 cla, ins, p1, p2;
    QByteArray data;
    quint32 le;
};

inline bool parseShortApdu(const QByteArray &bytes, Apdu *out)
{
    if (!out || bytes.size() < 4) return false;
    Apdu apdu = {};
    apdu.cla = quint8(bytes[0]);
    apdu.ins = quint8(bytes[1]);
    apdu.p1 = quint8(bytes[2]);
    apdu.p2 = quint8(bytes[3]);
    if (bytes.size() == 4) {
        *out = apdu;
        return true;
    }
    const int fifth = quint8(bytes[4]);
    if (bytes.size() == 5) {
        apdu.le = fifth ? quint32(fifth) : 256;
    } else {
        if (!fifth || (bytes.size() != 5 + fifth && bytes.size() != 6 + fifth)) return false;
        apdu.data = bytes.mid(5, fifth);
        if (bytes.size() == 6 + fifth) {
            const int last = quint8(bytes[5 + fifth]);
            apdu.le = last ? quint32(last) : 256;
        }
    }
    *out = apdu;
    return true;
}
}
