#include <QCoreApplication>
#include <webenginecontext.h>

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <cstdio>
#include <cstring>

void initReportWebView(int argc, char **argv);
#define ACL_RUNTIME_ENTRY applicationEntry
#include "../application_entry.cpp"
#undef ACL_RUNTIME_ENTRY

namespace {
int engineCalls, applicationCalls, workerCalls, webViewFlagCalls, engineVersionCalls;
int nativeUiCalls;
int localeCalls, themeCalls;
int graphicsSentinel;
int expectedArgc;
char **expectedArgv;
bool expectedAvailable, expectedEngine, expectedWebView, expectWebViewCallback = true;
struct CefSubprocessExit {};
}

void megler_set_webview_available(bool available)
{
    assert(available == expectedWebView);
    ++webViewFlagCalls;
}

void installNativeWebViewGpuCheck(NativeWebViewHooks *hooks)
{
    assert(engineCalls == 1);
    assert(hooks && hooks->gpuCheck && hooks->inputSource && hooks->touchSender &&
           hooks->wheelSender && hooks->profileHandler);
}
void standalone_background_natives(bool enabled, void *, standalone_background_completion) { assert(!enabled); }
int runStandaloneBackground(int, char **) { ++workerCalls; return 0; }
void previewInstallThemeIcons() {}
bool previewSystemTheme(bool *dark, quint32 *accent) { *dark = true; *accent = 0xff123456; return true; }
void megler_set_locale(const char *locale)
{
    assert(QString::fromUtf8(locale) == RuntimeSettings::systemLocaleTag(QLocale::system()));
    ++localeCalls;
}
void megler_set_theme(uint32_t accent, bool dark)
{
    assert(accent == 0xff123456 && dark);
    ++themeCalls;
}
void megler_set_native_ui(bool enabled) { assert(!enabled); ++nativeUiCalls; }

extern "C" int cef_version_info(int entry) { assert(entry >= 4 && entry <= 7); return 40 + entry; }
void megler_set_webview_engine_version(int major, int minor, int build, int patch)
{
    assert(expectedWebView && major == 44 && minor == 45 && build == 46 && patch == 47);
    ++engineVersionCalls;
}

namespace Aurora { namespace WebView { namespace WebEngineContext {
void InitBrowser(int argc, char **argv, const std::vector<std::string> &args,
                 QMap<QString, QString> params, IEglContextDelegatePtr)
{
    assert(!QCoreApplication::instance());
    assert(QCoreApplication::testAttribute(Qt::AA_ShareOpenGLContexts));
    assert(argc == expectedArgc && argv == expectedArgv);
    assert(args == std::vector<std::string>{"--default-encoding=UTF-8"});
    assert(params.isEmpty());
    ++engineCalls;
    if (argc > 1 && std::strcmp(argv[1], "--type=renderer") == 0)
        throw CefSubprocessExit();
}
}}}

megler_gfx_host previewGraphics()
{
    megler_gfx_host host{};
    host.user = &graphicsSentinel;
    return host;
}
SharedMicrogGpuCanvas *createSharedMicrogGpuCanvas(
    megler_gfx_host *, bool (MEGLER_CB *)(void *, const void *, int, int, int),
    bool (MEGLER_CB *)(void *, uint32_t, int, int), void *)
{
    return nullptr;
}
void destroySharedMicrogGpuCanvas(SharedMicrogGpuCanvas *) {}
bool MEGLER_CB shared_microg_gpu_present_pixels(void *, const void *, int, int, int) { return false; }
bool shared_microg_gpu_frame_owner(uint64_t *, uint64_t *) { return false; }
uint64_t shared_microg_surface_epoch() { return 0; }
int shared_microg_worker_main(int, char **, const megler_gfx_host *graphics)
{
    assert(nativeUiCalls == 1 && localeCalls == 1 && themeCalls == 1);
    assert(qobject_cast<QGuiApplication *>(QCoreApplication::instance()));
    assert(QGuiApplication::platformName() == QLatin1String("minimal"));
    assert(QGuiApplication::allWindows().isEmpty());
    assert(graphics && graphics->user == &graphicsSentinel);
    ++workerCalls;
    return 0;
}
int runMicrogWatchdog(int, char **) { ++workerCalls; return 0; }
int runApplication(int argc, char **argv, bool available)
{
    assert(argc == expectedArgc && argv == expectedArgv);
    assert(available == expectedAvailable);
    assert(engineCalls == (expectedEngine ? 1 : 0));
    assert(webViewFlagCalls == (expectWebViewCallback ? 1 : 0));
    assert(engineVersionCalls == (expectedWebView ? 1 : 0));
    ++applicationCalls;
    return 0;
}

