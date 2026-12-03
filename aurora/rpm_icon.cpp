#include "rpm_icon.h"

#include <QBuffer>
#include <QColor>
#include <QCoreApplication>
#include <QPainter>
#include <QRadialGradient>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <vector>

static double relativeLuminance(QRgb pixel)
{
    static const std::array<double, 256> linear = [] {
        std::array<double, 256> values;
        for (int i = 0; i < 256; ++i) {
            const double c = i / 255.0;
            values[i] = c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
        }
        return values;
    }();
    return 0.2126 * linear[qRed(pixel)] + 0.7152 * linear[qGreen(pixel)] +
           0.0722 * linear[qBlue(pixel)];
}

namespace {

bool sampleEdgeBackground(const QImage &image, QColor *background)
{
    constexpr int hueBucketCount = 12;
    constexpr double degreesToRadians = 3.14159265358979323846 / 180.0;
    double weights[hueBucketCount] = {};
    double hueCosines[hueBucketCount] = {};
    double hueSines[hueBucketCount] = {};
    double saturationSums[hueBucketCount] = {};
    double valueSums[hueBucketCount] = {};
    double visibleEdgeWeight = 0;
    int edgePixels = 0;
    if (image.isNull() || !background) return false;
    const int horizontalInset = qMax(1, image.width() / 5);
    const int verticalInset = qMax(1, image.height() / 5);

    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (x >= horizontalInset && x < image.width() - horizontalInset &&
                y >= verticalInset && y < image.height() - verticalInset)
                continue;
            ++edgePixels;
            const QRgb pixel = line[x];
            const int alpha = qAlpha(pixel);
            if (alpha < 128) continue;
            visibleEdgeWeight += alpha;

            const QColor color = QColor::fromRgb(pixel);
            const int saturation = color.hsvSaturation();
            const int hue = color.hsvHue();
            if (hue < 0 || saturation < 24) continue;

            const int bucket = ((hue + 15) % 360) / 30;
            const double weight = alpha;
            const double angle = hue * degreesToRadians;
            weights[bucket] += weight;
            hueCosines[bucket] += std::cos(angle) * weight;
            hueSines[bucket] += std::sin(angle) * weight;
            saturationSums[bucket] += saturation * weight;
            valueSums[bucket] += color.value() * weight;
        }
    }

    const double minimumVisibleWeight = double(edgePixels) * 255.0 * 0.2;
    if (visibleEdgeWeight < minimumVisibleWeight) return false;

    int dominantBucket = 0;
    for (int bucket = 1; bucket < hueBucketCount; ++bucket)
        if (weights[bucket] > weights[dominantBucket]) dominantBucket = bucket;
    const double dominantWeight = weights[dominantBucket];
    if (dominantWeight < visibleEdgeWeight * 0.2) return false;

    double hue = std::atan2(hueSines[dominantBucket], hueCosines[dominantBucket]) /
                 degreesToRadians;
    if (hue < 0) hue += 360.0;
    *background = QColor::fromHsv(qBound(0, qRound(hue), 359),
                                  qBound(0, qRound(saturationSums[dominantBucket] / dominantWeight), 255),
                                  qBound(0, qRound(valueSums[dominantBucket] / dominantWeight), 255));
    return true;
}

bool sampleSingleArtworkColor(const QImage &image, QColor *color)
{
    constexpr int hueBucketCount = 12;
    constexpr double degreesToRadians = 3.14159265358979323846 / 180.0;
    double weights[hueBucketCount] = {};
    double hueCosines[hueBucketCount] = {};
    double hueSines[hueBucketCount] = {};
    double saturationSums[hueBucketCount] = {};
    double valueSums[hueBucketCount] = {};
    double chromaticWeight = 0;
    if (image.isNull() || !color) return false;

    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            const int alpha = qAlpha(pixel);
            if (alpha < 128) continue;
            const QColor current = QColor::fromRgb(pixel);
            const int hue = current.hsvHue();
            const int saturation = current.hsvSaturation();
            if (hue < 0 || saturation < 24) continue;

            const int bucket = ((hue + 15) % 360) / 30;
            const double weight = alpha;
            const double angle = hue * degreesToRadians;
            chromaticWeight += weight;
            weights[bucket] += weight;
            hueCosines[bucket] += std::cos(angle) * weight;
            hueSines[bucket] += std::sin(angle) * weight;
            saturationSums[bucket] += saturation * weight;
            valueSums[bucket] += current.value() * weight;
        }
    }

    int dominantBucket = 0;
    for (int bucket = 1; bucket < hueBucketCount; ++bucket)
        if (weights[bucket] > weights[dominantBucket]) dominantBucket = bucket;
    const double dominantWeight = weights[dominantBucket];
    if (!chromaticWeight || dominantWeight < chromaticWeight * 0.8) return false;

    double hue = std::atan2(hueSines[dominantBucket], hueCosines[dominantBucket]) /
                 degreesToRadians;
    if (hue < 0) hue += 360.0;
    *color = QColor::fromHsv(qBound(0, qRound(hue), 359),
                             qBound(0, qRound(saturationSums[dominantBucket] / dominantWeight), 255),
                             qBound(0, qRound(valueSums[dominantBucket] / dominantWeight), 255));
    return true;
}

