#include "../preview_scene_composition.h"

#include <QElapsedTimer>
#include <QDir>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QThread>
#include <cstdio>

static void pump()
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 250) {
        QCoreApplication::processEvents();
        QThread::msleep(5);
    }
}

static void click(QQuickWindow &window, const QPointF &point)
{
    QMouseEvent press(QEvent::MouseButtonPress, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(&window, &release);
    pump();
}

int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_UseOpenGLES);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    if (argc != 2) {
        std::fprintf(stderr, "Usage: preview_scene_control_clip_test <qml-directory>\n");
        return 1;
    }
    qmlRegisterType<PreviewSceneClipMask>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneClipMask");
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const QUrl qmlDirectory = QUrl::fromLocalFile(QDir::cleanPath(QString::fromLocal8Bit(argv[1])));
    QByteArray qml = R"(
import QtQuick 2.0
import "QML_DIRECTORY" as Native
Item {
    property alias clipPath: region.clipPath
    property alias complexClip: region.complexClip
    property alias clipWidth: region.width
    property alias controlOpacity: visual.opacity
    property int clicks: 0
    Native.NativeSceneControlClip {
        id: region
        x: 10; y: 10; width: 60; height: 40
        complexClip: true
        Rectangle {
            id: visual
            objectName: "control"
            anchors.fill: parent
            color: "red"
            MouseArea { anchors.fill: parent; onClicked: clicks++ }
        }
    }
}
)";
    qml.replace("QML_DIRECTORY", qmlDirectory.toEncoded());
    component.setData(qml, qmlDirectory);
    QObject *object = component.create();
    if (!object) {
        qWarning() << component.errors();
        return 1;
    }
    QQuickItem *root = qobject_cast<QQuickItem *>(object);
    QQuickItem *control = object->findChild<QQuickItem *>("control");
    if (!root || !control) return 2;
    QPainterPath full;
    full.addRect(QRectF(0, 0, 60, 40));
    QPainterPath hole;
    hole.addRect(QRectF(20, 5, 15, 10));
    root->setProperty("clipPath", QVariant::fromValue(full.subtracted(hole)));

    QQuickWindow window;
    window.setColor(Qt::blue);
    window.resize(96, 64);
    root->setParentItem(window.contentItem());
    root->setSize(QSizeF(96, 64));
    window.show();
    pump();
    const QImage image = window.grabWindow();
    const QColor outside = image.pixelColor(15, 15);
    const QColor inside = image.pixelColor(35, 18);
    if (outside.red() < 220 || outside.blue() > 20 || inside.blue() < 220 || inside.red() > 20) {
        std::fprintf(stderr, "bad pixels outside=%s inside=%s\n",
                     qPrintable(outside.name()), qPrintable(inside.name()));
        return 3;
    }
    click(window, QPointF(35, 18));
    if (root->property("clicks").toInt() != 0) {
        std::fprintf(stderr, "hole accepted mouse input\n");
        return 4;
    }
    click(window, QPointF(15, 15));
    if (root->property("clicks").toInt() != 1) {
        std::fprintf(stderr, "visible control did not accept mouse input\n");
        return 5;
    }
    QPainterPath secondHole;
    secondHole.addRect(QRectF(3, 20, 10, 10));
    root->setProperty("clipPath", QVariant::fromValue(full.subtracted(secondHole)));
    pump();
    QImage updated = window.grabWindow();
    if (updated.pixelColor(35, 18).red() < 220 || updated.pixelColor(15, 35).blue() < 220) {
        std::fprintf(stderr, "updated mask did not change pixels\n");
        return 6;
    }
    click(window, QPointF(15, 35));
    if (root->property("clicks").toInt() != 1) {
        std::fprintf(stderr, "updated hole accepted mouse input\n");
        return 7;
    }
    root->setProperty("clipWidth", 70);
    root->setProperty("controlOpacity", 0.5);
    full = QPainterPath();
    full.addRect(QRectF(0, 0, 70, 40));
    root->setProperty("clipPath", QVariant::fromValue(full.subtracted(secondHole)));
    pump();
    updated = window.grabWindow();
    const QColor blended = updated.pixelColor(75, 15);
    if (blended.red() < 110 || blended.red() > 145 ||
        blended.blue() < 110 || blended.blue() > 145) {
        std::fprintf(stderr, "resized or translucent control is incorrect: %s\n", qPrintable(blended.name()));
        return 8;
    }
    root->setProperty("complexClip", false);
    root->setProperty("clipPath", QVariant::fromValue(QPainterPath()));
    pump();
    if (object->findChild<QQuickItem *>("control") != control ||
        window.grabWindow().pixelColor(15, 35).red() < 110) return 9;
    root->setProperty("clipPath", QVariant::fromValue(full.subtracted(secondHole)));
    root->setProperty("complexClip", true);
    pump();
    if (object->findChild<QQuickItem *>("control") != control ||
        window.grabWindow().pixelColor(15, 35).blue() < 220) return 10;
    delete root;
    return 0;
}
