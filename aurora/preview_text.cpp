#include "preview_text.h"
#include "preview_image.h"
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
#include "preview_gpu_canvas.h"
#include "../core/src/ndk/mg_egl.h"
#endif

#include <QFont>
#include <QFontMetricsF>
#include <QDebug>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QPainterPath>
#include <QRawFont>
#include <QTextBoundaryFinder>
#include <QTransform>
#include <QVector>
#include <QtMath>
#include <silicatheme.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include "../core/tests/mg_gfx_standin.h"

namespace {

const int fontSize = 128;
QString systemFontFamily;

QMutex &fontMutex()
{
    static QMutex mutex(QMutex::Recursive);
    return mutex;
}

struct Face {
    QFont font;
};

int fontWeight(int weight)
{
    if (weight <= 400) return qBound(0, weight * QFont::Normal / 400, int(QFont::Normal));
    if (weight <= 700)
        return QFont::Normal + (weight - 400) * (QFont::Bold - QFont::Normal) / 300;
    return qMin(99, int(QFont::Bold) + (weight - 700) * (99 - int(QFont::Bold)) / 299);
}

/*
 * What fontFor makes a font of. The fonts, their metrics and the widths of short strings are kept by it under fontMutex, as
 * Android's minikin keeps laid-out words: a layout measures the same labels in the same font many times (every
 * LinearLayout weight pass, every TextView makeLayout), and making the QFont, finding its engine and shaping the string
 * again each time was the shell's part of those frames. Everything kept follows from the key and systemFontFamily alone.
 */
struct FontKey {
    int pixelSize;
    int weight;
    quint32 spacing;
};

bool operator==(const FontKey &a, const FontKey &b)
{
    return a.pixelSize == b.pixelSize && a.weight == b.weight && a.spacing == b.spacing;
}

uint qHash(const FontKey &key, uint seed = 0)
{
    return qHash(qMakePair(key.pixelSize, qMakePair(key.weight, key.spacing)), seed);
}

struct WidthKey {
    FontKey font;
    QString text;
};

bool operator==(const WidthKey &a, const WidthKey &b)
{
    return a.font == b.font && a.text == b.text;
}

uint qHash(const WidthKey &key, uint seed = 0)
{
    return qHash(key.font, seed) ^ qHash(key.text, seed);
}

struct FontMetricsValues {
    qreal ascent, descent, leading;
};

// Bounded like minikin's LayoutCache: widths live two generations of maxCachedWidths strings, longer strings are not kept.
const int maxCachedFonts = 256;
const int maxCachedWidths = 2048;
const int maxCachedTextLength = 96;

struct TextCache {
    QHash<FontKey, QFont> fonts;
    QHash<FontKey, FontMetricsValues> metrics;
    QHash<WidthKey, qreal> widths, olderWidths;

