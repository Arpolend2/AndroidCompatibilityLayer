#include "../preview_theme_icon.h"
#include "../../core/include/megler.h"

#include <QByteArray>
#include <QGuiApplication>
#include <QImage>
#include <silicatheme.h>
#include <silicapalette.h>
#include <silicathemeiconresolver.h>
#include <atomic>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

static void *sourceUser;
static megler_theme_icon_read sourceRead;
static uint32_t themeBackground;
static uint32_t materialColors[2][MEGLER_MATERIAL_COLOR_COUNT];
static int materialUpdates;

extern "C" void megler_set_material_you_colors(const uint32_t *light, const uint32_t *dark)
{
    if (!light || !dark) { materialUpdates = 0; return; }
    std::copy(light, light + MEGLER_MATERIAL_COLOR_COUNT, materialColors[0]);
    std::copy(dark, dark + MEGLER_MATERIAL_COLOR_COUNT, materialColors[1]);
    ++materialUpdates;
}

extern "C" void megler_set_theme_icon_source(void *user, megler_theme_icon_read read)
{
    sourceUser = user;
    sourceRead = read;
}

extern "C" void megler_set_theme_background(uint32_t background)
{
    themeBackground = background;
}

static bool MEGLER_CB collect(void *sink, const void *data, size_t size)
{
    static_cast<QByteArray *>(sink)->append(static_cast<const char *>(data), int(size));
    return true;
}

static bool MEGLER_CB reject(void *, const void *, size_t) { return false; }

static void check(bool result, const char *message)
{
    if (!result) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const bool requireTheme = argc == 2 && QByteArray(argv[1]) == "--require-theme";
    const bool colorsOnly = argc == 2 && QByteArray(argv[1]) == "--colors-only";
    if (argc != 1 && !requireTheme && !colorsOnly) {
        std::fprintf(stderr, "Usage: preview_theme_icon_test [--require-theme|--colors-only]\n");
        return 2;
    }
    previewInstallThemeIcons();
    bool dark = false;
    quint32 accent = 0;
    check(previewSystemTheme(&dark, &accent), "system theme available");
    Silica::Theme *systemTheme = Silica::Theme::instance();
    check(dark == (systemTheme->colorScheme() == Silica::Theme::LightOnDark) &&
          accent == systemTheme->highlightColor().rgba(), "system appearance passed to microG");
    check(!previewSystemTheme(nullptr, &accent) && !previewSystemTheme(&dark, nullptr),
          "invalid system theme output rejected");
    check(sourceRead != nullptr, "source installed");
    check(materialUpdates > 0, "native Material You palettes installed");
    for (int i = 0; i < 2; ++i) {
        Silica::Palette palette;
        palette.setColorScheme(i == 0 ? Silica::Theme::DarkOnLight : Silica::Theme::LightOnDark);
        const QColor expected[] = {palette.overlayBackgroundColor(), palette.primaryColor(), palette.secondaryColor(),
            palette.highlightColor(), palette.secondaryHighlightColor(), palette.highlightBackgroundColor(),
            palette.highlightDimmerColor(), palette.errorColor()};
        for (int j = 0; j < MEGLER_MATERIAL_COLOR_COUNT; ++j)
            check(materialColors[i][j] == expected[j].rgba(), "Material You receives the native Aurora slot");
    }
    const auto palettes = Silica::Theme::instance()->findChildren<Silica::Palette *>();
    bool changed = false;
    for (Silica::Palette *palette : palettes) {
        if (palette->colorScheme() != Silica::Theme::DarkOnLight) continue;
        const int before = materialUpdates;
        palette->setHighlightColor(QColor("#226644"));
        check(materialUpdates > before && materialColors[0][MEGLER_MATERIAL_HIGHLIGHT] == 0xff226644,
              "native palette changes are forwarded");
        palette->resetHighlightColor();
        changed = true;
        break;
    }
    check(changed, "light native palette is live");
    if (colorsOnly) {
        std::puts("native Aurora Material You palette integration passed");
        return 0;
    }
    Silica::ThemeIconResolver resolver;
    QImage original(resolver.resolvePath(QStringLiteral("icon-m-search")));
    if (original.isNull()) {
        std::fprintf(stderr, "%s: active Sailfish theme has no search icon; run on a themed device\n",
                     requireTheme ? "FAIL" : "SKIP");
        return requireTheme ? 1 : 77;
    }
    Silica::Theme *theme = Silica::Theme::instance();
    const QColor primary = theme->primaryColor();
    check(primary.isValid() && primary.alpha() > 0, "primary theme color");
    const QColor background = theme->overlayBackgroundColor();
    check(background.isValid() && themeBackground == background.rgba(), "Aurora theme background is passed to the runtime");
    QByteArray encoded;
    check(sourceRead(sourceUser, "icon-m-search", collect, &encoded), "read search");
    QImage result = QImage::fromData(encoded, "PNG");
    check(!result.isNull() && result.size() == original.size(), "PNG and active density");
    bool visible = false, transparent = false;
    for (int y = 0; y < result.height(); ++y) {
        for (int x = 0; x < result.width(); ++x) {
            QColor pixel = result.pixelColor(x, y);
            if (original.pixelColor(x, y).alpha() == 0) transparent |= pixel.alpha() == 0;
            if (pixel.alpha() >= 250) {
                visible = true;
                check(std::abs(pixel.red() - primary.red()) <= 1
                      && std::abs(pixel.green() - primary.green()) <= 1
                      && std::abs(pixel.blue() - primary.blue()) <= 1, "theme color");
            }
        }
    }
    check(visible && transparent, "visible and transparent pixels preserved");
    for (const char *name : themeIconNames) {
        const QImage expected(resolver.resolvePath(QString::fromLatin1(name)));
        QByteArray bytes;
        const bool available = sourceRead(sourceUser, name, collect, &bytes);
        check(available == !expected.isNull(), "added icon availability");
        if (available) {
            const QImage actual = QImage::fromData(bytes, "PNG");
            check(actual.size() == expected.size(), "added icon density");
            for (int y = 0; y < actual.height(); ++y)
                for (int x = 0; x < actual.width(); ++x) {
                    const int alpha = (expected.pixelColor(x, y).alpha() * primary.alpha() + 127) / 255;
                    check(std::abs(actual.pixelColor(x, y).alpha() - alpha) <= 1, "added icon shape");
                }
        }
    }
    encoded.clear();
    check(!sourceRead(sourceUser, "icon-m-not-allowed", collect, &encoded) && encoded.isEmpty(), "unknown icon");
    check(!sourceRead(sourceUser, "icon-m-search", nullptr, nullptr), "missing sink");
    check(!sourceRead(sourceUser, "icon-m-search", reject, nullptr), "sink failure");
    std::atomic<int> failures(0);
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) {
        threads.emplace_back([&failures]() {
            for (int n = 0; n < 8; ++n) {
                QByteArray bytes;
                if (!sourceRead(sourceUser, "icon-m-search", collect, &bytes)
                    || QImage::fromData(bytes, "PNG").isNull()) ++failures;
            }
        });
    }
    for (std::thread &thread : threads) thread.join();
    check(failures == 0, "concurrent icon reads");
    std::printf("preview_theme_icon_test passed: %dx%d\n", result.width(), result.height());
}
