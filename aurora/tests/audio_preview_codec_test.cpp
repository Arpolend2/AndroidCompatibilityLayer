#include "../preview.h"
#include "../back_preview_size.h"
#include "../preview_orientation.h"
#include "../audio_output.h"
#include "../camera_host.h"
#include "../bluetooth_host.h"
#include "../wifi_host.h"
#include "../install_request_host.h"
#include "../picker_host.h"
#include "../preview_keyboard.h"
#include "../preview_text.h"
#include "../sensor_host.h"
#include "../location_host.h"
#include "../runtime_settings.h"
#include "../log_channel.h"
#include "../cef_cookie_store.h"
#include "../../core/src/apk/mg_apk.h"
#include "../../core/src/run/mg_run.h"
#include "preview_shortcuts_stubs.h"

#include <QGuiApplication>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QThread>
#include <QTemporaryDir>

#include <cstdio>
#include <cstring>
#include <atomic>
#include <memory>
#include <thread>
#include <vector>
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
#include "../preview_gpu.h"
#include "../preview_scene_composition.h"
#include <QOffscreenSurface>
#include <QOpenGLFunctions>
#include <functional>
#endif
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

static bool codecConfigured;
static std::vector<int> keys;
struct RecordedPhysicalKey { int code; bool down; int repeat; int meta; int scan; };
static std::vector<RecordedPhysicalKey> recordedPhysicalKeys;
static megler_run_config runConfig;
static bool notifyGuestExit()
{
    if (!runConfig.on_exit) {
        std::fprintf(stderr, "Guest exit callback is unavailable: preview did not start\n");
        return false;
    }
    runConfig.on_exit(runConfig.user, 0, "");
    return true;
}
static int stops;
static QByteArray localeSet;
static uint32_t themeAccent;
static bool themeDark;
static double fixedLatitude;
static double fixedLongitude;
static int surfaceCalls;
static int surfaceRotation;
static int surfaceWidth;
static int surfaceHeight;
static bool cameraDirectoryAlias;
static QByteArray cameraAliasPackage;
static bool cameraStorageRequested;
static bool cameraMetadataValid = true;
static int cameraTargetSdk = 28;
static int cameraMinSdk;
static int cameraWriteMaxSdk;
static int runCalls;
static bool runIsActive;
static bool startTestPlayer(PreviewPlayer &player)
{
    const int previousCalls = runCalls;
    runConfig = {};
    player.start();
    if (runCalls == previousCalls + 1 && runConfig.user == &player && runConfig.on_exit)
        return true;
    std::fprintf(stderr, "Preview did not provide its guest exit callback after starting\n");
    return false;
}
struct RecordedTouch { int phase; int pointer; float x; float y; };
static std::vector<RecordedTouch> recordedTouches;
struct RecordedMouse { int what; float x; float y; float amount; };
static std::vector<RecordedMouse> recordedMice;
static bool mouseSupported;
static void *activityFrameUser;
static megler_activity_frame_observer activityFrameObserver;
static thread_local int activityFrameGeneration;
static QMutex diagnosticMutex;
static QStringList diagnosticMessages;
static std::atomic<int> backCalls(0);
static std::atomic<int> backAnswer(MEGLER_BACK_TAKEN);
static std::atomic<bool> releaseBack(true);
static std::vector<bool> pauseCalls;

static void captureDiagnostic(QtMsgType, const QMessageLogContext &, const QString &message)
{
    QMutexLocker lock(&diagnosticMutex);
    diagnosticMessages.append(message);
}

class TestSurface : public PreviewSurface
{
public:
    using PreviewSurface::keyPressEvent;
    using PreviewSurface::keyReleaseEvent;
    using PreviewSurface::focusOutEvent;
    using PreviewSurface::mousePressEvent;
    using PreviewSurface::mouseMoveEvent;
    using PreviewSurface::mouseReleaseEvent;
    using PreviewSurface::mouseUngrabEvent;
};

class OrientationTestPlayer : public PreviewPlayer
{
public:
    using PreviewPlayer::PreviewPlayer;
    bool scene = false;
    bool usesNativeSceneRenderer() const override { return scene; }
};

