#include "shared_microg_worker.h"
#include "microg_watchdog.h"
#include "preview_text.h"
#include "preview_theme_icon.h"
#include "embedded_gpu_transport.h"
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
#include "embedded_scene_sender.h"
#endif
#include "standalone_background.h"
#include "native_runtime_api.h"
#include "runtime_settings.h"

#include <QCoreApplication>
#include <QDir>
#include <QFont>
#include <QGuiApplication>
#include <QLibraryInfo>
#include <QPainterPath>
#include <QPluginLoader>
#include <QRawFont>

#include <clocale>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <dlfcn.h>

namespace {
// The runtime commits guest pages lazily from its SIGSEGV handler. GStreamer, when it scans plugins
// in-process (the first QCamera, e.g. for a WebView enumerating cameras), swaps in its own SIGSEGV
// handler and aborts on those expected faults, blaming whichever plugin it was loading.
void disableGStreamerSegtrap()
{
    void *gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!gst) return;
    using SetEnabled = void (*)(int);
    if (auto set = reinterpret_cast<SetEnabled>(dlsym(gst, "gst_segtrap_set_enabled"))) set(0);
}
}

namespace {
struct SharedMicrogPresentation {
    EmbeddedGpuTransport transport;
    std::atomic<bool> failed{false};
    std::atomic<bool> reported{false};

    static bool MEGLER_CB present(void *user, uint32_t texture, int width, int height)
    {
        SharedMicrogPresentation *self = static_cast<SharedMicrogPresentation *>(user);
        if (self->failed.load()) return false;
        uint64_t channel = 0, generation = 0;
        if (!shared_microg_gpu_frame_owner(&channel, &generation)) return true;
        const uint64_t surfaceEpoch = shared_microg_surface_epoch();
        QString error;
        const bool ok = EmbeddedGpuTransport::canExportDmaBuf(nullptr)
            ? self->transport.presentTexture(texture, width, height, &error, channel, generation, surfaceEpoch)
            : self->transport.presentGbmTexture(texture, width, height, &error, channel, generation, surfaceEpoch);
        if (ok) {
            if (!self->reported.exchange(true))
                qInfo("Shared microG frame path: GPU");
            return true;
        }
        self->failed.store(true);
        self->transport.closePeer();
        qWarning("Shared microG frame path: CPU; fallback reason: %s", qPrintable(error));
        return false;
    }
};
}

int runApplication(int argc, char **argv, bool reportWebViewAvailable);

