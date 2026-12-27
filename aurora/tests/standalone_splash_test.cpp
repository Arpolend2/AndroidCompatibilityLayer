#include "../standalone_splash_gate.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLShader>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickImageProvider>
#include <QQuickView>
#include <QRegularExpression>
#include <QScreen>
#include <QSemaphore>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QTimer>
#include <QtMath>
#include <atomic>
#include <cstdio>

class TestIconProvider : public QQuickImageProvider
{
public:
    TestIconProvider() : QQuickImageProvider(QQuickImageProvider::Image), requestedWidth(0), blocked(false) {}
    QImage requestImage(const QString &, QSize *size, const QSize &requestedSize) override
    {
        requestedWidth.store(requestedSize.width());
        if (blocked.load()) release.acquire();
        QImage image(requestedSize, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::red);
        if (size) *size = image.size();
        return image;
    }
    std::atomic<int> requestedWidth;
    std::atomic<bool> blocked;
    QSemaphore release;
};

static bool fixture(const QString &root)
{
    const QString path = root + QStringLiteral("/Sailfish/Silica");
    if (!QDir().mkpath(path)) return false;
    const struct { const char *name; const char *data; } files[] = {
        {"qmldir", "module Sailfish.Silica\nsingleton Theme 1.0 Theme.qml\nLabel 1.0 Label.qml\n"},
        {"Theme.qml", "pragma Singleton\nimport QtQuick 2.0\nQtObject { "
                      "property color highlightColor: 'blue'; property color overlayBackgroundColor: 'black'; "
                      "property real iconSizeExtraLarge: 128; property real paddingSmall: 8; "
                      "property real horizontalPageMargin: 20; property real fontSizeExtraSmall: 12; "
                      "function dp(v) { return v } }\n"},
        {"Label.qml", "import QtQuick 2.0\nText {}\n"}
    };
    for (const auto &entry : files) {
        QFile file(path + QLatin1Char('/') + QString::fromLatin1(entry.name));
        if (!file.open(QIODevice::WriteOnly) || file.write(entry.data) < 0) return false;
    }
    return true;
}

static bool compileSplashShader(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QRegularExpression expression(QStringLiteral("fragmentShader\\s*:\\s*\"([^\"]+)\""));
    const auto match = expression.match(QString::fromUtf8(file.readAll()));
    if (!match.hasMatch()) return false;
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    QOpenGLContext context;
    context.setFormat(format);
    if (!context.create() || !context.isOpenGLES()) {
        std::fprintf(stderr, "OpenGL ES context unavailable\n");
        return false;
    }
    QOffscreenSurface surface;
    surface.setFormat(context.format());
    surface.create();
    if (!surface.isValid() || !context.makeCurrent(&surface)) return false;
    bool compiled = false;
    {
        QOpenGLShader shader(QOpenGLShader::Fragment);
        const QByteArray source = QByteArrayLiteral("#ifndef GL_FRAGMENT_PRECISION_HIGH\n"
                                                    "#define highp mediump\n"
                                                    "#endif\n") + match.captured(1).toUtf8();
        compiled = shader.compileSourceCode(source);
        if (!compiled) std::fprintf(stderr, "Splash shader: %s\n", qPrintable(shader.log()));
    }
    context.doneCurrent();
    return compiled;
}

