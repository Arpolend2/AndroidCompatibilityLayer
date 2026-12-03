#include "../preview_text.h"
#include "../preview_viewport.h"

#include <QGuiApplication>
#include <QFile>
#include <QFont>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QRawFont>
#include <QString>
#include <QTextBoundaryFinder>
#include <silicatheme.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <thread>
#include <vector>

struct FontFixture {
    QByteArray bytes;
    const char *path;
};

static bool loadFixture(FontFixture &fixture, const char *path)
{
    QFile file(QString::fromLocal8Bit(path));
    if (!file.open(QIODevice::ReadOnly)) {
        std::fprintf(stderr, "Cannot open font: %s\n", path);
        return false;
    }
    fixture.bytes = file.readAll();
    fixture.path = path;
    const QRawFont raw(fixture.bytes, 128);
    const QVector<quint32> glyphs = raw.glyphIndexesForString(QStringLiteral("W"));
    if (!raw.isValid() || glyphs.size() != 1 || !glyphs[0]) {
        std::fprintf(stderr, "Fixture is not a usable font with a W glyph: %s\n", path);
        return false;
    }
    return true;
}

static bool testEmbeddedFont(const megler_gfx_host &host, const megler_gfx_paint &paint, const FontFixture &fixture)
{
    QByteArray bytes(fixture.bytes.constData(), fixture.bytes.size());
    void *face = host.typeface_from_data(nullptr, bytes.constData(), size_t(bytes.size()));
    if (!face) {
        std::fprintf(stderr, "Embedded font registration failed: %s\n", fixture.path);
        return false;
    }
    bytes.fill('\0');
    const QString text = QStringLiteral("W");
    const float measured = host.text_measure(nullptr, text.utf16(), text.size(), &paint, face);
    const float system = host.text_measure(nullptr, text.utf16(), text.size(), &paint, nullptr);
    if (std::fabs(measured - system) > 0.01f) {
        std::fprintf(stderr, "Embedded font differs from Aurora font: %f vs %f (%s)\n",
                     measured, system, fixture.path);
        return false;
    }
    void *derived = host.typeface_derive(nullptr, face, 700, true);
    if (!derived || std::fabs(host.text_measure(nullptr, text.utf16(), text.size(), &paint, derived) - system) > 0.01f) {
        std::fprintf(stderr, "Embedded font derivation failed: %s\n", fixture.path);
        return false;
    }
    return true;
}

static bool testCursorAlignment(const megler_gfx_host &host)
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    component.setData("import QtQuick 2.0\nTextInput { text: 'WWWWWWWW'; font.pixelSize: 24 }", QUrl());
    QObject *editor = component.create();
    if (!editor) {
        std::fprintf(stderr, "Cannot create QtQuick editor: %s\n", qPrintable(component.errorString()));
        return false;
    }
    QFont font(Silica::Theme::instance()->fontFamily());
    font.setPixelSize(24);
    editor->setProperty("font", font);
    const QString text = editor->property("text").toString();
    megler_gfx_paint paint = {};
    paint.text_size = 24;
    paint.text_scale_x = 1;
    void *face = host.typeface_create(nullptr, "monospace", MEGLER_GFX_MONOSPACE, 400, false);
    bool ok = face != nullptr;
    for (int position : {2, 4, 8}) {
        QRectF displayed;
        if (!QMetaObject::invokeMethod(editor, "positionToRectangle",
                                       Q_RETURN_ARG(QRectF, displayed), Q_ARG(int, position))) {
            ok = false;
            break;
        }
        const qreal measured = host.text_measure(nullptr, text.utf16(), position, &paint, face);
        if (std::abs(measured - displayed.x()) > 0.5) ok = false;
        for (const QSize size : {QSize(480, 800), QSize(800, 480)}) {
            const QRectF target = previewSceneTarget(size.width(), size.height(), 480, 800);
            const qreal scale = target.width() / 480.0;
            QPointF point;
            if (!previewScenePoint(target, QPointF(target.x() + displayed.x() * scale,
                                                    target.y() + 100 * scale),
                                   480, 800, true, &point) || std::abs(point.x() - measured) > 0.5)
                ok = false;
        }
    }
    if (!ok) std::fprintf(stderr, "Aurora text and Android cursor/selection positions differ\n");
    delete editor;
    return ok;
}