bool hasVariedPalette(const QImage &image)
{
    int counts[12] = {};
    int total = 0;
    const int stepX = qMax(1, image.width() / 64), stepY = qMax(1, image.height() / 64);
    for (int y = 0; y < image.height(); y += stepY) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); x += stepX) {
            if (qAlpha(line[x]) < 128) continue;
            const QColor color = QColor::fromRgb(line[x]);
            if (color.hsvSaturation() < 48 || color.hsvHue() < 0) continue;
            ++counts[((color.hsvHue() + 15) % 360) / 30];
            ++total;
        }
    }
    for (int a = 0; a < 12; ++a)
        for (int b = a + 1; b < 12; ++b)
            for (int c = b + 1; c < 12; ++c)
                if (total && counts[a] * 100 >= total * 8 && counts[b] * 100 >= total * 8 &&
                    counts[c] * 100 >= total * 8 && b - a >= 2 && c - b >= 2 &&
                    12 - (c - a) >= 2) return true;
    return false;
}

QColor readableBackground(const QColor &color)
{
    const double luminance = 0.2126 * color.red() + 0.7152 * color.green() + 0.0722 * color.blue();
    if (luminance <= 135.0) return color;
    const double scale = 135.0 / luminance;
    return QColor(qRound(color.red() * scale), qRound(color.green() * scale), qRound(color.blue() * scale));
}

QImage solidBackground(const QColor &original, int size)
{
    const QColor accent = readableBackground(original);
    QImage background(size, size, QImage::Format_ARGB32_Premultiplied);
    if (background.isNull()) return background;
    const int hue = accent.hsvHue() < 0 ? 210 : accent.hsvHue();
    const int saturation = accent.hsvSaturation();
    const int value = accent.value();
    const QColor light = QColor::fromHsv(hue, saturation, qMin(255, qRound(value * 1.08)));
    const QColor dark = QColor::fromHsv(hue, saturation, qMax(0, qRound(value * 0.92)));
    QPainter painter(&background);
    QRadialGradient gradient(QPointF(size * 0.2, size * 0.2), size * 1.15);
    gradient.setColorAt(0, light);
    gradient.setColorAt(1, dark);
    painter.fillRect(background.rect(), gradient);
    return background;
}

