#include "../preview_theme_icon.cpp"

#include <QElapsedTimer>
#include <QDir>
#include <QTemporaryDir>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

extern "C" void megler_set_theme_icon_source(void *, megler_theme_icon_read) {}
extern "C" void megler_set_theme_background(uint32_t) {}
extern "C" void megler_set_material_you_colors(const uint32_t *, const uint32_t *) {}

static void check(bool value, const char *message)
{
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static QByteArray uncached(const QString &path, const QColor &color)
{
    QImageReader reader(path);
    QImage image = reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&image);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(image.rect(), color);
    painter.end();
    QByteArray png;
    QBuffer buffer(&png);
    check(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG"), "encode baseline");
    return png;
}

int main()
{
    QTemporaryDir directory;
    check(directory.isValid(), "temporary directory");
    QString path = QDir(directory.path()).filePath(QStringLiteral("icon.png"));
    QImage image(48, 48, QImage::Format_ARGB32);
    image.fill(qRgba(255, 255, 255, 200));
    check(image.save(path, "PNG"), "write source");
    QColor color(40, 100, 220, 255), other(220, 100, 40, 255);
    QByteArray first = themeIconPng(path, color);
    QByteArray second = themeIconPng(path, color);
    check(!first.isEmpty() && first == uncached(path, color), "original image and color");
    check(first.constData() == second.constData(), "repeated read reuses encoded image");
    QByteArray recolored = themeIconPng(path, other);
    check(recolored == uncached(path, other) && recolored != first, "changed theme color");
    QByteArray resized = themeIconPng(path, color, 24, 32);
    QImage resizedImage;
    check(resizedImage.loadFromData(resized, "PNG") && resizedImage.size() == QSize(24, 32),
          "resource reference retains Android dimensions");
    check(themeIconPng(path, color) == first && themeIconPng(path, color, 24, 32) == resized,
          "resized and original icons have separate cache entries");
    QThread::msleep(10);
    image.fill(qRgba(255, 255, 255, 80));
    check(image.save(path, "PNG"), "replace source");
    QByteArray changed = themeIconPng(path, color);
    check(changed == uncached(path, color) && changed != first, "changed image at same path");
    check(QFile::remove(path) && themeIconPng(path, color).isEmpty(), "missing image is not cached");
    check(image.save(path, "PNG") && themeIconPng(path, color) == changed, "source restored");

    std::atomic<int> failures(0);
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i) {
        threads.emplace_back([&]() {
            for (int n = 0; n < 100; ++n)
                if (themeIconPng(path, color) != changed) ++failures;
        });
    }
    for (std::thread &thread : threads) thread.join();
    check(failures == 0, "concurrent reads");
    QElapsedTimer timer;
    const int count = 500;
    timer.start();
    for (int i = 0; i < count; ++i) check(!uncached(path, color).isEmpty(), "baseline read");
    qint64 baseline = timer.nsecsElapsed();
    timer.restart();
    for (int i = 0; i < count; ++i) check(!themeIconPng(path, color).isEmpty(), "cached read");
    qint64 cached = timer.nsecsElapsed();
    std::printf("icon encoding: %.1f -> %.1f us/read (%d reads)\n",
                double(baseline) / count / 1000, double(cached) / count / 1000, count);
    std::puts("preview_theme_icon_cache_test passed");
}
