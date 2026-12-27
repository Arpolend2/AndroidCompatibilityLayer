#ifndef ANDROID_COMPATIBILITY_LAYER_LIBRARY_ICON_PROVIDER_H
#define ANDROID_COMPATIBILITY_LAYER_LIBRARY_ICON_PROVIDER_H

#include "rpm_icon.h"

#include <QDebug>
#include <QQuickImageProvider>

class LibraryIconProvider : public QQuickImageProvider
{
public:
    LibraryIconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override
    {
        const QImage original = QImage::fromData(QByteArray::fromBase64(id.toLatin1(), QByteArray::Base64UrlEncoding));
        const int pixels = qBound(172, qMax(requestedSize.width(), requestedSize.height()), 512);
        const QImage styled = QImage::fromData(RpmIcon::png(original, pixels), "PNG");
        if (styled.isNull())
            qWarning("Library icons: Aurora filter failed; showing original");
        else
            qInfo("Library icons: Aurora filter applied");
        if (size) *size = styled.size();
        return styled;
    }
};

#endif