QImage paletteBackground(const QImage &image, int size, bool smooth = false)
{
    constexpr int gridSize = 32;
    constexpr int cellCount = gridSize * gridSize;
    constexpr int neighborCount = 8;
    double redSums[cellCount] = {};
    double greenSums[cellCount] = {};
    double blueSums[cellCount] = {};
    double weights[cellCount] = {};

    for (int y = 0; y < image.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        const int gridY = qMin(gridSize - 1, y * gridSize / image.height());
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = line[x];
            const int alpha = qAlpha(pixel);
            if (alpha < 128) continue;
            const int red = qRed(pixel), green = qGreen(pixel), blue = qBlue(pixel);
            if (qMax(red, qMax(green, blue)) - qMin(red, qMin(green, blue)) < 24) continue;
            const int gridX = qMin(gridSize - 1, x * gridSize / image.width());
            const int index = gridY * gridSize + gridX;
            weights[index] += alpha;
            redSums[index] += red * alpha;
            greenSums[index] += green * alpha;
            blueSums[index] += blue * alpha;
        }
    }

    std::vector<int> populated;
    populated.reserve(cellCount);
    for (int i = 0; i < cellCount; ++i)
        if (weights[i] > 0) populated.push_back(i);

    QImage palette(gridSize, gridSize, QImage::Format_ARGB32);
    if (populated.empty()) return solidBackground(QColor(44, 104, 170), size);

    for (int i = 0; i < cellCount; ++i) {
        double red = 0, green = 0, blue = 0, totalWeight = 0;
        if (weights[i] > 0) {
            red = redSums[i] / weights[i];
            green = greenSums[i] / weights[i];
            blue = blueSums[i] / weights[i];
            totalWeight = 1;
        } else {
            const int x = i % gridSize, y = i / gridSize;
            int nearestIndices[neighborCount];
            int nearestDistances[neighborCount];
            for (int neighbor = 0; neighbor < neighborCount; ++neighbor) {
                nearestIndices[neighbor] = -1;
                nearestDistances[neighbor] = std::numeric_limits<int>::max();
            }
            for (int candidate : populated) {
                const int dx = x - candidate % gridSize;
                const int dy = y - candidate / gridSize;
                const int distance = dx * dx + dy * dy;
                for (int neighbor = 0; neighbor < neighborCount; ++neighbor) {
                    if (distance >= nearestDistances[neighbor]) continue;
                    for (int move = neighborCount - 1; move > neighbor; --move) {
                        nearestIndices[move] = nearestIndices[move - 1];
                        nearestDistances[move] = nearestDistances[move - 1];
                    }
                    nearestIndices[neighbor] = candidate;
                    nearestDistances[neighbor] = distance;
                    break;
                }
            }
            for (int neighbor = 0; neighbor < neighborCount; ++neighbor) {
                const int sourceIndex = nearestIndices[neighbor];
                if (sourceIndex < 0) continue;
                const double weight = 1.0 / (nearestDistances[neighbor] + 1.0);
                red += redSums[sourceIndex] / weights[sourceIndex] * weight;
                green += greenSums[sourceIndex] / weights[sourceIndex] * weight;
                blue += blueSums[sourceIndex] / weights[sourceIndex] * weight;
                totalWeight += weight;
            }
        }
        palette.setPixelColor(i % gridSize, i / gridSize,
                              readableBackground(QColor(qRound(red / totalWeight),
                                                        qRound(green / totalWeight),
                                                        qRound(blue / totalWeight))));
    }

    if (smooth) {
        for (int pass = 0; pass < 3; ++pass) {
            for (int axis = 0; axis < 2; ++axis) {
                QImage next(gridSize, gridSize, QImage::Format_ARGB32);
                for (int y = 0; y < gridSize; ++y) {
                    QRgb *line = reinterpret_cast<QRgb *>(next.scanLine(y));
                    for (int x = 0; x < gridSize; ++x) {
                        int red = 0, green = 0, blue = 0;
                        for (int delta = -4; delta <= 4; ++delta) {
                            const int xx = axis == 0 ? qBound(0, x + delta, 31) : x;
                            const int yy = axis == 1 ? qBound(0, y + delta, 31) : y;
                            const QRgb pixel = palette.pixel(xx, yy);
                            red += qRed(pixel); green += qGreen(pixel); blue += qBlue(pixel);
                        }
                        line[x] = qRgb(qRound(red / 9.0), qRound(green / 9.0), qRound(blue / 9.0));
                    }
                }
                palette = next;
            }
        }
    }

    QImage background = palette.scaled(size, size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                .convertToFormat(QImage::Format_ARGB32);
    if (background.isNull()) return background;
    for (int y = 0; y < size; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(background.scanLine(y));
        const double vertical = size > 1 ? double(y) / (size - 1) : 0;
        for (int x = 0; x < size; ++x) {
            const double horizontal = size > 1 ? double(x) / (size - 1) : 0;
            const double brightness = 1.08 - 0.16 * (horizontal + vertical) * 0.5;
            const QColor color = QColor::fromRgb(line[x]);
            line[x] = QColor::fromHsv(color.hsvHue() < 0 ? 210 : color.hsvHue(),
                                      color.hsvSaturation(),
                                      qBound(0, qRound(color.value() * brightness), 255)).rgba();
        }
    }
    return background.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

void clearCircularInteriorHighlights(QImage *image)
{
    const int width = image->width(), height = image->height();
    std::vector<unsigned char> visited(size_t(width) * size_t(height), 0);
    const int minimumArea = qMax(16, width * height / 100);

    for (int y = 0; y < height; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image->constScanLine(y));
        for (int x = 0; x < width; ++x) {
            const int start = y * width + x;
            const QColor pixelColor = QColor::fromRgb(line[x]);
            if (visited[size_t(start)] || qAlpha(line[x]) < 128 ||
                pixelColor.value() < 230 || pixelColor.hsvSaturation() > 20)
                continue;

            std::vector<int> component;
            component.push_back(start);
            visited[size_t(start)] = 1;
            int left = x, right = x, top = y, bottom = y;
            bool touchesEdge = false;
            for (size_t i = 0; i < component.size(); ++i) {
                const int index = component[i];
                const int px = index % width, py = index / width;
                left = qMin(left, px); right = qMax(right, px);
                top = qMin(top, py); bottom = qMax(bottom, py);
                touchesEdge |= px == 0 || py == 0 || px == width - 1 || py == height - 1;
                const int neighbors[] = {index - 1, index + 1, index - width, index + width};
                for (int neighbor : neighbors) {
                    if (neighbor < 0 || neighbor >= width * height) continue;
                    const int nx = neighbor % width, ny = neighbor / width;
                    if (qAbs(nx - px) + qAbs(ny - py) != 1 || visited[size_t(neighbor)]) continue;
                    const QRgb adjacent = image->pixel(nx, ny);
                    const QColor adjacentColor = QColor::fromRgb(adjacent);
                    if (qAlpha(adjacent) < 128 || adjacentColor.value() < 230 ||
                        adjacentColor.hsvSaturation() > 20)
                        continue;
                    visited[size_t(neighbor)] = 1;
                    component.push_back(neighbor);
                }
            }

            const int boundsWidth = right - left + 1;
            const int boundsHeight = bottom - top + 1;
            const int boundsArea = boundsWidth * boundsHeight;
            const bool roughlyCircular =
                qMax(boundsWidth, boundsHeight) * 10 <= qMin(boundsWidth, boundsHeight) * 14;
            if (!touchesEdge && int(component.size()) >= minimumArea &&
                int(component.size()) * 100 >= boundsArea * 68 && roughlyCircular) {
                for (int index : component)
                    image->setPixel(index % width, index / width, 0);
            }
        }
    }
}

QImage removeWhiteElements(const QImage &source, bool *removed)
{
    *removed = false;
    const int width = source.width(), height = source.height();
    std::vector<int> region;
    std::vector<unsigned char> seen(size_t(width) * size_t(height), 0);
    const auto distance = [](QRgb p) {
        return 255 - qMin(qRed(p), qMin(qGreen(p), qBlue(p)));
    };
    for (int y = 0; y < height; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(source.constScanLine(y));
        for (int x = 0; x < width; ++x) {
            const QRgb p = line[x];
            if (qAlpha(p) > 0 && distance(p) <= 8) {
                const int index = y * width + x;
                seen[size_t(index)] = 1;
                region.push_back(index);
            }
        }
    }
    if (region.empty()) return source;
    QImage result = source.copy();
    if (result.isNull()) return result;
    for (int i : region) result.setPixel(i % width, i / width, 0);
    for (int i : region) {
        const int x = i % width, y = i / width;
        const int neighbors[] = {x > 0 ? i - 1 : -1, x + 1 < width ? i + 1 : -1,
                                 y > 0 ? i - width : -1, y + 1 < height ? i + width : -1};
        for (int neighbor : neighbors) {
            if (neighbor < 0 || seen[size_t(neighbor)]) continue;
            const QRgb p = source.pixel(neighbor % width, neighbor / width);
            const int d = distance(p);
            if (qAlpha(p) > 0 && d > 8 && d <= 80)
                result.setPixel(neighbor % width, neighbor / width,
                                qRgba(qRed(p), qGreen(p), qBlue(p), qAlpha(p) * d / 255));
        }
    }
    *removed = true;
    return result;
}

