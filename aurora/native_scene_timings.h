#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_NATIVE_SCENE_TIMINGS_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_NATIVE_SCENE_TIMINGS_H

#include "native_gpu_metrics.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QMutex>
#include <QMutexLocker>
#include <QRunnable>
#include <QStandardPaths>
#include <QTextStream>
#include <QThreadPool>
#include <QDebug>
#include <QVector>
#include <algorithm>

class NativeSceneTimings
{
public:
    enum Stage { Record, Replay, Publish, Path, Update, Sync, Render, Interval, StageCount };
    enum Cache { BitmapPixels, TextRaster, Texture, CacheCount };
    enum IdentityClass { RootCommand, NodeCommand, OtherCommand, IdentityClassCount };
    struct NodeCounts {
        quint64 created = 0;
        quint64 removed = 0;
        quint64 hidden = 0;
        quint64 missingContent = 0;
        quint64 createdMissing = 0;
        quint64 swaps = 0;
        quint64 swapsMissing = 0;
        quint64 cacheMisses[CacheCount] = {};
    };
    struct TextCounts {
        quint64 repositioned = 0;
        quint64 imageUpdates = 0;
    };
    struct ChurnCounts {
        quint64 created[IdentityClassCount] = {};
        quint64 removed[IdentityClassCount] = {};
        quint64 removedWithRoot[IdentityClassCount] = {};
        quint64 repeatedCreated = 0;
        quint64 repeatedRemoved = 0;
        quint64 duplicateKeys = 0;
        quint64 nodeCreatedPriorIdInSegment = 0;
        quint64 nodeCreatedPriorIdAbsent = 0;
        quint64 nodeRemovedNextIdInSegment = 0;
        quint64 nodeRemovedNextIdAbsent = 0;
        quint64 pooledReused = 0;
        quint64 pooledGeometryReused = 0;
        quint64 segmentItemsCreated = 0;
        quint64 segmentItemsDestroyed = 0;
        quint64 rootsCreated = 0;
        quint64 rootsDestroyed = 0;
    };

    static NativeSceneTimings &instance()
    {
        static NativeSceneTimings timings;
        return timings;
    }

    qint64 now() const { return m_clock.nsecsElapsed(); }

    void waitForReports() { m_reportPool.waitForDone(); }

    void add(Stage stage, qint64 nanos)
    {
        if (nanos < 0) return;
        QMutexLocker lock(&m_mutex);
        m_total[stage] += nanos;
        ++m_count[stage];
    }

    void begin(Stage stage)
    {
        QMutexLocker lock(&m_mutex);
        m_started[stage] = now();
    }

    void addAggregate(Stage stage, quint64 nanos, quint64 count)
    {
        QMutexLocker lock(&m_mutex);
        m_total[stage] += nanos;
        m_count[stage] += count;
    }

    void delegateCreated()
    {
        QMutexLocker lock(&m_mutex);
        ++m_delegates;
    }

    void scenePublished(int commands)
    {
        QMutexLocker lock(&m_mutex);
        if (!m_publishedFrames || commands < m_minCommands)
            m_minCommands = commands;
        if (!m_publishedFrames || commands > m_maxCommands)
            m_maxCommands = commands;
        ++m_publishedFrames;
        if (commands == 0)
            ++m_emptyPublishedFrames;
        if (m_frameCommandCounts.size() < 512)
            m_frameCommandCounts.append(commands);
        else
            ++m_droppedFrameCounts;
    }

