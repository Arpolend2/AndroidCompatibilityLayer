#pragma once

#include <QByteArray>

namespace AuroraNfc {
struct Type2Layout {
    int lengthOffset = 0;
    int maxMessage = 0;
};

inline bool writableType2(const QByteArray &header, const QByteArray &data, Type2Layout *layout)
{
    if (!layout || header.size() < 16 || quint8(header[10]) || quint8(header[11]) ||
        quint8(header[12]) != 0xe1 || (quint8(header[13]) >> 4) != 1 ||
        quint8(header[15]) != 0 || data.size() != int(quint8(header[14])) * 8 ||
        data.size() < 8 || data.size() > 48) return false;
    int p = 0;
    while (p < data.size() && quint8(data[p]) == 0) ++p;
    if (p + 2 >= data.size() || quint8(data[p]) != 3 || quint8(data[p + 1]) == 0xff)
        return false;
    const int end = p + 2 + quint8(data[p + 1]);
    if (end >= data.size() || quint8(data[end]) != 0xfe) return false;
    for (int i = end + 1; i < data.size(); ++i)
        if (quint8(data[i])) return false;
    layout->lengthOffset = p + 1;
    layout->maxMessage = data.size() - p - 3;
    return true;
}
}
