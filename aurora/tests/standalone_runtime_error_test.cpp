#include <QGuiApplication>
#include <QEventLoop>
#include <QDir>
#include <QFile>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

class MockDiagnosticLog : public QObject
{
    Q_OBJECT
public:
    Q_INVOKABLE QString overlayText() const { return QString(); }
};

class MockOrientation : public QObject
{
    Q_OBJECT
    Q_ENUMS(Value)
public:
    enum Value {
        Portrait = 1,
        Landscape = 2,
        PortraitInverted = 4,
        LandscapeInverted = 8,
        All = 15
    };
};

static bool installSilicaFixture(const QString &root)
{
    const QString path = root + QStringLiteral("/Sailfish/Silica");
    if (!QDir().mkpath(path)) return false;
    const struct { const char *name; const char *data; } files[] = {
        {"qmldir", "module Sailfish.Silica\nsingleton Theme 1.0 Theme.qml\n"
                   "ApplicationWindow 1.0 ApplicationWindow.qml\n"
                   "Page 1.0 Page.qml\nSilicaFlickable 1.0 SilicaFlickable.qml\n"
                   "VerticalScrollDecorator 1.0 VerticalScrollDecorator.qml\n"
                   "Label 1.0 Label.qml\nButton 1.0 Button.qml\n"},
        {"Theme.qml", "pragma Singleton\nimport QtQuick 2.0\nQtObject { "
                      "property real horizontalPageMargin: 20; property real paddingLarge: 20; "
                      "property real paddingMedium: 12; property real paddingSmall: 8; "
                      "property real fontSizeExtraSmall: 12; property color errorColor: 'red'; "
                      "function rgba(c, a) { return c } function dp(v) { return v } }\n"},
        {"ApplicationWindow.qml", "import QtQuick 2.0\nItem { property int allowedOrientations; "
                                  "property int defaultAllowedOrientations: 15; "
                                  "property Component initialPage; Loader { anchors.fill: parent; "
                                  "sourceComponent: parent.initialPage } }\n"},
        {"Page.qml", "import QtQuick 2.0\nItem { property int allowedOrientations }\n"},
        {"SilicaFlickable.qml", "import QtQuick 2.0\nFlickable {}\n"},
        {"VerticalScrollDecorator.qml", "import QtQuick 2.0\nItem {}\n"},
        {"Label.qml", "import QtQuick 2.0\nText {}\n"},
        {"Button.qml", "import QtQuick 2.0\nItem { property string text; signal clicked(); "
                       "width: 120; height: 48 }\n"}
    };
    for (const auto &entry : files) {
        QFile file(path + QLatin1Char('/') + QString::fromLatin1(entry.name));
        if (!file.open(QIODevice::WriteOnly) || file.write(entry.data) < 0) return false;
    }
    const QString configurationPath = root + QStringLiteral("/Nemo/Configuration");
    if (!QDir().mkpath(configurationPath)) return false;
    QFile configurationModule(configurationPath + QStringLiteral("/qmldir"));
    QFile configurationType(configurationPath + QStringLiteral("/ConfigurationValue.qml"));
    if (!configurationModule.open(QIODevice::WriteOnly) ||
        configurationModule.write("module Nemo.Configuration\nConfigurationValue 1.0 ConfigurationValue.qml\n") < 0 ||
        !configurationType.open(QIODevice::WriteOnly) ||
        configurationType.write("import QtQuick 2.0\nQtObject { property string key; "
                                "property var defaultValue; readonly property var value: defaultValue }\n") < 0)
        return false;
    return true;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    if (argc != 2) return 1;
    QTemporaryDir fixture;
    if (!fixture.isValid() || !installSilicaFixture(fixture.path())) return 1;
    qmlRegisterUncreatableType<MockOrientation>("Sailfish.Silica", 1, 0, "Orientation",
                                                QStringLiteral("enum only"));
    MockDiagnosticLog log;
    QQuickView view;
    view.engine()->addImportPath(fixture.path());
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.rootContext()->setContextProperty(QStringLiteral("runtimeIncompatible"), true);
    view.rootContext()->setContextProperty(QStringLiteral("diagnosticLog"), &log);
    view.rootContext()->setContextProperty(QStringLiteral("nativeRuntimeDiagnostic"),
                                           QStringLiteral("Native runtime unavailable"));
    view.setSource(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    if (view.status() != QQuickView::Ready) {
        for (const QQmlError &error : view.errors())
            std::fprintf(stderr, "%s\n", qPrintable(error.toString()));
        return 2;
    }
    QQuickItem *runtimeErrorPage = view.rootObject()->findChild<QQuickItem *>(
        QStringLiteral("runtimeErrorPage"));
    if (!runtimeErrorPage ||
        view.rootObject()->property("allowedOrientations").toInt() != MockOrientation::All ||
        runtimeErrorPage->property("allowedOrientations").toInt() != MockOrientation::All) {
        std::fprintf(stderr, "Runtime error window did not follow Aurora's dynamic orientation policy\n");
        return 4;
    }
    view.rootObject()->setProperty("systemOrientationLock", QStringLiteral("landscape"));
    QCoreApplication::processEvents();
    if (view.rootObject()->property("allowedOrientations").toInt() != MockOrientation::Landscape ||
        runtimeErrorPage->property("allowedOrientations").toInt() != MockOrientation::Landscape) {
        std::fprintf(stderr, "Runtime error window ignored Aurora's landscape orientation lock\n");
        return 5;
    }
    view.rootObject()->setProperty("systemOrientationLock", QStringLiteral("dynamic"));
    QCoreApplication::processEvents();
    for (bool incompatible : {true, false}) {
        view.rootContext()->setContextProperty(QStringLiteral("runtimeIncompatible"), incompatible);
        for (const QSize size : {QSize(540, 960), QSize(960, 540), QSize(540, 80)}) {
            view.resize(size);
            view.rootObject()->setWidth(size.width());
            view.rootObject()->setHeight(size.height());
            QEventLoop loop;
            QTimer::singleShot(300, &loop, &QEventLoop::quit);
            loop.exec();
            QQuickItem *flick = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("runtimeErrorFlickable"));
            QQuickItem *content = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("runtimeErrorContent"));
            QQuickItem *button = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("runtimeErrorClose"));
            if (!flick || !content || !button || content->width() <= 0 ||
                content->x() < 0 || content->x() + content->width() > flick->width() ||
                content->y() < 0 ||
                (size.height() == 80 && flick->property("contentHeight").toReal() <= flick->height()) ||
                content->y() + button->y() + button->height() > flick->property("contentHeight").toReal()) {
                std::fprintf(stderr, "Runtime error page is not reachable at %dx%d\n", size.width(), size.height());
                if (flick && content && button)
                    std::fprintf(stderr, "flick %.1fx%.1f, content x/y/w/h %.1f/%.1f/%.1f/%.1f, button y/h %.1f/%.1f, extent %.1f\n",
                                 flick->width(), flick->height(), content->x(), content->y(), content->width(),
                                 content->height(), button->y(), button->height(), flick->property("contentHeight").toReal());
                return 3;
            }
        }
    }
    return 0;
}

#include "standalone_runtime_error_test.moc"