bool whiteBacking(const QImage &source, int left, int top, int right, int bottom)
{
    const int width = right - left + 1, height = bottom - top + 1;
    if (width < 16 || height < 16) return false;
    qint64 edge = 0, whiteEdge = 0, whiteArea = 0;
    const auto sampleEdge = [&](int x, int y) {
        const QRgb p = source.pixel(x, y);
        ++edge;
        const int minimum = qMin(qRed(p), qMin(qGreen(p), qBlue(p)));
        const int maximum = qMax(qRed(p), qMax(qGreen(p), qBlue(p)));
        if (minimum >= 207 && maximum - minimum <= 16) ++whiteEdge;
    };
    for (int y = top; y <= bottom; ++y) {
        int first = left, last = right;
        while (first <= right && qAlpha(source.pixel(first, y)) < 128) ++first;
        while (last >= first && qAlpha(source.pixel(last, y)) < 128) --last;
        if (first <= last) { sampleEdge(first, y); sampleEdge(last, y); }
        for (int x = first; x <= last; ++x) {
            const QRgb p = source.pixel(x, y);
            if (qAlpha(p) >= 128 && qMin(qRed(p), qMin(qGreen(p), qBlue(p))) >= 247) ++whiteArea;
        }
    }
    for (int x = left; x <= right; ++x) {
        int first = top, last = bottom;
        while (first <= bottom && qAlpha(source.pixel(x, first)) < 128) ++first;
        while (last >= first && qAlpha(source.pixel(x, last)) < 128) --last;
        if (first <= last) { sampleEdge(x, first); sampleEdge(x, last); }
    }
    return edge && whiteEdge * 10 >= edge * 6 && whiteArea * 100 >= qint64(width) * height * 15;
}

QImage removeBackingShadow(const QImage &source, const QImage &artwork)
{
    const int width = source.width(), height = source.height();
    int left = width, top = height, right = -1, bottom = -1;
    for (int y = 0; y < height; ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(source.constScanLine(y));
        for (int x = 0; x < width; ++x) if (qAlpha(row[x])) {
            left = qMin(left, x); right = qMax(right, x);
            top = qMin(top, y); bottom = qMax(bottom, y);
        }
    }
    if (right < left || !whiteBacking(source, left, top, right, bottom)) return artwork;
    const int aw = right - left + 1, ah = bottom - top + 1;
    std::vector<unsigned char> visited(size_t(width) * size_t(height), 0);
    std::vector<int> queue;
    QImage result = artwork;
    for (int start = 0; start < width * height; ++start) {
        if (visited[size_t(start)] || !qAlpha(artwork.pixel(start % width, start / width))) continue;
        queue.clear();
        queue.push_back(start);
        visited[size_t(start)] = 1;
        int minX = width, maxX = -1, minY = height, maxY = -1;
        qint64 alphaSum = 0;
        bool neutral = true, interior = false;
        for (size_t head = 0; head < queue.size(); ++head) {
            const int index = queue[head], x = index % width, y = index / width;
            const QRgb p = artwork.pixel(x, y);
            minX = qMin(minX, x); maxX = qMax(maxX, x);
            minY = qMin(minY, y); maxY = qMax(maxY, y);
            alphaSum += qAlpha(p);
            neutral &= qMax(qRed(p), qMax(qGreen(p), qBlue(p))) -
                       qMin(qRed(p), qMin(qGreen(p), qBlue(p))) <= 16;
            interior |= x >= left + aw / 5 && x <= right - aw / 5 &&
                        y >= top + ah / 5 && y <= bottom - ah / 5;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                if ((!dx && !dy) || x + dx < 0 || x + dx >= width ||
                    y + dy < 0 || y + dy >= height) continue;
                const int next = index + dy * width + dx;
                if (!visited[size_t(next)] && qAlpha(artwork.pixel(x + dx, y + dy))) {
                    visited[size_t(next)] = 1;
                    queue.push_back(next);
                }
            }
        }
        if (!neutral || interior || alphaSum > qint64(48) * qint64(queue.size()) ||
            qint64(queue.size()) * 4 > qint64(aw) * ah ||
            (maxX - minX + 1) * 10 < aw * 8 || (maxY - minY + 1) * 10 < ah * 8) continue;
        for (int index : queue) result.setPixel(index % width, index / width, 0);
    }
    return result;
}