int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QGuiApplication app(argc, argv);
    if (argc == 3 && QByteArray(argv[2]) == "--gles-shader")
        return compileSplashShader(QString::fromLocal8Bit(argv[1])) ? 0 : 1;
    const bool render = argc == 3 && (QByteArray(argv[2]) == "--render" ||
                                      QByteArray(argv[2]) == "--render-svg");
    const bool svg = argc == 3 && QByteArray(argv[2]) == "--render-svg";
    if (argc != 2 && !render) return 1;
    QQuickView gateWindow;
    bool ready = false;
    StandaloneSplashGate gate(&gateWindow, [&ready]() { return ready; });
    int notifications = 0;
    QObject::connect(&gate, &StandaloneSplashGate::presentedChanged, [&]() { ++notifications; });
    gateWindow.beforeSynchronizing();
    gateWindow.frameSwapped();
    QCoreApplication::processEvents();
    if (gate.presented()) return 2;
    ready = true;
    gateWindow.frameSwapped();
    QCoreApplication::processEvents();
    if (gate.presented()) return 3;
    gateWindow.beforeSynchronizing();
    QCoreApplication::processEvents();
    if (gate.presented()) return 4;
    gateWindow.frameSwapped();
    QCoreApplication::processEvents();
    if (!gate.presented() || notifications != 1) return 5;
    gateWindow.beforeSynchronizing();
    gateWindow.frameSwapped();
    QCoreApplication::processEvents();
    if (notifications != 1) return 6;

    QTemporaryDir directory;
    if (!directory.isValid() || !fixture(directory.path())) return 7;
    QQuickView view;
    view.engine()->addImportPath(directory.path());
    TestIconProvider *provider = new TestIconProvider;
    view.engine()->addImageProvider(QStringLiteral("splash-test"), provider);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    if (view.status() != QQuickView::Ready) return 8;
    if (render) view.show();
    const QString fallbackPath = directory.filePath(QStringLiteral("installed.png"));
    QImage fallback(16, 16, QImage::Format_ARGB32_Premultiplied);
    fallback.fill(Qt::green);
    if (!fallback.save(fallbackPath)) return 13;
    view.rootObject()->setProperty("fallbackIconSource", QUrl::fromLocalFile(fallbackPath));
    view.resize(540, 960);
    view.rootObject()->setSize(QSize(540, 960));
    provider->blocked.store(true);
    view.rootObject()->setProperty("iconSource", QUrl(QStringLiteral("image://splash-test/blocked")));
    for (int attempts = 0; attempts < 100 && !provider->requestedWidth.load(); ++attempts) {
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        loop.exec();
    }
    QQuickItem *loadingIcon = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("standaloneSplashIcon"));
    QQuickItem *installedIcon = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("standaloneSplashInstalledIcon"));
    QQuickItem *genericIcon = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("standaloneSplashGenericIcon"));
    const bool fallbackVisible = loadingIcon && installedIcon && genericIcon &&
        provider->requestedWidth.load() && loadingIcon->property("status").toInt() == 2 &&
        installedIcon->isVisible() && !genericIcon->isVisible();
    provider->blocked.store(false);
    provider->release.release();
    if (!fallbackVisible) {
        std::fprintf(stderr, "Installed icon is not visible while the splash icon loads\n");
        return 14;
    }
    const QUrl iconSource = svg
        ? QUrl::fromLocalFile(QFileInfo(QString::fromLocal8Bit(argv[1])).dir()
                              .filePath(QStringLiteral("icons/cover-aurora-store-dark.svg")))
        : QUrl(QStringLiteral("image://splash-test/icon"));
    view.rootObject()->setProperty("iconSource", iconSource);
    for (const QSize size : {QSize(540, 960), QSize(960, 540), QSize(540, 80)}) {
        view.resize(size);
        view.rootObject()->setSize(size);
        QEventLoop loop;
        QTimer::singleShot(200, &loop, &QEventLoop::quit);
        loop.exec();
        QQuickItem *icon = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("standaloneSplashIcon"));
        QQuickItem *gradient = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("standaloneSplashGradient"));
        if (!icon || !gradient || icon->width() <= 0 || icon->x() < 0 || icon->y() < 0 ||
            icon->x() + icon->width() > size.width() || icon->y() + icon->height() > size.height()) {
            std::fprintf(stderr, "Splash layout is out of bounds at %dx%d\n", size.width(), size.height());
            return 9;
        }
        const int expectedPixels = qCeil(icon->width() * view.screen()->devicePixelRatio());
        const QSize sourceSize = icon->property("sourceSize").toSize();
        const int expectedLogicalSize = qCeil(icon->width());
        if (sourceSize != QSize(expectedLogicalSize, expectedLogicalSize) || icon->property("status").toInt() != 1 ||
            installedIcon->isVisible() || (!svg && provider->requestedWidth.load() != expectedPixels)) {
            std::fprintf(stderr, "Splash icon source at %dx%d: %dx%d expected %d, status %d, requested %d\n",
                         size.width(), size.height(), sourceSize.width(), sourceSize.height(),
                         expectedLogicalSize, icon->property("status").toInt(), provider->requestedWidth.load());
            return 12;
        }
        const qreal first = gradient->mapFromItem(view.rootObject(), QPointF(0, 0)).y();
        const qreal last = gradient->mapFromItem(view.rootObject(), QPointF(size.width(), size.height())).y();
        if (qAbs(first) > 0.6 || qAbs(last - gradient->height()) > 0.6) {
            std::fprintf(stderr, "Gradient %dx%d: first=%.3f last=%.3f height=%.3f\n",
                         size.width(), size.height(), first, last, gradient->height());
            return 10;
        }
        if (render) {
            const QImage image = view.grabWindow();
            const int w = image.width(), h = image.height();
            if (image.isNull() || image.pixelColor(w / 4, h / 4).blue() < 30 ||
                image.pixelColor(w / 4, h / 4) == image.pixelColor(w * 3 / 4, h * 3 / 4) ||
                (!svg && image.pixelColor(w / 2, h / 2).red() < 200)) {
                std::fprintf(stderr, "Splash pixels missing at %dx%d\n", size.width(), size.height());
                return 11;
            }
        }
    }
    view.rootObject()->setProperty("iconSource", QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing.png"))));
    for (int attempts = 0; attempts < 100 && loadingIcon->property("status").toInt() != 3; ++attempts) {
        QEventLoop loop;
        QTimer::singleShot(10, &loop, &QEventLoop::quit);
        loop.exec();
    }
    if (loadingIcon->property("status").toInt() != 3 ||
        !installedIcon->isVisible() || genericIcon->isVisible()) return 15;
    view.rootObject()->setProperty("fallbackIconSource", QUrl::fromLocalFile(directory.filePath(QStringLiteral("missing-fallback.png"))));
    QCoreApplication::processEvents();
    if (installedIcon->property("status").toInt() != 3 || !genericIcon->isVisible()) return 16;
    return 0;
}