    void clear()
    {
        fonts.clear();
        metrics.clear();
        widths.clear();
        olderWidths.clear();
    }
};

TextCache &textCache()
{
    static TextCache *cache = new TextCache; // never destroyed: guest threads may still measure while the process exits
    return *cache;
}

FontKey fontKey(const megler_gfx_paint *paint)
{
    const float spacing = paint->letter_spacing * paint->text_size;
    FontKey key;
    key.pixelSize = qMax(1, qRound(paint->text_size));
    key.weight = (paint->flags & MEGLER_GFX_FAKE_BOLD) ? QFont::Bold : QFont::Normal;
    std::memcpy(&key.spacing, &spacing, sizeof key.spacing);
    return key;
}

QFont fontFor(const FontKey &key)
{
    TextCache &cache = textCache();
    const auto found = cache.fonts.constFind(key);
    if (found != cache.fonts.constEnd()) return found.value();
    float spacing;
    std::memcpy(&spacing, &key.spacing, sizeof spacing);
    QFont font(systemFontFamily);
    font.setPixelSize(key.pixelSize);
    font.setWeight(key.weight);
    font.setLetterSpacing(QFont::AbsoluteSpacing, spacing);
    if (cache.fonts.size() >= maxCachedFonts) cache.fonts.clear();
    cache.fonts.insert(key, font);
    return font;
}

QFont fontFor(const megler_gfx_paint *paint, void *typeface)
{
    Q_UNUSED(typeface);
    return fontFor(fontKey(paint));
}

qreal textWidth(const FontKey &key, const QString &text, const QFontMetricsF *metrics = nullptr)
{
    if (text.size() > maxCachedTextLength)
        return metrics ? metrics->width(text) : QFontMetricsF(fontFor(key)).width(text);
    TextCache &cache = textCache();
    const WidthKey widthKey = { key, text };
    const auto found = cache.widths.constFind(widthKey);
    if (found != cache.widths.constEnd()) return found.value();
    const auto older = cache.olderWidths.constFind(widthKey);
    const qreal width = older != cache.olderWidths.constEnd() ? older.value()
        : metrics ? metrics->width(text) : QFontMetricsF(fontFor(key)).width(text);
    if (cache.widths.size() >= maxCachedWidths) {
        cache.olderWidths.swap(cache.widths);
        cache.widths.clear();
    }
    cache.widths.insert(widthKey, width);
    return width;
}

QString printable(const uint16_t *text, int count)
{
    QString result = QString::fromUtf16(text, count);
    for (int i = 0; i < result.size(); ++i) {
        const ushort c = result.at(i).unicode();
        if (c == '\t') result[i] = QLatin1Char(' ');
        else if (c < 0x20 || (c >= 0x7f && c <= 0x9f)) result[i] = QChar(0x200b);
    }
    return result;
}

qreal scale(const megler_gfx_paint *paint)
{
    Q_UNUSED(paint);
    return 1;
}

float measure(const QString &text, const megler_gfx_paint *paint, void *face)
{
    Q_UNUSED(face);
    return textWidth(fontKey(paint), text) * scale(paint) * paint->text_scale_x;
}

float measure(const QString &text, const megler_gfx_paint *paint, const FontKey &key, const QFontMetricsF &metrics)
{
    return textWidth(key, text, &metrics) * scale(paint) * paint->text_scale_x;
}

float MEGLER_CB textMeasure(void *, const uint16_t *text, int count, const megler_gfx_paint *paint, void *face)
{
    QMutexLocker lock(&fontMutex());
    return count > 0 ? measure(printable(text, count), paint, face) : 0;
}

float MEGLER_CB textMetrics(void *, const megler_gfx_paint *paint, void *face, float *out)
{
    QMutexLocker lock(&fontMutex());
    Q_UNUSED(face);
    const FontKey key = fontKey(paint);
    TextCache &cache = textCache();
    FontMetricsValues metrics;
    const auto found = cache.metrics.constFind(key);
    if (found != cache.metrics.constEnd()) {
        metrics = found.value();
    } else {
        const QFontMetricsF fontMetrics(fontFor(key));
        metrics = { fontMetrics.ascent(), fontMetrics.descent(), fontMetrics.leading() };
        if (cache.metrics.size() >= maxCachedFonts) cache.metrics.clear();
        cache.metrics.insert(key, metrics);
    }
    const qreal s = scale(paint);
    if (out) {
        out[0] = out[1] = -metrics.ascent * s;
        out[2] = out[3] = metrics.descent * s;
        out[4] = qMax(qreal(0), metrics.leading * s);
    }
    return (metrics.ascent + metrics.descent + qMax(qreal(0), metrics.leading)) * s;
}

QPainterPath textOutline(const uint16_t *text, int count, float x, float y,
                         const megler_gfx_paint *paint, void *face)
{
    QPainterPath path;
    if (count <= 0) return path;
    const QString string = printable(text, count);
    const float width = measure(string, paint, face);
    if (paint->text_align == MEGLER_GFX_ALIGN_CENTER) x -= width / 2;
    else if (paint->text_align == MEGLER_GFX_ALIGN_RIGHT) x -= width;
    path.addText(0, 0, fontFor(paint, face), string);
    const qreal s = scale(paint);
    return QTransform(s * paint->text_scale_x, 0, s * paint->text_skew_x, s, x, y).map(path);
}

QVector<float> pathStream(const QPainterPath &path)
{
    QVector<float> result;
    bool figure = false;
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        if (e.type == QPainterPath::MoveToElement) {
            if (figure) result.append(MEGLER_GFX_PATH_CLOSE);
            result << MEGLER_GFX_PATH_MOVE << float(e.x) << float(e.y);
            figure = true;
        } else if (e.type == QPainterPath::LineToElement) {
            result << MEGLER_GFX_PATH_LINE << float(e.x) << float(e.y);
        } else if (e.type == QPainterPath::CurveToElement && i + 2 < path.elementCount()) {
            const QPainterPath::Element b = path.elementAt(++i);
            const QPainterPath::Element end = path.elementAt(++i);
            result << MEGLER_GFX_PATH_CUBIC << float(e.x) << float(e.y)
                   << float(b.x) << float(b.y) << float(end.x) << float(end.y);
        }
    }
    if (figure) result.append(MEGLER_GFX_PATH_CLOSE);
    return result;
}

