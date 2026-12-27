#include "../error_log.h"
#include "../diagnostic_log.h"
#include "../memory_log_bus.h"
#include "../preview_gpu_metrics.h"
#include "../../core/include/megler.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <thread>
#include <sys/file.h>
#include <unistd.h>
#include <utime.h>

static void check(bool value, const char *description)
{
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}

static void coreLogSignalHandler(int)
{
    ErrorLog::sendCoreLine(MEGLER_LOG_ERROR, "core signal handler event");
}

static const char RemoteGpuSummary[] =
    "GPU Canvas performance: interval_ms=42 frames=1 failed=0 samples=1 producer_us=1 "
    "producer_max_us=1 qt_wait_us=1 qt_wait_max_us=1 readbacks=0 readback_samples=0 "
    "readback_us=0 readback_max_us=0";

static const char FullGpuSummary[] =
    "GPU Canvas performance: interval_ms=3000 frames=240 failed=2 samples=15 "
    "producer_us=123456 producer_max_us=24000 qt_wait_us=9876 qt_wait_max_us=4500 "
    "readbacks=12 readback_samples=1 readback_us=789 readback_max_us=789 "
    "readback_flush=3 readback_filter=4 readback_self=2 readback_gl_us=600 "
    "readback_convert_us=189 readback_present=3 "
    "pixel_submit_samples=1 pixel_submit_us=3000 pixel_submit_max_us=3000 "
    "filter_fallback_mode=1 filter_fallback_blend=2 filter_fallback_self=3 "
    "filter_fallback_gles=4 filter_fallback_invalid=5 filter_draw_errors=6 "
    "readback_cache_flush=0 readback_cache_filter=7 readback_cache_self=1 readback_cache_present=2";

class Identity : public QDBusVirtualObject
{
public:
    bool managerChild = false;
    QString introspect(const QString &) const override { return QString(); }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        if (message.member() != QLatin1String("IdentifyByBusName")) return false;
        const QDBusReply<QString> manager = connection.interface()->serviceOwner(
            QStringLiteral("ru.androidcompatibilitylayer.appmanager"));
        const bool isManager = manager.isValid() && message.arguments().size() == 1 &&
            message.arguments().first().toString() == manager.value();
        connection.send(message.createReply(QVariantList()
            << (isManager || managerChild ? QStringLiteral("/usr/bin/ru.androidcompatibilitylayer.appmanager")
                          : QStringLiteral("/usr/bin/ru.androidcompatibilitylayer.Android0123456789abcdef01234567"))
            << QStringLiteral("test-key")));
        return true;
    }
};