    void nodesChanged(quint64 created, quint64 removed, qint64 hiddenDelta,
                      quint64 createdMissing = 0, qint64 missingDelta = 0,
                      quint64 textRepositioned = 0, quint64 textImageUpdates = 0,
                      const ChurnCounts *churn = nullptr)
    {
        QMutexLocker lock(&m_mutex);
        m_nodeCounts.created += created;
        m_nodeCounts.removed += removed;
        Q_ASSERT(hiddenDelta >= 0 || m_nodeCounts.hidden >= quint64(-hiddenDelta));
        if (hiddenDelta < 0)
            m_nodeCounts.hidden -= quint64(-hiddenDelta);
        else
            m_nodeCounts.hidden += quint64(hiddenDelta);
        m_nodeCounts.createdMissing += createdMissing;
        Q_ASSERT(missingDelta >= 0 || m_nodeCounts.missingContent >= quint64(-missingDelta));
        if (missingDelta < 0)
            m_nodeCounts.missingContent -= quint64(-missingDelta);
        else
            m_nodeCounts.missingContent += quint64(missingDelta);
        m_textCounts.repositioned += textRepositioned;
        m_textCounts.imageUpdates += textImageUpdates;
        if (churn)
            mergeChurnLocked(*churn);
    }

    void cacheMiss(Cache cache)
    {
        QMutexLocker lock(&m_mutex);
        ++m_nodeCounts.cacheMisses[cache];
    }

    void gpuFrame(const AuroraGpuFrameMetrics &frame)
    {
        QMutexLocker lock(&m_mutex);
        ++m_gpuFrames;
        if (frame.calls) ++m_gpuHookedFrames;
        m_gpuDraws += frame.draws;
        m_gpuStateCalls += frame.stateCalls;
        m_gpuUploads += frame.uploads;
        m_gpuUploadBytes += frame.uploadBytes;
        m_gpuUnknownUploads += frame.unknownUploads;
        m_gpuMaxDraws = qMax(m_gpuMaxDraws, quint64(frame.draws));
        m_gpuMaxUploadBytes = qMax(m_gpuMaxUploadBytes, quint64(frame.uploadBytes));
    }

    void transportFinished(qint64 nanos, quint64 bytes, bool success)
    {
        QMutexLocker lock(&m_mutex);
        ++m_transports;
        if (!success) ++m_failedTransports;
        m_transportNanos += qMax<qint64>(0, nanos);
        m_transportMaxNanos = qMax(m_transportMaxNanos, nanos);
        m_transportBytes += bytes;
    }

    // One decoded embedded scene packet in the manager.
    void sceneWireDecoded(quint64 packetBytes, quint64 inlineImages, quint64 inlineBytes,
                          quint64 reusedImages, quint64 reusedBytes, quint64 evictedImages,
                          qint64 decodeNanos, bool success)
    {
        QMutexLocker lock(&m_mutex);
        ++m_wireFrames;
        if (!success) ++m_wireFailed;
        m_wireBytes += packetBytes;
        m_wireMaxBytes = qMax(m_wireMaxBytes, packetBytes);
        m_wireInlineImages += inlineImages;
        m_wireInlineBytes += inlineBytes;
        m_wireReusedImages += reusedImages;
        m_wireReusedBytes += reusedBytes;
        m_wireEvicted += evictedImages;
        m_wireDecodeNanos += qMax<qint64>(0, decodeNanos);
        m_wireDecodeMaxNanos = qMax(m_wireDecodeMaxNanos, decodeNanos);
    }

    void churnChanged(const ChurnCounts &counts)
    {
        QMutexLocker lock(&m_mutex);
        mergeChurnLocked(counts);
    }

    ChurnCounts takeChurnCounts()
    {
        QMutexLocker lock(&m_mutex);
        return takeChurnCountsLocked();
    }

    NodeCounts takeNodeCounts()
    {
        QMutexLocker lock(&m_mutex);
        return takeNodeCountsLocked();
    }

    TextCounts takeTextCounts()
    {
        QMutexLocker lock(&m_mutex);
        const TextCounts result = m_textCounts;
        m_textCounts = TextCounts();
        return result;
    }

    void end(Stage stage)
    {
        const qint64 current = now();
        QMutexLocker lock(&m_mutex);
        if (m_started[stage] > 0) {
            m_total[stage] += current - m_started[stage];
            ++m_count[stage];
            m_started[stage] = 0;
        }
    }

