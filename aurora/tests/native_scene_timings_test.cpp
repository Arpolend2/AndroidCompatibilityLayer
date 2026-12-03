#include "../native_scene_timings.h"

#include <QDir>
#include <QTemporaryDir>
#include <QThread>
#include <atomic>
#include <cstdio>
#include <thread>

static QString segmentIdLine;
static QString poolLine;
static QString timingLine;
static QString textLine;
static QString frameLine;
static QString gpuLine;
static QString wireLine;
static std::atomic<bool> blockOutput{false};
static std::atomic<bool> outputEntered{false};
static std::atomic<bool> releaseOutput{false};
static std::atomic<bool> outputFinished{false};

static void captureMessage(QtMsgType, const QMessageLogContext &, const QString &message)
{
    if (blockOutput && message.startsWith(QLatin1String("Native scene nodes:"))) {
        outputEntered = true;
        while (!releaseOutput)
            QThread::msleep(1);
    }
    if (message.startsWith(QLatin1String("Native scene wire:")))
        wireLine = message;
    if (message.startsWith(QLatin1String("Native scene segment IDs:")))
        segmentIdLine = message;
    if (message.startsWith(QLatin1String("Native scene pool:")))
        poolLine = message;
    if (message.startsWith(QLatin1String("Native scene frame timing:")))
        timingLine = message;
    if (message.startsWith(QLatin1String("Native scene text:")))
        textLine = message;
    if (message.startsWith(QLatin1String("Native scene frames:")))
        frameLine = message;
    if (message.startsWith(QLatin1String("Native scene GPU:"))) {
        gpuLine = message;
        outputFinished = true;
    }
}