int main(int argc, char **argv)
{
    if (argc == 2 && QByteArray(argv[1]) == "--embedded-overlay-rules") {
        QCoreApplication app(argc, argv);
        QString error;
        check(ErrorLog::initialize(QStringLiteral("Android App Manager"), &error) &&
              ErrorLog::setDetailedEnabled(true, &error), "initialize overlay rules");
        const char *events[][2] = {
            {"Store helper: browsing cancellation requested", "Store: stop browsing requested"},
            {"Store helper: browsing canceled", "Store: browsing stopped"},
            {"Store helper: download cancellation requested", "Store: cancel requested"},
            {"Store helper: forcing canceled download to stop", "Store: forcing download to stop"},
            {"Store helper: download canceled", "Store: download canceled"},
            {"Store helper: canceled download cleanup failed", "Store: cleanup failed"},
            {"Store helper: update check cancellation requested", "Store: stop check requested"},
            {"Store helper: update check canceled", "Store: update check stopped"},
            {"Store helper: download pause requested", "Store: download pause requested"},
            {"Store helper: download resume requested", "Store: download resume requested"},
            {"Store helper: popular cache reused", "Store: popular cache reused"},
            {"Store helper: popular refresh requested", "Store: popular refresh requested"},
            {"Store helper: search replaces popular", "Store: search replaces popular"},
            {"Store helper: browsing during download", "Store: browsing during download"},
            {"Store helper: checking updates during download", "Store: checking updates during download"},
            {"Google services provider: none", "Google services: provider none"},
            {"Google services provider: microg", "Google services: provider microG"},
            {"Native WebView: Android User-Agent selected", "Android WebView: Android User-Agent"},
            {"ACL graphics: SurfaceControl follows SurfaceView", "Graphics: SurfaceControl follows SurfaceView"},
            {"Native scene SurfaceView: first GPU frame captured", "SurfaceView: GPU frame captured"},
            {"Native scene SurfaceView: GPU control clip requested", "SurfaceView: GPU control clip requested"},
            {"Native scene SurfaceView: stale frame dropped; requesting another frame", "SurfaceView: stale frame dropped"},
            {"Native scene SurfaceView: clear outside SurfaceView kept app drawing", "SurfaceView: clear outside surface ignored"},
            {"Native scene composed frame probe: embedded-scene 2000x1132 non-black 0.0% saved no", "Scene: composed frame probe"},
            {"ld: shared library load refused: libaida_opencl.so: could not set code page protections", "Runtime: native library page protection failed"},
            {"Native scene SurfaceView: EGL displays do not match", "SurfaceView: EGL display mismatch"},
            {"Native scene SurfaceView: unsupported partial control clipping", "SurfaceView: unsupported control clip"},
            {"Native scene SurfaceView: control clipping supported again", "SurfaceView: control clip supported"},
            {"ACL runtime: app process inherited shared libraries", "Runtime: process inherited shared libraries"},
            {"ACL display: built-in display category resolved", "Display: built-in category exposes main screen"},
            {"ACL display: main display type is internal", "Display: main screen is internal"},
            {"ACL NFC: NDEF message parsed", "NFC: NDEF message parsed"},
            {"ACL NFC: tag metadata available", "NFC: tag metadata available"},
            {"ACL NFC: reader available", "NFC: reader available"},
            {"Native WebView: waiting for browser startup", "Android WebView: waiting for browser"},
            {"Native WebView: startup ready", "Android WebView: browser ready"},
            {"Native WebView: sign-in browser resumed", "Google sign-in: foreground WebView resumed"},
            {"Native WebView: startup timed out", "Android WebView: startup failed"},
            {"Native WebView: per-view setting ignored: JavaScriptEnabled", "Android WebView: system profile retained"},
            {"Native WebView: system profile unavailable", "Android WebView: system profile unavailable"},
            {"Native WebView: Aurora provider selected", "Android WebView: Aurora provider active"},
            {"Native cookie operation completed", "Android WebView: cookie operation completed"},
            {"Native cookie operation failed", "Android WebView: cookie/profile operation failed"},
            {"Native WebView: unsupported CEF cookie ABI 126.0.1, Chromium 126.0.6478", "Android WebView: cookie/profile operation failed"},
            {"Native WebView: CEF cookie store not ready after 4000 ms", "Android WebView: cookie/profile operation failed"},
            {"Native WebView: waiting for CEF cookie store", "Android WebView: waiting for CEF cookie store"},
            {"Native WebView: CEF cookie store ready after 300 ms", "Android WebView: waiting for CEF cookie store"},
            {"Native WebView: CEF cookie store not accepting setCookie yet, retrying", "Android WebView: cookie store busy, retrying"},
            {"Native WebView: CEF cookie setCookie accepted after 300 ms retry", "Android WebView: cookie retry succeeded"},
            {"Native WebView: CEF cookie store refused setCookie for 4000 ms", "Android WebView: cookie/profile operation failed"},
            {"Native WebView: native IME editor connected", "Android WebView: native keyboard connected"},
            {"Native WebView: system keyboard requested after focus", "Android WebView: keyboard requested after focus"},
            {"Native WebView: system keyboard visible", "Android WebView: system keyboard visible"},
            {"Native WebView: editor input rejected", "Android WebView: input rejected"},
            {"Native WebView: navigation callback failed or timed out", "Android WebView: navigation callback failed"},
            {"Native WebView: POST form submit observed", "Android WebView: POST form submit observed"},
            {"Native WebView: GET form submit observed", "Android WebView: GET form submit observed"},
            {"Native WebView: page observer active", "Android WebView: page observer active"},
            {"Native WebView: trusted page click observed", "Android WebView: page click observed"},
            {"Native WebView: page JavaScript error", "Android WebView: page JavaScript error"},
            {"Native WebView: page promise rejected", "Android WebView: page promise rejected"},
            {"Native WebView: page resource failed after click", "Android WebView: page resource failed"},
            {"Native WebView: page request observer unavailable", "Android WebView: request observer unavailable"},
            {"Native WebView: page fetch response status 503", "Android WebView: page request failed"},
            {"Native WebView: main document load started", "Android WebView: main document load started"},
            {"Native WebView: main document load finished status 200", "Android WebView: main document load finished"},
            {"Native WebView: main document load failed -105", "Android WebView: main document load failed"},
            {"Native WebView: navigation intercepted by Android", "Android WebView: navigation intercepted"},
            {"Native WebView: navigation rejected by scheme filter", "Android WebView: scheme rejected"},
            {"Native WebView: redirect allowed", "Android WebView: redirect allowed"},
            {"Native WebView: navigation allowed", "Android WebView: navigation allowed"},
            {"Native WebView: diag navigation decision android=1 allowed=1 ms=12 result=0", "Android WebView: navigation blocked"},
            {"Native WebView: diag page script missing; injecting after load", "Android WebView: page script not injected"},
            {"Native WebView: diag tab requested https://consent.youtube.com/save gesture=1 view=3 own=3 match=1", "Android WebView: popup/tab requested"},
            {"Native WebView: diag after click +15s loading=1 progress=0.1 url=https://consent.youtube.com/m?~", "Android WebView: still loading 15 s after click"},
            {"Native WebView: androidx.webkit glue unavailable for this provider", "Android WebView: androidx features unavailable"},
            {"Native WebView: androidx.webkit WebMessageListenerBoundaryInterface.onPostMessage failed", "Android WebView: androidx callback failed"},
            {"ACL native-ime: native dialog editor opened", "Native IME: dialog editor opened"},
            {"ACL native-ime: app editor opened", "Native IME: app field open"},
            {"ACL native-ime: Aurora field icon shown", "Native IME: Aurora field icon"},
            {"ACL native-ime: unmapped field icon hidden", "Native IME: unmapped field icon hidden"},
            {"ACL native-ime: app editor closed", "Native IME: app field closed"},
            {"ACL native-ime: Android closed editor with pending input", "Native IME: closed with pending input"},
            {"ACL native-ime: Compose text overlay opened", "Native IME: Compose field open"},
            {"ACL native-ime: Compose text overlay closed", "Native IME: Compose field closed"},
            {"ACL native-ime: text acknowledged", "Native IME: text acknowledged"},
            {"ACL native-ime: concurrent edit rebased", "Native IME: concurrent edit rebased"},
            {"ACL native-ime: Compose text acknowledged", "Native IME: Compose text acknowledged"},
            {"ACL native-ime: Compose concurrent edit rebased", "Native IME: Compose edit rebased"},
            {"ACL native-ime: Compose overlay fallback: focused editor semantics unavailable", "Native IME: Compose fallback"},
            {"ACL native-ime: Compose editor action failed", "Native IME: Compose action failed"},
            {"ACL native-ime: Compose overlay update failed", "Native IME: Compose update failed"},
            {"ACL native-ime: editor action failed", "Native IME: editor action failed"},
            {"ACL text selection: fallback preserves requested range", "Text selection: fallback range preserved"},
            {"ACL text selection: fallback classification has no actions", "Text selection: fallback classification"},
            {"ACL ime: Android key dispatch active", "IME: Android key dispatch active"},
            {"ACL ime: Android cursor update received", "IME: Android cursor update received"},
            {"ACL ime: Android selection update received", "IME: Android selection update received"},
            {"ACL ime: Android composition update received", "IME: Android composition update received"},
            {"ACL store: embedded frame received", "Store: embedded frame received"},
            {"I/MeglerResources: ACL resources: entry choice cache hit", "Resources: entry choice cache hit"},
            {"Standalone splash: waiting for the first scene frame", "Splash: waiting for scene"},
            {"Standalone splash: first scene frame presented", "Splash: scene presented"},
            {"Splash icon: APK icon rendered", "Splash icon: APK rendered"},
            {"Splash icon: APK rendering failed; using installed icon", "Splash icon: installed fallback"},
            {"Splash icon: library icon rendered", "Splash icon: library rendered"},
            {"Splash icon: library icon rendering failed; using installed icon", "Splash icon: installed fallback"},
            {"Library icons: Aurora filter applied", "Library: Aurora icon filter applied"},
            {"Library icons: Aurora filter failed; showing original", "Library: icon filter failed"},
            {"Embedded native scene: ordered commands received", "Embedded scene: commands received"},
            {"Embedded native scene: GPU texture copied to a GBM resource", "Embedded scene: GPU GBM copy active"},
            {"gfx: scene snapshots and bitmap copy-on-write active", "Scene: frame snapshots and bitmap COW active"},
            {"Embedded native scene texture omitted:", "Embedded scene: texture omitted"},
            {"Embedded scene resource rejected:", "Embedded scene: resource rejected"},
            {"Native scene could not import a texture into the current GLES context:", "Embedded scene: texture import failed"},
            {"SurfaceView GPU frame rejected for layer", "SurfaceView: GPU frame rejected"},
            {"Native scene semantics: View metadata available", nullptr},
            {"Native scene: semantic PageHeader ready", nullptr},
            {"Native scene: control text ownership linked", "Native scene: control text ownership linked"},
            {"Native scene: Silica widget BusyIndicator active", "Native scene: Silica widget BusyIndicator active"},
            {"Native scene: Silica widget ProgressBar active", "Native scene: Silica widget ProgressBar active"},
            {"Native scene: Silica widget ProgressCircle active", "Native scene: Silica widget ProgressCircle active"},
            {"Native scene: Aurora AppBar panel active", nullptr},
            {"Native scene: panel text themed", nullptr},
            {"Native scene: panel icon themed", nullptr},
            {"Native scene: panel press highlight active", nullptr},
            {"PullToRefresh: Android target recognized", nullptr},
            {"PullToRefresh: touch mirrored", nullptr},
            {"PullToRefresh: Aurora offscreen ready", nullptr},
            {"PullToRefresh: offscreen render failed", "PullToRefresh: render failed"},
            {"PullToRefresh: Aurora offscreen unavailable", "PullToRefresh: Aurora unavailable"},
            {"PullToRefresh: target lost or ambiguous", "PullToRefresh: target lost or ambiguous"},
            {"PullToRefresh: Android busy on", nullptr},
            {"PullToRefresh: Android busy off", nullptr},
            {"Bandcamp refresh: native indicator recorded with Android fallback", nullptr},
            {"Bandcamp refresh: Silica BusyIndicator active", nullptr},
            {"Cover media: state received", nullptr},
            {"Cover media: metadata received", nullptr},
            {"Cover media: key sent", nullptr},
            {"Cover media: previous key sent", nullptr},
            {"Cover: system preview requested", "Cover: system preview requested"},
            {"Cover media: key queued", nullptr},
            {"ACL notification cover: public data updated", "Notification cover: public data updated"},
            {"ACL notification cover: public data removed", "Notification cover: public data removed"},
            {"SHORTCUTS launch dispatched", "SHORTCUTS launch dispatched"},
            {"SHORTCUTS launch rejected", "SHORTCUTS launch rejected"},
            {"SHORTCUTS launch failed", "SHORTCUTS launch failed"},
            {"SHORTCUTS main looper unavailable", "SHORTCUTS main looper unavailable"},
            {"SHORTCUTS polling stopped", "SHORTCUTS polling stopped"},
            {"ACL aurora-menu: opened", "Aurora menu: opened"},
            {"ACL aurora-menu: command selected", "Aurora menu: command selected"},
            {"ACL aurora-menu: closed", "Aurora menu: closed"},
            {"ACL aurora-menu: app bar styled", "Aurora menu: app bar styled"},
            {"ACL aurora-appbar: gesture started", "Aurora app bar: gesture started"},
            {"ACL aurora-appbar: action selected", "Aurora app bar: action selected"},
            {"ACL aurora-appbar: gesture cancelled", "Aurora app bar: gesture cancelled"},
            {"ACL aurora-compose-appbar: native ready", "Compose app bar: native ready"},
            {"ACL aurora-compose-appbar: native action", "Compose app bar: native action"},
            {"ACL aurora-compose-appbar: native failed", "Compose app bar: Android fallback"},
            {"ACL aurora-compose-appbar: native timed out", "Compose app bar: native timeout; Android fallback"},
            {"ACL aurora-compose-appbar: native update failed", "Compose app bar: native update failed; Android fallback"},
            {"ACL aurora-compose-appbar: native model too large", "Compose app bar: model too large; Android fallback"},
            {"ACL aurora-appbar: native ready", "Aurora app bar: native ready"},
            {"ACL aurora-appbar: native ready, Android drawing suppressed", "Aurora app bar: Android drawing suppressed"},
            {"ACL aurora-appbar: native ready (AppCompat), Android drawing suppressed", "Aurora app bar: AppCompat drawing suppressed"},
            {"ACL aurora-appbar: native action", "Aurora app bar: native action"},
            {"ACL aurora-appbar: native action touch point recorded", "Aurora app bar: popup touch point recorded"},
            {"ACL aurora-appbar: mapped theme icon", "Aurora app bar: mapped native icon"},
            {"Native UI: Aurora AppBar restored after popup", "Aurora app bar: restored after popup"},
            {"Native UI: Aurora AppBar restored on return", "Aurora app bar: restored on return"},
            {"Native UI: Aurora AppBar gesture coordinates mapped", "Aurora app bar: rotated gesture mapped"},
            {"Native UI: Aurora AppBar gesture coordinate space unavailable", "Aurora app bar: gesture space unavailable"},
            {"ACL aurora-appbar: native failed", "Aurora app bar: native failed; Android fallback"},
            {"ACL aurora-appbar: native timed out", "Aurora app bar: native timeout; Android fallback"},
            {"ACL aurora-appbar: native update failed", "Aurora app bar: native update failed; Android fallback"},
            {"ACL aurora-appbar: icon unavailable", "Aurora app bar: icon unavailable; Android fallback"},
            {"ACL aurora-appbar: native model too large", "Aurora app bar: native model too large; Android fallback"},
            {"ACL aurora-appbar: overflow bottom", "Aurora app bar: overflow near finger"},
            {"Embedded GPU DMA-BUF frame imported and acknowledged; frame readback is disabled", "Embedded GPU: frame imported"},
            {"Embedded GPU transport unavailable; CPU fallback remains active:", "Embedded GPU: CPU fallback"},
            {"Embedded GPU channel unavailable; using CPU presentation:", "Embedded GPU: CPU fallback"},
            {"Embedded GPU DMA-BUF presentation unavailable; using CPU Canvas:", "Embedded GPU: CPU fallback"},
            {"Embedded GPU presentation unavailable; using CPU fallback:", "Embedded GPU: CPU fallback"},
            {"Embedded GPU frame import failed; using CPU fallback:", "Embedded GPU: CPU fallback"},
            {"Embedded GPU frame rejected; using CPU fallback:", "Embedded GPU: CPU fallback"},
            {"RPM icon style: render failed", "RPM icon style: render failed"},
            {"RPM icon style: translucent white artwork rendered", "RPM icon style: translucent white artwork rendered"},
            {"RPM icon style: opacity levels applied", "RPM icon style: opacity levels applied"},
            {"RPM icon style: white elements removed", "RPM icon style: white elements removed"},
            {"RPM icon style: white backing zoomed", "RPM icon style: white backing zoomed"},
            {"RPM icon style: gradient grouped", "RPM icon style: gradient grouped"},
            {"RPM icon style: independent components", "RPM icon style: independent components"},
            {"I/Megler: Store icon style: ready", "Store icon style: ready"},
            {"I/Megler: Store icon style: rendered", "Store icon style: rendered"},
            {"I/Megler: Store icon style: opacity levels applied", "Store icon style: opacity levels applied"},
            {"I/Megler: Store icon style: white elements removed", "Store icon style: white elements removed"},
            {"I/Megler: Store icon style: white backing zoomed", "Store icon style: white backing zoomed"},
            {"I/Megler: Store icon style: gradient grouped", "Store icon style: gradient grouped"},
            {"I/Megler: Store icon style: independent components", "Store icon style: independent components"},
            {"W/Megler: Store icon style: unavailable (PRIVATE)", "Store icon style: unavailable"},
            {"W/Megler: Store icon style: original retained (PRIVATE https://PRIVATE/icon)", "Store icon style: original retained"},
            {"Compose graphics-layer tint filters use Aurora accent; alpha and blend mode preserved", "Aurora Compose: graphics-layer tint"},
            {"ACL aurora-style: list selector native recorded", "Aurora style: list selector native recorded"},
            {"ACL aurora-style: activated imagebutton native recorded", "Aurora style: activated imagebutton native recorded"},
            {"ACL aurora-style: native menu requested", "Aurora style: native menu requested"},
            {"ACL aurora-style: native menu anchored at touch point", "Aurora style: native menu at touch point"},
            {"ACL aurora-style: native menu anchored", "Aurora style: native popup menu anchored"},
            {"ACL aurora-style: native gesture menu requested", "Aurora style: native gesture menu requested"},
            {"ACL aurora-style: native compose menu requested", "Aurora style: native Compose menu requested"},
            {"ACL aurora-style: Android Compose menu hidden while native model settles",
             "Aurora style: Android Compose menu hidden before native menu"},
            {"ACL aurora-style: native compose menu model refresh capped at 10 Hz",
             "Aurora style: native menu updates capped at 10 Hz"},
            {"ACL aurora-style: app profile active: ru.fourpda.client 1.9.43, 2 widget classes", "App profile: active"},
            {"ACL aurora-style: app profile skipped: ru.fourpda.client versionCode 10944 is not the profiled 10943",
             "App profile: other version, Android kept"},
            {"ACL aurora-style: app profile checkbox native drawn: ru.fourpda.client.Widgets$CheckboxView",
             "App profile: checkbox native"},
            {"ACL aurora-style: app profile checkbox text native drawn: ru.fourpda.client.Widgets$CheckboxTextView",
             "App profile: checkbox row native"},
            {"ACL aurora-style: compose menu model: nodes=8 panes=1 containers=2 rejected=0 rows=2",
             "Aurora style: Compose menu model updated"},
            {"ACL aurora-style: compose menu waiting for actions", "Aurora style: Compose menu waiting for actions"},
            {"ACL aurora-style: popup menu opened id=37 rows=2", "Aurora style: popup menu opened"},
            {"ACL aurora-style: native compose menu anchored at touch point", "Aurora style: Compose menu at touch point"},
            {"ACL aurora-style: compose menu scroll requested", "Aurora style: Compose menu scrolled"},
            {"ACL aurora-style: compose menu scroll refused", "Aurora style: Compose menu scroll refused"},
            {"ACL aurora-style: compose menu kept Android: scrollable menu", "Aurora style: Compose menu kept Android"},
            {"ACL aurora-style: native menu icons requested", "Aurora style: native menu icons requested"},
            {"ACL aurora-style: native context menu requested", "Aurora style: native context menu requested"},
            {"ACL aurora-style: native dialog requested", "Aurora style: native dialog requested"},
            {"ACL aurora-style: native dialog icon requested", "Aurora style: native dialog icon requested"},
            {"ACL aurora-style: native time picker requested", "Aurora style: native time picker requested"},
            {"ACL aurora-style: native time picker close requested", "Aurora style: native time picker close requested"},
            {"ACL aurora-style: native date picker requested", "Aurora style: native date picker requested"},
            {"ACL aurora-style: native date picker close requested", "Aurora style: native date picker close requested"},
            {"ACL aurora-style: native toast requested", "Aurora style: native toast requested"},
            {"ACL aurora-style: native toast close requested", "Aurora style: native toast close requested"},
            {"ACL aurora-style: native progress dialog requested", "Aurora style: native progress dialog requested"},
            {"ACL aurora-style: native progress dialog close requested", "Aurora style: native progress dialog close requested"},
            {"ACL aurora-style: native dialog choices requested", "Aurora style: native dialog choices requested"},
            {"ACL aurora-style: native menu close requested", "Aurora style: native menu close requested"},
            {"ACL aurora-style: native context menu close requested", "Aurora style: native context menu close requested"},
            {"ACL aurora-style: native dialog close requested", "Aurora style: native dialog close requested"},
            {"ACL aurora-style: native appcompat dialog requested", "Aurora style: native AppCompat dialog requested"},
            {"ACL aurora-style: native appcompat dialog icon requested", "Aurora style: native AppCompat dialog icon"},
            {"ACL aurora-style: native appcompat dialog choices requested", "Aurora style: native AppCompat dialog choices"},
            {"ACL aurora-style: native appcompat dialog close requested", "Aurora style: native AppCompat dialog closed"},
            {"ACL aurora-style: native appcompat dialog unavailable", "Aurora style: native AppCompat dialog unavailable"},
            {"ACL aurora-style: appcompat dialog kept Android: links", "Aurora style: AppCompat dialog kept Android"},
            {"ACL aurora-style: native compose dialog requested", "Aurora style: native Compose dialog requested"},
            {"ACL aurora-style: native compose dialog choices requested", "Aurora style: native Compose dialog choices"},
            {"ACL aurora-style: native compose dialog close requested", "Aurora style: native Compose dialog closed"},
            {"ACL aurora-style: native compose dialog unavailable", "Aurora style: native Compose dialog unavailable"},
            {"ACL aurora-style: compose dialog kept Android: editor", "Aurora style: Compose dialog kept Android"},
            {"ACL aurora-style: switchcompat hook ready", "Aurora style: SwitchCompat hook ready"},
            {"ACL aurora-style: switchcompat native", "Aurora style: SwitchCompat native"},
            {"ACL aurora-style: switchcompat kept Android: on/off text", "Aurora style: SwitchCompat kept Android"},
            {"ACL aurora-style: material progress hook ready", "Aurora style: Material progress hook ready"},
            {"ACL aurora-style: material progress native requested: circle", "Aurora style: Material progress native requested"},
            {"ACL aurora-style: material progress kept Android: right-to-left track", "Aurora style: Material progress kept Android"},
            {"ACL aurora-style: button subclass override", nullptr},
            {"ACL aurora-style: text field subclass override", "Aurora style: text field subclass override"},
            {"ACL aurora-style: compound button subclass override", "Aurora style: compound button subclass override"},
            {"ACL aurora-style: seekbar subclass override", "Aurora style: seekbar subclass override"},
            {"ACL aurora-style: seekbar silica geometry", "Aurora style: seekbar silica geometry"},
            {"ACL aurora-style: controls silica geometry", "Aurora style: controls silica geometry"},
            {"ACL aurora-style: choice silica geometry", "Aurora style: choice silica geometry"},
            {"ACL aurora-style: switch silica geometry", "Aurora style: switch silica geometry"},
            {"ACL aurora-style: spinner silica geometry", "Aurora style: spinner silica geometry"},
            {"ACL aurora-style: text field silica geometry", "Aurora style: text field silica geometry"},
            {"ACL aurora-style: spinner subclass override", "Aurora style: spinner subclass override"},
            {"ACL aurora-style: imagebutton subclass override", "Aurora style: imagebutton subclass override"},
            {"ACL aurora-style: togglebutton subclass override", "Aurora style: togglebutton subclass override"},
            {"ACL aurora-style: checked text subclass override", "Aurora style: checked text subclass override"},
            {"ACL aurora-style: Compose control draw hook ready", "Aurora Compose controls: draw hook ready"},
            {"ACL aurora-style: Compose control hook unavailable: draw scope class missing or unloadable", "Aurora Compose controls: draw scope class missing or unloadable"},
            {"ACL aurora-style: Compose control hook unavailable: hook registration failed", "Aurora Compose controls: hook registration failed"},
            {"ACL aurora-style: Compose control marker recorded", "Aurora Compose controls: native marker recorded"},
            {"ACL aurora-style: Compose control Android fallback", "Aurora Compose controls: Android fallback"},
            {"ACL aurora-style: Compose semantic controls ready: 2", "Aurora Compose semantic controls: found"},
            {"ACL aurora-style: Compose semantic control marker recorded", "Aurora Compose semantic controls: native marker recorded"},
            {"ACL aurora-style: Compose semantic controls Android fallback: semantics scan failed", "Aurora Compose semantic controls: Android fallback"},
            {"ACL aurora-style: Compose semantic controls missed by frame check", "Aurora Compose semantic controls: missed by frame check"},
            {"Native scene: Compose semantic control fallback accepted", "Native scene: Compose semantic control native"},
            {"ACL aurora-style: switch subclass override", "Aurora style: switch subclass override"},
            {"ACL aurora-style: linear progress subclass override", "Aurora style: linear progress subclass override"},
            {"ACL aurora-style: popup surface drawn", "Aurora style: popup surface drawn"},
            {"ACL aurora-style: popup item highlight drawn", "Aurora style: popup item highlight"},
            {"ACL aurora-style: toast surface drawn", "Aurora style: toast surface drawn"},
            {"ACL aurora-style: vector rtl mirrored", "Aurora style: vector RTL mirrored"},
            {"ACL theme-icon: platform resource resolved", "Aurora icons: resource resolved"},
            {"ACL theme-icon: system resource unavailable", "Aurora icons: resource unavailable"},
            {"ACL theme-icon: invalid platform resource reference", "Aurora icons: invalid resource"},
            {"gfx: Aurora Canvas preserves application colors", "Aurora Canvas: original colors"},
            {"ACL native-font: Aurora font active", "Aurora font: active"},
            {"ACL system-font: system font links active (30)", "Aurora fonts: system links active"},
            {"ACL system-font: system font unavailable: /system/fonts/test", "Aurora fonts: system font unavailable"},
            {"ACL system-font: system font links invalid", "Aurora fonts: invalid system links"},
            {"ACL system-font: font link manifest unavailable", "Aurora fonts: manifest unavailable"},
            {"Overscroll edge visuals suppressed", "Aurora: overscroll visuals off"},
            {"System foreground and control roles use neutral palettes", "Aurora style: neutral system roles"},
            {"Back preview: current CPU frame", "Back preview: current CPU frame"},
            {"Back preview: history push", "Back preview: history push"},
            {"Back preview: history pop", "Back preview: history pop"},
            {"Back preview: Compose navigation observer ready", "Back preview: Compose observer ready"},
            {"Back preview: Compose navigation not identified", "Back preview: Compose stack unavailable"},
            {"Back preview: Compose navigation hook unavailable", "Back preview: Compose hook unavailable"},
            {"Back preview: Compose navigation unavailable", "Back preview: Compose observer unavailable"},
            {"Back preview: Compose navigation observer stopped", "Back preview: Compose observer stopped"},
            {"Back preview: Compose navigation ambiguous", "Back preview: multiple Compose stacks"},
            {"Back preview: synthetic glass fallback", "Back preview: synthetic glass fallback"},
            {"Back preview: synthetic glass fade started", "Back preview: glass fade started"},
            {"Orientation transition: waiting for new frame", "Orientation: waiting for new frame"},
            {"Orientation transition: new frame ready", "Orientation: new frame ready"},
            {"Back gesture: app requested background", "Back gesture: app requested background"},
            {"Back gesture: minimize requested", "Back gesture: minimize requested"},
            {"Back gesture: window deactivated", "Back gesture: window deactivated"},
            {"Back gesture: window reactivated", "Back gesture: window reactivated"},
            {"Back gesture: window is still active after minimize request", "Back gesture: window still active"},
            {"Embedded preview: returning to manager after Android Back.", nullptr},
            {"ACL microphone: started", "Microphone: started"},
            {"ACL microphone: first PCM", "Microphone: first PCM"},
            {"ACL microphone: start failed", "Microphone: start failed"},
            {"ACL microphone: input stopped", "Microphone: input stopped"},
            {"ACL microphone: stopped", "Microphone: stopped"},
            {"ACL microphone: permission denied", "Microphone: permission denied"},
            {"ACL GPU: Android renderer Adreno (TM) 530 (host: PRIVATE)", "Graphics: Adreno model reported to apps"},
            {"ACL JNI: running dependency initializer PRIVATE for PRIVATE", "JNI: running dependency initializer"},
            {"ACL package: registered split components", "Package: split components registered"},
            {"ACL linker: guest executable metadata available", "Linker: guest executable metadata ready"},
            {"ACL state: restored TextView parcel", "Saved state: TextView parcel restored"},
            {"ACL resources: resolved text array in subclass", "Resources: text array resolved"},
            {"ACL EGL: reported window size before swap", "EGL: new window size before swap"},
            {"ACL OpenSL ES: enforced player buffer queue capacity", "OpenSL ES: buffer queue limit active"},
            {"ACL OpenSL ES: created a microphone recorder", "OpenSL ES: microphone recorder created"},
            {"ACL audio: buffer completion before reading the next buffer", "Audio: ordered buffer callback"},
            {"ACL audio: delivered a playback position notification", "Audio: playback position notified"},
            {"ACL input: queued events during Java array allocation", "Input: accepted events during allocation"},
            {"ACL input: created a pointer event with Android metadata", "Input: pointer event metadata recorded"},
            {"ACL input: mapped text to virtual keyboard events", "Input: virtual keyboard mapped text"},
            {"ACL input: forwarded physical keyboard key events", "Input: physical keyboard keys forwarded to Android"},
            {"ACL content: dispatched a batch of local observer changes", "Content: observer change batch delivered"},
            {"ACL content: opened a cancellation-aware descriptor", "Content: descriptor opened with cancellation API"},
            {"ACL WebView: kept the active provider when another guest process configured WebView", "WebView: ignored another guest process's setting"},
            {"ACL contacts: committed a change in the private guest store", "Contacts: private store write committed"},
            {"ACL input: a guest view consumed wheel scrolling", "Input: guest view handled wheel scrolling"},
            {"ACL input: restored an input event from a local Parcel", "Input: restored an event from Parcel"},
            {"ACL input: a guest view handled mouse hover", "Input: guest view handled mouse hover"},
            {"ACL input: queued native mouse motion", "Input: mouse motion queued for NativeActivity"},
            {"ACL input: forwarded a Java-window event to its native queue", "Input: event forwarded to a window's native queue"},
            {"ACL input: forwarded physical mouse buttons as Android SOURCE_MOUSE events", "Input: physical mouse buttons forwarded to Android"},
            {"ACL input: handled a guest context press", "Input: guest view handled a context press"},
            {"ACL intent: Aurora accepted a guest link", "Links: Aurora accepted an external launch request"},
            {"ACL interapp: activity result channel unavailable", "Interapp: result channel unavailable"},
            {"ACL interapp: Intent file written", "Interapp: Intent file written"},
            {"ACL interapp: Intent file read", "Interapp: Intent file read"},
            {"ACL interapp: activity request queued", "Interapp: activity request queued"},
            {"ACL interapp: activity result file written", "Interapp: activity result file written"},
            {"ACL interapp: Intent file write failed", "Interapp: Intent file could not be written"},
            {"hosted apps: com.example.service 1 runs inside com.example.client for its services", "Interapp: service package hosted in caller"},
            {"hosted apps: bound com.example.service/ExampleService: android.os.Binder", "Interapp: hosted service bound"},
            {"hosted apps: com.example.service/ExampleActivity opens inside com.example.client", "Interapp: hosted activity opened in caller"},
            {"gc: explicit collection completed alongside", "GC: explicit collection completed alongside"},
            {"gc: explicit collection alongside failed", "GC: explicit concurrent collection failed"},
            {"MOZ_CRASH: test crash reason", "Runtime: Gecko crash reason recorded"},
            {"ACL preferences: wrote a private snapshot outside the read lock", "Preferences: snapshot written"},
            {"ACL preferences: merged a shared snapshot outside the read lock", "Preferences: shared changes merged"},
            {"ACL bluetooth: restored a scan filter from Parcel", "Bluetooth: restored scan filter from Parcel"},
            {"ACL jobs: restored local run parameters from Parcel", "Jobs: restored local run parameters from Parcel"},
            {"ACL splits: loaded an isolated feature class scope", "APK: loaded isolated split classes"},
            {"ACL loader: app plugin class scope created", "Loader: app plugin class scope created"},
            {"ACL loader: ART DexFile cookie exposed", "Loader: ART DexFile cookie exposed"},
            {"dvm: DEX resolution cache uses lazy pages", "Loader: DEX cache uses lazy pages"},
            {"dvm: interface call cache allocated lazily", "Runtime: interface cache allocated lazily"},
            {"dvm: service class lookup cache active", "Runtime: service class lookup cached"},
            {"dvm: class member tables sized to their entries", "Runtime: class member tables compact"},
            {"dvm: method code item derived from instructions", "Runtime: method code metadata compact"},
            {"dvm: StringFactory constructor lookup cached", "Runtime: StringFactory lookup cached"},
            {"ACL intent: read a typed Parcelable array extra", "Intent: read typed Parcelable array extra"},
            {"ACL text widget: retained a custom action mode callback", "Text widget: retained custom action mode callback"},
            {"ACL SearchView: platform ids ready", "SearchView: platform ids ready"},
            {"ACL SearchView: platform ids missing", "SearchView: platform ids missing"},
            {"ACL lifecycle: hidden UI trim for 2 component(s)", "Lifecycle: dispatched hidden UI memory trim"},
            {"ACL lifecycle: waiting for a replacement activity after finish", "Lifecycle: waiting for replacement activity"},
            {"ACL GL debug: wrapped the existing GL/EGL driver", "GL: attached debug checks to the current driver"},
            {"ACL install: opened a guest install session", "Installer: opened guest install session"},
            {"ACL install: restored open guest install sessions", "Installer: restored unfinished downloads"},
            {"ACL install: inherited guest install session created", "Installer: inherited session created"},
            {"ACL install: preapproval unavailable before commit", "Installer: confirmation still required at commit"},
            {"ACL text selection: built entity configuration", "Text classifier: configured entity types"},
            {"ACL text selection: fallback has no link or language model", "Text classifier: empty link and language suggestions"},
            {"ACL resources: inflated a drawable at its current XML tag", "Resources: child drawable inflated"},
            {"ACL network: decoded Android network handle", "Network: handle decoded"},
            {"ACL socket: enabled host SO_REUSEPORT", "UDP: port sharing enabled"},
            {"ACL network: allocated a new default network identity", "Network: default link changed"},
            {"ACL network: dispatched a system connectivity broadcast", "Network: connectivity broadcast sent"},
            {"ACL network: selected a longest-prefix route", "Network: matched route prefix"},
            {"ACL network: reported active interface addresses and MTU", "Network: active link reported"},
            {"ACL network: reported active per-network DNS servers", "Network: active DNS servers reported"},
            {"ACL process: another app process exited alone", "Process: secondary process exited alone"},
            {"ACL input: listed a game controller as an Android input device", "Input: game controller listed"},
            {"ACL input: delivered a game controller key", "Input: game controller key delivered"},
            {"ACL bluetooth: waiting for the host radio state", "Bluetooth: waiting for radio state"},
            {"ACL bluetooth: discovery uses LE scan", "Bluetooth: discovery uses LE scan"},
            {"ACL bluetooth: restored an address from a parcel", "Bluetooth: address restored from parcel"},
            {"ACL intent: restored a filter from a local Parcel", "Intent: restored filter from Parcel"},
            {"ACL surface: window surface handed to app", "Graphics: window surface handed to app"},
            {"ACL runtime: background sampling reduced", "Runtime: background sampling reduced"},
            {"ACL native runtime: marker verified and dlopen succeeded", "Native runtime: ABI verified; dlopen succeeded"},
            {"ACL wifi: joined a network for the app", "Wi-Fi: network joined for app"},
            {"ACL wifi: restored link information from a local Parcel", "Wi-Fi: restored link information from Parcel"},
            {"ACL wifi: turned the radio for the app", "Wi-Fi: radio switched for app"},
            {"ACL speech: TextToSpeech bound the system engine", "Speech: TTS engine bound"},
            {"ACL speech: the host has no speech synthesis, so the engine has no voices", "Speech: no host voices"},
            {"ACL gfx: blurred a shape by its paint's BlurMaskFilter", "Graphics: BlurMaskFilter blurred"},
            {"ACL gfx: made a typeface from a font file", "Graphics: typeface loaded from file"},
            {"camera2ndk: the app's native code asked for the cameras: 2", "Camera NDK: camera list read"},
            {"ACL network: resolved through the active network handle", "Network: handle used for resolution"},
            {"ACL network: accepted the default bearer for a guest socket", "Network: socket accepted default bearer"},
            {"ACL network: recorded a guest default-bearer selection", "Network: guest bearer selection recorded"},
            {"ACL network: started a pollable host DNS query", "DNS: descriptor query started"},
            {"ACL network: opened DNS-SD on the active link", "Network: DNS-SD active link"},
            {"ACL network: WifiManager using the active Wi-Fi link address", "Wi-Fi: active link address"},
            {"ACL aurora-style: dialog choice platform drawn", "Aurora style: dialog choice platform"},
            {"ACL aurora-style: checked list item platform drawn", "Aurora style: checked list item platform"},
            {"ACL aurora-style: spinner list item platform drawn", "Aurora style: spinner list item platform"},
            {"ACL aurora-style: button platform drawn", nullptr},
            {"ACL background: nearest alarm wake armed", nullptr},
            {"ACL background: alarm wake started without window", nullptr},
            {"ACL background: alarm wake registration failed; periodic fallback", nullptr},
            {"ACL background: alarm wake cancellation failed; periodic fallback", nullptr},
            {"ACL background: alarm wake close timed out; periodic fallback", nullptr},
            {"ACL background: future alarm wake deferred; periodic fallback", nullptr},
        };
        for (const auto &event : events) {
            check(ErrorLog::clearCurrentLog(&error), "clear overlay between events");
            ErrorLog::record(QStringLiteral("Qt"), QString::fromLatin1(event[0]) + QStringLiteral(" PRIVATE"), false);
            if (!event[1]) {
                check(ErrorLog::overlayText().isEmpty(), "retired events do not enter test overlay");
                continue;
            }
            if (!ErrorLog::overlayText().contains(QString::fromLatin1(event[1])))
                std::fprintf(stderr, "Missing overlay event: %s\n", event[0]);
            check(ErrorLog::overlayText().contains(QString::fromLatin1(event[1])) &&
                  !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
                  "overlay reports fixed events without raw details");
        }
        check(ErrorLog::clearCurrentLog(&error), "clear slow frame trace");
        const QString slowFrame = QStringLiteral(
            "slow frame: run_ns=1000000000 id=17 start_ns=2000000000 draw_ns=2070000000 end_ns=2090000000"
            " wall_ms=90.000 cpu_ms=15.000 cpu_available=1 layout_ms=70.000 draw_ms=20.000"
            " layout_cpu_ms=5.000 draw_cpu_ms=10.000 wait_ms=30.000 monitor_ms=3.000"
            " host_ms=4.000 present_ms=2.000 samples=1 missed=0 suppressed=2 probe_ms=0.021");
        ErrorLog::record(QStringLiteral("Qt"), slowFrame + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(slowFrame),
              "reject slow-frame suffix in overlay and safe report");
        ErrorLog::record(QStringLiteral("controller stderr"), slowFrame.left(80), false);
        check(ErrorLog::overlayText().isEmpty(), "wait for complete slow-frame summary");
        ErrorLog::record(QStringLiteral("controller stderr"), slowFrame.mid(80) + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("UI #17: 90.000 ms, CPU 15.000 ms; layout 70.000, draw 20.000")) &&
              ErrorLog::report().contains(slowFrame), "retain numeric slow frame summary");
        check(ErrorLog::clearCurrentLog(&error), "clear raw stack probe");
        ErrorLog::record(QStringLiteral("controller stderr"),
                         QStringLiteral("slow frame stack: run_ns=1 id=17 at_ns=2050000000 phase=layout frames=1: PRIVATE.method\n"), false);
        check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(QStringLiteral("PRIVATE.method")),
              "raw slow frame stacks stay out of overlay and safe report");
        ErrorLog::record(QStringLiteral("Qt"), QString(slowFrame).replace(
                         QStringLiteral("cpu_available=1"), QStringLiteral("cpu_available=0")), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("CPU unavailable")), "do not present missing CPU clock as zero cost");
        check(ErrorLog::clearCurrentLog(&error), "clear frame text-call counter");
        ErrorLog::record(QStringLiteral("Qt"), slowFrame + QStringLiteral(" text_calls=17"), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("UI #17: 90.000 ms, CPU 15.000 ms; layout 70.000, draw 20.000; text calls 17")),
              "show optional text-call counter in the slow-frame overlay");
        const QString sched = QStringLiteral(
            "slow frame sched: run_ns=1000000000 id=17 voluntary=12 involuntary=3 minor_faults=40 major_faults=2");
        ErrorLog::record(QStringLiteral("Qt"), sched + QStringLiteral(" PRIVATE"), false);
        check(!ErrorLog::overlayText().contains(QStringLiteral("waits")) && !ErrorLog::report().contains(sched),
              "reject slow-frame scheduling suffix");
        ErrorLog::record(QStringLiteral("Qt"), sched, false);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "UI #17: 90.000 ms, CPU 15.000 ms; layout 70.000, draw 20.000; text calls 17;"
                  " waits 12, preempted 3, faults 40/2")) &&
              ErrorLog::report().contains(sched),
              "append slow-frame scheduling counts to the frame's overlay line");
        check(ErrorLog::clearCurrentLog(&error), "clear frame deadline counters");
        const QString budget = QStringLiteral(
            "frame budget: run_ns=1 start_ns=100 end_ns=5000000100 frames=240 over33ms=7 over50ms=2"
            " max_wall_ms=78.000 max_layout_ms=33.001 max_draw_ms=60.000 max_host_ms=50.000");
        ErrorLog::record(QStringLiteral("Qt"), budget + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(budget),
              "reject frame deadline suffix");
        ErrorLog::record(QStringLiteral("controller stderr"), budget.left(70), false);
        check(ErrorLog::overlayText().isEmpty(), "wait for complete frame deadline report");
        ErrorLog::record(QStringLiteral("controller stderr"), budget.mid(70) + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "UI budget: >33 ms 7/240, max 78.000 ms; layout 33.001, draw 60.000, host 50.000")) &&
              ErrorLog::report().contains(budget), "retain all-frame deadline counts in overlay and safe report");
        check(ErrorLog::clearCurrentLog(&error), "clear Back capture timing");
        ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("Back preview: snapshot_ms=12"), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("Back capture: 12 ms")),
              "show Back capture time in the test overlay");
        check(ErrorLog::clearCurrentLog(&error), "clear graphics frame probe");
        const QString gfxProbe = QStringLiteral(
            "gfx: frame-probe v=1 seq=17 status=queued start_ns=2000000000 end_ns=2090000000"
            " total_ns=90000000 cpu_ns=72000000 cpu_ok=1"
            " setup_ns=1000000 end_record_ns=2000000 prepare_ns=3000000 snapshot_ns=50000000"
            " lock_ns=4000000 busy_ns=20000000 validate_ns=3000000 publish_ns=7000000 inline_ns=0"
            " nodes=256 bitmaps=4 bitmap_bytes=4096 outline_bytes=64 root_bytes=320 prev_seq=16"
            " capacity=16 dropped=2 threshold_ns=50000000");
        ErrorLog::record(QStringLiteral("Qt"), gfxProbe + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(gfxProbe),
              "reject graphics probe with private suffix");
        ErrorLog::record(QStringLiteral("controller stderr"), gfxProbe.left(100), false);
        check(ErrorLog::overlayText().isEmpty(), "wait for complete graphics probe");
        ErrorLog::record(QStringLiteral("controller stderr"), gfxProbe.mid(100) + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "Gfx #17 queued: 90.00 ms, CPU 72.00 ms; snapshot 50.00 ms; lost 2")) &&
              ErrorLog::report().contains(gfxProbe), "retain phase timings and expose largest exclusive phase");
        check(ErrorLog::clearCurrentLog(&error), "clear graphics snapshot detail");
        const QString gfxSnapshot = gfxProbe + QStringLiteral(
            " snapshot_lock_ns=1000000 snapshot_writer_ns=2000000 snapshot_settle_ns=3000000");
        ErrorLog::record(QStringLiteral("Qt"), gfxSnapshot, false);
        check(ErrorLog::overlayText().contains(QStringLiteral("snap lock/writer/settle 1.00/2.00/3.00 ms")) &&
              ErrorLog::report().contains(gfxSnapshot), "snapshot detail reaches overlay and safe report");
        check(ErrorLog::clearCurrentLog(&error), "clear invalid snapshot detail");
        ErrorLog::record(QStringLiteral("Qt"), gfxSnapshot + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(gfxSnapshot),
              "snapshot detail rejects private suffix");
        check(ErrorLog::clearCurrentLog(&error), "clear GPU capture detail");
        const QString gfxCapture = gfxSnapshot + QStringLiteral(" snapshot_gpu_capture_ns=4000000");
        ErrorLog::record(QStringLiteral("Qt"), gfxCapture, false);
        check(ErrorLog::overlayText().contains(
                  QStringLiteral("snap lock/writer/settle 1.00/2.00/3.00 ms, GPU capture 4.00 ms")) &&
              ErrorLog::report().contains(gfxCapture), "current core probe with GPU capture reaches overlay");
        check(ErrorLog::clearCurrentLog(&error), "clear graphics CPU availability");
        ErrorLog::record(QStringLiteral("Qt"), QString(gfxProbe).replace(
                         QStringLiteral("cpu_ok=1"), QStringLiteral("cpu_ok=0")), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("CPU unavailable")),
              "missing graphics CPU time is not presented as zero cost");
        check(ErrorLog::clearCurrentLog(&error), "clear graphics wait attribution");
        ErrorLog::record(QStringLiteral("Qt"), QString(gfxProbe).replace(
                         QStringLiteral("snapshot_ns=50000000"), QStringLiteral("snapshot_ns=0")).replace(
                         QStringLiteral("busy_ns=20000000"), QStringLiteral("busy_ns=70000000")), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("wait 70.00 ms")),
              "previous-renderer wait is not attributed to snapshot work");
        for (const QString &invalid : {
                 QString(gfxProbe).replace(QStringLiteral("v=1"), QStringLiteral("v=2")),
                 QString(gfxProbe).replace(QStringLiteral("status=queued"), QStringLiteral("status=PRIVATE")),
                 QString(gfxProbe).replace(QStringLiteral("cpu_ok=1"), QStringLiteral("cpu_ok=2")),
                 QString(gfxProbe).replace(QStringLiteral("snapshot_ns=50000000"), QStringLiteral("snapshot_ns=-1")),
                 QString(gfxProbe).replace(QStringLiteral("capacity=16"), QStringLiteral("capacity=17")),
                 gfxProbe + QString(4096, QLatin1Char('0'))}) {
            check(ErrorLog::clearCurrentLog(&error), "clear invalid graphics probe");
            ErrorLog::record(QStringLiteral("Qt"), invalid, false);
            check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(invalid),
                  "reject unknown or malformed graphics wire data");
        }
        check(ErrorLog::clearCurrentLog(&error), "clear renderer frame probe");
        const QString gfxRender = QStringLiteral(
            "gfx: frame-render v=1 parent_seq=17 role=current seq=17 status=scene-submitted"
            " producer_end_ns=2090000000 start_ns=2092000000 replay_end_ns=2112000000 end_ns=2117000000"
            " total_ns=25000000 replay_ns=20000000 present_ns=5000000 cpu_ns=18000000 cpu_ok=1"
            " dispatch_ns=2000000 log_start_ns=2090000000 log_end_ns=2091000000 log_overlap_ns=1000000");
        ErrorLog::record(QStringLiteral("Qt"), gfxRender + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(gfxRender),
              "reject renderer probe with private suffix");
        ErrorLog::record(QStringLiteral("controller stderr"), gfxRender.left(90), false);
        check(ErrorLog::overlayText().isEmpty(), "wait for complete renderer probe");
        ErrorLog::record(QStringLiteral("controller stderr"), gfxRender.mid(90) + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "Render #17 current/Gfx #17 scene-submitted: queue 2.00, replay 20.00, present 5.00 ms; log overlap 1.00 ms")) &&
              ErrorLog::report().contains(gfxRender), "distinguish dispatch, execution and logger overlap");
        check(ErrorLog::clearCurrentLog(&error), "clear previous renderer probe");
        ErrorLog::record(QStringLiteral("Qt"), QString(gfxRender).replace(
                         QStringLiteral("role=current seq=17"), QStringLiteral("role=previous seq=16")), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("Render #16 previous/Gfx #17")),
              "previous renderer retains its own sequence and parent correlation");
        for (const QString &invalid : {
                 QString(gfxRender).replace(QStringLiteral("role=current"), QStringLiteral("role=PRIVATE")),
                 QString(gfxRender).replace(QStringLiteral("status=scene-submitted"), QStringLiteral("status=PRIVATE")),
                 QString(gfxRender).replace(QStringLiteral("dispatch_ns=2000000"), QStringLiteral("dispatch_ns=2.0")),
                 QString(gfxRender).replace(QStringLiteral("cpu_ok=1"), QStringLiteral("cpu_ok=2"))}) {
            check(ErrorLog::clearCurrentLog(&error), "clear invalid renderer probe");
            ErrorLog::record(QStringLiteral("Qt"), invalid, false);
            check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(invalid),
                  "reject unknown or malformed renderer wire data");
        }
        check(ErrorLog::clearCurrentLog(&error), "clear core graphics probes");
        check(ErrorLog::startCoreChannel(&error), "start core graphics probe channel");
        const QByteArray coreProbe = gfxProbe.toLatin1(), coreRender = gfxRender.toLatin1();
        std::thread probeSender([&]() {
            ErrorLog::sendCoreLine(MEGLER_LOG_INFO, coreProbe.constData());
            ErrorLog::sendCoreLine(MEGLER_LOG_INFO, coreRender.constData());
        });
        probeSender.join();
        QElapsedTimer probeTimer;
        probeTimer.start();
        while (probeTimer.elapsed() < 1000 && !ErrorLog::report().contains(gfxRender)) {
            app.processEvents();
            QThread::msleep(1);
        }
        check(ErrorLog::report().contains(gfxProbe) && ErrorLog::report().contains(gfxRender) &&
              ErrorLog::overlayText().contains(QStringLiteral("snapshot 50.00 ms")) &&
              ErrorLog::overlayText().contains(QStringLiteral("log overlap 1.00")),
              "worker probes reach overlay and safe report through the real core channel");
        check(ErrorLog::clearCurrentLog(&error), "clear GC breakdown");
        const QString gcBreakdown = QStringLiteral(
            "gc breakdown: request_ns=1000000000 collector_id=3 main=0"
            " root_segments=4 root_wall_sum_ms=20.000 root_cpu_sum_ms=18.000"
            " graph_segments=4 graph_wall_sum_ms=100.000 graph_cpu_sum_ms=80.000"
            " other_roots_ms=1.000 stacks_ms=2.000 cpu_available=1 wait_available=0");
        ErrorLog::record(QStringLiteral("Qt"), gcBreakdown + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(gcBreakdown),
              "reject GC breakdown with private suffix");
        ErrorLog::record(QStringLiteral("controller stderr"), gcBreakdown.left(70), false);
        check(ErrorLog::overlayText().isEmpty(), "wait for complete GC breakdown");
        ErrorLog::record(QStringLiteral("controller stderr"), gcBreakdown.mid(70) + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(
                  QStringLiteral("GC worker sums: roots 20.000 ms, graph 100.000 ms; CPU 18.000/80.000 ms")) &&
              ErrorLog::report().contains(gcBreakdown), "report numeric GC worker sums");
        check(ErrorLog::clearCurrentLog(&error), "clear GC breakdown with missing CPU");
        ErrorLog::record(QStringLiteral("Qt"), QString(gcBreakdown).replace(
                         QStringLiteral("cpu_available=1"), QStringLiteral("cpu_available=0")), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("CPU unavailable")),
              "do not report partial GC CPU sums as complete");
        check(ErrorLog::clearCurrentLog(&error), "clear GC timing records");
        const QString gcInterval = QStringLiteral(
            "gc interval: mode=alongside-first request_ns=1000000000 stop_begin_ns=1001000000"
            " stopped_ns=1002000000 resumed_ns=1003000000 heap_unlocked_ns=1004000000 ok=1");
        const QString gcBarrier = QStringLiteral(
            "gc barrier: request_ns=1000000000 first_stop_ms=2.000 second_stop_ms=3.500"
            " post_resume_heap_ms=0.600 pending_objects=42 fresh_objects=30 precleaned_objects=900"
            " preclean_rounds=2 preclean_ms=1.250 classes_alongside_ms=6.750");
        ErrorLog::record(QStringLiteral("Qt"), gcBarrier + QStringLiteral(" PRIVATE"), false);
        check(!ErrorLog::report().contains(gcBarrier), "reject malformed GC barrier record");
        ErrorLog::record(QStringLiteral("Qt"), gcInterval, false);
        ErrorLog::record(QStringLiteral("controller stderr"), gcBarrier.left(28), false);
        ErrorLog::record(QStringLiteral("controller stderr"), gcBarrier.mid(28) + QLatin1Char('\n'), false);
        check(ErrorLog::report().contains(gcInterval) && ErrorLog::report().contains(gcBarrier)
              && ErrorLog::overlayText().contains(QStringLiteral(
                  "GC stops 2.000/3.500 ms; changed 42, new 30; precleaned 900 in 2 rounds, 1.250 ms; classes alongside 6.750 ms"))
              && !ErrorLog::overlayText().contains(QStringLiteral("gc interval")),
              "GC barrier summary reaches the overlay, the interval the report only");
        check(ErrorLog::clearCurrentLog(&error), "clear GC barrier record");
        ErrorLog::record(QStringLiteral("Qt"), gcBarrier + QStringLiteral(" dirty_classes=17"), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("classes alongside 6.750 ms; dirty classes 17")),
              "GC barrier dirty classes reach the overlay");
        check(ErrorLog::clearCurrentLog(&error), "clear GC barrier dirty classes");
        ErrorLog::record(QStringLiteral("Qt"), gcBarrier + QStringLiteral(" dirty_classes=17 marked_alongside_ms=21.400"), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("dirty classes 17; marked alongside 21.400 ms")),
              "GC barrier marking time reaches the overlay");
        check(ErrorLog::clearCurrentLog(&error), "clear GC barrier marking time");
        ErrorLog::record(QStringLiteral("Qt"), gcBarrier + QStringLiteral(" dirty_classes=17 marked_alongside_ms=21.400"
                                                                          " sweep_alongside_ms=4.300 sweep_end_locked_ms=0.200"
                                                                          " decommitted_blocks=12"), false);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "marked alongside 21.400 ms; heap locked after resume 0.600 ms, swept alongside 4.300 ms, end locked 0.200 ms")),
              "GC barrier sweep alongside reaches the overlay");
        check(ErrorLog::clearCurrentLog(&error), "clear GC barrier sweep alongside");
        ErrorLog::record(QStringLiteral("Qt"), gcBarrier + QStringLiteral(" marked_alongside_ms=21.400 sweep_alongside_ms=4.300"), false);
        check(!ErrorLog::overlayText().contains(QStringLiteral("swept alongside")),
              "reject a GC barrier record with a partial sweep");
        check(ErrorLog::clearCurrentLog(&error), "clear GC barrier partial sweep");
        ErrorLog::record(QStringLiteral("Qt"), gcBarrier + QStringLiteral(" dirty_classes=17 marked_alongside_ms=21.400"
                                                                          " sweep_alongside_ms=4.300 sweep_end_locked_ms=0.200"
                                                                          " decommitted_blocks=12 first_to_stop_ms=0.750"
                                                                          " second_to_stop_ms=1.100 first_resume_ms=0.300"
                                                                          " second_resume_ms=0.420"), false);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "end locked 0.200 ms; to stop 0.750/1.100 ms, resume 0.300/0.420 ms")),
              "GC barrier stop and resume times reach the overlay");
        check(ErrorLog::clearCurrentLog(&error), "clear GC barrier stop times");
        ErrorLog::record(QStringLiteral("Qt"), gcBarrier + QStringLiteral(" dirty_classes=17 marked_alongside_ms=21.400"
                                                                          " sweep_alongside_ms=4.300 sweep_end_locked_ms=0.200"
                                                                          " decommitted_blocks=12 first_to_stop_ms=0.750"
                                                                          " second_to_stop_ms=1.100 first_resume_ms=0.300"
                                                                          " second_resume_ms=0.420 threads_stopped=41"
                                                                          " threads_held=37 dvm_stacks_skipped=9"), false);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "resume 0.300/0.420 ms; held without a signal 37 of 41 threads; unchanged DVM stacks skipped 9")),
              "GC barrier held threads and unchanged DVM stacks reach the overlay");
        check(ErrorLog::clearCurrentLog(&error), "clear GC barrier held threads");
        ErrorLog::record(QStringLiteral("Qt"), QStringLiteral(
                             "gc: slow to stop: \"OkHttp https://example.com/private\", 12.5 ms after the stop was asked,"
                             " the last of 41 threads (waiting on a monitor)"), true);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "GC slow to stop: 12.5 ms, the last of 41 threads, waiting on a monitor"))
              && !ErrorLog::overlayText().contains(QStringLiteral("example.com")),
              "GC slow stop reaches the overlay without the thread's name");
        check(ErrorLog::clearCurrentLog(&error), "clear frame timings");
        ErrorLog::record(QStringLiteral("Qt"), QStringLiteral(
            "Native WebView frames: textures=80 elapsed_ms=2500 target=60"), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("WebView: 32.0 textures/s; target 60")),
              "WebView texture cadence uses actual elapsed time, not scene swaps");
        check(ErrorLog::clearCurrentLog(&error), "clear WebView timings");
        const QString timing = QStringLiteral(
            "Native scene frame timing: elapsed_s=5.002 swaps=120 fps=23.99 interval_samples=119"
            " p50_ms=20.00 p95_ms=38.00 p99_ms=90.00 max_ms=120.00"
            " max_utc=2026-01-01T10:20:30.123Z over33=9 over50=3 dropped=0 min_ms=10.00 mean_ms=25.00");
        ErrorLog::record(QStringLiteral("Qt"), timing + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty(), "reject malformed frame timing");
        ErrorLog::record(QStringLiteral("Qt"), timing, false);
        check(ErrorLog::overlayText().contains(QStringLiteral("Scene: 23.99 FPS, max 120.00 ms, >33 9, >50 3")),
              "frame timing appears in overlay");
        check(ErrorLog::clearCurrentLog(&error), "clear GPU counters");
        const QString gpu = QStringLiteral(
            "Native scene GPU: frames=10 hooked=10 draws=30 draw_max=4 state_calls=50"
            " uploads=2 upload_bytes=640 upload_max_bytes=512"
            " transports=10 transport_failed=0 transport_us=12300 transport_max_us=2000 transport_bytes=6144000"
            " upload_unknown=0");
        ErrorLog::record(QStringLiteral("Qt"), gpu + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty(), "reject malformed GPU counter suffix");
        ErrorLog::record(QStringLiteral("controller stderr"), gpu.left(40), false);
        check(ErrorLog::overlayText().isEmpty(), "wait for complete GPU counters");
        ErrorLog::record(QStringLiteral("controller stderr"), gpu.mid(40) + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(
                  QStringLiteral("GPU/frame: draws 3.0 max 4, upload 64 B; EGL 1.23 ms max 2.00, failed 0")) &&
              ErrorLog::report().contains(gpu),
              "GPU counters reach the overlay and safe report through fragmented worker logs");
        check(ErrorLog::clearCurrentLog(&error), "clear partial upload counters");
        ErrorLog::record(QStringLiteral("Qt"), QString(gpu).replace(
            QStringLiteral("upload_unknown=0"), QStringLiteral("upload_unknown=2")), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("partial: 2 unknown")),
              "unsupported upload formats are not presented as complete byte counts");
        check(ErrorLog::clearCurrentLog(&error), "clear unavailable GPU counters");
        ErrorLog::record(QStringLiteral("Qt"), QString(gpu).replace(
            QStringLiteral("hooked=10"), QStringLiteral("hooked=0")), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("GL counters unavailable")),
              "uninstrumented frames do not claim zero GPU work");
        check(ErrorLog::clearCurrentLog(&error), "clear scene wire counters");
        const QString wire = QStringLiteral(
            "Native scene wire: frames=4 failed=0 bytes=409600 bytes_max=307200 inline=2 inline_bytes=262144"
            " reused=6 reused_bytes=786432 evicted=1 decode_us=8000 decode_max_us=5000");
        ErrorLog::record(QStringLiteral("Qt"), wire + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(wire),
              "reject malformed scene wire counters");
        ErrorLog::record(QStringLiteral("controller stderr"), wire + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(QStringLiteral(
                  "Wire/frame: 100.0 KB (max 300 KB); bitmaps sent 0.50, reused 1.50; decode 2.00 ms (max 5.00), failed 0")) &&
              ErrorLog::report().contains(wire),
              "scene wire counters reach the overlay and safe report");
        for (const QString &kind : {QStringLiteral("dynamic"), QStringLiteral("cover-available")}) {
            for (const QString &invalid : {QStringLiteral("-1"), QStringLiteral("abc"),
                                           QStringLiteral("12345678901"), QStringLiteral("2 PRIVATE")}) {
                check(ErrorLog::clearCurrentLog(&error), "clear invalid shortcut count");
                const QString line = QStringLiteral("SHORTCUTS %1=%2").arg(kind, invalid);
                ErrorLog::record(QStringLiteral("Android"), line, false);
                ErrorLog::record(QStringLiteral("Android"), QStringLiteral("I/Megler: ") + line, false);
                ErrorLog::record(QStringLiteral("controller stderr"), line + QLatin1Char('\n'), false);
                check(ErrorLog::overlayText().isEmpty() && !ErrorLog::report().contains(line),
                      "reject malformed shortcut counts and private suffixes");
            }
            for (const QString &count : {QStringLiteral("0"), QStringLiteral("2")}) {
                check(ErrorLog::clearCurrentLog(&error), "clear shortcut counts");
                const QString line = QStringLiteral("SHORTCUTS %1=%2").arg(kind, count);
                const QString android = QStringLiteral("I/Megler: ") + line;
                ErrorLog::record(QStringLiteral("Android"), android, false);
                check(ErrorLog::overlayText().contains(line) && ErrorLog::report().contains(android),
                      "report Android shortcut counts without labels or ids");
                check(ErrorLog::clearCurrentLog(&error), "clear fragmented shortcut count");
                ErrorLog::record(QStringLiteral("controller stderr"), line.left(10), false);
                check(ErrorLog::overlayText().isEmpty(), "wait for complete shortcut count");
                ErrorLog::record(QStringLiteral("controller stderr"), line.mid(10) + QLatin1Char('\n'), false);
                check(ErrorLog::overlayText().contains(line) && ErrorLog::report().contains(line),
                      "reassemble native shortcut counts");
            }
        }
        const QString bitmapLine = QStringLiteral(
            "ACL video bitmap: interval_ms=3000 frames=30 gpu=20 cpu=7 other=3 slow=4"
            " total_us=100000 max_us=20000 prep_us=100 setup_us=200 draw_us=300"
            " end_us=400 fence_us=500 cleanup_us=600");
        const QString bitmapCounts = QStringLiteral("Video bitmap: frames 30, GPU 20, CPU 7, other 3");
        const QString bitmapSlow = QStringLiteral("Video bitmap: >10ms 4, max us 20000");
        const QString bitmapStages = QStringLiteral(
            "GPU bitmap sum us: prep 100, setup 200, draw 300, end 400, fence 500, cleanup 600");
        QStringList malformedBitmap;
        malformedBitmap << bitmapLine + QStringLiteral(" PRIVATE")
                        << QStringLiteral("PRIVATE ") + bitmapLine
                        << bitmapLine + QString(4100, QLatin1Char(' '));
        for (const QString &invalid : {QStringLiteral("-1"), QStringLiteral("abc"),
                                       QStringLiteral("123456789012345678901")}) {
            QString malformed = bitmapLine;
            malformed.replace(QStringLiteral("interval_ms=3000"), QStringLiteral("interval_ms=") + invalid);
            malformedBitmap << malformed;
        }
        QString reordered = bitmapLine;
        reordered.replace(QStringLiteral("gpu=20 cpu=7"), QStringLiteral("cpu=7 gpu=20"));
        malformedBitmap << reordered;
        for (const QString &invalid : malformedBitmap) {
            check(ErrorLog::clearCurrentLog(&error), "clear malformed bitmap metric");
            ErrorLog::record(QStringLiteral("Android"), invalid, false);
            ErrorLog::record(QStringLiteral("controller stderr"), invalid + QLatin1Char('\n'), false);
            check(!ErrorLog::overlayText().contains(bitmapCounts) && !ErrorLog::report().contains(bitmapLine),
                  "reject malformed or private bitmap metrics");
        }
        check(ErrorLog::clearCurrentLog(&error), "clear bitmap metric");
        ErrorLog::record(QStringLiteral("controller stderr"), bitmapLine.left(40), false);
        check(!ErrorLog::overlayText().contains(bitmapCounts) && !ErrorLog::report().contains(bitmapLine),
              "do not report incomplete bitmap metrics");
        ErrorLog::record(QStringLiteral("controller stderr"), bitmapLine.mid(40) + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(bitmapCounts) &&
              ErrorLog::overlayText().contains(bitmapSlow) &&
              ErrorLog::overlayText().contains(bitmapStages) &&
              ErrorLog::report().contains(bitmapLine), "reassemble and report bitmap metric");
        check(ErrorLog::clearCurrentLog(&error), "clear bitmap metric for direct source");
        ErrorLog::record(QStringLiteral("Android"), bitmapLine, false);
        check(ErrorLog::overlayText().contains(bitmapCounts) &&
              ErrorLog::overlayText().contains(bitmapStages) && ErrorLog::report().contains(bitmapLine),
              "report direct bitmap metric");
        const QString gpuLine = QStringLiteral(
            "ACL video gpu: interval_ms=3000 frames=30 gpu=20 fallback=10");
        const QString gpuCounts = QStringLiteral("Video NV12: GPU 20, CPU fallback 10");
        QStringList malformedGpu;
        malformedGpu << gpuLine + QStringLiteral(" PRIVATE")
                     << QStringLiteral("PRIVATE ") + gpuLine
                     << gpuLine + QString(4100, QLatin1Char(' '));
        for (const QString &invalid : {QStringLiteral("-1"), QStringLiteral("abc"),
                                       QStringLiteral("123456789012345678901")}) {
            QString malformed = gpuLine;
            malformed.replace(QStringLiteral("gpu=20"), QStringLiteral("gpu=") + invalid);
            malformedGpu << malformed;
        }
        QString reorderedGpu = gpuLine;
        reorderedGpu.replace(QStringLiteral("gpu=20 fallback=10"),
                             QStringLiteral("fallback=10 gpu=20"));
        malformedGpu << reorderedGpu;
        for (const QString &invalid : malformedGpu) {
            check(ErrorLog::clearCurrentLog(&error), "clear malformed GPU metric");
            ErrorLog::record(QStringLiteral("Android"), invalid, false);
            ErrorLog::record(QStringLiteral("controller stderr"), invalid + QLatin1Char('\n'), false);
            check(!ErrorLog::overlayText().contains(gpuCounts) && !ErrorLog::report().contains(gpuLine),
                  "reject malformed or private GPU metrics");
        }
        check(ErrorLog::clearCurrentLog(&error), "clear GPU metric");
        ErrorLog::record(QStringLiteral("controller stderr"), gpuLine.left(30), false);
        check(!ErrorLog::overlayText().contains(gpuCounts) && !ErrorLog::report().contains(gpuLine),
              "do not report incomplete GPU metrics");
        ErrorLog::record(QStringLiteral("controller stderr"), gpuLine.mid(30) + QLatin1Char('\n'), false);
        check(ErrorLog::overlayText().contains(gpuCounts) && ErrorLog::report().contains(gpuLine),
              "reassemble and report GPU metric");
        check(ErrorLog::clearCurrentLog(&error), "clear GPU metric for direct source");
        ErrorLog::record(QStringLiteral("Android"), gpuLine, false);
        check(ErrorLog::overlayText().contains(gpuCounts) && ErrorLog::report().contains(gpuLine),
              "report direct GPU metric");
        const char *metrics[][2] = {
            {"ACL codec: nv12 performance: interval_ms=3000 frames=30 width=1920 height=1080 convert_us=2400 convert_max_us=300",
             "NV12 max us: 300"},
            {"I/ACLVideo: ACL codec: video post: path=surface interval_ms=3000 frames=30 post_us=900 post_max_us=80",
             "Video surface post max us: 80"},
            {"I/ACLVideo: ACL codec: video post: path=texture interval_ms=3000 frames=30 post_us=900 post_max_us=81",
             "Video texture post max us: 81"},
            {"I/ACLVideo: ACL codec: video stages: interval_ms=3000 frames=30 lock_us=900 lock_max_us=80 clear_us=600 clear_max_us=50 draw_us=1200 draw_max_us=100 post_us=300 post_max_us=20",
             "Video max us: lock 80, clear 50, draw 100, post 20"},
            {"ACL codec: nv12 slow: interval_ms=3000 frames=30 slow=2", "NV12 >10ms: 2"},
            {"I/ACLVideo: ACL codec: video slow: path=surface interval_ms=3000 attempts=30 slow=3",
             "Video surface >10ms: 3"},
            {"I/ACLVideo: ACL codec: video slow: path=texture interval_ms=3000 attempts=30 slow=4",
             "Video texture >10ms: 4"},
            {"I/ACLVideo: ACL codec: video stages slow: interval_ms=3000 frames=30 lock=1 clear=2 draw=3 post=4",
             "Video >10ms: lock 1, clear 2, draw 3, post 4"},
            {"ACL codec: mpp slow: interval_ms=3000 push=30 pull=60 get=90 empty=60 copy=30 put=31 put_us=12000 put_max_us=11000 push_slow=1 pull_slow=2 get_slow=3 empty_slow=2 copy_slow=4 put_slow=5",
             "MPP >10ms: push 1, pull 2, get 3, empty 2, copy 4, put 5"},
        };
        for (const auto &metric : metrics) {
            const QString line = QString::fromLatin1(metric[0]);
            check(ErrorLog::clearCurrentLog(&error), "clear metrics");
            ErrorLog::record(QStringLiteral("Android"), line + QStringLiteral(" PRIVATE"), false);
            for (const QString &invalid : {QStringLiteral("-1"), QStringLiteral("abc"),
                                           QStringLiteral("123456789012345678901")}) {
                QString malformed = line;
                malformed.replace(QStringLiteral("interval_ms=3000"),
                                  QStringLiteral("interval_ms=") + invalid);
                ErrorLog::record(QStringLiteral("Android"), malformed, false);
            }
            ErrorLog::record(QStringLiteral("controller stderr"), line.left(20), false);
            ErrorLog::record(QStringLiteral("controller stderr"), line.mid(20) + QStringLiteral(" PRIVATE\n"), false);
            ErrorLog::record(QStringLiteral("controller stderr"), QStringLiteral("PRIVATE "), false);
            ErrorLog::record(QStringLiteral("controller stderr"), line + QLatin1Char('\n'), false);
            ErrorLog::record(QStringLiteral("controller stderr"), line + QString(4100, QLatin1Char(' ')), false);
            ErrorLog::record(QStringLiteral("controller stderr"), QStringLiteral(" PRIVATE\n"), false);
            check(!ErrorLog::overlayText().contains(QString::fromLatin1(metric[1])) &&
                  !ErrorLog::report().contains(line), "reject metrics with extra fields");
            ErrorLog::record(QStringLiteral("controller stderr"), line.left(20), false);
            ErrorLog::record(QStringLiteral("controller stderr"), line.mid(20) + QLatin1Char('\n'), false);
            check(ErrorLog::overlayText().contains(QString::fromLatin1(metric[1])) &&
                  ErrorLog::report().contains(line), "reassemble safe stream metrics");
            check(ErrorLog::clearCurrentLog(&error), "clear stream metrics");
            ErrorLog::record(QStringLiteral("Android"), line, false);
            check(ErrorLog::overlayText().contains(QString::fromLatin1(metric[1])) &&
                  ErrorLog::report().contains(line), "report direct safe metrics");
        }
        return 0;
    }
    if (argc == 3 && (QByteArray(argv[1]) == "--standalone-snapshot" ||
                      QByteArray(argv[1]) == "--standalone-snapshot-stress" ||
                      QByteArray(argv[1]) == "--standalone-snapshot-overflow" ||
                      QByteArray(argv[1]) == "--standalone-snapshot-repeats")) {
        QCoreApplication app(argc, argv);
        QString error;
        const QString appId = QStringLiteral(
            "ru.androidcompatibilitylayer.Android0123456789abcdef01234567");
        check(ErrorLog::initialize(QStringLiteral("standalone"), &error), "initialize snapshot-only client");
        check(ErrorLog::startStandaloneSnapshots(QString::fromLocal8Bit(argv[2]), appId, &error),
              "start shared standalone snapshots");
        check(ErrorLog::startForwarding(&error), "start State-only D-Bus client");
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 5000 && !MemoryLogBus::clientDetailedEnabled()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(5);
        }
        check(MemoryLogBus::clientDetailedEnabled(), "wait for confirmed logging State");
        if (QByteArray(argv[1]) == "--standalone-snapshot-repeats") {
            for (int i = 0; i < 2000; ++i) {
                ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("identical error"), true);
                if (i == 999)
                    check(ErrorLog::flushStandaloneSnapshots(), "publish repeated errors");
            }
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("identical error"), true);
            ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("different error"), true);
        } else if (QByteArray(argv[1]) != "--standalone-snapshot") {
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("startup retained"), false);
            const bool overflow = QByteArray(argv[1]) == "--standalone-snapshot-overflow";
            const int count = 7000;
            for (int i = 0; i < count; ++i) {
                ErrorLog::record(QStringLiteral("Android"),
                                 i == 100 ? QStringLiteral("important retained error")
                                          : QStringLiteral("verbose event %1").arg(i) +
                                            (overflow ? QString(1600, QLatin1Char('x')) : QString()),
                                 i == 100);
                if (i % 1000 == 999)
                    check(ErrorLog::flushStandaloneSnapshots(), "publish bounded snapshot batch");
            }
        } else {
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("snapshot-only private event"), false);
        }
        check(ErrorLog::flushStandaloneSnapshots(), "publish standalone snapshot");
        return 0;
    }
    if (argc == 4 && QByteArray(argv[1]) == "--standalone-disable-race") {
        QCoreApplication app(argc, argv);
        QString error;
        const QString root = QString::fromLocal8Bit(argv[2]);
        const QDir control(QString::fromLocal8Bit(argv[3]));
        const QString appId = QStringLiteral(
            "ru.androidcompatibilitylayer.Android0123456789abcdef01234567");
        auto mark = [&](const char *name) {
            QFile file(control.filePath(QString::fromLatin1(name)));
            check(file.open(QIODevice::WriteOnly), "publish race test marker");
        };
        auto await = [&](const char *name) {
            QElapsedTimer timer;
            timer.start();
            while (!QFileInfo::exists(control.filePath(QString::fromLatin1(name))) && timer.elapsed() < 10000)
                QThread::msleep(5);
            check(QFileInfo::exists(control.filePath(QString::fromLatin1(name))), "wait for race test marker");
        };
        check(ErrorLog::initialize(QStringLiteral("standalone"), &error) &&
              ErrorLog::startStandaloneSnapshots(root, appId, &error) &&
              ErrorLog::startForwarding(&error), "start race test standalone");
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 5000 && !MemoryLogBus::clientDetailedEnabled()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(5);
        }
        check(MemoryLogBus::clientDetailedEnabled(), "race client sees enabled state");
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("pending-before-disable"), false);
        mark("ready");
        await("disabled");
        check(MemoryLogBus::clientDetailedEnabled() && ErrorLog::flushStandaloneSnapshots(),
              "discard pending records even before D-Bus state updates");
        const QDir snapshots(root + QStringLiteral("/AndroidCompatibilityLayer-Standalone-Logs"));
        check(snapshots.entryList(QStringList() << QStringLiteral("standalone-*.log"), QDir::Files).isEmpty(),
              "disabled client does not recreate a snapshot");
        mark("off-done");
        await("enabled");
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("fresh-after-enable"), false);
        check(ErrorLog::flushStandaloneSnapshots(), "publish after re-enabling");
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("pending-before-quick-cycle"), false);
        mark("quick-ready");
        await("quick-go");
        check(ErrorLog::flushStandaloneSnapshots(), "discard pending records across quick off-on cycle");
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("fresh-after-quick-cycle"), false);
        check(ErrorLog::flushStandaloneSnapshots(), "publish after quick off-on cycle");
        return 0;
    }
    if (argc == 4 && QByteArray(argv[1]) == "--standalone-snapshot-update") {
        QCoreApplication app(argc, argv);
        QString error;
        const QString appId = QStringLiteral(
            "ru.androidcompatibilitylayer.Android0123456789abcdef01234567");
        check(ErrorLog::initialize(QStringLiteral("standalone"), &error), "initialize updating snapshot client");
        check(ErrorLog::startStandaloneSnapshots(QString::fromLocal8Bit(argv[2]), appId, &error),
              "start updating shared snapshot");
        check(ErrorLog::startForwarding(&error), "start State-only updating client");
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 5000 && !MemoryLogBus::clientDetailedEnabled()) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            QThread::msleep(5);
        }
        check(MemoryLogBus::clientDetailedEnabled(), "wait for confirmed logging State");
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("snapshot-before-export"), false);
        check(ErrorLog::flushStandaloneSnapshots(), "publish pre-export snapshot");
        bool updated = false;
        QTimer pollTrigger;
        pollTrigger.setInterval(2);
        QObject::connect(&pollTrigger, &QTimer::timeout, &app, [&]() {
            if (!updated && QFileInfo::exists(QString::fromLocal8Bit(argv[3]))) {
                ErrorLog::record(QStringLiteral("Android"), QStringLiteral("snapshot-during-export"), false);
                updated = true;
            }
        });
        pollTrigger.start();
        QTimer publishTimer;
        publishTimer.setInterval(20);
        QObject::connect(&publishTimer, &QTimer::timeout, &app, []() {
            ErrorLog::flushStandaloneSnapshots();
        });
        publishTimer.start();
        QTimer::singleShot(2500, &app, &QCoreApplication::quit);
        return app.exec();
    }
    if (argc == 2 && QByteArray(argv[1]) == "--gpu-summary") {
        QCoreApplication app(argc, argv);
        QString error;
        check(ErrorLog::initialize(QStringLiteral("Android App Manager"), &error) &&
              ErrorLog::setDetailedEnabled(true, &error), "initialize local GPU diagnostic reporting");
        const QString old = QString::fromLatin1(FullGpuSummary);
        const QString current = old + QStringLiteral(" canvas_copies_gpu=3");
        const QString direct = current + QStringLiteral(" canvas_copies_direct=2");
        const QString fence = direct + QStringLiteral(" fence_waits=1 fence_samples=1 fence_us=123 fence_max_us=123");
        const QString gpuFence = fence + QStringLiteral(" fence_gpu_orders=7");
        const QString bitmap = QStringLiteral("gfx bitmap performance: stage=record samples=1 succeeded=1 "
                                              "lock_us=100 other_us=20 host_us=0 max_lock_us=100");
        const QString nativeRecord = QStringLiteral("gfx bitmap performance: stage=native_record samples=1 succeeded=1 "
                                                    "lock_us=0 other_us=200 host_us=0 max_lock_us=0");
        const QString nativeDraw = QStringLiteral("gfx bitmap performance: stage=native_draw samples=1 succeeded=1 "
                                                  "lock_us=0 other_us=300 host_us=0 max_lock_us=0");
        const QString fallback = QStringLiteral("gfx bitmap performance: stage=fallback samples=1 succeeded=1 "
                                                "lock_us=0 other_us=100 host_us=400 max_lock_us=0");
        const QString copyProfile = QStringLiteral("GPU direct copy profile: samples=1 prepare_us=10 setup_us=20 "
                                                   "draw_us=30 restore_us=40 sync_us=50");
        const QString copyRestore = QStringLiteral("GPU direct copy restore: samples=1 vertex_us=10 bindings_us=20 "
                                                   "raster_us=30 enables_us=40 framebuffer_us=50");
        const QString copyTargets = QStringLiteral("GPU direct copy targets: samples=10 consecutive=6 "
                                                   "already_bound=2 default_fb=8");
        ErrorLog::record(QStringLiteral("Qt"), current + QStringLiteral(" PRIVATE-GPU"), false);
        ErrorLog::record(QStringLiteral("Qt"), old + QStringLiteral(" canvas_copies_gpu="), false);
        ErrorLog::record(QStringLiteral("Qt"), current + QStringLiteral(" canvas_copies_direct=2 PRIVATE-GPU"), false);
        ErrorLog::record(QStringLiteral("Qt"), current + QStringLiteral(" canvas_copies_direct="), false);
        ErrorLog::record(QStringLiteral("Qt"), fence + QStringLiteral(" PRIVATE-GPU"), false);
        ErrorLog::record(QStringLiteral("Android"), bitmap + QStringLiteral(" PRIVATE-GPU"), false);
        ErrorLog::record(QStringLiteral("Android"), fallback + QStringLiteral(" PRIVATE-GPU"), false);
        ErrorLog::record(QStringLiteral("Qt"), copyProfile + QStringLiteral(" PRIVATE-GPU"), false);
        ErrorLog::record(QStringLiteral("Qt"), copyRestore + QStringLiteral(" PRIVATE-GPU"), false);
        ErrorLog::record(QStringLiteral("Qt"), copyTargets + QStringLiteral(" PRIVATE-GPU"), false);
        check(!ErrorLog::report().contains(old), "malformed GPU summaries are not accepted");
        ErrorLog::record(QStringLiteral("Qt"), old, false);
        ErrorLog::record(QStringLiteral("Qt"), current, false);
        ErrorLog::record(QStringLiteral("Qt"), direct, false);
        ErrorLog::record(QStringLiteral("Qt"), fence, false);
        ErrorLog::record(QStringLiteral("Android"), bitmap, false);
        ErrorLog::record(QStringLiteral("Android"), nativeRecord, false);
        ErrorLog::record(QStringLiteral("Android"), nativeDraw, false);
        ErrorLog::record(QStringLiteral("Android"), fallback, false);
        const QString report = ErrorLog::report();
        check(report.contains(old + QLatin1Char('\n')), "legacy GPU counters are visible");
        check(report.contains(current + QLatin1Char('\n')), "GPU copy counters are visible");
        check(report.contains(direct + QLatin1Char('\n')), "direct copy counters are visible");
        check(report.contains(fence + QLatin1Char('\n')), "fence counters are visible");
        check(report.contains(bitmap + QLatin1Char('\n')), "bitmap profile is visible");
        check(report.contains(nativeRecord + QLatin1Char('\n')) && report.contains(nativeDraw + QLatin1Char('\n')) &&
              report.contains(fallback + QLatin1Char('\n')) && !report.contains(QStringLiteral("PRIVATE-GPU")),
              "new bitmap profiles are visible and malformed profiles are rejected");
        check(ErrorLog::overlayText().contains(QStringLiteral("Bitmap record: samples 1, lock us 100")),
              "bitmap profile reaches the overlay");
        check(ErrorLog::overlayText().contains(QStringLiteral("Bitmap fallback: samples 1, lock us 0, other 100, host 400")),
              "bitmap fallback profile reaches the overlay");
        check(ErrorLog::overlayText().contains(QStringLiteral("Bitmap GPU fence: waits 1, samples 1, us 123, max 123")),
              "fence counters reach the overlay");
        ErrorLog::record(QStringLiteral("Qt"), gpuFence + QStringLiteral(" PRIVATE-GPU"), false);
        check(!ErrorLog::report().contains(gpuFence), "reject GPU fence ordering suffix");
        ErrorLog::record(QStringLiteral("Qt"), gpuFence, false);
        check(ErrorLog::report().contains(gpuFence + QLatin1Char('\n')) &&
              ErrorLog::overlayText().contains(QStringLiteral("; GPU queued 7")),
              "distinguish GPU ordering from blocking CPU fence waits");
        ErrorLog::record(QStringLiteral("Qt"), copyProfile, false);
        check(ErrorLog::report().contains(copyProfile + QLatin1Char('\n')) &&
              !ErrorLog::report().contains(QStringLiteral("PRIVATE-GPU")),
              "direct-copy profile is accepted without private suffixes");
        check(ErrorLog::overlayText().contains(QStringLiteral("GPU copy samples 1: prep 10, setup 20, draw 30, restore 40, sync 50 us")),
              "direct-copy profile reaches the overlay");
        ErrorLog::record(QStringLiteral("Qt"), copyRestore, false);
        check(ErrorLog::report().contains(copyRestore + QLatin1Char('\n')) &&
              !ErrorLog::report().contains(QStringLiteral("PRIVATE-GPU")),
              "direct-copy restore profile is accepted without private suffixes");
        check(ErrorLog::overlayText().contains(QStringLiteral("GPU restore samples 1: vertex 10, bindings 20, raster 30, enables 40, framebuffer 50 us")),
              "direct-copy restore profile reaches the overlay");
        ErrorLog::record(QStringLiteral("Qt"), copyTargets, false);
        check(ErrorLog::report().contains(copyTargets + QLatin1Char('\n')) &&
              !ErrorLog::report().contains(QStringLiteral("PRIVATE-GPU")),
              "direct-copy target profile is accepted without private suffixes");
        check(ErrorLog::overlayText().contains(QStringLiteral("GPU copy targets 10: consecutive 6, bound 2, default 8")),
              "direct-copy target profile reaches the overlay");
        PreviewGpuMetrics metrics([]() { return true; });
        const PreviewGpuMetrics::Sample sample = metrics.beginFenceWait();
        check(sample.enabled && sample.sampled, "fence wait sampling starts with the first wait");
        metrics.finishFenceWait(sample, 123);
        metrics.recordFenceGpuOrder();
        check(metrics.takeReport().contains(QStringLiteral("fence_waits=1 fence_samples=1 fence_us=123 fence_max_us=123 fence_gpu_orders=1")),
              "fence wait timing is reported");
        check(metrics.takeReport().contains(QStringLiteral("fence_waits=0 fence_samples=0 fence_us=0 fence_max_us=0 fence_gpu_orders=0")),
              "fence wait timing resets between reports");
        check(ErrorLog::clearCurrentLog(&error), "clear copy profile before stream test");
        ErrorLog::record(QStringLiteral("controller stderr"), copyProfile + QStringLiteral(" PRIVATE-GPU\n"), false);
        check(!ErrorLog::report().contains(copyProfile) && !ErrorLog::overlayText().contains(QStringLiteral("GPU copy samples")),
              "reject copy profile stream with an extra field");
        ErrorLog::record(QStringLiteral("controller stderr"), copyProfile.left(20), false);
        check(!ErrorLog::report().contains(copyProfile), "wait for complete copy profile");
        ErrorLog::record(QStringLiteral("controller stderr"), copyProfile.mid(20) + QLatin1Char('\n'), false);
        check(ErrorLog::report().contains(copyProfile) && ErrorLog::overlayText().contains(QStringLiteral("GPU copy samples 1")),
              "reassemble copy profile stream");
        ErrorLog::record(QStringLiteral("controller stderr"), copyRestore + QStringLiteral(" PRIVATE-GPU\n"), false);
        check(!ErrorLog::report().contains(copyRestore) && !ErrorLog::overlayText().contains(QStringLiteral("GPU restore samples")),
              "reject restore profile stream with an extra field");
        ErrorLog::record(QStringLiteral("controller stderr"), copyRestore.left(20), false);
        check(!ErrorLog::report().contains(copyRestore), "wait for complete restore profile");
        ErrorLog::record(QStringLiteral("controller stderr"), copyRestore.mid(20) + QLatin1Char('\n'), false);
        check(ErrorLog::report().contains(copyRestore) && ErrorLog::overlayText().contains(QStringLiteral("GPU restore samples 1")),
              "reassemble restore profile stream");
        ErrorLog::record(QStringLiteral("controller stderr"), copyTargets + QStringLiteral(" PRIVATE-GPU\n"), false);
        check(!ErrorLog::report().contains(copyTargets) && !ErrorLog::overlayText().contains(QStringLiteral("GPU copy targets")),
              "reject target profile stream with an extra field");
        ErrorLog::record(QStringLiteral("controller stderr"), copyTargets.left(20), false);
        check(!ErrorLog::report().contains(copyTargets), "wait for complete target profile");
        ErrorLog::record(QStringLiteral("controller stderr"), copyTargets.mid(20) + QLatin1Char('\n'), false);
        check(ErrorLog::report().contains(copyTargets) && ErrorLog::overlayText().contains(QStringLiteral("GPU copy targets 10")),
              "reassemble target profile stream");
        return 0;
    }
    if (argc == 3) {
        QCoreApplication app(argc, argv);
        const QByteArray mode(argv[1]);
        QString error, text;
        check(ErrorLog::initialize(QStringLiteral("Android App Manager"), &error), "initialize persisted manager");
        if (mode == "--corrupt" || mode == "--bad-root") {
            check(!ErrorLog::startPersistence(QString::fromLocal8Bit(argv[2]), &error) &&
                  !ErrorLog::persistenceError().isEmpty(), "reject corrupted snapshot");
            return 0;
        }
        check(ErrorLog::startPersistence(QString::fromLocal8Bit(argv[2]), &error), "start private storage");
        if (mode == "--core-quit") {
            check(ErrorLog::setDetailedEnabled(true, &error) && ErrorLog::startCoreChannel(&error),
                  "start persistent core channel");
            QTimer::singleShot(0, &app, [&app]() {
                ErrorLog::sendCoreLine(MEGLER_LOG_INFO, "core event immediately before quit");
                app.quit();
            });
            return app.exec();
        }
        if (mode == "--read-core-quit") {
            check(ErrorLog::detailedReport(&text, &error) &&
                  text.contains(QStringLiteral("core event immediately before quit")),
                  "core channel is drained before the final snapshot");
            return 0;
        }
        if (mode == "--fail-write") {
            check(QDir().mkpath(QString::fromLocal8Bit(argv[2]) +
                                QStringLiteral("/diagnostic-log/manager-state-v1.dat.pending")),
                  "block snapshot write");
            check(!ErrorLog::setDetailedEnabled(true, &error) && !error.isEmpty() &&
                  !ErrorLog::persistenceError().isEmpty(), "snapshot write failure is reported");
            bool actual = false;
            check(ErrorLog::detailedEnabled(&actual, &error) && actual, "failed save retains changed runtime state");
            return 0;
        }
        if (mode == "--write") {
            check(ErrorLog::setDetailedEnabled(true, &error), "enable persistent detailed logging");
            const QString large(65536, QLatin1Char('x'));
            for (int i = 0; i < 140; ++i)
                ErrorLog::record(QStringLiteral("test"), large, false);
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("SecurityException persistent private secret"), true);
            return app.exec();
        }
        bool enabled = false;
        check(ErrorLog::detailedEnabled(&enabled, &error), "read restored detailed state");
        if (mode == "--read") {
            check(enabled && ErrorLog::detailedReport(&text, &error) &&
                  text.contains(QStringLiteral("persistent private secret")), "restore detailed history");
            check(!text.contains(QStringLiteral("[Earlier detailed output was truncated.]")) &&
                  !text.contains(QStringLiteral("[Manager log truncated")) &&
                  text.toUtf8().size() < 10000000,
                  "detailed history below ten megabytes is preserved");
            check(ErrorLog::report().contains(QStringLiteral("SecurityException")) &&
                  !ErrorLog::report().contains(QStringLiteral("persistent private secret")), "restore safe history");
        } else if (mode == "--read-remote") {
            check(enabled && ErrorLog::detailedReport(&text, &error) &&
                  text.contains(QStringLiteral("remote private secret")), "restore remote detailed history");
            check(ErrorLog::report().contains(QStringLiteral("Android runtime error: SecurityException")) &&
                  !ErrorLog::report().contains(QStringLiteral("remote private secret")), "restore remote safe history");
        } else if (mode == "--clear") {
            check(enabled && ErrorLog::setDetailedEnabled(false, &error), "persist disabling detailed capture");
        } else if (mode == "--disabled") {
            check(!enabled && ErrorLog::setDetailedEnabled(true, &error), "restore disabled state");
            check(ErrorLog::detailedReport(&text, &error) &&
                  !text.contains(QStringLiteral("persistent private secret")), "cleared detailed history stays cleared");
        } else {
            check(false, "unknown test mode");
        }
        return 0;
    }
    if (argc > 1) {
        QCoreApplication app(argc, argv);
        QString error;
        check(ErrorLog::initialize(QStringLiteral("standalone"), &error), "initialize standalone");
        if (QByteArray(argv[1]) == "--standalone-file" ||
            QByteArray(argv[1]) == "--standalone-file-error" ||
            QByteArray(argv[1]) == "--standalone-file-allocate") {
            QString path;
            const bool started = ErrorLog::startStandaloneDiagnosticFile(&path, &error);
            if (QByteArray(argv[1]) == "--standalone-file-error") {
                check(!started && !error.isEmpty() && !ErrorLog::standaloneDiagnosticFileError().isEmpty(),
                      "standalone file errors are exposed");
                return 0;
            }
            check(started && !path.isEmpty(), "start standalone diagnostic file");
            if (QByteArray(argv[1]) == "--standalone-file-allocate")
                return 0;
            bool locallyEnabled = true;
            check(ErrorLog::detailedEnabled(&locallyEnabled, &error) && !locallyEnabled,
                  "standalone file permission does not enable logging by itself");
            QDBusConnection bus = QDBusConnection::sessionBus();
            Identity identity;
            bool extended = true;
            check(bus.registerService(QStringLiteral("ru.omp.am")) &&
                  bus.registerVirtualObject(QStringLiteral("/ru/omp/am"), &identity) &&
                  bus.registerService(QStringLiteral("ru.androidcompatibilitylayer.appmanager")) &&
                  MemoryLogBus::startServer([](const QString &, const QString &, const QString &,
                                               bool, quint64) {}, [&]() { return extended; }, &error) &&
                  ErrorLog::setDetailedEnabled(extended, &error) &&
                  ErrorLog::startForwarding(&error), "start controlled standalone log service");
            auto waitForState = [&](bool enabled) {
                QElapsedTimer timer;
                timer.start();
                while (timer.elapsed() < 5000) {
                    app.processEvents();
                    if (MemoryLogBus::clientDetailedEnabled() == enabled) return true;
                    QThread::msleep(10);
                }
                return false;
            };
            check(waitForState(true), "wait for confirmed detailed state");
            DiagnosticLog diagnostic;
            check(diagnostic.start(&error, true), "capture standalone stderr");
            check(ErrorLog::startCoreChannel(&error), "start standalone Android log channel");
            ErrorLog::sendCoreLine(MEGLER_LOG_INFO, "store runtime test event");
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("standalone file private test"), false);
            ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("GPU test event"), false);
            std::fputs("Log IPC manager identification: access denied\n", stderr);
            std::fflush(stderr);
            extended = false;
            check(ErrorLog::setDetailedEnabled(extended, &error), "disable manager-owned detailed state");
            check(waitForState(false), "stop standalone capture when manager disables it");
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("private event while disabled"), false);
            extended = true;
            check(ErrorLog::setDetailedEnabled(extended, &error), "enable manager-owned detailed state");
            check(waitForState(true), "resume standalone capture when manager enables it");
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("private event after re-enable"), false);
            extended = false;
            check(ErrorLog::setDetailedEnabled(extended, &error), "disable manager-owned state a second time");
            check(waitForState(false), "stop standalone capture a second time");
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("private event while disabled again"), false);
            extended = true;
            check(ErrorLog::setDetailedEnabled(extended, &error), "enable manager-owned state a second time");
            check(waitForState(true), "resume standalone capture a second time");
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("private event after second re-enable"), false);
            QTimer::singleShot(6500, &app, &QCoreApplication::quit);
            return app.exec();
        }
        check(ErrorLog::startForwarding(&error), "start standalone forwarding");
        if (QByteArray(argv[1]) == "--gpu-after-disable") {
            QTimer::singleShot(500, []() {
                MemoryLogBus::enqueue(QStringLiteral("Qt"), QString::fromLatin1(RemoteGpuSummary), false);
                MemoryLogBus::enqueue(QStringLiteral("Qt"), QStringLiteral("GPU Canvas fallback (details omitted)"), false);
            });
            QTimer::singleShot(1500, &app, &QCoreApplication::quit);
            return app.exec();
        }
        QDBusMessage read = QDBusMessage::createMethodCall(
            QStringLiteral("ru.androidcompatibilitylayer.appmanager"),
            QStringLiteral("/ru/androidcompatibilitylayer/appmanager/log"),
            QStringLiteral("ru.androidcompatibilitylayer.appmanager.log"), QStringLiteral("Read"));
        check(QDBusConnection::sessionBus().call(read).type() == QDBusMessage::ErrorMessage,
              "remote log reading is unavailable");
        QTimer::singleShot(500, []() {
            ErrorLog::record(QStringLiteral("Android"), QStringLiteral("SecurityException remote private secret"), true);
        });
        QTimer::singleShot(1500, &app, &QCoreApplication::quit);
        return app.exec();
    }
    QTemporaryDir home;
    check(home.isValid(), "temporary home");
    qputenv("HOME", home.path().toUtf8());
    QCoreApplication app(argc, argv);
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    check(QDir().mkpath(documents), "create documents");
    QTemporaryDir standaloneHome;
    check(standaloneHome.isValid(), "temporary standalone home");
    QProcessEnvironment standaloneEnvironment = QProcessEnvironment::systemEnvironment();
    standaloneEnvironment.insert(QStringLiteral("HOME"), standaloneHome.path());
    QProcess standaloneFile;
    standaloneFile.setProcessEnvironment(standaloneEnvironment);
    standaloneFile.setProcessChannelMode(QProcess::ForwardedChannels);
    standaloneFile.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-file-error"));
    check(standaloneFile.waitForFinished(5000) && standaloneFile.exitCode() == 0,
          "unavailable Documents is reported");
    check(QDir().mkpath(standaloneHome.path() + QStringLiteral("/Documents")), "create standalone Documents");
    standaloneFile.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-file"));
    check(standaloneFile.waitForStarted(5000), "start standalone file process");
    QElapsedTimer fileTimer;
    fileTimer.start();
    QByteArray standaloneContents;
    const QDir outputDirectory(standaloneHome.path() +
                               QStringLiteral("/Documents/AndroidCompatibilityLayer-Error-Logs"));
    while (fileTimer.elapsed() < 30000 && !standaloneContents.contains("private event after second re-enable")) {
        const bool finished = standaloneFile.state() == QProcess::NotRunning;
        const QStringList files = outputDirectory.entryList(QStringList() << QStringLiteral("*.txt"), QDir::Files);
        if (files.size() == 1) {
            QFile file(outputDirectory.filePath(files.first()));
            if (file.open(QIODevice::ReadOnly)) standaloneContents = file.readAll();
        }
        if (finished) break;
        QThread::msleep(25);
    }
    if (!standaloneContents.contains("private event after second re-enable") ||
        standaloneContents.contains("private event while disabled"))
        std::fprintf(stderr, "standalone diagnostic contents:\n%s\n", standaloneContents.constData());
    check(standaloneContents.contains("private event after second re-enable") &&
          !standaloneContents.contains("private event while disabled"),
          "periodic legacy diagnostic file follows confirmed off/on state");
    // The child keeps running for 6.5 s after its final record to verify the exit flush.
    check(standaloneFile.waitForFinished(15000) && standaloneFile.exitCode() == 0 &&
          outputDirectory.entryList(QStringList() << QStringLiteral("*.txt"), QDir::Files).size() == 1,
          "standalone uses one file and flushes on exit");
    for (int i = 0; i < 7; ++i) {
        QFile oldFile(outputDirectory.filePath(QStringLiteral("StandaloneDiagnostic-existing-%1.txt").arg(i)));
        check(oldFile.open(QIODevice::WriteOnly) && oldFile.write("old") == 3, "create old diagnostic file");
    }
    standaloneFile.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-file-allocate"));
    check(standaloneFile.waitForFinished(5000) && standaloneFile.exitCode() == 0 &&
          outputDirectory.entryList(QStringList() << QStringLiteral("StandaloneDiagnostic-*.txt"), QDir::Files).size() == 9,
          "new diagnostic is created without deleting previous diagnostics");
    QProcess simultaneousFile;
    simultaneousFile.setProcessEnvironment(standaloneEnvironment);
    simultaneousFile.setProcessChannelMode(QProcess::ForwardedChannels);
    standaloneFile.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-file-allocate"));
    simultaneousFile.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-file-allocate"));
    check(standaloneFile.waitForFinished(5000) && standaloneFile.exitCode() == 0 &&
          simultaneousFile.waitForFinished(5000) && simultaneousFile.exitCode() == 0 &&
          outputDirectory.entryList(QStringList() << QStringLiteral("StandaloneDiagnostic-*.txt"), QDir::Files).size() == 11,
          "concurrent diagnostics receive separate files");
    const QString oldDir = home.path() + QStringLiteral("/old");
    check(QDir().mkpath(oldDir), "create old log directory");
    const QStringList names = {QStringLiteral("activity.log"), QStringLiteral("detailed.log")};
    for (const QString &name : names) {
        QFile old(oldDir + QLatin1Char('/') + name);
        check(old.open(QIODevice::WriteOnly) && old.write("old log") == 7, "create old log");
    }
    QString error;
    check(ErrorLog::initialize(QStringLiteral("Android App Manager"), &error, oldDir), "initialize");
    const QString reportHeader = ErrorLog::report().section(QLatin1Char('\n'), 0, 5);