void MEGLER_CB textBounds(void *, const uint16_t *text, int count, const megler_gfx_paint *paint, void *face, float *out)
{
    QMutexLocker lock(&fontMutex());
    megler_gfx_paint left = *paint;
    left.text_align = MEGLER_GFX_ALIGN_LEFT;
    const QPainterPath path = textOutline(text, count, 0, 0, &left, face);
    if (path.isEmpty()) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }
    QRectF box = path.boundingRect();
    if (paint->style != MEGLER_GFX_FILL)
        box.adjust(-paint->stroke_width / 2, -paint->stroke_width / 2,
                   paint->stroke_width / 2, paint->stroke_width / 2);
    out[0] = box.left(); out[1] = box.top(); out[2] = box.right(); out[3] = box.bottom();
}

void MEGLER_CB textWidths(void *, const uint16_t *text, int count, const megler_gfx_paint *paint, void *face, float *out)
{
    QMutexLocker lock(&fontMutex());
    const QString string = printable(text, count);
    for (int i = 0; i < count; ++i) out[i] = 0;
    if (count <= 0) return;
    Q_UNUSED(face);
    const FontKey key = fontKey(paint);
    const QFontMetricsF metrics(fontFor(key));
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, string);
    int start = 0;
    float previous = 0;
    while (start < count) {
        const int end = finder.toNextBoundary();
        if (end < 0) break;
        const float width = measure(string.left(end), paint, key, metrics);
        out[start] = width - previous;
        previous = width;
        start = end;
    }
}

int MEGLER_CB textBreak(void *, const uint16_t *text, int count, float maxWidth,
                        const megler_gfx_paint *paint, void *face, bool words)
{
    QMutexLocker lock(&fontMutex());
    int line = count;
    for (int i = 0; i < count; ++i) if (text[i] == '\n') { line = i + 1; break; }
    const QString string = printable(text, line);
    if (line == 0) return 0;
    Q_UNUSED(face);
    const FontKey key = fontKey(paint);
    const QFontMetricsF metrics(fontFor(key));
    if (words) {
        /*
         * Each measurement shapes a whole prefix, so only word ends are measured: the grapheme fit is needed only when no
         * word fits. A word end is a grapheme boundary, so when every grapheme prefix fits the last word end does too.
         */
        QTextBoundaryFinder boundaries(QTextBoundaryFinder::Line, string);
        int best = 0;
        for (int end = boundaries.toNextBoundary(); end >= 0; end = boundaries.toNextBoundary()) {
            int trimmed = end;
            while (trimmed > 0 && string.at(trimmed - 1).isSpace()) --trimmed;
            if (measure(string.left(trimmed), paint, key, metrics) > maxWidth) break;
            best = end;
        }
        if (best) return best;
    }
    QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, string);
    int fit = 0;
    for (int end = graphemes.toNextBoundary(); end >= 0; end = graphemes.toNextBoundary()) {
        if (measure(string.left(end), paint, key, metrics) > maxWidth) break;
        fit = end;
    }
    return fit;
}

bool MEGLER_CB textPath(void *, const uint16_t *text, int count, float x, float y,
                        const megler_gfx_paint *paint, void *face, megler_gfx_write write, void *sink)
{
    QMutexLocker lock(&fontMutex());
    const QVector<float> stream = pathStream(textOutline(text, count, x, y, paint, face));
    return stream.isEmpty() || write(sink, stream.constData(), size_t(stream.size()) * sizeof(float));
}