extern "C" __attribute__((visibility("default")))
int ACL_RUNTIME_ENTRY(int argc, char **argv, const NativeRuntimeWebView *webView)
{
    disableGStreamerSegtrap();
    standalone_background_natives(false, nullptr, nullptr);
    if (argc > 1 && std::strcmp(argv[1], "--shared-microg-worker") == 0) {
        if (webView && webView->version) {
            // Android needs the real engine version for its WebView User-Agent; do not initialize Chromium here.
            megler_set_webview_engine_version(webView->version(4), webView->version(5),
                                             webView->version(6), webView->version(7));
            megler_set_webview_available(true);
        } else {
            megler_set_webview_available(false);
        }
    }
    if (argc > 1 && std::strcmp(argv[1], "--standalone-background") == 0)
        return runStandaloneBackground(argc, argv);
    if (argc > 1 && std::strcmp(argv[1], "--shared-microg-worker") == 0) {
        bool gpu = false;
        for (int i = 2; i < argc; ++i)
            if (std::strcmp(argv[i], "--gpu-canvas") == 0) gpu = true;
        QStringList paths = QCoreApplication::libraryPaths();
        const QString qtPlugins = QLibraryInfo::location(QLibraryInfo::PluginsPath);
        if (!paths.contains(qtPlugins)) paths.append(qtPlugins);
        bool available = false;
        for (const QString &path : paths) {
            QPluginLoader plugin(QDir(path).filePath(QStringLiteral("platforms/libqminimal.so")));
            if (plugin.load()) {
                available = true;
                break;
            }
        }
        if (!available) {
            std::fputs("shared microG: Qt minimal platform plugin unavailable\n", stderr);
            return 1;
        }
        char name[] = "shared-microg-worker";
        char platformOption[] = "-platform";
        char minimalPlatform[] = "minimal:enable_fonts";
        char waylandPlatform[] = "wayland";
        char *guiArgv[] = {name, platformOption, gpu ? waylandPlatform : minimalPlatform, nullptr};
        int guiArgc = 3;
        QGuiApplication gui(guiArgc, guiArgv);
        // Qt applies the user's locale; guest printf (e.g. Skia's SkSL "%f") must keep '.' as on Android.
        std::setlocale(LC_NUMERIC, "C");
        const QRawFont raw = QRawFont::fromFont(QFont());
        const QVector<quint32> glyphs = raw.glyphIndexesForString(QStringLiteral("IW"));
        if (!raw.isValid() || glyphs.size() != 2 || !glyphs[0] || !glyphs[1] ||
            glyphs[0] == glyphs[1] || raw.pathForGlyph(glyphs[0]).isEmpty() ||
            raw.pathForGlyph(glyphs[1]).isEmpty()) {
            std::fputs("shared microG: no usable Qt system font\n", stderr);
            return 1;
        }
        megler_gfx_host graphics = previewGraphics();
        previewInstallThemeIcons();
        const QByteArray locale = RuntimeSettings::systemLocaleTag(QLocale::system()).toUtf8();
        megler_set_locale(locale.constData());
        bool dark = false;
        quint32 accent = 0;
        if (previewSystemTheme(&dark, &accent)) {
            megler_set_theme(accent, dark);
            qInfo("Shared microG appearance: locale=%s theme=%s", locale.constData(), dark ? "dark" : "light");
        } else {
            qWarning("Shared microG appearance: system theme unavailable; the default theme will be used");
        }
        SharedMicrogPresentation presentation;
        bool gpuTransport = false;
        if (gpu) {
            QString error;
            gpuTransport = presentation.transport.adoptInheritedSocket(5, false, &error);
            if (!gpuTransport)
                qWarning("Shared microG frame path: CPU; fallback reason: %s", qPrintable(error));
        } else {
            qInfo("Shared microG frame path: CPU; fallback reason: EGL worker unavailable");
        }
        SharedMicrogGpuCanvas *gpuCanvas = gpu
            ? createSharedMicrogGpuCanvas(&graphics, shared_microg_gpu_present_pixels,
                                         gpuTransport ? SharedMicrogPresentation::present : nullptr,
                                         &presentation) : nullptr;
        if (gpu && !gpuCanvas) {
            std::fputs("shared microG: native EGL Canvas unavailable\n", stderr);
            return 1;
        }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        std::unique_ptr<EmbeddedSceneSender> sceneSender;
        if (gpuCanvas && gpuTransport) {
            sceneSender.reset(new EmbeddedSceneSender(&presentation.transport, nullptr,
                [](const QByteArray &data, quint64 channel, quint64 generation, quint64 surfaceEpoch, QString *error) {
                    if (shared_microg_send_scene(data.constData(), size_t(data.size()), channel, generation, surfaceEpoch))
                        return true;
                    if (error) *error = QStringLiteral("Shared microG scene delivery failed.");
                    return false;
                }, [](const QString &) { shared_microg_fail_scene(); }));
            setSharedMicrogNativeSceneCallback(gpuCanvas,
                [&sceneSender](const PreviewSceneFrame &commands, int width, int height) {
                    uint64_t channel = 0, generation = 0;
                    if (!shared_microg_gpu_frame_owner(&channel, &generation)) return true;
                    return sceneSender->submit(commands, width, height, channel, generation,
                                               shared_microg_surface_epoch());
                });
            qInfo("Shared microG native scene transport enabled");
        }
#endif
        megler_set_native_ui(false);
        qInfo("Shared microG UI: Android elements");
        const int status = shared_microg_worker_main(argc, argv, &graphics);
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        setSharedMicrogNativeSceneCallback(gpuCanvas, {});
        if (sceneSender) sceneSender->stop();
#endif
        destroySharedMicrogGpuCanvas(gpuCanvas);
        return status;
    }
    if (argc > 1 && std::strcmp(argv[1], "--microg-watchdog") == 0)
        return runMicrogWatchdog(argc, argv);
    if (webView) {
    const char *mode = argc > 1 ? argv[1] : "";
    const bool standalone = std::strcmp(mode, "--standalone") == 0;
    const bool preview = std::strcmp(mode, "--preview") == 0;
    const bool engine =
        !preview &&
        std::strcmp(mode, "--build-standalone") != 0 &&
        std::strcmp(mode, "--unpack-bundle") != 0 &&
        std::strcmp(mode, "--unpack-store-bundle") != 0 &&
        std::strcmp(mode, "--unpack-store-xapk") != 0;
    if (engine) {
        webView->initialize(argc, argv);
        NativeWebViewHooks hooks{&nativeWebViewGpuCheck(), &nativeWebViewInputSource(),
                                 &nativeWebViewTouchSender(), &nativeWebViewWheelSender(),
                                 &nativeWebViewProfileHandler()};
        webView->installHooks(&hooks);
    }
    // Apps run in --preview children of a WebView-capable parent, which shows their WebViews, or in a standalone app.
    if (standalone || preview)
        megler_set_webview_engine_version(webView->version(4), webView->version(5),
                                         webView->version(6), webView->version(7));
    megler_set_webview_available(standalone || preview);
    return runApplication(argc, argv, engine && !standalone);
    }
    return runApplication(argc, argv, false);
}
