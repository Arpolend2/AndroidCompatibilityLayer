#include "pch.h"

#include "ui/Components.h"

#include "shell/AppPackage.h"
#include "shell/Arm64Runtime.h"
#include "shell/Platform.h"
#include "shell/Strings.h"
#include "shell/Text.h"

#include <map>

namespace megler::app::ui {

using i18n::t;
using namespace winrt;
using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using namespace winrt::Windows::UI::Xaml::Media;

namespace {

// The icons decoded so far, by the APK's id and the size shown, with what their file was then (its size and time
// written). The library's list is built again each time an APK has been read -- every APK, once a new build is
// installed -- and decoding every icon again each time made them all blink, or vanish while their file was being
// written: a picture is shown again as it is while its file stays the same. On the UI thread only.
struct CachedIcon {
    std::wstring file;
    Imaging::BitmapImage bitmap{nullptr};
};

std::map<std::string, CachedIcon>& iconCache() {
    static std::map<std::string, CachedIcon> cache;
    return cache;
}

std::wstring fileState(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return L"";
    return std::to_wstring(a.nFileSizeLow) + L":" + std::to_wstring(a.ftLastWriteTime.dwHighDateTime) + L":" +
           std::to_wstring(a.ftLastWriteTime.dwLowDateTime);
}

} // namespace

FrameworkElement apkIcon(const ApkEntry& entry, double size) {
    const auto& p = palette();
    const auto radius = CornerRadiusHelper::FromUniformRadius(size * 0.22);
    Grid holder;
    holder.Width(size);
    holder.Height(size);

    Border placeholder;
    placeholder.CornerRadius(radius);
    placeholder.Background(brush(p.surfaceContainerHighest));
    auto mark = icon(glyphs::game, size * 0.5, p.onSurfaceVariant);
    mark.HorizontalAlignment(HorizontalAlignment::Center);
    placeholder.Child(mark);
    holder.Children().Append(placeholder);

    if (!entry.iconPath.empty()) {
        try {
            // The cache file beside the copy (library/Library.h), through its
            // ms-appdata address: the decoder goes by the bytes, not the
            // name. Decoded at twice the size shown, not at the icon's own
            // 512 pixels.
            const hstring name = winrt::Windows::Foundation::Uri::EscapeComponent(hs(entry.id + ".icon"));
            const std::string cacheKey = entry.id + "@" + std::to_string(int(size));
            const std::wstring file = fileState(entry.iconPath);
            auto& cache = iconCache();
            auto cached = cache.find(cacheKey);
            Imaging::BitmapImage bitmap{nullptr};
            if (cached != cache.end() && !file.empty() && cached->second.file == file) {
                bitmap = cached->second.bitmap;
            } else {
                bitmap = Imaging::BitmapImage();
                bitmap.CreateOptions(Imaging::BitmapCreateOptions::IgnoreImageCache);
                bitmap.DecodePixelWidth(int(size * 2));
                // (An app's own package has the icon in its install folder: shell/AppPackage.h.)
                bitmap.UriSource(winrt::Windows::Foundation::Uri((appPackage::isSingleApp() ? L"ms-appx:///app/" : L"ms-appdata:///local/apks/") + name));
                // One that could not be decoded is tried again the next time the list is built.
                bitmap.ImageFailed([cacheKey](auto&&, auto&&) { iconCache().erase(cacheKey); });
                if (!file.empty()) cache[cacheKey] = CachedIcon{file, bitmap};
            }
            ImageBrush image;
            image.ImageSource(bitmap);
            image.Stretch(Stretch::UniformToFill);
            Border picture;
            picture.CornerRadius(radius);
            picture.Background(image);
            // Rounded through the brush: a Border does not clip its child.
            image.ImageFailed([picture](auto&&, auto&&) { picture.Visibility(Visibility::Collapsed); });
            holder.Children().Append(picture);
        } catch (const hresult_error&) {
        }
    }
    return holder;
}

TextBlock apkStatus(const ApkEntry& entry, double size) {
    const auto& p = palette();
    if (!entry.analysed) return text(t("library.reading"), size, weightNormal(), p.secondaryLabel);
    if (arm64Runtime::needsTranslation(entry)) {
        if (arm64Runtime::canRun(entry))
            return text("Ready with ARM64 translation", size, weightMedium(), p.green);
        const auto problem = arm64Runtime::packagingProblem(entry);
        return text(problem.empty() ? "The ARM64 APK could not be read." : problem, size, weightMedium(), p.orange);
    }
    const bool ready = entry.report.ready();
    return text(entry.report.status(), size, weightMedium(), ready ? p.green : p.orange);
}

Border warningCard(std::string_view message) {
    auto mark = icon(glyphs::warning, 24, palette().orange);
    mark.VerticalAlignment(VerticalAlignment::Top);
    Grid g;
    ColumnDefinition c0, c1;
    c0.Width(GridLengthHelper::Auto());
    c1.Width(GridLengthHelper::FromValueAndType(1, GridUnitType::Star));
    g.ColumnDefinitions().Append(c0);
    g.ColumnDefinitions().Append(c1);
    g.Children().Append(mark);
    auto words = text(message, font::bodyMedium, weightNormal(), palette().onSurface);
    words.Margin(ThicknessHelper::FromLengths(16, 2, 0, 0));
    Grid::SetColumn(words, 1);
    g.Children().Append(words);
    auto c = card(g, 12, 16);
    c.Margin(ThicknessHelper::FromLengths(0, 8, 0, 8));
    return c;
}

UIElement platformWarnings() {
    const bool canRun = platform::canRunAndroidCode();
    const bool angle = platform::angle().present;
    // Megler given no shared folder: none of its apps can be installed as an app of its own (shell/Placement.h).
    const std::string& onCard = appPackage::meglerOnCard();
    if (canRun && angle && onCard.empty()) return nullptr;
    auto column = vstack(0);
    if (!onCard.empty()) column.Children().Append(warningCard(onCard));
    if (!canRun) {
#if defined(_M_ARM)
        column.Children().Append(warningCard(t("warning.noCodeGeneration.phone")));
#elif defined(MG_ELF_HOST)
        column.Children().Append(warningCard(t("warning.noCodeGeneration.desktop")));
#else
        column.Children().Append(warningCard(t("warning.notArm")));
#endif
    }
    if (!angle)
        column.Children().Append(warningCard(t("warning.noAngle", {{"why", platform::angle().summary}})));
    return column;
}

} // namespace megler::app::ui