static bool checkPhysicalMouseButtons(PreviewPlayer &player)
{
    TestSurface surface;
    surface.setWidth(400);
    surface.setHeight(400);
    surface.setPlayer(&player);
    std::vector<unsigned int> pixels(400 * 400, 0xff000000);
    runConfig.window.present_pixels(runConfig.window.user, pixels.data(), 400, 400, 400 * 4);
    mouseSupported = true;
    recordedTouches.clear();
    recordedMice.clear();

    QMouseEvent leftDown(QEvent::MouseButtonPress, QPointF(150, 150), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent leftMove(QEvent::MouseMove, QPointF(160, 170), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QMouseEvent leftUp(QEvent::MouseButtonRelease, QPointF(160, 170), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    surface.mousePressEvent(&leftDown);
    surface.mouseMoveEvent(&leftMove);
    surface.mouseReleaseEvent(&leftUp);
    if (recordedMice.size() != 3 || recordedMice[0].what != MEGLER_MOUSE_BUTTONS ||
        recordedMice[0].amount != MEGLER_BUTTON_PRIMARY || recordedMice[1].amount != MEGLER_BUTTON_PRIMARY ||
        recordedMice[2].amount != 0 || recordedMice[2].x != 160 || recordedMice[2].y != 170 ||
        !recordedTouches.empty()) return false;

    recordedMice.clear();
    QMouseEvent rightAlongside(QEvent::MouseButtonPress, QPointF(150, 150), Qt::RightButton,
                               Qt::LeftButton | Qt::RightButton, Qt::NoModifier);
    QMouseEvent middleAlongside(QEvent::MouseButtonPress, QPointF(150, 150), Qt::MiddleButton,
                                Qt::LeftButton | Qt::RightButton | Qt::MiddleButton, Qt::NoModifier);
    QMouseEvent rightUpWithOthers(QEvent::MouseButtonRelease, QPointF(150, 150), Qt::RightButton,
                                  Qt::LeftButton | Qt::MiddleButton, Qt::NoModifier);
    QMouseEvent middleUpWithLeft(QEvent::MouseButtonRelease, QPointF(150, 150), Qt::MiddleButton,
                                 Qt::LeftButton, Qt::NoModifier);
    QMouseEvent leftUpAfterOthers(QEvent::MouseButtonRelease, QPointF(150, 150), Qt::LeftButton,
                                  Qt::NoButton, Qt::NoModifier);
    surface.mousePressEvent(&leftDown);
    surface.mousePressEvent(&rightAlongside);
    surface.mousePressEvent(&middleAlongside);
    surface.mouseReleaseEvent(&rightUpWithOthers);
    surface.mouseReleaseEvent(&middleUpWithLeft);
    surface.mouseReleaseEvent(&leftUpAfterOthers);
    const float expected[] = { MEGLER_BUTTON_PRIMARY, MEGLER_BUTTON_PRIMARY | MEGLER_BUTTON_SECONDARY,
        MEGLER_BUTTON_PRIMARY | MEGLER_BUTTON_SECONDARY | MEGLER_BUTTON_TERTIARY,
        MEGLER_BUTTON_PRIMARY | MEGLER_BUTTON_TERTIARY, MEGLER_BUTTON_PRIMARY, 0 };
    if (recordedMice.size() != sizeof(expected) / sizeof(expected[0])) return false;
    for (size_t i = 0; i < recordedMice.size(); ++i)
        if (recordedMice[i].amount != expected[i]) return false;

    recordedMice.clear();
    QMouseEvent forwardDown(QEvent::MouseButtonPress, QPointF(150, 150), Qt::ForwardButton,
                            Qt::ForwardButton, Qt::NoModifier);
    surface.mousePressEvent(&forwardDown);
    surface.mouseUngrabEvent();
    if (recordedMice.size() != 2 || recordedMice[0].amount != MEGLER_BUTTON_FORWARD ||
        recordedMice[1].amount != 0) return false;

    mouseSupported = false;
    recordedMice.clear();
    recordedTouches.clear();
    surface.mousePressEvent(&leftDown);
    surface.mouseReleaseEvent(&leftUp);
    return recordedMice.empty() && recordedTouches.size() == 2 &&
        recordedTouches[0].phase == 0 && recordedTouches[1].phase == 2;
}

static bool checkPhysicalKeyboardKeys(PreviewPlayer &player)
{
    TestSurface surface;
    surface.setPlayer(&player);
    keys.clear();
    recordedPhysicalKeys.clear();

    QKeyEvent aDown(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier, 30, 0, 0, QStringLiteral("a"));
    QKeyEvent aUp(QEvent::KeyRelease, Qt::Key_A, Qt::ControlModifier, 30, 0, 0, QStringLiteral("a"));
    surface.keyPressEvent(&aDown);
    surface.keyReleaseEvent(&aUp);

    QKeyEvent bDown(QEvent::KeyPress, Qt::Key_B, Qt::NoModifier, 48, 0, 0, QStringLiteral("b"));
    QKeyEvent bRepeatUp(QEvent::KeyRelease, Qt::Key_B, Qt::NoModifier, 48, 0, 0, QStringLiteral("b"), true, 1);
    QKeyEvent bRepeatDown(QEvent::KeyPress, Qt::Key_B, Qt::NoModifier, 48, 0, 0, QStringLiteral("b"), true, 2);
    QKeyEvent bUp(QEvent::KeyRelease, Qt::Key_B, Qt::NoModifier, 48, 0, 0, QStringLiteral("b"));
    surface.keyPressEvent(&bDown);
    surface.keyReleaseEvent(&bRepeatUp);
    surface.keyPressEvent(&bRepeatDown);
    surface.keyReleaseEvent(&bUp);

    QKeyEvent leftDown(QEvent::KeyPress, Qt::Key_Left, Qt::ShiftModifier, 105, 0, 0);
    QKeyEvent leftUp(QEvent::KeyRelease, Qt::Key_Left, Qt::NoModifier, 105, 0, 0);
    surface.keyPressEvent(&leftDown);
    QFocusEvent focusLost(QEvent::FocusOut, Qt::OtherFocusReason);
    surface.focusOutEvent(&focusLost);
    surface.keyReleaseEvent(&leftUp);

    QKeyEvent tabDown(QEvent::KeyPress, Qt::Key_Tab, Qt::AltModifier | Qt::MetaModifier, 15, 0, 0);
    QKeyEvent tabUp(QEvent::KeyRelease, Qt::Key_Tab, Qt::AltModifier | Qt::MetaModifier, 15, 0, 0);
    surface.keyPressEvent(&tabDown);
    surface.keyReleaseEvent(&tabUp);

    QKeyEvent backDown(QEvent::KeyPress, Qt::Key_Back, Qt::NoModifier, 158, 0, 0);
    QKeyEvent backUp(QEvent::KeyRelease, Qt::Key_Back, Qt::NoModifier, 158, 0, 0);
    surface.keyPressEvent(&backDown);
    surface.keyReleaseEvent(&backUp);

    QKeyEvent interruptedBackDown(QEvent::KeyPress, Qt::Key_Back, Qt::NoModifier, 158, 0, 0);
    QKeyEvent interruptedBackUp(QEvent::KeyRelease, Qt::Key_Back, Qt::NoModifier, 158, 0, 0);
    surface.keyPressEvent(&interruptedBackDown);
    surface.focusOutEvent(&focusLost);
    surface.keyReleaseEvent(&interruptedBackUp);

    QKeyEvent unknown(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier, QStringLiteral("é"));
    surface.keyPressEvent(&unknown);
    const std::vector<int> expectedKeys = {29, -29, 30, 30, -30, 21, -21, 61, -61, 4, -4, 4};
    if (keys != expectedKeys || recordedPhysicalKeys.size() != expectedKeys.size()) return false;
    const RecordedPhysicalKey expected[] = {
        {29, true, 0, MEGLER_META_CTRL, 30}, {29, false, 0, MEGLER_META_CTRL, 30},
        {30, true, 0, 0, 48}, {30, true, 1, 0, 48}, {30, false, 0, 0, 48},
        {21, true, 0, MEGLER_META_SHIFT, 105}, {21, false, 0, 0, 105},
        {61, true, 0, MEGLER_META_ALT | MEGLER_META_META, 15},
        {61, false, 0, MEGLER_META_ALT | MEGLER_META_META, 15},
        {4, true, 0, 0, 158}, {4, false, 0, 0, 158}, {4, true, 0, 0, 158}
    };
    for (size_t i = 0; i < recordedPhysicalKeys.size(); ++i) {
        const RecordedPhysicalKey &actual = recordedPhysicalKeys[i];
        if (actual.code != expected[i].code || actual.down != expected[i].down ||
            actual.repeat != expected[i].repeat || actual.meta != expected[i].meta ||
            actual.scan != expected[i].scan) return false;
    }
    return true;
}

extern "C" bool megler_init(const megler_config *config)
{
    if (config->log) config->log(0, "core integration test", config->log_user);
    return true;
}
extern "C" bool mg_apk_read_info(const char *, mg_apk_info *info)
{
    if (!cameraMetadataValid) return false;
    std::memset(info, 0, sizeof(*info));
    std::strcpy(info->package, "org.example.app");
    info->target_sdk = cameraTargetSdk;
    info->min_sdk = cameraMinSdk;
    if (cameraStorageRequested) {
        info->npermissions = 2;
        std::strcpy(info->permissions[0], "android.permission.CAMERA");
        std::strcpy(info->permissions[1], "android.permission.WRITE_EXTERNAL_STORAGE");
        info->permission_max_sdk[1] = cameraWriteMaxSdk;
    }
    return true;
}
extern "C" void mg_apk_info_free(mg_apk_info *) {}
extern "C" bool megler_set_camera_storage_alias(const char *package, bool enabled)
{
    cameraDirectoryAlias = enabled;
    cameraAliasPackage = enabled && package ? QByteArray(package) : QByteArray();
    return true;
}
extern "C" bool megler_set_activity_frame_observer(void *user, megler_activity_frame_observer observer)
{
    if (activityFrameObserver && activityFrameUser != user) return false;
    activityFrameUser = observer ? user : nullptr;
    activityFrameObserver = observer;
    return true;
}
extern "C" int megler_current_activity_frame() { return activityFrameGeneration; }
extern "C" bool mg_apk_gms_name(const char *) { return false; }
extern "C" bool mg_apk_is_microg(const char *) { return false; }
extern "C" bool mg_java_set_shared_microg_client(int, int, int, const char *) { return false; }
extern "C" void mg_java_close_shared_microg_client() {}
extern "C" void mg_java_media_set_host(const megler_codec_host *) {}
extern "C" void mg_java_media_set_checked_drain(bool (MEGLER_CB *)(void *, void *)) {}
extern "C" bool megler_set_camera_capture_host(const megler_camera_capture_host *) { return true; }
extern "C" void megler_nfc_set_host(const megler_nfc_host *) {}
extern "C" bool megler_apk_describe_activities(const char *, const char *, const char *) { return false; }
extern "C" bool megler_background_work_active() { return false; }
extern "C" void megler_set_paused(bool paused) { pauseCalls.push_back(paused); }
int takeSharedMicrogStream(QDBusUnixFileDescriptor *, QString *error)
{
    if (error) *error = QStringLiteral("Shared microG is not available in this test");
    return -1;
}
extern "C" void megler_set_locale(const char *locale) { localeSet = locale; }
extern "C" void megler_set_native_ui(bool) {}
extern "C" void megler_set_diagnostic_capture_query(megler_diagnostic_capture_fn) {}
extern "C" void megler_set_theme(uint32_t accent, bool dark) { themeAccent = accent; themeDark = dark; }
extern "C" bool megler_run(const megler_run_config *config)
{
    ++runCalls;
    runIsActive = true;
    runConfig = *config;
    const megler_codec_host &codec = config->codec;
    codecConfigured = codec.supports && codec.open && codec.push && codec.pull_sound &&
                      codec.flush && codec.drain && codec.close &&
                      codec.supports(codec.user, MEGLER_CODEC_MP3) &&
                      !codec.supports(codec.user, MEGLER_CODEC_AAC) &&
                      !codec.supports(codec.user, MEGLER_CODEC_H264) &&
                      config->media.open && config->media.read_audio &&
                      config->media.seek && config->media.close && !config->media.read_video;
    return true;
}
extern "C" const char *megler_last_error() { return ""; }
extern "C" bool megler_running() { return runIsActive; }
extern "C" bool megler_ui_action(int, int, int) { return true; }
extern "C" bool megler_ui_text_action(int, const char *) { return true; }
extern "C" bool megler_set_ui_host(void *, megler_ui_request) { return true; }
extern "C" bool megler_webview_call(const char *, unsigned, megler_webview_reply, void *) { return false; }
extern "C" bool megler_webview_profile_result(int, const char *) { return false; }
void requestGlobalCefCookies(const QJsonObject &, const std::function<void(const QJsonObject &)> &completion)
{
    completion(QJsonObject{{QStringLiteral("ok"), false}});
}
extern "C" void megler_touch(int phase, int pointer, float x, float y)
{
    recordedTouches.push_back({phase, pointer, x, y});
}
extern "C" void megler_key(int code, bool down) { keys.push_back(down ? code : -code); }
extern "C" void megler_key_event(int code, bool down, int repeat, int meta, int scan)
{
    keys.push_back(down ? code : -code);
    recordedPhysicalKeys.push_back({code, down, repeat, meta, scan});
}
extern "C" bool megler_mouse_supported() { return mouseSupported; }
extern "C" void megler_mouse(int what, float x, float y, float amount)
{
    recordedMice.push_back({what, x, y, amount});
}
extern "C" bool megler_scroll_supported() { return false; }
extern "C" bool megler_scroll(float, float, float, float, int) { return false; }
extern "C" bool megler_hover_supported() { return false; }
extern "C" bool megler_hover(bool, float, float, int) { return false; }
extern "C" int megler_back(unsigned, unsigned)
{
    ++backCalls;
    while (!releaseBack.load()) QThread::msleep(1);
    return backAnswer.load();
}
static mg_surface testSurface = {};
static quint64 testPresentedSurfaceSequence = 0;
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
static quint64 testPresentedEglSequence = 0;
#endif
extern "C" void mg_run_surface(mg_surface *out) { *out = testSurface; }
extern "C" bool mg_run_request_surface_frame() { ++testSurface.seq; return true; }
extern "C" uint64_t mg_java_gfx_presented_surface_sequence() { return testPresentedSurfaceSequence; }
extern "C" uint64_t mg_java_gl_presented_surface_sequence() { return 0; }
extern "C" void megler_set_surface(int width, int height, int density, int rotation)
{
    ++surfaceCalls;
    surfaceWidth = width;
    surfaceHeight = height;
    surfaceRotation = rotation;
    if (testSurface.width != width || testSurface.height != height ||
        testSurface.density_dpi != density || testSurface.rotation != rotation) {
        testSurface.width = width;
        testSurface.height = height;
        testSurface.density_dpi = density;
        testSurface.rotation = rotation;
        ++testSurface.seq;
    }
}
extern "C" void megler_stop() { ++stops; runIsActive = false; }
megler_gfx_host previewGraphics() { return {}; }
void previewInstallThemeIcons() {}
megler_camera_host auroraCameraHost() { return {}; }
static int microphoneStops;
static bool MEGLER_CB testMicrophoneStart(void *, int, int) { return true; }
megler_microphone_host auroraMicrophoneHost()
{
    megler_microphone_host host = {};
    host.start = testMicrophoneStart;
    return host;
}
void auroraMicrophoneStop() { ++microphoneStops; }
megler_camera_capture_host auroraCameraCaptureHost() { return {}; }
megler_bluetooth_host auroraBluetoothHost() { return {}; }
megler_nfc_host auroraNfcHost() { return {}; }
megler_wifi_host auroraWifiHost() { return {}; }
megler_sensor_host auroraSensorHost() { return {}; }
megler_location_host auroraLocationHost() { return {}; }
bool auroraLocationSetFixedLocation(double lat, double lon, float) { fixedLatitude = lat; fixedLongitude = lon; return true; }
void auroraLocationUseDeviceLocation() {}
megler_audio_host AuroraAudioOutput::callbacks() { return {}; }
megler_system_host AuroraPickerHost::host() { return {}; }
void AuroraPickerHost::stop() {}
megler_system_host InstallRequestHost::host() { return {}; }
QString InstallRequestHost::appsDir() const { return {}; }
megler_keyboard_host PreviewKeyboard::host() { return {}; }
void PreviewKeyboard::start() {}
void PreviewKeyboard::stop() {}
void PreviewKeyboard::hideKeyboard() {}
bool PreviewKeyboard::back() { return false; }
void PreviewKeyboard::setSurface(QQuickItem *, const QSize &) {}

#ifdef MG_EXPERIMENTAL_GPU_CANVAS
static PreviewGpuCanvasHost::Present gpuPresent;
static PreviewGpuCanvasHost::Release gpuRelease;
static void *gpuPresentUser;
static PreviewGpuCanvasHost::NativeTypedSceneFrame nativeSceneFrameCallback;
PreviewGpuCanvasHost::PreviewGpuCanvasHost() {}
PreviewGpuCanvasHost::~PreviewGpuCanvasHost() {}
bool PreviewGpuCanvasHost::setMetricsEnabled(const std::function<bool()> &) { return true; }
bool PreviewGpuCanvasHost::prepare(QOpenGLContext *, Present present, Release release, void *user)
{
    gpuPresent = present;
    gpuRelease = release;
    gpuPresentUser = user;
    return true;
}
bool PreviewGpuCanvasHost::prepareRemotePresentation(QOpenGLContext *, Present, Release, void *) { return false; }
bool PreviewGpuCanvasHost::enableNativeEglTextures() { return false; }
void PreviewGpuCanvasHost::setNativeTypedSceneFrameCallback(const NativeTypedSceneFrame &callback)
{
    nativeSceneFrameCallback = callback;
}
megler_gfx_host previewGraphics(PreviewGpuCanvasHost *) { return {}; }
extern "C" bool mg_egl_set_native_display(void *) { return true; }
extern "C" uint64_t mg_egl_presented_surface_sequence() { return testPresentedEglSequence; }
extern "C" void mg_java_gfx_take_scene_record_timing(uint64_t *nanos, uint64_t *count)
{
    *nanos = 0;
    *count = 0;
}

static bool checkNativeSceneSurface(int width, int height)
{
    QQuickWindow window;
    window.setGeometry(0, 0, width, height);
    PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
    player.setNativeUi(true);
    PreviewSceneComposition *composition = new PreviewSceneComposition(window.contentItem());
    composition->setSize(QSizeF(width, height));
    player.attachNativeSceneComposition(composition);
    PreviewSurface *surface = new PreviewSurface(window.contentItem());
    surface->setSize(QSizeF(width, height));
    surface->setPlayer(&player);
    window.show();
    surface->requestGpuFrame();
    QElapsedTimer timer;
    timer.start();
    while (!player.gpuState()->qtContext() && timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    if (!player.gpuState()->qtContext() || player.gpuState()->qtDisplay() == EGL_NO_DISPLAY)
        return false;
    player.start();
    PreviewSceneCommand shape;
    shape.identity << 1;
    shape.rect = QRectF(0, 0, width, height);
    shape.clip = shape.rect;
    shape.color = Qt::red;
    PreviewSceneFrame firstFrame;
    firstFrame << shape;
    shape.color = Qt::blue;
    PreviewSceneFrame latestFrame;
    latestFrame << shape;
    if (!player.usesNativeSceneRenderer() || !nativeSceneFrameCallback ||
        player.touch(0, 1, 1, 0) ||
        !nativeSceneFrameCallback(firstFrame, runConfig.width, runConfig.height) ||
        !nativeSceneFrameCallback(latestFrame, runConfig.width, runConfig.height))
        return false;
    QCoreApplication::processEvents();
    if (!player.nativeSceneAvailable() || !player.frame().isNull() ||
        composition->childItems().size() != 1) {
        std::fprintf(stderr, "Native scene publication state mismatch\n");
        return false;
    }
    timer.restart();
    QImage scene;
    while (timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        scene = window.grabWindow();
        if (!scene.isNull() && scene.pixelColor(width / 2, height / 2) == QColor(Qt::blue))
            break;
        QThread::msleep(1);
    }
    if (scene.isNull() || scene.pixelColor(width / 2, height / 2) != QColor(Qt::blue)) {
        std::fprintf(stderr, "Native scene pixel mismatch: null=%d color=%s\n",
                     int(scene.isNull()),
                     scene.isNull() ? "none" : qPrintable(scene.pixelColor(width / 2, height / 2).name()));
        return false;
    }

    if (!activityFrameObserver) return false;
    activityFrameObserver(activityFrameUser, 1, MEGLER_FRAME_RESET);
    activityFrameGeneration = 1;
    if (!nativeSceneFrameCallback(latestFrame, runConfig.width, runConfig.height)) return false;
    activityFrameGeneration = 0;
    QCoreApplication::processEvents();
    std::atomic<bool> captured(false);
    std::thread transition([&]() {
        activityFrameObserver(activityFrameUser, 2, MEGLER_FRAME_PUSH);
        captured.store(true);
    });
    timer.restart();
    while (!captured.load() && timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    transition.join();
    timer.restart();
    while (!player.hasBackPreview() && timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        QThread::msleep(1);
    }
    const QImage previous = player.backPreview();
    if (!captured.load() || previous.size() != QSize(runConfig.width / 2, runConfig.height / 2) ||
        previous.pixelColor(previous.width() / 2, previous.height() / 2) != QColor(Qt::blue)) {
        std::fprintf(stderr, "Native scene previous-frame capture failed\n");
        return false;
    }
    activityFrameGeneration = 2;
    if (!nativeSceneFrameCallback(firstFrame, runConfig.width, runConfig.height)) return false;
    activityFrameGeneration = 0;
    QCoreApplication::processEvents();
    if (!player.gestureBack() || player.hasFrameAfterGestureBack()) return false;
    activityFrameGeneration = 1;
    if (!nativeSceneFrameCallback(firstFrame, runConfig.width, runConfig.height)) return false;
    activityFrameGeneration = 0;
    QCoreApplication::processEvents();
    if (player.hasFrameAfterGestureBack()) {
        std::fprintf(stderr, "A stale native scene released Back frame wait\n");
        return false;
    }
    activityFrameObserver(activityFrameUser, 3, -1);
    int frameSignals = 0;
    QObject::connect(&player, &PreviewPlayer::frameChanged, &window, [&]() { ++frameSignals; });
    activityFrameGeneration = 3;
    if (!nativeSceneFrameCallback(latestFrame, runConfig.width, runConfig.height)) return false;
    activityFrameGeneration = 0;
    QCoreApplication::processEvents();
    if (!player.hasFrameAfterGestureBack() || frameSignals != 1) {
        std::fprintf(stderr, "Native scene did not release Back frame wait\n");
        return false;
    }
    player.endGestureFrameWait();

    QTouchDevice device;
    device.setType(QTouchDevice::TouchScreen);
    device.setCapabilities(QTouchDevice::Position);
    QTouchEvent::TouchPoint point(0);
    point.setPos(QPointF(width / 2.0, height / 2.0));
    point.setScenePos(point.pos());
    point.setScreenPos(point.pos());
    point.setState(Qt::TouchPointPressed);
    QTouchEvent begin(QEvent::TouchBegin, &device, Qt::NoModifier,
                      Qt::TouchPointPressed, QList<QTouchEvent::TouchPoint>() << point);
    recordedTouches.clear();
    QCoreApplication::sendEvent(&window, &begin);
    point.setState(Qt::TouchPointReleased);
    QTouchEvent end(QEvent::TouchEnd, &device, Qt::NoModifier,
                    Qt::TouchPointReleased, QList<QTouchEvent::TouchPoint>() << point);
    QCoreApplication::sendEvent(&window, &end);
    if (recordedTouches.size() != 2 || recordedTouches[0].phase != 0 ||
        recordedTouches[1].phase != 2 ||
        qAbs(recordedTouches[0].x - runConfig.width / 2.0) > 0.01 ||
        qAbs(recordedTouches[0].y - runConfig.height / 2.0) > 0.01) {
        std::fprintf(stderr, "Native scene touch event mismatch: count=%zu viewport=%dx%d\n",
                     recordedTouches.size(), runConfig.width, runConfig.height);
        return false;
    }
    window.resize(width * 2, height * 2);
    surface->setSize(QSizeF(width * 2, height * 2));
    player.setViewport(width * 2, height * 2, 1);
    if (player.touch(0, 1, 1, 0)) {
        std::fprintf(stderr, "Native scene accepted a touch for a stale viewport\n");
        return false;
    }
    if (!nativeSceneFrameCallback({}, width * 2, height * 2)) return false;
    QCoreApplication::processEvents();
    if (!player.touch(0, 1, 1, 0)) {
        std::fprintf(stderr, "Native scene rejected a touch after updating its viewport: surface=%dx%d scene=%dx%d\n",
                     surfaceWidth, surfaceHeight, player.nativeSceneWidth(), player.nativeSceneHeight());
        return false;
    }
    shape.rect = QRectF(0, 0, width * 2, height * 2);
    shape.clip = shape.rect;
    if (!nativeSceneFrameCallback(PreviewSceneFrame() << shape, width * 2, height * 2)) return false;
    composition->setSize(QSizeF(width * 2, height * 2));
    auto waitForColor = [&](const QColor &expected) {
        QElapsedTimer wait;
        wait.start();
        while (wait.elapsed() < 3000) {
            QCoreApplication::processEvents();
            const QImage frame = window.grabWindow();
            if (frame.width() > width && frame.height() > height &&
                frame.pixelColor(width, height) == expected)
                return true;
            QThread::msleep(1);
        }
        return false;
    };
    if (!waitForColor(Qt::blue)) return false;
    surface->setPlayer(nullptr);
    if (!waitForColor(Qt::black)) {
        std::fprintf(stderr, "Painted surface was not restored without a player\n");
        return false;
    }
    surface->setPlayer(&player);
    if (!waitForColor(Qt::blue)) {
        std::fprintf(stderr, "Painted surface obscured the scene after reconnecting the player\n");
        return false;
    }
    return true;
}

// The standalone player always pairs GPU Canvas with the native scene renderer; this
// exercises the direct GPU Canvas presentation path without that renderer.
class GpuCanvasPreviewPlayer : public PreviewPlayer
{
public:
    GpuCanvasPreviewPlayer() : PreviewPlayer(QStringLiteral("."), QStringLiteral(".")) {}
    bool nativeSceneRendererRequested() const override { return false; }
};

static bool checkGpuBackPreview(int width, int height)
{
    QQuickWindow window;
    window.setGeometry(0, 0, width, height);
    GpuCanvasPreviewPlayer player;
    player.setNativeUi(true);
    PreviewSurface *surface = new PreviewSurface(window.contentItem());
    surface->setSize(QSizeF(width, height));
    surface->setPlayer(&player);
    window.show();
    auto waitFor = [](const std::function<bool()> &ready) {
        QElapsedTimer timer;
        timer.start();
        while (!ready() && timer.elapsed() < 3000) {
            QCoreApplication::processEvents();
            QThread::msleep(1);
        }
        return ready();
    };
    if (!waitFor([&]() { return player.gpuState()->qtContext() != nullptr; })) return false;
    QOpenGLContext *share = player.gpuState()->qtContext();
    if (!share->isOpenGLES()) return false;
    player.start();
    QOffscreenSurface offscreen;
    offscreen.setFormat(share->format());
    offscreen.create();
    if (!offscreen.isValid() || !gpuPresent || !activityFrameObserver) return false;
    auto onWorker = [&](const std::function<bool()> &action) {
        std::atomic<bool> done{false}, ok{false};
        std::thread worker([&]() { ok.store(action()); done.store(true); });
        const bool finished = waitFor([&]() { return done.load(); });
        worker.join();
        return finished && ok.load();
    };
    GLuint presentedTexture = 0;
    auto present = [&](int generation, bool blue) {
        return onWorker([&]() {
            QOpenGLContext context;
            context.setFormat(share->format());
            context.setShareContext(share);
            if (!context.create() || !context.makeCurrent(&offscreen)) return false;
            QOpenGLFunctions *gl = context.functions();
            gl->initializeOpenGLFunctions();
            QByteArray pixels(width * height * 4, char(0));
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) {
                    pixels[(y * width + x) * 4 + (blue ? 2 : x < width / 2 ? 0 : 1)] = char(255);
                    pixels[(y * width + x) * 4 + 3] = char(255);
                }
            GLuint texture = 0;
            gl->glGenTextures(1, &texture);
            gl->glBindTexture(GL_TEXTURE_2D, texture);
            gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.constData());
            gl->glFinish();
            activityFrameGeneration = generation;
            const bool accepted = gpuPresent(gpuPresentUser, texture, width, height);
            if (accepted) presentedTexture = texture;
            activityFrameGeneration = 0;
            gl->glDeleteTextures(1, &texture);
            context.doneCurrent();
            return accepted;
        });
    };
    activityFrameObserver(activityFrameUser, 1, false);
    if (!present(1, false) || !waitFor([&]() { return player.hasCurrentBackFrame(); })) return false;
    const QImage current = player.currentBackFrame();
    if (current.size() != backPreviewSize(QSize(width, height)) ||
        current.pixelColor(current.width() / 4, current.height() / 2).red() < 240 ||
        current.pixelColor(current.width() * 3 / 4, current.height() / 2).green() < 240) return false;
    if (!gpuRelease(gpuPresentUser, 0xfffffffeU) || !player.hasCurrentBackFrame()) {
        std::fprintf(stderr, "Freeing an unrelated GPU bitmap discarded the current GPU frame\n");
        return false;
    }
    if (!onWorker([&]() { activityFrameObserver(activityFrameUser, 2, true); return true; }) ||
        !waitFor([&]() { return player.hasBackPreview(); })) return false;
    const QImage previous = player.backPreview();
    if (previous.size() != QSize(width / 2, height / 2) ||
        previous.pixelColor(previous.width() / 4, previous.height() / 2).red() < 240 ||
        previous.pixelColor(previous.width() * 3 / 4, previous.height() / 2).green() < 240) return false;
    if (!player.gpuState()->holdCanvasFrame() || !present(2, true)) {
        std::fprintf(stderr, "GPU Canvas frame could not be staged behind the Back snapshot\n");
        return false;
    }
    if (!waitFor([&]() {
            const QImage displayed = window.grabWindow();
            return !displayed.isNull() && displayed.pixelColor(width / 4, height / 2).red() > 240 &&
                   displayed.pixelColor(width * 3 / 4, height / 2).green() > 240;
        })) {
        std::fprintf(stderr, "GPU Canvas publication replaced the held previous frame\n");
        return false;
    }
    player.gpuState()->releaseCanvasFrameHold();
    if (!QMetaObject::invokeMethod(&player, "requestGpuFrame", Qt::QueuedConnection)) return false;
    if (!waitFor([&]() {
            const QImage displayed = window.grabWindow();
            return !displayed.isNull() && displayed.pixelColor(width / 2, height / 2).blue() > 240;
        })) {
        std::fprintf(stderr, "Second GPU frame was not displayed for capture\n");
        return false;
    }
    if (!onWorker([&]() { activityFrameObserver(activityFrameUser, 3, true); return true; }) ||
        !waitFor([&]() { return player.hasBackPreview(); }) ||
        player.backPreview().pixelColor(width / 4, height / 4).blue() < 240) return false;
    if (!player.gestureBack() || !player.hasBackPreview()) return false;
    activityFrameObserver(activityFrameUser, 4, -1);
    player.endGestureFrameWait();
    if (!player.hasBackPreview() || player.backPreview().pixelColor(width / 8, height / 4).red() < 240 ||
        player.backPreview().pixelColor(width * 3 / 8, height / 4).green() < 240) return false;
    if (!player.gestureBack()) return false;
    activityFrameObserver(activityFrameUser, 5, -1);
    player.endGestureFrameWait();
    if (player.hasBackPreview()) return false;
    activityFrameObserver(activityFrameUser, 6, true);
    if (player.hasBackPreview() || player.hasCurrentBackFrame()) return false;
    QThread::msleep(260);
    if (!present(6, true) || !waitFor([&]() { return player.hasCurrentBackFrame(); }) ||
        player.currentBackFrame().pixelColor(1, 1).blue() < 240) return false;
    if (!onWorker([&]() { return gpuRelease(gpuPresentUser, presentedTexture); }) ||
        player.hasCurrentBackFrame() || !player.currentBackFrame().isNull()) {
        std::fprintf(stderr, "Freeing the presented GPU texture retained its fallback frame\n");
        return false;
    }
    QThread::msleep(260);
    if (!present(6, true) || !waitFor([&]() { return player.hasCurrentBackFrame(); })) {
        std::fprintf(stderr, "GPU fallback did not recover after presented texture release\n");
        return false;
    }
    runConfig.place_egl_layer(runConfig.user, 0, 0, 0, width, height, 0);
    if (player.hasCurrentBackFrame()) return false;
    if (!present(6, true)) return false;
    QCoreApplication::processEvents();
    if (player.hasCurrentBackFrame()) return false;
    diagnosticMessages.clear();
    const QtMessageHandler previousHandler = qInstallMessageHandler(captureDiagnostic);
    const bool transitioned = onWorker([&]() { activityFrameObserver(activityFrameUser, 7, true); return true; });
    qInstallMessageHandler(previousHandler);
    if (!transitioned || player.hasBackPreview() ||
        !diagnosticMessages.contains(QStringLiteral("Back preview reason: GPU layers present"))) return false;
    player.setDisplayRotation(1);
    if (player.hasBackPreview() || player.hasCurrentBackFrame()) return false;
    std::vector<unsigned int> cpuPixels(width * height, 0xff2468ac);
    activityFrameGeneration = 7;
    runConfig.window.present_pixels(runConfig.window.user, cpuPixels.data(), width, height, width * 4);
    activityFrameGeneration = 0;
    if (!gpuRelease(gpuPresentUser, 0xfffffffeU) || !player.hasCurrentBackFrame()) {
        std::fprintf(stderr, "Freeing an unrelated GPU bitmap discarded the current CPU frame\n");
        return false;
    }
    activityFrameObserver(activityFrameUser, 8, true);
    return player.hasBackPreview() && player.backPreview().pixel(0, 0) == 0xff2468ac;
}
#endif

static bool verifyDisplayedOrientationCover()
{
    QString coverPath = QString::fromLocal8Bit(qgetenv("ACL_ORIENTATION_COVER_QML"));
    if (coverPath.isEmpty())
        coverPath = QFileInfo(QString::fromUtf8(__FILE__)).dir().absoluteFilePath(
            QStringLiteral("../../qml/OrientationFrameCover.qml"));
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(coverPath));
    std::unique_ptr<QObject> object(component.create());
    QQuickItem *cover = qobject_cast<QQuickItem *>(object.get());
    if (!cover) {
        std::fprintf(stderr, "Cannot create orientation cover: %s\n", qPrintable(component.errorString()));
        return false;
    }
    QQuickWindow window;
    window.resize(100, 200);
    class DisplayTestPlayer : public PreviewPlayer {
    public:
        DisplayTestPlayer() : PreviewPlayer(QStringLiteral("."), QStringLiteral(".")) {}
        bool usesGpuSurface() const override { return false; }
    } player;
    player.setCpuPresentationOnly(true);
    PreviewSurface surface(window.contentItem());
    surface.setProperty("width", 100);
    surface.setProperty("height", 200);
    surface.setPlayer(&player);
    cover->setParentItem(window.contentItem());
    cover->setProperty("player", QVariant::fromValue(static_cast<QObject *>(&player)));
    window.show();
    player.setViewport(100, 200, 1, 0);
    if (!startTestPlayer(player) || !runConfig.window.present_pixels) return false;

    auto present = [&](quint64 sequence, unsigned int pixel) {
        std::vector<unsigned int> pixels(100 * 200, pixel);
        testPresentedSurfaceSequence = sequence;
        runConfig.window.present_pixels(runConfig.window.user, pixels.data(), 100, 200, 100 * 4);
    };
    auto waitForColor = [&](const QColor &expected) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 4000) {
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            const QImage image = window.grabWindow();
            if (!image.isNull() && image.pixelColor(image.width() / 2, image.height() / 2) == expected)
                return true;
            QThread::msleep(10);
        }
        return false;
    };

    present(10, 0xffff0000);
    if (!waitForColor(QColor(Qt::red))) {
        std::fprintf(stderr, "Initial Android frame was not displayed\n");
        return false;
    }
    player.beginOrientationFrameWait();
    player.expectOrientationFrame(12);
    if (!waitForColor(QColor(Qt::black))) {
        std::fprintf(stderr, "Orientation cover did not hide the old frame\n");
        return false;
    }
    present(11, 0xff0000ff);
    QElapsedTimer staleTimer;
    staleTimer.start();
    while (staleTimer.elapsed() < 250) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        const QImage image = window.grabWindow();
        if (!player.orientationFramePending() || image.isNull() ||
            image.pixelColor(image.width() / 2, image.height() / 2) != QColor(Qt::black)) {
            std::fprintf(stderr, "Stale frame removed the orientation cover\n");
            return false;
        }
        QThread::msleep(10);
    }
    present(12, 0xff00ff00);
    if (!waitForColor(QColor(Qt::green)) || player.orientationFramePending()) {
        std::fprintf(stderr, "New frame did not appear after orientation fade\n");
        return false;
    }
    testPresentedSurfaceSequence = 0;
    return notifyGuestExit();
}

