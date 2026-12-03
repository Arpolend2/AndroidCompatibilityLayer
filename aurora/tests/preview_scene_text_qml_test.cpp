#include "../preview_scene_segment.h"

#include <QEventLoop>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <cstdio>

static PreviewSceneSegment *newSegment(QQuickWindow &window, const PreviewSceneCommand &command)
{
    PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
    segment->setSize(window.size());
    segment->setCommands(PreviewSceneFrame() << command);
    return segment;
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
    window.resize(200, 100);
    window.show();
    app.processEvents(QEventLoop::AllEvents);

    PreviewSceneCommand text;
    text.type = PreviewSceneCommand::Text;
    text.identity << 1;
    text.clip = QRectF(0, 0, 200, 100);
    text.text = QStringLiteral("Track title");
    text.textX = 25.25;
    text.baseline = 40.5;
    text.fontSize = 18;
    text.color = Qt::white;
    PreviewSceneSegment *segment = newSegment(window, text);
    QImage initial = window.grabWindow();
    int visible = 0;
    for (int y = 0; y < initial.height(); ++y)
        for (int x = 0; x < initial.width(); ++x)
            visible += initial.pixelColor(x, y) != QColor(Qt::black);
    if (!visible) {
        std::fprintf(stderr, "Initial text was not rendered\n");
        return 1;
    }

    for (int i = 0; i < 12; ++i) {
        text.textX = 45.25 + i;
        text.baseline = 36.5 + (i % 3);
        text.textScaleX = i % 2 ? 1.5 : 0;
        text.alignment = i % 3;
        if (i == 4)
            text.letterSpacing = 1.5;
        if (i == 8)
            text.color = Qt::yellow;
        segment->setCommands(PreviewSceneFrame() << text);
        const QImage updated = window.grabWindow();
        delete segment;
        segment = newSegment(window, text);
        const QImage fresh = window.grabWindow();
        if (updated.isNull() || updated != fresh) {
            std::fprintf(stderr, "Updated text differs from a fresh render at step %d\n", i);
            delete segment;
            return 1;
        }
    }
    delete segment;
    return 0;
}
