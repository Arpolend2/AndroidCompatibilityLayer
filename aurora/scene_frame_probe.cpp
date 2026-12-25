#include "scene_frame_probe.h"

#include <QDebug>
#include <QDir>
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTimer>
#include <atomic>
#include <memory>

namespace SceneFrameProbe {

double nonBlackShare(const QImage &image)
{
    if (image.isNull()) return 0;
    const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
    const int step = qMax(1, qMin(rgb.width(), rgb.height()) / 200);
    qint64 total = 0, lit = 0;
    for (int y = 0; y < rgb.height(); y += step) {
        const QRgb *line = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
        for (int x = 0; x < rgb.width(); x += step) {
            ++total;
            if (qRed(line[x]) > 24 || qGreen(line[x]) > 24 || qBlue(line[x]) > 24) ++lit;
        }
    }
    return total ? double(lit) / double(total) : 0;
}

static QImage readWindow(QQuickWindow *window)
{
    QOpenGLContext *context = QOpenGLContext::currentContext();
    if (!context) return QImage();
    QSize size = window->renderTargetSize();
    if (size.isEmpty()) size = window->size() * window->devicePixelRatio();
    if (size.width() <= 0 || size.height() <= 0 || size.width() > 8192 || size.height() > 8192)
        return QImage();
    QImage image(size, QImage::Format_RGBA8888);
    QOpenGLFunctions *gl = context->functions();
    GLint previous = 0;
    gl->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    gl->glBindFramebuffer(GL_FRAMEBUFFER, window->renderTargetId());
    gl->glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl->glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_UNSIGNED_BYTE, image.bits());
    const GLenum error = gl->glGetError();
    gl->glBindFramebuffer(GL_FRAMEBUFFER, GLuint(previous));
    if (error != GL_NO_ERROR) return QImage();
    return image.mirrored();
}

static void dumpItems(QQuickItem *item, int depth, int *budget)
{
    if (!item || *budget <= 0 || depth > 10) return;
    --*budget;
    const QRectF scene = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
    qInfo().noquote() << QStringLiteral("Native scene item: %1%2 %3 [%4,%5 %6x%7] vis=%8 op=%9 z=%10 clip=%11 content=%12 scale=%13")
        .arg(QString(depth * 2, QLatin1Char(' ')))
        .arg(QString::fromLatin1(item->metaObject()->className()))
        .arg(item->objectName().isEmpty() ? QStringLiteral("-") : item->objectName())
        .arg(qRound(scene.x())).arg(qRound(scene.y())).arg(qRound(scene.width())).arg(qRound(scene.height()))
        .arg(item->isVisible() ? 1 : 0).arg(item->opacity(), 0, 'f', 2).arg(item->z())
        .arg(item->clip() ? 1 : 0).arg(item->flags().testFlag(QQuickItem::ItemHasContents) ? 1 : 0)
        .arg(item->scale(), 0, 'f', 3);
    if (!item->isVisible()) return;
    const QList<QQuickItem *> children = item->childItems();
    if (children.size() > 12 && depth > 3) {
        qInfo().noquote() << QStringLiteral("Native scene item: %1... %2 children")
            .arg(QString((depth + 1) * 2, QLatin1Char(' '))).arg(children.size());
        return;
    }
    for (QQuickItem *child : children) dumpItems(child, depth + 1, budget);
}

void schedule(QQuickWindow *window, const QString &tag, int delayMs)
{
    if (!window) return;
    QPointer<QQuickWindow> target(window);
    QTimer::singleShot(delayMs, window, [target, tag]() {
        if (!target) return;
        auto connection = std::make_shared<QMetaObject::Connection>();
        auto done = std::make_shared<std::atomic<bool>>(false);
        QQuickWindow *window = target.data();
        int budget = 160;
        dumpItems(window->contentItem(), 0, &budget);
        *connection = QObject::connect(window, &QQuickWindow::afterRendering, window,
            [window, tag, connection, done]() {
                if (done->exchange(true)) return;
                QObject::disconnect(*connection);
                const QImage image = readWindow(window);
                const double share = nonBlackShare(image);
                QString path;
                if (!image.isNull()) {
                    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
                        + QStringLiteral("/diagnostic-frames");
                    if (QDir().mkpath(directory)) {
                        path = directory + QLatin1Char('/') + tag + QStringLiteral(".png");
                        if (!image.scaled(image.size() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                 .save(path, "PNG"))
                            path.clear();
                    }
                }
                qInfo().noquote() << QStringLiteral("Native scene composed frame probe: %1 %2x%3 non-black %4% saved %5")
                    .arg(tag).arg(image.width()).arg(image.height())
                    .arg(share * 100, 0, 'f', 1)
                    .arg(path.isEmpty() ? QStringLiteral("no") : path);
            }, Qt::DirectConnection);
        window->update();
    });
}

}
