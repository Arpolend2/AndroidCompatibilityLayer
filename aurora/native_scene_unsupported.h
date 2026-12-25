#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_NATIVE_SCENE_UNSUPPORTED_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_NATIVE_SCENE_UNSUPPORTED_H

#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStringList>
#include <QVector>
#include <algorithm>
#include <limits>

class NativeSceneUnsupported
{
public:
    struct Reason { const char *description; const char *code; };

    static const QVector<Reason> &reasons()
    {
        static const QVector<Reason> values = {
            {"non-rectangular clip", "clip"},
            {"non-rectangular clip path", "clip_path"},
            {"shader", "shader"},
            {"shader linear", "shader_linear"},
            {"shader radial", "shader_radial"},
            {"shader sweep", "shader_sweep"},
            {"shader bitmap", "shader_bitmap"},
            {"color filter", "shape_filter"},
            {"paint shadow", "shape_shadow"},
            {"non-src-over blend", "shape_blend"},
            {"path shader", "path_shader"},
            {"path color filter", "path_filter"},
            {"path shadow", "path_shadow"},
            {"path blend mode", "path_blend"},
            {"path paint style", "path_style"},
            {"invalid or empty path", "empty_path"},
            {"save-layer blend mode", "layer_blend"},
            {"save-layer blur", "layer_blur"},
            {"partial clear", "partial_clear"},
            {"partial SRC draw-color", "partial_src"},
            {"draw-color blend mode", "color_blend"},
            {"bitmap color filter", "bitmap_filter"},
            {"bitmap filter CLEAR", "bitmap_filter_clear"},
            {"bitmap filter SRC", "bitmap_filter_src"},
            {"bitmap filter SRC_OVER", "bitmap_filter_src_over"},
            {"bitmap filter DST_OVER", "bitmap_filter_dst_over"},
            {"bitmap filter DST_IN", "bitmap_filter_dst_in"},
            {"bitmap filter SRC_OUT", "bitmap_filter_src_out"},
            {"bitmap filter DST_OUT", "bitmap_filter_dst_out"},
            {"bitmap filter SRC_ATOP", "bitmap_filter_src_atop"},
            {"bitmap filter DST_ATOP", "bitmap_filter_dst_atop"},
            {"bitmap filter XOR", "bitmap_filter_xor"},
            {"bitmap filter ADD", "bitmap_filter_add"},
            {"bitmap filter MULTIPLY", "bitmap_filter_multiply"},
            {"bitmap filter SCREEN", "bitmap_filter_screen"},
            {"bitmap filter OVERLAY", "bitmap_filter_overlay"},
            {"bitmap filter DARKEN", "bitmap_filter_darken"},
            {"bitmap filter LIGHTEN", "bitmap_filter_lighten"},
            {"bitmap shadow", "bitmap_shadow"},
            {"bitmap blend mode", "bitmap_blend"},
            {"invalid or flipped bitmap rectangle", "bitmap_rect"},
            {"bitmap edge antialiasing is ignored", "bitmap_aa"},
            {"missing scene operation identity", "identity"},
            {"text shader", "text_shader"},
            {"text color filter", "text_filter"},
            {"text shadow", "text_shadow"},
            {"text blend mode", "text_blend"},
            {"text skew (ignored)", "text_skew"},
            {"Android typeface mapping (Aurora theme font used)", "font"},
            {"unavailable native EGL texture", "egl"},
            {"pre-rasterized text path", "text_path"},
            {"rasterized text bitmap", "text_bitmap"},
            {"", "other"}
        };
        return values;
    }

    static int reasonIndex(const QString &description)
    {
        static const QHash<QString, int> indices = []() {
            QHash<QString, int> result;
            const QVector<Reason> &values = reasons();
            for (int i = 0; i + 1 < values.size(); ++i)
                result.insert(QString::fromLatin1(values[i].description), i);
            return result;
        }();
        return indices.value(description, reasons().size() - 1);
    }