void MEGLER_CB drawText(void *user, void *canvas, const uint16_t *text, int count, float x, float y,
                        const megler_gfx_paint *paint, void *face, void *shader)
{
    QMutexLocker lock(&fontMutex());
    QPainterPath outline = textOutline(text, count, x, y, paint, face);
    if (outline.isEmpty()) return;
    QVector<float> stream;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
    if (user) {
        stream = pathStream(outline);
        if (!stream.isEmpty() &&
            previewGpuCanvasDrawPath(user, canvas, stream.constData(), stream.size(), MEGLER_GFX_WINDING, paint, shader))
            return;
    }
#endif
    if ((paint->flags & MEGLER_GFX_ANTI_ALIAS) && paint->style == MEGLER_GFX_FILL &&
        paint->blend == MEGLER_GFX_BLEND_SRC_OVER && paint->filter_mode < 0 && !shader) {
        const QRectF bounds = outline.boundingRect();
        const qreal left = std::floor(bounds.left()) - 1;
        const qreal top = std::floor(bounds.top()) - 1;
        const qreal right = std::ceil(bounds.right()) + 1;
        const qreal bottom = std::ceil(bounds.bottom()) + 1;
        const qreal width = right - left, height = bottom - top;
        if (std::isfinite(left) && std::isfinite(top) &&
            width > 0 && height > 0 && width <= 8192 && height <= 8192 &&
            width * height <= 16777216) {
            QImage image(int(width), int(height), QImage::Format_ARGB32_Premultiplied);
            if (!image.isNull()) {
                image.fill(Qt::transparent);
                outline.setFillRule(Qt::WindingFill);
                QPainter painter(&image);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.translate(-left, -top);
                painter.fillPath(outline, QColor::fromRgba(paint->color));
                painter.end();
                const megler_gfx_image source = { image.constBits(), image.width(), image.height(),
                                                  image.bytesPerLine(), 0, 0 };
                const float src[] = { 0, 0, float(width), float(height) };
                const float dst[] = { float(left), float(top), float(right), float(bottom) };
                megler_gfx_paint bitmapPaint = *paint;
                bitmapPaint.color = 0xff000000;
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
                if (!previewGpuCanvasDrawBitmap(user, canvas, &source, src, dst, &bitmapPaint))
#endif
                mg_gfx_standin()->draw_bitmap(user, canvas, &source, src, dst, &bitmapPaint);
                return;
            }
            qWarning() << "Could not allocate antialiased preview text bitmap.";
        }
    }
    if (stream.isEmpty())
        stream = pathStream(outline);
    if (!stream.isEmpty()) {
#ifdef MG_EXPERIMENTAL_GPU_CANVAS
        if (previewGpuCanvasDrawFallbackPath(user, canvas, stream.constData(), stream.size(), MEGLER_GFX_WINDING, paint, shader))
            return;
#endif
        mg_gfx_standin()->draw_path(user, canvas, stream.constData(), stream.size(), MEGLER_GFX_WINDING, paint, shader);
    }
}

void *MEGLER_CB faceCreate(void *, const char *family, int generic, int weight, bool italic)
{
    QMutexLocker lock(&fontMutex());
    Face *face = new Face;
    if (generic == MEGLER_GFX_SERIF) {
        face->font.setFamily(QStringLiteral("serif"));
        face->font.setStyleHint(QFont::Serif);
    } else if (generic == MEGLER_GFX_MONOSPACE) {
        face->font.setFamily(QStringLiteral("monospace"));
        face->font.setStyleHint(QFont::Monospace);
    } else {
        face->font.setFamily(QStringLiteral("sans-serif"));
        face->font.setStyleHint(QFont::SansSerif);
    }
    if (family && family[0] && !QByteArray(family).startsWith("sans-serif") &&
        QByteArray(family) != "serif" && QByteArray(family) != "monospace")
        face->font.setFamily(QString::fromUtf8(family));
    face->font.setWeight(fontWeight(weight));
    face->font.setItalic(italic);
    return face;
}

