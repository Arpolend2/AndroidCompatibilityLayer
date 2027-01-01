#include "native_webview_gpu.h"
#include "native_runtime_api.h"
#include "native_webview_frame_counter.h"
#include "cef_cookie_store.h"
#include <extensions/irendering.h>
#include <extensions/iinputextension.h>
#include <webview.h>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>
#include <QScreen>
#include <QTimer>
#include <QVariant>
#include <memory>

static void configureRendering(QQuickItem *item, Aurora::WebView::IRendering *rendering)
{
    const auto *screen = item->window() ? item->window()->screen() : QGuiApplication::primaryScreen();
    const qreal hz = screen ? screen->refreshRate() : 0;
    const int target = qIsFinite(hz) && hz >= 1 ? qRound(qMin<qreal>(60, hz)) : 0;
    if (target) rendering->setFrameRate(target);
    else qWarning("Native WebView: screen refresh rate unavailable; keeping SDK rate");

    // Count texture notifications at the source without queuing a GUI event per frame.
    auto *frames = new NativeWebViewFrameCounter(item);
    if (!frames->observe(rendering)) {
        qWarning("Native WebView: viewTextureReady signal unavailable; frame diagnostics disabled");
        delete frames;
        return;
    }
    auto *sample = new QTimer(item);
    sample->setInterval(2000);
    auto clock = std::make_shared<QElapsedTimer>();
    auto track = [item, frames, clock, sample]() {
        sample->stop();
        if (item->isVisible()) {
            frames->reset();
            clock->start();
            sample->start();
        }
    };
    QObject::connect(sample, &QTimer::timeout, item, [frames, clock, target, idleReported = false]() mutable {
        const qint64 ms = clock->restart();
        const unsigned count = frames->take();
        if (!count && idleReported) return;
        idleReported = !count;
        if (ms > 0) qInfo("Native WebView frames: textures=%u elapsed_ms=%lld target=%d",
                          count, static_cast<long long>(ms), target);
    });
    QObject::connect(item, &QQuickItem::visibleChanged, sample, track);
    track();
}

static Aurora::WebView::IInputExtension *inputExtension(QObject *item)
{
    // Avoid importing WebView::staticMetaObject from the SDK into the manager binary.
    auto *object = item ? item->property("webViewImpl").value<QObject *>() : nullptr;
    auto *view = object && object->inherits("Aurora::WebView::WebView")
            ? static_cast<Aurora::WebView::WebView *>(object) : nullptr;
    return view && view->isValid() ? view->inputExtension() : nullptr;
}

static bool sendNativeWebViewTouch(QObject *item, NativeWebViewTouchPhase phase,
                                   int pointer, double x, double y)
{
    auto *input = inputExtension(item);
    if (!input) return false;

    Aurora::WebView::TouchEvent event;
    event.id = pointer;
    event.x = x;
    event.y = y;
    switch (phase) {
    case NativeWebViewTouchPhase::Press:
        event.type = Aurora::WebView::TouchEventType::Press;
        break;
    case NativeWebViewTouchPhase::Move:
        event.type = Aurora::WebView::TouchEventType::Move;
        break;
    case NativeWebViewTouchPhase::Release:
        event.type = Aurora::WebView::TouchEventType::Release;
        break;
    case NativeWebViewTouchPhase::Cancelled:
        event.type = Aurora::WebView::TouchEventType::Canceled;
        break;
    }
    input->sendTouchEvent(event);
    return true;
}

void installNativeWebViewGpuCheck(NativeWebViewHooks *hooks)
{
    *hooks->profileHandler = requestGlobalCefCookiesAfterStartup;
    *hooks->touchSender = sendNativeWebViewTouch;
    *hooks->wheelSender = [](QObject *item, double x, double y, double vertical, double horizontal) {
        auto *input = inputExtension(item);
        if (!input) return false;
        input->sendWheelEvent(Aurora::WebView::WheelEvent(x, y, qRound(horizontal * 120), qRound(vertical * 120)));
        return true;
    };
    *hooks->inputSource = [](QObject *item) -> QObject * {
        return inputExtension(item);
    };
    *hooks->gpuCheck = [](QObject *item) {
        // Keep lookup through QObject: converting QVariant directly to WebView* pulls in its static metaobject.
        auto *object = item ? item->property("webViewImpl").value<QObject *>() : nullptr;
        auto *view = object && object->inherits("Aurora::WebView::WebView")
                ? static_cast<Aurora::WebView::WebView *>(object) : nullptr;
        auto *rendering = view ? view->renderingExtension() : nullptr;
        auto *quickItem = qobject_cast<QQuickItem *>(item);
        if (!quickItem || !rendering || !rendering->isAccelerated()) return false;
        configureRendering(quickItem, rendering);
        return true;
    };
}
