#pragma once

#include <QSize>
#include <QVector>

constexpr int backPreviewHistoryLimit = 8;

template <typename Images, typename Sizes>
inline void trimBackPreviewHistory(Images &images, Sizes &sizes, QVector<quint64> *requests, qint64 &discarded)
{
    while (images.size() > backPreviewHistoryLimit) {
        images.removeFirst();
        sizes.removeFirst();
        if (requests) requests->removeFirst();
        ++discarded;
    }
}

template <typename Images, typename Sizes>
inline void popBackPreviewHistory(Images &images, Sizes &sizes, QVector<quint64> *requests,
                                  qint64 &discarded, qint64 count)
{
    const int retained = int(qMin(count, qint64(images.size())));
    images.resize(images.size() - retained);
    sizes.resize(sizes.size() - retained);
    if (requests) requests->resize(requests->size() - retained);
    count -= retained;
    discarded -= qMin(count, discarded);
}

inline QSize backPreviewSize(const QSize &source)
{
    if (source.isEmpty()) return QSize();
    return QSize(qMax(1, source.width() / 2), qMax(1, source.height() / 2));
}