double whiteBackingScale(const QImage &source, const QImage &artwork, int size,
                         int left, int top, int right, int bottom)
{
    const int width = right - left + 1, height = bottom - top + 1;
    if (!whiteBacking(source, left, top, right, bottom)) return 0;
    qint64 count = 0;
    int contentLeft = source.width(), contentRight = -1;
    int contentTop = source.height(), contentBottom = -1;
    int backingLeft = source.width(), backingRight = -1;
    int backingTop = source.height(), backingBottom = -1;
    for (int y = top; y <= bottom; ++y) {
        const QRgb *original = reinterpret_cast<const QRgb *>(source.constScanLine(y));
        const QRgb *remaining = reinterpret_cast<const QRgb *>(artwork.constScanLine(y));
        for (int x = left; x <= right; ++x) {
            const QRgb p = original[x];
            if (qAlpha(p) >= 128 && qMin(qRed(p), qMin(qGreen(p), qBlue(p))) >= 247) {
                backingLeft = qMin(backingLeft, x); backingRight = qMax(backingRight, x);
                backingTop = qMin(backingTop, y); backingBottom = qMax(backingBottom, y);
            }
            if (qAlpha(remaining[x]) > 0) {
                if (qAlpha(remaining[x]) >= 128) ++count;
                contentLeft = qMin(contentLeft, x); contentRight = qMax(contentRight, x);
                contentTop = qMin(contentTop, y); contentBottom = qMax(contentBottom, y);
            }
        }
    }
    if (count * 100 < qint64(width) * height) return 0;
    const double centerX = (left + right + 1) * 0.5, centerY = (top + bottom + 1) * 0.5;
    const double extentX = qMax(centerX - contentLeft, contentRight + 1 - centerX);
    const double extentY = qMax(centerY - contentTop, contentBottom + 1 - centerY);
    const double backingX = qMin(centerX - backingLeft, backingRight + 1 - centerX);
    const double backingY = qMin(centerY - backingTop, backingBottom + 1 - centerY);
    if (backingX <= 0 || backingY <= 0) return 0;
    const double target = qMax(size * 1.02 / (2 * backingX), size * 1.02 / (2 * backingY));
    const double limit = qMin(size * 0.98 / (2 * extentX), size * 0.98 / (2 * extentY));
    return qMin(target, limit);
}

int colorDistanceSquared(QRgb a, QRgb b)
{
    const int r = qRed(a) - qRed(b), g = qGreen(a) - qGreen(b), blue = qBlue(a) - qBlue(b);
    return r * r + g * g + blue * blue;
}

std::vector<QRgb> elementColors(const QImage &pixels, const std::vector<int> &indices)
{
    const int width = pixels.width();
    int first = -1;
    bool multiple = false;
    for (int index : indices) {
        const QRgb p = reinterpret_cast<const QRgb *>(pixels.constScanLine(index / width))[index % width];
        if (qAlpha(p) < 200) continue;
        const int color = int(p & 0x00ffffff);
        if (first < 0) first = color;
        else if (first != color) { multiple = true; break; }
    }
    if (!multiple) return first < 0 ? std::vector<QRgb>() : std::vector<QRgb>{QRgb(first)};
    std::array<qint64, 4096> counts = {}, reds = {}, greens = {}, blues = {};
    qint64 visible = 0;
    for (int index : indices) {
        const QRgb p = reinterpret_cast<const QRgb *>(pixels.constScanLine(index / width))[index % width];
        if (qAlpha(p) < 200) continue;
        const int bin = ((qRed(p) >> 4) << 8) | ((qGreen(p) >> 4) << 4) | (qBlue(p) >> 4);
        ++counts[bin]; reds[bin] += qRed(p); greens[bin] += qGreen(p); blues[bin] += qBlue(p);
        ++visible;
    }
    std::vector<QRgb> colors;
    const qint64 minimum = qMax(qint64(1), visible / 100);
    for (;;) {
        int best = -1;
        for (int i = 0; i < 4096; ++i)
            if (counts[i] >= minimum && (best < 0 || counts[i] > counts[best])) best = i;
        if (best < 0) break;
        const QRgb color = qRgb(int(reds[best] / counts[best]), int(greens[best] / counts[best]),
                                int(blues[best] / counts[best]));
        counts[best] = 0;
        bool similar = false;
        for (QRgb existing : colors)
            if (colorDistanceSquared(color, existing) <= 25) { similar = true; break; }
        if (!similar) colors.push_back(color);
    }
    std::stable_sort(colors.begin(), colors.end(), [](QRgb a, QRgb b) {
        return relativeLuminance(a) > relativeLuminance(b);
    });
    return colors;
}

QImage gradientElements(const QImage &pixels, bool *detected)
{
    *detected = false;
    const int width = pixels.width(), height = pixels.height();
    const size_t size = size_t(width) * size_t(height);
    std::array<bool, 4096> occupied = {};
    int distinct = 0;
    for (int y = 0; y < height; ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
        for (int x = 0; x < width; ++x) {
            const QRgb p = row[x];
            if (qAlpha(p) < 200) continue;
            const int bin = ((qRed(p) >> 4) << 8) | ((qGreen(p) >> 4) << 4) | (qBlue(p) >> 4);
            if (!occupied[size_t(bin)]) { occupied[size_t(bin)] = true; ++distinct; }
        }
    }
    if (distinct < 3) return pixels;
    std::vector<int> visited(size, 0), queue;
    std::array<int, 4096> bins = {};
    QImage result = pixels;
    int component = 0;
    const auto pixelAt = [&](int index) {
        return reinterpret_cast<const QRgb *>(pixels.constScanLine(index / width))[index % width];
    };
    for (size_t start = 0; start < size; ++start) {
        if (visited[start] || qAlpha(pixelAt(int(start))) < 200) continue;
        ++component;
        queue.clear();
        queue.push_back(int(start));
        visited[start] = component;
        qint64 r = 0, g = 0, b = 0;
        int binCount = 0, minR = 255, minG = 255, minB = 255, maxR = 0, maxG = 0, maxB = 0;
        for (size_t head = 0; head < queue.size(); ++head) {
            const int index = queue[head], x = index % width, y = index / width;
            const QRgb p = pixelAt(index);
            const int pr = qRed(p), pg = qGreen(p), pb = qBlue(p);
            r += pr; g += pg; b += pb;
            minR = qMin(minR, pr); maxR = qMax(maxR, pr);
            minG = qMin(minG, pg); maxG = qMax(maxG, pg);
            minB = qMin(minB, pb); maxB = qMax(maxB, pb);
            const int bin = ((pr >> 4) << 8) | ((pg >> 4) << 4) | (pb >> 4);
            if (bins[size_t(bin)] != component) { bins[size_t(bin)] = component; ++binCount; }
            for (int direction = 0; direction < 4; ++direction) {
                if ((direction == 0 && x == 0) || (direction == 1 && x + 1 == width) ||
                    (direction == 2 && y == 0) || (direction == 3 && y + 1 == height)) continue;
                const int next = index + (direction == 0 ? -1 : direction == 1 ? 1 :
                                          direction == 2 ? -width : width);
                const QRgb neighbor = pixelAt(next);
                if (!visited[size_t(next)] && qAlpha(neighbor) >= 200 &&
                    colorDistanceSquared(p, neighbor) <= 192) {
                    visited[size_t(next)] = component;
                    queue.push_back(next);
                }
            }
        }
        const int span = qMax(maxR - minR, qMax(maxG - minG, maxB - minB));
        if (queue.size() < 16 || binCount < 3 || span < 32) continue;
        *detected = true;
        const int count = int(queue.size());
        const QRgb color = qRgb(qRound(double(r) / count), qRound(double(g) / count),
                                qRound(double(b) / count));
        for (int index : queue) {
            QRgb *row = reinterpret_cast<QRgb *>(result.scanLine(index / width));
            const int x = index % width;
            row[x] = qRgba(qRed(color), qGreen(color), qBlue(color), qAlpha(row[x]));
        }
    }
    return result;
}

