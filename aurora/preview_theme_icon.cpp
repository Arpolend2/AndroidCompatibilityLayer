#include "preview_theme_icon.h"
#include "../core/include/megler.h"

#include <QBuffer>
#include <QCache>
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QThread>
#include <silicatheme.h>
#include <silicapalette.h>
#include <silicathemeiconresolver.h>

#include <atomic>
#include <cstring>
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

namespace {

std::atomic<quint32> primaryColor(0);

const char *const themeIconNames[] = {
    "icon-m-search", "icon-m-add", "icon-m-close", "icon-m-share", "icon-m-delete", "icon-m-edit",
    "icon-m-refresh", "icon-m-camera", "icon-m-send", "icon-m-save", "icon-m-more", "icon-m-play",
    "icon-m-pause", "icon-m-next", "icon-m-previous", "icon-m-call", "icon-m-mail", "icon-m-upload",
    "icon-m-setting", "icon-m-history", "icon-m-image", "icon-m-lock", "icon-m-warning", "icon-m-crop",
    "icon-m-rotate", "icon-m-media-forward", "icon-m-media-rewind", "icon-m-calendar-day",
    "icon-m-calendar-month", "icon-m-download", "icon-m-copy", "icon-m-cut", "icon-m-paste", "icon-m-print",
    "icon-m-filter", "icon-m-sync", "icon-m-backspace", "icon-m-dialpad", "icon-m-power",
    "icon-m-alarm-clock", "icon-m-question", "icon-m-about", "icon-m-microphone", "icon-m-speaker-mute",
    "icon-m-speaker-on", "icon-m-chat", "icon-m-voicemail", "icon-m-bluetooth", "icon-m-sd-card",
    "icon-m-headset", "icon-m-notifications", "icon-m-incoming-call", "icon-m-outgoing-call",
    "icon-m-missed-call", "icon-m-sort-desc", "icon-m-show-password", "icon-m-hide-password",
    "icon-m-airplane-mode", "icon-m-flashlight", "icon-m-usb", "icon-m-nfc", "icon-m-screenshot",
    "icon-m-timer", "icon-m-stopwatch", "icon-m-calculator", "icon-m-keyboard", "icon-m-select-all",
    "icon-m-new-folder", "icon-m-reboot", "icon-m-reply", "icon-m-reply-all", "icon-m-message-forward",
    "icon-m-back", "icon-m-arrow-up", "icon-m-right-alt", "icon-m-down-alt", "icon-m-accept", "icon-m-time",
    "icon-m-location", "icon-m-shuffle", "icon-m-repeat", "icon-m-home", "icon-m-favorite",
    "icon-m-favorite-selected", "icon-m-bookmark", "icon-m-bookmark-active", "icon-m-bookmark-non-active",
    "icon-m-person", "icon-m-people", "icon-m-menu", "icon-m-folder", "icon-m-attach", "icon-m-link", "icon-m-stop",
    "icon-m-video", "icon-m-music", "icon-m-mic-mute", "icon-m-notifications-mute", "icon-m-expand",
    "icon-m-collapse", "icon-m-sort-asc", "icon-m-arrow", "icon-m-arrow-down", "icon-m-left", "icon-m-right",
    "icon-m-up", "icon-m-down", "icon-m-error", "icon-m-pin", "icon-m-qr", "icon-m-cloud-download", "icon-m-cloud-upload",
    "icon-m-repeat-single"
};

const char *iconName(const char *requested)
{
    if (!requested) return nullptr;
    for (const char *name : themeIconNames) {
        if (std::strcmp(requested, name) == 0) return name;
    }
    return nullptr;
}

struct CachedIcon {
    qint64 sourceSize;
    qint64 sourceModified;
    qint64 sourceChanged;
    QByteArray png;
};

bool themeIconSourceMetadata(const QString &path, qint64 *size, qint64 *modified, qint64 *changed)
{
#ifdef Q_OS_UNIX
    const QByteArray nativePath = QFile::encodeName(path);
    struct stat info;
    if (::stat(nativePath.constData(), &info) != 0 || !S_ISREG(info.st_mode)) return false;
    *size = info.st_size;
#if defined(Q_OS_DARWIN)
    *modified = qint64(info.st_mtimespec.tv_sec) * 1000000000LL + info.st_mtimespec.tv_nsec;
    *changed = qint64(info.st_ctimespec.tv_sec) * 1000000000LL + info.st_ctimespec.tv_nsec;
#else
    *modified = qint64(info.st_mtim.tv_sec) * 1000000000LL + info.st_mtim.tv_nsec;
    *changed = qint64(info.st_ctim.tv_sec) * 1000000000LL + info.st_ctim.tv_nsec;
#endif
    return true;
#else
    const QFileInfo info(path);
    if (!info.isFile()) return false;
    *size = info.size();
    *modified = info.lastModified().toMSecsSinceEpoch();
    *changed = *modified;
    return true;
#endif
}

QByteArray themeIconPng(const QString &path, const QColor &color, int width = 0, int height = 0)
{
    static std::atomic<bool> cacheHitReported(false);
    qint64 sourceSize, sourceModified, sourceChanged;
    if (!themeIconSourceMetadata(path, &sourceSize, &sourceModified, &sourceChanged))
        return QByteArray();
    const QString key = path + QLatin1Char('\n') + QString::number(color.rgba())
            + QLatin1Char('\n') + QString::number(width) + QLatin1Char('x') + QString::number(height);
    static QMutex mutex;
    static QCache<QString, CachedIcon> cache(4 * 1024 * 1024);
    {
        QMutexLocker lock(&mutex);
        const CachedIcon *entry = cache.object(key);
        if (entry && entry->sourceSize == sourceSize && entry->sourceModified == sourceModified &&
            entry->sourceChanged == sourceChanged) {
            if (!cacheHitReported.exchange(true))
                qInfo("ACL theme-icon: cached PNG reused");
            return entry->png;
        }
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return QByteArray();
    const QByteArray source = file.readAll();
    if (file.error() != QFileDevice::NoError || source.size() != sourceSize) return QByteArray();
    QBuffer inputBuffer;
    inputBuffer.setData(source);
    if (!inputBuffer.open(QIODevice::ReadOnly)) return QByteArray();
    QImageReader reader(&inputBuffer);
    const QSize size = reader.size();
    if (size.width() <= 0 || size.height() <= 0 || size.width() > 1024 || size.height() > 1024)
        return QByteArray();
    QImage image = reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) return QByteArray();
    QPainter painter(&image);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(image.rect(), color);
    painter.end();
    if (width && height && (image.width() != width || image.height() != height))
        image = image.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return QByteArray();
    qint64 afterSize, afterModified, afterChanged;
    if (themeIconSourceMetadata(path, &afterSize, &afterModified, &afterChanged) &&
        afterSize == sourceSize && afterModified == sourceModified && afterChanged == sourceChanged) {
        QMutexLocker lock(&mutex);
        cache.insert(key, new CachedIcon{sourceSize, sourceModified, sourceChanged, png}, png.size());
    }
    return png;
}

const char *parseIconRequest(const char *requested, int *width, int *height)
{
    if (!requested || !width || !height) return nullptr;
    QByteArray request(requested);
    *width = *height = 0;
    const int at = request.indexOf('@');
    if (at >= 0) {
        const QByteArray dimensions = request.mid(at + 1);
        const int separator = dimensions.indexOf('x');
        bool widthOk = false, heightOk = false;
        if (separator <= 0 || dimensions.indexOf('x', separator + 1) >= 0) return nullptr;
        *width = dimensions.left(separator).toInt(&widthOk);
        *height = dimensions.mid(separator + 1).toInt(&heightOk);
        if (!widthOk || !heightOk || *width <= 0 || *height <= 0 || *width > 1024 || *height > 1024)
            return nullptr;
        request.truncate(at);
    }
    return iconName(request.constData());
}

bool MEGLER_CB readThemeIcon(void *, const char *requested, megler_gfx_write write, void *sink)
{
    int width, height;
    const char *name = parseIconRequest(requested, &width, &height);
    const QColor color = QColor::fromRgba(primaryColor.load());
    if (!name || !write || !color.alpha()) return false;
    Silica::ThemeIconResolver resolver;
    const QString path = resolver.resolvePath(QString::fromLatin1(name));
    if (path.isEmpty()) return false;
    const QByteArray png = themeIconPng(path, color, width, height);
    if (png.isEmpty()) return false;
    return write(sink, png.constData(), size_t(png.size()));
}

}

