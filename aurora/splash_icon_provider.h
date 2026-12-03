#ifndef ANDROID_COMPATIBILITY_LAYER_SPLASH_ICON_PROVIDER_H
#define ANDROID_COMPATIBILITY_LAYER_SPLASH_ICON_PROVIDER_H

#include "../core/include/megler.h"
#include "rpm_icon.h"

#include <QFile>
#include <QImage>
#include <QQuickImageProvider>
#include <QUrl>
#include <limits>

class SplashIconProvider : public QQuickImageProvider
{
public:
    SplashIconProvider(const QString &apk, const QString &splits, const QString &fallback)
        : QQuickImageProvider(QQuickImageProvider::Image),
          m_apk(QFile::encodeName(apk)), m_splits(QFile::encodeName(splits)),
          m_fallback(QUrl(fallback).toLocalFile()) {}

    QImage requestImage(const QString &, QSize *size, const QSize &requestedSize) override
    {
        const int pixels = qBound(16, qMax(requestedSize.width(), requestedSize.height()), 1024);
        uint8_t *bytes = nullptr;
        size_t length = 0;
        QImage source;
        if (megler_apk_splash_icon_splits(m_apk.constData(), m_splits.constData(),
                                         pixels, &bytes, &length) &&
            bytes && length <= size_t(std::numeric_limits<int>::max()))
            source.loadFromData(bytes, int(length));
        if (bytes) megler_free(bytes);
        QImage result;
        if (!source.isNull()) {
            const int outputSize = qMin(pixels, qMin(source.width(), source.height()));
            result.loadFromData(RpmIcon::png(source, outputSize), "PNG");
        }
        if (result.isNull()) {
            qWarning("Splash icon: APK rendering failed; using installed icon");
            result.load(m_fallback);
        } else {
            qInfo("Splash icon: APK icon rendered");
        }
        if (size) *size = result.size();
        return result;
    }

private:
    QByteArray m_apk;
    QByteArray m_splits;
    QString m_fallback;
};

#endif