static bool testTextPrefixMeasurements(const megler_gfx_host &host)
{
    const QString samples[] = { QStringLiteral("office  text"), QString::fromUtf8("Cafe\u0301 😀 שלום"),
                                QString::fromUtf8("a\tb  漢字"), QStringLiteral("A\nB"), QString(),
                                QStringLiteral("   alpha  beta gamma delta   "),
                                QString::fromUtf8("سلام 👩‍👩‍👧‍👦 e\u0301  \t words"),
                                QStringLiteral("unbreakableword followed by words ").repeated(4) };
    for (const QString &input : samples) {
        QString printable = input;
        int line = input.size();
        for (int i = 0; i < input.size(); ++i) {
            const ushort c = input.at(i).unicode();
            if (c == '\n' && line == input.size()) line = i + 1;
            if (c == '\t') printable[i] = QLatin1Char(' ');
            else if (c < 0x20 || (c >= 0x7f && c <= 0x9f)) printable[i] = QChar(0x200b);
        }
        for (float scale : {0.5f, 1.0f, 1.75f}) {
            megler_gfx_paint paint = {};
            paint.text_size = 24;
            paint.text_scale_x = scale;
            paint.letter_spacing = 0.02f;
            std::vector<float> widths(size_t(input.size()), 0);
            host.text_widths(nullptr, input.utf16(), input.size(), &paint, nullptr, widths.data());
            QTextBoundaryFinder advances(QTextBoundaryFinder::Grapheme, printable);
            int start = 0;
            float previous = 0;
            for (int end = advances.toNextBoundary(); end >= 0; end = advances.toNextBoundary()) {
                const float measured = host.text_measure(nullptr, input.utf16(), end, &paint, nullptr);
                if (std::fabs(widths[size_t(start)] - (measured - previous)) > 0.001f) return false;
                for (int i = start + 1; i < end; ++i)
                    if (widths[size_t(i)] != 0) return false;
                previous = measured;
                start = end;
            }
            const QString lineText = printable.left(line);
            for (float limit : {0.0f, 1.0f, 13.0f, 47.0f, 100.0f, 1000.0f}) {
                QTextBoundaryFinder graphemes(QTextBoundaryFinder::Grapheme, lineText);
                int fit = 0;
                for (int end = graphemes.toNextBoundary(); end >= 0; end = graphemes.toNextBoundary()) {
                    if (host.text_measure(nullptr, input.utf16(), end, &paint, nullptr) > limit) break;
                    fit = end;
                }
                int wordFit = fit;
                if (fit != line) {
                    QTextBoundaryFinder boundaries(QTextBoundaryFinder::Line, lineText);
                    int best = 0;
                    for (int end = boundaries.toNextBoundary(); end >= 0; end = boundaries.toNextBoundary()) {
                        int trimmed = end;
                        while (trimmed > 0 && lineText.at(trimmed - 1).isSpace()) --trimmed;
                        if (host.text_measure(nullptr, input.utf16(), trimmed, &paint, nullptr) > limit) break;
                        best = end;
                    }
                    if (best) wordFit = best;
                }
                if (host.text_break(nullptr, input.utf16(), input.size(), limit, &paint, nullptr, false) != fit ||
                    host.text_break(nullptr, input.utf16(), input.size(), limit, &paint, nullptr, true) != wordFit)
                    return false;
            }
        }
    }
    return true;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const megler_gfx_host host = previewGraphics();
    megler_gfx_paint paint = {};
    paint.color = 0xff000000;
    paint.style = MEGLER_GFX_FILL;
    paint.text_size = 48;
    paint.text_scale_x = 1;
    paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
    paint.filter_mode = -1;

    if (!testTextPrefixMeasurements(host)) {
        std::fprintf(stderr, "Text prefix measurements changed\n");
        return 1;
    }
    if (!testCursorAlignment(host)) return 1;
    if (host.typeface_from_data(nullptr, nullptr, 100) ||
        host.typeface_from_data(nullptr, "bad font", 8) ||
        host.typeface_from_data(nullptr, "x", size_t(std::numeric_limits<int>::max()) + 1)) {
        std::fprintf(stderr, "Invalid embedded font accepted\n");
        return 1;
    }
    if (argc > 1) {
        std::atomic<bool> ok(true);
        std::vector<FontFixture> fixtures(size_t(argc - 1));
        for (int i = 1; i < argc; ++i)
            if (!loadFixture(fixtures[size_t(i - 1)], argv[i])) return 1;
        std::vector<std::thread> workers;
        for (int i = 1; i < argc; ++i)
            workers.emplace_back([&, i] { if (!testEmbeddedFont(host, paint, fixtures[size_t(i - 1)])) ok = false; });
        for (std::thread &worker : workers) worker.join();
        if (!ok) return 1;
    } else {
        std::fprintf(stderr, "Embedded font tests skipped: pass font file paths as arguments\n");
    }

    const QString narrow = QStringLiteral("I"), wide = QStringLiteral("W");
    const float narrowWidth = host.text_measure(nullptr, narrow.utf16(), narrow.size(), &paint, nullptr);
    const float wideWidth = host.text_measure(nullptr, wide.utf16(), wide.size(), &paint, nullptr);
    if (!(wideWidth > narrowWidth * 1.5f)) {
        std::fprintf(stderr, "System font did not produce distinct glyph widths: %f %f\n", narrowWidth, wideWidth);
        return 1;
    }

    const QString run = QString::fromUtf8("A😀B");
    float widths[4];
    host.text_widths(nullptr, run.utf16(), run.size(), &paint, nullptr, widths);
    const float total = widths[0] + widths[1] + widths[2] + widths[3];
    if (widths[2] != 0 || std::fabs(total - host.text_measure(nullptr, run.utf16(), run.size(), &paint, nullptr)) > 0.01f) {
        std::fprintf(stderr, "Text advances do not match the shaped run\n");
        return 1;
    }
    const float firstWidth = host.text_measure(nullptr, run.utf16(), 1, &paint, nullptr);
    if (host.text_break(nullptr, run.utf16(), run.size(), firstWidth, &paint, nullptr, false) != 1) {
        std::fprintf(stderr, "Text break split or included a character that does not fit\n");
        return 1;
    }

    megler_gfx_paint stretched = paint;
    stretched.text_scale_x = 2;
    if (std::fabs(host.text_measure(nullptr, wide.utf16(), wide.size(), &stretched, nullptr) - 2 * wideWidth) > 0.01f) {
        std::fprintf(stderr, "Horizontal text scaling changed the advance incorrectly\n");
        return 1;
    }
    const QString lines = QStringLiteral("A\nB");
    if (host.text_break(nullptr, lines.utf16(), lines.size(), 1000, &paint, nullptr, false) != 2) {
        std::fprintf(stderr, "Text break crossed a newline\n");
        return 1;
    }

    std::vector<uint32_t> pixels(100 * 100, 0xffffffff);
    void *canvas = host.canvas_new(nullptr, pixels.data(), 100, 100, 400);
    if (!canvas) return 1;
    const QString text = QStringLiteral("O");
    float bounds[4];
    host.text_bounds(nullptr, text.utf16(), text.size(), &paint, nullptr, bounds);
    host.draw_text(nullptr, canvas, text.utf16(), text.size(), 20, 70, &paint, nullptr, nullptr);
    host.canvas_free(nullptr, canvas);
    const int left = int(20 + bounds[0]), right = int(20 + bounds[2]);
    const int top = int(70 + bounds[1]), bottom = int(70 + bounds[3]);
    if (left < 0 || top < 0 || right >= 100 || bottom >= 100 || right <= left || bottom <= top) return 1;
    int black = 0, white = 0;
    for (int y = top; y <= bottom; ++y)
        for (int x = left; x <= right; ++x)
            (pixels[y * 100 + x] == 0xffffffff ? white : black)++;
    if (!black || !white || pixels[((top + bottom) / 2) * 100 + (left + right) / 2] != 0xffffffff) {
        std::fprintf(stderr, "Glyph outline did not preserve the counter in O\n");
        return 1;
    }
    std::fill(pixels.begin(), pixels.end(), 0xffffffff);
    canvas = host.canvas_new(nullptr, pixels.data(), 100, 100, 400);
    if (!canvas) return 1;
    paint.flags = MEGLER_GFX_ANTI_ALIAS;
    host.clip_rect(nullptr, canvas, 0, 0, 50, 100, MEGLER_GFX_CLIP_INTERSECT);
    host.draw_text(nullptr, canvas, text.utf16(), text.size(), 20, 70, &paint, nullptr, nullptr);
    host.canvas_free(nullptr, canvas);
    bool partial = false;
    for (int y = 0; y < 100; ++y) {
        for (int x = 0; x < 100; ++x) {
            const uint32_t pixel = pixels[y * 100 + x];
            if (x >= 50 && pixel != 0xffffffff) {
                std::fprintf(stderr, "Antialiased text escaped the clip\n");
                return 1;
            }
            if (pixel != 0xff000000 && pixel != 0xffffffff) partial = true;
        }
    }
    if (!partial) {
        std::fprintf(stderr, "Antialiased text has no partially covered pixels\n");
        return 1;
    }
    std::puts("Qt preview text OK");
    return 0;
}
