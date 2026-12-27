#include "../preview_text.h"
#include "../shared_microg_worker.h"

#include <QGuiApplication>
#include <QFont>
#include <QRawFont>
#include <cstdio>
#include <cstdlib>
#include <thread>

static void *sceneCanvasNew(void *, int, int) { return nullptr; }
static void sceneBeginFrame(void *, void *, int, int) {}
static bool scenePresentFrame(void *, void *, int, int) { return true; }
static void sceneOperationIdentity(void *, void *, const uint64_t *, int) {}
static void drawNativeControl(void *, void *, int, float, float, float, float, float, float, int, uint32_t) {}
static bool tryDrawNativeControl(void *, void *, int, float, float, float, float, float, float, int, uint32_t)
{
    return true;
}
static bool beginNativeControlFallback(void *, void *, int, float, float, float, float, float, float, int, uint32_t)
{
    return true;
}
static void endNativeControlFallback(void *, void *) {}

extern "C" int test_worker_graphics(const megler_gfx_host *);
extern "C" void *mg_alloc(size_t n) {
    void *p = std::calloc(1, n ? n : 1);
    if (!p) std::abort();
    return p;
}
extern "C" void *mg_realloc(void *old, size_t n) {
    void *p = std::realloc(old, n ? n : 1);
    if (!p) std::abort();
    return p;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const megler_gfx_host host = previewGraphics();
    megler_gfx_paint paint = {};
    paint.text_size = 20;
    paint.text_scale_x = 1;
    const uint16_t narrow[] = {'I'}, wide[] = {'W'};
    const float narrowWidth = host.text_measure(host.user, narrow, 1, &paint, nullptr);
    const float wideWidth = host.text_measure(host.user, wide, 1, &paint, nullptr);
    if (wideWidth <= narrowWidth * 1.5f) {
        const QRawFont raw = QRawFont::fromFont(QFont());
        const QVector<quint32> glyphs = raw.glyphIndexesForString(QStringLiteral("IW"));
        std::fprintf(stderr, "Minimal Qt font host cannot measure real glyphs: I=%f W=%f valid=%d ids=%u,%u\n",
                     narrowWidth, wideWidth, raw.isValid(), glyphs.size() > 0 ? glyphs[0] : 0,
                     glyphs.size() > 1 ? glyphs[1] : 0);
        return 1;
    }
    megler_gfx_host cpuHost = host;
    cpuHost.canvas_new_scene = sceneCanvasNew;
    cpuHost.begin_scene_frame = sceneBeginFrame;
    cpuHost.present_scene_frame = scenePresentFrame;
    cpuHost.scene_operation_identity = sceneOperationIdentity;
    cpuHost.draw_native_control = drawNativeControl;
    cpuHost.try_draw_native_control = tryDrawNativeControl;
    cpuHost.begin_native_control_fallback = beginNativeControlFallback;
    cpuHost.end_native_control_fallback = endNativeControlFallback;
    shared_microg_worker_disable_native_scene(&cpuHost);
    if (cpuHost.canvas_new_scene || cpuHost.begin_scene_frame || cpuHost.present_scene_frame ||
        cpuHost.scene_operation_identity || cpuHost.draw_native_control || cpuHost.try_draw_native_control ||
        cpuHost.begin_native_control_fallback || cpuHost.end_native_control_fallback ||
        cpuHost.user != host.user || cpuHost.draw_text != host.draw_text) {
        std::fprintf(stderr, "CPU microG worker retained native scene callbacks or changed bitmap graphics\n");
        return 2;
    }
    int result = 0;
    std::thread render([&]() { result = test_worker_graphics(&host); });
    render.join();
    if (result) {
        std::fprintf(stderr, "Worker graphics fixture failed: %d\n", result);
        return result;
    }
    std::puts("Worker graphics and pixel callback passed");
    return 0;
}
