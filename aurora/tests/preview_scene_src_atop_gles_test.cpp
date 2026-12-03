#include "../preview_scene_segment.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QOpenGLContext>
#include <QPainter>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QThread>
#include <cstdio>

int main(int argc, char **argv)
{
    if (argc != 2) {
        std::fprintf(stderr, "Expected the SRC_ATOP bitmap fixture\n");
        return 1;
    }
    QCoreApplication::setAttribute(Qt::AA_UseOpenGLES);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    const QImage fixture(QString::fromLocal8Bit(argv[1]));
    if (fixture.size() != QSize(3, 1)) {
        std::fprintf(stderr, "Invalid SRC_ATOP bitmap fixture\n");
        return 1;
    }

    QQuickWindow window;
    window.setColor(Qt::blue);
    window.resize(64, 32);
    PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
    segment->setSize(QSizeF(64, 32));
    PreviewSceneCommand bitmap;
    bitmap.type = PreviewSceneCommand::Bitmap;
    bitmap.identity << 1;
    bitmap.image = fixture;
    bitmap.rect = QRectF(0, 0, 48, 16);
    bitmap.sourceRect = QRectF(0, 0, 3, 1);
    bitmap.clip = QRectF(8, 0, 32, 16);
    QPainterPath outer;
    outer.addRect(bitmap.clip);
    QPainterPath hole;
    hole.addRect(QRectF(28, 4, 4, 8));
    bitmap.clipPath = outer.subtracted(hole);
    bitmap.matrix.translate(4, 4);
    bitmap.opacity = 0.5;
    PreviewSceneCommand cover;
    cover.type = PreviewSceneCommand::Rectangle;
    cover.identity << 2;
    cover.color = Qt::white;
    cover.rect = QRectF(20, 4, 4, 16);
    cover.clip = QRectF(0, 0, 64, 32);
    segment->setCommands(PreviewSceneFrame() << bitmap << cover);
    window.show();
    QElapsedTimer exposure;
    exposure.start();
    while (!window.isExposed() && exposure.elapsed() < 5000) {
        app.processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(10);
    }
    if (!window.isExposed()) {
        std::fprintf(stderr, "GLES window was not exposed\n");
        return 1;
    }

    QImage expected(64, 32, QImage::Format_ARGB32_Premultiplied);
    expected.fill(Qt::blue);
    QPainter painter(&expected);
    painter.translate(4, 4);
    painter.setClipPath(bitmap.clipPath);
    painter.setOpacity(bitmap.opacity);
    painter.drawImage(bitmap.rect, fixture, bitmap.sourceRect);
    painter.setClipping(false);
    painter.resetTransform();
    painter.setOpacity(1);
    painter.fillRect(cover.rect, Qt::white);
    painter.end();

    QElapsedTimer timer;
    timer.start();
    QImage actual;
    while (timer.elapsed() < 5000) {
        app.processEvents(QEventLoop::AllEvents, 50);
        actual = window.grabWindow();
        if (!actual.isNull() && actual.pixelColor(20, 8) == QColor(Qt::white))
            break;
        QThread::msleep(10);
    }
    QOpenGLContext *context = window.openglContext();
    if (!context || !context->isOpenGLES() || actual.size() != expected.size()) {
        std::fprintf(stderr, "No GLES scene graph frame\n");
        return 1;
    }
    std::printf("Host scene graph OpenGL ES %d.%d\n", context->format().majorVersion(),
                context->format().minorVersion());
    int maxError = 0;
    for (const QPoint point : {QPoint(5, 8), QPoint(14, 8), QPoint(21, 8),
                               QPoint(30, 8), QPoint(34, 10), QPoint(42, 8), QPoint(48, 8)}) {
        const QColor a = actual.pixelColor(point);
        const QColor e = expected.pixelColor(point);
        maxError = qMax(maxError, qMax(qMax(qAbs(a.red() - e.red()), qAbs(a.green() - e.green())),
                                       qMax(qAbs(a.blue() - e.blue()), qAbs(a.alpha() - e.alpha()))));
        if (qAbs(a.red() - e.red()) > 4 || qAbs(a.green() - e.green()) > 4 ||
            qAbs(a.blue() - e.blue()) > 4 || qAbs(a.alpha() - e.alpha()) > 4) {
            std::fprintf(stderr, "SRC_ATOP frame pixel (%d,%d): actual=%s expected=%s\n",
                         point.x(), point.y(), qPrintable(a.name(QColor::HexArgb)),
                         qPrintable(e.name(QColor::HexArgb)));
            return 1;
        }
    }
    std::printf("Seven composition sample pixels: maximum channel error %d/255\n", maxError);
    return 0;
}