    void frameSwapped()
    {
        const qint64 current = now();
        QMutexLocker lock(&m_mutex);
        if (m_lastSwap > 0) {
            const qint64 interval = current - m_lastSwap;
            m_total[Interval] += interval;
            ++m_count[Interval];
            if (interval > 25000000LL)
                ++m_intervalsOver25ms;
            if (interval > 33000000LL)
                ++m_intervalsOver33ms;
            if (interval > 50000000LL)
                ++m_intervalsOver50ms;
            if (m_intervals.size() < 4096)
                m_intervals.append(interval);
            else
                ++m_droppedIntervals;
            if (m_count[Interval] == 1 || interval < m_minInterval)
                m_minInterval = interval;
            if (interval > m_maxInterval) {
                m_maxInterval = interval;
                m_maxIntervalUtc = QDateTime::currentDateTimeUtc();
            }
        }
        m_lastSwap = current;
        ++m_nodeCounts.swaps;
        if (m_nodeCounts.missingContent)
            ++m_nodeCounts.swapsMissing;
        if (current - m_lastReport < 5000000000LL || m_reportPending)
            return;
        m_reportPending = true;
        m_reportPool.start(new ReportTask(this));
    }

private:
    class ReportTask : public QRunnable
    {
    public:
        explicit ReportTask(NativeSceneTimings *owner) : m_owner(owner) {}
        void run() override
        {
            m_owner->writeReport();
            QMutexLocker lock(&m_owner->m_mutex);
            m_owner->m_reportPending = false;
        }
    private:
        NativeSceneTimings *m_owner;
    };

