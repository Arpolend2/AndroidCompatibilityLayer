#include "refresh_offscreen_surface.h"

#include <QCoreApplication>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QPointer>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickRenderControl>
#include <QQuickWindow>
#include <QTouchEvent>
#include <QWindow>
#include <EGL/eglext.h>
#include <cstdint>

namespace {
class RenderControl : public QQuickRenderControl {
public:
    explicit RenderControl(QQuickWindow *host) : m_host(host) {}
    QWindow *renderWindow(QPoint *offset) override {
        if (offset) *offset = QPoint();
        return m_host.data();
    }
private:
    QPointer<QQuickWindow> m_host;
};

class CurrentContext {
public:
    CurrentContext(QOpenGLContext *context, QSurface *surface)
        : m_previous(QOpenGLContext::currentContext()),
          m_surface(m_previous ? m_previous->surface() : nullptr),
          m_context(context), m_current(context && context->makeCurrent(surface)) {}
    ~CurrentContext() {
        if (!m_current) return;
        m_context->doneCurrent();
        if (m_previous && m_surface && !m_previous->makeCurrent(m_surface))
            qWarning("Refresh mirror: failed to restore the previous GL context");
    }
    bool valid() const { return m_current; }
private:
    QOpenGLContext *m_previous;
    QSurface *m_surface;
    QOpenGLContext *m_context;
    bool m_current;
};
}

struct RefreshOffscreenSurface::State {
    QOffscreenSurface surface;
    QOpenGLContext context;
    std::unique_ptr<RenderControl> control;
    std::unique_ptr<QQuickWindow> window;
    std::unique_ptr<QOpenGLFramebufferObject> fbo;
    QQuickItem *root = nullptr;
    QTouchDevice device;
    QPointF start;
    bool pressed = false;
    PreviewSceneEglFramePtr frame;
};

RefreshOffscreenSurface::RefreshOffscreenSurface(QObject *parent)
    : QObject(parent), m(new State)
{
    m->device.setType(QTouchDevice::TouchScreen);
}

RefreshOffscreenSurface::~RefreshOffscreenSurface()
{
    CurrentContext current(&m->context, &m->surface);
    if (m->control && current.valid())
        m->control->invalidate();
    m->fbo.reset();
    delete m->root;
    m->window.reset();
    m->control.reset();
}

bool RefreshOffscreenSurface::initialize(QQmlComponent *component, QQmlContext *context,
                                         QQuickWindow *host, const QSize &size)
{
    if (!component || !context || !host || size.isEmpty() || m->control) return false;
    m->surface.setFormat(host->format());
    m->surface.create();
    m->context.setFormat(m->surface.format());
    if (!m->surface.isValid() || !m->context.create()) {
        qWarning("Refresh mirror: offscreen GL context unavailable");
        return false;
    }
    CurrentContext current(&m->context, &m->surface);
    if (!current.valid()) {
        qWarning("Refresh mirror: cannot activate offscreen GL context");
        return false;
    }
    if (!m->context.isOpenGLES() || eglGetCurrentDisplay() == EGL_NO_DISPLAY ||
        eglQueryAPI() != EGL_OPENGL_ES_API) {
        qWarning("Refresh mirror: GLES EGL context unavailable");
        return false;
    }
    m->control.reset(new RenderControl(host));
    m->window.reset(new QQuickWindow(m->control.get()));
    m->window->setColor(Qt::transparent);
    QObject *object = component->create(context);
    m->root = qobject_cast<QQuickItem *>(object);
    if (!m->root || m->root->metaObject()->indexOfProperty("androidBusy") < 0) {
        qWarning("Refresh mirror: invalid QML delegate: %s", qPrintable(component->errorString()));
        delete object;
        m->root = nullptr;
        m->window.reset();
        m->control.reset();
        return false;
    }
    m->root->setParentItem(m->window->contentItem());
    m->control->initialize(&m->context);
    return resize(size);
}

bool RefreshOffscreenSurface::resize(const QSize &size)
{
    m->frame.reset();
    if (!m->window || size.isEmpty()) return false;
    CurrentContext current(&m->context, &m->surface);
    if (!current.valid()) return false;
    std::unique_ptr<QOpenGLFramebufferObject> fbo(
        new QOpenGLFramebufferObject(size, QOpenGLFramebufferObject::CombinedDepthStencil));
    if (!fbo->isValid()) {
        qWarning("Refresh mirror: offscreen framebuffer unavailable");
        return false;
    }
    m->window->setRenderTarget(fbo.get());
    m->fbo.swap(fbo);
    m->window->setGeometry(0, 0, size.width(), size.height());
    m->root->setSize(size);
    return true;
}

