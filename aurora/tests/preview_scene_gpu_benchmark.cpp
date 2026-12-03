#include "../preview_scene_segment.h"
#include "../native_gpu_metrics.h"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QMutex>
#include <QMutexLocker>
#include <QOpenGLContext>
#include <QPainter>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QThread>
#include <cstdio>
#include <algorithm>

int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_UseOpenGLES);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);
    QGuiApplication app(argc, argv);
    QQuickWindow window;
    window.setColor(Qt::blue);
    window.resize(640, 360);
    PreviewSceneSegment *segment = new PreviewSceneSegment(window.contentItem());
    segment->setSize(window.size());
    QMutex metricsMutex;
    QVector<AuroraGpuFrameMetrics> frames;
    QObject::connect(&window, &QQuickWindow::beforeSynchronizing, &window,
                     []() { auroraGpuFrameBegin(); }, Qt::DirectConnection);
    QObject::connect(&window, &QQuickWindow::afterRendering, &window, [&]() {
        const AuroraGpuFrameMetrics frame = auroraGpuFrameEnd();
        QMutexLocker lock(&metricsMutex);
        frames.append(frame);
    }, Qt::DirectConnection);
    window.show();
    QElapsedTimer exposure;
    exposure.start();
    while (!window.isExposed() && exposure.elapsed() < 5000) {
        app.processEvents(QEventLoop::AllEvents, 50);
        QThread::msleep(10);
    }
    if (!window.isExposed())
        return 1;
    QImage icon(16, 16, QImage::Format_RGB32);
    icon.fill(Qt::red);
    QPainter painter(&icon);
    painter.fillRect(QRect(4, 4, 8, 8), Qt::green);
    painter.end();
    uint64_t draws = 0, states = 0, bytes = 0, maxDraws = 0;
    QVector<double> times;
    for (int frame = 0; frame < 100; ++frame) {
        PreviewSceneFrame commands;
        for (int row = 0; row < 12; ++row) {
            const qreal y = row * 28 + (frame % 3);
            PreviewSceneCommand background;
            background.type = PreviewSceneCommand::Rectangle;
            background.identity << 1 << quint64(row * 3);
            background.rect = QRectF(0, y, 620, 26);
            background.clip = QRectF(0, 0, 640, 360);
            background.color = QColor(32, 40, 48);
            commands.append(background);
            PreviewSceneCommand bitmap = background;
            bitmap.type = PreviewSceneCommand::Bitmap;
            bitmap.identity[1] += 1;
            bitmap.rect = QRectF(4, y + 2, 20, 20);
            bitmap.sourceRect = QRectF(4, 4, 8, 8);
            bitmap.image = icon;
            bitmap.bitmapId = 1;
            bitmap.bitmapVersion = 1;
            bitmap.smooth = true;
            commands.append(bitmap);
            PreviewSceneCommand text = background;
            text.type = PreviewSceneCommand::Text;
            text.identity[1] += 2;
            text.text = QStringLiteral("List item %1").arg(row);
            text.textX = 32;
            text.baseline = y + 19;
            text.fontSize = 16;
            text.color = Qt::white;
            commands.append(text);
        }
        QElapsedTimer timer;
        timer.start();
        segment->setCommands(commands);
        const QImage image = window.grabWindow();
        const double elapsed = double(timer.nsecsElapsed()) / 1e6;
        if (image.isNull() || image.pixelColor(14, 12 + frame % 3) != QColor(Qt::green) ||
            image.pixelColor(600, 12 + frame % 3) != QColor(32, 40, 48) ||
            image.pixelColor(635, 12) != QColor(Qt::blue)) {
            std::fprintf(stderr, "List frame atlas crop/background pixels are incorrect\n");
            return 1;
        }
        if (frame == 99 && argc == 2 && !image.save(QString::fromLocal8Bit(argv[1]))) {
            std::fprintf(stderr, "Could not save the comparison frame\n");
            return 1;
        }
        if (frame >= 10) {
            QMutexLocker lock(&metricsMutex);
            if (frames.isEmpty() || frames.last().calls == 0 || frames.last().draws == 0) {
                std::fprintf(stderr, "Native EGL GL-call instrumentation is unavailable\n");
                return 1;
            }
            const AuroraGpuFrameMetrics metrics = frames.last();
            draws += metrics.draws;
            states += metrics.stateCalls;
            bytes += metrics.uploadBytes;
            maxDraws = std::max(maxDraws, metrics.draws);
            times.append(elapsed);
        }
    }
    std::sort(times.begin(), times.end());
    std::printf("Landscape list: 36 commands, %d warm frames; draw/frame=%.2f max=%llu "
                "state_calls/frame=%.2f upload_bytes/frame=%.2f grab_p95_ms=%.3f\n",
                times.size(), double(draws) / times.size(), (unsigned long long)maxDraws,
                double(states) / times.size(), double(bytes) / times.size(),
                times.at((times.size() * 95 + 99) / 100 - 1));
    return 0;
}