std::vector<double> elementLevels(const std::vector<QRgb> &colors)
{
    std::vector<double> levels(colors.size(), 0);
    if (colors.empty()) return levels;
    double total = 0;
    for (size_t i = 1; i < colors.size(); ++i) {
        total += std::sqrt(colorDistanceSquared(colors[i - 1], colors[i]));
        levels[i] = total;
    }
    const double range = 1.0 - 1.0 / colors.size();
    for (double &level : levels)
        level = total == 0 ? 1 : 1 - range * level / total;
    return levels;
}

double elementOpacity(QRgb pixel, const std::vector<QRgb> &colors, const std::vector<double> &levels)
{
    if (colors.empty()) return 1;
    int nearestDistance = std::numeric_limits<int>::max();
    for (QRgb color : colors)
        nearestDistance = qMin(nearestDistance, colorDistanceSquared(pixel, color));
    if (nearestDistance == 0) {
        for (size_t i = 0; i < colors.size(); ++i)
            if (colorDistanceSquared(pixel, colors[i]) == 0) return levels[i];
    }
    const double radius = std::sqrt(nearestDistance) + 128;
    const double limit = radius * radius;
    double weighted = 0, weightSum = 0;
    for (size_t i = 0; i < colors.size(); ++i) {
        const int distance = colorDistanceSquared(pixel, colors[i]);
        if (distance >= limit) continue;
        const double taper = 1 - distance / limit;
        const double weight = taper * taper / distance;
        weighted += weight * levels[i];
        weightSum += weight;
    }
    return weighted / weightSum;
}

QImage componentArtwork(const QImage &pixels, bool *independent)
{
    const int width = pixels.width(), height = pixels.height();
    const size_t size = size_t(width) * size_t(height);
    std::vector<unsigned char> visited(size, 0);
    std::vector<int> queue;
    QImage output(width, height, QImage::Format_ARGB32);
    if (output.isNull()) return output;
    output.fill(Qt::transparent);
    int componentCount = 0;
    const auto pixelAt = [&](int index) {
        return reinterpret_cast<const QRgb *>(pixels.constScanLine(index / width))[index % width];
    };
    for (size_t start = 0; start < size; ++start) {
        if (visited[start] || !qAlpha(pixelAt(int(start)))) continue;
        ++componentCount;
        queue.clear();
        queue.push_back(int(start));
        visited[start] = 1;
        for (size_t head = 0; head < queue.size(); ++head) {
            const int index = queue[head], x = index % width, y = index / width;
            for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
                if ((!dx && !dy) || x + dx < 0 || x + dx >= width ||
                    y + dy < 0 || y + dy >= height) continue;
                const int next = index + dy * width + dx;
                if (!visited[size_t(next)] && qAlpha(pixelAt(next))) {
                    visited[size_t(next)] = 1;
                    queue.push_back(next);
                }
            }
        }
        const std::vector<QRgb> colors = elementColors(pixels, queue);
        const std::vector<double> levels = elementLevels(colors);
        for (int index : queue) {
            const QRgb pixel = pixelAt(index);
            QRgb *row = reinterpret_cast<QRgb *>(output.scanLine(index / width));
            const int opacity = qBound(0, qRound(qAlpha(pixel) * elementOpacity(pixel, colors, levels)), 255);
            row[index % width] = qRgba(255, 255, 255, opacity);
        }
    }
    *independent = componentCount > 1;
    return output;
}