    static QString safeDescription(const QString &description)
    {
        const Reason &reason = reasons()[reasonIndex(description)];
        return QLatin1String(*reason.description ? reason.description : reason.code);
    }

    static void recordOccurrence(const QString &description)
    {
        Occurrences &data = occurrences();
        QMutexLocker lock(&data.mutex);
        quint64 &count = data.counts[reasonIndex(description)];
        if (count != std::numeric_limits<quint64>::max())
            ++count;
    }

    static QString occurrenceReport()
    {
        Occurrences &data = occurrences();
        QMutexLocker lock(&data.mutex);
        QString result = QStringLiteral("\nNative scene unsupported occurrences:\n");
        for (int i = 0; i < reasons().size(); ++i) {
            if (data.counts[i])
                result += QStringLiteral("%1=%2\n").arg(QLatin1String(reasons()[i].code))
                              .arg(data.counts[i]);
        }
        return result;
    }

    static const QRegularExpression &summaryPattern()
    {
        static const QRegularExpression pattern = []() {
            QStringList codes;
            for (const Reason &reason : reasons())
                codes.append(QString::fromLatin1(reason.code));
            const QString item = QStringLiteral("(?:%1):[0-9]{1,20}").arg(codes.join(QLatin1Char('|')));
            return QRegularExpression(QStringLiteral(
                "\\ANative scene signals: frames=([0-9]{1,20}) affected=([0-9]{1,20}) "
                "top=(none|%1(?:,%1){0,2}) more=([0-9]{1,2})\\z").arg(item));
        }();
        return pattern;
    }

    void begin(qint64 now)
    {
        if (m_start < 0)
            m_start = now;
        m_frameMask = 0;
        m_active = true;
    }

    void record(const QString &reason)
    {
        if (!m_active)
            return;
        const int index = reasonIndex(reason);
        m_frameMask |= quint64(1) << index;
    }

    QString finish(qint64 now, bool accepted)
    {
        if (!m_active)
            return QString();
        m_active = false;
        if (!accepted)
            return QString();
        ++m_frames;
        if (m_frameMask)
            ++m_affected;
        for (int i = 0; i < reasons().size(); ++i)
            if (m_frameMask & (quint64(1) << i))
                ++m_counts[i];
        if (now - m_start < 5000000000LL)
            return QString();

        QVector<int> order;
        for (int i = 0; i < reasons().size(); ++i)
            if (m_counts[i])
                order.append(i);
        std::sort(order.begin(), order.end(), [this](int a, int b) {
            if (m_counts[a] != m_counts[b])
                return m_counts[a] > m_counts[b];
            return qstrcmp(reasons()[a].code, reasons()[b].code) < 0;
        });
        QStringList top;
        for (int i = 0; i < qMin(3, order.size()); ++i)
            top.append(QStringLiteral("%1:%2").arg(QLatin1String(reasons()[order[i]].code))
                       .arg(m_counts[order[i]]));
        const QString result = QStringLiteral("Native scene signals: frames=%1 affected=%2 top=%3 more=%4")
            .arg(m_frames).arg(m_affected)
            .arg(top.isEmpty() ? QStringLiteral("none") : top.join(QLatin1Char(',')))
            .arg(qMax(0, order.size() - 3));
        m_frames = 0;
        m_affected = 0;
        m_counts.fill(0);
        m_start = now;
        return result;
    }

private:
    struct Occurrences {
        QMutex mutex;
        QVector<quint64> counts = QVector<quint64>(reasons().size(), 0);
    };

    static Occurrences &occurrences()
    {
        static Occurrences data;
        return data;
    }

    qint64 m_start = -1;
    bool m_active = false;
    quint64 m_frameMask = 0;
    quint64 m_frames = 0;
    quint64 m_affected = 0;
    QVector<quint64> m_counts = QVector<quint64>(reasons().size(), 0);
};

#endif
