#include <QGuiApplication>
#include <QMatrix4x4>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQuickItem>
#include <QQuickTransform>
#include <QQuickWindow>
#include <QTimer>
#include <cstdio>

class RefreshTestScene : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QQmlComponent *refreshComponent MEMBER refreshComponent)
    Q_PROPERTY(QQmlComponent *controlComponent MEMBER controlComponent)
    Q_PROPERTY(QQmlComponent *textComponent MEMBER textComponent)
    Q_PROPERTY(QString fontFamily MEMBER fontFamily)
    Q_PROPERTY(QColor panelPrimaryColor MEMBER panelPrimaryColor)
    Q_PROPERTY(QColor panelHighlightColor MEMBER panelHighlightColor)
public:
    QQmlComponent *refreshComponent = nullptr;
    QQmlComponent *controlComponent = nullptr;
    QQmlComponent *textComponent = nullptr;
    QString fontFamily;
    QColor panelPrimaryColor;
    QColor panelHighlightColor;
};

class RefreshTestTransform : public QQuickTransform
{
    Q_OBJECT
    Q_PROPERTY(QVariant matrix MEMBER matrix)
public:
    QVariant matrix;
    void applyTo(QMatrix4x4 *) const override {}
};

static QObject *viewData(QObject *root)
{
    const QList<QObject *> objects = root->findChildren<QObject *>();
    for (QObject *object : objects) {
        QObject *view = object->property("view").value<QObject *>();
        if (!view) continue;
        QQmlExpression expression(qmlContext(view), view, QStringLiteral("viewData"));
        const QVariant value = expression.evaluate();
        QObject *data = value.value<QObject *>();
        if (data && data->metaObject()->indexOfProperty("refreshing") >= 0)
            return data;
    }
    return nullptr;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 2) return 2;
    qmlRegisterType<RefreshTestScene>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneComposition");
    qmlRegisterType<RefreshTestTransform>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneMatrixTransform");
    QQmlEngine engine;
    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    QQuickItem *scene = qobject_cast<QQuickItem *>(component.create());
    if (!scene) {
        std::fprintf(stderr, "Scene creation failed: %s\n", qPrintable(component.errorString()));
        return 1;
    }
    QQuickWindow window;
    scene->setParentItem(window.contentItem());
    RefreshTestScene *composition = scene->findChild<RefreshTestScene *>();
    if (!composition || !composition->refreshComponent) {
        std::fprintf(stderr, "Refresh delegate not found\n");
        return 1;
    }
    QQuickItem *refresh = qobject_cast<QQuickItem *>(
        composition->refreshComponent->create(composition->refreshComponent->creationContext()));
    if (!refresh) {
        std::fprintf(stderr, "Refresh delegate creation failed: %s\n",
                     qPrintable(composition->refreshComponent->errorString()));
        return 1;
    }
    refresh->setParentItem(window.contentItem());
    QObject *data = viewData(refresh);
    if (!data) {
        std::fprintf(stderr, "Aurora refresh state not found\n");
        return 1;
    }
    QQmlExpression trigger(qmlContext(refresh), refresh,
                           QStringLiteral("Aurora.PullToRefresh.fireRefresh()"));
    auto start = [&]() {
        trigger.evaluate();
        return !trigger.hasError() && data->property("refreshing").toBool();
    };
    auto wait = [&]() {
        QEventLoop loop;
        QTimer::singleShot(30, &loop, SLOT(quit()));
        loop.exec();
    };
    if (!start()) {
        std::fprintf(stderr, "Native refresh did not start: %s\n",
                     qPrintable(trigger.error().toString()));
        return 1;
    }
    wait();
    if (data->property("refreshing").toBool()) {
        std::fprintf(stderr, "Unmatched native refresh remained active\n");
        return 1;
    }
    if (!start() || !refresh->setProperty("androidBusy", true)) return 1;
    wait();
    if (!data->property("refreshing").toBool()) {
        std::fprintf(stderr, "Pending completion stopped a real Android refresh\n");
        return 1;
    }
    refresh->setProperty("androidBusy", false);
    if (data->property("refreshing").toBool()) {
        std::fprintf(stderr, "Native refresh did not stop with Android\n");
        return 1;
    }
    refresh->setProperty("androidBusy", true);
    if (!data->property("refreshing").toBool()) {
        std::fprintf(stderr, "Android refresh did not start Aurora\n");
        return 1;
    }
    refresh->setProperty("androidBusy", false);
    if (data->property("refreshing").toBool()) return 1;
    if (!start()) return 1;
    wait();
    if (data->property("refreshing").toBool() || !start()) {
        std::fprintf(stderr, "Repeated unmatched refresh did not restart cleanly\n");
        return 1;
    }
    wait();
    if (data->property("refreshing").toBool()) return 1;
    if (!start() || !refresh->setProperty("androidBusy", true) ||
        !refresh->setProperty("androidBusy", false)) return 1;
    wait();
    if (data->property("refreshing").toBool()) {
        std::fprintf(stderr, "Rapid Android refresh left Aurora active\n");
        return 1;
    }
    refresh->setProperty("androidBusy", true);
    if (!data->property("refreshing").toBool()) {
        std::fprintf(stderr, "Android refresh after completion did not start Aurora\n");
        return 1;
    }
    refresh->setProperty("androidBusy", false);
    delete refresh;
    delete scene;
    std::puts("native_pull_refresh_test passed");
    return 0;
}

#include "native_pull_refresh_test.moc"