bool removeFlatBackground(QImage *image)
{
    const int width = image->width(), height = image->height();
    if (width < 16 || height < 16) return false;
    const QRgb background = image->pixel(0, 0);
    if (qAlpha(background) != 255) return false;
    const auto backgroundDistance = [background](QRgb pixel) {
        return qMax(qAbs(qRed(pixel) - qRed(background)),
                    qMax(qAbs(qGreen(pixel) - qGreen(background)),
                         qAbs(qBlue(pixel) - qBlue(background))));
    };
    for (int x = 0; x < width; ++x)
        if (backgroundDistance(image->pixel(x, 0)) > 8 ||
            backgroundDistance(image->pixel(x, height - 1)) > 8) return false;
    for (int y = 0; y < height; ++y)
        if (backgroundDistance(image->pixel(0, y)) > 8 ||
            backgroundDistance(image->pixel(width - 1, y)) > 8) return false;

    int left = width, top = height, right = -1, bottom = -1;
    qint64 backgroundCount = 0, foregroundCount = 0;
    for (int y = 0; y < height; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image->constScanLine(y));
        for (int x = 0; x < width; ++x) {
            if (qAlpha(line[x]) != 255) return false;
            if (line[x] == background) {
                ++backgroundCount;
            } else {
                ++foregroundCount;
                left = qMin(left, x); right = qMax(right, x);
                top = qMin(top, y); bottom = qMax(bottom, y);
            }
        }
    }
    const qint64 total = qint64(width) * height;
    if (!foregroundCount || foregroundCount < total / 100 || backgroundCount < total / 4 ||
        left < width / 20 || top < height / 20 ||
        right >= width - width / 20 || bottom >= height - height / 20 ||
        right - left + 1 < width / 10 || bottom - top + 1 < height / 10)
        return false;

    std::vector<int> component;
    component.reserve(size_t(backgroundCount));
    std::vector<unsigned char> visited(size_t(width) * size_t(height), 0);
    auto addBackgroundPixel = [&](int index) {
        if (visited[size_t(index)]) return;
        visited[size_t(index)] = 1;
        const int x = index % width, y = index / width;
        if (backgroundDistance(image->pixel(x, y)) <= 80) component.push_back(index);
    };
    for (int x = 0; x < width; ++x) {
        addBackgroundPixel(x);
        addBackgroundPixel((height - 1) * width + x);
    }
    for (int y = 1; y < height - 1; ++y) {
        addBackgroundPixel(y * width);
        addBackgroundPixel(y * width + width - 1);
    }

    for (size_t i = 0; i < component.size(); ++i) {
        const int index = component[i];
        const int x = index % width, y = index / width;
        const int neighbors[] = {index - 1, index + 1, index - width, index + width};
        for (int neighbor : neighbors) {
            if (neighbor < 0 || neighbor >= width * height) continue;
            const int nx = neighbor % width, ny = neighbor / width;
            if (qAbs(nx - x) + qAbs(ny - y) == 1) addBackgroundPixel(neighbor);
        }
        const QRgb pixel = image->pixel(x, y);
        const int distance = backgroundDistance(pixel);
        if (distance <= 8) {
            image->setPixel(x, y, 0);
        } else {
            const double alpha = double(distance) / 255.0;
            const int red = qBound(0, qRound((qRed(pixel) - qRed(background) * (1.0 - alpha)) / alpha), 255);
            const int green = qBound(0, qRound((qGreen(pixel) - qGreen(background) * (1.0 - alpha)) / alpha), 255);
            const int blue = qBound(0, qRound((qBlue(pixel) - qBlue(background) * (1.0 - alpha)) / alpha), 255);
            image->setPixel(x, y, qRgba(red, green, blue, distance));
        }
    }
    return true;
}

void removeSampledEdgeBackground(QImage *image, const QColor &background)
{
    const int width = image->width(), height = image->height();
    const qint64 total = qint64(width) * height;
    const auto matchesSampledColor = [background](QRgb pixel) {
        const QColor color = QColor::fromRgb(pixel);
        const int hue = color.hsvHue();
        const int backgroundHue = background.hsvHue();
        if (hue < 0 || backgroundHue < 0) return false;
        const int hueDifference = qAbs(hue - backgroundHue);
        return qMin(hueDifference, 360 - hueDifference) <= 30 &&
               qAbs(color.hsvSaturation() - background.hsvSaturation()) <= 96 &&
               qAbs(color.value() - background.value()) <= 140;
    };
    const auto matchesNeutralMatte = [](QRgb pixel) {
        const QColor color = QColor::fromRgb(pixel);
        return (color.hsvSaturation() <= 32 && color.value() <= 24) ||
               (color.hsvSaturation() <= 96 && color.value() >= 220);
    };
    qint64 foregroundPixels = 0;
    for (int y = 0; y < height; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(image->constScanLine(y));
        for (int x = 0; x < width; ++x)
            if (qAlpha(line[x]) >= 128 && !matchesSampledColor(line[x]))
                ++foregroundPixels;
    }
    if (foregroundPixels < total / 100) return;

    const auto clearEdgeConnected = [&](bool neutralMatte) {
        std::vector<int> component;
        std::vector<unsigned char> visited(size_t(width) * size_t(height), 0);
        qint64 backgroundPixels = 0;
        auto addBackgroundPixel = [&](int index) {
            if (visited[size_t(index)]) return;
            visited[size_t(index)] = 1;
            const int x = index % width, y = index / width;
            const QRgb pixel = image->pixel(x, y);
            const bool matches = neutralMatte ? matchesNeutralMatte(pixel) :
                                                matchesSampledColor(pixel);
            if (!qAlpha(pixel) || matches) {
                component.push_back(index);
                if (qAlpha(pixel)) ++backgroundPixels;
            }
        };
        for (int x = 0; x < width; ++x) {
            addBackgroundPixel(x);
            addBackgroundPixel((height - 1) * width + x);
        }
        for (int y = 1; y < height - 1; ++y) {
            addBackgroundPixel(y * width);
            addBackgroundPixel(y * width + width - 1);
        }

        for (size_t i = 0; i < component.size(); ++i) {
            const int index = component[i];
            const int x = index % width, y = index / width;
            const int neighbors[] = {index - 1, index + 1, index - width, index + width};
            for (int neighbor : neighbors) {
                if (neighbor < 0 || neighbor >= width * height) continue;
                const int nx = neighbor % width, ny = neighbor / width;
                if (qAbs(nx - x) + qAbs(ny - y) == 1) addBackgroundPixel(neighbor);
            }
        }
        if (backgroundPixels < (neutralMatte ? total / 100 : total / 10)) return;

        for (int index : component) {
            const int x = index % width, y = index / width;
            const QRgb pixel = image->pixel(x, y);
            const bool matches = neutralMatte ? matchesNeutralMatte(pixel) :
                                                matchesSampledColor(pixel);
            if (qAlpha(pixel) && matches) image->setPixel(x, y, 0);
        }
    };
    clearEdgeConnected(true);
    clearEdgeConnected(false);
}

}