void *MEGLER_CB faceDerive(void *user, void *typeface, int weight, bool italic)
{
    QMutexLocker lock(&fontMutex());
    Face *face = new Face;
    if (typeface) face->font = static_cast<Face *>(typeface)->font;
    face->font.setStyleName(QString());
    face->font.setWeight(fontWeight(weight));
    face->font.setItalic(italic);
    Q_UNUSED(user);
    return face;
}

void *MEGLER_CB faceFromData(void *, const void *data, size_t size)
{
    QMutexLocker lock(&fontMutex());
    if (!data || !size || size > size_t(std::numeric_limits<int>::max())) {
        qWarning() << "Invalid embedded font data or size.";
        return nullptr;
    }
    const QByteArray bytes(static_cast<const char *>(data), int(size));
    const QRawFont raw(bytes, fontSize);
    if (!raw.isValid()) {
        qWarning() << "Could not read embedded font data.";
        return nullptr;
    }
    Face *face = new Face;
    face->font.setWeight(raw.weight());
    face->font.setStyle(raw.style());
    face->font.setStyleName(raw.styleName());
    return face;
}

}

megler_gfx_host previewGraphics()
{
    {
        QMutexLocker lock(&fontMutex());
        Silica::Theme *theme = Silica::Theme::instance();
        if (!theme || theme->fontFamily().isEmpty())
            qFatal("ACL native-font: Aurora theme font unavailable");
        if (systemFontFamily != theme->fontFamily()) textCache().clear();
        systemFontFamily = theme->fontFamily();
    }
    qInfo("ACL native-font: Aurora font active");
    megler_gfx_host host = *mg_gfx_standin();
    previewInstallImageCallbacks(&host);
    host.draw_text = drawText;
    host.text_measure = textMeasure;
    host.text_metrics = textMetrics;
    host.text_bounds = textBounds;
    host.text_break = textBreak;
    host.text_widths = textWidths;
    host.text_path = textPath;
    host.typeface_create = faceCreate;
    host.typeface_derive = faceDerive;
    host.typeface_from_data = faceFromData;
    return host;
}

#ifdef MG_EXPERIMENTAL_GPU_CANVAS
megler_gfx_host previewGraphics(PreviewGpuCanvasHost *gpuCanvas)
{
    megler_gfx_host host = previewGraphics();
    if (gpuCanvas)
        gpuCanvas->install(&host);
    return host;
}

struct SharedMicrogGpuCanvas {
    QOpenGLContext context;
    PreviewGpuCanvasHost canvas;
};

static bool MEGLER_CB releaseSharedMicrogTexture(void *, uint32_t)
{
    return true;
}

SharedMicrogGpuCanvas *createSharedMicrogGpuCanvas(
    megler_gfx_host *graphics,
    bool (MEGLER_CB *present)(void *, const void *, int, int, int),
    bool (MEGLER_CB *presentTexture)(void *, uint32_t, int, int), void *user)
{
    if (!graphics || !present)
        return nullptr;
    std::unique_ptr<SharedMicrogGpuCanvas> gpu(new SharedMicrogGpuCanvas);
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGLES);
    format.setVersion(2, 0);
    gpu->context.setFormat(format);
    if (!gpu->context.create() || !gpu->context.isOpenGLES() ||
        !(presentTexture
            ? gpu->canvas.prepareRemotePresentationWithCpuFallback(&gpu->context, presentTexture,
                                                                    releaseSharedMicrogTexture, present, user)
            : gpu->canvas.prepareCpuPresentation(&gpu->context, present, user)) ||
        !gpu->canvas.enableNativeEglTextures() ||
        !mg_egl_set_native_display(gpu->canvas.nativeEglDisplay()))
        return nullptr;
    *graphics = previewGraphics(&gpu->canvas);
    return gpu.release();
}

void destroySharedMicrogGpuCanvas(SharedMicrogGpuCanvas *canvas)
{
    delete canvas;
}

void setSharedMicrogNativeSceneCallback(SharedMicrogGpuCanvas *canvas,
    const std::function<bool(const PreviewSceneFrame &, int, int)> &callback)
{
    if (canvas) canvas->canvas.setNativeTypedSceneFrameCallback(callback);
}
#endif
