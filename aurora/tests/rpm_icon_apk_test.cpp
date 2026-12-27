#include "../../core/include/megler.h"
#include "../rpm_icon.h"
#include "../rpm_icon_source.h"
#include "../splash_icon_provider.h"
#include "../library_icon_provider.h"

#include <QImage>
#include <QTemporaryDir>
#include <QUrl>
#include <cstdio>
#include <cstdlib>

extern "C" {
#include "../../core/src/apk/mg_bundle.h"
bool mg_driver_supported(const char *) { return false; }
int mg_core_arm_state() { return 0; }
bool mg_bundle_record_read(const char *, mg_bundle_record *) { return false; }
void mg_locale_parts(char *language, size_t languageSize, char *region, size_t regionSize)
{
    if (languageSize) language[0] = 0;
    if (regionSize) region[0] = 0;
}
}

static void check(bool result, const char *message)
{
    if (!result) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

int main(int argc, char **argv)
{
    check(argc == 5, "original, adaptive, incomplete APK and invalid split directory required");
    QImage fg, bg;
    check(!RpmIcon::adaptiveLayers(QString::fromLocal8Bit(argv[1]), QString(), &fg, &bg),
          "ordinary launcher does not expose adaptive layers");
    check(fg.isNull() && bg.isNull(), "ordinary launcher leaves no layers");
    check(RpmIcon::adaptiveLayers(QString::fromLocal8Bit(argv[2]), QString(), &fg, &bg),
          "adaptive layers extracted from APK");
    check(fg.size() == QSize(256, 256) && bg.size() == QSize(256, 256), "layer sizes");
    check(fg.pixelColor(128, 128) == QColor(224, 32, 48), "foreground resource");
    check(bg.pixelColor(128, 128) == QColor(32, 160, 80), "background resource");
    check(bg.pixelColor(0, 0).alpha() == 255, "background not masked");
    uint8_t *ordinary = nullptr;
    size_t size = 0;
    check(megler_apk_icon(argv[2], &ordinary, &size), "ordinary icon still available");
    const QImage original = QImage::fromData(ordinary, int(size), "PNG");
    megler_free(ordinary);
    check(!original.isNull() && original.pixelColor(0, 0).alpha() < 255, "ordinary icon still masked");
    uint8_t *splash = nullptr;
    size_t splashSize = 0;
    check(megler_apk_splash_icon_splits(argv[2], nullptr, 384, &splash, &splashSize),
          "adaptive splash icon extracted");
    const QImage large = QImage::fromData(splash, int(splashSize), "PNG");
    megler_free(splash);
    check(large.size() == QSize(384, 384), "adaptive splash rendered at requested size");
    SplashIconProvider adaptive(QString::fromLocal8Bit(argv[2]), QString(), QString());
    QSize returnedSize;
    const QImage rendered = adaptive.requestImage(QStringLiteral("icon"), &returnedSize, QSize(80, 80));
    check(rendered.size() == QSize(384, 384) && returnedSize == rendered.size(),
          "provider renders adaptive icon at high resolution");
    check(rendered == QImage::fromData(RpmIcon::png(original, 384), "PNG"),
          "adaptive splash uses the same library icon and style as the appgrid");
    check(megler_apk_splash_icon_splits(argv[1], nullptr, 384, &splash, &splashSize),
          "raster splash icon extracted");
    const QImage raster = QImage::fromData(splash, int(splashSize));
    megler_free(splash);
    check(megler_apk_splash_icon_splits(argv[1], argv[4], 384, &splash, &splashSize),
          "icon extracted with invalid split present");
    const QImage splitResult = QImage::fromData(splash, int(splashSize));
    megler_free(splash);
    check(splitResult == raster, "non-split APK must not override launcher resources");
    SplashIconProvider rasterProvider(QString::fromLocal8Bit(argv[1]), QString(), QString());
    const QImage rasterStyled = rasterProvider.requestImage(QStringLiteral("icon"), &returnedSize, QSize(384, 384));
    uint8_t *library = nullptr;
    size_t librarySize = 0;
    check(megler_apk_icon_splits(argv[1], nullptr, &library, &librarySize), "raster library icon extracted");
    const QImage libraryIcon = QImage::fromData(library, int(librarySize));
    const QByteArray libraryBytes(reinterpret_cast<const char *>(library), int(librarySize));
    megler_free(library);
    check(!libraryIcon.isNull() && rasterStyled.size() == QSize(384, 384) &&
          rasterStyled == QImage::fromData(RpmIcon::png(libraryIcon, 384), "PNG"),
          "raster splash uses the same library icon and style as the appgrid at requested size");
    LibraryIconProvider libraryProvider;
    const QString libraryId = QString::fromLatin1(libraryBytes.toBase64(
        QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    const QImage libraryStyled = libraryProvider.requestImage(libraryId, &returnedSize, QSize(64, 64));
    check(libraryStyled == QImage::fromData(RpmIcon::png(libraryIcon, 172), "PNG") &&
          returnedSize == QSize(172, 172), "library uses the RPM icon filter");
    check(libraryProvider.requestImage(QStringLiteral("invalid"), &returnedSize, QSize(64, 64)).isNull(),
          "invalid library icon fails rather than returning a styled image");
    check(!megler_apk_splash_icon_splits(argv[1], nullptr, 2048, &splash, &splashSize) &&
          !splash && splashSize == 0, "invalid render size rejected");
    QTemporaryDir fallbackDirectory;
    check(fallbackDirectory.isValid(), "temporary fallback directory");
    const QString fallbackPath = fallbackDirectory.path() + QStringLiteral("/installed.png");
    QImage fallback(24, 24, QImage::Format_ARGB32);
    fallback.fill(Qt::blue);
    check(fallback.save(fallbackPath), "write installed icon fallback");
    SplashIconProvider missing(fallbackDirectory.path() + QStringLiteral("/missing.apk"), QString(),
                               QUrl::fromLocalFile(fallbackPath).toString());
    const QImage fallbackResult = missing.requestImage(QStringLiteral("icon"), &returnedSize, QSize(384, 384));
    check(fallbackResult.size() == fallback.size() && fallbackResult.pixelColor(0, 0) == QColor(Qt::blue),
          "unrenderable APK falls back to unchanged installed icon");
    const QImage styled = QImage::fromData(RpmIcon::png(original, 172), "PNG");
    check(styled.pixelColor(0, 0) != QColor(32, 160, 80) &&
          styled.pixelColor(86, 86).hsvSaturation() < original.pixelColor(128, 128).hsvSaturation(),
          "adaptive icon recolored in translucent white over gradient backing");
    check(!RpmIcon::adaptiveLayers(QString::fromLocal8Bit(argv[3]), QString(), &fg, &bg),
          "incomplete adaptive icon falls back");
    check(fg.isNull() && bg.isNull(), "failed extraction clears old layers");
    std::puts("rpm_icon_apk_test passed");
    return 0;
}