void RpmIcon::diagnostic(const char *message, bool warning)
{
    if (warning) qWarning("%s", message);
    else qInfo("%s", message);
    if (QCoreApplication::arguments().value(1) == QLatin1String("--build-standalone")) {
        std::fprintf(stderr, "ANDROID_COMPATIBILITY_LAYER_RPM_ICON:%s\n", message);
        std::fflush(stderr);
    }
}

QByteArray RpmIcon::png(const QImage &source, int size)
{
    if (source.isNull() || size <= 0) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }

    const QImage pixels = source.convertToFormat(QImage::Format_ARGB32);
    if (pixels.isNull()) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    bool removedWhiteElements = false;
    QImage artworkPixels = removeWhiteElements(pixels, &removedWhiteElements);
    if (artworkPixels.isNull()) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    if (removedWhiteElements) artworkPixels = removeBackingShadow(pixels, artworkPixels);
    bool gradientDetected = false;
    const QImage colorPixels = gradientElements(artworkPixels, &gradientDetected);
    if (colorPixels.isNull()) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    bool independentComponents = false;
    const QImage opacityPixels = componentArtwork(colorPixels, &independentComponents);
    if (opacityPixels.isNull()) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    QColor edgeBackground;
    const bool hasEdgeBackground = sampleEdgeBackground(pixels, &edgeBackground);
    QImage palettePixels = pixels.copy();
    if (palettePixels.isNull()) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    const bool removedFlatBackground = removeFlatBackground(&palettePixels);
    if (hasEdgeBackground && !removedFlatBackground)
        removeSampledEdgeBackground(&palettePixels, edgeBackground);
    clearCircularInteriorHighlights(&palettePixels);
    QColor artworkColor;
    const bool hasSingleArtworkColor = sampleSingleArtworkColor(palettePixels, &artworkColor);

    int left = pixels.width(), top = pixels.height(), right = -1, bottom = -1;
    for (int y = 0; y < pixels.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(pixels.constScanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            const QRgb pixel = line[x];
            const int alpha = qAlpha(pixel);
            if (!alpha) continue;
            left = qMin(left, x); right = qMax(right, x);
            top = qMin(top, y); bottom = qMax(bottom, y);
        }
    }

    QImage canvas(size, size, QImage::Format_ARGB32_Premultiplied);
    if (canvas.isNull()) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    QImage background;
    if (hasVariedPalette(pixels)) background = paletteBackground(pixels, size, true);
    else if (hasEdgeBackground) background = solidBackground(edgeBackground, size);
    else if (hasSingleArtworkColor) background = solidBackground(artworkColor, size);
    else background = paletteBackground(palettePixels, size);
    if (background.isNull()) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    QPainter painter(&canvas);
    if (!painter.isActive()) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    painter.drawImage(0, 0, background);

    double backingScale = 0;
    if (right >= left && bottom >= top) {
        backingScale = whiteBackingScale(pixels, artworkPixels, size, left, top, right, bottom);
        const double originalScale = double(qMax(1, int(size * 0.7))) /
                qMax(right - left + 1, bottom - top + 1);
        if (backingScale <= originalScale) backingScale = 0;
        QImage artwork = opacityPixels.copy(left, top, right - left + 1, bottom - top + 1);

        if (backingScale > 0) {
            const double w = artwork.width() * backingScale, h = artwork.height() * backingScale;
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(QRectF((size - w) / 2, (size - h) / 2, w, h), artwork);
        } else {
            const int safeSize = qMax(1, int(size * 0.7));
            const QImage scaled = artwork.scaled(safeSize, safeSize, Qt::KeepAspectRatio,
                                                  Qt::SmoothTransformation);
            if (scaled.isNull()) {
                diagnostic("RPM icon style: render failed", true);
                return QByteArray();
            }
            painter.drawImage((size - scaled.width()) / 2, (size - scaled.height()) / 2, scaled);
        }
    }
    painter.end();

    QByteArray result;
    QBuffer buffer(&result);
    if (!buffer.open(QIODevice::WriteOnly) || !canvas.save(&buffer, "PNG")) {
        diagnostic("RPM icon style: render failed", true);
        return QByteArray();
    }
    if (size == 172) {
        diagnostic("RPM icon style: translucent white artwork rendered");
        diagnostic("RPM icon style: opacity levels applied");
        if (removedWhiteElements) diagnostic("RPM icon style: white elements removed");
        if (backingScale > 0) diagnostic("RPM icon style: white backing zoomed");
        if (gradientDetected) diagnostic("RPM icon style: gradient grouped");
        if (independentComponents) diagnostic("RPM icon style: independent components");
    }
    return result;
}
