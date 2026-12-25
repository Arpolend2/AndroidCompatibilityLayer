#include <QGuiApplication>
#include <QElapsedTimer>
#include <QQmlContext>
#include <QQmlError>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickView>
#include <QTimer>
#include <cstdio>

#include "../preview_scene_composition.h"
#include "../preview_scene_transform.h"

class TestSurface : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QObject *player MEMBER player)
    Q_PROPERTY(qreal edgeZoneWidth MEMBER edgeZoneWidth)
    Q_PROPERTY(int pageOrientation MEMBER pageOrientation)
public:
    TestSurface(QQuickItem *parent = nullptr) : QQuickItem(parent) {}
    QObject *player = nullptr;
    qreal edgeZoneWidth = 0;
    int pageOrientation = 0;
};

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 2 && !(argc == 3 && QByteArray(argv[2]) == "--splash")) return 2;
    qmlRegisterType<TestSurface>("AndroidCompatibilityLayer.Preview", 1, 0, "PreviewSurface");
    qmlRegisterType<PreviewSceneComposition>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneComposition");
    qmlRegisterType<PreviewSceneClipMask>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneClipMask");
    qmlRegisterType<PreviewSceneTransform>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneMatrixTransform");
    QQuickView view;
    view.resize(540, 960);
    view.setSource(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    if (view.status() != QQuickView::Ready) {
        for (const QQmlError &error : view.errors()) std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        return 1;
    }
    bool failed = false;
    QElapsedTimer finalWait;
    QTimer finalCheck;
    finalCheck.setInterval(100);
    auto action = [&view, &failed](const char *code) {
        QQmlExpression expression(qmlContext(view.rootObject()), view.rootObject(), QString::fromUtf8(code));
        QVariant result = expression.evaluate();
        if (expression.hasError()) {
            std::fprintf(stderr, "%s\n", qPrintable(expression.error().toString()));
            failed = true;
        }
        return result;
    };
    auto check = [&failed](bool condition, const char *message) {
        if (!condition) { std::fprintf(stderr, "%s\n", message); failed = true; }
    };
    if (argc == 3) {
        QTimer::singleShot(300, [&]() { action("openStore()"); });
        QTimer::singleShot(600, [&]() {
            QQuickItem *splash = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("embeddedSplashLoader"));
            check(splash && splash->property("active").toBool(), "store splash was not active");
            view.resize(960, 540);
            QCoreApplication::processEvents();
            check(splash && splash->width() > 0 && splash->height() > 0,
                  "store splash did not cover landscape");
            action("player.splashPresented = true");
            check(splash && !splash->property("active").toBool(), "store splash did not finish");
            app.exit(failed ? 1 : 0);
        });
        return app.exec();
    }
    QTimer::singleShot(300, [&]() { action("openGuest()"); });
    QTimer::singleShot(600, [&]() {
        TestSurface *surface = view.rootObject()->findChild<TestSurface *>();
        check(surface && surface->width() > 0 && surface->edgeZoneWidth == surface->width() / 2,
              "embedded microG surface does not allow back gestures across its full width");
        check(action("!!player.composition").toBool(), "embedded scene did not attach");
        QQuickItem *scene = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("embeddedNativeScene"));
        QQuickItem *splash = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("embeddedSplashLoader"));
        check(splash && splash->isVisible() && splash->width() > 0 && splash->height() > 0,
              "embedded splash did not cover the initial portrait page");
        check(scene && !scene->isVisible(),
              "embedded scene was visible before a frame");
        check(scene && surface && scene->parentItem() == surface->parentItem() &&
              scene->parentItem()->childItems().indexOf(scene) < scene->parentItem()->childItems().indexOf(surface),
              "embedded input surface does not cover the scene");
        if (scene) {
            const QVariant player = scene->property("player");
            scene->setProperty("player", QVariant::fromValue(static_cast<QObject *>(nullptr)));
            check(action("player.composition === null").toBool(), "embedded scene retained its old player");
            scene->setProperty("player", player);
            check(action("!!player.composition").toBool(), "embedded scene did not bind its new player");
        }
        action("player.nativeSceneWidth = 480; player.nativeSceneHeight = 800; player.nativeSceneAvailable = true");
        QQuickItem *content = scene ? scene->findChild<QQuickItem *>(QStringLiteral("nativeSceneContent")) : nullptr;
        check(scene && content && scene->isVisible() && content->width() == 480 && content->height() == 800,
              "embedded scene did not expose its composition");
        view.resize(960, 540);
        QCoreApplication::processEvents();
        check(splash && splash->isVisible() && splash->width() > 0 && splash->height() > 0,
              "embedded splash did not cover the initial landscape page");
        check(scene && content && qAbs(content->scale() - qMin(scene->width() / 480.0, scene->height() / 800.0)) < 0.001,
              "embedded scene did not fit the landscape viewport");
        action("player.splashPresented = true");
        check(splash && !splash->property("active").toBool(), "embedded splash remained after presentation");
        action("player.nativeSceneAvailable = false");
        view.resize(540, 960);
        action("pageStack.updatePeekContainer()");
    });
    QTimer::singleShot(750, [&]() {
        check(action("pageStack._currentContainer.transitionPartner.page === launcher").toBool(),
              "peek did not expose the real manager page");
        check(action("pageStack.currentPage === guest && stops === 0").toBool(), "guest stopped during gesture");
        action("pageStack.canceled()");
    });
    QTimer::singleShot(1400, [&]() {
        check(action("pageStack.currentPage === guest && stops === 0").toBool(), "cancelled gesture closed guest");
        action("openPicker()");
    });
    QTimer::singleShot(2000, [&]() { action("pageStack.navigateBack(PageStackAction.Immediate)"); });
    QTimer::singleShot(2600, [&]() {
        check(action("pageStack.currentPage === guest && stops === 0 && cancels === 1").toBool(), "picker back closed guest");
        action("pageStack.navigateBack(PageStackAction.Animated)");
        check(action("stops === 0").toBool(), "guest stopped before transition");
    });
    QTimer::singleShot(3400, [&]() {
        check(action("pageStack.currentPage === launcher && stops === 1").toBool(), "completed back did not stop guest");
        check(action("player.composition === null").toBool(), "embedded scene did not detach");
        action("openGuest()");
    });
    QTimer::singleShot(4000, [&]() {
        check(action("pageStack.currentPage === guest && stops === 1").toBool(), "guest could not be reopened");
        check(action("!!player.composition").toBool(), "reopened embedded scene did not attach");
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QTimer::singleShot(4600, [&]() {
        check(action("pageStack.currentPage === launcher && stops === 2").toBool(), "reopened guest did not stop");
        action("openGuestAnimated(); openPicker()");
    });
    QTimer::singleShot(6000, [&]() {
        check(action("pageStack.currentPage !== guest && pageStack.depth === 3 && stops === 2").toBool(),
              "picker requested during transition was not queued");
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QTimer::singleShot(6800, [&]() {
        check(action("pageStack.currentPage === guest && cancels === 2 && stops === 2").toBool(),
              "queued picker back closed guest");
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QObject::connect(&finalCheck, &QTimer::timeout, [&]() {
        if (action("pageStack.currentPage === launcher && stops === 3").toBool()) {
            app.exit(failed ? 1 : 0);
        } else if (finalWait.elapsed() >= 3000) {
            check(false, "third guest did not stop");
            app.exit(1);
        }
    });
    QTimer::singleShot(7400, [&]() { finalWait.start(); finalCheck.start(); });
    return app.exec();
}
#include "embedded_preview_silica_test.moc"