bool previewSystemTheme(bool *dark, quint32 *accent)
{
    if (!dark || !accent || !qobject_cast<QGuiApplication *>(QCoreApplication::instance()) ||
        QCoreApplication::instance()->thread() != QThread::currentThread()) {
        qWarning("System theme requires the Qt GUI thread");
        return false;
    }
    Silica::Theme *theme = Silica::Theme::instance();
    if (!theme) {
        qWarning("System theme is unavailable");
        return false;
    }
    const QColor highlight = theme->highlightColor();
    if (!highlight.isValid()) {
        qWarning("System theme highlight color is unavailable");
        return false;
    }
    *dark = theme->colorScheme() == Silica::Theme::LightOnDark;
    *accent = highlight.rgba();
    return true;
}

void previewInstallThemeIcons()
{
    QCoreApplication *app = QCoreApplication::instance();
    if (!qobject_cast<QGuiApplication *>(app) || app->thread() != QThread::currentThread()) {
        qWarning("System icon source requires the Qt GUI thread");
        megler_set_theme_icon_source(nullptr, nullptr);
        megler_set_material_you_colors(nullptr, nullptr);
        return;
    }
    Silica::Theme *theme = Silica::Theme::instance();
    if (!theme) {
        qWarning("System icon source: Silica theme unavailable");
        megler_set_theme_icon_source(nullptr, nullptr);
        megler_set_material_you_colors(nullptr, nullptr);
        return;
    }
    const auto updateBackground = [theme]() {
        const QColor background = theme->overlayBackgroundColor();
        megler_set_theme_background(background.isValid() ? background.rgba() : 0);
    };
    static Silica::Palette *lightPalette = nullptr, *darkPalette = nullptr;
    if (!lightPalette) {
        lightPalette = new Silica::Palette(theme);
        darkPalette = new Silica::Palette(theme);
        lightPalette->setColorScheme(Silica::Theme::DarkOnLight);
        darkPalette->setColorScheme(Silica::Theme::LightOnDark);
    }
    const auto updateMaterialColors = []() {
        uint32_t colors[2][MEGLER_MATERIAL_COLOR_COUNT];
        Silica::Palette *palettes[] = {lightPalette, darkPalette};
        for (int i = 0; i < 2; ++i) {
            Silica::Palette *p = palettes[i];
            const QColor values[] = {p->overlayBackgroundColor(), p->primaryColor(), p->secondaryColor(),
                p->highlightColor(), p->secondaryHighlightColor(), p->highlightBackgroundColor(),
                p->highlightDimmerColor(), p->errorColor()};
            for (int j = 0; j < MEGLER_MATERIAL_COLOR_COUNT; ++j) {
                if (!values[j].isValid()) {
                    qWarning("Material You bridge: native Aurora palette is unavailable");
                    megler_set_material_you_colors(nullptr, nullptr);
                    return;
                }
                colors[i][j] = values[j].rgba();
            }
        }
        megler_set_material_you_colors(colors[0], colors[1]);
    };
    QColor color = theme->primaryColor();
    primaryColor.store(color.isValid() ? color.rgba() : 0);
    updateBackground();
    updateMaterialColors();
    static bool connected = false;
    if (!connected) {
        QObject::connect(theme, &Silica::Theme::primaryColorChanged, theme, [theme]() {
            const QColor current = theme->primaryColor();
            primaryColor.store(current.isValid() ? current.rgba() : 0);
        });
        QObject::connect(theme, &Silica::Theme::overlayBackgroundColorChanged, theme, updateBackground);
        for (Silica::Palette *p : {lightPalette, darkPalette}) {
            QObject::connect(p, &Silica::Palette::overlayBackgroundColorChanged, theme, updateMaterialColors);
            QObject::connect(p, &Silica::Palette::primaryColorChanged, theme, updateMaterialColors);
            QObject::connect(p, &Silica::Palette::secondaryColorChanged, theme, updateMaterialColors);
            QObject::connect(p, &Silica::Palette::highlightColorChanged, theme, updateMaterialColors);
            QObject::connect(p, &Silica::Palette::secondaryHighlightColorChanged, theme, updateMaterialColors);
            QObject::connect(p, &Silica::Palette::highlightBackgroundColorChanged, theme, updateMaterialColors);
            QObject::connect(p, &Silica::Palette::highlightDimmerColorChanged, theme, updateMaterialColors);
            QObject::connect(p, &Silica::Palette::errorColorChanged, theme, updateMaterialColors);
        }
        connected = true;
    }
    megler_set_theme_icon_source(nullptr, readThemeIcon);
}