bool RefreshOffscreenSurface::touch(int phase, const QPointF &position)
{
    if (!m->window || phase < 0 || phase > 3) return false;
    if (phase == 0) {
        if (m->pressed) return false;
        m->pressed = true;
        m->start = position;
    } else if (!m->pressed) {
        return false;
    }
    const Qt::TouchPointState state = phase == 0 ? Qt::TouchPointPressed :
                                      phase == 1 ? Qt::TouchPointMoved : Qt::TouchPointReleased;
    const QEvent::Type type = phase == 0 ? QEvent::TouchBegin :
                              phase == 1 ? QEvent::TouchUpdate :
                              phase == 2 ? QEvent::TouchEnd : QEvent::TouchCancel;
    QTouchEvent::TouchPoint point(0);
    point.setState(state);
    point.setPos(position);
    point.setScenePos(position);
    point.setScreenPos(position);
    point.setStartPos(m->start);
    point.setStartScenePos(m->start);
    point.setStartScreenPos(m->start);
    QTouchEvent event(type, &m->device, Qt::NoModifier, state,
                      QList<QTouchEvent::TouchPoint>() << point);
    QCoreApplication::sendEvent(m->window.get(), &event);
    QMetaObject::invokeMethod(m->window.get(), "afterAnimating", Qt::DirectConnection);
    if (phase == 2 || phase == 3) m->pressed = false;
    return true;
}

bool RefreshOffscreenSurface::setBusy(bool busy)
{
    return m->root && m->root->setProperty("androidBusy", busy);
}

bool RefreshOffscreenSurface::render()
{
    m->frame.reset();
    if (!m->control || !m->fbo) return false;
    CurrentContext current(&m->context, &m->surface);
    if (!current.valid()) return false;
    const QSize size = m->fbo->size();
    std::unique_ptr<QOpenGLFramebufferObject> target(
        new QOpenGLFramebufferObject(size, QOpenGLFramebufferObject::CombinedDepthStencil));
    if (!target->isValid()) {
        qWarning("Refresh mirror: frame framebuffer unavailable");
        return false;
    }
    m->window->setRenderTarget(target.get());
    m->fbo.swap(target);
    m->control->polishItems();
    m->control->sync();
    m->control->render();
    const EGLDisplay display = eglGetCurrentDisplay();
    const EGLContext context = eglGetCurrentContext();
    const auto createImage = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
    const auto createSync = reinterpret_cast<PFNEGLCREATESYNCKHRPROC>(eglGetProcAddress("eglCreateSyncKHR"));
    if (!createImage || !createSync || !eglGetProcAddress("eglWaitSyncKHR") ||
        !eglGetProcAddress("eglDestroyImageKHR") || !eglGetProcAddress("eglDestroySyncKHR")) {
        qWarning("Refresh mirror: EGL texture transport unavailable");
        return false;
    }
    PreviewSceneEglFramePtr frame(new PreviewSceneEglFrame);
    frame->frame.display = display;
    const EGLint attrs[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };
    frame->frame.image = createImage(display, context, EGL_GL_TEXTURE_2D_KHR,
        reinterpret_cast<EGLClientBuffer>(static_cast<uintptr_t>(m->fbo->texture())), attrs);
    if (frame->frame.image == EGL_NO_IMAGE_KHR) {
        qWarning("Refresh mirror: EGL image creation failed (0x%x)", unsigned(eglGetError()));
        return false;
    }
    frame->frame.fence = createSync(display, EGL_SYNC_FENCE_KHR, nullptr);
    if (frame->frame.fence == EGL_NO_SYNC_KHR) {
        qWarning("Refresh mirror: EGL fence creation failed (0x%x)", unsigned(eglGetError()));
        return false;
    }
    frame->frame.width = size.width();
    frame->frame.height = size.height();
    m->context.functions()->glFlush();
    m->frame = frame;
    return true;
}

PreviewSceneEglFramePtr RefreshOffscreenSurface::frame() const { return m->frame; }
