#include "../preview_scene_path_item.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QThread>
#include <cmath>
#include <cstdio>

class GradientItem : public QQuickItem
{
public:
    explicit GradientItem(QQuickItem *parent) : QQuickItem(parent)
    {
        setFlag(ItemHasContents, true);
        m_data.color = Qt::white;
        m_data.linearGradient.enabled = true;
        m_data.linearGradient.equation = QVector3D(1.0f / 64.0f, 0, 0);
        m_data.linearGradient.first = QColor(255, 0, 0, 128);
        m_data.linearGradient.last = QColor(0, 0, 255, 255);
        m_data.linearGradient.paintAlpha = 0.5;
    }

    void changeColors()
    {
        m_data.linearGradient.first = QColor(0, 255, 0, 255);
        m_data.linearGradient.last = QColor(0, 255, 0, 255);
        update();
    }

    void setTile(int tile)
    {
        m_data.linearGradient.first = QColor(255, 0, 0);
        m_data.linearGradient.last = QColor(0, 0, 255);
        m_data.linearGradient.paintAlpha = 1;
        m_data.linearGradient.equation = QVector3D(1.0f / 16.0f, 0, -1.0f);
        m_data.linearGradient.tile = tile;
        update();
    }

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override
    {
        QPainterPath path;
        if (!oldNode)
            path.addRect(QRectF(0, 0, 64, 64));
        return previewSceneUpdatePainterPathNode(oldNode, path, m_data, !oldNode);
    }

private:
    PreviewScenePathData m_data;
};

static bool near(int actual, int expected)
{
    return std::abs(actual - expected) <= 5;
}

int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_UseOpenGLES);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    QQuickWindow window;
    window.setColor(Qt::black);
    window.resize(80, 80);
    QQuickItem clip(window.contentItem());
    clip.setPosition(QPointF(8, 8));
    clip.setSize(QSizeF(48, 48));
    clip.setClip(true);
    clip.setOpacity(0.8);
    GradientItem item(&clip);
    item.setSize(QSizeF(64, 64));
    window.show();

    QElapsedTimer timer;
    timer.start();
    QImage frame;
    while (timer.elapsed() < 5000) {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull() && frame.pixelColor(20, 20).red() > 0)
            break;
        QThread::msleep(10);
    }
    if (frame.size() != QSize(80, 80) || frame.pixelColor(4, 20) != QColor(Qt::black) ||
        frame.pixelColor(60, 20) != QColor(Qt::black)) {
        std::fprintf(stderr, "Gradient was not rendered or parent clipping failed\n");
        return 1;
    }
    for (int x : {12, 24, 40, 54}) {
        const qreal t = (x + 0.5 - 8) / 64.0;
        const qreal alpha = (128.0 / 255.0 * (1 - t) + t) * 0.5 * 0.8;
        const QColor pixel = frame.pixelColor(x, 20);
        if (!near(pixel.red(), qRound(255 * (1 - t) * alpha)) ||
            !near(pixel.green(), 0) || !near(pixel.blue(), qRound(255 * t * alpha))) {
            std::fprintf(stderr, "Gradient pixel %d incorrect: %s\n", x,
                         qPrintable(pixel.name(QColor::HexArgb)));
            return 1;
        }
    }
    item.changeColors();
    timer.restart();
    while (timer.elapsed() < 5000) {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull() && frame.pixelColor(20, 20).green() > 80)
            break;
        QThread::msleep(10);
    }
    const QColor updated = frame.pixelColor(20, 20);
    if (!near(updated.red(), 0) || !near(updated.green(), 102) || !near(updated.blue(), 0)) {
        std::fprintf(stderr, "Gradient material update incorrect: %s\n",
                     qPrintable(updated.name(QColor::HexArgb)));
        return 1;
    }
    for (int tile : {1, 2}) {
        item.setTile(tile);
        timer.restart();
        while (timer.elapsed() < 5000) {
            app.processEvents(QEventLoop::AllEvents, 50);
            frame = window.grabWindow();
            const qreal position = (12.5 - 8) / 16.0 - 1;
            const qreal t = tile == 1 ? position - std::floor(position) :
                            1 - std::abs((position - 2 * std::floor(position / 2)) - 1);
            if (!frame.isNull() && near(frame.pixelColor(12, 20).blue(), qRound(255 * t * 0.8)))
                break;
            QThread::msleep(10);
        }
        for (int x : {12, 24, 40, 54}) {
            const qreal position = (x + 0.5 - 8) / 16.0 - 1;
            const qreal t = tile == 1 ? position - std::floor(position) :
                            1 - std::abs((position - 2 * std::floor(position / 2)) - 1);
            const QColor pixel = frame.pixelColor(x, 20);
            if (!near(pixel.red(), qRound(255 * (1 - t) * 0.8)) ||
                !near(pixel.green(), 0) || !near(pixel.blue(), qRound(255 * t * 0.8))) {
                std::fprintf(stderr, "Tiled gradient %d pixel %d incorrect: %s\n",
                             tile, x, qPrintable(pixel.name(QColor::HexArgb)));
                return 1;
            }
        }
    }
    return 0;
}