#if defined(Q_PROCESSOR_ARM_64)
    const QString expectedArchitecture = QStringLiteral("aarch64");
#elif defined(__arm__) && defined(__ARM_PCS_VFP)
    const QString expectedArchitecture = QStringLiteral("armv7hl");
#elif defined(Q_PROCESSOR_X86_64)
    const QString expectedArchitecture = QStringLiteral("x86_64");
#else
    const QString expectedArchitecture = QStringLiteral("unknown");
#endif
    check(reportHeader.contains(QStringLiteral("Package architecture (build): ") + expectedArchitecture) &&
          !reportHeader.contains(QStringLiteral("\nArchitecture:")),
          "report identifies package build architecture rather than device architecture");
    const QString mainPrivateRoot = home.path() + QStringLiteral("/live-manager");
    check(ErrorLog::startPersistence(mainPrivateRoot, &error), "start manager storage");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("private secret"), true);
    check(!ErrorLog::detailedCaptureEnabled(), "detailed capture starts disabled");
    check(!ErrorLog::report().contains(QStringLiteral("private secret")), "safe report redacts message");
    QString disabledPath;
    check(!ErrorLog::report().contains(QStringLiteral("Android runtime error")) &&
          !ErrorLog::saveReport(&disabledPath, &error) && disabledPath.isEmpty(),
          "logging off keeps no local events and cannot export");
    const QString gpuSummary = QStringLiteral("GPU Canvas performance: interval_ms=10000 frames=123 failed=0 samples=12 "
        "producer_us=123 producer_max_us=25 qt_wait_us=45 qt_wait_max_us=5 "
        "readbacks=2 readback_samples=2 readback_us=20 readback_max_us=15");
    const QString fullGpuSummary = QString::fromLatin1(FullGpuSummary);
    const QString canvasCopySummary = fullGpuSummary + QStringLiteral(" canvas_copies_gpu=3");
    ErrorLog::record(QStringLiteral("Qt"), gpuSummary, false);
    check(!ErrorLog::report().contains(gpuSummary), "GPU summary omitted while detailed capture is disabled");
    check(ErrorLog::setDetailedEnabled(true, &error), "enable detailed capture");
    check(ErrorLog::detailedCaptureEnabled(), "detailed capture state is visible");
    ErrorLog::record(QStringLiteral("Standalone"), QStringLiteral("Standalone API: incompatible"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Standalone API: incompatible")),
          "standalone API mismatch appears in diagnostic overlay");
    ErrorLog::record(QStringLiteral("Standalone"), QStringLiteral("Standalone splash: waiting for the first scene frame"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Splash: waiting for scene")),
          "splash waiting state appears in diagnostic overlay");
    ErrorLog::record(QStringLiteral("Standalone"), QStringLiteral("Standalone splash: first scene frame presented"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Splash: scene presented")),
          "splash completion appears in diagnostic overlay");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("droidmedia started: PRIVATE-DETAIL"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("uninteresting output"), false);
    ErrorLog::record(QStringLiteral("worker stderr"), QStringLiteral("Shared microG client ordered broad"), false);
    ErrorLog::record(QStringLiteral("worker stderr"), QStringLiteral("cast dispatch failed: PRIVATE-INTENT\n"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("droidmedia started")) &&
          ErrorLog::overlayText().contains(QStringLiteral("ordered broadcast")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("uninteresting")), "overlay captures filtered redacted complete lines");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Shared microG client account result: cancelled"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Shared microG client ordered broadcast received"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("droidmedia stop timed out; disabling hardware decoder for this process"), false);
    ErrorLog::record(QStringLiteral("controller stderr"), QStringLiteral("ACL codec: first hardware picture\nACL codec: video software decoder selected\n"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("account result: cancelled")) &&
          ErrorLog::overlayText().contains(QStringLiteral("ordered broadcast received")) &&
          ErrorLog::overlayText().contains(QStringLiteral("droidmedia stop timed out")) &&
          ErrorLog::overlayText().contains(QStringLiteral("first hardware picture")) &&
          ErrorLog::overlayText().contains(QStringLiteral("video software decoder selected")),
          "overlay distinguishes account, broadcast and decoder outcomes");
    const QString mppSummary = QStringLiteral("ACL codec: mpp performance: interval_ms=3000 push=30 push_us=3000 push_max_us=400 "
        "pull=60 pull_us=2000 pull_max_us=300 get=90 empty=60 get_us=1000 get_max_us=200 copy=30 copy_us=500 copy_max_us=100");
    ErrorLog::record(QStringLiteral("controller stderr"), mppSummary + QStringLiteral(" PRIVATE-MPP\n"), false);
    check(!ErrorLog::overlayText().contains(QStringLiteral("MPP max us:")) &&
          !ErrorLog::report().contains(QStringLiteral("PRIVATE-MPP")), "malformed MPP summary is not exposed");
    ErrorLog::record(QStringLiteral("controller stderr"), mppSummary + QLatin1Char('\n'), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("MPP max us: push 400, get 200, copy 100")) &&
          ErrorLog::report().contains(mppSummary), "MPP summary reports bounded timings");
    const char *cameraStills[][2] = {
        {"camera: still capture is not ready after applying encoding settings", "Camera: still not ready after settings"},
        {"camera: still capture failed: backend error", "Camera: native still failed"},
    };
    for (const auto &event : cameraStills) {
        ErrorLog::record(QStringLiteral("Qt"), QString::fromLatin1(event[0]) + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().contains(QString::fromLatin1(event[1])) &&
              !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
              "camera still overlay reports fixed events without raw details");
    }
    const char *galleryEvents[][2] = {
        {"Gallery: open failed: error_code", "Gallery: open failed"},
        {"Gallery: cannot share image: reason", "Gallery: cannot share image"},
        {"Gallery: image could not be read", "Gallery: image could not be read"},
    };
    for (const auto &event : galleryEvents) {
        ErrorLog::record(QStringLiteral("Qt"), QString::fromLatin1(event[0]) + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().contains(QString::fromLatin1(event[1])) &&
              !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
              "gallery overlay reports fixed events without raw details");
    }
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("ACL store: embedded frame received PRIVATE"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Store: embedded frame received")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
          "embedded store overlay excludes raw details");
    const char *auroraStyles[][2] = {
        {"ACL aurora-style: switch fallback drawn", "Aurora style: switch fallback"},
        {"ACL aurora-style: switch platform drawn", "Aurora style: switch platform"},
        {"ACL aurora-style: checkbox platform drawn", "Aurora style: checkbox platform"},
        {"ACL aurora-style: radio platform drawn", "Aurora style: radio platform"},
        {"ACL aurora-style: list choice platform drawn", "Aurora style: list choice platform"},
        {"ACL aurora-style: dialog choice platform drawn", "Aurora style: dialog choice platform"},
        {"ACL aurora-style: checked list item platform drawn", "Aurora style: checked list item platform"},
        {"ACL aurora-style: spinner list item platform drawn", "Aurora style: spinner list item platform"},
        {"ACL aurora-style: edittext platform drawn", "Aurora style: edittext platform"},
        {"ACL aurora-style: autocomplete platform drawn", "Aurora style: autocomplete platform"},
        {"ACL aurora-style: spinner platform drawn", "Aurora style: spinner platform"},
        {"ACL aurora-style: imagebutton platform drawn", "Aurora style: imagebutton platform"},
        {"ACL aurora-style: togglebutton platform drawn", "Aurora style: togglebutton platform"},
        {"ACL aurora-style: progress fallback drawn", "Aurora style: progress fallback"},
        {"ACL aurora-style: progress platform drawn", "Aurora style: progress platform"},
        {"ACL aurora-style: seekbar platform drawn", "Aurora style: seekbar platform"},
        {"ACL aurora-style: busy fallback drawn", "Aurora style: busy fallback"},
        {"ACL aurora-style: indeterminate fallback drawn", "Aurora style: indeterminate fallback"},
        {"ACL aurora-style: system icon drawn", "Aurora style: system icon drawn"},
        {"ACL aurora-style: system icon unavailable", "Aurora style: system icon unavailable"},
        {"ACL aurora-style: unmapped icon recorded", "Aurora style: unmapped icon recorded"},
        {"ACL aurora-style: unmapped icon file unavailable", "Aurora style: unmapped icon file unavailable"},
        {"ACL aurora-style: background icon name recognized", "Aurora style: background icon name recognized"},
        {"ACL aurora-style: background icon contour recognized", "Aurora style: background icon contour recognized"},
        {"ACL aurora-style: background icon queue full", "Aurora style: background icon queue full"},
        {"ACL aurora-style: background icon recognition unavailable", "Aurora style: background icon recognition unavailable"},
        {"ACL aurora-style: background icon priority unavailable", "Aurora style: background icon priority unavailable"},
    };
    for (const auto &event : auroraStyles) {
        ErrorLog::record(QStringLiteral("Android"), QString::fromLatin1(event[0]) + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().contains(QString::fromLatin1(event[1])) &&
              !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
              "Aurora style overlay reports drawn controls without raw details");
    }
    const char *backPreviews[] = {
        "Back preview: previous CPU frame saved",
        "Back preview: previous GPU frame saved",
        "Back preview: previous native scene saved",
        "Back preview: native scene frame after Back",
        "Back preview: previous frame unavailable",
        "Back preview: current CPU frame",
        "Back preview: current GPU frame",
        "Back preview: current native scene",
        "Back preview: unable to capture current GPU frame",
        "Back preview reason: frame not current",
        "Back preview reason: external frame pending",
        "Back preview reason: frame size invalid",
        "Back preview reason: surface unavailable",
        "Back preview reason: capture busy",
        "Back preview reason: GPU canvas unavailable",
        "Back preview reason: GPU composition pending",
        "Back preview reason: GPU layers present",
        "Back preview reason: grab request failed",
        "Back preview reason: capture stale or invalid",
        "Back preview reason: capture timeout",
        "Back preview reason: capture scheduling failed",
    };
    for (const char *event : backPreviews) {
        ErrorLog::record(QStringLiteral("Qt"), QString::fromLatin1(event) + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().contains(QString::fromLatin1(event)) &&
              !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
              "back preview overlay reports fixed events without raw details");
    }
    const char *backgroundTasks[][2] = {
        {"FCM persisted", "FCM: persisted"},
        {"FCM receiver completed", "FCM: receiver completed"},
        {"FCM receiver failed; retained", "FCM: receiver failed, retained"},
        {"FCM acknowledgement failed", "FCM: acknowledgement failed"},
        {"task registered", "Background task: registered"},
        {"task registration failed", "Background task: registration failed"},
        {"native task started without window", "Background task: started without window"},
        {"task deferred; app data locked, pending retained", "Background task: app data locked, pending retained"},
        {"task timed out; pending retained", "Background task: timed out, pending retained"},
        {"task delivery completed", "Background task: delivery completed"},
        {"task delivery failed; pending retained", "Background task: delivery failed, pending retained"},
        {"FCM channel unavailable; local alarms only", "Background task: FCM unavailable, local alarms only"},
        {"foreground handoff completed; unacknowledged deliveries retained", "Background task: foreground handoff completed, pending retained"},
        {"foreground handoff failed", "Background task: foreground handoff failed"},
    };
    for (const auto &event : backgroundTasks) {
        ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("ACL background: ") + QString::fromLatin1(event[0]) + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().contains(QString::fromLatin1(event[1])) &&
              !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
              "background task overlay reports fixed events without raw details");
    }
    const char *backgroundAlarms[][2] = {
        {"ACL background: alarm persisted", "Alarm: persisted"},
        {"ACL background: alarms restored", "Alarm: restored"},
        {"ACL background: alarm receiver completed", "Alarm: receiver completed"},
        {"ACL background: alarm persistence failed", "Alarm: persistence failed"},
        {"ACL background: alarm cancellation failed", "Alarm: cancellation failed"},
        {"ACL background: alarm update failed", "Alarm: update failed"},
        {"ACL background: alarm acknowledgement failed", "Alarm: acknowledgement failed"},
        {"ACL background: alarm receiver failed; retained", "Alarm: receiver failed, retained"},
        {"ACL background: alarm scheduling failed; retained", "Alarm: scheduling failed, retained"},
        {"ACL background: alarm is process-local (unsupported target)", "Alarm: unsupported target, process-local"},
        {"ACL background: alarm is process-local (unsupported payload)", "Alarm: unsupported payload, process-local"},
    };
    for (const auto &event : backgroundAlarms) {
        ErrorLog::record(QStringLiteral("Android"), QString::fromLatin1(event[0]) + QStringLiteral(" PRIVATE"), false);
        check(ErrorLog::overlayText().contains(QString::fromLatin1(event[1])) &&
              !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
              "background alarm overlay reports fixed events without raw details");
    }
    const char *codecFailures[][2] = {
        {"ACL codec: rockchip mpp decoder initialized", "Codec HW: rockchip mpp decoder initialized"},
        {"ACL codec: rockchip mpp first picture", "Codec HW: rockchip mpp first picture"},
        {"ACL codec: rockchip mpp capability rejected", "Codec HW: rockchip mpp capability rejected"},
        {"ACL codec: rockchip mpp buffer synchronization failed", "Codec HW: rockchip mpp buffer synchronization failed"},
        {"ACL codec: rockchip mpp output frame error", "Codec HW: rockchip mpp output frame error"},
        {"ACL codec: hardware replay limit reached", "Codec HW: replay limit reached"},
        {"ACL codec: droidmedia hardware fallback active", "Codec HW: droidmedia fallback active"},
        {"ACL codec: droidmedia decoder or FFmpeg 8 unavailable", "decoder or FFmpeg 8 unavailable"},
        {"ACL codec: droidmedia library or ABI unavailable", "library or ABI unavailable"},
        {"ACL codec: droidmedia capability check rejected", "capability check rejected"},
        {"ACL codec: droidmedia create or configure failed", "create or configure failed"},
        {"ACL codec: droidmedia start failed", "start failed"},
        {"ACL codec: droidmedia decoder initialization failed", "Codec HW: droidmedia initialization failed"},
        {"ACL codec: droidmedia queue timeout", "queue timeout"},
        {"ACL codec: droidmedia queue wait failed", "queue wait failed"},
        {"ACL codec: droidmedia queue failed", "queue failed"},
        {"ACL codec: droidmedia drain timeout", "drain timeout"},
        {"ACL codec: droidmedia drain wait failed", "drain wait failed"},
        {"ACL codec: droidmedia drain failed", "drain failed"},
        {"ACL codec: droidmedia dequeue failed", "dequeue failed"},
        {"Unsupported droidmedia output color format 0x1234", "unsupported output format"},
        {"ACL codec: droidmedia output frame rejected", "output frame rejected"},
        {"ACL codec: droidmedia asynchronous error", "asynchronous decoder error"},
        {"ACL codec: droidmedia replay limit reached", "replay limit reached"},
        {"ACL codec: AAC FFmpeg 62 initialization failed (-1)", "Codec AAC: FFmpeg 8 initialization failed"},
        {"ACL codec: AAC FFmpeg 61 initialization failed (-1)", "Codec AAC: FFmpeg 7 initialization failed"},
        {"ACL codec: video FFmpeg 62 initialization failed (-1)", "Codec video: FFmpeg 8 initialization failed"},
        {"ACL codec: video FFmpeg 61 initialization failed (-1)", "Codec video: FFmpeg 7 initialization failed"},
        {"AndroidCompatibilityLayer audio codec: decoder initialization failed", "Codec: decoder initialization failed"},
        {"droidmedia disabled after a stop failure", "disabled after stop failure"},
        {"cannot start bounded droidmedia stop", "stop worker unavailable"},
    };
    for (const auto &failure : codecFailures) {
        const QString line = QString::fromLatin1(failure[0]) + QStringLiteral(" PRIVATE-DATA\n");
        ErrorLog::record(QStringLiteral("controller stderr"), line.left(12), false);
        ErrorLog::record(QStringLiteral("controller stderr"), line.mid(12), false);
        check(ErrorLog::overlayText().contains(QString::fromLatin1(failure[1])) &&
              !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE-DATA")),
              "standalone stderr overlay shows a fixed codec failure without raw data");
    }
    const QString beforeGoogleStartup = ErrorLog::overlayText();
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Google services already running"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Shared microG identity already started"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Google checkin completed without error"), false);
    check(ErrorLog::overlayText() == beforeGoogleStartup,
          "normal Google startup and unrelated text do not imply sign-in failure");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Shared microG service bind failed. PRIVATE-DETAIL"), true);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Google account is unavailable"), true);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Another Google sign-in is active or the account screen is unavailable"), true);
    check(ErrorLog::overlayText().contains(QStringLiteral("Google / microG: bind failed")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Google / microG: requested account unavailable")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Google / microG: sign-in busy or screen unavailable")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
          "Google overlay reports fixed reasons without guessing or exposing details");
    const char *gmsStartup[][2] = {
        {"Shared microG client channel ready.", "client channel ready"},
        {"Shared microG client channel open failed.", "client channel open failed"},
        {"W/GmsClient: unable to connect to service: PRIVATE-ACTION", "GMS service connection failed"},
        {"W/ServiceBindIntentUtils: Dynamic intent resolution failed: PRIVATE-DETAIL", "dynamic service resolution failed"},
        {"E/DynamiteModule: Invalid GmsCore APK, remote loading disabled.", "GMS module package unavailable"},
    };
    for (const auto &event : gmsStartup) {
        ErrorLog::record(QStringLiteral("Android"), QString::fromLatin1(event[0]), false);
        check(ErrorLog::overlayText().contains(QStringLiteral("Google / microG: ") + QString::fromLatin1(event[1])) &&
              !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE")),
              "GMS startup overlay distinguishes channel, binding, resolution and module failures");
    }
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("Shared microG module APK ready."), false);
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("Shared microG module APK unavailable: PRIVATE-APK-DETAIL"), true);
    check(ErrorLog::overlayText().contains(QStringLiteral("microG module: APK ready")) &&
          ErrorLog::overlayText().contains(QStringLiteral("microG module: APK unavailable")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE-APK-DETAIL")),
          "overlay reports module APK availability without details or TLS provider claims");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("ACL background: job 87 waiting for network"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Background job: waiting for network")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("job 87")),
          "network wait enters the overlay without the job ID");
    ErrorLog::record(QStringLiteral("Core"), QStringLiteral("ACL scheduling: background policy applied"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Thread scheduling: background policy applied")),
          "guest thread scheduling change enters the overlay");
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("Experimental GPU Canvas active; Android 2D draws into a shared GLES texture"), false);
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("Experimental GPU Canvas falling back to CPU: shared OpenGL context is unavailable"), true);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("ACL background: job started"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("ACL background: job finished"), false);
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("ACL notification: posted"), false);
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("ACL notification: removed"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("GPU Canvas active")) &&
          ErrorLog::overlayText().contains(QStringLiteral("shared context unavailable")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Background job: started")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Background job: finished")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Android notification: posted")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Android notification: removed")),
          "overlay reports GPU, background work and notification transitions");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("System notification service is unavailable (D-Bus org.example.Error: PRIVATE-DATA)."), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("System notification permission denied (D-Bus org.freedesktop.DBus.Error.AccessDenied: PRIVATE-DATA)."), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("System notification post failed (PRIVATE-DATA)."), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("System notification update failed (PRIVATE-DATA)."), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("System notification cancellation failed."), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Android notification limit reached."), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Android notification: D-Bus unavailable")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Android notification: permission denied")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Android notification: post failed")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Android notification: update failed")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Android notification: cancel failed")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Android notification: limit reached")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE-DATA")),
          "notification overlay reports fixed failure reasons without raw details");
    const QString beforeBenignNotificationText = ErrorLog::overlayText();
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("notification classification is unavailable in this runtime"), false);
    check(ErrorLog::overlayText() == beforeBenignNotificationText,
          "notification overlay ignores normal fallback");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Shared microG disconnect notification failed"), false);
    check(ErrorLog::overlayText().endsWith(QStringLiteral("Crash or bridge error")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("Android notification: error")),
          "unrelated microG notification text is not classified as a notification failure");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("ACL background: job stopped"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Background job: cancelled by app")),
          "job stop reports the only modeled stop cause");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("ACL background: foreground service stopped"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Foreground service: finished")),
          "normal foreground-service completion is not shown as an error");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("ACL background: WorkManager job started"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("ACL background: WorkManager job finished"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("ACL background: WorkManager job stopped"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("WorkManager job: started")) &&
          ErrorLog::overlayText().endsWith(QStringLiteral("WorkManager job: finished")),
          "normal WorkManager stop is displayed as finished");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("media: extractor: 0 compressed tracks"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("media: extractor: 12 compressed tracks"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Media extractor: no compressed tracks")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Media extractor: compressed tracks available")),
          "overlay distinguishes empty and populated compressed extractors");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Shared microG Binder descriptors sent PRIVATE-FD"), false);
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("Shared microG Binder descriptors received PRIVATE-FD"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("Shared microG Binder descriptors sent")) &&
          ErrorLog::overlayText().contains(QStringLiteral("Shared microG Binder descriptors received")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE-FD")),
          "overlay distinguishes descriptor transfer directions without exposing details");
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("WebView GPU: native EGL texture capture ready PRIVATE-WEBVIEW"), false);
    ErrorLog::record(QStringLiteral("Qt"), QStringLiteral("WebView GPU: native EGL texture capture unavailable; software fallback PRIVATE-WEBVIEW"), false);
    check(ErrorLog::overlayText().contains(QStringLiteral("WebView GPU: capture ready")) &&
          ErrorLog::overlayText().contains(QStringLiteral("WebView GPU: software fallback")) &&
          !ErrorLog::overlayText().contains(QStringLiteral("PRIVATE-WEBVIEW")),
          "overlay distinguishes WebView GPU capability and software fallback without details");
    for (int i = 0; i < 10; ++i)
        ErrorLog::record(QStringLiteral("Android"), QStringLiteral("notification delivery failed"), false);
    check(ErrorLog::overlayText().split(QLatin1Char('\n')).size() == 6 &&
          !ErrorLog::overlayText().contains(QStringLiteral("droidmedia started")),
          "overlay retains only the most recent bounded events");
    ErrorLog::record(QStringLiteral("PauseTest"), QStringLiteral("before hold"), false);
    check(ErrorLog::setDetailedPaused(true) && !ErrorLog::detailedCaptureEnabled(), "pause detailed capture");
    check(ErrorLog::overlayText().isEmpty(), "overlay hidden when capture is paused");
    ErrorLog::record(QStringLiteral("PauseTest"), QStringLiteral("during hold"), false);
    QString pausedReport;
    check(ErrorLog::detailedReport(&pausedReport, &error) &&
          pausedReport.contains(QStringLiteral("before hold")) &&
          !pausedReport.contains(QStringLiteral("during hold")), "pause retains previous events without recording new ones");
    check(ErrorLog::setDetailedPaused(false) && ErrorLog::detailedCaptureEnabled(), "resume detailed capture");
    ErrorLog::record(QStringLiteral("PauseTest"), QStringLiteral("after hold"), false);
    check(ErrorLog::detailedReport(&pausedReport, &error) &&
          pausedReport.contains(QStringLiteral("before hold")) &&
          pausedReport.contains(QStringLiteral("after hold")) &&
          !pausedReport.contains(QStringLiteral("during hold")), "resume retains prior events");
    const QString rpmEvent = QStringLiteral("Standalone RPM: pid=123 request=1 event=stage-build");
    ErrorLog::record(QStringLiteral("Qt"), rpmEvent, false);
    ErrorLog::record(QStringLiteral("Qt"), rpmEvent + QStringLiteral(" PRIVATE-RPM"), false);
    ErrorLog::record(QStringLiteral("Qt"),
                     QStringLiteral("Standalone RPM: pid=123 request=1 event=stage-PRIVATE-RPM"), false);
    check(ErrorLog::report().contains(rpmEvent) &&
          !ErrorLog::report().contains(QStringLiteral("PRIVATE-RPM")),
          "safe RPM events are strictly filtered");
    ErrorLog::record(QStringLiteral("Android"), QStringLiteral("another private secret"), true);
    check(ErrorLog::report().contains(QStringLiteral("Android runtime error")) &&
          !ErrorLog::report().contains(QStringLiteral("another private secret")), "safe report retains only error category");
    ErrorLog::record(QStringLiteral("Qt"), gpuSummary + QStringLiteral(" PRIVATE-GPU"), false);
    ErrorLog::record(QStringLiteral("Qt"), gpuSummary, false);
    {
        DiagnosticLog localDiagnostics;
        check(localDiagnostics.start(&error, false), "start local Qt diagnostics");
        qInfo("%s", qPrintable(canvasCopySummary));
    }
    ErrorLog::record(QStringLiteral("Qt"), fullGpuSummary + QStringLiteral(" PRIVATE-GPU"), false);
    const QString partialCacheSummary = fullGpuSummary.left(fullGpuSummary.lastIndexOf(QLatin1Char(' ')));
    ErrorLog::record(QStringLiteral("Qt"), partialCacheSummary, false);
    const QString extendedGpuSummary = gpuSummary + QStringLiteral(
        " readback_flush=1 readback_filter=2 readback_self=3 readback_gl_us=4 readback_convert_us=5");
    const QString presentGpuSummary = extendedGpuSummary + QStringLiteral(" readback_present=6");
    ErrorLog::record(QStringLiteral("Qt"), extendedGpuSummary, false);
    ErrorLog::record(QStringLiteral("Qt"), presentGpuSummary, false);
    ErrorLog::record(QStringLiteral("Qt"), gpuSummary + QStringLiteral(" readback_flush=1 PARTIAL-GPU"), false);
    ErrorLog::record(QStringLiteral("Qt"), gpuSummary + QStringLiteral(" readback_present=6"), false);
    ErrorLog::record(QStringLiteral("Qt"), gpuSummary + QStringLiteral(" readback_present=6 PARTIAL-PRESENT"), false);
    check(ErrorLog::report().contains(gpuSummary) &&
          ErrorLog::report().contains(extendedGpuSummary) &&
          ErrorLog::report().contains(presentGpuSummary) &&
          ErrorLog::report().contains(canvasCopySummary) &&
          !ErrorLog::report().contains(partialCacheSummary + QLatin1Char('\n')) &&
          !ErrorLog::report().contains(QStringLiteral("PRIVATE-GPU")) &&
          !ErrorLog::report().contains(QStringLiteral("PARTIAL-GPU")) &&
          !ErrorLog::report().contains(gpuSummary + QStringLiteral(" readback_present=6")) &&
          !ErrorLog::report().contains(QStringLiteral("PARTIAL-PRESENT")), "safe GPU summary is strictly filtered");
    QString detailed;
    QDBusConnection bus = QDBusConnection::sessionBus();
    Identity identity;
    QTemporaryDir sharedLogRoot;
    check(sharedLogRoot.isValid(), "create organization snapshot root");
    check(ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("Organization snapshots are not configured.")),
          "uninitialized snapshot root is reported");
    check(!ErrorLog::setStandaloneSnapshotRoot(sharedLogRoot.path() + QStringLiteral("/missing"), &error) &&
          !error.isEmpty() && ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("Organization files directory is unavailable.")),
          "snapshot root failure is reported without exposing its path");
    check(bus.registerService(QStringLiteral("ru.omp.am")) &&
          bus.registerVirtualObject(QStringLiteral("/ru/omp/am"), &identity) &&
          bus.registerService(QStringLiteral("ru.androidcompatibilitylayer.appmanager")) &&
          ErrorLog::startCollector(&error), "start manager collector");
    check(ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("No requests: standalone may not have started")),
          "missing standalone connection is visible in detailed report");
    QProcess child;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&child, static_cast<void (QProcess::*)(int, QProcess::ExitStatus)>(&QProcess::finished),
                     &loop, &QEventLoop::quit);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    {
        QTemporaryDir rotationRoot;
        const QString directory = rotationRoot.path() +
            QStringLiteral("/AndroidCompatibilityLayer-Standalone-Logs");
        check(rotationRoot.isValid() && QDir().mkdir(directory), "create snapshot rotation directory");
        QFile captureState(QDir(directory).filePath(QStringLiteral(".capture-state")));
        const QByteArray generation("100000000000000000000000000000000");
        check(captureState.open(QIODevice::WriteOnly) &&
              captureState.write(generation) == generation.size(), "initialize rotation capture state");
        captureState.close();
        QStringList paths;
        for (int i = 0; i < 32; ++i) {
            const QString instance = QStringLiteral("%1").arg(i, 32, 16, QLatin1Char('0'));
            const QString path = QDir(directory).filePath(QStringLiteral("standalone-%1.log").arg(instance));
            QFile file(path);
            const QByteArray header = "ACL-STANDALONE-LOG\t2\t" + instance.toLatin1() +
                "\tru.androidcompatibilitylayer.Android0123456789abcdef01234567\n";
            check(file.open(QIODevice::WriteOnly) && file.write(header) == header.size(),
                  "create rotation fixture");
            file.close();
            const struct utimbuf times = { 1000000000 + i, 1000000000 + i };
            check(::utime(QFile::encodeName(path).constData(), &times) == 0, "set fixture age");
            paths.append(path);
        }
        QFile unrelated(QDir(directory).filePath(QStringLiteral("keep.txt")));
        check(unrelated.open(QIODevice::WriteOnly) && unrelated.write("keep") == 4,
              "create unrelated file");
        unrelated.close();
        child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-snapshot")
                    << rotationRoot.path());
        timeout.start(5000);
        loop.exec();
        check(child.state() == QProcess::NotRunning && child.exitCode() == 0 &&
              !QFileInfo::exists(paths.at(0)) && QFileInfo::exists(paths.at(1)) &&
              QFileInfo::exists(unrelated.fileName()) &&
              QDir(directory).entryList(QStringList() << QStringLiteral("standalone-*.log"),
                                        QDir::Files).size() == 32,
              "rotation removes oldest snapshot and keeps other files");

        const QString lockName = QDir(directory).filePath(
            QStringLiteral("standalone-%1.lock").arg(QStringLiteral("%1").arg(1, 32, 16, QLatin1Char('0'))));
        const int locked = ::open(QFile::encodeName(lockName).constData(), O_RDWR | O_CREAT, 0644);
        check(locked >= 0 && ::flock(locked, LOCK_EX | LOCK_NB) == 0, "lock oldest snapshot");
        child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-snapshot")
                    << rotationRoot.path());
        timeout.start(5000);
        loop.exec();
        check(child.state() == QProcess::NotRunning && child.exitCode() == 0 &&
              QFileInfo::exists(paths.at(1)) && !QFileInfo::exists(paths.at(2)) &&
              QDir(directory).entryList(QStringList() << QStringLiteral("standalone-*.log"),
                                        QDir::Files).size() == 32,
              "rotation skips a locked snapshot");
        ::flock(locked, LOCK_UN);
        ::close(locked);

        check(QFile::remove(paths.at(1)) &&
              ::symlink(QFile::encodeName(unrelated.fileName()).constData(),
                        QFile::encodeName(paths.at(1)).constData()) == 0,
              "create snapshot symlink fixture");
        QFile invalid(paths.at(3));
        check(invalid.open(QIODevice::WriteOnly | QIODevice::Truncate) && invalid.write("invalid\n") == 8,
              "create invalid snapshot fixture");
        invalid.close();
        const struct utimbuf invalidTimes = { 1000000003, 1000000003 };
        check(::utime(QFile::encodeName(paths.at(3)).constData(), &invalidTimes) == 0,
              "set invalid fixture age");
        child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-snapshot")
                    << rotationRoot.path());
        timeout.start(5000);
        loop.exec();
        check(child.state() == QProcess::NotRunning && child.exitCode() == 0 &&
              QFileInfo(paths.at(1)).isSymLink() && QFileInfo::exists(paths.at(3)) &&
              !QFileInfo::exists(paths.at(4)) && QFileInfo::exists(unrelated.fileName()),
              "rotation preserves symlinks and invalid snapshot files");
    }
    identity.managerChild = true;
    child.start(app.applicationFilePath(), QStringList() << QStringLiteral("child"));
    timeout.start(5000);
    loop.exec();
    check(child.state() == QProcess::NotRunning && child.exitCode() == 0, "manager child process completed");
    identity.managerChild = false;
    check(ErrorLog::report().contains(QStringLiteral("Android runtime error: SecurityException")) &&
          !ErrorLog::report().contains(QStringLiteral("remote private secret")), "remote safe report redacted");
    const QString snapshotDirectory = sharedLogRoot.path() +
        QStringLiteral("/AndroidCompatibilityLayer-Standalone-Logs");
    check(QDir().mkdir(snapshotDirectory), "create shared snapshot directory");
    QFile captureState(QDir(snapshotDirectory).filePath(QStringLiteral(".capture-state")));
    const QByteArray generation("100000000000000000000000000000000");
    check(captureState.open(QIODevice::WriteOnly) &&
          captureState.write(generation) == generation.size(), "initialize shared capture state");
    captureState.close();
    child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-snapshot")
                << sharedLogRoot.path());
    timeout.start(5000);
    loop.exec();
    check(child.state() == QProcess::NotRunning && child.exitCode() == 0,
          "snapshot-only standalone process completed");
    const QStringList snapshotNames = QDir(snapshotDirectory).entryList(
        QStringList() << QStringLiteral("standalone-*.log"), QDir::Files);
    check(snapshotNames.size() == 1, "standalone publishes one per-instance snapshot");
    QString standaloneSnapshotPath = QDir(snapshotDirectory).filePath(snapshotNames.first());
    QFile snapshotFile(standaloneSnapshotPath);
    check(snapshotFile.open(QIODevice::ReadOnly) &&
          snapshotFile.readAll().count("snapshot-only private event") == 1,
          "snapshot contains the standalone event once");
    check(ErrorLog::setStandaloneSnapshotRoot(sharedLogRoot.path(), &error, true),
          "configure snapshot root when background manager opens");
    check(ErrorLog::detailedReport(&detailed, &error) &&
          detailed.count(QStringLiteral("snapshot-only private event")) == 1 &&
          detailed.contains(QStringLiteral("untrusted shared file")) &&
          detailed.contains(QStringLiteral("organization apps may access it")),
          "manager view reads standalone records from the shared file exactly once");
    {
        ErrorLog::record(QStringLiteral("test"), QStringLiteral("feed newer manager line"), false);
        QString feed;
        bool more = false;
        check(ErrorLog::recentLines(QString(), 200, &feed, &more, &error) &&
              feed.contains(QStringLiteral("[Android0123456789abcdef01234567] [Android] snapshot-only private event")) &&
              feed.indexOf(QStringLiteral("feed newer manager line")) <
                  feed.indexOf(QStringLiteral("snapshot-only private event")),
              "log feed merges standalone lines with manager lines, newest first");
        check(ErrorLog::recentLines(QStringLiteral("SNAPSHOT-ONLY"), 200, &feed, &more, &error) &&
              feed.count(QLatin1Char('\n')) == 1 && !more,
              "log feed search returns only matching standalone lines");
        check(ErrorLog::recentLines(QString(), 1, &feed, &more, &error) &&
              feed.count(QLatin1Char('\n')) == 1 && more,
              "log feed respects its line limit");
    }
    check(!ErrorLog::report().contains(QStringLiteral("snapshot-only private event")),
          "snapshot-only standalone content does not enter the D-Bus event history");
    ErrorLog::record(QStringLiteral("test"), QStringLiteral("detailed secret"), false);
    check(ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("detailed secret")) &&
          detailed.contains(fullGpuSummary) &&
          detailed.contains(fullGpuSummary + QStringLiteral(" PRIVATE-GPU")),
          "full local GPU metrics are retained only in the opt-in detailed report");
    check(!ErrorLog::report().contains(QStringLiteral("PRIVATE-GPU")),
          "unstructured local GPU payload is excluded from the safe report");
    check(detailed.contains(QStringLiteral("remote private secret")), "remote detailed event collected");
    check(detailed.contains(QStringLiteral("Log transport (manager process only):")) &&
          detailed.contains(QStringLiteral("Client diagnostics (untrusted, no log data):")) &&
          detailed.contains(QStringLiteral("probe / started = ")) &&
          !detailed.contains(QStringLiteral("append requests=0")) &&
          !detailed.contains(QStringLiteral("test-key")) &&
          !detailed.contains(QStringLiteral("/usr/bin/ru.androidcompatibilitylayer.Android")),
          "transport status is present without remote identity");
    const QString liveSnapshot = mainPrivateRoot + QStringLiteral("/diagnostic-log/manager-state-v1.dat");
    QElapsedTimer persistenceTimer;
    persistenceTimer.start();
    bool remotePersisted = false;
    while (persistenceTimer.elapsed() < 10000 && !remotePersisted) {
        app.processEvents();
        QFile snapshot(liveSnapshot);
        if (snapshot.open(QIODevice::ReadOnly))
            remotePersisted = snapshot.readAll().contains("remote private secret");
        if (!remotePersisted) QThread::msleep(25);
    }
    check(remotePersisted, "remote events saved automatically");
    check(QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--read-remote") << mainPrivateRoot) == 0,
          "restore remote events in new process");
    check(!QFileInfo::exists(documents + QStringLiteral("/AndroidCompatibilityLayer-Error-Logs")),
          "no export directory before explicit save");
    for (const QString &name : names) {
        QFile old(oldDir + QLatin1Char('/') + name);
        check(old.open(QIODevice::ReadOnly) && old.readAll() == QByteArray("old log"), "old log unchanged");
    }
    const QString failedExportTarget = QDir(documents).filePath(QStringLiteral("AndroidCompatibilityLayer-Error-Logs"));
    QFile failedExportBlocker(failedExportTarget);
    check(failedExportBlocker.open(QIODevice::WriteOnly) &&
          failedExportBlocker.write("block") == 5, "create export failure fixture");
    QString failedPath, cleanupWarning;
    bool partialExport = false;
    check(!ErrorLog::saveDetailedReport(&failedPath, &error, &partialExport, &cleanupWarning) &&
          failedPath.isEmpty() && QFileInfo::exists(standaloneSnapshotPath),
          "failed atomic export preserves shared standalone source");
    failedExportBlocker.close();
    check(QFile::remove(failedExportTarget), "remove export failure fixture");
    QString path;
    check(ErrorLog::saveDetailedReport(&path, &error, &partialExport, &cleanupWarning) &&
          !partialExport && cleanupWarning.isEmpty(), "explicit detailed export");
    check(QFileInfo(path).absolutePath() ==
              QDir(documents).filePath(QStringLiteral("AndroidCompatibilityLayer-Error-Logs")),
          "detailed export is saved in Documents");
    QFile exported(path);
    check(exported.open(QIODevice::ReadOnly), "open detailed export");
    const QByteArray exportedContents = exported.readAll();
    check(exportedContents.contains("detailed secret") &&
              exportedContents.contains("Client diagnostics (untrusted, no log data):") &&
              exportedContents.contains("[Remote source 1; events are untrusted]") &&
              exportedContents.contains("remote private secret") &&
              exportedContents.count("snapshot-only private event") == 1,
          "single detailed export contains manager, D-Bus and shared standalone sections once");
    check(!QFileInfo::exists(standaloneSnapshotPath),
          "successfully exported standalone snapshot is removed from organization storage");
    const QString snapshotLink = QDir(snapshotDirectory).filePath(
        QStringLiteral("standalone-aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa.log"));
    QFile snapshotLinkTarget(home.path() + QStringLiteral("/snapshot-link-target"));
    check(snapshotLinkTarget.open(QIODevice::WriteOnly) && snapshotLinkTarget.write("not a log") == 9 &&
          snapshotLinkTarget.link(snapshotLink), "create untrusted snapshot symlink fixture");
    QString partialPath;
    check(ErrorLog::saveDetailedReport(&partialPath, &error, &partialExport, &cleanupWarning) &&
          partialExport && QFileInfo(snapshotLink).isSymLink(),
          "partial export reports and preserves a symlink snapshot");
    QFile partialExportFile(partialPath);
    check(partialExportFile.open(QIODevice::ReadOnly) &&
          partialExportFile.readAll().contains("Standalone export partial"),
          "partial export marker is written to the file");
    check(QFile::remove(partialPath) && QFile::remove(snapshotLink) && QFile::remove(snapshotLinkTarget.fileName()),
          "remove partial export fixtures");
    check(ErrorLog::saveDetailedReport(&path, &error, &partialExport, &cleanupWarning),
          "subsequent export succeeds after cleanup");
    QFile secondExport(path);
    check(secondExport.open(QIODevice::ReadOnly) &&
          secondExport.readAll().count("snapshot-only private event") == 0,
          "exported standalone lines do not reappear in the next file");
    check(ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("No standalone snapshots found")),
          "empty configured snapshot directory is reported");
    const QString offlineDirectory = snapshotDirectory + QStringLiteral("-offline");
    check(QDir().rename(snapshotDirectory, offlineDirectory) &&
          ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("Organization snapshots unavailable:")) &&
          !detailed.contains(sharedLogRoot.path()) &&
          QDir().rename(offlineDirectory, snapshotDirectory),
          "unavailable snapshot directory is reported without exposing its path");
    child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-snapshot-stress")
                << sharedLogRoot.path());
    timeout.start(60000);
    loop.exec();
    check(child.state() == QProcess::NotRunning && child.exitCode() == 0,
          "large standalone snapshot writer completed");
    check(ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("startup retained")) &&
          detailed.contains(QStringLiteral("important retained error")) &&
          detailed.contains(QStringLiteral("verbose event 6999")) &&
          !detailed.contains(QStringLiteral("Standalone snapshot entries dropped due to limits:")),
          "standalone snapshot retains 7000 events without loss");
    QString stressPath;
    check(ErrorLog::saveDetailedReport(&stressPath, &error, &partialExport, &cleanupWarning) &&
          !partialExport && QFile::remove(stressPath),
          "large standalone snapshot exports without loss");
    child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-snapshot-overflow")
                << sharedLogRoot.path());
    timeout.start(60000);
    loop.exec();
    check(child.state() == QProcess::NotRunning && child.exitCode() == 0,
          "overflowing standalone snapshot writer completed");
    check(ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("startup retained")) &&
          detailed.contains(QStringLiteral("important retained error")) &&
          detailed.contains(QStringLiteral("Standalone snapshot entries dropped due to limits:")),
          "bounded snapshots retain startup, errors and recent events while reporting loss");
    check(ErrorLog::saveDetailedReport(&stressPath, &error, &partialExport, &cleanupWarning) &&
          partialExport, "truncated standalone snapshot exports as partial");
    QFile firstLargeExport(stressPath);
    check(firstLargeExport.open(QIODevice::ReadOnly), "open bounded export");
    const QByteArray firstLargeContents = firstLargeExport.readAll();
    check(firstLargeContents.size() <= 10000000 &&
          firstLargeContents.contains("startup retained") &&
          firstLargeContents.contains("verbose event 6999") &&
          QFile::remove(stressPath), "compacted append log stays within the report limit");
    check(ErrorLog::saveDetailedReport(&stressPath, &error, &partialExport, &cleanupWarning),
          "export after bounded standalone export");
    QFile secondLargeExport(stressPath);
    check(secondLargeExport.open(QIODevice::ReadOnly), "open second bounded export");
    check(!secondLargeExport.readAll().contains("verbose event 6999") && QFile::remove(stressPath),
          "exported standalone events are not repeated");
    child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-snapshot-repeats")
                << sharedLogRoot.path());
    timeout.start(10000);
    loop.exec();
    check(child.state() == QProcess::NotRunning && child.exitCode() == 0,
          "repeated error snapshot writer completed");
    check(ErrorLog::detailedReport(&detailed, &error) &&
          detailed.contains(QStringLiteral("[Repeated 999 additional times; last ")) &&
          detailed.contains(QStringLiteral("[Repeated 1000 additional times; last ")) &&
          detailed.count(QStringLiteral("identical error")) == 4 &&
          detailed.contains(QStringLiteral("[Android] error identical error")) &&
          detailed.contains(QStringLiteral("different error")) &&
          !detailed.contains(QStringLiteral("Standalone snapshot entries dropped due to limits:")),
          "consecutive identical errors retain counts across flushes and distinct errors");
    check(ErrorLog::saveDetailedReport(&stressPath, &error, &partialExport, &cleanupWarning) &&
          !partialExport && QFile::remove(stressPath), "export repeated error snapshot");
    const QString largeManagerEntry(60000, QLatin1Char('m'));
    for (int i = 0; i < 140; ++i)
        ErrorLog::record(QStringLiteral("test"), largeManagerEntry, false);
    const QString triggerPath = sharedLogRoot.path() + QStringLiteral("/update-trigger");
    child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-snapshot-update")
                << sharedLogRoot.path() << triggerPath);
    check(child.waitForStarted(5000), "start concurrent snapshot writer");
    QElapsedTimer publishWait;
    publishWait.start();
    bool beforeSnapshotPublished = false;
    QString updateSnapshotPath;
    while (publishWait.elapsed() < 5000 && !beforeSnapshotPublished) {
        app.processEvents();
        const QStringList currentSnapshots = QDir(snapshotDirectory).entryList(
            QStringList() << QStringLiteral("standalone-*.log"), QDir::Files);
        if (currentSnapshots.size() == 1) {
            updateSnapshotPath = QDir(snapshotDirectory).filePath(currentSnapshots.first());
            QFile current(updateSnapshotPath);
            if (current.open(QIODevice::ReadOnly))
                beforeSnapshotPublished = current.readAll().contains("snapshot-before-export");
        }
        if (!beforeSnapshotPublished) QThread::msleep(5);
    }
    check(beforeSnapshotPublished, "publish snapshot before concurrent export");
    const QString lockPath = updateSnapshotPath.left(updateSnapshotPath.size() - 4) +
                             QStringLiteral(".lock");
    const QString raceTrigger = triggerPath;
    std::atomic<bool> triggerWritten(false);
    std::thread updateDuringExport([&]() {
        const int lockFd = ::open(QFile::encodeName(lockPath).constData(), O_RDWR | O_CLOEXEC);
        if (lockFd < 0) return;
        QElapsedTimer wait;
        wait.start();
        while (wait.elapsed() < 5000 && !triggerWritten.load()) {
            if (::flock(lockFd, LOCK_EX | LOCK_NB) == 0) {
                ::flock(lockFd, LOCK_UN);
                QThread::msleep(1);
                continue;
            }
            if (errno != EWOULDBLOCK && errno != EAGAIN) break;
            const int triggerFd = ::open(QFile::encodeName(raceTrigger).constData(),
                                         O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
            if (triggerFd >= 0) {
                ::write(triggerFd, "go", 2);
                ::close(triggerFd);
                triggerWritten.store(true);
            }
            break;
        }
        ::close(lockFd);
    });
    QString racePath;
    check(ErrorLog::saveDetailedReport(&racePath, &error, &partialExport, &cleanupWarning),
          "export snapshot while another process updates it");
    updateDuringExport.join();
    check(triggerWritten.load(), "writer update overlapped the export lock");
    QFile raceExport(racePath);
    check(raceExport.open(QIODevice::ReadOnly), "open concurrent export");
    const QByteArray raceContents = raceExport.readAll();
    check(raceContents.count("snapshot-before-export") == 1 &&
          raceContents.count("snapshot-during-export") == 0 &&
          raceContents.size() <= 10000000 &&
          !raceContents.contains("[Manager log truncated") &&
          !raceContents.contains("[Report truncated at 10000000 bytes"),
          "sub-limit combined export retains manager and locked snapshot data");
    check(child.waitForFinished(6000) && child.exitCode() == 0,
          "concurrent snapshot writer completes");
    QFile updatedSnapshot(updateSnapshotPath);
    check(updatedSnapshot.open(QIODevice::ReadOnly) &&
          updatedSnapshot.readAll().contains("snapshot-during-export"),
          "new snapshot survives export cleanup");
    QString updatedExportPath;
    check(ErrorLog::saveDetailedReport(&updatedExportPath, &error, &partialExport, &cleanupWarning),
          "export snapshot update after first save");
    QFile updatedExport(updatedExportPath);
    check(updatedExport.open(QIODevice::ReadOnly), "open updated export");
    const QByteArray updatedContents = updatedExport.readAll();
    check(updatedContents.count("snapshot-before-export") == 0 &&
          updatedContents.count("snapshot-during-export") == 1,
          "concurrent update is exported exactly once without repeating prior entries");
    check((exported.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup |
                                      QFile::ReadOther | QFile::WriteOther | QFile::ExeOther)) == 0,
          "export is owner-only");
    check(ErrorLog::saveReport(&path, &error), "explicit short export while detailed logging is enabled");
    QFile shortExport(path);
    check(shortExport.open(QIODevice::ReadOnly), "open short export");
    const QByteArray shortContents = shortExport.readAll();
    check(shortContents.contains("Current process context:") &&
              !shortContents.contains("detailed secret") &&
              !shortContents.contains("remote private secret"),
          "short export omits raw local and remote messages");
    const QDir exportDir(QFileInfo(path).absolutePath());
    QFile standalone(exportDir.filePath(QStringLiteral("StandaloneDiagnostic-test.txt")));
    QFile unrelated(exportDir.filePath(QStringLiteral("notes.txt")));
    const QString link = exportDir.filePath(QStringLiteral("StandaloneDiagnostic-link.txt"));
    check(standalone.open(QIODevice::WriteOnly) && unrelated.open(QIODevice::WriteOnly) &&
          unrelated.link(link), "create saved-log cleanup fixtures");
    standalone.close();
    unrelated.close();
    const QString clearSnapshotPath = QDir(snapshotDirectory).filePath(
        QStringLiteral("standalone-bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb.log"));
    QFile clearSnapshot(clearSnapshotPath);
    check(clearSnapshot.open(QIODevice::WriteOnly) &&
          clearSnapshot.write("ACL-STANDALONE-LOG\t2\tbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb\t"
                              "ru.androidcompatibilitylayer.Android0123456789abcdef01234567\n") > 0,
          "create organization snapshot cleanup fixture");
    int removed = 0;
    check(ErrorLog::clearSavedLogs(removed) && removed == 7 &&
          !QFileInfo::exists(path) && !QFileInfo::exists(exported.fileName()) &&
          !QFileInfo::exists(standalone.fileName()) && !QFileInfo::exists(clearSnapshot.fileName()) &&
          unrelated.exists() && QFileInfo(link).isSymLink(), "clear only saved regular log files");
    check(ErrorLog::clearSavedLogs(removed) && removed == 0 &&
          ErrorLog::detailedReport(&detailed, &error) && detailed.contains(largeManagerEntry),
          "cleanup is repeatable and preserves the current journal");
    check(ErrorLog::clearCurrentLog(&error) && ErrorLog::detailedReport(&detailed, &error) &&
          !detailed.contains(largeManagerEntry), "clear current journal while capture remains enabled");
    exported.close();
    check(exported.open(QIODevice::WriteOnly) && exported.write("user export") > 0,
          "recreate exported log");
    exported.close();
    clearSnapshot.close();
    check(clearSnapshot.open(QIODevice::WriteOnly) && clearSnapshot.write("{}") > 0,
          "recreate shared snapshot");
    clearSnapshot.close();
    check(ErrorLog::clearSavedLogs(removed, false) && removed == 1 &&
          !QFileInfo::exists(clearSnapshot.fileName()) &&
          QFileInfo::exists(exported.fileName()), "clear shared snapshots without deleting exported files");
    {
        QTemporaryDir control;
        check(control.isValid(), "create logging race test control directory");
        auto await = [&](const char *name) {
            QElapsedTimer timer;
            timer.start();
            while (!QFileInfo::exists(QDir(control.path()).filePath(QString::fromLatin1(name))) && timer.elapsed() < 10000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QThread::msleep(5);
            }
            check(QFileInfo::exists(QDir(control.path()).filePath(QString::fromLatin1(name))), "wait for race client marker");
        };
        auto mark = [&](const char *name) {
            QFile file(QDir(control.path()).filePath(QString::fromLatin1(name)));
            check(file.open(QIODevice::WriteOnly), "publish manager race marker");
        };
        child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--standalone-disable-race")
                    << sharedLogRoot.path() << control.path());
        await("ready");
        check(ErrorLog::setDetailedEnabled(false, &error) &&
              ErrorLog::clearSavedLogs(removed, false), "disable and clear while standalone has pending records");
        mark("disabled");
        await("off-done");
        check(ErrorLog::setDetailedEnabled(true, &error), "re-enable after clearing");
        mark("enabled");
        await("quick-ready");
        check(ErrorLog::setDetailedEnabled(false, &error) &&
              ErrorLog::setDetailedEnabled(true, &error), "quickly toggle capture");
        mark("quick-go");
        timeout.start(10000);
        loop.exec();
        check(child.state() == QProcess::NotRunning && child.exitCode() == 0,
              "standalone race client completed");
        const QStringList names = QDir(snapshotDirectory).entryList(
            QStringList() << QStringLiteral("standalone-*.log"), QDir::Files);
        check(names.size() == 1, "one fresh standalone snapshot after re-enable");
        QFile result(QDir(snapshotDirectory).filePath(names.first()));
        check(result.open(QIODevice::ReadOnly), "read race test snapshot");
        const QByteArray contents = result.readAll();
        check(contents.contains("fresh-after-enable") && contents.contains("fresh-after-quick-cycle") &&
              !contents.contains("pending-before-disable") && !contents.contains("pending-before-quick-cycle") &&
              QFileInfo::exists(exported.fileName()), "old pending records stay deleted and exports are preserved");
    }
    {
        const QString marker = QDir(snapshotDirectory).filePath(QStringLiteral(".capture-state"));
        check(unrelated.open(QIODevice::WriteOnly) && unrelated.write("keep") == 4,
              "prepare unrelated capture state target");
        unrelated.close();
        check(QFile::remove(marker) &&
              ::symlink(QFile::encodeName(unrelated.fileName()).constData(),
                        QFile::encodeName(marker).constData()) == 0,
              "replace capture state with a symlink");
        check(!ErrorLog::setDetailedEnabled(false, &error) && !error.isEmpty() &&
              QFileInfo(marker).isSymLink() && unrelated.open(QIODevice::ReadOnly) &&
              unrelated.readAll() == QByteArray("keep"), "capture state rejects symlinks without altering their target");
        unrelated.close();
        check(QFile::remove(marker) && ErrorLog::setDetailedEnabled(true, &error),
              "restore capture state after rejected symlink");
    }
    check(ErrorLog::setDetailedEnabled(false, &error), "disable detailed capture");
    check(!ErrorLog::detailedCaptureEnabled(), "disabled detailed capture state is visible");
    child.start(app.applicationFilePath(), QStringList() << QStringLiteral("--gpu-after-disable"));
    timeout.start(5000);
    loop.exec();
    check(child.state() == QProcess::NotRunning && child.exitCode() == 0 &&
          !ErrorLog::report().contains(QStringLiteral("GPU Canvas fallback (details omitted)")) &&
          !ErrorLog::report().contains(QString::fromLatin1(RemoteGpuSummary)),
          "manager ignores remote events when logging is disabled");
    check(!ErrorLog::detailedReport(&detailed, &error), "disabled detailed report unavailable");
    check(ErrorLog::setDetailedEnabled(true, &error), "re-enable detailed capture");
    check(ErrorLog::detailedReport(&detailed, &error) && !detailed.contains(QStringLiteral("detailed secret")),
          "disabled capture clears detailed memory");
    check(ErrorLog::startCoreChannel(&error), "start core channel");
    QByteArray longLine("core-long-start:");
    longLine += QByteArray(4059, 'x');
    longLine += "\xe2\x82\xac";
    longLine += QByteArray(2000, 'y');
    longLine += ":core-long-end";
    const QByteArray first = QByteArray("core-thread-a:") + QByteArray(6000, 'a') + ":end-a";
    const QByteArray second = QByteArray("core-thread-b:") + QByteArray(6000, 'b') + ":end-b";
    ErrorLog::sendCoreLine(MEGLER_LOG_ERROR, longLine.constData());
    std::thread firstSender([&]() { ErrorLog::sendCoreLine(MEGLER_LOG_INFO, first.constData()); });
    std::thread secondSender([&]() { ErrorLog::sendCoreLine(MEGLER_LOG_INFO, second.constData()); });
    firstSender.join();
    secondSender.join();
    const auto previousHandler = std::signal(SIGUSR1, coreLogSignalHandler);
    check(previousHandler != SIG_ERR && std::raise(SIGUSR1) == 0, "send core log from signal handler");
    check(std::signal(SIGUSR1, previousHandler) != SIG_ERR, "restore signal handler");
    for (int i = 0; i < 100; ++i) {
        const QByteArray event = QByteArray("core-burst-") + QByteArray::number(i) + ":end";
        ErrorLog::sendCoreLine(MEGLER_LOG_INFO, event.constData());
    }
    QElapsedTimer timer;
    timer.start();
    bool received = false;
    while (timer.elapsed() < 5000 && !received) {
        app.processEvents();
        received = ErrorLog::detailedReport(&detailed, &error) &&
            detailed.contains(QString::fromUtf8(longLine)) &&
            detailed.contains(QString::fromUtf8(first)) &&
            detailed.contains(QString::fromUtf8(second)) &&
            detailed.contains(QStringLiteral("core signal handler event")) &&
            detailed.contains(QStringLiteral("core-burst-99:end"));
        QThread::msleep(10);
    }
    check(received, "long UTF-8 and concurrent core messages are reassembled intact");
    for (int i = 0; i < 100; ++i)
        check(detailed.contains(QStringLiteral("core-burst-%1:end").arg(i)),
              "burst is buffered while the Qt event loop is not processing");
    const QByteArray oversized(10000001, 'z');
    ErrorLog::sendCoreLine(MEGLER_LOG_ERROR, oversized.constData());
    timer.restart();
    while (timer.elapsed() < 1500 && !ErrorLog::report().contains(QStringLiteral("events dropped"))) {
        app.processEvents();
        QThread::msleep(10);
    }
    check(ErrorLog::report().contains(QStringLiteral("events dropped")), "oversized core event reported");
    const QString quitRoot = home.path() + QStringLiteral("/core-quit");
    check(QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--core-quit") << quitRoot) == 0 &&
          QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--read-core-quit") << quitRoot) == 0,
          "persist queued core messages on normal shutdown");
    const QString privateRoot = home.path() + QStringLiteral("/manager-private");
    const QString snapshotPath = privateRoot + QStringLiteral("/diagnostic-log/manager-state-v1.dat");
    QProcess writer;
    writer.start(app.applicationFilePath(), QStringList() << QStringLiteral("--write") << privateRoot);
    check(writer.waitForStarted(5000), "start persistent manager process");
    timer.restart();
    bool persisted = false;
    while (timer.elapsed() < 10000 && !persisted) {
        QFile snapshot(snapshotPath);
        if (snapshot.open(QIODevice::ReadOnly))
            persisted = snapshot.readAll().contains("persistent private secret");
        if (!persisted) QThread::msleep(50);
    }
    check(persisted, "automatic snapshot persisted");
    check(QFileInfo(snapshotPath).size() <= 96 * 1024 * 1024, "snapshot size is bounded");
    writer.kill();
    check(writer.waitForFinished(5000), "terminate persistent manager abruptly");
    check(QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--read") << privateRoot) == 0,
          "restore after abrupt termination");
    check(QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--clear") << privateRoot) == 0 &&
          QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--disabled") << privateRoot) == 0,
          "restore cleared detailed history");
    QFile snapshot(snapshotPath);
    check((snapshot.permissions() & (QFile::ReadGroup | QFile::WriteGroup | QFile::ExeGroup |
                                     QFile::ReadOther | QFile::WriteOther | QFile::ExeOther)) == 0,
          "snapshot is owner-only");
    const QString corruptRoot = home.path() + QStringLiteral("/corrupt-private");
    check(QDir().mkpath(corruptRoot + QStringLiteral("/diagnostic-log")), "create corrupt test directory");
    check(QFile::setPermissions(corruptRoot + QStringLiteral("/diagnostic-log"),
                                QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner), "protect corrupt test directory");
    QFile corrupt(corruptRoot + QStringLiteral("/diagnostic-log/manager-state-v1.dat"));
    check(corrupt.open(QIODevice::WriteOnly) && corrupt.write("corrupt") == 7 &&
          corrupt.setPermissions(QFile::ReadOwner | QFile::WriteOwner), "create corrupt snapshot");
    corrupt.close();
    check(QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--corrupt") << corruptRoot) == 0,
          "corrupt snapshot is rejected");
    check(corrupt.open(QIODevice::ReadOnly) && corrupt.readAll() == QByteArray("corrupt"),
          "corrupt snapshot preserved");
    const QString invalidRoot = home.path() + QStringLiteral("/not-a-directory");
    QFile invalid(invalidRoot);
    check(invalid.open(QIODevice::WriteOnly), "create invalid private root");
    invalid.close();
    check(QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--bad-root") << invalidRoot) == 0,
          "storage setup errors are reported");
    check(QProcess::execute(app.applicationFilePath(), QStringList() << QStringLiteral("--fail-write")
                            << (home.path() + QStringLiteral("/write-failure"))) == 0,
          "storage write errors are reported");
    std::puts("Error log OK");
    return 0;
}