    void writeReport()
    {
        QMutexLocker lock(&m_mutex);
        const qint64 current = now();
        const NodeCounts nodes = takeNodeCountsLocked();
        const ChurnCounts churn = takeChurnCountsLocked();
        const QString nodeLine = QStringLiteral("Native scene nodes: created=%1 removed=%2 hidden=%3 empty=%4 new_empty=%5 empty_swaps=%6/%7 cache_miss=%8/%9/%10")
            .arg(nodes.created).arg(nodes.removed).arg(nodes.hidden)
            .arg(nodes.missingContent).arg(nodes.createdMissing)
            .arg(nodes.swapsMissing).arg(nodes.swaps)
            .arg(nodes.cacheMisses[BitmapPixels]).arg(nodes.cacheMisses[TextRaster])
            .arg(nodes.cacheMisses[Texture]);
        const QString textLine = QStringLiteral("Native scene text: repositioned=%1 image_updates=%2")
            .arg(m_textCounts.repositioned).arg(m_textCounts.imageUpdates);
        const QString frameLine = QStringLiteral("Native scene frames: published=%1 empty=%2 min=%3 max=%4 dropped=%5")
            .arg(m_publishedFrames).arg(m_emptyPublishedFrames).arg(m_minCommands)
            .arg(m_maxCommands).arg(m_droppedFrameCounts);
        const QString churnLine = QStringLiteral("Native scene churn: root=%1/%2 node=%3/%4 other=%5/%6 repeat=%7/%8 duplicates=%9")
            .arg(churn.created[RootCommand]).arg(churn.removed[RootCommand])
            .arg(churn.created[NodeCommand]).arg(churn.removed[NodeCommand])
            .arg(churn.created[OtherCommand]).arg(churn.removed[OtherCommand])
            .arg(churn.repeatedCreated).arg(churn.repeatedRemoved).arg(churn.duplicateKeys);
        const QString segmentLine = QStringLiteral("Native scene segments: item=%1/%2 qsg=%3/%4 removed_with_root=%5/%6/%7")
            .arg(churn.segmentItemsCreated).arg(churn.segmentItemsDestroyed)
            .arg(churn.rootsCreated).arg(churn.rootsDestroyed)
            .arg(churn.removedWithRoot[RootCommand]).arg(churn.removedWithRoot[NodeCommand])
            .arg(churn.removedWithRoot[OtherCommand]);
        const QString identityLine = QStringLiteral(
            "Native scene segment IDs: created_prev_present=%1 created_prev_absent=%2"
            " removed_next_present=%3 removed_next_absent=%4")
            .arg(churn.nodeCreatedPriorIdInSegment).arg(churn.nodeCreatedPriorIdAbsent)
            .arg(churn.nodeRemovedNextIdInSegment).arg(churn.nodeRemovedNextIdAbsent);
        const QString poolLine = QStringLiteral("Native scene pool: reused=%1 geometry=%2")
            .arg(churn.pooledReused).arg(churn.pooledGeometryReused);
        const QString gpuLine = QStringLiteral(
            "Native scene GPU: frames=%1 hooked=%2 draws=%3 draw_max=%4 state_calls=%5"
            " uploads=%6 upload_bytes=%7 upload_max_bytes=%8"
            " transports=%9 transport_failed=%10 transport_us=%11 transport_max_us=%12 transport_bytes=%13"
            " upload_unknown=%14")
            .arg(m_gpuFrames).arg(m_gpuHookedFrames).arg(m_gpuDraws).arg(m_gpuMaxDraws)
            .arg(m_gpuStateCalls).arg(m_gpuUploads).arg(m_gpuUploadBytes).arg(m_gpuMaxUploadBytes)
            .arg(m_transports).arg(m_failedTransports).arg(m_transportNanos / 1000)
            .arg(m_transportMaxNanos / 1000).arg(m_transportBytes).arg(m_gpuUnknownUploads);
        const QString wireLine = !m_wireFrames ? QString() : QStringLiteral(
            "Native scene wire: frames=%1 failed=%2 bytes=%3 bytes_max=%4 inline=%5 inline_bytes=%6"
            " reused=%7 reused_bytes=%8 evicted=%9 decode_us=%10 decode_max_us=%11")
            .arg(m_wireFrames).arg(m_wireFailed).arg(m_wireBytes).arg(m_wireMaxBytes)
            .arg(m_wireInlineImages).arg(m_wireInlineBytes).arg(m_wireReusedImages)
            .arg(m_wireReusedBytes).arg(m_wireEvicted).arg(m_wireDecodeNanos / 1000)
            .arg(m_wireDecodeMaxNanos / 1000);
        std::sort(m_intervals.begin(), m_intervals.end());
        const auto percentile = [this](int percent) -> double {
            if (m_intervals.isEmpty() || m_droppedIntervals) return -1;
            const int index = (m_intervals.size() * percent + 99) / 100 - 1;
            return double(m_intervals.at(index)) / 1e6;
        };
        const double elapsed = double(current - m_lastReport) / 1e9;
        const QString timingLine = QStringLiteral(
            "Native scene frame timing: elapsed_s=%1 swaps=%2 fps=%3 interval_samples=%4 "
            "p50_ms=%5 p95_ms=%6 p99_ms=%7 max_ms=%8 max_utc=%9 over33=%10 over50=%11 dropped=%12 "
            "min_ms=%13 mean_ms=%14")
            .arg(elapsed, 0, 'f', 3).arg(nodes.swaps)
            .arg(elapsed > 0 ? double(nodes.swaps) / elapsed : 0, 0, 'f', 2)
            .arg(m_count[Interval]).arg(percentile(50), 0, 'f', 2)
            .arg(percentile(95), 0, 'f', 2).arg(percentile(99), 0, 'f', 2)
            .arg(double(m_maxInterval) / 1e6, 0, 'f', 2)
            .arg(m_maxIntervalUtc.isValid() ? m_maxIntervalUtc.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss.zzzZ"))
                                           : QStringLiteral("unavailable"))
            .arg(m_intervalsOver33ms).arg(m_intervalsOver50ms).arg(m_droppedIntervals)
            .arg(double(m_minInterval) / 1e6, 0, 'f', 2)
            .arg(m_count[Interval] ? double(m_total[Interval]) / double(m_count[Interval]) / 1e6 : 0.0, 0, 'f', 2);
        QString report;
        {
            QTextStream out(&report);
            const bool hasIntervals = m_count[Interval] != 0;
            out << "utc=" << QDateTime::currentDateTimeUtc().toString(Qt::ISODate)
                << " elapsed_s=" << double(current - m_lastReport) / 1e9;
            const char *names[] = {"record_ms", "replay_ms", "publish_ms", "path_ms", "update_ms", "sync_ms", "render_ms", "interval_ms"};
            for (int i = 0; i < StageCount; ++i) {
                out << ' ' << names[i] << '=';
                if (m_count[i]) out << double(m_total[i]) / double(m_count[i]) / 1e6;
                else out << "unavailable";
                out << ' ' << names[i] << "_samples=" << m_count[i];
            }
            out << " delegates_created=" << m_delegates
                << " nodes_created=" << nodes.created << " nodes_removed=" << nodes.removed
                << " nodes_hidden=" << nodes.hidden << " nodes_empty=" << nodes.missingContent
                << " nodes_created_empty=" << nodes.createdMissing
                << " swaps=" << nodes.swaps << " swaps_with_empty=" << nodes.swapsMissing
                << " bitmap_pixel_misses=" << nodes.cacheMisses[BitmapPixels]
                << " text_raster_misses=" << nodes.cacheMisses[TextRaster]
                << " texture_misses=" << nodes.cacheMisses[Texture]
                << " text_repositions=" << m_textCounts.repositioned
                << " text_image_updates=" << m_textCounts.imageUpdates
                << " churn_root_created=" << churn.created[RootCommand]
                << " churn_root_removed=" << churn.removed[RootCommand]
                << " churn_node_created=" << churn.created[NodeCommand]
                << " churn_node_removed=" << churn.removed[NodeCommand]
                << " churn_other_created=" << churn.created[OtherCommand]
                << " churn_other_removed=" << churn.removed[OtherCommand]
                << " churn_repeated_created=" << churn.repeatedCreated
                << " churn_repeated_removed=" << churn.repeatedRemoved
                << " churn_duplicate_keys=" << churn.duplicateKeys
                << " node_created_prior_id_in_segment=" << churn.nodeCreatedPriorIdInSegment
                << " node_created_prior_id_absent=" << churn.nodeCreatedPriorIdAbsent
                << " node_removed_next_id_in_segment=" << churn.nodeRemovedNextIdInSegment
                << " node_removed_next_id_absent=" << churn.nodeRemovedNextIdAbsent
                << " pool_reused=" << churn.pooledReused
                << " pool_geometry_reused=" << churn.pooledGeometryReused
                << " segment_items_created=" << churn.segmentItemsCreated
                << " segment_items_destroyed=" << churn.segmentItemsDestroyed
                << " segment_roots_created=" << churn.rootsCreated
                << " segment_roots_destroyed=" << churn.rootsDestroyed
                << " root_removed_with_segment=" << churn.removedWithRoot[RootCommand]
                << " node_removed_with_segment=" << churn.removedWithRoot[NodeCommand]
                << " other_removed_with_segment=" << churn.removedWithRoot[OtherCommand]
                << " interval_over_25ms=" << m_intervalsOver25ms
                << " interval_max_ms=";
            if (hasIntervals)
                out << double(m_maxInterval) / 1e6;
            else
                out << "unavailable";
            out << " scene_empty_published=" << m_emptyPublishedFrames
                << " scene_published=" << m_publishedFrames
                << " scene_counts_dropped=" << m_droppedFrameCounts
                << " scene_command_counts=";
            if (m_frameCommandCounts.isEmpty())
                out << "none";
            else {
                for (int i = 0; i < m_frameCommandCounts.size(); ++i) {
                    if (i)
                        out << ',';
                    out << m_frameCommandCounts.at(i);
                }
            }
            out << '\n';
            out << gpuLine << '\n';
            if (!wireLine.isEmpty()) out << wireLine << '\n';
            out.flush();
        }
        for (int i = 0; i < StageCount; ++i) {
            m_total[i] = 0;
            m_count[i] = 0;
        }
        m_textCounts = TextCounts();
        m_gpuFrames = m_gpuHookedFrames = m_gpuDraws = m_gpuMaxDraws = 0;
        m_gpuStateCalls = m_gpuUploads = m_gpuUploadBytes = m_gpuMaxUploadBytes = 0;
        m_gpuUnknownUploads = 0;
        m_transports = m_failedTransports = m_transportBytes = 0;
        m_transportNanos = m_transportMaxNanos = 0;
        m_wireFrames = m_wireFailed = m_wireBytes = m_wireMaxBytes = 0;
        m_wireInlineImages = m_wireInlineBytes = m_wireReusedImages = m_wireReusedBytes = 0;
        m_wireEvicted = 0;
        m_wireDecodeNanos = m_wireDecodeMaxNanos = 0;
        m_intervalsOver25ms = 0;
        m_intervalsOver33ms = 0;
        m_intervalsOver50ms = 0;
        m_maxInterval = 0;
        m_minInterval = 0;
        m_maxIntervalUtc = QDateTime();
        m_intervals.clear();
        m_droppedIntervals = 0;
        m_publishedFrames = 0;
        m_emptyPublishedFrames = 0;
        m_minCommands = 0;
        m_maxCommands = 0;
        m_droppedFrameCounts = 0;
        m_frameCommandCounts.clear();
        m_delegates = 0;
        m_lastReport = current;
        lock.unlock();
        const QString path = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
            + QStringLiteral("/NativeSceneFrameMetrics-%1.txt").arg(QCoreApplication::applicationPid());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            if (!m_reportedFileError)
                qWarning().noquote() << "Native scene timing log could not be opened:" << file.errorString();
            m_reportedFileError = true;
        } else {
            m_reportedFileError = false;
            const QByteArray bytes = report.toUtf8();
            if (file.write(bytes) != bytes.size() || !file.flush())
                qWarning().noquote() << "Native scene timing log could not be written:" << file.errorString();
            file.close();
        }
        qInfo().noquote() << nodeLine;
        qInfo().noquote() << textLine;
        qInfo().noquote() << frameLine;
        qInfo().noquote() << churnLine;
        qInfo().noquote() << segmentLine;
        qInfo().noquote() << identityLine;
        qInfo().noquote() << poolLine;
        qInfo().noquote() << timingLine;
        qInfo().noquote() << gpuLine;
        if (!wireLine.isEmpty()) qInfo().noquote() << wireLine;
    }

    NativeSceneTimings()
    {
        m_clock.start();
        m_reportPool.setMaxThreadCount(1);
    }
    ~NativeSceneTimings() { waitForReports(); }
    void mergeChurnLocked(const ChurnCounts &counts)
    {
        for (int i = 0; i < IdentityClassCount; ++i) {
            m_churnCounts.created[i] += counts.created[i];
            m_churnCounts.removed[i] += counts.removed[i];
            m_churnCounts.removedWithRoot[i] += counts.removedWithRoot[i];
        }
        m_churnCounts.repeatedCreated += counts.repeatedCreated;
        m_churnCounts.repeatedRemoved += counts.repeatedRemoved;
        m_churnCounts.duplicateKeys += counts.duplicateKeys;
        m_churnCounts.nodeCreatedPriorIdInSegment += counts.nodeCreatedPriorIdInSegment;
        m_churnCounts.nodeCreatedPriorIdAbsent += counts.nodeCreatedPriorIdAbsent;
        m_churnCounts.nodeRemovedNextIdInSegment += counts.nodeRemovedNextIdInSegment;
        m_churnCounts.nodeRemovedNextIdAbsent += counts.nodeRemovedNextIdAbsent;
        m_churnCounts.pooledReused += counts.pooledReused;
        m_churnCounts.pooledGeometryReused += counts.pooledGeometryReused;
        m_churnCounts.segmentItemsCreated += counts.segmentItemsCreated;
        m_churnCounts.segmentItemsDestroyed += counts.segmentItemsDestroyed;
        m_churnCounts.rootsCreated += counts.rootsCreated;
        m_churnCounts.rootsDestroyed += counts.rootsDestroyed;
    }
    NodeCounts takeNodeCountsLocked()
    {
        const NodeCounts result = m_nodeCounts;
        m_nodeCounts.created = 0;
        m_nodeCounts.removed = 0;
        m_nodeCounts.createdMissing = 0;
        m_nodeCounts.swaps = 0;
        m_nodeCounts.swapsMissing = 0;
        for (int i = 0; i < CacheCount; ++i)
            m_nodeCounts.cacheMisses[i] = 0;
        return result;
    }
    ChurnCounts takeChurnCountsLocked()
    {
        const ChurnCounts result = m_churnCounts;
        m_churnCounts = ChurnCounts();
        return result;
    }
    QElapsedTimer m_clock;
    QMutex m_mutex;
    qint64 m_total[StageCount] = {};
    qint64 m_started[StageCount] = {};
    quint64 m_count[StageCount] = {};
    quint64 m_delegates = 0;
    NodeCounts m_nodeCounts;
    ChurnCounts m_churnCounts;
    TextCounts m_textCounts;
    quint64 m_gpuFrames = 0, m_gpuHookedFrames = 0, m_gpuDraws = 0, m_gpuMaxDraws = 0;
    quint64 m_gpuStateCalls = 0, m_gpuUploads = 0, m_gpuUploadBytes = 0, m_gpuMaxUploadBytes = 0;
    quint64 m_gpuUnknownUploads = 0;
    quint64 m_transports = 0, m_failedTransports = 0, m_transportBytes = 0;
    qint64 m_transportNanos = 0, m_transportMaxNanos = 0;
    quint64 m_wireFrames = 0, m_wireFailed = 0, m_wireBytes = 0, m_wireMaxBytes = 0;
    quint64 m_wireInlineImages = 0, m_wireInlineBytes = 0;
    quint64 m_wireReusedImages = 0, m_wireReusedBytes = 0, m_wireEvicted = 0;
    qint64 m_wireDecodeNanos = 0, m_wireDecodeMaxNanos = 0;
    quint64 m_intervalsOver25ms = 0;
    quint64 m_intervalsOver33ms = 0;
    quint64 m_intervalsOver50ms = 0;
    qint64 m_maxInterval = 0;
    qint64 m_minInterval = 0;
    QDateTime m_maxIntervalUtc;
    QVector<qint64> m_intervals;
    quint64 m_droppedIntervals = 0;
    bool m_reportedFileError = false;
    quint64 m_publishedFrames = 0;
    quint64 m_emptyPublishedFrames = 0;
    int m_minCommands = 0;
    int m_maxCommands = 0;
    quint64 m_droppedFrameCounts = 0;
    QVector<int> m_frameCommandCounts;
    qint64 m_lastSwap = 0;
    qint64 m_lastReport = 0;
    // At most one report is queued or writing; a slow sink accumulates counters, not tasks.
    bool m_reportPending = false;
    QThreadPool m_reportPool;
};

class NativeSceneTimedScope
{
public:
    explicit NativeSceneTimedScope(NativeSceneTimings::Stage stage)
        : m_stage(stage), m_start(NativeSceneTimings::instance().now()) {}
    ~NativeSceneTimedScope()
    {
        NativeSceneTimings &timings = NativeSceneTimings::instance();
        timings.add(m_stage, timings.now() - m_start);
    }
private:
    NativeSceneTimings::Stage m_stage;
    qint64 m_start;
};

#endif