int main()
{
    for (const char *mode : {"", "--microg-service", "--type=renderer", "--preview",
                            "--standalone", "--build-standalone", "--unpack-bundle",
                            "--unpack-store-bundle", "--unpack-store-xapk",
                            "--shared-microg-worker", "--microg-watchdog", "--standalone-background"}) {
        char program[] = "manager";
        char argument[64];
        std::strcpy(argument, mode);
        char *argv[] = {program, argument, nullptr};
        expectedArgc = *mode ? 2 : 1;
        expectedArgv = argv;
        expectedAvailable = !*mode || std::strcmp(mode, "--microg-service") == 0;
        // A standalone app whose RPM got this CEF-linked binary starts the engine for its android.webkit.WebView.
        expectedEngine = expectedAvailable || std::strcmp(mode, "--standalone") == 0;
        const bool sharedMicrog = std::strcmp(mode, "--shared-microg-worker") == 0;
        expectedWebView = std::strcmp(mode, "--standalone") == 0 || std::strcmp(mode, "--preview") == 0 ||
                          sharedMicrog;
        engineCalls = applicationCalls = workerCalls = webViewFlagCalls = engineVersionCalls = nativeUiCalls = 0;
        localeCalls = themeCalls = 0;
        try {
            const NativeRuntimeWebView webView{initReportWebView, installNativeWebViewGpuCheck, cef_version_info};
            assert(applicationEntry(expectedArgc, argv, &webView) == 0);
            if (std::strcmp(mode, "--standalone-background") == 0 || std::strcmp(mode, "--shared-microg-worker") == 0 ||
                std::strcmp(mode, "--microg-watchdog") == 0)
                assert(workerCalls == 1 && engineCalls == 0 && applicationCalls == 0 &&
                       webViewFlagCalls == (sharedMicrog ? 1 : 0) &&
                       engineVersionCalls == (sharedMicrog ? 1 : 0));
            else
                assert(applicationCalls == 1);
            assert(nativeUiCalls == (std::strcmp(mode, "--shared-microg-worker") == 0 ? 1 : 0));
            assert(localeCalls == (sharedMicrog ? 1 : 0) && themeCalls == (sharedMicrog ? 1 : 0));
        } catch (const CefSubprocessExit &) {
            assert(std::strcmp(mode, "--type=renderer") == 0);
            assert(engineCalls == 1 && applicationCalls == 0 && workerCalls == 0 && webViewFlagCalls == 0);
        }
    }
    {
        char program[] = "runtime";
        char argument[] = "--standalone";
        char *argv[] = {program, argument, nullptr};
        expectedArgc = 2;
        expectedArgv = argv;
        expectedAvailable = expectedEngine = expectedWebView = expectWebViewCallback = false;
        engineCalls = applicationCalls = workerCalls = webViewFlagCalls = engineVersionCalls = 0;
        assert(applicationEntry(expectedArgc, argv, nullptr) == 0);
        assert(applicationCalls == 1 && engineCalls == 0 && webViewFlagCalls == 0);
    }
    std::puts("Report WebView startup ordering and worker isolation OK");
}