static int blockedOutputTest(NativeSceneTimings &timings)
{
    timings.frameSwapped();
    QThread::msleep(5050);
    blockOutput = true;
    std::atomic<bool> swapReturned{false};
    std::atomic<bool> producerReturned{false};
    std::thread swap([&] {
        timings.frameSwapped();
        swapReturned = true;
    });
    QElapsedTimer deadline;
    deadline.start();
    while (!outputEntered && deadline.elapsed() < 2000)
        QThread::msleep(1);
    std::thread producer([&] {
        timings.add(NativeSceneTimings::Replay, 123000);
        timings.scenePublished(7);
        timings.frameSwapped();
        producerReturned = true;
    });
    deadline.restart();
    while ((!swapReturned || !producerReturned) && deadline.elapsed() < 2000)
        QThread::msleep(1);
    const bool independent = outputEntered && swapReturned && producerReturned;
    releaseOutput = true;
    swap.join();
    producer.join();
    timings.waitForReports();
    deadline.restart();
    while (!outputFinished && deadline.elapsed() < 2000)
        QThread::msleep(1);
    if (!independent || !outputFinished) {
        std::fprintf(stderr, "Frame/producer waited for the blocked timing output\n");
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    QTemporaryDir home;
    if (!home.isValid())
        return 1;
    qputenv("HOME", home.path().toUtf8());
    QCoreApplication app(argc, argv);
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!QDir().mkpath(documents))
        return 1;
    const QString path = documents + QStringLiteral("/NativeSceneFrameMetrics-%1.txt")
                           .arg(QCoreApplication::applicationPid());
    const bool unavailable = argc == 2 && QByteArray(argv[1]) == "--unavailable";
    if (unavailable && !QDir().mkpath(path))
        return 1;
    qInstallMessageHandler(captureMessage);
    NativeSceneTimings &timings = NativeSceneTimings::instance();
    if (argc == 2 && QByteArray(argv[1]) == "--blocked-output")
        return blockedOutputTest(timings);
    AuroraGpuFrameMetrics gpu;
    gpu.calls = 10;
    gpu.draws = 3;
    gpu.stateCalls = 5;
    gpu.uploads = 1;
    gpu.uploadBytes = 640;
    gpu.unknownUploads = 2;
    timings.gpuFrame(gpu);
    timings.transportFinished(1234000, 614400, true);
    timings.transportFinished(2500000, 0, false);
    timings.sceneWireDecoded(9000, 2, 8192, 0, 0, 0, 1500000, true);
    timings.sceneWireDecoded(700, 0, 0, 2, 8192, 1, 300000, true);
    timings.sceneWireDecoded(40, 0, 0, 0, 0, 0, 1000, false);
    timings.frameSwapped();
    timings.nodesChanged(0, 0, 0, 0, 0, 7, 9);
    timings.scenePublished(900);
    timings.scenePublished(300);
    timings.scenePublished(900);
    for (int i = 0; i < 509; ++i)
        timings.scenePublished(7);
    timings.scenePublished(0);
    NativeSceneTimings::ChurnCounts churn;
    churn.created[NativeSceneTimings::NodeCommand] = 2;
    churn.rootsCreated = 1;
    churn.nodeCreatedPriorIdInSegment = 2;
    churn.nodeRemovedNextIdAbsent = 1;
    churn.pooledReused = 4;
    churn.pooledGeometryReused = 2;
    timings.nodesChanged(2, 0, 0, 0, 0, 0, 0, &churn);
    churn = NativeSceneTimings::ChurnCounts();
    churn.created[NativeSceneTimings::NodeCommand] = 3;
    churn.nodeCreatedPriorIdInSegment = 3;
    churn.nodeRemovedNextIdAbsent = 2;
    churn.pooledReused = 3;
    churn.pooledGeometryReused = 1;
    timings.nodesChanged(3, 0, 0, 0, 0, 0, 0, &churn);
    QThread::msleep(60);
    timings.frameSwapped();
    QThread::msleep(5000);
    timings.frameSwapped();
    timings.waitForReports();
    if (!gpuLine.contains(QStringLiteral(
            "frames=1 hooked=1 draws=3 draw_max=3 state_calls=5 uploads=1 upload_bytes=640 upload_max_bytes=640"
            " transports=2 transport_failed=1 transport_us=3734 transport_max_us=2500 transport_bytes=614400"
            " upload_unknown=2"))) {
        std::fprintf(stderr, "Missing GPU workload/transport metrics: %s\n", qPrintable(gpuLine));
        return 1;
    }
    const QString expectedWire = QStringLiteral(
        "Native scene wire: frames=3 failed=1 bytes=9740 bytes_max=9000 inline=2 inline_bytes=8192"
        " reused=2 reused_bytes=8192 evicted=1 decode_us=1801 decode_max_us=1500");
    if (wireLine != expectedWire) {
        std::fprintf(stderr, "Incorrect scene wire metrics: %s\n", qPrintable(wireLine));
        return 1;
    }
    wireLine.clear();
    QFile file(path);
    if (unavailable) {
        if (!timingLine.contains(QLatin1String("interval_samples=2")) ||
            !timingLine.contains(QLatin1String("over33=2 over50=2 dropped=0")) ||
            textLine != QLatin1String("Native scene text: repositioned=7 image_updates=9") ||
            !frameLine.contains(QLatin1String("published=513"))) {
            std::fprintf(stderr, "Missing timing output after file open failure: %s\n",
                         qPrintable(timingLine));
            return 1;
        }
        QThread::msleep(5000);
        timings.frameSwapped();
        timings.waitForReports();
        if (!gpuLine.contains(QStringLiteral("frames=0 hooked=0 draws=0 draw_max=0")) ||
            !gpuLine.contains(QStringLiteral("transports=0 transport_failed=0 transport_us=0")) ||
            !gpuLine.endsWith(QStringLiteral("upload_unknown=0"))) {
            std::fprintf(stderr, "GPU metrics did not reset after report failure\n");
            return 1;
        }
        if (!timingLine.contains(QLatin1String("interval_samples=1")) ||
            !timingLine.contains(QLatin1String("over33=1 over50=1 dropped=0")) ||
            textLine != QLatin1String("Native scene text: repositioned=0 image_updates=0") ||
            !frameLine.contains(QLatin1String("published=0"))) {
            std::fprintf(stderr, "Counters accumulated after file open failure: %s\n",
                         qPrintable(timingLine));
            return 1;
        }
        return 0;
    }
    if (!file.open(QIODevice::ReadOnly))
        return 1;
    const QByteArray data = file.readAll();
    if (!data.contains("text_repositions=7 text_image_updates=9") ||
        !data.contains("interval_ms_samples=2") ||
        !data.contains("interval_over_25ms=2") ||
        !data.contains("interval_max_ms=") ||
        !data.contains("churn_node_created=5") ||
        !data.contains("node_created_prior_id_in_segment=5") ||
        !data.contains("node_removed_next_id_absent=3") ||
        !data.contains("pool_reused=7 pool_geometry_reused=3") ||
        poolLine != QLatin1String("Native scene pool: reused=7 geometry=3") ||
        segmentIdLine != QLatin1String("Native scene segment IDs: created_prev_present=5"
                                       " created_prev_absent=0 removed_next_present=0"
                                       " removed_next_absent=3") ||
        !data.contains("segment_roots_created=1") ||
        !data.contains("scene_empty_published=1") ||
        !data.contains("scene_published=513 scene_counts_dropped=1 scene_command_counts=900,300,900,7") ||
        data.mid(data.indexOf("scene_command_counts=")).trimmed().split(',').size() != 512) {
        std::fprintf(stderr, "Incorrect timing summary: %s\n", data.constData());
        return 1;
    }
    QThread::msleep(5000);
    timings.frameSwapped();
    timings.waitForReports();
    const QByteArray next = file.readAll();
    if (!gpuLine.contains(QStringLiteral("frames=0 hooked=0 draws=0 draw_max=0")) ||
        !gpuLine.endsWith(QStringLiteral("upload_unknown=0"))) {
        std::fprintf(stderr, "GPU counters were not reset after reporting\n");
        return 1;
    }
    if (!data.contains(expectedWire.toUtf8()) || !wireLine.isEmpty() || next.contains("Native scene wire:")) {
        std::fprintf(stderr, "Scene wire metrics were not written once and then reset\n");
        return 1;
    }
    if (!next.contains("churn_node_created=0") ||
        !next.contains("node_created_prior_id_in_segment=0") ||
        !next.contains("node_removed_next_id_absent=0") ||
        !next.contains("pool_reused=0 pool_geometry_reused=0") ||
        poolLine != QLatin1String("Native scene pool: reused=0 geometry=0") ||
        !next.contains("segment_roots_created=0") ||
        !next.contains("scene_empty_published=0 scene_published=0")) {
        std::fprintf(stderr, "Timing counters were not reset after reporting: %s\n", next.constData());
        return 1;
    }
    return 0;
}