int main(int argc, char **argv)
{
    const bool orientationOnly = argc == 2 && QByteArray(argv[1]) == "--orientation-only";
    const bool orientationRealOnly = argc == 2 && QByteArray(argv[1]) == "--orientation-real-only";
    if (backPreviewSize(QSize(1, 1)) != QSize(1, 1) ||
        backPreviewSize(QSize(1, 101)) != QSize(1, 50) ||
        backPreviewSize(QSize(443, 960)) != QSize(221, 480) ||
        backPreviewSize(QSize(960, 443)) != QSize(480, 221)) return 1;
    {
        QVector<int> images;
        QVector<QSize> sizes;
        QVector<quint64> requests;
        qint64 discarded = 0;
        for (int i = 1; i <= 10; ++i) {
            images.append(i);
            sizes.append(QSize(i, i + 1));
            requests.append(quint64(i));
            trimBackPreviewHistory(images, sizes, &requests, discarded);
        }
        if (images.size() != 8 || discarded != 2 || images.first() != 3 ||
            sizes.first() != QSize(3, 4) || requests.indexOf(1) != -1 || requests.first() != 3)
            return 1;
        popBackPreviewHistory(images, sizes, &requests, discarded, 3);
        if (images.size() != 5 || sizes.size() != 5 || requests.size() != 5 ||
            images.last() != 7 || requests.last() != 7 || discarded != 2) return 1;
        popBackPreviewHistory(images, sizes, &requests, discarded, 100);
        if (!images.isEmpty() || !sizes.isEmpty() || !requests.isEmpty() || discarded != 0) return 1;
    }
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    QSurfaceFormat::setDefaultFormat(format);
#endif
    QGuiApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("AndroidCompatibilityLayerTest"));
    QCoreApplication::setApplicationName(QStringLiteral("PreviewRuntime"));
    QTemporaryDir directory;
    if (!directory.isValid()) return 1;
    qputenv("HOME", directory.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", (directory.path() + QStringLiteral("/config")).toUtf8());
    if (!QDir().mkpath(directory.path() + QStringLiteral("/config"))) return 1;
    QFile userDirs(directory.path() + QStringLiteral("/config/user-dirs.dirs"));
    if (!userDirs.open(QIODevice::WriteOnly)) return 1;
    userDirs.write("XDG_PICTURES_DIR=\"" + directory.path().toUtf8() + "/Pictures\"\n");
    userDirs.close();
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    if (!RuntimeSettings::save(QStringLiteral("runtime/renderCap"), 960) ||
        !RuntimeSettings::save(QStringLiteral("runtime/locale"), QStringLiteral("ru-RU")) ||
        !RuntimeSettings::save(QStringLiteral("library/apps/org.example.app/edgeOnlyBack"), false)) return 1;
    LogChannel log;
    if (!log.available()) return 1;
    qputenv("ANDROID_COMPATIBILITY_LAYER_CORE_LOG_SOCKET", log.path().toLocal8Bit());
    {
        QQuickWindow window;
        window.resize(100, 200);
        if (!orientationOnly) window.show();
        OrientationTestPlayer orientation(QStringLiteral("."), QStringLiteral("."));
        PreviewSurface surface(window.contentItem());
        orientation.setSurface(&surface);
        orientation.setViewport(100, 200, 1, 0);
        orientation.beginOrientationFrameWait();
        orientation.expectOrientationFrame(11);
        orientation.acceptOrientationFrame(10, 100, 200);
        orientation.acceptOrientationFrame(11, 200, 100);
        if (!orientation.orientationFramePending()) return 1;
        orientation.beginOrientationFrameWait();
        orientation.acceptOrientationFrame(11, 100, 200);
        if (!orientation.orientationFramePending()) return 1;
        orientation.expectOrientationFrame(12);
        orientation.acceptOrientationFrame(11, 100, 200);
        if (!orientation.orientationFramePending()) return 1;
        orientation.acceptOrientationFrame(12, 100, 200);
        if (!orientation.orientationFramePending()) return 1;
        orientation.acceptOrientationFrame(11, 100, 200);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (!orientation.orientationFramePending()) return 1;
        orientation.scene = true;
        orientation.acceptOrientationFrame(12, 100, 200);
        if (!QMetaObject::invokeMethod(&window, "beforeSynchronizing", Qt::DirectConnection) ||
            !QMetaObject::invokeMethod(&window, "frameSwapped", Qt::DirectConnection)) return 1;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (!orientation.orientationFramePending()) return 1;
        orientation.scene = false;
        orientation.acceptOrientationFrame(12, 100, 200, true);
        if (!QMetaObject::invokeMethod(&window, "beforeSynchronizing", Qt::DirectConnection) ||
            !QMetaObject::invokeMethod(&window, "frameSwapped", Qt::DirectConnection)) return 1;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (!orientation.orientationFramePending()) return 1;
        orientation.acceptOrientationFrame(12, 100, 200);
        orientation.scene = true;
        if (!QMetaObject::invokeMethod(&window, "beforeSynchronizing", Qt::DirectConnection) ||
            !QMetaObject::invokeMethod(&window, "frameSwapped", Qt::DirectConnection)) return 1;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (!orientation.orientationFramePending()) return 1;
        orientation.acceptOrientationFrame(12, 100, 200, true);
        if (orientationOnly) {
            if (!QMetaObject::invokeMethod(&window, "beforeSynchronizing", Qt::DirectConnection) ||
                !QMetaObject::invokeMethod(&window, "frameSwapped", Qt::DirectConnection)) return 1;
        }
        QElapsedTimer timer;
        timer.start();
        while (orientation.orientationFramePending() && timer.elapsed() < 2000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (orientation.orientationFramePending()) return 1;
    }
    if (orientationRealOnly && !verifyDisplayedOrientationCover()) return 1;
    if (orientationOnly || orientationRealOnly) {
#ifdef MG_EXPERIMENTAL_GPU_COMPOSITION
        PreviewPlayer stale(QStringLiteral("."), QStringLiteral("."));
        if (!startTestPlayer(stale) || !runConfig.present_egl_window) return 1;
        testSurface.seq = 20;
        testPresentedEglSequence = 20;
        if (runConfig.present_egl_window(runConfig.window.user, nullptr, nullptr, 100, 200) != 1 ||
            !stale.frame().isNull()) return 1;
        testPresentedEglSequence = 0;
#endif
        return 0;
    }
    {
        class BackGeometryPlayer : public PreviewPlayer {
        public:
            BackGeometryPlayer() : PreviewPlayer(QStringLiteral("."), QStringLiteral(".")),
                                   image(1, 1, QImage::Format_RGB32) { image.fill(Qt::red); }
            QImage backPreview() const override { return image; }
            QSize backPreviewSourceSize() const override { return QSize(1, 3); }
            QImage image;
        } geometryPlayer;
        PreviewSurface surface;
        surface.setSize(QSizeF(30, 30));
        surface.setBackPreview(true);
        surface.setPlayer(&geometryPlayer);
        auto paint = [&]() {
            QImage result(30, 30, QImage::Format_RGB32);
            QPainter painter(&result);
            surface.paint(&painter);
            return result;
        };
        geometryPlayer.setNativeUi(true);
        const QImage native = paint();
        geometryPlayer.setNativeUi(false);
        const QImage androidOnly = paint();
        if (native.pixelColor(0, 15) != QColor(Qt::black) ||
            native.pixelColor(15, 15) != QColor(Qt::red) ||
            androidOnly.pixelColor(0, 15) != QColor(Qt::red)) return 1;
    }
    if (app.arguments().contains(QStringLiteral("--mouse-buttons"))) {
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        if (!startTestPlayer(player)) return 1;
        const bool passed = checkPhysicalMouseButtons(player);
        std::fprintf(passed ? stdout : stderr, "Physical mouse buttons: %s\n", passed ? "passed" : "FAILED");
        return passed ? 0 : 1;
    }
    if (app.arguments().contains(QStringLiteral("--physical-keyboard"))) {
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        if (!startTestPlayer(player)) return 1;
        const bool passed = checkPhysicalKeyboardKeys(player);
        std::fprintf(passed ? stdout : stderr, "Physical keyboard keys: %s\n", passed ? "passed" : "FAILED");
        return passed ? 0 : 1;
    }
#if !defined(MG_EXPERIMENTAL_GPU_CANVAS) && !defined(ACL_TEST_ALLOW_NO_NATIVE_SCENE)
    {
        PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
        player.start();
        if (runCalls || !player.startupFailed() || !player.status().contains(QStringLiteral("Native scene renderer"))) {
            std::fprintf(stderr, "A preview without GPU unexpectedly started or did not report its error\n");
            return 1;
        }
        std::puts("Preview without a native scene was rejected");
        return 0;
    }
#endif
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (app.arguments().contains(QStringLiteral("--native-scene-surface"))) {
        const bool passed = checkNativeSceneSurface(96, 48) && checkNativeSceneSurface(48, 96);
        std::fprintf(passed ? stdout : stderr, "Native scene surface context: %s\n", passed ? "passed" : "FAILED");
        return passed ? 0 : 1;
    }
    if (app.arguments().contains(QStringLiteral("--gpu-back"))) {
        const bool passed = checkGpuBackPreview(96, 48) && checkGpuBackPreview(48, 96);
        std::fprintf(passed ? stdout : stderr, "GPU previous and current frame and layered fallback: %s\n",
                     passed ? "passed" : "FAILED");
        return passed ? 0 : 1;
    }
#endif
    {
        PreviewPlayer systemPlayer(QStringLiteral("."), QStringLiteral("."));
        systemPlayer.setSystemTheme(true, QColor(0x12, 0x34, 0x56));
        if (!startTestPlayer(systemPlayer)) return 1;
        if (!themeDark || localeSet != "ru-RU") return 1;
    }
    if (!RuntimeSettings::save(QStringLiteral("runtime/theme"), QStringLiteral("dark"))) return 1;
    {
        PreviewPlayer darkPlayer(QStringLiteral("."), QStringLiteral("."));
        darkPlayer.setSystemTheme(false, QColor(0x12, 0x34, 0x56));
        if (!startTestPlayer(darkPlayer)) return 1;
        if (!themeDark) return 1;
    }
    {
        PreviewPlayer standalone(QStringLiteral("."), QStringLiteral("."));
        standalone.setCloseOnExit(true);
        int finished = 0;
        QObject::connect(&standalone, &PreviewPlayer::finished, [&]() { ++finished; });
        if (!startTestPlayer(standalone)) return 1;
        if (!notifyGuestExit()) return 1;
        app.processEvents();
        if (finished != 1) {
            std::fprintf(stderr, "Standalone guest exit did not close the preview\n");
            return 1;
        }
    }
    {
        PreviewPlayer preview(QStringLiteral("."), QStringLiteral("."));
        int finished = 0;
        QObject::connect(&preview, &PreviewPlayer::finished, [&]() { ++finished; });
        if (!startTestPlayer(preview)) return 1;
        if (!notifyGuestExit()) return 1;
        app.processEvents();
        if (finished != 0 || !preview.status().contains(QStringLiteral("ended"))) return 1;
    }
    {
        PreviewPlayer worker(QStringLiteral("."), QStringLiteral("."));
        worker.setCpuPresentationOnly(true);
        if (!startTestPlayer(worker)) return 1;
        if (runConfig.display.orientation || runConfig.display.user != &worker ||
            !runConfig.display.window_awake) {
            std::fprintf(stderr, "CPU-only embedded worker must not register a window orientation callback\n");
            return 1;
        }
        runConfig.display.window_awake(runConfig.display.user, true);
        app.processEvents();
        if (!worker.screenAwakeRequested()) return 1;
        if (!notifyGuestExit()) return 1;
        app.processEvents();
        if (worker.screenAwakeRequested()) return 1;
        runConfig.display.window_awake(runConfig.display.user, true);
        app.processEvents();
        if (worker.screenAwakeRequested()) return 1;
    }
    {
        int delivered = 0;
        PreviewPlayer *closing = new PreviewPlayer(QStringLiteral("."), QStringLiteral("."));
        QObject::connect(closing, &PreviewPlayer::gestureBackResult, [&delivered](int) { ++delivered; });
        if (!startTestPlayer(*closing)) {
            delete closing;
            return 1;
        }
        releaseBack = false;
        if (!closing->requestGestureBack()) {
            releaseBack = true;
            delete closing;
            return 1;
        }
        std::thread release([]() { QThread::msleep(20); releaseBack = true; });
        delete closing;
        release.join();
        app.processEvents();
        if (delivered != 0) return 1;
    }
    PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
    player.setNativeUi(true);
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (player.gpuState()->backCaptureStatus() != PreviewGpuState::BackCaptureNoCanvas) return 1;
    player.gpuState()->place(0, 0, 0, 8, 8, 0, &player);
    if (player.gpuState()->backCaptureStatus() != PreviewGpuState::BackCaptureLayers ||
        player.gpuState()->canCaptureSingleCanvas()) return 1;
    player.gpuState()->clear();
#endif
    const Qt::ScreenOrientation directions[] = { Qt::PortraitOrientation, Qt::LandscapeOrientation,
        Qt::InvertedPortraitOrientation, Qt::InvertedLandscapeOrientation };
    for (int n = 0; n < 4; ++n)
        for (int a = 0; a < 4; ++a)
            if (previewDisplayRotation(directions[n], directions[a]) != (a - n + 4) % 4) return 1;
    if (previewDisplayRotation(Qt::PrimaryOrientation, Qt::LandscapeOrientation) != -1 ||
        previewDisplayRotation(Qt::PortraitOrientation, Qt::PrimaryOrientation) != -1) return 1;
    const Qt::ScreenOrientation waylandNative = previewNativeOrientation(Qt::PrimaryOrientation, true);
    for (int a = 0; a < 4; ++a)
        if (previewDisplayRotation(waylandNative, directions[a]) != a) return 1;
    if (previewNativeOrientation(Qt::PrimaryOrientation, false) != Qt::PrimaryOrientation ||
        previewNativeOrientation(Qt::LandscapeOrientation, true) != Qt::LandscapeOrientation ||
        previewDisplayRotation(waylandNative, Qt::PrimaryOrientation) != -1) return 1;
    player.setStandaloneSettings(QStringLiteral("de-DE"), QStringLiteral("light"), QStringLiteral("55.5,37.5"));
    player.setSystemTheme(true, QColor(0x12, 0x34, 0x56));
    player.setViewport(1080, 2340, 1);
    player.setDisplayRotation(1);
    if (!startTestPlayer(player)) return 1;
    app.processEvents();
    {
        int answer = -1;
        bool resultOnGuiThread = false;
        QObject::connect(&player, &PreviewPlayer::gestureBackResult, &player, [&](int result) {
            answer = result;
            resultOnGuiThread = QThread::currentThread() == app.thread();
        });
        backCalls = 0;
        backAnswer = MEGLER_BACK_LEAVE;
        releaseBack = false;
        if (!player.requestGestureBack() || player.requestGestureBack()) {
            releaseBack = true;
            return 1;
        }
        QElapsedTimer timer;
        timer.start();
        while (!backCalls.load() && timer.elapsed() < 1000) QThread::msleep(1);
        if (backCalls != 1 || answer != -1) {
            releaseBack = true;
            return 1;
        }
        releaseBack = true;
        timer.restart();
        while (answer < 0 && timer.elapsed() < 2000) {
            app.processEvents();
            QThread::msleep(1);
        }
        if (answer != MEGLER_BACK_LEAVE || !resultOnGuiThread) return 1;
        player.endGestureFrameWait();
        QObject::disconnect(&player, &PreviewPlayer::gestureBackResult, &player, nullptr);
    }
    {
        pauseCalls.clear();
        if (player.minimizeAfterBack() || !pauseCalls.empty()) return 1;
        QQuickWindow window;
        window.show();
        window.requestActivate();
        app.processEvents();
        if (!window.isActive()) return 1;
        TestSurface surface;
        surface.setParentItem(window.contentItem());
        player.setSurface(&surface);
        if (player.minimizeAfterBack() || !pauseCalls.empty()) return 1;
        int deactivationRequests = 0;
        const auto deactivationConnection = QObject::connect(&player, &PreviewPlayer::windowDeactivationRequested,
                                                            [&]() { ++deactivationRequests; });
        if (!player.minimizeAfterBack()) return 1;
        if (deactivationRequests != 1 || !pauseCalls.empty()) return 1;
        window.visibilityChanged(QWindow::Minimized);
        window.visibilityChanged(QWindow::Minimized);
        window.visibilityChanged(QWindow::Windowed);
        if (pauseCalls.size() != 2 || !pauseCalls[0] || pauseCalls[1]) return 1;
        pauseCalls.clear();
        if (!player.minimizeAfterBack() || deactivationRequests != 2) return 1;
        QQuickWindow other;
        other.show();
        other.requestActivate();
        app.processEvents();
        if (window.isActive() || pauseCalls.size() != 1 || !pauseCalls[0]) return 1;
        window.requestActivate();
        app.processEvents();
        if (!window.isActive() || pauseCalls.size() != 2 || pauseCalls[1]) return 1;
        QObject::disconnect(deactivationConnection);
        player.setSurface(nullptr);
        surface.setParentItem(nullptr);
    }
    if (runConfig.microphone.start != testMicrophoneStart) return 1;
    if (localeSet != "de-DE" || themeDark || themeAccent != 0xff123456 ||
        fixedLatitude != 55.5 || fixedLongitude != 37.5 ||
        runConfig.width != 443 || runConfig.height != 960 || runConfig.density_dpi != 148 ||
        runConfig.rotation != 1) {
        std::fprintf(stderr, "Runtime settings were not passed to Megler\n");
        return 1;
    }
    if (runConfig.display.orientation || runConfig.display.user != &player ||
        !runConfig.display.window_awake || player.orientationMask() != -1) {
        std::fprintf(stderr, "Android orientation requests must remain controlled by Aurora\n");
        return 1;
    }
    runConfig.display.window_awake(runConfig.display.user, true);
    app.processEvents();
    if (!player.screenAwakeRequested()) return 1;
    runConfig.display.window_awake(runConfig.display.user, false);
    app.processEvents();
    if (player.screenAwakeRequested()) return 1;
    player.setViewport(1070, 2340, 1);
    if (testSurface.width != 439 || testSurface.height != 960 ||
        testSurface.density_dpi != runConfig.density_dpi) {
        std::fprintf(stderr, "Window resize changed the running Android display density\n");
        return 1;
    }
    player.setViewport(2340, 1080, 1, 1);
    if (testSurface.width != 960 || testSurface.height != 443 ||
        testSurface.density_dpi != runConfig.density_dpi) {
        std::fprintf(stderr, "Rotation changed the running Android display density\n");
        return 1;
    }
    player.setViewport(1080, 2340, 1, 1);
    const int previousSurfaceCalls = surfaceCalls;
    player.setDisplayRotation(3);
    if (surfaceCalls != previousSurfaceCalls + 1 || surfaceWidth != 443 ||
        surfaceHeight != 960 || surfaceRotation != 3) return 1;
    player.setDisplayRotation(3);
    player.setDisplayRotation(4);
    if (surfaceCalls != previousSurfaceCalls + 1 || player.displayRotation() != 3) return 1;
    if (!activityFrameObserver || activityFrameUser != &player) return 1;
    auto chainFrame = [&](int generation, unsigned int color) {
        std::vector<unsigned int> pixels(443 * 960, color);
        activityFrameGeneration = generation;
        runConfig.window.present_pixels(runConfig.window.user, pixels.data(), 443, 960, 443 * 4);
        activityFrameGeneration = 0;
    };
    activityFrameObserver(activityFrameUser, 100, MEGLER_FRAME_RESET);
    chainFrame(100, 0xffaa0000);
    activityFrameObserver(activityFrameUser, 101, MEGLER_FRAME_PUSH);
    chainFrame(101, 0xff00bb00);
    activityFrameObserver(activityFrameUser, 102, MEGLER_FRAME_PUSH);
    chainFrame(102, 0xff0000cc);
    if (!player.hasBackPreview() || player.backPreview().pixel(0, 0) != 0xff00bb00 ||
        !player.gestureBack()) {
        std::fprintf(stderr, "First back must preview the immediately preceding frame\n");
        return 1;
    }
    activityFrameObserver(activityFrameUser, 103, -1);
    if (player.backPreview().pixel(0, 0) != 0xff00bb00) return 1;
    player.endGestureFrameWait();
    if (!player.hasBackPreview() || player.backPreview().pixel(0, 0) != 0xffaa0000 ||
        !player.gestureBack()) {
        std::fprintf(stderr, "Second back must preview the older frame\n");
        return 1;
    }
    activityFrameObserver(activityFrameUser, 104, -1);
    player.endGestureFrameWait();
    if (player.hasBackPreview()) return 1;
    chainFrame(104, 0xffaa0000);
    activityFrameObserver(activityFrameUser, 105, MEGLER_FRAME_PUSH);
    activityFrameObserver(activityFrameUser, 106, MEGLER_FRAME_PUSH_UNAVAILABLE);
    if (player.hasBackPreview()) {
        std::fprintf(stderr, "A missing frame must not expose an older frame\n");
        return 1;
    }
    if (!player.gestureBack()) return 1;
    activityFrameObserver(activityFrameUser, 107, -1);
    player.endGestureFrameWait();
    if (!player.hasBackPreview() || player.backPreview().pixel(0, 0) != 0xffaa0000) {
        std::fprintf(stderr, "Returning through a missing frame must recover older history\n");
        return 1;
    }
    if (!player.gestureBack()) return 1;
    player.endGestureFrameWait();
    if (!player.hasBackPreview() || player.backPreview().pixel(0, 0) != 0xffaa0000) {
        std::fprintf(stderr, "Back without a confirmed transition consumed history\n");
        return 1;
    }
    activityFrameObserver(activityFrameUser, 108, MEGLER_FRAME_RESET);
    if (player.hasBackPreview()) return 1;
    auto checkHistoryLimit = [&](bool androidOnly, int generation) {
        player.setNativeUi(!androidOnly);
        activityFrameObserver(activityFrameUser, generation, MEGLER_FRAME_RESET);
        for (int i = 0; i < 10; ++i) {
            chainFrame(generation, 0xff000000U | unsigned(i + 1));
            activityFrameObserver(activityFrameUser, ++generation, MEGLER_FRAME_PUSH);
        }
        if (!player.hasBackPreview() || player.backPreview().pixel(0, 0) != 0xff00000aU) return false;
        activityFrameObserver(activityFrameUser, ++generation, -7);
        if (!player.hasBackPreview() || player.backPreview().pixel(0, 0) != 0xff000003U) return false;
        activityFrameObserver(activityFrameUser, ++generation, -1);
        if (androidOnly) {
            if (!player.hasBackPreview() || player.backPreview().pixel(0, 0) != 0xff000002U) return false;
        } else if (player.hasBackPreview()) {
            return false;
        }
        activityFrameObserver(activityFrameUser, ++generation, -100);
        if (player.hasBackPreview()) return false;
        chainFrame(generation, 0xff345678U);
        activityFrameObserver(activityFrameUser, ++generation, MEGLER_FRAME_PUSH);
        return player.hasBackPreview() && player.backPreview().pixel(0, 0) == 0xff345678U;
    };
    if (!checkHistoryLimit(false, 1000) || !checkHistoryLimit(true, 2000)) {
        std::fprintf(stderr, "Back history limit or pop alignment failed\n");
        return 1;
    }
    player.setNativeUi(true);
    activityFrameObserver(activityFrameUser, 3000, MEGLER_FRAME_RESET);
    keys.clear();
    activityFrameObserver(activityFrameUser, 1, false);
    std::vector<unsigned int> previousPixels(443 * 960, 0xff2468ac);
    activityFrameGeneration = 1;
    runConfig.window.present_pixels(runConfig.window.user, previousPixels.data(), 443, 960, 443 * 4);
    activityFrameGeneration = 0;
    activityFrameObserver(activityFrameUser, 2, true);
    if (!player.hasBackPreview() || player.backPreview().size() != QSize(221, 480) ||
        player.backPreview().pixel(0, 0) != 0xff2468ac) {
        std::fprintf(stderr, "Activity transition did not retain its previous CPU frame\n");
        return 1;
    }
    {
        TestSurface previousSurface;
        previousSurface.setBackPreview(true);
        previousSurface.setPlayer(&player);
        previousSurface.setSize(QSizeF(443, 960));
        QImage painted(443, 960, QImage::Format_RGB32);
        QPainter painter(&painted);
        previousSurface.paint(&painter);
        painter.end();
        if (painted.pixel(221, 480) != 0xff2468ac ||
            painted.pixel(0, 0) != 0xff2468ac || painted.pixel(442, 959) != 0xff2468ac) {
            std::fprintf(stderr, "Previous frame must not receive the frosted effect\n");
            return 1;
        }
    }
    diagnosticMessages.clear();
    QtMessageHandler previousHandler = qInstallMessageHandler(captureDiagnostic);
    activityFrameObserver(activityFrameUser, 3, true);
    qInstallMessageHandler(previousHandler);
    if (player.hasBackPreview() ||
        !diagnosticMessages.contains(QStringLiteral("Back preview reason: frame not current"))) {
        std::fprintf(stderr, "Unpresented activity reused a stale frame\n");
        return 1;
    }
    activityFrameGeneration = 3;
    std::vector<unsigned int> stripedPixels(443 * 960);
    for (int y = 0; y < 960; ++y)
        for (int x = 0; x < 443; ++x)
            stripedPixels[y * 443 + x] = (x / 16) % 2 ? 0xffffffff : 0xff000000;
    runConfig.window.present_pixels(runConfig.window.user, stripedPixels.data(), 443, 960, 443 * 4);
    activityFrameGeneration = 0;
    const QImage current = player.currentBackFrame();
    if (!player.hasCurrentBackFrame() || current.size() != QSize(221, 480) ||
        current.pixelColor(2, 0).red() != 0 || current.pixelColor(10, 0).red() != 255) {
        std::fprintf(stderr, "Current CPU frame lost its detail\n");
        return 1;
    }
    {
        TestSurface fallback;
        fallback.setBackPreview(true);
        fallback.setPlayer(&player);
        fallback.setWidth(443);
        fallback.setHeight(960);
        QImage painted(443, 960, QImage::Format_ARGB32_Premultiplied);
        QPainter painter(&painted);
        fallback.paint(&painter);
        painter.end();
        if (painted.pixelColor(4, 480) != QColor(Qt::black) ||
            painted.pixelColor(20, 480) != QColor(Qt::white)) {
            std::fprintf(stderr, "Current-frame preview was blurred or tinted\n");
            return 1;
        }
    }
    if (!player.gestureBack()) return 1;
    for (int y = 0; y < 960; ++y)
        for (int x = 0; x < 443; ++x)
            stripedPixels[y * 443 + x] = x < 221 ? 0xff000000 : 0xffffffff;
    activityFrameGeneration = 3;
    runConfig.window.present_pixels(runConfig.window.user, stripedPixels.data(), 443, 960, 443 * 4);
    activityFrameGeneration = 0;
    if (!player.hasCurrentBackFrame() || player.currentBackFrame() != current) {
        std::fprintf(stderr, "Back gesture did not retain the current preview until release\n");
        return 1;
    }
    player.endGestureFrameWait();
    keys.clear();
    activityFrameObserver(activityFrameUser, 4, true);
    if (!player.hasBackPreview()) return 1;
    if (!player.gestureBack() || !player.hasBackPreview()) return 1;
    activityFrameObserver(activityFrameUser, 5, -1);
    if (!player.hasBackPreview()) {
        std::fprintf(stderr, "Committed fragment pop discarded the in-progress gesture frame\n");
        return 1;
    }
    player.endGestureFrameWait();
    if (player.hasBackPreview()) {
        std::fprintf(stderr, "Completed back gesture retained its previous frame\n");
        return 1;
    }
    keys.clear();
    activityFrameGeneration = 5;
    runConfig.window.present_pixels(runConfig.window.user, previousPixels.data(), 443, 960, 443 * 4);
    activityFrameGeneration = 0;
    activityFrameObserver(activityFrameUser, 6, true);
    if (!player.hasBackPreview()) return 1;
    player.setDisplayRotation(2);
    if (player.hasBackPreview() || player.hasCurrentBackFrame()) {
        std::fprintf(stderr, "Orientation change did not discard the back preview\n");
        return 1;
    }
    player.setViewport(960, 443, 1);
    activityFrameGeneration = 6;
    runConfig.window.present_pixels(runConfig.window.user, stripedPixels.data(), 960, 443, 960 * 4);
    activityFrameGeneration = 0;
    if (!player.hasCurrentBackFrame() || player.currentBackFrame().width() <= player.currentBackFrame().height()) {
        std::fprintf(stderr, "Landscape CPU frame was not available for the fallback\n");
        return 1;
    }
    activityFrameGeneration = 6;
    runConfig.window.present_pixels(runConfig.window.user, stripedPixels.data(), 443, 960, 443 * 4);
    activityFrameGeneration = 0;
    diagnosticMessages.clear();
    previousHandler = qInstallMessageHandler(captureDiagnostic);
    activityFrameObserver(activityFrameUser, 7, true);
    qInstallMessageHandler(previousHandler);
    if (player.hasBackPreview() ||
        !diagnosticMessages.contains(QStringLiteral("Back preview reason: frame size invalid"))) {
        std::fprintf(stderr, "Invalid frame size diagnostic was not reported\n");
        return 1;
    }
    activityFrameGeneration = 7;
    runConfig.window.present_pixels(runConfig.window.user, stripedPixels.data(), 960, 443, 960 * 4);
    activityFrameGeneration = 0;
    activityFrameObserver(activityFrameUser, 8, true);
    if (!player.hasBackPreview() || !player.gestureBack()) {
        std::fprintf(stderr, "Could not start gesture before rotation\n");
        return 1;
    }
    player.setDisplayRotation(3);
    if (player.hasBackPreview() || player.hasCurrentBackFrame()) {
        std::fprintf(stderr, "Rotation during gesture retained a stale back preview\n");
        return 1;
    }
    player.endGestureFrameWait();
    if (player.hasBackPreview() || player.hasFrameAfterGestureBack()) return 1;
    activityFrameGeneration = 8;
    runConfig.window.present_pixels(runConfig.window.user, stripedPixels.data(), 960, 443, 960 * 4);
    activityFrameGeneration = 0;
    activityFrameObserver(activityFrameUser, 9, true);
    if (!player.hasBackPreview() || !player.gestureBack()) {
        std::fprintf(stderr, "Repeated gesture after rotation did not retain the new previous frame\n");
        return 1;
    }
    activityFrameObserver(activityFrameUser, 10, -1);
    player.endGestureFrameWait();
    if (player.hasBackPreview() || player.hasFrameAfterGestureBack()) return 1;
    player.setNativeUi(false);
    activityFrameObserver(activityFrameUser, 11, MEGLER_FRAME_RESET);
    activityFrameGeneration = 11;
    runConfig.window.present_pixels(runConfig.window.user, stripedPixels.data(), 960, 443, 960 * 4);
    activityFrameGeneration = 0;
    if (player.currentBackFrame().size() != QSize(480, 221)) return 1;
    activityFrameObserver(activityFrameUser, 12, MEGLER_FRAME_PUSH);
    if (player.backPreview().size() != QSize(480, 221)) return 1;
    player.setNativeUi(true);
    activityFrameObserver(activityFrameUser, 13, MEGLER_FRAME_RESET);
    keys.clear();
    if (!log.text().contains(QStringLiteral("core integration test"))) {
        std::fprintf(stderr, "Core messages were not delivered to the Log page\n");
        return 1;
    }
    if (app.arguments().contains(QStringLiteral("--hang"))) {
        player.close();
        return app.exec();
    }
    player.back();
    if (!codecConfigured || keys.size() != 2 || keys[0] != 4 || keys[1] != -4) {
        std::fprintf(stderr, "Preview did not configure MP3 or preserve Back\n");
        return 1;
    }
    auto present = [&](unsigned int pixel) {
        runConfig.window.present_pixels(runConfig.window.user, &pixel, 1, 1, 4);
    };
    present(0xff000000);
    if (!player.gestureBack() || player.hasFrameAfterGestureBack()) return 1;
    app.processEvents();
    if (player.hasFrameAfterGestureBack()) return 1;
    present(0xff000000);
    if (player.hasFrameAfterGestureBack()) return 1;
    present(0xffffffff);
    if (!player.hasFrameAfterGestureBack()) return 1;
    present(0xff000000);
    if (player.hasFrameAfterGestureBack()) return 1;
    present(0xffffffff);
    if (!player.hasFrameAfterGestureBack()) return 1;
    player.endGestureFrameWait();
    if (player.hasFrameAfterGestureBack()) return 1;
    if (!player.gestureBack() || player.hasFrameAfterGestureBack()) return 1;
    present(0xffffffff);
    if (player.hasFrameAfterGestureBack()) return 1;
    present(0xff000000);
    if (!player.hasFrameAfterGestureBack()) return 1;
    player.endGestureFrameWait();
    if (!player.gestureBack()) return 1;
    player.endGestureFrameWait();

    TestSurface surface;
    surface.setWidth(400);
    surface.setHeight(400);
    QMouseEvent emptyPress(QEvent::MouseButtonPress, QPointF(150, 150), Qt::LeftButton,
                           Qt::LeftButton, Qt::NoModifier);
    surface.mousePressEvent(&emptyPress);
    if (!emptyPress.isAccepted() || !surface.keepMouseGrab()) {
        std::fprintf(stderr, "Center swipe escaped when the Android frame was unavailable\n");
        return 1;
    }
    QMouseEvent emptyRelease(QEvent::MouseButtonRelease, QPointF(150, 150), Qt::LeftButton,
                             Qt::NoButton, Qt::NoModifier);
    surface.mouseReleaseEvent(&emptyRelease);
    if (!emptyRelease.isAccepted() || surface.keepMouseGrab()) return 1;
    surface.setPlayer(&player);
    std::vector<unsigned int> surfacePixels(400 * 400, 0xff000000);
    runConfig.window.present_pixels(runConfig.window.user, surfacePixels.data(), 400, 400, 400 * 4);
    if (!surface.setProperty("edgeZoneWidth", 32.0)) return 1;
    auto press = [&](qreal x) {
        QMouseEvent event(QEvent::MouseButtonPress, QPointF(x, 150), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        surface.mousePressEvent(&event);
        return surface.keepMouseGrab();
    };
    auto release = [&]() {
        QMouseEvent event(QEvent::MouseButtonRelease, QPointF(150, 150), Qt::LeftButton,
                          Qt::NoButton, Qt::NoModifier);
        surface.mouseReleaseEvent(&event);
    };
    if (!press(150)) { std::fprintf(stderr, "Center swipe did not retain grab\n"); return 1; }
    release();
    if (surface.keepMouseGrab() || press(10)) { std::fprintf(stderr, "Left edge grab failed\n"); return 1; }
    release();
    if (press(390)) { std::fprintf(stderr, "Right edge grab failed\n"); return 1; }
    release();
    if (!press(32)) { std::fprintf(stderr, "Left edge boundary failed\n"); return 1; }
    release();
    if (press(368)) { std::fprintf(stderr, "Right edge boundary failed\n"); return 1; }
    release();
    if (!surface.setProperty("edgeZoneWidth", 16.0)) return 1;
    if (press(15)) { std::fprintf(stderr, "Narrow left edge grab failed\n"); return 1; }
    release();
    if (!press(16)) { std::fprintf(stderr, "Narrow left edge boundary failed\n"); return 1; }
    release();
    if (press(384)) { std::fprintf(stderr, "Narrow right edge boundary failed\n"); return 1; }
    release();
    if (!surface.setProperty("edgeZoneWidth", surface.width() / 2)) return 1;
    for (qreal x : {0.0, 150.0, 200.0, 399.0}) {
        if (press(x)) {
            std::fprintf(stderr, "Full-width back gesture retained the mouse grab\n");
            return 1;
        }
        release();
    }
    bool finished = false;
    QObject::connect(&player, &PreviewPlayer::finished, [&]() { finished = true; });
    int managerRequests = 0;
    QObject::connect(&player, &PreviewPlayer::returnToManagerRequested, [&]() { ++managerRequests; });
    const size_t keyCount = keys.size();
    player.closeToManager();
    if (managerRequests || stops) return 1;
    player.setCloseOnBackGesture(true);
    player.closeToManager();
    player.closeToManager();
    if (managerRequests != 1 || keys.size() != keyCount) return 1;
    if (stops != 1 || finished) return 1;
    const int microphoneStopsBeforeExit = microphoneStops;
    if (!notifyGuestExit()) return 1;
    app.processEvents();
    if (!finished || microphoneStops != microphoneStopsBeforeExit + 1) return 1;
    {
        PreviewPlayer denied(QStringLiteral("."), directory.path());
        denied.setDeniedPermissions(QStringList() << QStringLiteral("microphone"));
        denied.start();
        if (runConfig.microphone.start) return 1;
    }
    cameraStorageRequested = true;
    {
        PreviewPlayer camera(QStringLiteral("."), directory.path());
        camera.start();
        if (!cameraDirectoryAlias || cameraAliasPackage != "org.example.app" ||
            runConfig.storage.link_count != 1 ||
            std::strcmp(runConfig.storage.links[0].name, "Pictures") ||
            !runConfig.storage.links[0].writable) return 1;
    }
    {
        PreviewPlayer denied(QStringLiteral("."), directory.path());
        denied.setDeniedPermissions(QStringList() << QStringLiteral("storage"));
        denied.start();
        int error = -1;
        if (!cameraDirectoryAlias || runConfig.storage.link_count != 1 ||
            runConfig.storage.links[0].writable ||
            runConfig.storage.open(runConfig.storage.user, 0, "new.jpg",
                                   MEGLER_STORAGE_WRITE | MEGLER_STORAGE_CREATE,
                                   MEGLER_STORAGE_FILE, &error) ||
            error != MEGLER_STORAGE_DENIED) return 1;
    }
    {
        PreviewPlayer denied(QStringLiteral("."), directory.path());
        denied.setDeniedPermissions(QStringList() << QStringLiteral("camera"));
        denied.start();
        if (cameraDirectoryAlias || runConfig.storage.link_count) return 1;
    }
    cameraWriteMaxSdk = 28;
    {
        PreviewPlayer expired(QStringLiteral("."), directory.path());
        expired.start();
        if (!cameraDirectoryAlias || runConfig.storage.link_count != 1 ||
            runConfig.storage.links[0].writable) return 1;
    }
    cameraTargetSdk = 0;
    cameraMinSdk = 34;
    QSettings().setValue(QStringLiteral("storage/sharedFolders"), QStringList() << QStringLiteral("Pictures"));
    QFile foreign(directory.path() + QStringLiteral("/Pictures/foreign.txt"));
    if (!foreign.open(QIODevice::WriteOnly) || foreign.write("foreign fixture") != 15) return 1;
    foreign.close();
    {
        PreviewPlayer modern(QStringLiteral("."), directory.path());
        modern.setDeniedPermissions(QStringList() << QStringLiteral("storage")
                                                 << QStringLiteral("read_media_visual"));
        modern.start();
        int error = -1;
        if (!cameraDirectoryAlias || runConfig.storage.link_count != 1 ||
            !runConfig.storage.links[0].writable ||
            runConfig.storage.open(runConfig.storage.user, 0, "foreign.txt",
                                   MEGLER_STORAGE_READ, MEGLER_STORAGE_FILE, &error)) return 1;
        void *own = runConfig.storage.open(runConfig.storage.user, 0, "own.jpg",
                                          MEGLER_STORAGE_WRITE | MEGLER_STORAGE_CREATE,
                                          MEGLER_STORAGE_FILE, &error);
        if (!own || !QFile::exists(directory.path() +
                QStringLiteral("/Pictures/AndroidCompatibilityLayer/org.example.app/own.jpg"))) return 1;
#ifdef Q_OS_UNIX
        ::close(static_cast<int>(reinterpret_cast<intptr_t>(own) - 1));
#endif
    }
    cameraTargetSdk = 28;
    cameraWriteMaxSdk = 0;
    {
        PreviewPlayer selected(QStringLiteral("."), directory.path());
        selected.start();
        int error = -1;
        void *existing = runConfig.storage.open(runConfig.storage.user, 0, "foreign.txt",
                                                MEGLER_STORAGE_READ, MEGLER_STORAGE_FILE, &error);
        if (!cameraDirectoryAlias || !existing) return 1;
#ifdef Q_OS_UNIX
        ::close(static_cast<int>(reinterpret_cast<intptr_t>(existing) - 1));
#endif
    }
    QSettings().setValue(QStringLiteral("storage/sharedFolders"), QStringList());
    cameraStorageRequested = false;
    {
        PreviewPlayer ordinary(QStringLiteral("."), directory.path());
        ordinary.start();
        if (cameraDirectoryAlias || runConfig.storage.link_count) return 1;
    }
    cameraMetadataValid = false;
    {
        const int before = runCalls;
        PreviewPlayer unknown(QStringLiteral("."), directory.path());
        unknown.start();
        if (runCalls != before || cameraDirectoryAlias ||
            !unknown.status().contains(QStringLiteral("camera storage"))) return 1;
    }
    cameraMetadataValid = true;
    cameraTargetSdk = -1;
    {
        const int before = runCalls;
        PreviewPlayer invalid(QStringLiteral("."), directory.path());
        invalid.start();
        if (runCalls != before || cameraDirectoryAlias ||
            !invalid.status().contains(QStringLiteral("camera storage"))) return 1;
    }
    std::puts("Preview MP3 configuration and Back passed");
    return 0;
}
