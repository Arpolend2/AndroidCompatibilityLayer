#include "error_log.h"
#include "memory_log_bus.h"
#include "native_scene_unsupported.h"
#include "package_architecture.h"

#include <QDateTime>
#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QMap>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTimer>
#include <QUuid>
#include <QVector>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <limits>
#include <mutex>
#include <poll.h>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <utility>
#include <dirent.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "../core/include/megler.h"

namespace {
QMutex mutex;
QString directory;
QString recent;
QString memoryHistory;
QString memoryDetailed;
QStringList overlayLines;
QMap<QString, QString> overlayFragments;

const QRegularExpression &sceneSegmentIdsPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\ANative scene segment IDs: created_prev_present=([0-9]{1,20})"
        " created_prev_absent=([0-9]{1,20}) removed_next_present=([0-9]{1,20})"
        " removed_next_absent=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &scenePoolPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\ANative scene pool: reused=([0-9]{1,20}) geometry=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &sceneWirePattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\ANative scene wire: frames=([0-9]{1,20}) failed=([0-9]{1,20})"
        " bytes=([0-9]{1,20}) bytes_max=([0-9]{1,20}) inline=([0-9]{1,20})"
        " inline_bytes=([0-9]{1,20}) reused=([0-9]{1,20}) reused_bytes=([0-9]{1,20})"
        " evicted=([0-9]{1,20}) decode_us=([0-9]{1,20}) decode_max_us=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &sceneGpuPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\ANative scene GPU: frames=([0-9]{1,20}) hooked=([0-9]{1,20})"
        " draws=([0-9]{1,20}) draw_max=([0-9]{1,20}) state_calls=([0-9]{1,20})"
        " uploads=([0-9]{1,20}) upload_bytes=([0-9]{1,20}) upload_max_bytes=([0-9]{1,20})"
        " transports=([0-9]{1,20}) transport_failed=([0-9]{1,20})"
        " transport_us=([0-9]{1,20}) transport_max_us=([0-9]{1,20}) transport_bytes=([0-9]{1,20})"
        " upload_unknown=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &webViewFramesPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\ANative WebView frames: textures=([0-9]{1,10}) elapsed_ms=([1-9][0-9]{0,15}) target=([0-9]{1,2})\\z"));
    return pattern;
}

const QRegularExpression &sceneTimingPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\ANative scene frame timing: elapsed_s=[0-9]{1,20}\\.[0-9]{3}"
        " swaps=[0-9]{1,20} fps=([0-9]{1,20}\\.[0-9]{2}) interval_samples=[0-9]{1,20}"
        " p50_ms=-?[0-9]{1,20}\\.[0-9]{2} p95_ms=-?[0-9]{1,20}\\.[0-9]{2}"
        " p99_ms=-?[0-9]{1,20}\\.[0-9]{2} max_ms=([0-9]{1,20}\\.[0-9]{2})"
        " max_utc=(?:unavailable|[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}\\.[0-9]{3}Z)"
        " over33=([0-9]{1,20}) over50=([0-9]{1,20}) dropped=[0-9]{1,20}"
        " min_ms=[0-9]{1,20}\\.[0-9]{2} mean_ms=[0-9]{1,20}\\.[0-9]{2}\\z"));
    return pattern;
}

const QRegularExpression &slowFramePattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Aslow frame: run_ns=[0-9]{1,20} id=([0-9]{1,20})"
        " start_ns=[0-9]{1,20} draw_ns=[0-9]{1,20} end_ns=[0-9]{1,20}"
        " wall_ms=([0-9]{1,20}\\.[0-9]{3}) cpu_ms=([0-9]{1,20}\\.[0-9]{3}) cpu_available=([01])"
        " layout_ms=([0-9]{1,20}\\.[0-9]{3}) draw_ms=([0-9]{1,20}\\.[0-9]{3})"
        " layout_cpu_ms=[0-9]{1,20}\\.[0-9]{3} draw_cpu_ms=[0-9]{1,20}\\.[0-9]{3}"
        " wait_ms=[0-9]{1,20}\\.[0-9]{3} monitor_ms=[0-9]{1,20}\\.[0-9]{3}"
        " host_ms=[0-9]{1,20}\\.[0-9]{3} present_ms=[0-9]{1,20}\\.[0-9]{3}"
        " samples=[0-8] missed=[0-9]{1,20} suppressed=[0-9]{1,20} probe_ms=[0-9]{1,20}\\.[0-9]{3}"
        "(?: text_calls=([0-9]{1,20}))?\\z"));
    return pattern;
}

const QRegularExpression &slowFrameSchedPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Aslow frame sched: run_ns=[0-9]{1,20} id=([0-9]{1,20})"
        " voluntary=([0-9]{1,20}) involuntary=([0-9]{1,20})"
        " minor_faults=([0-9]{1,20}) major_faults=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &frameBudgetPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Aframe budget: run_ns=[0-9]{1,20} start_ns=[0-9]{1,20} end_ns=[0-9]{1,20}"
        " frames=([0-9]{1,20}) over33ms=([0-9]{1,20}) over50ms=([0-9]{1,20})"
        " max_wall_ms=([0-9]{1,20}\\.[0-9]{3}) max_layout_ms=([0-9]{1,20}\\.[0-9]{3})"
        " max_draw_ms=([0-9]{1,20}\\.[0-9]{3}) max_host_ms=([0-9]{1,20}\\.[0-9]{3})\\z"));
    return pattern;
}

const QRegularExpression &backCapturePattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\ABack preview: snapshot_ms=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &gfxFrameProbePattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Agfx: frame-probe v=1 seq=([0-9]{1,20})"
        " status=(queued|sync|snapshot-invalid|invalid)"
        " start_ns=[0-9]{1,20} end_ns=[0-9]{1,20} total_ns=([0-9]{1,20})"
        " cpu_ns=([0-9]{1,20}) cpu_ok=([01])"
        " setup_ns=([0-9]{1,20}) end_record_ns=([0-9]{1,20})"
        " prepare_ns=([0-9]{1,20}) snapshot_ns=([0-9]{1,20})"
        " lock_ns=([0-9]{1,20}) busy_ns=([0-9]{1,20})"
        " validate_ns=([0-9]{1,20}) publish_ns=([0-9]{1,20}) inline_ns=([0-9]{1,20})"
        " nodes=[0-9]{1,20} bitmaps=[0-9]{1,20} bitmap_bytes=[0-9]{1,20}"
        " outline_bytes=[0-9]{1,20} root_bytes=[0-9]{1,20} prev_seq=[0-9]{1,20}"
        " capacity=16 dropped=([0-9]{1,20}) threshold_ns=50000000"
        "(?: snapshot_lock_ns=([0-9]{1,20}) snapshot_writer_ns=([0-9]{1,20})"
        " snapshot_settle_ns=([0-9]{1,20})(?: snapshot_gpu_capture_ns=([0-9]{1,20}))?)?\\z"));
    return pattern;
}

const QRegularExpression &gfxFrameRenderPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Agfx: frame-render v=1 parent_seq=([0-9]{1,20}) role=(current|previous)"
        " seq=([0-9]{1,20})"
        " status=(scene-submitted|scene-rejected|bitmap-dispatch|no-presenter|not-requested|host-closing)"
        " producer_end_ns=[0-9]{1,20} start_ns=[0-9]{1,20}"
        " replay_end_ns=[0-9]{1,20} end_ns=[0-9]{1,20}"
        " total_ns=[0-9]{1,20} replay_ns=([0-9]{1,20}) present_ns=([0-9]{1,20})"
        " cpu_ns=[0-9]{1,20} cpu_ok=[01] dispatch_ns=([0-9]{1,20})"
        " log_start_ns=[0-9]{1,20} log_end_ns=[0-9]{1,20} log_overlap_ns=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &gcBreakdownPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Agc breakdown: request_ns=[0-9]{1,20} collector_id=[0-9]{1,10} main=[01]"
        " root_segments=[0-9]{1,10} root_wall_sum_ms=([0-9]{1,20}\\.[0-9]{3})"
        " root_cpu_sum_ms=([0-9]{1,20}\\.[0-9]{3}) graph_segments=[0-9]{1,10}"
        " graph_wall_sum_ms=([0-9]{1,20}\\.[0-9]{3}) graph_cpu_sum_ms=([0-9]{1,20}\\.[0-9]{3})"
        " other_roots_ms=[0-9]{1,20}\\.[0-9]{3} stacks_ms=[0-9]{1,20}\\.[0-9]{3}"
        " cpu_available=([01]) wait_available=0\\z"));
    return pattern;
}

const QRegularExpression &gcBarrierPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Agc barrier: request_ns=[0-9]{1,20} first_stop_ms=([0-9]{1,20}\\.[0-9]{3})"
        " second_stop_ms=([0-9]{1,20}\\.[0-9]{3}) post_resume_heap_ms=([0-9]{1,20}\\.[0-9]{3})"
        " pending_objects=([0-9]{1,10}) fresh_objects=([0-9]{1,10}) precleaned_objects=([0-9]{1,10})"
        " preclean_rounds=([0-9]{1,10}) preclean_ms=([0-9]{1,20}\\.[0-9]{3})"
        " classes_alongside_ms=([0-9]{1,20}\\.[0-9]{3})(?: dirty_classes=([0-9]{1,10}))?"
        "(?: marked_alongside_ms=([0-9]{1,20}\\.[0-9]{3}))?"
        "(?: sweep_alongside_ms=([0-9]{1,20}\\.[0-9]{3}) sweep_end_locked_ms=([0-9]{1,20}\\.[0-9]{3})"
        " decommitted_blocks=([0-9]{1,10}))?"
        "(?: first_to_stop_ms=([0-9]{1,20}\\.[0-9]{3}) second_to_stop_ms=([0-9]{1,20}\\.[0-9]{3})"
        " first_resume_ms=([0-9]{1,20}\\.[0-9]{3}) second_resume_ms=([0-9]{1,20}\\.[0-9]{3})"
        "(?: threads_stopped=([0-9]{1,10}) threads_held=([0-9]{1,10})"
        "(?: dvm_stacks_skipped=([0-9]{1,10}))?)?)?\\z"));
    return pattern;
}

// The thread's name is the app's: the overlay keeps only the times.
const QRegularExpression &gcSlowStopPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Agc: slow to stop: (?:thread [0-9]{1,10}|\"[ -~]{0,45}\"), ([0-9]{1,20}\\.[0-9])"
        " ms after the stop was asked, the last of ([0-9]{1,10}) threads( \\(waiting on a monitor\\))?\\z"));
    return pattern;
}

const QRegularExpression &gcIntervalPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\Agc interval: mode=(?:stw|alongside-first|alongside-second) request_ns=[0-9]{1,20}"
        " stop_begin_ns=[0-9]{1,20} stopped_ns=[0-9]{1,20} resumed_ns=[0-9]{1,20}"
        " heap_unlocked_ns=[0-9]{1,20} ok=[01]\\z"));
    return pattern;
}

const QRegularExpression &mppPerformancePattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AACL codec: mpp performance: interval_ms=[0-9]{1,20}"
        " push=[0-9]{1,20} push_us=[0-9]{1,20} push_max_us=([0-9]{1,20})"
        " pull=[0-9]{1,20} pull_us=[0-9]{1,20} pull_max_us=[0-9]{1,20}"
        " get=[0-9]{1,20} empty=[0-9]{1,20} get_us=[0-9]{1,20} get_max_us=([0-9]{1,20})"
        " copy=[0-9]{1,20} copy_us=[0-9]{1,20} copy_max_us=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &nv12PerformancePattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AACL codec: nv12 performance: interval_ms=[0-9]{1,20} frames=[0-9]{1,20}"
        " width=[0-9]{1,20} height=[0-9]{1,20} convert_us=[0-9]{1,20}"
        " convert_max_us=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &videoPostPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AI/ACLVideo: ACL codec: video post: path=(surface|texture)"
        " interval_ms=[0-9]{1,20} frames=[0-9]{1,20} post_us=[0-9]{1,20}"
        " post_max_us=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &videoStagesPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AI/ACLVideo: ACL codec: video stages: interval_ms=[0-9]{1,20} frames=[0-9]{1,20}"
        " lock_us=[0-9]{1,20} lock_max_us=([0-9]{1,20})"
        " clear_us=[0-9]{1,20} clear_max_us=([0-9]{1,20})"
        " draw_us=[0-9]{1,20} draw_max_us=([0-9]{1,20})"
        " post_us=[0-9]{1,20} post_max_us=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &videoBitmapPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AACL video bitmap: interval_ms=[0-9]{1,20}"
        " frames=([0-9]{1,20}) gpu=([0-9]{1,20}) cpu=([0-9]{1,20})"
        " other=([0-9]{1,20}) slow=([0-9]{1,20}) total_us=[0-9]{1,20}"
        " max_us=([0-9]{1,20}) prep_us=([0-9]{1,20}) setup_us=([0-9]{1,20})"
        " draw_us=([0-9]{1,20}) end_us=([0-9]{1,20})"
        " fence_us=([0-9]{1,20}) cleanup_us=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &directCopyProfilePattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AGPU direct copy profile: samples=([0-9]{1,20}) prepare_us=([0-9]{1,20})"
        " setup_us=([0-9]{1,20}) draw_us=([0-9]{1,20})"
        " restore_us=([0-9]{1,20}) sync_us=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &directCopyRestorePattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AGPU direct copy restore: samples=([0-9]{1,20}) vertex_us=([0-9]{1,20})"
        " bindings_us=([0-9]{1,20}) raster_us=([0-9]{1,20})"
        " enables_us=([0-9]{1,20}) framebuffer_us=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &directCopyTargetsPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AGPU direct copy targets: samples=([0-9]{1,20}) consecutive=([0-9]{1,20})"
        " already_bound=([0-9]{1,20}) default_fb=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &videoGpuPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\AACL video gpu: interval_ms=[0-9]{1,20} frames=[0-9]{1,20}"
        " gpu=([0-9]{1,20}) fallback=([0-9]{1,20})\\z"));
    return pattern;
}

const QRegularExpression &shortcutsCountPattern()
{
    static const QRegularExpression pattern(QStringLiteral(
        "\\A(?:I/Megler: )?SHORTCUTS (dynamic|cover-available)=([0-9]{1,10})\\z"));
    return pattern;
}

QString slowMetricSummary(const QString &line)
{
    static const QRegularExpression nv12(QStringLiteral(
        "\\AACL codec: nv12 slow: interval_ms=[0-9]{1,20} frames=[0-9]{1,20} slow=([0-9]{1,20})\\z"));
    static const QRegularExpression video(QStringLiteral(
        "\\AI/ACLVideo: ACL codec: video slow: path=(surface|texture)"
        " interval_ms=[0-9]{1,20} attempts=[0-9]{1,20} slow=([0-9]{1,20})\\z"));
    static const QRegularExpression stages(QStringLiteral(
        "\\AI/ACLVideo: ACL codec: video stages slow: interval_ms=[0-9]{1,20} frames=[0-9]{1,20}"
        " lock=([0-9]{1,20}) clear=([0-9]{1,20}) draw=([0-9]{1,20}) post=([0-9]{1,20})\\z"));
    static const QRegularExpression mpp(QStringLiteral(
        "\\AACL codec: mpp slow: interval_ms=[0-9]{1,20} push=[0-9]{1,20}"
        " pull=[0-9]{1,20} get=[0-9]{1,20} empty=[0-9]{1,20} copy=[0-9]{1,20}"
        " put=[0-9]{1,20} put_us=[0-9]{1,20} put_max_us=[0-9]{1,20}"
        " push_slow=([0-9]{1,20}) pull_slow=([0-9]{1,20}) get_slow=([0-9]{1,20})"
        " empty_slow=([0-9]{1,20}) copy_slow=([0-9]{1,20}) put_slow=([0-9]{1,20})\\z"));
    QRegularExpressionMatch match = nv12.match(line);
    if (match.hasMatch()) return QStringLiteral("NV12 >10ms: %1").arg(match.captured(1));
    match = video.match(line);
    if (match.hasMatch())
        return QStringLiteral("Video %1 >10ms: %2").arg(match.captured(1), match.captured(2));
    match = stages.match(line);
    if (match.hasMatch())
        return QStringLiteral("Video >10ms: lock %1, clear %2, draw %3, post %4")
            .arg(match.captured(1), match.captured(2), match.captured(3), match.captured(4));
    match = mpp.match(line);
    if (match.hasMatch())
        return QStringLiteral("MPP >10ms: push %1, pull %2, get %3, empty %4, copy %5, put %6")
            .arg(match.captured(1), match.captured(2), match.captured(3),
                 match.captured(4), match.captured(5), match.captured(6));
    return QString();
}

struct OverlayRule {
    const char *feature;
    const char *pattern;
    const char *display;
};
const OverlayRule overlayRules[] = {
    {"install-worker-exit", "ACL install worker: exit observed", "Install worker: exit observed"},
    {"install-worker-exit-error", "ACL install worker: exit status unavailable", "Install worker: exit unavailable"},
    {"store-import-start", "Store helper: starting library import", "Store: importing APK"},
    {"store-import-success", "Store helper: library import completed", "Store: import completed"},
    {"store-import-failed", "Store helper: library import failed", "Store: import failed"},
    {"store-import-invalid-path", "Store helper: invalid bundle path", "Store: invalid bundle path"},
    {"store-browsing-cancel-request", "Store helper: browsing cancellation requested", "Store: stop browsing requested"},
    {"store-browsing-cancel-done", "Store helper: browsing canceled", "Store: browsing stopped"},
    {"store-cancel-request", "Store helper: download cancellation requested", "Store: cancel requested"},
    {"store-cancel-forced", "Store helper: forcing canceled download to stop", "Store: forcing download to stop"},
    {"store-cancel-done", "Store helper: download canceled", "Store: download canceled"},
    {"store-cancel-cleanup-failed", "Store helper: canceled download cleanup failed", "Store: cleanup failed"},
    {"store-updates-start", "Store helper: checking app updates", "Store: checking updates"},
    {"store-updates-cancel-request", "Store helper: update check cancellation requested", "Store: stop check requested"},
    {"store-updates-cancel-done", "Store helper: update check canceled", "Store: update check stopped"},
    {"store-updates-done", "Store helper: app update check completed", "Store: update check completed"},
    {"store-updates-failed", "Store helper: app update check failed", "Store: update check failed"},
    {"store-updates-download", "Store helper: downloading app update", "Store: downloading update"},
    {"store-update-pause", "Store helper: update pause requested", "Store: update pause requested"},
    {"store-update-resume", "Store helper: update resume requested", "Store: update resume requested"},
    {"store-popular-cached", "Store helper: popular cache reused", "Store: popular cache reused"},
    {"store-popular-refresh", "Store helper: popular refresh requested", "Store: popular refresh requested"},
    {"store-search-replaces-popular", "Store helper: search replaces popular", "Store: search replaces popular"},
    {"store-browse-parallel", "Store helper: browsing during download", "Store: browsing during download"},
    {"store-updates-parallel", "Store helper: checking updates during download", "Store: checking updates during download"},
    {"store-download-pause", "Store helper: download pause requested", "Store: download pause requested"},
    {"store-download-resume", "Store helper: download resume requested", "Store: download resume requested"},
    {"standalone-status-installed", "ACL standalone status: installed", "Standalone: installed"},
    {"standalone-status-absent", "ACL standalone status: absent", "Standalone: not detected"},
    {"standalone-status-unavailable", "ACL standalone status: unavailable", "Standalone: status unavailable"},
    {"native-runtime-load", "ACL native runtime: marker verified and dlopen succeeded",
     "Native runtime: ABI verified; dlopen succeeded"},
    {"interapp-result", "ACL interapp: activity result channel unavailable", "Interapp: result channel unavailable"},
    {"interapp-file-written", "ACL interapp: Intent file written", "Interapp: Intent file written"},
    {"interapp-file-read", "ACL interapp: Intent file read", "Interapp: Intent file read"},
    {"interapp-queued", "ACL interapp: activity request queued", "Interapp: activity request queued"},
    {"interapp-result-written", "ACL interapp: activity result file written", "Interapp: activity result file written"},
    {"interapp-file-write-failed", "ACL interapp: Intent file write failed", "Interapp: Intent file could not be written"},
    {"interapp-hosted-package", " runs inside ", "Interapp: service package hosted in caller"},
    {"interapp-hosted-bound", "hosted apps: bound ", "Interapp: hosted service bound"},
    {"interapp-hosted-activity", " opens inside ", "Interapp: hosted activity opened in caller"},
    {"gc-explicit-alongside", "gc: explicit collection completed alongside", "GC: explicit collection completed alongside"},
    {"gc-explicit-failed", "gc: explicit collection alongside failed", "GC: explicit concurrent collection failed"},
    {"native-ime-open", "ACL native-ime: native dialog editor opened", "Native IME: dialog editor opened"},
    {"native-ime-app-open", "ACL native-ime: app editor opened", "Native IME: app field open"},
    {"native-ime-field-icon", "ACL native-ime: Aurora field icon shown", "Native IME: Aurora field icon"},
    {"native-ime-field-icon-hidden", "ACL native-ime: unmapped field icon hidden", "Native IME: unmapped field icon hidden"},
    {"native-ime-app-close", "ACL native-ime: app editor closed", "Native IME: app field closed"},
    {"native-ime-close-pending", "ACL native-ime: Android closed editor with pending input", "Native IME: closed with pending input"},
    {"native-ime-compose-open", "ACL native-ime: Compose text overlay opened", "Native IME: Compose field open"},
    {"native-ime-compose-close", "ACL native-ime: Compose text overlay closed", "Native IME: Compose field closed"},
    {"native-ime-ack", "ACL native-ime: text acknowledged", "Native IME: text acknowledged"},
    {"native-ime-rebase", "ACL native-ime: concurrent edit rebased", "Native IME: concurrent edit rebased"},
    {"native-ime-compose-ack", "ACL native-ime: Compose text acknowledged", "Native IME: Compose text acknowledged"},
    {"native-ime-compose-rebase", "ACL native-ime: Compose concurrent edit rebased", "Native IME: Compose edit rebased"},
    {"native-ime-compose-fallback", "ACL native-ime: Compose overlay fallback:", "Native IME: Compose fallback"},
    {"native-ime-compose-failed", "ACL native-ime: Compose editor action failed", "Native IME: Compose action failed"},
    {"native-ime-compose-update-failed", "ACL native-ime: Compose overlay update failed", "Native IME: Compose update failed"},
    {"native-ime-failed", "ACL native-ime: editor action failed", "Native IME: editor action failed"},
    {"text-selection-fallback", "ACL text selection: fallback preserves requested range", "Text selection: fallback range preserved"},
    {"text-classification-fallback", "ACL text selection: fallback classification has no actions", "Text selection: fallback classification"},
    {"ime-key-dispatch", "ACL ime: Android key dispatch active", "IME: Android key dispatch active"},
    {"ime-cursor-update", "ACL ime: Android cursor update received", "IME: Android cursor update received"},
    {"ime-selection-update", "ACL ime: Android selection update received", "IME: Android selection update received"},
    {"ime-composition-update", "ACL ime: Android composition update received", "IME: Android composition update received"},
    {"unity", "unity: NativeLoader.load -> 1", "Unity: engine loaded"},
    {"unity", "unity: NativeLoader.load -> 0", "Unity: engine load failed"},
    {"unity", "unity: resumed and focused; rendering", "Unity: rendering started"},
    {"unity-library", "unity: Java library load completed:", "Unity: JNI library loaded"},
    {"unity-library", "unity: Java library load failed:", "Unity: JNI library load failed"},
    {"store", "ACL store: embedded frame received", "Store: embedded frame received"},
    {"resource-choices", "ACL resources: entry choice cache hit", "Resources: entry choice cache hit"},
    {"cover", "Cover: system preview requested", "Cover: system preview requested"},
    {"notification-cover", "ACL notification cover: public data updated", "Notification cover: public data updated"},
    {"notification-cover", "ACL notification cover: public data removed", "Notification cover: public data removed"},
    {"shortcuts", "SHORTCUTS launch dispatched", "SHORTCUTS launch dispatched"},
    {"shortcuts", "SHORTCUTS launch rejected", "SHORTCUTS launch rejected"},
    {"shortcuts", "SHORTCUTS launch failed", "SHORTCUTS launch failed"},
    {"shortcuts", "SHORTCUTS main looper unavailable", "SHORTCUTS main looper unavailable"},
    {"shortcuts", "SHORTCUTS polling stopped", "SHORTCUTS polling stopped"},
    {"aurora-menu", "ACL aurora-menu: opened", "Aurora menu: opened"},
    {"aurora-menu", "ACL aurora-menu: command selected", "Aurora menu: command selected"},
    {"aurora-menu", "ACL aurora-menu: closed", "Aurora menu: closed"},
    {"aurora-menu", "ACL aurora-menu: app bar styled", "Aurora menu: app bar styled"},
    {"aurora-menu", "ACL aurora-appbar: gesture started", "Aurora app bar: gesture started"},
    {"aurora-menu", "ACL aurora-appbar: action selected", "Aurora app bar: action selected"},
    {"aurora-menu", "ACL aurora-appbar: gesture cancelled", "Aurora app bar: gesture cancelled"},
    {"aurora-menu", "ACL aurora-compose-appbar: native ready", "Compose app bar: native ready"},
    {"aurora-menu", "ACL aurora-compose-appbar: native action", "Compose app bar: native action"},
    {"aurora-menu", "ACL aurora-compose-appbar: native failed", "Compose app bar: Android fallback"},
    {"aurora-menu", "ACL aurora-compose-appbar: native timed out", "Compose app bar: native timeout; Android fallback"},
    {"aurora-menu", "ACL aurora-compose-appbar: native update failed", "Compose app bar: native update failed; Android fallback"},
    {"aurora-menu", "ACL aurora-compose-appbar: native model too large", "Compose app bar: model too large; Android fallback"},
    {"aurora-menu", "ACL aurora-appbar: native ready, Android drawing suppressed", "Aurora app bar: Android drawing suppressed"},
    {"aurora-menu", "ACL aurora-appbar: native ready \\(AppCompat\\), Android drawing suppressed", "Aurora app bar: AppCompat drawing suppressed"},
    {"aurora-menu", "ACL aurora-appbar: native ready", "Aurora app bar: native ready"},
    {"aurora-menu", "ACL aurora-appbar: native action touch point recorded", "Aurora app bar: popup touch point recorded"},
    {"aurora-menu", "ACL aurora-appbar: mapped theme icon", "Aurora app bar: mapped native icon"},
    {"aurora-menu", "Native UI: Aurora AppBar restored after popup", "Aurora app bar: restored after popup"},
    {"aurora-menu", "Native UI: Aurora AppBar restored on return", "Aurora app bar: restored on return"},
    {"aurora-menu", "Native UI: Aurora AppBar gesture coordinates mapped", "Aurora app bar: rotated gesture mapped"},
    {"aurora-menu", "Native UI: Aurora AppBar gesture coordinate space unavailable", "Aurora app bar: gesture space unavailable"},
    {"aurora-menu", "ACL aurora-appbar: native action", "Aurora app bar: native action"},
    {"aurora-menu", "ACL aurora-appbar: native failed", "Aurora app bar: native failed; Android fallback"},
    {"aurora-menu", "ACL aurora-appbar: native timed out", "Aurora app bar: native timeout; Android fallback"},
    {"aurora-menu", "ACL aurora-appbar: native update failed", "Aurora app bar: native update failed; Android fallback"},
    {"aurora-menu", "ACL aurora-appbar: icon unavailable", "Aurora app bar: icon unavailable; Android fallback"},
    {"aurora-menu", "ACL aurora-appbar: native model too large", "Aurora app bar: native model too large; Android fallback"},
    {"aurora-menu", "ACL aurora-appbar: overflow bottom", "Aurora app bar: overflow near finger"},
    {"embedded-gpu", "Embedded GPU DMA-BUF frame imported and acknowledged", "Embedded GPU: frame imported"},
    {"embedded-gpu", "Embedded GPU transport unavailable; CPU fallback remains active", "Embedded GPU: CPU fallback"},
    {"embedded-gpu", "Embedded GPU channel unavailable; using CPU presentation", "Embedded GPU: CPU fallback"},
    {"embedded-gpu", "Embedded GPU DMA-BUF presentation unavailable; using CPU Canvas", "Embedded GPU: CPU fallback"},
    {"embedded-gpu", "Embedded GPU presentation unavailable; using CPU fallback", "Embedded GPU: CPU fallback"},
    {"embedded-gpu", "Embedded GPU frame import failed; using CPU fallback", "Embedded GPU: CPU fallback"},
    {"embedded-gpu", "Embedded GPU frame rejected; using CPU fallback", "Embedded GPU: CPU fallback"},
    {"rpm-icon", "RPM icon style: render failed", "RPM icon style: render failed"},
    {"rpm-icon", "RPM icon style: translucent white artwork rendered", "RPM icon style: translucent white artwork rendered"},
    {"rpm-icon", "RPM icon style: opacity levels applied", "RPM icon style: opacity levels applied"},
    {"rpm-icon", "RPM icon style: white elements removed", "RPM icon style: white elements removed"},
    {"rpm-icon", "RPM icon style: white backing zoomed", "RPM icon style: white backing zoomed"},
    {"rpm-icon", "RPM icon style: gradient grouped", "RPM icon style: gradient grouped"},
    {"rpm-icon", "RPM icon style: independent components", "RPM icon style: independent components"},
    {"store-icon", "Store icon style: ready", "Store icon style: ready"},
    {"store-icon", "Store icon style: rendered", "Store icon style: rendered"},
    {"store-icon", "Store icon style: opacity levels applied", "Store icon style: opacity levels applied"},
    {"store-icon", "Store icon style: white elements removed", "Store icon style: white elements removed"},
    {"store-icon", "Store icon style: white backing zoomed", "Store icon style: white backing zoomed"},
    {"store-icon", "Store icon style: gradient grouped", "Store icon style: gradient grouped"},
    {"store-icon", "Store icon style: independent components", "Store icon style: independent components"},
    {"store-icon", "Store icon style: unavailable", "Store icon style: unavailable"},
    {"store-icon", "Store icon style: original retained", "Store icon style: original retained"},
    {"native-scene", "Native scene prototype:", "Native scene: primitives, text and Aurora controls active"},
    {"native-scene", "Native scene: Silica Label active", "Native scene: Silica Label active"},
    {"native-scene-owner", "Native scene: control text ownership linked", "Native scene: control text ownership linked"},
    {"native-scene-button", "Native scene: Silica Button active", "Native scene: Silica Button active"},
    {"native-scene-field", "Native scene: Silica TextField background active", "Native scene: Silica TextField background active"},
    {"native-scene-widget-busy", "Native scene: Silica widget BusyIndicator active", "Native scene: Silica widget BusyIndicator active"},
    {"native-scene-widget-progress", "Native scene: Silica widget ProgressBar active", "Native scene: Silica widget ProgressBar active"},
    {"native-scene-widget-progress-circle", "Native scene: Silica widget ProgressCircle active", "Native scene: Silica widget ProgressCircle active"},
    {"native-scene-clip", "Native scene: complex clip queued", "Native scene: complex clip queued"},
    {"native-scene-bitmap", "Native scene bitmap: QImage command queued", "Native scene bitmap: QImage command queued"},
    {"native-scene-tint", "Native scene bitmap: SRC_IN tint command queued", "Native scene bitmap: SRC_IN tint active"},
    {"native-scene-atop", "Native scene bitmap: SRC_ATOP tint command queued", "Native scene bitmap: SRC_ATOP tint queued"},
    {"native-scene-gradient", "Native scene shader: linear gradient command queued", "Native scene: linear gradient queued"},
    {"native-scene-path", "Native scene path: QSG geometry command queued", "Native scene path: QSG geometry command queued"},
    {"native-scene-egl", "Native scene EGL frame: QSG texture command queued", "Native scene EGL frame: QSG texture queued"},
    {"native-scene-input", "Native scene input: touch forwarded to Android", "Native scene: touch forwarded"},
    {"pull-refresh", "PullToRefresh: Aurora offscreen unavailable", "PullToRefresh: Aurora unavailable"},
    {"pull-refresh", "PullToRefresh: offscreen render failed", "PullToRefresh: render failed"},
    {"pull-refresh-target", "PullToRefresh: target lost or ambiguous", "PullToRefresh: target lost or ambiguous"},
    {"native-scene-performance", "Native scene performance: frame timing collection active", "Native scene: frame timing active"},
    {"scene-frame-cow", "gfx: scene snapshots and bitmap copy-on-write active", "Scene: frame snapshots and bitmap COW active"},
    {"native-scene", "Native scene omits unsupported operation:", "Native scene: unsupported drawing omitted"},
    {"native-scene", "Native scene renderer could not be initialized", "Native scene: renderer unavailable"},
    {"embedded-scene", "Embedded native scene: ordered commands received", "Embedded scene: commands received"},
    {"embedded-scene-gbm", "Embedded native scene: GPU texture copied to a GBM resource", "Embedded scene: GPU GBM copy active"},
    {"embedded-scene-export", "Embedded native scene texture omitted:", "Embedded scene: texture omitted"},
    {"embedded-scene-resource", "Embedded scene resource rejected:", "Embedded scene: resource rejected"},
    {"embedded-scene-import", "Native scene could not import a texture into the current GLES context:", "Embedded scene: texture import failed"},
    {"surface-view-gpu", "SurfaceView GPU frame rejected for layer", "SurfaceView: GPU frame rejected"},
    {"surface-scene", "Native scene SurfaceView: first GPU frame captured", "SurfaceView: GPU frame captured"},
    {"surface-scene-mask", "Native scene SurfaceView: GPU control clip requested", "SurfaceView: GPU control clip requested"},
    {"surface-scene-stale", "Native scene SurfaceView: stale frame dropped", "SurfaceView: stale frame dropped"},
    {"surface-scene-clear", "Native scene SurfaceView: clear outside SurfaceView kept app drawing", "SurfaceView: clear outside surface ignored"},
    {"scene-frame-probe", "Native scene composed frame probe:", "Scene: composed frame probe"},
    {"native-library-protection", "ld: shared library load refused:", "Runtime: native library page protection failed"},
    {"native-library-private", "host: using private library copies:", "Runtime: using private library copies"},
    {"surface-scene-clip", "Native scene SurfaceView: unsupported partial control clipping", "SurfaceView: unsupported control clip"},
    {"surface-scene-clip-ok", "Native scene SurfaceView: control clipping supported again", "SurfaceView: control clip supported"},
    {"surface-scene-display", "Native scene SurfaceView: EGL displays do not match", "SurfaceView: EGL display mismatch"},
    {"surface-scene-error", "Native scene SurfaceView:", "SurfaceView: scene error"},
    {"standalone-api", "Standalone API: incompatible", "Standalone API: incompatible"},
    {"standalone-api", "Standalone API: unavailable", "Standalone API: unavailable"},
    {"standalone-qml", "Standalone shared QML: manager resources selected", "Standalone: shared QML"},
    {"standalone-qml-error", "Standalone shared QML: manager resources unavailable", "Standalone: shared QML unavailable"},
    {"standalone-qml-error", "Standalone shared QML: Preview.qml unavailable", "Standalone: shared QML unavailable"},
    {"standalone-webview-bridge", "Standalone WebView: shared bridge loaded", "Standalone: shared WebView bridge"},
    {"standalone-cleanup", "Standalone cleanup: removed shared APK files", "Standalone: shared APK removed"},
    {"standalone-cleanup-detached", "Standalone cleanup: detached shared APK set", "Standalone: removed from library"},
    {"standalone-library-removed", "Standalone library: uninstall detected", "Standalone: uninstall detected"},
    {"standalone-library-restored", "Standalone library: installation detected again", "Standalone: installation detected"},
    {"standalone-cleanup-observed", "Standalone cleanup: installation observed", "Standalone: installation observed"},
    {"standalone-cleanup-error", "Standalone cleanup:", "Standalone: cleanup unavailable"},
    {"uninstall-instructions", "ACL uninstall: removal instructions displayed", "Uninstall: manual removal instructions displayed"},
    {"uninstall-result", "ACL uninstall: checked manual removal:", "Uninstall: manual removal checked"},
    {"uninstall-error", "ACL uninstall:.*(cannot|invalid|closed|too many)", "Uninstall: instructions unavailable"},
    {"standalone-splash", "Standalone splash: waiting for the first scene frame", "Splash: waiting for scene"},
    {"standalone-splash", "Standalone splash: first scene frame presented", "Splash: scene presented"},
    {"splash-icon", "Splash icon: library icon rendered", "Splash icon: library rendered"},
    {"splash-icon", "Splash icon: library icon rendering failed; using installed icon", "Splash icon: installed fallback"},
    {"splash-icon", "Splash icon: APK icon rendered", "Splash icon: APK rendered"},
    {"splash-icon", "Splash icon: APK rendering failed; using installed icon", "Splash icon: installed fallback"},
    {"library-icon", "Library icons: Aurora filter applied", "Library: Aurora icon filter applied"},
    {"library-icon-error", "Library icons: Aurora filter failed; showing original", "Library: icon filter failed"},
    {"embedded-splash", "Embedded splash: waiting for the first scene frame", "Embedded splash: waiting for scene"},
    {"embedded-splash", "Embedded splash: first scene frame presented", "Embedded splash: scene presented"},
    {"aurora-style", "Overscroll edge visuals suppressed", "Aurora: overscroll visuals off"},
    {"aurora-style", "System foreground and control roles use neutral palettes", "Aurora style: neutral system roles"},
    {"bandcamp-refresh", "Bandcamp refresh: Android scene fallback active", "Bandcamp refresh: Android scene fallback active"},
    {"bandcamp-refresh", "Bandcamp refresh: unsupported fallback kept on Android scene path", "Bandcamp refresh: unsupported fallback; existing scene path"},
    {"aurora-style", "Compose graphics-layer tint filters use Aurora accent; alpha and blend mode preserved", "Aurora Compose: graphics-layer tint"},
    {"aurora-style", "ACL aurora-style: switch fallback drawn", "Aurora style: switch fallback"},
    {"aurora-style", "ACL aurora-style: text field subclass override", "Aurora style: text field subclass override"},
    {"aurora-style", "ACL aurora-style: compound button subclass override", "Aurora style: compound button subclass override"},
    {"aurora-style", "ACL aurora-style: seekbar subclass override", "Aurora style: seekbar subclass override"},
    {"aurora-style", "ACL aurora-style: seekbar silica geometry", "Aurora style: seekbar silica geometry"},
    {"aurora-style", "ACL aurora-style: controls silica geometry", "Aurora style: controls silica geometry"},
    {"aurora-style", "ACL aurora-style: choice silica geometry", "Aurora style: choice silica geometry"},
    {"aurora-style", "ACL aurora-style: switch silica geometry", "Aurora style: switch silica geometry"},
    {"aurora-style", "ACL aurora-style: spinner silica geometry", "Aurora style: spinner silica geometry"},
    {"aurora-style", "ACL aurora-style: text field silica geometry", "Aurora style: text field silica geometry"},
    {"aurora-style", "ACL aurora-style: spinner subclass override", "Aurora style: spinner subclass override"},
    {"aurora-style", "ACL aurora-style: imagebutton subclass override", "Aurora style: imagebutton subclass override"},
    {"aurora-style", "ACL aurora-style: togglebutton subclass override", "Aurora style: togglebutton subclass override"},
    {"aurora-style", "ACL aurora-style: checked text subclass override", "Aurora style: checked text subclass override"},
    {"aurora-style", "ACL aurora-style: Compose control draw hook ready", "Aurora Compose controls: draw hook ready"},
    {"aurora-style", "ACL aurora-style: Compose control hook unavailable: draw scope class missing or unloadable", "Aurora Compose controls: draw scope class missing or unloadable"},
    {"aurora-style", "ACL aurora-style: Compose control hook unavailable: hook registration failed", "Aurora Compose controls: hook registration failed"},
    {"aurora-style", "ACL aurora-style: Compose control marker recorded", "Aurora Compose controls: native marker recorded"},
    {"aurora-style", "ACL aurora-style: Compose control Android fallback", "Aurora Compose controls: Android fallback"},
    {"aurora-style", "ACL aurora-style: Compose semantic controls ready:", "Aurora Compose semantic controls: found"},
    {"aurora-style", "ACL aurora-style: Compose semantic control marker recorded", "Aurora Compose semantic controls: native marker recorded"},
    {"aurora-style", "ACL aurora-style: Compose semantic controls Android fallback", "Aurora Compose semantic controls: Android fallback"},
    {"aurora-style", "ACL aurora-style: Compose semantic controls missed by frame check", "Aurora Compose semantic controls: missed by frame check"},
    {"native-scene", "Native scene: Compose semantic control fallback accepted", "Native scene: Compose semantic control native"},
    {"aurora-style", "ACL aurora-style: switch subclass override", "Aurora style: switch subclass override"},
    {"aurora-style", "ACL aurora-style: linear progress subclass override", "Aurora style: linear progress subclass override"},
    {"aurora-style", "ACL aurora-style: popup surface drawn", "Aurora style: popup surface drawn"},
    {"aurora-style", "ACL aurora-style: popup item highlight drawn", "Aurora style: popup item highlight"},
    {"aurora-style", "ACL aurora-style: tab selector native drawn", "Aurora style: tab selector native"},
    {"aurora-style", "ACL aurora-style: tinted button native", "Aurora style: tinted button native"},
    {"aurora-style", "ACL aurora-style: search field focused", "Aurora style: search field focused"},
    {"search-view", "ACL SearchView: platform ids ready", "SearchView: platform ids ready"},
    {"search-view", "ACL SearchView: platform ids missing", "SearchView: platform ids missing"},
    {"aurora-style", "ACL aurora-style: toast surface drawn", "Aurora style: toast surface drawn"},
    {"aurora-style", "ACL aurora-style: switch platform drawn", "Aurora style: switch platform"},
    {"aurora-style", "ACL aurora-style: checkbox platform drawn", "Aurora style: checkbox platform"},
    {"aurora-style", "ACL aurora-style: app profile active:", "App profile: active"},
    {"aurora-style", "ACL aurora-style: app profile skipped:", "App profile: other version, Android kept"},
    {"aurora-style", "ACL aurora-style: app profile checkbox native drawn", "App profile: checkbox native"},
    {"aurora-style", "ACL aurora-style: app profile checkbox text native drawn", "App profile: checkbox row native"},
    {"aurora-style", "ACL aurora-style: radio platform drawn", "Aurora style: radio platform"},
    {"aurora-style", "ACL aurora-style: list choice platform drawn", "Aurora style: list choice platform"},
    {"aurora-style", "ACL aurora-style: list selector native recorded", "Aurora style: list selector native recorded"},
    {"aurora-style", "ACL aurora-style: activated imagebutton native recorded", "Aurora style: activated imagebutton native recorded"},
    {"aurora-style", "ACL aurora-style: native menu requested", "Aurora style: native menu requested"},
    {"aurora-style", "ACL aurora-style: native menu anchored at touch point", "Aurora style: native menu at touch point"},
    {"aurora-style", "ACL aurora-style: native menu anchored", "Aurora style: native popup menu anchored"},
    {"aurora-style", "ACL aurora-style: native gesture menu requested", "Aurora style: native gesture menu requested"},
    {"aurora-style", "ACL aurora-style: native compose menu requested", "Aurora style: native Compose menu requested"},
    {"aurora-style", "ACL aurora-style: Android Compose menu hidden while native model settles", "Aurora style: Android Compose menu hidden before native menu"},
    {"aurora-style", "ACL aurora-style: native compose menu model refresh capped at 10 Hz", "Aurora style: native menu updates capped at 10 Hz"},
    {"aurora-style", "ACL aurora-style: compose menu model:", "Aurora style: Compose menu model updated"},
    {"aurora-style", "ACL aurora-style: compose menu waiting for actions", "Aurora style: Compose menu waiting for actions"},
    {"aurora-style", "ACL aurora-style: popup menu opened", "Aurora style: popup menu opened"},
    {"aurora-style", "ACL aurora-style: native compose menu anchored at touch point", "Aurora style: Compose menu at touch point"},
    {"aurora-style", "ACL aurora-style: compose menu scroll requested", "Aurora style: Compose menu scrolled"},
    {"aurora-style", "ACL aurora-style: compose menu scroll refused", "Aurora style: Compose menu scroll refused"},
    {"aurora-style", "ACL aurora-style: compose menu kept Android", "Aurora style: Compose menu kept Android"},
    {"aurora-style", "ACL aurora-style: native adapter menu requested", "Aurora style: native adapter menu requested"},
    {"aurora-style", "ACL aurora-style: native menu icons requested", "Aurora style: native menu icons requested"},
    {"aurora-style", "ACL aurora-style: native context menu requested", "Aurora style: native context menu requested"},
    {"aurora-style", "ACL aurora-style: native dialog requested", "Aurora style: native dialog requested"},
    {"aurora-style", "ACL aurora-style: native dialog icon requested", "Aurora style: native dialog icon requested"},
    {"aurora-style", "ACL aurora-style: native time picker requested", "Aurora style: native time picker requested"},
    {"aurora-style", "ACL aurora-style: native time picker close requested", "Aurora style: native time picker close requested"},
    {"aurora-style", "ACL aurora-style: native date picker requested", "Aurora style: native date picker requested"},
    {"aurora-style", "ACL aurora-style: native date picker close requested", "Aurora style: native date picker close requested"},
    {"aurora-style", "ACL aurora-style: native toast requested", "Aurora style: native toast requested"},
    {"aurora-style", "ACL aurora-style: native toast close requested", "Aurora style: native toast close requested"},
    {"aurora-style", "ACL aurora-style: native progress dialog requested", "Aurora style: native progress dialog requested"},
    {"aurora-style", "ACL aurora-style: native progress dialog close requested", "Aurora style: native progress dialog close requested"},
    {"aurora-style", "ACL aurora-style: native dialog choices requested", "Aurora style: native dialog choices requested"},
    {"aurora-style", "ACL aurora-style: native menu close requested", "Aurora style: native menu close requested"},
    {"aurora-style", "ACL aurora-style: native context menu close requested", "Aurora style: native context menu close requested"},
    {"aurora-style", "ACL aurora-style: native dialog close requested", "Aurora style: native dialog close requested"},
    {"aurora-style", "ACL aurora-style: native appcompat dialog requested", "Aurora style: native AppCompat dialog requested"},
    {"aurora-style", "ACL aurora-style: native appcompat dialog icon requested", "Aurora style: native AppCompat dialog icon"},
    {"aurora-style", "ACL aurora-style: native appcompat dialog choices requested", "Aurora style: native AppCompat dialog choices"},
    {"aurora-style", "ACL aurora-style: native appcompat dialog close requested", "Aurora style: native AppCompat dialog closed"},
    {"aurora-style", "ACL aurora-style: native appcompat dialog unavailable", "Aurora style: native AppCompat dialog unavailable"},
    {"aurora-style", "ACL aurora-style: appcompat dialog kept Android", "Aurora style: AppCompat dialog kept Android"},
    {"aurora-style", "ACL aurora-style: native compose dialog requested", "Aurora style: native Compose dialog requested"},
    {"aurora-style", "ACL aurora-style: native compose dialog choices requested", "Aurora style: native Compose dialog choices"},
    {"aurora-style", "ACL aurora-style: native compose dialog close requested", "Aurora style: native Compose dialog closed"},
    {"aurora-style", "ACL aurora-style: native compose dialog unavailable", "Aurora style: native Compose dialog unavailable"},
    {"aurora-style", "ACL aurora-style: compose dialog kept Android", "Aurora style: Compose dialog kept Android"},
    {"aurora-style", "ACL aurora-style: switchcompat hook ready", "Aurora style: SwitchCompat hook ready"},
    {"aurora-style", "ACL aurora-style: switchcompat native", "Aurora style: SwitchCompat native"},
    {"aurora-style", "ACL aurora-style: switchcompat kept Android", "Aurora style: SwitchCompat kept Android"},
    {"aurora-style", "ACL aurora-style: material progress hook ready", "Aurora style: Material progress hook ready"},
    {"aurora-style", "ACL aurora-style: material progress native requested", "Aurora style: Material progress native requested"},
    {"aurora-style", "ACL aurora-style: material progress kept Android", "Aurora style: Material progress kept Android"},
    {"aurora-style", "ACL aurora-style: dialog choice platform drawn", "Aurora style: dialog choice platform"},
    {"aurora-style", "ACL aurora-style: checked list item platform drawn", "Aurora style: checked list item platform"},
    {"aurora-style", "ACL aurora-style: spinner list item platform drawn", "Aurora style: spinner list item platform"},
    {"aurora-style", "ACL aurora-style: edittext platform drawn", "Aurora style: edittext platform"},
    {"aurora-style", "ACL native-font: Aurora font active", "Aurora font: active"},
    {"system-font", "ACL system-font: system font links active", "Aurora fonts: system links active"},
    {"system-font-error", "ACL system-font: system font unavailable", "Aurora fonts: system font unavailable"},
    {"system-font-error", "ACL system-font: system font links invalid", "Aurora fonts: invalid system links"},
    {"system-font-error", "ACL system-font: font link manifest unavailable", "Aurora fonts: manifest unavailable"},
    {"aurora-style", "ACL aurora-style: autocomplete platform drawn", "Aurora style: autocomplete platform"},
    {"aurora-style", "ACL aurora-style: spinner platform drawn", "Aurora style: spinner platform"},
    {"aurora-style", "ACL aurora-style: imagebutton platform drawn", "Aurora style: imagebutton platform"},
    {"aurora-style", "ACL aurora-style: togglebutton platform drawn", "Aurora style: togglebutton platform"},
    {"aurora-style", "ACL aurora-style: progress fallback drawn", "Aurora style: progress fallback"},
    {"aurora-style", "ACL aurora-style: progress platform drawn", "Aurora style: progress platform"},
    {"aurora-style", "ACL aurora-style: seekbar platform drawn", "Aurora style: seekbar platform"},
    {"aurora-style", "ACL aurora-style: busy fallback drawn", "Aurora style: busy fallback"},
    {"aurora-style", "ACL aurora-style: indeterminate fallback drawn", "Aurora style: indeterminate fallback"},
    {"aurora-style", "ACL aurora-style: system icon drawn", "Aurora style: system icon drawn"},
    {"aurora-style", "ACL aurora-style: vector rtl mirrored", "Aurora style: vector RTL mirrored"},
    {"aurora-style", "ACL aurora-style: system icon unavailable", "Aurora style: system icon unavailable"},
    {"theme-resource", "ACL theme-icon: platform resource resolved", "Aurora icons: resource resolved"},
    {"theme-resource-error", "ACL theme-icon: system resource unavailable", "Aurora icons: resource unavailable"},
    {"theme-resource-error", "ACL theme-icon: invalid platform resource reference", "Aurora icons: invalid resource"},
    {"aurora-style", "ACL aurora-style: unmapped icon recorded", "Aurora style: unmapped icon recorded"},
    {"aurora-style", "ACL aurora-style: unmapped icon file unavailable", "Aurora style: unmapped icon file unavailable"},
    {"aurora-style", "ACL aurora-style: background icon name recognized", "Aurora style: background icon name recognized"},
    {"aurora-style", "ACL aurora-style: background icon contour recognized", "Aurora style: background icon contour recognized"},
    {"aurora-style", "ACL aurora-style: background icon queue full", "Aurora style: background icon queue full"},
    {"aurora-style", "ACL aurora-style: background icon recognition unavailable", "Aurora style: background icon recognition unavailable"},
    {"aurora-style", "ACL aurora-style: background icon priority unavailable", "Aurora style: background icon priority unavailable"},
    {"aurora-style", "gfx: Aurora Canvas preserves application colors", "Aurora Canvas: original colors"},
    {"orientation-frame", "Orientation transition: waiting for new frame", "Orientation: waiting for new frame"},
    {"orientation-frame", "Orientation transition: new frame ready", "Orientation: new frame ready"},
    {"orientation-frame", "Orientation transition: waiting for SurfaceView frames", "Orientation: waiting for SurfaceView frames"},
    {"orientation-unity", "unity: orientation surface update", "Orientation: Unity surface update"},
    {"orientation-unity", "unity: orientation EGL surface tagged", "Orientation: Unity EGL surface tagged"},
    {"orientation-unity", "unity: orientation native window tagged", "Orientation: Unity native window tagged"},
    {"orientation-unity", "unity: EGL surface has no orientation scope", "Orientation: Unity EGL surface untracked"},
    {"back-preview", "Back preview: previous CPU frame saved", "Back preview: previous CPU frame saved"},
    {"back-preview", "Back preview: previous GPU frame saved", "Back preview: previous GPU frame saved"},
    {"back-preview", "Back preview: previous native scene saved", "Back preview: previous native scene saved"},
    {"back-preview", "Back preview: asynchronous native scene capture started", "Back preview: asynchronous scene capture started"},
    {"back-preview", "Back preview: native scene frame after Back", "Back preview: native scene frame after Back"},
    {"back-preview", "Back preview: synthetic glass fade started", "Back preview: glass fade started"},
    {"back-preview", "Back preview: previous frame unavailable", "Back preview: previous frame unavailable"},
    {"back-preview", "Back preview: current CPU frame", "Back preview: current CPU frame"},
    {"back-preview", "Back preview: current GPU frame", "Back preview: current GPU frame"},
    {"back-preview", "Back preview: current native scene", "Back preview: current native scene"},
    {"back-preview", "Back preview: history push", "Back preview: history push"},
    {"back-preview", "Back preview: history pop", "Back preview: history pop"},
    {"back-preview", "Back preview: Compose navigation observer ready", "Back preview: Compose observer ready"},
    {"back-preview", "Back preview: Compose navigation not identified", "Back preview: Compose stack unavailable"},
    {"back-preview", "Back preview: Compose navigation hook unavailable", "Back preview: Compose hook unavailable"},
    {"back-preview", "Back preview: Compose navigation unavailable", "Back preview: Compose observer unavailable"},
    {"back-preview", "Back preview: Compose navigation observer stopped", "Back preview: Compose observer stopped"},
    {"back-preview", "Back preview: Compose navigation ambiguous", "Back preview: multiple Compose stacks"},
    {"back-preview", "Back preview: synthetic glass fallback", "Back preview: synthetic glass fallback"},
    {"back-preview", "Back gesture: app requested background", "Back gesture: app requested background"},
    {"back-preview", "Back gesture: minimize requested", "Back gesture: minimize requested"},
    {"back-preview", "Back gesture: window deactivated", "Back gesture: window deactivated"},
    {"back-preview", "Back gesture: window reactivated", "Back gesture: window reactivated"},
    {"back-preview", "Back gesture: window is still active after minimize request", "Back gesture: window still active"},
    {"back-preview", "Back preview: unable to capture current GPU frame", "Back preview: unable to capture current GPU frame"},
    {"back-preview", "Back preview reason: frame not current", "Back preview reason: frame not current"},
    {"back-preview", "Back preview reason: external frame pending", "Back preview reason: external frame pending"},
    {"back-preview", "Back preview reason: frame size invalid", "Back preview reason: frame size invalid"},
    {"back-preview", "Back preview reason: surface unavailable", "Back preview reason: surface unavailable"},
    {"back-preview", "Back preview reason: capture busy", "Back preview reason: capture busy"},
    {"back-preview", "Back preview reason: GPU canvas unavailable", "Back preview reason: GPU canvas unavailable"},
    {"back-preview", "Back preview reason: GPU composition pending", "Back preview reason: GPU composition pending"},
    {"back-preview", "Back preview reason: GPU layers present", "Back preview reason: GPU layers present"},
    {"back-preview", "Back preview reason: grab request failed", "Back preview reason: grab request failed"},
    {"back-preview", "Back preview reason: capture stale or invalid", "Back preview reason: capture stale or invalid"},
    {"back-preview", "Back preview reason: capture timeout", "Back preview reason: capture timeout"},
    {"back-preview", "Back preview reason: capture scheduling failed", "Back preview reason: capture scheduling failed"},
    {"camera-still", "camera: still capture is not ready after applying encoding settings", "Camera: still not ready after settings"},
    {"camera-still", "camera: still capture failed:", "Camera: native still failed"},
    {"camera-metadata", "camera metadata without opening the device:", "Camera2: characteristics read without opening"},
    {"microphone", "ACL microphone: started", "Microphone: started"},
    {"microphone", "ACL microphone: first PCM", "Microphone: first PCM"},
    {"microphone", "ACL microphone: start failed", "Microphone: start failed"},
    {"microphone", "ACL microphone: input stopped", "Microphone: input stopped"},
    {"microphone", "ACL microphone: stopped", "Microphone: stopped"},
    {"microphone", "ACL microphone: permission denied", "Microphone: permission denied"},
    {"gallery", "Gallery: open failed", "Gallery: open failed"},
    {"gallery", "Gallery: cannot share image:", "Gallery: cannot share image"},
    {"gallery", "Gallery: image could not be read", "Gallery: image could not be read"},
    {"background", "ACL background: FCM persisted", "FCM: persisted"},
    {"background", "ACL background: FCM receiver completed", "FCM: receiver completed"},
    {"background", "ACL background: FCM receiver failed; retained", "FCM: receiver failed, retained"},
    {"background", "ACL background: FCM acknowledgement failed", "FCM: acknowledgement failed"},
    {"background", "ACL background: task registered", "Background task: registered"},
    {"background", "ACL background: task registration failed", "Background task: registration failed"},
    {"background", "ACL background: native task started without window", "Background task: started without window"},
    {"background", "ACL background: task deferred; app data locked, pending retained", "Background task: app data locked, pending retained"},
    {"background", "ACL background: task timed out; pending retained", "Background task: timed out, pending retained"},
    {"background", "ACL background: task delivery completed", "Background task: delivery completed"},
    {"background", "ACL background: task delivery failed; pending retained", "Background task: delivery failed, pending retained"},
    {"background", "ACL background: FCM channel unavailable; local alarms only", "Background task: FCM unavailable, local alarms only"},
    {"background", "ACL background: foreground handoff completed; unacknowledged deliveries retained", "Background task: foreground handoff completed, pending retained"},
    {"background", "ACL background: foreground handoff failed", "Background task: foreground handoff failed"},
    {"system-ca", "ACL CA: system certificate store ready", "CA: system certificates ready"},
    {"system-ca", "ACL CA: system bundle unavailable", "CA: built-in certificates only"},
    {"system-ca", "ACL CA: system certificate store failed", "CA: system certificate store failed"},
    {"codecs", "ACL codec: rockchip mpp library unavailable", "Codec HW: rockchip mpp library unavailable"},
    {"codecs", "ACL codec: rockchip mpp ABI unavailable", "Codec HW: rockchip mpp ABI unavailable"},
    {"codecs", "ACL codec: rockchip mpp capability rejected", "Codec HW: rockchip mpp capability rejected"},
    {"codecs", "ACL codec: rockchip mpp decoder initialized", "Codec HW: rockchip mpp decoder initialized"},
    {"codecs", "ACL codec: rockchip mpp first picture", "Codec HW: rockchip mpp first picture"},
    {"codecs", "ACL codec: rockchip mpp initialization failed", "Codec HW: rockchip mpp initialization failed"},
    {"codecs", "ACL codec: rockchip mpp output timeout setup failed", "Codec HW: rockchip mpp output timeout setup failed"},
    {"codecs", "ACL codec: mpp nonblocking output unavailable; using timed polling", "Codec HW: nonblocking unavailable"},
    {"codecs", "ACL codec: rockchip mpp output timeout restore failed", "Codec HW: output timeout restore failed"},
    {"codecs", "ACL codec: rockchip mpp output frame rejected", "Codec HW: rockchip mpp output frame rejected"},
    {"codecs", "ACL codec: rockchip mpp buffer synchronization failed", "Codec HW: rockchip mpp buffer synchronization failed"},
    {"codecs", "ACL codec: rockchip mpp dequeue failed", "Codec HW: rockchip mpp dequeue failed"},
    {"codecs", "ACL codec: rockchip mpp info change failed", "Codec HW: rockchip mpp info change failed"},
    {"codecs", "ACL codec: rockchip mpp output frame error", "Codec HW: rockchip mpp output frame error"},
    {"codecs", "ACL codec: rockchip mpp frame release failed", "Codec HW: rockchip mpp frame release failed"},
    {"codecs", "ACL codec: rockchip mpp packet allocation failed", "Codec HW: rockchip mpp packet allocation failed"},
    {"codecs", "ACL codec: rockchip mpp queue failed", "Codec HW: rockchip mpp queue failed"},
    {"codecs", "ACL codec: rockchip mpp drain timeout", "Codec HW: rockchip mpp drain timeout"},
    {"codecs", "ACL codec: rockchip mpp drain produced no pictures", "Codec HW: rockchip mpp drain produced no pictures"},
    {"codecs", "ACL codec: rockchip mpp reset failed", "Codec HW: rockchip mpp reset failed"},
    {"codecs", "ACL codec: hardware replay limit reached", "Codec HW: replay limit reached"},
    {"codecs", "ACL codec: droidmedia hardware fallback active", "Codec HW: droidmedia fallback active"},
    {"codecs", "ACL codec: droidmedia decoder or FFmpeg 8 unavailable", "Codec HW: droidmedia decoder or FFmpeg 8 unavailable"},
    {"codecs", "ACL codec: droidmedia library or ABI unavailable", "Codec HW: droidmedia library or ABI unavailable"},
    {"codecs", "ACL codec: droidmedia capability check rejected", "Codec HW: droidmedia capability check rejected"},
    {"codecs", "ACL codec: droidmedia create or configure failed", "Codec HW: droidmedia create or configure failed"},
    {"codecs", "ACL codec: droidmedia start failed", "Codec HW: droidmedia start failed"},
    {"codecs", "ACL codec: droidmedia decoder initialization failed", "Codec HW: droidmedia initialization failed"},
    {"codecs", "ACL codec: droidmedia queue timeout", "Codec HW: droidmedia queue timeout"},
    {"codecs", "ACL codec: droidmedia queue wait failed", "Codec HW: droidmedia queue wait failed"},
    {"codecs", "ACL codec: droidmedia queue failed", "Codec HW: droidmedia queue failed"},
    {"codecs", "ACL codec: droidmedia drain timeout", "Codec HW: droidmedia drain timeout"},
    {"codecs", "ACL codec: droidmedia drain wait failed", "Codec HW: droidmedia drain wait failed"},
    {"codecs", "ACL codec: droidmedia drain failed", "Codec HW: droidmedia drain failed"},
    {"codecs", "ACL codec: droidmedia dequeue failed", "Codec HW: droidmedia dequeue failed"},
    {"codecs", "Unsupported droidmedia output color format", "Codec HW: droidmedia unsupported output format"},
    {"codecs", "ACL codec: droidmedia output frame rejected", "Codec HW: droidmedia output frame rejected"},
    {"codecs", "ACL codec: droidmedia asynchronous error", "Codec HW: droidmedia asynchronous decoder error"},
    {"codecs", "ACL codec: droidmedia replay limit reached", "Codec HW: droidmedia replay limit reached"},
    {"codecs", "ACL codec: AAC FFmpeg 62 initialization failed", "Codec AAC: FFmpeg 8 initialization failed"},
    {"codecs", "ACL codec: AAC FFmpeg 61 initialization failed", "Codec AAC: FFmpeg 7 initialization failed"},
    {"codecs", "ACL codec: video FFmpeg 62 initialization failed", "Codec video: FFmpeg 8 initialization failed"},
    {"codecs", "ACL codec: video FFmpeg 61 initialization failed", "Codec video: FFmpeg 7 initialization failed"},
    {"codecs", "AndroidCompatibilityLayer audio codec: decoder initialization failed", "Codec: decoder initialization failed"},
    {"codecs", "droidmedia disabled after a stop failure", "Codec HW: droidmedia disabled after stop failure"},
    {"codecs", "cannot start bounded droidmedia stop", "Codec HW: droidmedia stop worker unavailable"},
    {"droidmedia", "droidmedia started:", "droidmedia started"},
    {"droidmedia", "droidmedia stop timed out; disabling hardware decoder for this process", "droidmedia stop timed out; disabling hardware decoder for this process"},
    {"droidmedia", "droidmedia.*(?:fail|error|timeout|timed out|fallback)", "droidmedia: error, timeout or fallback"},
    {"codecs", "ACL codec: first hardware picture", "ACL codec: first hardware picture"},
    {"codecs", "ACL codec: video software decoder selected", "ACL codec: video software decoder selected"},
    {"codecs", "ACL codec: video software fallback active", "ACL codec: video software fallback active"},
    {"codecs", "media: extractor: 0 compressed tracks", "Media extractor: no compressed tracks"},
    {"codecs", "media: extractor: [1-9][0-9]* compressed tracks", "Media extractor: compressed tracks available"},
    {"codecs", "(?:codec|decoder|encoder).*(?:(?<!\\b0 )fail|error|timeout|timed out|fallback|unavailable)|(?:fallback|timeout).*(?:codec|decoder|encoder)", "codec: error, timeout or fallback"},
    {"gpu-canvas", "Experimental GPU Canvas active", "GPU Canvas active"},
    {"gpu-canvas", "Experimental GPU presentation active; Qt consumed an EGLImage", "GPU presentation active: Qt consumed an EGLImage"},
    {"gpu-canvas", "Experimental GPU Canvas unavailable; using the CPU Canvas fallback", "GPU Canvas unavailable: CPU fallback"},
    {"gpu-canvas", "GPU Canvas falling back to CPU: could not create a complete color-filter framebuffer", "GPU Canvas CPU fallback: color-filter framebuffer"},
    {"gpu-canvas", "GPU Canvas falling back to CPU: could not create a complete framebuffer", "GPU Canvas CPU fallback: framebuffer"},
    {"gpu-canvas", "GPU Canvas falling back to CPU: shared OpenGL context is unavailable", "GPU Canvas CPU fallback: shared context unavailable"},
    {"gpu-canvas", "GPU Canvas falling back to CPU: bitmap exceeds the GPU's maximum texture size", "GPU Canvas CPU fallback: texture too large"},
    {"gpu-canvas", "GPU Canvas falling back to CPU: GPU bitmap allocation or upload failed", "GPU Canvas CPU fallback: bitmap allocation or upload"},
    {"gpu-canvas", "Experimental GPU Canvas presentation failed", "GPU Canvas presentation failed: CPU fallback"},
    {"gpu-canvas", "GPU Canvas.*(?:capture|import).*native EGL texture", "GPU Canvas: native EGL texture capture/import error"},
    {"gpu-canvas", "GPU Canvas EGL.*(?:fail|cannot|unavailable)", "GPU Canvas: EGL capability error"},
    {"gpu-canvas", "java:.*(?:no EGL|no OpenGL ES .*context|surface could be made|context was lost)", "Android EGL: context or surface error"},
    {"gpu-canvas", "java: the shell did not take an OpenGL ES frame", "Android GL: CPU composition fallback"},
    {"google-login-gpu", "WebView GPU: native EGL texture capture ready", "WebView GPU: capture ready"},
    {"native-webview", "Native WebView: accelerated browser attached", "Android WebView: Aurora GPU browser attached"},
    {"native-webview", "Native WebView: accelerated rendering unavailable", "Android WebView: no GPU browser"},
    {"native-webview", "Native WebView: GPU scene marker rejected", "Android WebView: scene marker rejected"},
    {"native-webview", "Native WebView: Android User-Agent selected", "Android WebView: Android User-Agent"},
    {"native-webview", "Native WebView: waiting for browser startup", "Android WebView: waiting for browser"},
    {"native-webview", "Native WebView: startup ready", "Android WebView: browser ready"},
    {"native-webview-signin", "Native WebView: sign-in browser resumed", "Google sign-in: foreground WebView resumed"},
    {"native-webview", "Native WebView: startup (?:timed out|command queue full)", "Android WebView: startup failed"},
    {"native-webview", "Native WebView: User-Agent rejected", "Android WebView: User-Agent rejected"},
    {"native-webview", "Native WebView: per-view setting ignored:", "Android WebView: system profile retained"},
    {"native-webview-bridge", "Native WebView: androidx\\.webkit glue unavailable", "Android WebView: androidx features unavailable"},
    {"native-webview-bridge", "Native WebView: androidx\\.webkit \\S+ failed", "Android WebView: androidx callback failed"},
    {"native-webview", "Native WebView: system profile unavailable", "Android WebView: system profile unavailable"},
    {"native-webview-provider", "Native WebView: Aurora provider selected", "Android WebView: Aurora provider active"},
    {"native-webview-cookie", "Native cookie operation completed", "Android WebView: cookie operation completed"},
    {"native-webview-cookie", "Native cookie operation (?:failed|returned false)|Native WebView: profile (?:operation|request).*(?:fail|unavailable|timed out)|Native WebView: (?:unsupported CEF cookie ABI|CEF cookie store (?:not ready|startup queue full|refused))", "Android WebView: cookie/profile operation failed"},
    {"native-webview-cookie", "Native WebView: waiting for CEF cookie store|Native WebView: CEF cookie store ready after [0-9]+ ms", "Android WebView: waiting for CEF cookie store"},
    {"native-webview-cookie", "Native WebView: CEF cookie store not accepting [A-Za-z]+ yet", "Android WebView: cookie store busy, retrying"},
    {"native-webview-cookie", "Native WebView: CEF cookie [A-Za-z]+ accepted after [0-9]+ ms retry", "Android WebView: cookie retry succeeded"},
    {"native-webview-ime", "Native WebView: native IME editor connected", "Android WebView: native keyboard connected"},
    {"native-webview-ime", "Native WebView: system keyboard requested after focus", "Android WebView: keyboard requested after focus"},
    {"native-webview-ime", "Native WebView: system keyboard visible", "Android WebView: system keyboard visible"},
    {"native-webview-ime", "Native WebView: (?:input|editor input).*?(?:rejected|failed|stopped)", "Android WebView: input rejected"},
    {"native-webview-bridge", "Native WebView: navigation callback (?:unavailable|failed|interrupted)", "Android WebView: navigation callback failed"},
    {"native-webview-bridge", "Native WebView: POST form submit observed", "Android WebView: POST form submit observed"},
    {"native-webview-bridge", "Native WebView: GET form submit observed", "Android WebView: GET form submit observed"},
    {"native-webview-bridge", "Native WebView: page observer active", "Android WebView: page observer active"},
    {"native-webview-bridge", "Native WebView: trusted page click observed", "Android WebView: page click observed"},
    {"native-webview-bridge", "Native WebView: page JavaScript error", "Android WebView: page JavaScript error"},
    {"native-webview-bridge", "Native WebView: page promise rejected", "Android WebView: page promise rejected"},
    {"native-webview-bridge", "Native WebView: page resource failed after click", "Android WebView: page resource failed"},
    {"native-webview-bridge", "Native WebView: page request observer unavailable", "Android WebView: request observer unavailable"},
    {"native-webview-bridge", "Native WebView: page (?:fetch|xmlhttprequest) response status [0-9]{1,3}", "Android WebView: page request failed"},
    {"native-webview", "Native WebView: main document load started", "Android WebView: main document load started"},
    {"native-webview", "Native WebView: main document load finished status [0-9]{1,3}", "Android WebView: main document load finished"},
    {"native-webview-bridge", "Native WebView: main document load failed -?[0-9]{1,4}", "Android WebView: main document load failed"},
    {"native-webview-bridge", "Native WebView: navigation intercepted by Android", "Android WebView: navigation intercepted"},
    {"native-webview-bridge", "Native WebView: navigation rejected by scheme filter", "Android WebView: scheme rejected"},
    {"native-webview-bridge", "Native WebView: redirect allowed", "Android WebView: redirect allowed"},
    {"native-webview-bridge", "Native WebView: navigation allowed", "Android WebView: navigation allowed"},
    {"native-webview-bridge", "Native WebView: diag navigation decision .*result=0", "Android WebView: navigation blocked"},
    {"native-webview-bridge", "Native WebView: diag injection probe failed|Native WebView: diag page script missing", "Android WebView: page script not injected"},
    {"native-webview-bridge", "Native WebView: diag (?:popup|tab) requested", "Android WebView: popup/tab requested"},
    {"native-webview-bridge", "Native WebView: diag after click \\+15s loading=1", "Android WebView: still loading 15 s after click"},
    {"google-login-gpu", "WebView GPU: native EGL texture capture unavailable; software fallback", "WebView GPU: software fallback"},
    {"google-login-frames", "Shared microG UI frame ready:", "Shared microG UI frame ready"},
    {"google-login-android-ui", "Shared microG UI: Android elements", "microG: Android UI"},
    {"google-login-frames", "Shared microG frame suppressed: window ownership is unavailable", "Shared microG frame suppressed: window ownership is unavailable"},
    {"google-login-frames", "Shared microG UI cleanup is blocked; sign-in remains reserved", "Shared microG UI cleanup is blocked; sign-in remains reserved"},
    {"ordered-broadcasts", "Shared microG client ordered broadcast received", "Shared microG client ordered broadcast received"},
    {"ordered-broadcasts", "ordered broadcast.*(?:fail|error|closed|lost|reject|invalid|unavailable|pending|could not)", "microG: ordered broadcast error"},
    {"microg-bridge", "Binder bridge disconnected:", "Binder bridge disconnected"},
    {"microg-bridge", "Shared microG provider stream transfer failed:", "Shared microG provider stream transfer failed"},
    {"microg-fd", "Shared microG Binder descriptors sent", "Shared microG Binder descriptors sent"},
    {"microg-fd", "Shared microG Binder descriptors received", "Shared microG Binder descriptors received"},
    {"microg-fd", "(?:microg|binder|parcel|bridge).*(?:\\bfd\\b|file descriptor)|(?:\\bfd\\b|file descriptor).*(?:microg|binder|parcel|bridge)", "microG: file descriptor / bridge"},
    {"google-login", "Shared microG client account result: success", "Shared microG client account result: success"},
    {"google-login", "Shared microG client account result: cancelled", "Shared microG client account result: cancelled"},
    {"google-login", "Shared microG client account result: failed", "Shared microG client account result: failed"},
    {"google-login", "Shared microG client channel ready\\.", "Google / microG: client channel ready"},
    {"google-login", "Shared microG client channel open failed\\.", "Google / microG: client channel open failed"},
    {"google-login", "Google services provider: none", "Google services: provider none"},
    {"google-login", "Google services provider: microg", "Google services: provider microG"},
    {"microg-tls-module", "Shared microG module APK ready\\.", "microG module: APK ready"},
    {"microg-companion", "microG Companion package ready:", "microG Companion: package metadata loaded"},
    {"microg-tls-module", "Shared microG module APK unavailable:", "microG module: APK unavailable"},
    {"google-login", "GmsClient: unable to connect to service:", "Google / microG: GMS service connection failed"},
    {"google-login", "ServiceBindIntentUtils: Dynamic intent resolution failed:", "Google / microG: dynamic service resolution failed"},
    {"google-login", "DynamiteModule: Invalid GmsCore APK, remote loading disabled\\.", "Google / microG: GMS module package unavailable"},
    {"google-login", "Shared microG service bind failed\\.|Shared microG rejected the bind transaction\\.", "Google / microG: bind failed"},
    {"google-login", "Shared microG service binding refused: service unavailable or not public", "Google / microG: service unavailable or private"},
    {"google-login", "Shared Google account service unavailable|Shared account service unavailable|Shared microG client bootstrap is unavailable", "Google / microG: account bridge unavailable"},
    {"google-login", "The shared microG worker is unavailable\\.|Shared microG backend unavailable:", "Google / microG: worker unavailable"},
    {"google-login", "Shared microG client startup is unavailable\\.|Shared microG descriptor is unavailable\\.", "Google / microG: client startup unavailable"},
    {"google-login", "Shared microG client router is closed\\.|Shared microG client channel is closed\\.|Account channel closed", "Google / microG: client channel closed"},
    {"google-login", "Google account is unavailable", "Google / microG: requested account unavailable"},
    {"google-login", "Another Google sign-in is active or the account screen is unavailable", "Google / microG: sign-in busy or screen unavailable"},
    {"google-login", "Shared microG account screen launch failed|starting shared microG activity failed", "Google / microG: sign-in screen launch failed"},
    {"google-login", "Account request timed out|Shared microG account outcome: operation=[235] outcome=TIMEOUT\\b", "Google / microG: account request timeout"},
    {"google-login", "Shared microG account outcome: operation=3 outcome=ERROR\\b", "Google / microG: auth token request failed"},
    {"google-login", "Shared microG account outcome: operation=2 outcome=ERROR\\b", "Google / microG: add account request failed"},
    {"google-login", "Shared microG client account callback failed", "Google / microG: account callback failed"},
    {"google-login", "checkin: Google Play services has no Android ID after [0-9]+ ms", "Google / microG: check-in timed out"},
    {"notifications", "System notification service is unavailable", "Android notification: D-Bus unavailable"},
    {"notifications", "System notification permission denied", "Android notification: permission denied"},
    {"notifications", "System notification post failed", "Android notification: post failed"},
    {"notifications", "System notification update failed", "Android notification: update failed"},
    {"notifications", "System notification cancellation failed\\.|notification cancellation failed", "Android notification: cancel failed"},
    {"notifications", "notification delivery failed", "Android notification: post/update failed"},
    {"notifications", "Android notification limit reached\\.", "Android notification: limit reached"},
    {"notifications", "ACL notification: posted", "Android notification: posted"},
    {"notifications", "ACL notification: removed", "Android notification: removed"},
    {"background", "ACL background: job -?[0-9]+ waiting for network", "Background job: waiting for network"},
    {"background", "ACL scheduling: background policy applied", "Thread scheduling: background policy applied"},
    {"background", "ACL scheduling: host priority unavailable", "Thread scheduling: host priority unavailable"},
    {"gpu-canvas", "ACL GPU: Android renderer Adreno \\(TM\\) [0-9]+", "Graphics: Adreno model reported to apps"},
    {"runtime", "ACL JNI: running dependency initializer", "JNI: running dependency initializer"},
    {"runtime", "ACL package: registered split components", "Package: split components registered"},
    {"runtime", "ACL linker: guest executable metadata available", "Linker: guest executable metadata ready"},
    {"runtime", "ACL loader: app plugin class scope created", "Loader: app plugin class scope created"},
    {"runtime", "ACL loader: ART DexFile cookie exposed", "Loader: ART DexFile cookie exposed"},
    {"runtime", "dvm: DEX resolution cache uses lazy pages", "Loader: DEX cache uses lazy pages"},
    {"runtime", "dvm: interface call cache allocated lazily", "Runtime: interface cache allocated lazily"},
    {"runtime", "dvm: service class lookup cache active", "Runtime: service class lookup cached"},
    {"runtime", "dvm: class member tables sized to their entries", "Runtime: class member tables compact"},
    {"runtime", "dvm: method code item derived from instructions", "Runtime: method code metadata compact"},
    {"runtime", "dvm: StringFactory constructor lookup cached", "Runtime: StringFactory lookup cached"},
    {"runtime", "ACL network: reported active per-network DNS servers", "Network: active DNS servers reported"},
    {"runtime", "ACL process: another app process exited alone", "Process: secondary process exited alone"},
    {"runtime", "ACL input: listed a game controller as an Android input device", "Input: game controller listed"},
    {"runtime", "ACL input: delivered a game controller key", "Input: game controller key delivered"},
    {"runtime", "ACL bluetooth: waiting for the host radio state", "Bluetooth: waiting for radio state"},
    {"runtime", "ACL bluetooth: discovery uses LE scan", "Bluetooth: discovery uses LE scan"},
    {"runtime", "ACL bluetooth: restored an address from a parcel", "Bluetooth: address restored from parcel"},
    {"runtime", "ACL intent: restored a filter from a local Parcel", "Intent: restored filter from Parcel"},
    {"runtime", "ACL graphics: SurfaceControl follows SurfaceView", "Graphics: SurfaceControl follows SurfaceView"},
    {"runtime", "ACL surface: window surface handed to app", "Graphics: window surface handed to app"},
    {"runtime", "ACL runtime: background sampling reduced", "Runtime: background sampling reduced"},
    {"runtime", "ACL runtime: app process inherited shared libraries", "Runtime: process inherited shared libraries"},
    {"runtime", "ACL display: built-in display category resolved", "Display: built-in category exposes main screen"},
    {"runtime", "ACL display: main display type is internal", "Display: main screen is internal"},
    {"runtime", "ACL display: Android window keep-screen-on requested", "Display: screen-on requested"},
    {"runtime", "ACL display: Android window keep-screen-on released", "Display: screen-on released"},
    {"runtime", "ACL NFC: NDEF message parsed", "NFC: NDEF message parsed"},
    {"runtime", "ACL NFC: tag metadata available", "NFC: tag metadata available"},
    {"runtime", "ACL NFC: reader available", "NFC: reader available"},
    {"runtime", "ACL wifi: joined a network for the app", "Wi-Fi: network joined for app"},
    {"runtime", "ACL wifi: restored link information from a local Parcel", "Wi-Fi: restored link information from Parcel"},
    {"runtime", "ACL wifi: turned the radio for the app", "Wi-Fi: radio switched for app"},
    {"runtime", "ACL speech: TextToSpeech bound the system engine", "Speech: TTS engine bound"},
    {"runtime", "ACL speech: the host has no speech synthesis", "Speech: no host voices"},
    {"runtime", "ACL gfx: blurred a shape by its paint's BlurMaskFilter", "Graphics: BlurMaskFilter blurred"},
    {"runtime", "ACL gfx: made a typeface from a font file", "Graphics: typeface loaded from file"},
    {"runtime", "camera2ndk: the app's native code asked for the cameras", "Camera NDK: camera list read"},
    {"runtime", "ACL state: restored TextView parcel", "Saved state: TextView parcel restored"},
    {"runtime", "ACL resources: resolved text array in subclass", "Resources: text array resolved"},
    {"runtime", "ACL EGL: reported window size before swap", "EGL: new window size before swap"},
    {"runtime", "ACL OpenSL ES: enforced player buffer queue capacity", "OpenSL ES: buffer queue limit active"},
    {"runtime", "ACL OpenSL ES: created a microphone recorder", "OpenSL ES: microphone recorder created"},
    {"runtime", "ACL audio: buffer completion before reading the next buffer", "Audio: ordered buffer callback"},
    {"runtime", "ACL audio: delivered a playback position notification", "Audio: playback position notified"},
    {"runtime", "ACL input: queued events during Java array allocation", "Input: accepted events during allocation"},
    {"runtime", "ACL input: created a pointer event with Android metadata", "Input: pointer event metadata recorded"},
    {"runtime", "ACL input: mapped text to virtual keyboard events", "Input: virtual keyboard mapped text"},
    {"runtime", "ACL input: forwarded physical keyboard key events", "Input: physical keyboard keys forwarded to Android"},
    {"runtime", "ACL content: dispatched a batch of local observer changes", "Content: observer change batch delivered"},
    {"runtime", "ACL content: opened a cancellation-aware descriptor", "Content: descriptor opened with cancellation API"},
    {"runtime", "ACL WebView: kept the active provider when another guest process configured WebView", "WebView: ignored another guest process's setting"},
    {"runtime", "ACL contacts: committed a change in the private guest store", "Contacts: private store write committed"},
    {"runtime", "ACL input: a guest view consumed wheel scrolling", "Input: guest view handled wheel scrolling"},
    {"runtime", "ACL input: restored an input event from a local Parcel", "Input: restored an event from Parcel"},
    {"runtime", "ACL input: a guest view handled mouse hover", "Input: guest view handled mouse hover"},
    {"runtime", "ACL input: queued native mouse motion", "Input: mouse motion queued for NativeActivity"},
    {"runtime", "ACL input: forwarded a Java-window event to its native queue", "Input: event forwarded to a window's native queue"},
    {"runtime", "ACL input: forwarded physical mouse buttons as Android SOURCE_MOUSE events", "Input: physical mouse buttons forwarded to Android"},
    {"runtime", "ACL input: handled a guest context press", "Input: guest view handled a context press"},
    {"runtime", "ACL intent: Aurora accepted a guest link", "Links: Aurora accepted an external launch request"},
    {"runtime", "MOZ_CRASH: ", "Runtime: Gecko crash reason recorded"},
    {"runtime", "ACL preferences: wrote a private snapshot outside the read lock", "Preferences: snapshot written"},
    {"runtime", "ACL preferences: merged a shared snapshot outside the read lock", "Preferences: shared changes merged"},
    {"runtime", "ACL bluetooth: restored a scan filter from Parcel", "Bluetooth: restored scan filter from Parcel"},
    {"runtime", "ACL jobs: restored local run parameters from Parcel", "Jobs: restored local run parameters from Parcel"},
    {"runtime", "ACL splits: loaded an isolated feature class scope", "APK: loaded isolated split classes"},
    {"runtime", "ACL intent: read a typed Parcelable array extra", "Intent: read typed Parcelable array extra"},
    {"runtime", "ACL text widget: retained a custom action mode callback", "Text widget: retained custom action mode callback"},
    {"runtime", "ACL lifecycle: hidden UI trim for", "Lifecycle: dispatched hidden UI memory trim"},
    {"runtime", "ACL lifecycle: waiting for a replacement activity after finish", "Lifecycle: waiting for replacement activity"},
    {"runtime", "ACL GL debug: wrapped the existing GL/EGL driver", "GL: attached debug checks to the current driver"},
    {"runtime", "ACL install: opened a guest install session", "Installer: opened guest install session"},
    {"runtime", "ACL install: restored open guest install sessions", "Installer: restored unfinished downloads"},
    {"runtime", "ACL install: inherited guest install session created", "Installer: inherited session created"},
    {"runtime", "ACL install: preapproval unavailable before commit", "Installer: confirmation still required at commit"},
    {"runtime", "APK update: stage=building-rpm", "APK update: building RPM"},
    {"runtime", "APK update: stage=staging", "APK update: staging APK"},
    {"runtime", "APK update: stage=waiting-rpm", "APK update: waiting for RPM"},
    {"runtime", "APK update: stage=published", "APK update: published"},
    {"runtime", "APK update: stage=timeout", "APK update: confirmation timed out"},
    {"runtime", "ACL text selection: built entity configuration", "Text classifier: configured entity types"},
    {"runtime", "ACL text selection: fallback has no link or language model", "Text classifier: empty link and language suggestions"},
    {"runtime", "ACL resources: inflated a drawable at its current XML tag", "Resources: child drawable inflated"},
    {"runtime", "ACL network: decoded Android network handle", "Network: handle decoded"},
    {"runtime", "ACL socket: enabled host SO_REUSEPORT", "UDP: port sharing enabled"},
    {"runtime", "ACL network: allocated a new default network identity", "Network: default link changed"},
    {"runtime", "ACL network: dispatched a system connectivity broadcast", "Network: connectivity broadcast sent"},
    {"runtime", "ACL network: selected a longest-prefix route", "Network: matched route prefix"},
    {"runtime", "ACL network: reported active interface addresses and MTU", "Network: active link reported"},
    {"runtime", "ACL network: resolved through the active network handle", "Network: handle used for resolution"},
    {"runtime", "ACL network: accepted the default bearer for a guest socket", "Network: socket accepted default bearer"},
    {"runtime", "ACL network: recorded a guest default-bearer selection", "Network: guest bearer selection recorded"},
    {"runtime", "ACL network: started a pollable host DNS query", "DNS: descriptor query started"},
    {"runtime", "ACL network: opened DNS-SD on the active link", "Network: DNS-SD active link"},
    {"runtime", "ACL network: WifiManager using the active Wi-Fi link address", "Wi-Fi: active link address"},
    {"background", "ACL background: job started", "Background job: started"},
    {"background", "ACL background: job finished", "Background job: finished"},
    {"background", "ACL background: job stopped", "Background job: cancelled by app"},
    {"background", "ACL background: job failed", "Background job: failed"},
    {"background", "ACL background: WorkManager job started", "WorkManager job: started"},
    {"background", "ACL background: WorkManager job finished", "WorkManager job: finished"},
    {"background", "ACL background: WorkManager job stopped", "WorkManager job: finished"},
    {"background", "ACL background: alarm scheduled", "Alarm: scheduled"},
    {"background", "ACL background: alarm fired", "Alarm: fired"},
    {"background", "ACL background: alarm failed", "Alarm: failed"},
    {"background", "ACL background: alarm persisted", "Alarm: persisted"},
    {"background", "ACL background: alarms restored", "Alarm: restored"},
    {"background", "ACL background: alarm receiver completed", "Alarm: receiver completed"},
    {"background", "ACL background: alarm persistence failed", "Alarm: persistence failed"},
    {"background", "ACL background: alarm cancellation failed", "Alarm: cancellation failed"},
    {"background", "ACL background: alarm update failed", "Alarm: update failed"},
    {"background", "ACL background: alarm acknowledgement failed", "Alarm: acknowledgement failed"},
    {"background", "ACL background: alarm receiver failed; retained", "Alarm: receiver failed, retained"},
    {"background", "ACL background: alarm scheduling failed; retained", "Alarm: scheduling failed, retained"},
    {"background", "ACL background: alarm is process-local \\(unsupported target\\)", "Alarm: unsupported target, process-local"},
    {"background", "ACL background: alarm is process-local \\(unsupported payload\\)", "Alarm: unsupported payload, process-local"},
    {"background", "ACL background: foreground service started", "Foreground service: started"},
    {"background", "ACL background: foreground service stopped", "Foreground service: finished"},
    {"crashes-and-bridges", "fatal|crash|sigsegv|sigabrt|segmentation fault|uncaught exception|(?:bridge|microg).*(?:fail|error|timeout|timed out|disconnect)", "Crash or bridge error"}
};
void appendOverlayLine(const QString &line)
{
    const QString trimmed = line.left(4096).trimmed();
    if (trimmed.isEmpty()) return;
    const QString unsupportedPrefix = QStringLiteral("Native scene omits unsupported operation: ");
    const int unsupportedOffset = trimmed.indexOf(unsupportedPrefix);
    if (unsupportedOffset >= 0) {
        const QString description = line.size() <= 4096
            ? trimmed.mid(unsupportedOffset + unsupportedPrefix.size()) : QString();
        overlayLines.append(QStringLiteral("Native scene: unsupported drawing: %1")
                            .arg(NativeSceneUnsupported::safeDescription(description)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch unsupported = line.size() <= 4096
        ? NativeSceneUnsupported::summaryPattern().match(trimmed) : QRegularExpressionMatch();
    if (unsupported.hasMatch()) {
        overlayLines.append(QStringLiteral("Scene signals: %1/%2 frames; %3; +%4 types")
                            .arg(unsupported.captured(2), unsupported.captured(1),
                                 unsupported.captured(3), unsupported.captured(4)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch slowFrame = line.size() <= 4096
        ? slowFramePattern().match(trimmed) : QRegularExpressionMatch();
    if (slowFrame.hasMatch()) {
        QString summary = QStringLiteral("UI #%1: %2 ms, CPU %3; layout %4, draw %5")
            .arg(slowFrame.captured(1), slowFrame.captured(2),
                 slowFrame.captured(4) == QLatin1String("1") ? slowFrame.captured(3) + QLatin1String(" ms")
                                                              : QStringLiteral("unavailable"),
                 slowFrame.captured(5), slowFrame.captured(6));
        if (!slowFrame.captured(7).isEmpty())
            summary += QStringLiteral("; text calls %1").arg(slowFrame.captured(7));
        overlayLines.append(summary);
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch slowFrameSched = line.size() <= 4096
        ? slowFrameSchedPattern().match(trimmed) : QRegularExpressionMatch();
    if (slowFrameSched.hasMatch()) {
        const QString frame = QStringLiteral("UI #%1:").arg(slowFrameSched.captured(1));
        const QString sched = QStringLiteral("; waits %1, preempted %2, faults %3/%4")
            .arg(slowFrameSched.captured(2), slowFrameSched.captured(3),
                 slowFrameSched.captured(4), slowFrameSched.captured(5));
        for (int i = overlayLines.size() - 1; i >= 0; --i) {
            if (overlayLines.at(i).startsWith(frame)) {
                if (!overlayLines.at(i).contains(QLatin1String("; waits "))) overlayLines[i] += sched;
                return;
            }
        }
        overlayLines.append(frame + sched.mid(1));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch frameBudget = line.size() <= 4096
        ? frameBudgetPattern().match(trimmed) : QRegularExpressionMatch();
    if (frameBudget.hasMatch()) {
        overlayLines.append(QStringLiteral("UI budget: >33 ms %1/%2, max %3 ms; layout %4, draw %5, host %6")
                            .arg(frameBudget.captured(2), frameBudget.captured(1), frameBudget.captured(4),
                                 frameBudget.captured(5), frameBudget.captured(6), frameBudget.captured(7)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch backCapture = line.size() <= 4096
        ? backCapturePattern().match(trimmed) : QRegularExpressionMatch();
    if (backCapture.hasMatch()) {
        overlayLines.append(QStringLiteral("Back capture: %1 ms").arg(backCapture.captured(1)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch gfxProbe = line.size() <= 4096
        ? gfxFrameProbePattern().match(trimmed) : QRegularExpressionMatch();
    if (gfxProbe.hasMatch()) {
        static const char *const phases[] = {
            "setup", "record", "prepare", "snapshot", "lock", "wait", "validate", "publish", "inline"
        };
        int largest = 0;
        double largestNs = gfxProbe.captured(6).toDouble();
        for (int i = 1; i < 9; ++i) {
            const double ns = gfxProbe.captured(6 + i).toDouble();
            if (ns > largestNs) { largest = i; largestNs = ns; }
        }
        QString summary = QStringLiteral("Gfx #%1 %2: %3 ms, CPU %4; %5 %6 ms; lost %7")
                            .arg(gfxProbe.captured(1), gfxProbe.captured(2),
                                 QString::number(gfxProbe.captured(3).toDouble() / 1000000.0, 'f', 2),
                                 gfxProbe.captured(5) == QLatin1String("1")
                                     ? QString::number(gfxProbe.captured(4).toDouble() / 1000000.0, 'f', 2) + QLatin1String(" ms")
                                     : QStringLiteral("unavailable"),
                                 QString::fromLatin1(phases[largest]),
                                 QString::number(largestNs / 1000000.0, 'f', 2), gfxProbe.captured(15));
        if (!gfxProbe.captured(16).isEmpty()) {
            summary += QStringLiteral("; snap lock/writer/settle %1/%2/%3 ms")
                .arg(QString::number(gfxProbe.captured(16).toDouble() / 1000000.0, 'f', 2),
                     QString::number(gfxProbe.captured(17).toDouble() / 1000000.0, 'f', 2),
                     QString::number(gfxProbe.captured(18).toDouble() / 1000000.0, 'f', 2));
            if (!gfxProbe.captured(19).isEmpty())
                summary += QStringLiteral(", GPU capture %1 ms")
                    .arg(QString::number(gfxProbe.captured(19).toDouble() / 1000000.0, 'f', 2));
        }
        overlayLines.append(summary);
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch gfxRender = line.size() <= 4096
        ? gfxFrameRenderPattern().match(trimmed) : QRegularExpressionMatch();
    if (gfxRender.hasMatch()) {
        overlayLines.append(QStringLiteral("Render #%1 %2/Gfx #%3 %4: queue %5, replay %6, present %7 ms; log overlap %8 ms")
                            .arg(gfxRender.captured(3), gfxRender.captured(2), gfxRender.captured(1),
                                 gfxRender.captured(4),
                                 QString::number(gfxRender.captured(7).toDouble() / 1000000.0, 'f', 2),
                                 QString::number(gfxRender.captured(5).toDouble() / 1000000.0, 'f', 2),
                                 QString::number(gfxRender.captured(6).toDouble() / 1000000.0, 'f', 2),
                                 QString::number(gfxRender.captured(8).toDouble() / 1000000.0, 'f', 2)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch gcBreakdown = line.size() <= 4096
        ? gcBreakdownPattern().match(trimmed) : QRegularExpressionMatch();
    if (gcBreakdown.hasMatch()) {
        overlayLines.append(QStringLiteral("GC worker sums: roots %1 ms, graph %2 ms; CPU %3")
                            .arg(gcBreakdown.captured(1), gcBreakdown.captured(3),
                                 gcBreakdown.captured(5) == QLatin1String("1")
                                     ? gcBreakdown.captured(2) + QLatin1String("/") + gcBreakdown.captured(4) + QLatin1String(" ms")
                                     : QStringLiteral("unavailable")));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch gcBarrier = line.size() <= 4096
        ? gcBarrierPattern().match(trimmed) : QRegularExpressionMatch();
    if (gcBarrier.hasMatch()) {
        QString text = QStringLiteral("GC stops %1/%2 ms; changed %3, new %4; precleaned %5 in %6 rounds, %7 ms; classes alongside %8 ms")
                           .arg(gcBarrier.captured(1), gcBarrier.captured(2), gcBarrier.captured(4),
                                gcBarrier.captured(5), gcBarrier.captured(6), gcBarrier.captured(7),
                                gcBarrier.captured(8), gcBarrier.captured(9));
        if (gcBarrier.capturedLength(10) > 0)
            text += QStringLiteral("; dirty classes %1").arg(gcBarrier.captured(10));
        if (gcBarrier.capturedLength(11) > 0)
            text += QStringLiteral("; marked alongside %1 ms").arg(gcBarrier.captured(11));
        if (gcBarrier.capturedLength(12) > 0)
            text += QStringLiteral("; heap locked after resume %1 ms, swept alongside %2 ms, end locked %3 ms")
                        .arg(gcBarrier.captured(3), gcBarrier.captured(12), gcBarrier.captured(13));
        if (gcBarrier.capturedLength(15) > 0)
            text += QStringLiteral("; to stop %1/%2 ms, resume %3/%4 ms")
                        .arg(gcBarrier.captured(15), gcBarrier.captured(16), gcBarrier.captured(17), gcBarrier.captured(18));
        if (gcBarrier.capturedLength(19) > 0)
            text += QStringLiteral("; held without a signal %1 of %2 threads")
                        .arg(gcBarrier.captured(20), gcBarrier.captured(19));
        if (gcBarrier.capturedLength(21) > 0)
            text += QStringLiteral("; unchanged DVM stacks skipped %1").arg(gcBarrier.captured(21));
        overlayLines.append(text);
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch gcSlowStop = line.size() <= 4096
        ? gcSlowStopPattern().match(trimmed) : QRegularExpressionMatch();
    if (gcSlowStop.hasMatch()) {
        overlayLines.append(QStringLiteral("GC slow to stop: %1 ms, the last of %2 threads%3")
                            .arg(gcSlowStop.captured(1), gcSlowStop.captured(2),
                                 gcSlowStop.capturedLength(3) > 0 ? QStringLiteral(", waiting on a monitor") : QString()));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    if (trimmed.startsWith(QLatin1String("Native WebView frames:"))) {
        const auto frames = webViewFramesPattern().match(trimmed);
        if (line.size() <= 4096 && frames.hasMatch()) {
            const double rate = 1000.0 * frames.captured(1).toDouble() / frames.captured(2).toDouble();
            overlayLines.append(QStringLiteral("WebView: %1 textures/s; target %2")
                                .arg(rate, 0, 'f', 1).arg(frames.captured(3)));
            while (overlayLines.size() > 6) overlayLines.removeFirst();
        }
        return;
    }
    const QRegularExpressionMatch timing = line.size() <= 4096
        ? sceneTimingPattern().match(trimmed) : QRegularExpressionMatch();
    if (timing.hasMatch()) {
        overlayLines.append(QStringLiteral("Scene: %1 FPS, max %2 ms, >33 %3, >50 %4")
                            .arg(timing.captured(1), timing.captured(2),
                                 timing.captured(3), timing.captured(4)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch scenePool = line.size() <= 4096
        ? scenePoolPattern().match(trimmed) : QRegularExpressionMatch();
    if (scenePool.hasMatch()) {
        overlayLines.append(QStringLiteral("Scene pool/5s: reused %1, rectangle geometry %2")
                            .arg(scenePool.captured(1), scenePool.captured(2)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch sceneWire = line.size() <= 4096
        ? sceneWirePattern().match(trimmed) : QRegularExpressionMatch();
    if (sceneWire.hasMatch()) {
        const double frames = qMax(1.0, sceneWire.captured(1).toDouble());
        overlayLines.append(QStringLiteral("Wire/frame: %1 KB (max %2 KB); bitmaps sent %3, reused %4; decode %5 ms (max %6), failed %7")
                            .arg(sceneWire.captured(3).toDouble() / frames / 1024, 0, 'f', 1)
                            .arg(sceneWire.captured(4).toDouble() / 1024, 0, 'f', 0)
                            .arg(sceneWire.captured(5).toDouble() / frames, 0, 'f', 2)
                            .arg(sceneWire.captured(7).toDouble() / frames, 0, 'f', 2)
                            .arg(sceneWire.captured(10).toDouble() / frames / 1000, 0, 'f', 2)
                            .arg(sceneWire.captured(11).toDouble() / 1000, 0, 'f', 2)
                            .arg(sceneWire.captured(2)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch sceneGpu = line.size() <= 4096
        ? sceneGpuPattern().match(trimmed) : QRegularExpressionMatch();
    if (sceneGpu.hasMatch()) {
        const double frames = sceneGpu.captured(1).toDouble();
        const bool available = frames > 0 && sceneGpu.captured(2).toDouble() == frames;
        const double transports = sceneGpu.captured(9).toDouble();
        QString render = available
            ? QStringLiteral("draws %1 max %2, upload %3 B")
                .arg(sceneGpu.captured(3).toDouble() / frames, 0, 'f', 1)
                .arg(sceneGpu.captured(4))
                .arg(sceneGpu.captured(7).toDouble() / frames, 0, 'f', 0)
            : QStringLiteral("GL counters unavailable");
        if (available && sceneGpu.captured(14).toDouble() > 0)
            render += QStringLiteral(" (partial: %1 unknown)").arg(sceneGpu.captured(14));
        const QString transport = transports > 0
            ? QStringLiteral("EGL %1 ms max %2, failed %3")
                .arg(sceneGpu.captured(11).toDouble() / transports / 1000, 0, 'f', 2)
                .arg(sceneGpu.captured(12).toDouble() / 1000, 0, 'f', 2)
                .arg(sceneGpu.captured(10))
            : QStringLiteral("EGL no captures");
        overlayLines.append(QStringLiteral("GPU/frame: %1; %2").arg(render, transport));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch sceneIds = line.size() <= 4096
        ? sceneSegmentIdsPattern().match(trimmed) : QRegularExpressionMatch();
    if (sceneIds.hasMatch()) {
        overlayLines.append(QStringLiteral(
            "Segment IDs/5s: created prev-present %1 absent %2; removed next-present %3 absent %4")
            .arg(sceneIds.captured(1), sceneIds.captured(2),
                 sceneIds.captured(3), sceneIds.captured(4)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    static const QRegularExpression sceneNodes(QStringLiteral(
        "\\ANative scene nodes: created=([0-9]{1,20}) removed=([0-9]{1,20}) hidden=([0-9]{1,20})"
        "(?: empty=([0-9]{1,20}) new_empty=([0-9]{1,20}) empty_swaps=([0-9]{1,20})/([0-9]{1,20})"
        " cache_miss=([0-9]{1,20})/([0-9]{1,20})/([0-9]{1,20}))?\\z"));
    const QRegularExpressionMatch nodes = sceneNodes.match(trimmed);
    if (line.size() <= 4096 && nodes.hasMatch()) {
        QString summary = QStringLiteral("Scene nodes/5s: +%1 -%2 hidden %3")
            .arg(nodes.captured(1), nodes.captured(2), nodes.captured(3));
        if (!nodes.captured(4).isEmpty()) {
            summary += QStringLiteral(" empty %1 new %2 swaps %3/%4 miss %5/%6/%7")
                .arg(nodes.captured(4), nodes.captured(5), nodes.captured(6), nodes.captured(7),
                     nodes.captured(8), nodes.captured(9), nodes.captured(10));
        }
        overlayLines.append(summary);
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    static const QRegularExpression sceneText(QStringLiteral(
        "\\ANative scene text: repositioned=([0-9]{1,20}) image_updates=([0-9]{1,20})\\z"));
    const QRegularExpressionMatch text = sceneText.match(trimmed);
    if (line.size() <= 4096 && text.hasMatch()) {
        overlayLines.append(QStringLiteral("Scene text/5s: moved %1, image updates %2")
                            .arg(text.captured(1), text.captured(2)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    static const QRegularExpression sceneFrames(QStringLiteral(
        "\\ANative scene frames: published=([0-9]{1,20})(?: empty=([0-9]{1,20}))?"
        " min=([0-9]{1,10}) max=([0-9]{1,10}) dropped=([0-9]{1,20})\\z"));
    const QRegularExpressionMatch frames = sceneFrames.match(trimmed);
    if (line.size() <= 4096 && frames.hasMatch()) {
        QString summary = QStringLiteral("Scene frames/5s: %1").arg(frames.captured(1));
        if (!frames.captured(2).isEmpty())
            summary += QStringLiteral(", empty %1").arg(frames.captured(2));
        summary += QStringLiteral(", commands %1-%2, lost %3")
                       .arg(frames.captured(3), frames.captured(4), frames.captured(5));
        overlayLines.append(summary);
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    static const QRegularExpression bitmapProfile(QStringLiteral(
        "\\Agfx bitmap performance: stage=(record|draw|native_record|native_draw|fallback) samples=([0-9]{1,20}) succeeded=[0-9]{1,20}"
        " lock_us=([0-9]{1,20}) other_us=([0-9]{1,20}) host_us=([0-9]{1,20}) max_lock_us=([0-9]{1,20})\\z"));
    const QRegularExpressionMatch profile = bitmapProfile.match(trimmed);
    if (line.size() <= 4096 && profile.hasMatch()) {
        overlayLines.append(QStringLiteral("Bitmap %1: samples %2, lock us %3, other %4, host %5, lock max %6")
                            .arg(profile.captured(1), profile.captured(2), profile.captured(3),
                                 profile.captured(4), profile.captured(5), profile.captured(6)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    static const QRegularExpression fenceProfile(QStringLiteral(
        "\\AGPU Canvas performance: (?:[a-z_]+=[0-9]{1,20} ){33}"
        "fence_waits=([0-9]{1,20}) fence_samples=([0-9]{1,20})"
        " fence_us=([0-9]{1,20}) fence_max_us=([0-9]{1,20})"
        "(?: fence_gpu_orders=([0-9]{1,20}))?\\z"));
    const QRegularExpressionMatch fence = fenceProfile.match(trimmed);
    if (line.size() <= 4096 && fence.hasMatch()) {
        QString summary = QStringLiteral("Bitmap GPU fence: waits %1, samples %2, us %3, max %4")
            .arg(fence.captured(1), fence.captured(2), fence.captured(3), fence.captured(4));
        if (!fence.captured(5).isEmpty())
            summary += QStringLiteral("; GPU queued %1").arg(fence.captured(5));
        overlayLines.append(summary);
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch copy = line.size() <= 4096
        ? directCopyProfilePattern().match(trimmed) : QRegularExpressionMatch();
    if (copy.hasMatch()) {
        overlayLines.append(QStringLiteral("GPU copy samples %1: prep %2, setup %3, draw %4, restore %5, sync %6 us")
                            .arg(copy.captured(1), copy.captured(2), copy.captured(3),
                                 copy.captured(4), copy.captured(5), copy.captured(6)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch restore = line.size() <= 4096
        ? directCopyRestorePattern().match(trimmed) : QRegularExpressionMatch();
    if (restore.hasMatch()) {
        overlayLines.append(QStringLiteral("GPU restore samples %1: vertex %2, bindings %3, raster %4, enables %5, framebuffer %6 us")
                            .arg(restore.captured(1), restore.captured(2), restore.captured(3),
                                 restore.captured(4), restore.captured(5), restore.captured(6)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch targets = line.size() <= 4096
        ? directCopyTargetsPattern().match(trimmed) : QRegularExpressionMatch();
    if (targets.hasMatch()) {
        overlayLines.append(QStringLiteral("GPU copy targets %1: consecutive %2, bound %3, default %4")
                            .arg(targets.captured(1), targets.captured(2),
                                 targets.captured(3), targets.captured(4)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch bitmap = line.size() <= 4096
        ? videoBitmapPattern().match(line) : QRegularExpressionMatch();
    if (bitmap.hasMatch()) {
        overlayLines.append(QStringLiteral("Video bitmap: frames %1, GPU %2, CPU %3, other %4")
                            .arg(bitmap.captured(1), bitmap.captured(2),
                                 bitmap.captured(3), bitmap.captured(4)));
        overlayLines.append(QStringLiteral("Video bitmap: >10ms %1, max us %2")
                            .arg(bitmap.captured(5), bitmap.captured(6)));
        overlayLines.append(QStringLiteral("GPU bitmap sum us: prep %1, setup %2, draw %3, end %4, fence %5, cleanup %6")
                            .arg(bitmap.captured(7), bitmap.captured(8), bitmap.captured(9),
                                 bitmap.captured(10), bitmap.captured(11), bitmap.captured(12)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch gpu = line.size() <= 4096
        ? videoGpuPattern().match(line) : QRegularExpressionMatch();
    if (gpu.hasMatch()) {
        overlayLines.append(QStringLiteral("Video NV12: GPU %1, CPU fallback %2")
                            .arg(gpu.captured(1), gpu.captured(2)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch shortcuts = line.size() <= 4096
        ? shortcutsCountPattern().match(trimmed) : QRegularExpressionMatch();
    if (shortcuts.hasMatch()) {
        overlayLines.append(QStringLiteral("SHORTCUTS %1=%2")
                            .arg(shortcuts.captured(1), shortcuts.captured(2)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch mpp = mppPerformancePattern().match(trimmed);
    if (mpp.hasMatch()) {
        overlayLines.append(QStringLiteral("MPP max us: push %1, get %2, copy %3")
                            .arg(mpp.captured(1), mpp.captured(2), mpp.captured(3)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch nv12 = line.size() <= 4096
        ? nv12PerformancePattern().match(trimmed) : QRegularExpressionMatch();
    const QRegularExpressionMatch post = line.size() <= 4096
        ? videoPostPattern().match(trimmed) : QRegularExpressionMatch();
    if (nv12.hasMatch() || post.hasMatch()) {
        overlayLines.append(nv12.hasMatch()
            ? QStringLiteral("NV12 max us: %1").arg(nv12.captured(1))
            : QStringLiteral("Video %1 post max us: %2").arg(post.captured(1), post.captured(2)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QRegularExpressionMatch stages = line.size() <= 4096
        ? videoStagesPattern().match(trimmed) : QRegularExpressionMatch();
    if (stages.hasMatch()) {
        overlayLines.append(QStringLiteral("Video max us: lock %1, clear %2, draw %3, post %4")
                            .arg(stages.captured(1), stages.captured(2),
                                 stages.captured(3), stages.captured(4)));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    const QString slow = line.size() <= 4096 ? slowMetricSummary(trimmed) : QString();
    if (!slow.isEmpty()) {
        overlayLines.append(slow);
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
    static const QVector<QRegularExpression> patterns = []() {
        QVector<QRegularExpression> result;
        for (const OverlayRule &rule : overlayRules)
            result.append(QRegularExpression(QString::fromLatin1(rule.pattern),
                                             QRegularExpression::CaseInsensitiveOption));
        return result;
    }();
    for (int i = 0; i < patterns.size(); ++i) {
        if (!patterns.at(i).match(trimmed).hasMatch()) continue;
        overlayLines.append(QString::fromLatin1(overlayRules[i].display));
        while (overlayLines.size() > 6) overlayLines.removeFirst();
        return;
    }
}

QStringList appendOverlay(const QString &source, const QString &message)
{
    QStringList metrics;
    const bool stream = source.endsWith(QLatin1String("stdout")) ||
                        source.endsWith(QLatin1String("stderr"));
    QString text = stream ? overlayFragments.take(source) + message : message;
    const QStringList lines = text.split(QLatin1Char('\n'));
    const int complete = stream && !text.endsWith(QLatin1Char('\n')) ? lines.size() - 1 : lines.size();
    for (int i = 0; i < complete; ++i) {
        appendOverlayLine(lines.at(i));
        if (stream && lines.at(i).size() <= 4096) {
            const QString line = lines.at(i).trimmed();
            if (videoBitmapPattern().match(lines.at(i)).hasMatch() ||
                videoGpuPattern().match(lines.at(i)).hasMatch() ||
                directCopyProfilePattern().match(line).hasMatch() ||
                directCopyRestorePattern().match(line).hasMatch() ||
                directCopyTargetsPattern().match(line).hasMatch() ||
                nv12PerformancePattern().match(line).hasMatch() ||
                videoPostPattern().match(line).hasMatch() ||
                videoStagesPattern().match(line).hasMatch() ||
                shortcutsCountPattern().match(line).hasMatch() ||
                sceneSegmentIdsPattern().match(line).hasMatch() ||
                scenePoolPattern().match(line).hasMatch() ||
                sceneWirePattern().match(line).hasMatch() ||
                backCapturePattern().match(line).hasMatch() ||
                sceneGpuPattern().match(line).hasMatch() ||
                sceneTimingPattern().match(line).hasMatch() ||
                webViewFramesPattern().match(line).hasMatch() ||
                slowFramePattern().match(line).hasMatch() ||
                slowFrameSchedPattern().match(line).hasMatch() ||
                frameBudgetPattern().match(line).hasMatch() ||
                gfxFrameProbePattern().match(line).hasMatch() ||
                gfxFrameRenderPattern().match(line).hasMatch() ||
                gcBarrierPattern().match(line).hasMatch() ||
                gcIntervalPattern().match(line).hasMatch() ||
                gcBreakdownPattern().match(line).hasMatch() ||
                NativeSceneUnsupported::summaryPattern().match(line).hasMatch() ||
                !slowMetricSummary(line).isEmpty())
                metrics.append(line);
        }
    }
    if (complete < lines.size()) {
        if (!overlayFragments.contains(source) && overlayFragments.size() >= 32)
            overlayFragments.erase(overlayFragments.begin());
        overlayFragments.insert(source, lines.last().size() <= 4096
                                ? lines.last() : QString(4097, QLatin1Char('!')));
    }
    return metrics;
}
std::atomic<bool> memoryDetailedEnabled(false);
std::atomic<bool> memoryDetailedPaused(false);
bool initialized = false;
struct RemoteHistory {
    QString safe;
    QString detailed;
};
QMap<QString, RemoteHistory> remoteHistory;
quint64 rejectedRemoteEvents = 0;
const int MaxRemoteClients = 32;
const int MaxRemoteSafe = 128 * 1024;
const int MaxRemoteDetailed = 10000000;
const int MaxContext = 131072;
const int MaxJournalBytes = 4 * 1024 * 1024;
const int MaxJournalEntry = 10000000;
const int MaxDetailedBytes = 20000000;
const int MaxReportBytes = 10000000;
const char ExportDirectoryName[] = "AndroidCompatibilityLayer-Error-Logs";
const char SharedStandaloneDirectoryName[] = "AndroidCompatibilityLayer-Standalone-Logs";
const char JournalTruncated[] = "[Earlier shared history was truncated.]\n";
const char DetailedTruncated[] = "[Earlier detailed output was truncated.]\n";
const int MaxStandaloneSnapshots = 32;
const int MaxStandaloneSnapshotBytes = 64 * 1024 * 1024;
const int MaxStandaloneSnapshotEvents = 500000;
const int StandaloneStartupEvents = 32;
const int MaxStandalonePendingBytes = MaxReportBytes;
const int MaxStandaloneMessageChars = MaxReportBytes;
const int MaxStandaloneExportCursors = 512;
const int MaxSnapshotBytes = 96 * 1024 * 1024;
const quint32 SnapshotMagic = 0x41434c4c;
const quint32 SnapshotVersion = 2;
QString storagePath;
QString storageError;
quint64 storageRevision = 0;
quint64 storedRevision = 0;
std::atomic<bool> storageBusy(false);
struct StorageWorker {
    std::thread thread;
    ~StorageWorker() { if (thread.joinable()) thread.join(); }
} storageWorker;
StorageWorker standaloneFileWorker;
std::atomic<bool> standaloneFileBusy(false);
StorageWorker standaloneSnapshotWorker;
std::atomic<bool> standaloneSnapshotBusy(false);
QString standaloneFilePath;
QString standaloneFileError;
struct Snapshot {
    QString history;
    QString detailed;
    bool detailedEnabled;
    QMap<QString, RemoteHistory> remote;
    QMap<QString, quint64> standaloneExported;
    quint64 rejected;
    quint64 revision;
};
struct StandaloneEvent {
    quint64 sequence;
    QString time;
    QString source;
    QString message;
    bool error;
};
struct StandaloneSnapshot {
    QString fileName;
    QString instance;
    QString applicationId;
    QVector<StandaloneEvent> events;
    quint64 dropped = 0;
    int lockFd = -1;
    dev_t device = 0;
    ino_t inode = 0;
};
struct StandaloneWriter {
    bool active = false;
    QString directory;
    QString instance;
    QString applicationId;
    QString error;
    QByteArray captureGeneration;
    QVector<StandaloneEvent> pending;
    int pendingBytes = 0;
    quint64 nextSequence = 0;
    quint64 dropped = 0;
    QString lastErrorSource;
    QString lastErrorSafeSource;
    QString lastErrorMessage;
    QString lastRepeatTime;
    quint64 repeats = 0;
};
StandaloneWriter standaloneWriter;
QString sharedStandaloneDirectory;
QString sharedStandaloneError;
bool manageStandaloneCaptureState = false;
bool standaloneSnapshotMode = false;
QMap<QString, quint64> exportedStandaloneSequences;
int coreSender = -1;
int coreReceiver = -1;
static_assert(ATOMIC_INT_LOCK_FREE == 2, "Core log atomics must be lock-free");
std::atomic<unsigned int> coreDropped(0);
std::atomic<unsigned int> coreIncomplete(0);
const size_t MaxCoreQueueBytes = 10000000;
struct CorePacket {
    quint32 id;
    quint32 offset;
    quint32 total;
    int level;
    quint32 abort;
};
struct CoreMessage {
    int level;
    QByteArray text;
};
struct CoreChannel {
    int wakeSender = -1;
    int wakeReceiver = -1;
    std::mutex mutex;
    std::deque<CoreMessage> pending;
    size_t bytes = 0;
    std::atomic<bool> stop{false};
    std::atomic<unsigned int> nextId{0};
    std::thread worker;
    ~CoreChannel()
    {
        stop.store(true, std::memory_order_relaxed);
        if (worker.joinable()) worker.join();
        if (wakeSender >= 0) ::close(wakeSender);
        if (wakeReceiver >= 0) ::close(wakeReceiver);
        if (coreSender >= 0) ::close(coreSender);
        if (coreReceiver >= 0) ::close(coreReceiver);
    }
} coreChannel;
void finishCoreChannel();
bool exitReportConnected = false;
thread_local bool recording = false;
struct RecordingGuard {
    RecordingGuard() { recording = true; }
    ~RecordingGuard() { recording = false; }
};

QString reportHeader()
{
    const QString product = QSysInfo::productType().toLower();
    const QString system = product.contains(QLatin1String("aurora")) ? QStringLiteral("Aurora")
        : product.contains(QLatin1String("sailfish")) ? QStringLiteral("Sailfish")
        : QSysInfo::kernelType() == QLatin1String("linux") ? QStringLiteral("Linux")
        : QStringLiteral("other");
    const QString version = QSysInfo::productVersion();
    const QRegularExpression versionPattern(QStringLiteral("\\A[0-9]+(?:\\.[0-9]+){0,4}\\z"));
    const QString architecture = packageBuildArchitecture();
    return QStringLiteral("Report format: 2\nBuild: %1 %2\n"
                          "System: %3\nPackage architecture (build): %4\nQt: %5\nTime: %6 UTC\n\n")
        .arg(QString::fromLatin1(__DATE__)).arg(QString::fromLatin1(__TIME__))
        .arg(versionPattern.match(version).hasMatch() ? system + QLatin1Char(' ') + version : system)
        .arg(architecture.isEmpty() ? QStringLiteral("unknown") : architecture)
        .arg(QString::fromLatin1(qVersion())).arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
}

QString safeEvent(const QString &source, const QString &message, bool error)
{
    const QString mpp = message.trimmed();
    if (mppPerformancePattern().match(mpp).hasMatch()) return mpp;
    if ((message.size() <= 4096 && (videoBitmapPattern().match(message).hasMatch() ||
                                     videoGpuPattern().match(message).hasMatch() ||
                                     directCopyProfilePattern().match(message).hasMatch() ||
                                     directCopyRestorePattern().match(message).hasMatch() ||
                                     directCopyTargetsPattern().match(message).hasMatch())) ||
        nv12PerformancePattern().match(mpp).hasMatch() ||
        videoPostPattern().match(mpp).hasMatch() ||
        videoStagesPattern().match(mpp).hasMatch() ||
        (message.size() <= 4096 && NativeSceneUnsupported::summaryPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && sceneSegmentIdsPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && scenePoolPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && sceneWirePattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && backCapturePattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && sceneGpuPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && sceneTimingPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && webViewFramesPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && slowFramePattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && slowFrameSchedPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && frameBudgetPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && gfxFrameProbePattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && gfxFrameRenderPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && gcBarrierPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && gcIntervalPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && gcBreakdownPattern().match(mpp).hasMatch()) ||
        (message.size() <= 4096 && shortcutsCountPattern().match(mpp).hasMatch()) ||
        !slowMetricSummary(mpp).isEmpty()) {
        const bool stream = source.endsWith(QLatin1String("stdout")) ||
                            source.endsWith(QLatin1String("stderr"));
        if (!stream) return mpp;
        return QString();
    }
    static const QRegularExpression permitted(QStringLiteral(
        "^(?:APK path validation: rejected reason=(?:malformed-url|missing-scheme|content-uri|web-url|"
        "unsupported-scheme|file-url-has-host|file-url-has-query-or-fragment|not-local-file-url|nul-character|"
        "not-absolute|network-path|unclean-path|root-directory|unsupported-extension)"
        "|APK request: source=(?:runtime-open-uri|activation|direct) count=[0-9]{1,6}"
        "|APK request: source=runtime-open-uri rejected=missing-uri"
        "|APK request: rejected=argument-count-or-length"
        "|APK import: source=(?:external|manager)"
        "|APK import: format=(?:single|bundle)"
        "|APK library import: stage=(?:open|copy|inspect|install)"
        "|APK library import: result=(?:success|failed)"
        "|APK update: stage=(?:building-rpm|staging|waiting-rpm|published|timeout)"
        "|Standalone RPM: requested"
        "|Standalone RPM: preflight failed"
        "|Standalone RPM: builder finished exit=-?[0-9]{1,10} normal=[01] timed-out=[01]"
        "|Standalone RPM: pid=[0-9]{1,20} request=[0-9]{1,20} event=(?:"
        "accepted|ignored-busy|preflight-failed|failed-to-start|timeout|stage-(?:inspect|build|sign|save)"
        "|started worker=[0-9]{1,20}|finished exit=-?[0-9]{1,10} normal=[01] timed-out=[01])"
        "|Experimental GPU Canvas active; Android 2D draws into a shared GLES texture"
        "|Native scene path: QSG geometry command queued"
        "|Experimental GPU Canvas unavailable; using the CPU Canvas fallback"
        "|Experimental GPU Canvas presentation failed; using the CPU frame fallback"
        "|GPU Canvas (?:readback|upload) failed \\(OpenGL error 0x[0-9a-fA-F]{1,8}\\)"
        "|gfx bitmap performance: stage=(?:record|draw|native_record|native_draw|fallback) samples=[0-9]{1,20} succeeded=[0-9]{1,20}"
        " lock_us=[0-9]{1,20} other_us=[0-9]{1,20} host_us=[0-9]{1,20} max_lock_us=[0-9]{1,20}"
        "|GPU Canvas performance: interval_ms=[0-9]{1,20} frames=[0-9]{1,20} failed=[0-9]{1,20} samples=[0-9]{1,20}"
        " producer_us=[0-9]{1,20} producer_max_us=[0-9]{1,20} qt_wait_us=[0-9]{1,20}"
        " qt_wait_max_us=[0-9]{1,20} readbacks=[0-9]{1,20} readback_samples=[0-9]{1,20}"
        " readback_us=[0-9]{1,20} readback_max_us=[0-9]{1,20}"
        "(?: readback_flush=[0-9]{1,20} readback_filter=[0-9]{1,20} readback_self=[0-9]{1,20}"
        " readback_gl_us=[0-9]{1,20} readback_convert_us=[0-9]{1,20}"
        "(?: readback_present=[0-9]{1,20}"
        "(?: pixel_submit_samples=[0-9]{1,20} pixel_submit_us=[0-9]{1,20} pixel_submit_max_us=[0-9]{1,20}"
        "(?: filter_fallback_mode=[0-9]{1,20} filter_fallback_blend=[0-9]{1,20}"
        " filter_fallback_self=[0-9]{1,20} filter_fallback_gles=[0-9]{1,20}"
        " filter_fallback_invalid=[0-9]{1,20} filter_draw_errors=[0-9]{1,20})?"
        "(?: readback_cache_flush=[0-9]{1,20} readback_cache_filter=[0-9]{1,20}"
        " readback_cache_self=[0-9]{1,20} readback_cache_present=[0-9]{1,20}"
        "(?: canvas_copies_gpu=[0-9]{1,20}(?: canvas_copies_direct=[0-9]{1,20}"
        "(?: fence_waits=[0-9]{1,20} fence_samples=[0-9]{1,20} fence_us=[0-9]{1,20} fence_max_us=[0-9]{1,20}"
        "(?: fence_gpu_orders=[0-9]{1,20})?)?)?)?)?)?)?)?"
        "|GPU Canvas fallback \\(details omitted\\)"
        "|Preview process: pid=[0-9]{1,20} (?:started|result=(?:completed|nonzero|crashed|stopped))"
        "|Preview process: result=failed-to-start"
        "|Android log channel: [0-9]{1,20} events dropped"
        "|Log transport: [0-9]{1,20} early events unavailable while detailed state was unknown"
        "|Remote log collector unavailable"
        "|Application exited normally\\.|Runtime application initialized\\."
        "|Android runtime error \\(details omitted\\)|Standalone RPM error \\(details omitted\\)"
        "|Qt warning or error \\(details omitted\\)|Error \\(details omitted\\)"
        "|Android runtime error: (?:NullPointerException|ClassNotFoundException|NoClassDefFoundError|"
        "NoSuchMethodError|UnsatisfiedLinkError|SecurityException|IllegalArgumentException|"
        "IllegalStateException|OutOfMemoryError))\\z"));
    if (permitted.match(message).hasMatch()) return message;
    if (source == QLatin1String("Qt") &&
        message.startsWith(QLatin1String("Experimental GPU Canvas falling back to CPU:")))
        return QStringLiteral("GPU Canvas fallback (details omitted)");
    if (!error) return QString();
    if (source == QLatin1String("Android")) {
        static const char *exceptions[] = {
            "NullPointerException", "ClassNotFoundException", "NoClassDefFoundError",
            "NoSuchMethodError", "UnsatisfiedLinkError", "SecurityException",
            "IllegalArgumentException", "IllegalStateException", "OutOfMemoryError"
        };
        for (const char *name : exceptions)
            if (message.contains(QLatin1String(name)))
                return QStringLiteral("Android runtime error: %1").arg(QLatin1String(name));
        return QStringLiteral("Android runtime error (details omitted)");
    }
    if (source == QLatin1String("RPM")) return QStringLiteral("Standalone RPM error (details omitted)");
    if (source == QLatin1String("Qt")) return QStringLiteral("Qt warning or error (details omitted)");
    return QStringLiteral("Error (details omitted)");
}

void appendBounded(QString *buffer, const QString &entry, int maxChars, const char *marker)
{
    *buffer += entry;
    if (buffer->size() <= maxChars) return;
    const int cut = buffer->indexOf(QLatin1Char('\n'), buffer->size() - maxChars / 2);
    *buffer = QString::fromLatin1(marker) + buffer->mid(cut < 0 ? buffer->size() : cut + 1);
}

bool validStandaloneApplicationId(const QString &applicationId)
{
    static const QRegularExpression pattern(
        QStringLiteral("\\Aru\\.androidcompatibilitylayer\\.Android[0-9a-f]{24}\\z"));
    return pattern.match(applicationId).hasMatch();
}

QString newStandaloneInstanceId()
{
    QString instance = QUuid::createUuid().toString();
    instance.remove(QLatin1Char('{'));
    instance.remove(QLatin1Char('}'));
    instance.remove(QLatin1Char('-'));
    return instance;
}

bool validStandaloneFileName(const QString &fileName, QString *instance)
{
    static const QRegularExpression pattern(QStringLiteral("\\Astandalone-([0-9a-f]{32})\\.log\\z"));
    const QRegularExpressionMatch match = pattern.match(fileName);
    if (!match.hasMatch()) return false;
    if (instance) *instance = match.captured(1);
    return true;
}

bool openStandaloneDirectory(const QString &sharedRoot, bool create, QString *directoryPath,
                            int *directoryFd, QString *error)
{
    if (directoryFd) *directoryFd = -1;
    if (error) error->clear();
    const QFileInfo rootInfo(sharedRoot);
    const QString root = rootInfo.canonicalFilePath();
    if (sharedRoot.isEmpty() || !rootInfo.isDir() || root.isEmpty()) {
        if (error) *error = QStringLiteral("Organization files directory is unavailable.");
        return false;
    }
    const QString target = QDir(root).filePath(QLatin1String(SharedStandaloneDirectoryName));
    const QByteArray nativeTarget = QFile::encodeName(target);
    if (create && ::mkdir(nativeTarget.constData(), 0775) < 0 && errno != EEXIST) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    struct stat status;
    if (::lstat(nativeTarget.constData(), &status) < 0 || !S_ISDIR(status.st_mode)) {
        if (error) *error = QStringLiteral("Standalone snapshot directory is not a regular directory.");
        return false;
    }
    const QFileInfo targetInfo(target);
    if (targetInfo.canonicalFilePath() != QDir::cleanPath(target)) {
        if (error) *error = QStringLiteral("Standalone snapshot directory is not stable.");
        return false;
    }
    const int fd = ::open(nativeTarget.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    if (directoryPath) *directoryPath = target;
    if (directoryFd) *directoryFd = fd;
    else ::close(fd);
    return true;
}

bool standaloneSnapshotNames(int directoryFd, QVector<QString> *names, QString *error)
{
    names->clear();
    if (error) error->clear();
    const int duplicate = ::openat(directoryFd, ".", O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (duplicate < 0) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    DIR *directory = ::fdopendir(duplicate);
    if (!directory) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        ::close(duplicate);
        return false;
    }
    errno = 0;
    while (dirent *entry = ::readdir(directory)) {
        const QString name = QFile::decodeName(entry->d_name);
        if (validStandaloneFileName(name, nullptr)) names->append(name);
        errno = 0;
    }
    const int readError = errno;
    ::closedir(directory);
    if (readError) {
        names->clear();
        if (error) *error = QString::fromLocal8Bit(std::strerror(readError));
        return false;
    }
    std::sort(names->begin(), names->end());
    return true;
}

StandaloneEvent dropStandaloneEvent(QVector<StandaloneEvent> *events)
{
    // Keep an initial startup window and prefer discarding non-errors thereafter.
    const int firstCandidate = events->size() > StandaloneStartupEvents ? StandaloneStartupEvents : 0;
    int index = firstCandidate;
    while (index < events->size() && events->at(index).error) ++index;
    return events->takeAt(index < events->size() ? index : firstCandidate);
}

QString safeSnapshotText(QString text);

QString standaloneEventText(const StandaloneEvent &event)
{
    return QStringLiteral("[%1 UTC] [%2]%3 %4\n")
        .arg(event.time, safeSnapshotText(event.source),
             event.error ? QStringLiteral(" error") : QString(),
             safeSnapshotText(event.message));
}

int standalonePendingEventBytes(const StandaloneEvent &event)
{
    return standaloneEventText(event).toUtf8().size();
}

void appendStandalonePending(const QString &time, const QString &source,
                             const QString &message, bool error)
{
    StandaloneEvent event{++standaloneWriter.nextSequence, time, source, message, error};
    standaloneWriter.pending.append(event);
    standaloneWriter.pendingBytes += standalonePendingEventBytes(event);
    while (!standaloneWriter.pending.isEmpty() &&
           (standaloneWriter.pendingBytes > MaxStandalonePendingBytes ||
            standaloneWriter.pending.size() > MaxStandaloneSnapshotEvents)) {
        const StandaloneEvent removed = dropStandaloneEvent(&standaloneWriter.pending);
        standaloneWriter.pendingBytes -= standalonePendingEventBytes(removed);
        if (standaloneWriter.dropped != std::numeric_limits<quint64>::max())
            ++standaloneWriter.dropped;
    }
}

void appendStandaloneRepeatSummary()
{
    if (!standaloneWriter.repeats) return;
    const QString prefix = QStringLiteral("[Repeated %1 additional times; last %2 UTC] ")
        .arg(standaloneWriter.repeats).arg(standaloneWriter.lastRepeatTime);
    const QString message = prefix + standaloneWriter.lastErrorMessage.left(
        MaxStandaloneMessageChars - prefix.size());
    appendStandalonePending(standaloneWriter.lastRepeatTime, standaloneWriter.lastErrorSafeSource,
                            message, true);
    standaloneWriter.repeats = 0;
}

int lockStandaloneSnapshot(int directoryFd, const QString &fileName, QString *error)
{
    if (error) error->clear();
    QString instance;
    if (!validStandaloneFileName(fileName, &instance)) {
        if (error) *error = QStringLiteral("Invalid standalone snapshot name.");
        return -1;
    }
    const QByteArray lockName = QFile::encodeName(QStringLiteral("standalone-%1.lock").arg(instance));
    const int fd = ::openat(directoryFd, lockName.constData(),
                            O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return -1;
    }
    struct stat status;
    if (::fstat(fd, &status) < 0 || !S_ISREG(status.st_mode) || status.st_nlink != 1) {
        if (error) *error = QStringLiteral("Standalone snapshot lock is not a regular file.");
        ::close(fd);
        return -1;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) < 0) {
        const int lockError = errno;
        ::close(fd);
        if (lockError == EWOULDBLOCK || lockError == EAGAIN) return -2;
        if (error) *error = QString::fromLocal8Bit(std::strerror(lockError));
        return -1;
    }
    return fd;
}

bool readStandaloneFile(int directoryFd, const QString &fileName, QByteArray *contents,
                        bool *exists, QString *error, struct stat *fileStatus = nullptr)
{
    if (contents) contents->clear();
    if (exists) *exists = false;
    if (error) error->clear();
    if (!validStandaloneFileName(fileName, nullptr)) {
        if (error) *error = QStringLiteral("Invalid standalone snapshot name.");
        return false;
    }
    const QByteArray nativeName = QFile::encodeName(fileName);
    const int fd = ::openat(directoryFd, nativeName.constData(), O_RDONLY | O_NOFOLLOW |
                            O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        if (errno == ENOENT) return true;
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    struct stat status;
    if (::fstat(fd, &status) < 0 || !S_ISREG(status.st_mode) || status.st_nlink != 1 ||
        status.st_size < 0 || status.st_size > MaxStandaloneSnapshotBytes) {
        ::close(fd);
        if (error) *error = QStringLiteral("Standalone snapshot is not a bounded ordinary file.");
        return false;
    }
    QByteArray bytes;
    bytes.resize(int(status.st_size));
    int offset = 0;
    while (offset < bytes.size()) {
        const ssize_t count = ::read(fd, bytes.data() + offset, size_t(bytes.size() - offset));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            const int readError = errno;
            ::close(fd);
            if (error) *error = count == 0 ? QStringLiteral("Standalone snapshot changed while reading.")
                                           : QString::fromLocal8Bit(std::strerror(readError));
            return false;
        }
        offset += int(count);
    }
    char extra;
    const ssize_t extraCount = ::read(fd, &extra, 1);
    const int extraError = errno;
    ::close(fd);
    if (extraCount != 0) {
        if (error) *error = extraCount > 0 ? QStringLiteral("Standalone snapshot exceeded its size limit.")
                                           : QString::fromLocal8Bit(std::strerror(extraError));
        return false;
    }
    if (contents) *contents = bytes;
    if (exists) *exists = true;
    if (fileStatus) *fileStatus = status;
    return true;
}

bool writeStandaloneFile(int directoryFd, const QString &fileName, const QByteArray &contents,
                         QString *error)
{
    if (error) error->clear();
    QString instance;
    if (!validStandaloneFileName(fileName, &instance) || contents.size() > MaxStandaloneSnapshotBytes) {
        if (error) *error = QStringLiteral("Standalone snapshot exceeds its safe limits.");
        return false;
    }
    const QString temporaryName = QStringLiteral(".standalone-%1-%2.pending")
        .arg(instance, newStandaloneInstanceId());
    const QByteArray nativeTemporary = QFile::encodeName(temporaryName);
    const int fd = ::openat(directoryFd, nativeTemporary.constData(),
                            O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    bool ok = true;
    int offset = 0;
    while (offset < contents.size()) {
        const ssize_t count = ::write(fd, contents.constData() + offset,
                                      size_t(contents.size() - offset));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            ok = false;
            if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
            break;
        }
        offset += int(count);
    }
    const int closeResult = ::close(fd);
    if (ok && closeResult < 0) {
        ok = false;
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
    }
    const QByteArray nativeName = QFile::encodeName(fileName);
    if (ok && ::renameat(directoryFd, nativeTemporary.constData(), directoryFd, nativeName.constData()) < 0) {
        ok = false;
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
    }
    if (!ok) ::unlinkat(directoryFd, nativeTemporary.constData(), 0);
    return ok;
}

bool removeStandaloneFile(int directoryFd, const QString &fileName, QString *error,
                          const StandaloneSnapshot *expected = nullptr)
{
    if (error) error->clear();
    if (!validStandaloneFileName(fileName, nullptr)) {
        if (error) *error = QStringLiteral("Invalid standalone snapshot name.");
        return false;
    }
    const QByteArray nativeName = QFile::encodeName(fileName);
    struct stat status;
    if (::fstatat(directoryFd, nativeName.constData(), &status, AT_SYMLINK_NOFOLLOW) < 0) {
        if (errno == ENOENT) return true;
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    if (!S_ISREG(status.st_mode) || status.st_nlink != 1) {
        if (error) *error = QStringLiteral("Standalone snapshot is not an ordinary file.");
        return false;
    }
    if (expected && (quint64(status.st_dev) != quint64(expected->device) ||
                     quint64(status.st_ino) != quint64(expected->inode))) {
        if (error) *error = QStringLiteral("Standalone snapshot was replaced during export.");
        return false;
    }
    if (::unlinkat(directoryFd, nativeName.constData(), 0) < 0 && errno != ENOENT) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    return true;
}

QByteArray escapeStandaloneField(const QString &text)
{
    QByteArray bytes = text.toUtf8();
    QByteArray escaped;
    escaped.reserve(bytes.size());
    for (const char character : bytes) {
        if (character == '\\') escaped += "\\\\";
        else if (character == '\n') escaped += "\\n";
        else if (character == '\r') escaped += "\\r";
        else if (character == '\t') escaped += "\\t";
        else escaped += character;
    }
    return escaped;
}

QString unescapeStandaloneField(const QByteArray &bytes)
{
    QByteArray plain;
    plain.reserve(bytes.size());
    for (int i = 0; i < bytes.size(); ++i) {
        const char character = bytes.at(i);
        if (character != '\\' || i + 1 >= bytes.size()) {
            plain += character;
            continue;
        }
        const char next = bytes.at(++i);
        plain += next == 'n' ? '\n' : next == 'r' ? '\r' : next == 't' ? '\t' : next;
    }
    return QString::fromUtf8(plain);
}

// Append-only standalone log: one header line, then one line per event ("E") or drop count ("D").
QByteArray standaloneHeaderLine(const QString &instance, const QString &applicationId)
{
    return "ACL-STANDALONE-LOG\t2\t" + instance.toUtf8() + '\t' + applicationId.toUtf8() + '\n';
}

QByteArray standaloneEventLine(const StandaloneEvent &event)
{
    return "E\t" + QByteArray::number(event.sequence) + '\t' + event.time.toUtf8() + '\t' +
           event.source.toUtf8() + '\t' + (event.error ? '1' : '0') + '\t' +
           escapeStandaloneField(event.message) + '\n';
}

QByteArray standaloneDroppedLine(quint64 dropped)
{
    return "D\t" + QByteArray::number(dropped) + '\n';
}

QByteArray serializeStandaloneSnapshot(const StandaloneSnapshot &snapshot)
{
    QByteArray contents = standaloneHeaderLine(snapshot.instance, snapshot.applicationId);
    if (snapshot.dropped) contents += standaloneDroppedLine(snapshot.dropped);
    for (const StandaloneEvent &event : snapshot.events) contents += standaloneEventLine(event);
    return contents;
}

bool parseStandaloneHeader(const QByteArray &line, const QString &expectedInstance, QString *applicationId)
{
    const QList<QByteArray> fields = line.split('\t');
    if (fields.size() != 4 || fields.at(0) != "ACL-STANDALONE-LOG" || fields.at(1) != "2" ||
        QString::fromUtf8(fields.at(2)) != expectedInstance)
        return false;
    *applicationId = QString::fromUtf8(fields.at(3));
    return validStandaloneApplicationId(*applicationId);
}

// Parses complete lines from start; returns the offset after the last complete line.
// An unfinished trailing line is left for the next read.
int parseStandaloneLines(const QByteArray &bytes, int start, quint64 *lastSequence,
                         QVector<StandaloneEvent> *events, quint64 *dropped)
{
    static const QRegularExpression sourcePattern(QStringLiteral("\\A[A-Za-z0-9_. -]{1,128}\\z"));
    int offset = start;
    while (offset < bytes.size()) {
        const int end = bytes.indexOf('\n', offset);
        if (end < 0) break;
        const QByteArray line = bytes.mid(offset, end - offset);
        offset = end + 1;
        const QList<QByteArray> fields = line.split('\t');
        if (fields.size() == 2 && fields.at(0) == "D") {
            bool ok = false;
            const quint64 count = fields.at(1).toULongLong(&ok);
            if (ok) *dropped += qMin(count, std::numeric_limits<quint64>::max() - *dropped);
            continue;
        }
        bool sequenceOk = false;
        const quint64 sequence = fields.size() == 6 ? fields.at(1).toULongLong(&sequenceOk) : 0;
        const QString time = sequenceOk ? QString::fromUtf8(fields.at(2)) : QString();
        const QString source = sequenceOk ? QString::fromUtf8(fields.at(3)) : QString();
        if (fields.at(0) != "E" || !sequenceOk || sequence <= *lastSequence || time.size() > 40 ||
            !QDateTime::fromString(time, Qt::ISODate).isValid() ||
            !sourcePattern.match(source).hasMatch() || (fields.at(4) != "0" && fields.at(4) != "1")) {
            if (*dropped != std::numeric_limits<quint64>::max()) ++*dropped;
            continue;
        }
        *lastSequence = sequence;
        QString message = unescapeStandaloneField(fields.at(5));
        if (message.size() > MaxStandaloneMessageChars) message.truncate(MaxStandaloneMessageChars);
        events->append(StandaloneEvent{sequence, time, source, message, fields.at(4) == "1"});
        if (events->size() > MaxStandaloneSnapshotEvents) {
            events->removeFirst();
            if (*dropped != std::numeric_limits<quint64>::max()) ++*dropped;
        }
    }
    return offset;
}

bool parseStandaloneSnapshot(const QByteArray &contents, const QString &fileName,
                             StandaloneSnapshot *snapshot, QString *error)
{
    if (error) error->clear();
    QString expectedInstance;
    if (!snapshot || contents.size() > MaxStandaloneSnapshotBytes ||
        !validStandaloneFileName(fileName, &expectedInstance)) {
        if (error) *error = QStringLiteral("Invalid standalone snapshot.");
        return false;
    }
    const int headerEnd = contents.indexOf('\n');
    StandaloneSnapshot parsed;
    if (headerEnd < 0 ||
        !parseStandaloneHeader(contents.left(headerEnd), expectedInstance, &parsed.applicationId)) {
        if (error) *error = QStringLiteral("Standalone snapshot metadata is invalid.");
        return false;
    }
    parsed.fileName = fileName;
    parsed.instance = expectedInstance;
    quint64 lastSequence = 0;
    parseStandaloneLines(contents, headerEnd + 1, &lastSequence, &parsed.events, &parsed.dropped);
    *snapshot = parsed;
    return true;
}

bool collectStandaloneSnapshots(bool holdLocks, QVector<StandaloneSnapshot> *snapshots,
                                QStringList *omitted, int *directoryFd, QString *error)
{
    if (snapshots) snapshots->clear();
    if (omitted) omitted->clear();
    if (directoryFd) *directoryFd = -1;
    if (error) error->clear();
    QString path;
    {
        QMutexLocker lock(&mutex);
        path = sharedStandaloneDirectory;
        if (!sharedStandaloneError.isEmpty() && omitted)
            omitted->append(sharedStandaloneError);
    }
    if (path.isEmpty()) {
        if (omitted && omitted->isEmpty())
            omitted->append(QStringLiteral("Organization snapshots are not configured."));
        return true;
    }
    int fd = ::open(QFile::encodeName(path).constData(),
                    O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (omitted) omitted->append(QStringLiteral("Organization snapshots unavailable: %1")
                                     .arg(QString::fromLocal8Bit(std::strerror(errno))));
        return true;
    }
    QVector<QString> names;
    QString directoryError;
    if (!standaloneSnapshotNames(fd, &names, &directoryError)) {
        if (omitted) omitted->append(QStringLiteral("Cannot list organization snapshots: %1").arg(directoryError));
        ::close(fd);
        return true;
    }
    if (names.size() > MaxStandaloneSnapshots) {
        names.resize(MaxStandaloneSnapshots);
        if (omitted) omitted->append(QStringLiteral("Snapshot count limit reached; additional files were omitted."));
    }
    qint64 collectedBytes = 0;
    for (const QString &name : names) {
        QString issue;
        const int lockFd = lockStandaloneSnapshot(fd, name, &issue);
        if (lockFd == -2) {
            if (omitted) omitted->append(QStringLiteral("%1 is being updated.").arg(name));
            continue;
        }
        if (lockFd < 0) {
            if (omitted) omitted->append(QStringLiteral("%1: %2").arg(name, issue));
            continue;
        }
        QByteArray bytes;
        bool exists = false;
        struct stat fileStatus;
        StandaloneSnapshot snapshot;
        bool readOk = readStandaloneFile(fd, name, &bytes, &exists, &issue, &fileStatus) && exists;
        if (readOk && bytes.size() > MaxStandaloneSnapshotBytes - collectedBytes) {
            readOk = false;
            issue = QStringLiteral("Snapshot collection size limit reached; file was retained.");
        }
        if (readOk) {
            readOk = parseStandaloneSnapshot(bytes, name, &snapshot, &issue);
            if (readOk) collectedBytes += bytes.size();
        }
        if (!readOk) {
            ::flock(lockFd, LOCK_UN);
            ::close(lockFd);
            if (omitted) omitted->append(QStringLiteral("%1: %2").arg(name, issue));
            continue;
        }
        snapshot.device = fileStatus.st_dev;
        snapshot.inode = fileStatus.st_ino;
        if (holdLocks) {
            snapshot.lockFd = lockFd;
            if (directoryFd && *directoryFd < 0) *directoryFd = fd;
            else if (!directoryFd) {
                ::flock(lockFd, LOCK_UN);
                ::close(lockFd);
            }
        } else {
            ::flock(lockFd, LOCK_UN);
            ::close(lockFd);
        }
        if (snapshots) snapshots->append(snapshot);
    }
    if (holdLocks && directoryFd && *directoryFd >= 0) {
        // The caller owns the directory descriptor while it holds snapshot locks.
    } else {
        ::close(fd);
    }
    return true;
}

QString safeSnapshotText(QString text)
{
    QString safe;
    safe.reserve(text.size());
    for (const QChar character : text) {
        const ushort code = character.unicode();
        if (character == QLatin1Char('\n')) safe += QStringLiteral("\\n");
        else if (character == QLatin1Char('\r')) safe += QStringLiteral("\\r");
        else if (code < 0x20 || code == 0x7f)
            safe += QStringLiteral("\\u%1").arg(code, 4, 16, QLatin1Char('0'));
        else safe += character;
    }
    return safe;
}

QString standaloneSnapshotText(const QVector<StandaloneSnapshot> &snapshots,
                              const QStringList &omitted,
                              const QMap<QString, quint64> &exported,
                              QMap<QString, quint64> *exportedThrough,
                              QSet<QString> *completed, bool *partial, int byteBudget,
                              bool *sizeExceeded)
{
    QString text;
    if (sizeExceeded) *sizeExceeded = false;
    int bytes = 0;
    const auto append = [&](const QString &item) {
        const int size = item.toUtf8().size();
        if (size > byteBudget - bytes) return false;
        text += item;
        bytes += size;
        return true;
    };
    const auto truncated = [&]() {
        if (partial) *partial = true;
        if (sizeExceeded) *sizeExceeded = true;
        return text;
    };
    if (snapshots.isEmpty() && omitted.isEmpty() &&
        !append(QStringLiteral("\n[No standalone snapshots found in the configured organization directory; "
                               "successfully exported snapshots may already have been removed.]\n"))) {
        return truncated();
    }
    if (!omitted.isEmpty()) {
        if (partial) *partial = true;
        if (!append(QStringLiteral("\n[Standalone export partial: %1 snapshot(s) omitted or unavailable.]\n")
                    .arg(omitted.size())))
            return truncated();
        for (const QString &issue : omitted)
            if (!append(QStringLiteral("[Standalone snapshot skipped: %1]\n").arg(safeSnapshotText(issue))))
                return truncated();
    }
    for (const StandaloneSnapshot &snapshot : snapshots) {
        if (!append(QStringLiteral("\n[Standalone snapshot; untrusted shared file, not cryptographically authenticated; "
                               "organization apps may access it; appId=%1; instance=%2]\n")
                    .arg(snapshot.applicationId, snapshot.instance))) {
            return truncated();
        }
        if (snapshot.dropped) {
            if (partial) *partial = true;
            if (!append(QStringLiteral("[Standalone snapshot entries dropped due to limits: %1]\n")
                        .arg(snapshot.dropped)))
                return truncated();
        }
        bool hadEvents = false;
        for (const StandaloneEvent &event : snapshot.events) {
            if (event.sequence <= exported.value(snapshot.instance, 0)) continue;
            if (!append(standaloneEventText(event))) {
                return truncated();
            }
            hadEvents = true;
            if (exportedThrough) exportedThrough->insert(snapshot.instance, event.sequence);
        }
        if (hadEvents && completed) completed->insert(snapshot.instance);
    }
    return text;
}

QString boundedReportManagerText(const QString &text, int managerLimit, bool *partial)
{
    const QByteArray bytes = text.toUtf8();
    if (bytes.size() <= managerLimit) return text;
    if (partial) *partial = true;
    const QString header = reportHeader();
    const QString marker = QStringLiteral("[Manager log truncated to fit the report size limit.]\n");
    const int keep = managerLimit - header.toUtf8().size() - marker.toUtf8().size();
    int start = bytes.size() - keep;
    while (start < bytes.size() && (static_cast<unsigned char>(bytes.at(start)) & 0xc0) == 0x80)
        ++start;
    return header + marker + QString::fromUtf8(bytes.constData() + start, bytes.size() - start);
}

QString composeDetailedReport(const QString &managerText, const QVector<StandaloneSnapshot> &snapshots,
                              const QStringList &omitted, const QMap<QString, quint64> &exported,
                              QMap<QString, quint64> *exportedThrough, QSet<QString> *completed,
                              bool *partial)
{
    bool managerPartial = false;
    QString manager = boundedReportManagerText(managerText, MaxReportBytes, &managerPartial);
    bool sizeExceeded = false;
    QString standalone = standaloneSnapshotText(snapshots, omitted, exported, exportedThrough, completed,
        partial, MaxReportBytes - manager.toUtf8().size(), &sizeExceeded);
    if (sizeExceeded) {
        const QString marker = QStringLiteral(
            "\n[Report truncated at 10000000 bytes; unexported events were retained.]\n");
        if (exportedThrough) exportedThrough->clear();
        if (completed) completed->clear();
        manager = boundedReportManagerText(managerText, MaxReportBytes / 2, &managerPartial);
        standalone = standaloneSnapshotText(snapshots, omitted, exported, exportedThrough, completed,
            partial, MaxReportBytes - marker.toUtf8().size() - manager.toUtf8().size(), &sizeExceeded);
        standalone += marker;
    }
    if (managerPartial && partial) *partial = true;
    return manager + standalone;
}

int lockStandaloneRotation(int directoryFd, QString *error)
{
    const int fd = ::openat(directoryFd, ".standalone-rotation.lock",
                            O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        return -1;
    }
    struct stat status;
    if (::fstat(fd, &status) < 0 || !S_ISREG(status.st_mode) || status.st_nlink != 1) {
        *error = QStringLiteral("Standalone rotation lock is not a regular file.");
        ::close(fd);
        return -1;
    }
    if (::flock(fd, LOCK_EX) < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        ::close(fd);
        return -1;
    }
    return fd;
}

bool readStandaloneCaptureState(int directoryFd, QByteArray *state, QString *error)
{
    state->clear();
    const int fd = ::openat(directoryFd, ".capture-state", O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    struct stat status;
    char data[34];
    const ssize_t count = ::read(fd, data, sizeof(data));
    const bool valid = ::fstat(fd, &status) == 0 && S_ISREG(status.st_mode) &&
        status.st_nlink == 1 && count == 33 &&
        (data[0] == '0' || data[0] == '1');
    ::close(fd);
    if (!valid) {
        *error = QStringLiteral("Invalid standalone capture state.");
        return false;
    }
    for (int i = 1; i < 33; ++i) {
        if (!((data[i] >= '0' && data[i] <= '9') || (data[i] >= 'a' && data[i] <= 'f'))) {
            *error = QStringLiteral("Invalid standalone capture generation.");
            return false;
        }
    }
    *state = QByteArray(data, int(count));
    return true;
}

bool writeStandaloneCaptureState(const QString &directory, bool enabled, QString *error)
{
    const int directoryFd = ::open(QFile::encodeName(directory).constData(),
                                   O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (directoryFd < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    const int lockFd = lockStandaloneRotation(directoryFd, error);
    if (lockFd < 0) {
        ::close(directoryFd);
        return false;
    }
    const int fd = ::openat(directoryFd, ".capture-state",
                            O_WRONLY | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0644);
    struct stat status;
    const QByteArray state = QByteArray(enabled ? "1" : "0") + newStandaloneInstanceId().toLatin1();
    bool ok = fd >= 0 && ::fstat(fd, &status) == 0;
    if (ok && (!S_ISREG(status.st_mode) || status.st_nlink != 1)) {
        *error = QStringLiteral("Standalone capture state is not an ordinary file.");
        ok = false;
    }
    if (ok) ok = ::ftruncate(fd, 0) == 0;
    if (ok) {
        int offset = 0;
        while (offset < state.size()) {
            const ssize_t written = ::write(fd, state.constData() + offset, size_t(state.size() - offset));
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) {
                if (written == 0) errno = EIO;
                ok = false;
                break;
            }
            offset += int(written);
        }
    }
    if (!ok && error->isEmpty()) *error = QStringLiteral("Cannot update standalone capture state: %1")
        .arg(QString::fromLocal8Bit(std::strerror(errno)));
    if (fd >= 0) ::close(fd);
    ::flock(lockFd, LOCK_UN);
    ::close(lockFd);
    ::close(directoryFd);
    return ok;
}

void clearStandalonePending()
{
    standaloneWriter.pending.clear();
    standaloneWriter.pendingBytes = 0;
    standaloneWriter.dropped = 0;
    standaloneWriter.repeats = 0;
    standaloneWriter.lastErrorSource.clear();
    standaloneWriter.lastErrorSafeSource.clear();
    standaloneWriter.lastErrorMessage.clear();
    standaloneWriter.lastRepeatTime.clear();
    standaloneWriter.captureGeneration.clear();
}

bool rotateStandaloneSnapshots(int directoryFd, QString *error)
{
    QVector<QString> names;
    if (!standaloneSnapshotNames(directoryFd, &names, error)) return false;
    int count = names.size();
    if (count < MaxStandaloneSnapshots) return true;

    struct Candidate {
        QString name;
        struct stat status;
    };
    QVector<Candidate> candidates;
    for (const QString &name : names) {
        struct stat status;
        if (::fstatat(directoryFd, QFile::encodeName(name).constData(), &status,
                      AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(status.st_mode) && status.st_nlink == 1)
            candidates.append(Candidate{name, status});
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate &a, const Candidate &b) {
        if (a.status.st_mtim.tv_sec != b.status.st_mtim.tv_sec)
            return a.status.st_mtim.tv_sec < b.status.st_mtim.tv_sec;
        if (a.status.st_mtim.tv_nsec != b.status.st_mtim.tv_nsec)
            return a.status.st_mtim.tv_nsec < b.status.st_mtim.tv_nsec;
        return a.name < b.name;
    });
    for (const Candidate &candidate : candidates) {
        QString issue;
        const int lockFd = lockStandaloneSnapshot(directoryFd, candidate.name, &issue);
        if (lockFd < 0) continue;
        QByteArray bytes;
        bool exists = false;
        struct stat status;
        QString instance;
        QString applicationId;
        const bool readOk = readStandaloneFile(directoryFd, candidate.name, &bytes, &exists, &issue,
                                               &status);
        const int headerEnd = bytes.indexOf('\n');
        const bool unchanged = readOk && exists &&
            status.st_dev == candidate.status.st_dev && status.st_ino == candidate.status.st_ino &&
            status.st_mtim.tv_sec == candidate.status.st_mtim.tv_sec &&
            status.st_mtim.tv_nsec == candidate.status.st_mtim.tv_nsec;
        bool removed = false;
        if (unchanged && headerEnd >= 0 && validStandaloneFileName(candidate.name, &instance) &&
            parseStandaloneHeader(bytes.left(headerEnd), instance, &applicationId)) {
            StandaloneSnapshot expected;
            expected.device = status.st_dev;
            expected.inode = status.st_ino;
            removed = removeStandaloneFile(directoryFd, candidate.name, &issue, &expected);
        }
        ::flock(lockFd, LOCK_UN);
        ::close(lockFd);
        if ((removed || (readOk && !exists)) && --count < MaxStandaloneSnapshots) return true;
    }
    *error = QStringLiteral("Standalone snapshot limit reached; no safe snapshot could be rotated.");
    return false;
}

bool flushStandaloneWriter()
{
    QString path;
    QString instance;
    QString applicationId;
    QVector<StandaloneEvent> pending;
    quint64 pendingDropped = 0;
    QByteArray generation;
    {
        QMutexLocker lock(&mutex);
        if (!standaloneWriter.active) return false;
        if (!MemoryLogBus::clientDetailedEnabled()) {
            clearStandalonePending();
            return true;
        }
        appendStandaloneRepeatSummary();
        if (standaloneWriter.pending.isEmpty() && standaloneWriter.dropped == 0) return true;
        path = standaloneWriter.directory;
        instance = standaloneWriter.instance;
        applicationId = standaloneWriter.applicationId;
        pending = standaloneWriter.pending;
        pendingDropped = standaloneWriter.dropped;
        generation = standaloneWriter.captureGeneration;
    }
    if (path.isEmpty()) {
        QMutexLocker lock(&mutex);
        standaloneWriter.error = QStringLiteral("Organization snapshots are unavailable.");
        return false;
    }
    if (!validStandaloneApplicationId(applicationId)) {
        QMutexLocker lock(&mutex);
        standaloneWriter.error = QStringLiteral("Standalone application identity is invalid.");
        return false;
    }
    const QFileInfo directoryInfo(path);
    if (!directoryInfo.isDir() || directoryInfo.isSymLink() ||
        directoryInfo.canonicalFilePath() != QDir::cleanPath(path)) {
        QMutexLocker lock(&mutex);
        standaloneWriter.error = QStringLiteral("Standalone snapshot directory is not stable.");
        return false;
    }
    const int directoryFd = ::open(QFile::encodeName(path).constData(),
                                   O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (directoryFd < 0) {
        QMutexLocker lock(&mutex);
        standaloneWriter.error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    const QString fileName = QStringLiteral("standalone-%1.log").arg(instance);
    QString error;
    // Serialize the entire write with capture transitions and snapshot rotation.
    const int rotationLockFd = lockStandaloneRotation(directoryFd, &error);
    if (rotationLockFd < 0) {
        ::close(directoryFd);
        QMutexLocker lock(&mutex);
        standaloneWriter.error = error;
        return false;
    }
    QByteArray currentGeneration;
    if (!readStandaloneCaptureState(directoryFd, &currentGeneration, &error)) {
        ::flock(rotationLockFd, LOCK_UN);
        ::close(rotationLockFd);
        ::close(directoryFd);
        QMutexLocker lock(&mutex);
        standaloneWriter.error = error;
        return false;
    }
    if (currentGeneration != generation || currentGeneration.startsWith('0') ||
        !MemoryLogBus::clientDetailedEnabled()) {
        {
            QMutexLocker lock(&mutex);
            clearStandalonePending();
        }
        ::flock(rotationLockFd, LOCK_UN);
        ::close(rotationLockFd);
        ::close(directoryFd);
        return true;
    }
    const int lockFd = lockStandaloneSnapshot(directoryFd, fileName, &error);
    if (lockFd == -2) {
        ::flock(rotationLockFd, LOCK_UN);
        ::close(rotationLockFd);
        ::close(directoryFd);
        return false;
    }
    if (lockFd < 0) {
        ::flock(rotationLockFd, LOCK_UN);
        ::close(rotationLockFd);
        ::close(directoryFd);
        QMutexLocker lock(&mutex);
        standaloneWriter.error = error;
        return false;
    }
    const QByteArray nativeName = QFile::encodeName(fileName);
    QByteArray payload;
    if (pendingDropped) payload += standaloneDroppedLine(pendingDropped);
    for (const StandaloneEvent &event : pending) payload += standaloneEventLine(event);
    struct stat status;
    const bool exists = ::fstatat(directoryFd, nativeName.constData(), &status, AT_SYMLINK_NOFOLLOW) == 0;
    bool ok = exists || errno == ENOENT;
    if (!ok) error = QString::fromLocal8Bit(std::strerror(errno));
    if (ok && exists && (!S_ISREG(status.st_mode) || status.st_nlink != 1)) {
        ok = false;
        error = QStringLiteral("Standalone snapshot is not an ordinary file.");
    }
    if (ok && !exists) {
        ok = rotateStandaloneSnapshots(directoryFd, &error);
        payload.prepend(standaloneHeaderLine(instance, applicationId));
    } else if (ok && qint64(status.st_size) + payload.size() > MaxReportBytes) {
        // Rare compaction: keep the newest half so the file stays bounded.
        QByteArray existingBytes;
        bool present = false;
        StandaloneSnapshot snapshot;
        ok = readStandaloneFile(directoryFd, fileName, &existingBytes, &present, &error);
        if (ok && present) ok = parseStandaloneSnapshot(existingBytes, fileName, &snapshot, &error);
        if (ok && present && snapshot.applicationId != applicationId) {
            ok = false;
            error = QStringLiteral("Standalone snapshot application identity does not match.");
        }
        if (ok) {
            snapshot.instance = instance;
            snapshot.applicationId = applicationId;
            qint64 bytes = 0;
            for (const StandaloneEvent &event : snapshot.events) bytes += standaloneEventLine(event).size();
            while (bytes > MaxReportBytes / 2 && !snapshot.events.isEmpty()) {
                bytes -= standaloneEventLine(dropStandaloneEvent(&snapshot.events)).size();
                if (snapshot.dropped != std::numeric_limits<quint64>::max()) ++snapshot.dropped;
            }
            ok = writeStandaloneFile(directoryFd, fileName, serializeStandaloneSnapshot(snapshot), &error);
        }
    }
    if (ok) {
        const int fd = ::openat(directoryFd, nativeName.constData(),
                                O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
        struct stat opened;
        if (fd < 0 || ::fstat(fd, &opened) < 0 || !S_ISREG(opened.st_mode) || opened.st_nlink != 1) {
            ok = false;
            error = fd < 0 ? QString::fromLocal8Bit(std::strerror(errno))
                           : QStringLiteral("Standalone snapshot is not an ordinary file.");
        }
        int offset = 0;
        while (ok && offset < payload.size()) {
            const ssize_t count = ::write(fd, payload.constData() + offset, size_t(payload.size() - offset));
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) {
                ok = false;
                error = QString::fromLocal8Bit(std::strerror(errno));
                // Do not leave a partial line behind.
                if (::ftruncate(fd, opened.st_size) < 0) {}
                break;
            }
            offset += int(count);
        }
        if (fd >= 0 && ::close(fd) < 0 && ok) {
            ok = false;
            error = QString::fromLocal8Bit(std::strerror(errno));
        }
    }
    ::flock(lockFd, LOCK_UN);
    ::close(lockFd);
    ::flock(rotationLockFd, LOCK_UN);
    ::close(rotationLockFd);
    ::close(directoryFd);
    if (ok) {
        const quint64 lastWritten = pending.isEmpty() ? 0 : pending.last().sequence;
        QMutexLocker lock(&mutex);
        while (!standaloneWriter.pending.isEmpty() &&
               standaloneWriter.pending.first().sequence <= lastWritten) {
            standaloneWriter.pendingBytes -= standalonePendingEventBytes(standaloneWriter.pending.first());
            standaloneWriter.pending.removeFirst();
        }
        standaloneWriter.dropped = standaloneWriter.dropped >= pendingDropped
            ? standaloneWriter.dropped - pendingDropped : 0;
        if (standaloneWriter.pending.isEmpty() && standaloneWriter.dropped == 0 && !standaloneWriter.repeats)
            standaloneWriter.captureGeneration.clear();
        standaloneWriter.error.clear();
    } else {
        QMutexLocker lock(&mutex);
        standaloneWriter.error = error;
    }
    return ok;
}

void changed()
{
    ++storageRevision;
}

bool writeString(QDataStream &stream, const QString &value)
{
    const QByteArray bytes = value.toUtf8();
    stream << quint32(bytes.size());
    return stream.writeRawData(bytes.constData(), bytes.size()) == bytes.size();
}

bool readString(QDataStream &stream, QString *value, int maxChars)
{
    quint32 length = 0;
    stream >> length;
    if (stream.status() != QDataStream::Ok || length > quint32(maxChars * 3) ||
        length > quint32(stream.device()->bytesAvailable())) return false;
    QByteArray bytes(int(length), '\0');
    if (stream.readRawData(bytes.data(), bytes.size()) != bytes.size()) return false;
    *value = QString::fromUtf8(bytes);
    return value->size() <= maxChars && value->toUtf8() == bytes;
}

Snapshot snapshot()
{
    QMutexLocker lock(&mutex);
    return Snapshot{memoryHistory, memoryDetailed, memoryDetailedEnabled, remoteHistory,
                    exportedStandaloneSequences, rejectedRemoteEvents, storageRevision};
}

bool saveSnapshot(const QString &path, const Snapshot &state, QString *error)
{
    const QByteArray temporary = QFile::encodeName(path + QStringLiteral(".pending"));
    const int fd = ::open(temporary.constData(), O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    struct stat status;
    if (::fstat(fd, &status) < 0 || !S_ISREG(status.st_mode) || status.st_uid != ::geteuid() ||
        status.st_nlink != 1 || (status.st_mode & (S_IRWXG | S_IRWXO))) {
        ::close(fd);
        *error = QStringLiteral("Temporary log snapshot has unsafe ownership or permissions.");
        return false;
    }
    if (::ftruncate(fd, 0) < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        ::close(fd);
        return false;
    }
    QFile file;
    if (!file.open(fd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)) {
        *error = file.errorString();
        ::close(fd);
        return false;
    }
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_5_6);
    stream << SnapshotMagic << SnapshotVersion << quint8(state.detailedEnabled ? 1 : 0)
           << state.rejected << quint32(state.remote.size());
    bool ok = writeString(stream, state.history) && writeString(stream, state.detailed);
    for (auto it = state.remote.constBegin(); ok && it != state.remote.constEnd(); ++it)
        ok = writeString(stream, it.key()) && writeString(stream, it.value().safe) &&
             writeString(stream, it.value().detailed);
    if (ok) stream << quint32(state.standaloneExported.size());
    for (auto it = state.standaloneExported.constBegin();
         ok && it != state.standaloneExported.constEnd(); ++it) {
        ok = writeString(stream, it.key());
        if (ok) stream << it.value();
        ok = ok && stream.status() == QDataStream::Ok;
    }
    if (!ok || stream.status() != QDataStream::Ok || file.pos() > MaxSnapshotBytes || !file.flush()) {
        *error = file.errorString().isEmpty() ? QStringLiteral("Cannot write the log snapshot.") : file.errorString();
        return false;
    }
    if (::fsync(fd) < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    file.close();
    const QByteArray destination = QFile::encodeName(path);
    if (::rename(temporary.constData(), destination.constData()) < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    const QByteArray folder = QFile::encodeName(QFileInfo(path).absolutePath());
    const int dirFd = ::open(folder.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (dirFd < 0) {
        *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    const int synced = ::fsync(dirFd);
    const int syncError = errno;
    ::close(dirFd);
    if (synced < 0) {
        *error = QString::fromLocal8Bit(std::strerror(syncError));
        return false;
    }
    return true;
}

bool loadSnapshot(const QString &path, Snapshot *state, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = file.errorString();
        return false;
    }
    if (file.size() < 0 || file.size() > MaxSnapshotBytes) {
        *error = QStringLiteral("Invalid log snapshot size.");
        return false;
    }
    QDataStream stream(&file);
    stream.setVersion(QDataStream::Qt_5_6);
    quint32 magic = 0, version = 0, count = 0;
    quint8 enabled = 0;
    stream >> magic >> version >> enabled >> state->rejected >> count;
    if (stream.status() != QDataStream::Ok || magic != SnapshotMagic ||
        version != SnapshotVersion ||
        enabled > 1 || count > MaxRemoteClients ||
        !readString(stream, &state->history, MaxJournalBytes / int(sizeof(QChar))) ||
        !readString(stream, &state->detailed, MaxDetailedBytes / int(sizeof(QChar)))) {
        *error = QStringLiteral("Invalid log snapshot; the original was preserved.");
        return false;
    }
    state->detailedEnabled = enabled != 0;
    for (quint32 i = 0; i < count; ++i) {
        QString key;
        RemoteHistory history;
        if (!readString(stream, &key, 512) || key.isEmpty() || state->remote.contains(key) ||
            !readString(stream, &history.safe, MaxRemoteSafe) ||
            !readString(stream, &history.detailed, MaxRemoteDetailed)) {
            *error = QStringLiteral("Invalid log snapshot; the original was preserved.");
            return false;
        }
        state->remote.insert(key, history);
    }
    {
        quint32 cursorCount = 0;
        stream >> cursorCount;
        if (stream.status() != QDataStream::Ok || cursorCount > MaxStandaloneExportCursors) {
            *error = QStringLiteral("Invalid log snapshot; the original was preserved.");
            return false;
        }
        for (quint32 i = 0; i < cursorCount; ++i) {
            QString instance;
            quint64 sequence = 0;
            if (!readString(stream, &instance, 64)) {
                *error = QStringLiteral("Invalid log snapshot; the original was preserved.");
                return false;
            }
            stream >> sequence;
            if (!validStandaloneFileName(QStringLiteral("standalone-%1.log").arg(instance), nullptr) ||
                state->standaloneExported.contains(instance) || stream.status() != QDataStream::Ok) {
                *error = QStringLiteral("Invalid log snapshot; the original was preserved.");
                return false;
            }
            state->standaloneExported.insert(instance, sequence);
        }
    }
    if (!file.atEnd()) {
        *error = QStringLiteral("Invalid log snapshot; the original was preserved.");
        return false;
    }
    return true;
}

void flushSnapshot()
{
    if (storagePath.isEmpty() || storageBusy.load(std::memory_order_acquire)) return;
    if (storageWorker.thread.joinable()) storageWorker.thread.join();
    const Snapshot state = snapshot();
    {
        QMutexLocker lock(&mutex);
        if (state.revision == storedRevision) return;
    }
    const QString path = storagePath;
    storageBusy.store(true, std::memory_order_release);
    storageWorker.thread = std::thread([path, state]() {
        QString error;
        const bool ok = saveSnapshot(path, state, &error);
        {
            QMutexLocker lock(&mutex);
            if (ok) {
                storedRevision = state.revision;
                storageError.clear();
            } else {
                storageError = error;
            }
        }
        storageBusy.store(false, std::memory_order_release);
    });
}

bool appendDetailed(const QString &source, const QString &message, QString *error)
{
    error->clear();
    if (memoryDetailedEnabled) {
        QString text = message;
        if (text.size() > MaxJournalEntry)
            text = QStringLiteral("[Earlier part of entry truncated.] ") + text.right(MaxJournalEntry);
        const QString entry = QStringLiteral("[%1 UTC] [pid=%2] [%3] %4\n")
            .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate))
            .arg(QCoreApplication::applicationPid()).arg(source, text);
        appendBounded(&memoryDetailed, entry, MaxDetailedBytes / int(sizeof(QChar)), DetailedTruncated);
        changed();
    }
    return true;
}

bool appendJournal(const QString &entry, QString *error)
{
    error->clear();
    QString bounded = entry;
    if (bounded.size() > MaxJournalEntry)
        bounded = QStringLiteral("[Earlier part of entry truncated.] ") + bounded.right(MaxJournalEntry);
    appendBounded(&memoryHistory, bounded, MaxJournalBytes / int(sizeof(QChar)), JournalTruncated);
    changed();
    return true;
}

QString sharedHistory()
{
    QString result = MemoryLogBus::statistics() + QLatin1Char('\n') +
                     QStringLiteral("Activity history:\n") + memoryHistory;
    if (!storageError.isEmpty())
        result.prepend(QStringLiteral("[Automatic log storage failed; recent events may be lost.]\n"));
    int number = 0;
    for (auto it = remoteHistory.constBegin(); it != remoteHistory.constEnd(); ++it) {
        result += QStringLiteral("\n[Remote source %1; events are untrusted]\n").arg(++number);
        result += it.value().safe;
    }
    if (rejectedRemoteEvents)
        result += QStringLiteral("[Remote events dropped because the source limit was reached: %1]\n").arg(rejectedRemoteEvents);
    return result + QLatin1Char('\n');
}

bool writeText(const QString &text, QString *path, QString *error, bool standaloneFile = false)
{
    if (path) path->clear();
    if (error) error->clear();
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QFileInfo documentsInfo(documents);
    if (documents.isEmpty() || !documentsInfo.isDir() || documentsInfo.canonicalFilePath().isEmpty()) {
        if (error) *error = QStringLiteral("Documents directory is unavailable.");
        return false;
    }
    const QString target = QDir(documentsInfo.canonicalFilePath()).filePath(QLatin1String(ExportDirectoryName));
    if (QFileInfo(target).isSymLink() || !QDir().mkpath(target) || !QFileInfo(target).isDir()) {
        if (error) *error = QStringLiteral("Cannot create the error log directory.");
        return false;
    }
    directory = target;
    if (directory.isEmpty() || QFileInfo(directory).isSymLink() || !QFileInfo(directory).isDir()) {
        if (error) *error = QCoreApplication::translate("ErrorLog", "Log directory is unavailable.");
        return false;
    }
    QString unique = QUuid::createUuid().toString();
    unique.remove(QLatin1Char('{'));
    unique.remove(QLatin1Char('}'));
    const QString name = (standaloneFile ? QStringLiteral("StandaloneDiagnostic-")
                                         : QStringLiteral("AndroidCompatibilityLayer-"))
        + QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"))
        + QLatin1Char('-') + unique + QStringLiteral(".txt");
    const QString output = QDir(directory).filePath(name);
    QSaveFile file(output);
    const QByteArray contents = text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) ||
        !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
        file.write(contents) != contents.size() || !file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }
    if (path) *path = output;
    return true;
}

void flushStandaloneFile()
{
    if (standaloneFilePath.isEmpty() ||
        standaloneFileBusy.load(std::memory_order_acquire)) return;
    if (standaloneFileWorker.thread.joinable()) standaloneFileWorker.thread.join();
    const QString path = standaloneFilePath;
    standaloneFileBusy.store(true, std::memory_order_release);
    standaloneFileWorker.thread = std::thread([path]() {
        QString error;
        if (ErrorLog::detailedCaptureEnabled()) {
            QString text;
            if (ErrorLog::detailedReport(&text, &error)) {
                QSaveFile file(path);
                const QByteArray contents = text.toUtf8();
                if (!file.open(QIODevice::WriteOnly) ||
                    !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
                    file.write(contents) != contents.size() || !file.commit())
                    error = file.errorString();
            }
        }
        QSaveFile sidecar(path + QStringLiteral(".scene-counts"));
        const QByteArray counts = NativeSceneUnsupported::occurrenceReport().toUtf8();
        if (!sidecar.open(QIODevice::WriteOnly) ||
            !sidecar.setPermissions(QFile::ReadOwner | QFile::WriteOwner) ||
            sidecar.write(counts) != counts.size() || !sidecar.commit()) {
            if (!error.isEmpty()) error += QLatin1Char(' ');
            error += QStringLiteral("Cannot write scene diagnostic sidecar: %1").arg(sidecar.errorString());
        }
        {
            QMutexLocker lock(&mutex);
            standaloneFileError = error;
        }
        standaloneFileBusy.store(false, std::memory_order_release);
    });
}
}

bool ErrorLog::initialize(const QString &application, QString *error, const QString &sharedRoot)
{
    QMutexLocker lock(&mutex);
    if (error) error->clear();
    Q_UNUSED(sharedRoot);
    Q_UNUSED(application);
    initialized = true;
    if (!exitReportConnected && QCoreApplication::instance()) {
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, []() {
            ErrorLog::record(QStringLiteral("Lifecycle"), QStringLiteral("Application exited normally."), false);
        });
        exitReportConnected = true;
    }
    return true;
}

void ErrorLog::setApplicationName(const QString &application)
{
    Q_UNUSED(application);
    record(QStringLiteral("Lifecycle"), QStringLiteral("Runtime application initialized."), false);
}

void ErrorLog::record(const QString &source, const QString &message, bool error)
{
    if (recording) {
        std::fputs("Could not save recursive diagnostic message.\n", stderr);
        return;
    }
    RecordingGuard guard;
    QMutexLocker lock(&mutex);
    const QStringList metrics = detailedCaptureEnabled() ? appendOverlay(source, message) : QStringList();
    if (standaloneSnapshotMode) {
        if (!MemoryLogBus::clientDetailedEnabled()) {
            clearStandalonePending();
            return;
        }
        if (standaloneWriter.captureGeneration.isEmpty()) {
            QString issue;
            const int fd = ::open(QFile::encodeName(standaloneWriter.directory).constData(),
                                  O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            QByteArray generation;
            const bool ok = fd >= 0 && readStandaloneCaptureState(fd, &generation, &issue);
            if (fd >= 0) ::close(fd);
            if (!ok) {
                standaloneWriter.error = fd < 0 ? QString::fromLocal8Bit(std::strerror(errno)) : issue;
                return;
            }
            if (generation.startsWith('0')) return;
            standaloneWriter.captureGeneration = generation;
        }
        static const QRegularExpression sourcePattern(QStringLiteral("[^A-Za-z0-9_. -]"));
        QString safeSource = source.left(128);
        safeSource.replace(sourcePattern, QStringLiteral("_"));
        if (safeSource.isEmpty()) safeSource = QStringLiteral("Unknown");
        QString boundedMessage = message;
        if (boundedMessage.size() > MaxStandaloneMessageChars)
            boundedMessage = boundedMessage.left(MaxStandaloneMessageChars - 24) +
                             QStringLiteral(" [entry truncated]");
        const QString time = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        const bool canCoalesce = error && !source.isEmpty() && source.size() <= 128 &&
                                 message.size() <= MaxStandaloneMessageChars;
        if (canCoalesce && source == standaloneWriter.lastErrorSource &&
            message == standaloneWriter.lastErrorMessage &&
            standaloneWriter.repeats != std::numeric_limits<quint64>::max()) {
            ++standaloneWriter.repeats;
            standaloneWriter.lastRepeatTime = time;
            return;
        }
        appendStandaloneRepeatSummary();
        standaloneWriter.lastErrorSource = canCoalesce ? source : QString();
        standaloneWriter.lastErrorSafeSource = canCoalesce ? safeSource : QString();
        standaloneWriter.lastErrorMessage = canCoalesce ? message : QString();
        appendStandalonePending(time, safeSource, boundedMessage, error);
        return;
    }
    if (!detailedCaptureEnabled()) return;
    QString detailedError;
    if (!appendDetailed(source, message, &detailedError)) {
        static bool reported = false;
        if (!reported) {
            std::fprintf(stderr, "Could not write detailed diagnostic log: %s\n", qPrintable(detailedError));
            reported = true;
        }
    }
    const QString safe = safeEvent(source, message, error);
    if (MemoryLogBus::clientActive())
        MemoryLogBus::record(source, message, safe, error);
    QStringList safeEvents;
    if (!safe.isEmpty()) safeEvents.append(safe);
    for (const QString &metric : metrics) {
        if (safe == metric && message.trimmed() == metric) continue;
        safeEvents.append(metric);
        if (MemoryLogBus::clientActive())
            MemoryLogBus::record(QStringLiteral("video-metrics"), metric, metric, false);
    }
    if (safeEvents.isEmpty() || !initialized || !memoryDetailedEnabled) return;
    for (const QString &event : safeEvents) {
        const QString entry = QStringLiteral("[%1 UTC] [pid=%2] %3\n")
            .arg(QDateTime::currentDateTimeUtc().toString(Qt::ISODate))
            .arg(QCoreApplication::applicationPid()).arg(event);
        recent += entry;
        QString journalError;
        if (!appendJournal(entry, &journalError))
            std::fprintf(stderr, "Could not write shared diagnostic history: %s\n", qPrintable(journalError));
    }
    if (recent.size() > MaxContext) {
        int cut = recent.size() - MaxContext;
        if (cut < recent.size() && recent.at(cut).isLowSurrogate()) ++cut;
        recent.remove(0, cut);
    }
}

QString ErrorLog::overlayText()
{
    QMutexLocker lock(&mutex);
    if (!detailedCaptureEnabled()) {
        overlayLines.clear();
        overlayFragments.clear();
        return QString();
    }
    return overlayLines.join(QLatin1Char('\n'));
}

QString ErrorLog::displayText()
{
    QMutexLocker lock(&mutex);
    if (!initialized) return QString();
    return reportHeader() + sharedHistory();
}

QString ErrorLog::report()
{
    QMutexLocker lock(&mutex);
    if (!initialized) return QString();
    return reportHeader() + sharedHistory() + QStringLiteral("Current process context:\n") + recent;
}

bool ErrorLog::saveReport(QString *path, QString *error)
{
    if (recording) {
        if (path) path->clear();
        if (error) *error = QCoreApplication::translate("ErrorLog", "Log saving is already in progress.");
        return false;
    }
    RecordingGuard guard;
    QMutexLocker lock(&mutex);
    if (!initialized || !memoryDetailedEnabled) {
        if (path) path->clear();
        if (error) *error = QStringLiteral("Log capture is unavailable.");
        return false;
    }
    const QString text = reportHeader() + sharedHistory() + QStringLiteral("Current process context:\n") + recent;
    return writeText(boundedReportManagerText(text, MaxReportBytes, nullptr), path, error);
}

bool ErrorLog::detailedEnabled(bool *enabled, QString *error)
{
    if (error) error->clear();
    if (!enabled || !error) return false;
    *enabled = false;
    QMutexLocker lock(&mutex);
    *enabled = memoryDetailedEnabled;
    return true;
}

bool ErrorLog::detailedCaptureEnabled()
{
    return (memoryDetailedEnabled.load(std::memory_order_relaxed) &&
            !memoryDetailedPaused.load(std::memory_order_relaxed)) || MemoryLogBus::clientDetailedEnabled();
}

bool ErrorLog::detailedPaused()
{
    return memoryDetailedEnabled.load(std::memory_order_relaxed) &&
        memoryDetailedPaused.load(std::memory_order_relaxed);
}

bool ErrorLog::setDetailedPaused(bool paused)
{
    QMutexLocker lock(&mutex);
    if (!memoryDetailedEnabled) return false;
    memoryDetailedPaused.store(paused, std::memory_order_relaxed);
    if (paused) {
        overlayLines.clear();
        overlayFragments.clear();
    }
    return true;
}

bool ErrorLog::setDetailedEnabled(bool enabled, QString *error)
{
    if (!error) return false;
    error->clear();
    QString captureDirectory;
    {
        QMutexLocker lock(&mutex);
        if (memoryDetailedEnabled == enabled) return true;
        memoryHistory.clear();
        recent.clear();
        memoryDetailed.clear();
        overlayLines.clear();
        overlayFragments.clear();
        remoteHistory.clear();
        rejectedRemoteEvents = 0;
        memoryDetailedEnabled = enabled;
        memoryDetailedPaused = false;
        if (manageStandaloneCaptureState) captureDirectory = sharedStandaloneDirectory;
        changed();
    }
    QString captureError;
    if (!captureDirectory.isEmpty())
        writeStandaloneCaptureState(captureDirectory, enabled, &captureError);
    if (!storagePath.isEmpty()) {
        if (storageWorker.thread.joinable()) storageWorker.thread.join();
        flushSnapshot();
        if (storageWorker.thread.joinable()) storageWorker.thread.join();
        QMutexLocker lock(&mutex);
        if (!storageError.isEmpty()) {
            *error = storageError;
            if (!captureError.isEmpty()) *error += QStringLiteral(" ") + captureError;
            return false;
        }
    }
    if (!captureError.isEmpty()) {
        *error = captureError;
        return false;
    }
    return true;
}

bool ErrorLog::clearCurrentLog(QString *error)
{
    if (!error) return false;
    error->clear();
    {
        QMutexLocker lock(&mutex);
        memoryHistory.clear();
        recent.clear();
        memoryDetailed.clear();
        overlayLines.clear();
        overlayFragments.clear();
        remoteHistory.clear();
        rejectedRemoteEvents = 0;
        changed();
    }
    if (!storagePath.isEmpty()) {
        if (storageWorker.thread.joinable()) storageWorker.thread.join();
        flushSnapshot();
        if (storageWorker.thread.joinable()) storageWorker.thread.join();
        QMutexLocker lock(&mutex);
        if (!storageError.isEmpty()) {
            *error = storageError;
            return false;
        }
    }
    return true;
}

namespace {
// Cached newest part of each append-only standalone log; only new bytes are read on refresh.
struct StandaloneTail {
    quint64 device = 0;
    quint64 inode = 0;
    qint64 offset = 0;
    quint64 lastSequence = 0;
    bool headerRead = false;
    QString label;
    QVector<QString> keys;
    QVector<QString> lines;
    qint64 chars = 0;
};
const qint64 MaxStandaloneTailChars = MaxReportBytes / 4;
QMutex standaloneTailMutex;
QMap<QString, StandaloneTail> standaloneTails;

bool readRange(int fd, qint64 offset, qint64 size, QByteArray *bytes)
{
    bytes->resize(int(size));
    qint64 done = 0;
    while (done < size) {
        const ssize_t count = ::pread(fd, bytes->data() + done, size_t(size - done), off_t(offset + done));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) break;
        done += count;
    }
    bytes->resize(int(done));
    return done > 0;
}

void refreshStandaloneTails()
{
    QString path;
    {
        QMutexLocker lock(&mutex);
        path = sharedStandaloneDirectory;
    }
    if (path.isEmpty()) {
        standaloneTails.clear();
        return;
    }
    const int directoryFd = ::open(QFile::encodeName(path).constData(),
                                   O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (directoryFd < 0) return;
    QVector<QString> names;
    QString issue;
    if (!standaloneSnapshotNames(directoryFd, &names, &issue)) {
        ::close(directoryFd);
        return;
    }
    if (names.size() > MaxStandaloneSnapshots) names.resize(MaxStandaloneSnapshots);
    for (auto it = standaloneTails.begin(); it != standaloneTails.end();)
        it = names.contains(it.key()) ? std::next(it) : standaloneTails.erase(it);
    for (const QString &name : names) {
        QString instance;
        validStandaloneFileName(name, &instance);
        const int fd = ::openat(directoryFd, QFile::encodeName(name).constData(),
                                O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK);
        if (fd < 0) continue;
        struct stat status;
        if (::fstat(fd, &status) < 0 || !S_ISREG(status.st_mode) || status.st_nlink != 1) {
            ::close(fd);
            continue;
        }
        StandaloneTail &tail = standaloneTails[name];
        if (tail.device != quint64(status.st_dev) || tail.inode != quint64(status.st_ino) ||
            qint64(status.st_size) < tail.offset) {
            tail = StandaloneTail();
            tail.device = quint64(status.st_dev);
            tail.inode = quint64(status.st_ino);
        }
        if (!tail.headerRead) {
            QByteArray head;
            const int headerEnd = readRange(fd, 0, qMin<qint64>(status.st_size, 512), &head)
                ? head.indexOf('\n') : -1;
            QString applicationId;
            if (headerEnd < 0 || !parseStandaloneHeader(head.left(headerEnd), instance, &applicationId)) {
                ::close(fd);
                continue;
            }
            tail.headerRead = true;
            tail.offset = headerEnd + 1;
            tail.label = applicationId.mid(applicationId.lastIndexOf(QLatin1Char('.')) + 1);
        }
        qint64 start = tail.offset;
        const bool skipPartial = qint64(status.st_size) - start > MaxStandaloneTailChars;
        if (skipPartial) start = qint64(status.st_size) - MaxStandaloneTailChars;
        QByteArray bytes;
        if (qint64(status.st_size) > start && readRange(fd, start, qint64(status.st_size) - start, &bytes)) {
            int first = 0;
            if (skipPartial) first = bytes.indexOf('\n') + 1;
            QVector<StandaloneEvent> events;
            quint64 dropped = 0;
            const int consumed = first > 0 || !skipPartial
                ? parseStandaloneLines(bytes, first, &tail.lastSequence, &events, &dropped) : 0;
            tail.offset = start + consumed;
            for (const StandaloneEvent &event : events) {
                const QString line = QStringLiteral("[%1 UTC] [%2] [%3]%4 %5")
                    .arg(event.time, tail.label, safeSnapshotText(event.source),
                         event.error ? QStringLiteral(" error") : QString(),
                         safeSnapshotText(event.message));
                tail.keys.append(event.time);
                tail.lines.append(line);
                tail.chars += line.size();
            }
            int remove = 0;
            while (tail.chars > MaxStandaloneTailChars && remove < tail.lines.size())
                tail.chars -= tail.lines.at(remove++).size();
            if (remove) {
                tail.keys.remove(0, remove);
                tail.lines.remove(0, remove);
            }
        }
        ::close(fd);
    }
    ::close(directoryFd);
}

// Returns the newest remaining entry of a manager text, newest line first.
bool previousManagerEntry(const QString &text, int *end, QString *key, QStringList *lines)
{
    lines->clear();
    key->clear();
    while (*end > 0) {
        if (text.at(*end - 1) == QLatin1Char('\n')) --*end;
        if (*end <= 0) break;
        const int start = text.lastIndexOf(QLatin1Char('\n'), *end - 1) + 1;
        const QString line = text.mid(start, *end - start);
        *end = start;
        if (!line.trimmed().isEmpty()) lines->append(line);
        const int close = line.startsWith(QLatin1Char('[')) ? line.indexOf(QLatin1String(" UTC]")) : -1;
        if (close > 1 && close <= 41) {
            *key = line.mid(1, close - 1);
            return true;
        }
    }
    return !lines->isEmpty();
}
}

bool ErrorLog::recentLines(const QString &query, int maxLines, QString *text, bool *more,
                           QString *error)
{
    if (!text || !more || !error) return false;
    text->clear();
    error->clear();
    *more = false;
    QMutexLocker tailLock(&standaloneTailMutex);
    {
        QMutexLocker lock(&mutex);
        if (!memoryDetailedEnabled && !MemoryLogBus::clientDetailedEnabled()) {
            *error = QStringLiteral("Detailed logging is not enabled.");
            return false;
        }
    }
    refreshStandaloneTails();
    QMutexLocker lock(&mutex);
    if (!storageError.isEmpty())
        *text += QStringLiteral("[Automatic log storage failed; recent events may be lost.]\n");
    struct Cursor {
        const QString *text = nullptr;
        int end = 0;
        const StandaloneTail *tail = nullptr;
        int index = 0;
        bool valid = false;
        QString key;
        QStringList lines;
    };
    QVector<Cursor> cursors;
    const auto addText = [&](const QString &source) {
        Cursor cursor;
        cursor.text = &source;
        cursor.end = source.size();
        cursors.append(cursor);
    };
    addText(memoryDetailed);
    for (auto it = remoteHistory.constBegin(); it != remoteHistory.constEnd(); ++it)
        addText(it.value().detailed);
    for (auto it = standaloneTails.constBegin(); it != standaloneTails.constEnd(); ++it) {
        Cursor cursor;
        cursor.tail = &it.value();
        cursor.index = it.value().lines.size() - 1;
        cursors.append(cursor);
    }
    const auto advance = [](Cursor &cursor) {
        if (cursor.text) {
            cursor.valid = previousManagerEntry(*cursor.text, &cursor.end, &cursor.key, &cursor.lines);
        } else {
            cursor.valid = cursor.index >= 0;
            if (!cursor.valid) return;
            cursor.key = cursor.tail->keys.at(cursor.index);
            cursor.lines = QStringList() << cursor.tail->lines.at(cursor.index);
            --cursor.index;
        }
    };
    for (Cursor &cursor : cursors) advance(cursor);
    int count = 0;
    while (true) {
        Cursor *newest = nullptr;
        for (Cursor &cursor : cursors)
            if (cursor.valid && (!newest || cursor.key > newest->key)) newest = &cursor;
        if (!newest) break;
        for (const QString &line : newest->lines) {
            if (!query.isEmpty() && !line.contains(query, Qt::CaseInsensitive)) continue;
            if (count >= maxLines) {
                *more = true;
                return true;
            }
            *text += line;
            *text += QLatin1Char('\n');
            ++count;
        }
        advance(*newest);
    }
    return true;
}

bool ErrorLog::detailedReport(QString *text, QString *error)
{
    if (!text || !error) return false;
    text->clear();
    error->clear();
    QString managerText;
    QMap<QString, quint64> exported;
    {
        QMutexLocker lock(&mutex);
        if (!memoryDetailedEnabled && !MemoryLogBus::clientDetailedEnabled()) {
            *error = QStringLiteral("Detailed logging is not enabled.");
            return false;
        }
        managerText = reportHeader() + MemoryLogBus::statistics() +
            QStringLiteral("\nManager log section (local and preview sources):\n"
                           "Detailed log: may contain private data.\n\n") + memoryDetailed;
        if (!storageError.isEmpty())
            managerText.prepend(QStringLiteral("[Automatic log storage failed; recent events may be lost.]\n"));
        int number = 0;
        for (auto it = remoteHistory.constBegin(); it != remoteHistory.constEnd(); ++it)
            managerText += QStringLiteral("\n[Remote source %1; events are untrusted]\n").arg(++number) +
                           it.value().detailed;
        if (rejectedRemoteEvents)
            managerText += QStringLiteral("[Remote events dropped because the source limit was reached: %1]\n")
                               .arg(rejectedRemoteEvents);
        exported = exportedStandaloneSequences;
    }
    QVector<StandaloneSnapshot> snapshots;
    QStringList omitted;
    if (!collectStandaloneSnapshots(false, &snapshots, &omitted, nullptr, error)) return false;
    bool partial = !omitted.isEmpty();
    *text = composeDetailedReport(managerText, snapshots, omitted, exported, nullptr, nullptr, &partial);
    return true;
}

bool ErrorLog::saveDetailedReport(QString *path, QString *error, bool *partial,
                                  QString *cleanupWarning)
{
    if (partial) *partial = false;
    if (cleanupWarning) cleanupWarning->clear();
    if (path) path->clear();
    if (!error) return false;
    error->clear();
    if (recording) {
        *error = QCoreApplication::translate("ErrorLog", "Log saving is already in progress.");
        return false;
    }
    RecordingGuard guard;
    QString managerText;
    QMap<QString, quint64> exported;
    {
        QMutexLocker lock(&mutex);
        if (!memoryDetailedEnabled && !MemoryLogBus::clientDetailedEnabled()) {
            *error = QStringLiteral("Detailed logging is not enabled.");
            return false;
        }
        managerText = reportHeader() + MemoryLogBus::statistics() +
            QStringLiteral("\nManager log section (local and preview sources):\n"
                           "Detailed log: may contain private data.\n\n") + memoryDetailed;
        if (!storageError.isEmpty())
            managerText.prepend(QStringLiteral("[Automatic log storage failed; recent events may be lost.]\n"));
        int number = 0;
        for (auto it = remoteHistory.constBegin(); it != remoteHistory.constEnd(); ++it)
            managerText += QStringLiteral("\n[Remote source %1; events are untrusted]\n").arg(++number) +
                           it.value().detailed;
        if (rejectedRemoteEvents)
            managerText += QStringLiteral("[Remote events dropped because the source limit was reached: %1]\n")
                               .arg(rejectedRemoteEvents);
        exported = exportedStandaloneSequences;
    }
    QVector<StandaloneSnapshot> snapshots;
    QStringList omitted;
    int directoryFd = -1;
    if (!collectStandaloneSnapshots(true, &snapshots, &omitted, &directoryFd, error)) return false;
    bool exportPartial = !omitted.isEmpty();
    QMap<QString, quint64> exportedThrough;
    QSet<QString> completed;
    const QString text = composeDetailedReport(managerText, snapshots, omitted, exported, &exportedThrough,
                                               &completed, &exportPartial);
    for (const StandaloneSnapshot &snapshot : snapshots)
        if (snapshot.dropped) exportPartial = true;
    if (partial) *partial = exportPartial;

    if (!writeText(text, path, error)) {
        for (StandaloneSnapshot &snapshot : snapshots) {
            if (snapshot.lockFd >= 0) {
                ::flock(snapshot.lockFd, LOCK_UN);
                ::close(snapshot.lockFd);
            }
        }
        if (directoryFd >= 0) ::close(directoryFd);
        return false;
    }

    {
        QMutexLocker lock(&mutex);
        for (auto it = exportedThrough.constBegin(); it != exportedThrough.constEnd(); ++it)
            exportedStandaloneSequences.insert(it.key(), it.value());
        if (!exportedThrough.isEmpty()) changed();
    }
    if (!exportedThrough.isEmpty() && !storagePath.isEmpty()) {
        if (storageWorker.thread.joinable()) storageWorker.thread.join();
        flushSnapshot();
        if (storageWorker.thread.joinable()) storageWorker.thread.join();
        QMutexLocker lock(&mutex);
        if (!storageError.isEmpty() && cleanupWarning)
            *cleanupWarning = QCoreApplication::translate(
                "ErrorLog", "Export succeeded, but the standalone export cursor could not be saved.");
    }

    QStringList cleanupErrors;
    QSet<QString> removedInstances;
    for (StandaloneSnapshot &snapshot : snapshots) {
        QString issue;
        if (completed.contains(snapshot.instance)) {
            if (directoryFd >= 0 &&
                removeStandaloneFile(directoryFd, snapshot.fileName, &issue, &snapshot))
                removedInstances.insert(snapshot.instance);
            else
                cleanupErrors.append(QStringLiteral("%1: %2").arg(snapshot.fileName, issue));
        }
        if (snapshot.lockFd >= 0) {
            ::flock(snapshot.lockFd, LOCK_UN);
            ::close(snapshot.lockFd);
            snapshot.lockFd = -1;
        }
    }
    bool directorySynced = true;
    if (directoryFd >= 0) {
        if (::fsync(directoryFd) < 0) {
            directorySynced = false;
            cleanupErrors.append(QStringLiteral("Could not sync standalone snapshot cleanup."));
        }
        ::close(directoryFd);
    }
    if (directorySynced && !removedInstances.isEmpty()) {
        {
            QMutexLocker lock(&mutex);
            for (const QString &instance : removedInstances)
                exportedStandaloneSequences.remove(instance);
            changed();
        }
        if (!storagePath.isEmpty()) {
            if (storageWorker.thread.joinable()) storageWorker.thread.join();
            flushSnapshot();
            if (storageWorker.thread.joinable()) storageWorker.thread.join();
        }
    }
    if (!cleanupErrors.isEmpty() && cleanupWarning) {
        if (!cleanupWarning->isEmpty()) *cleanupWarning += QLatin1Char(' ');
        *cleanupWarning += QCoreApplication::translate(
            "ErrorLog", "Export succeeded, but some organization snapshots could not be removed.");
    }
    return true;
}

bool ErrorLog::clearSavedLogs(int &removed, bool includeExports)
{
    removed = 0;
    bool ok = true;
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (includeExports && documents.isEmpty()) {
        ok = false;
    } else if (includeExports) {
        const QString root = QFileInfo(documents).canonicalFilePath();
        if (root.isEmpty()) {
            ok = false;
        } else {
            const QString target = QDir(root).filePath(QLatin1String(ExportDirectoryName));
            const int fd = ::open(QFile::encodeName(target).constData(),
                                  O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (fd >= 0) {
                const QStringList logs = QDir(target).entryList(
                    QStringList() << QStringLiteral("AndroidCompatibilityLayer-*.txt")
                                  << QStringLiteral("StandaloneDiagnostic-*.txt")
                                  << QStringLiteral("StandaloneDiagnostic-*.txt.scene-counts"),
                    QDir::Files | QDir::NoSymLinks);
                for (const QString &log : logs) {
                    const QByteArray name = QFile::encodeName(log);
                    struct stat status;
                    if (::fstatat(fd, name.constData(), &status, AT_SYMLINK_NOFOLLOW) != 0) {
                        if (errno != ENOENT) ok = false;
                    } else if (S_ISREG(status.st_mode)) {
                        if (::unlinkat(fd, name.constData(), 0) == 0) ++removed;
                        else if (errno != ENOENT) ok = false;
                    }
                }
                ::close(fd);
            } else if (errno != ENOENT) {
                ok = false;
            }
        }
    }

    QString sharedPath;
    {
        QMutexLocker lock(&mutex);
        sharedPath = sharedStandaloneDirectory;
        if (!sharedStandaloneError.isEmpty()) ok = false;
    }
    if (!sharedPath.isEmpty()) {
        const int sharedFd = ::open(QFile::encodeName(sharedPath).constData(),
                                    O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (sharedFd >= 0) {
            QVector<QString> snapshots;
            QString listError;
            if (!standaloneSnapshotNames(sharedFd, &snapshots, &listError)) ok = false;
            if (snapshots.size() > MaxStandaloneSnapshots) {
                snapshots.resize(MaxStandaloneSnapshots);
                ok = false;
            }
            for (const QString &name : snapshots) {
                QString issue;
                const int lockFd = lockStandaloneSnapshot(sharedFd, name, &issue);
                if (lockFd < 0) {
                    ok = false;
                    continue;
                }
                if (removeStandaloneFile(sharedFd, name, &issue)) ++removed;
                else ok = false;
                ::flock(lockFd, LOCK_UN);
                ::close(lockFd);
            }
            if (::fsync(sharedFd) < 0) ok = false;
            ::close(sharedFd);
        } else if (errno != ENOENT) {
            ok = false;
        }
    }
    return ok;
}

bool ErrorLog::startCollector(QString *error)
{
    const bool started = MemoryLogBus::startServer(
        [](const QString &identity, const QString &source, const QString &message, bool isError, quint64 dropped) {
            QMutexLocker lock(&mutex);
            if (!memoryDetailedEnabled || memoryDetailedPaused) return;
            if (!remoteHistory.contains(identity) && remoteHistory.size() >= MaxRemoteClients) {
                const quint64 available = std::numeric_limits<quint64>::max() - rejectedRemoteEvents;
                const quint64 count = message.isEmpty() ? dropped
                    : dropped == std::numeric_limits<quint64>::max() ? dropped : dropped + 1;
                rejectedRemoteEvents += qMin(available, count);
                changed();
                return;
            }
            RemoteHistory &history = remoteHistory[identity];
            changed();
            const QString time = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
            if (dropped) {
                const QString note = QStringLiteral("[%1 UTC] [Remote log events dropped: %2]\n").arg(time).arg(dropped);
                appendBounded(&history.safe, note, MaxRemoteSafe, JournalTruncated);
                appendBounded(&history.detailed, note, MaxRemoteDetailed, DetailedTruncated);
            }
            if (message.isEmpty()) return;
            const QString safe = safeEvent(source, message, isError);
            if (!safe.isEmpty())
                appendBounded(&history.safe, QStringLiteral("[%1 UTC] %2\n").arg(time, safe),
                              MaxRemoteSafe, JournalTruncated);
            appendBounded(&history.detailed, QStringLiteral("[%1 UTC] [%2] %3\n").arg(time, source, message),
                          MaxRemoteDetailed, DetailedTruncated);
        },
        []() {
            QMutexLocker lock(&mutex);
            return memoryDetailedEnabled.load(std::memory_order_relaxed) &&
                !memoryDetailedPaused.load(std::memory_order_relaxed);
        }, error);
    if (!started) {
        {
            QMutexLocker lock(&mutex);
            storageError = QStringLiteral("Log collector unavailable; automatic storage is disabled.");
        }
        record(QStringLiteral("IPC"), QStringLiteral("Remote log collector unavailable"), true);
    }
    return started;
}

bool ErrorLog::startForwarding(QString *error)
{
    bool sendAppend = true;
    {
        QMutexLocker lock(&mutex);
        sendAppend = !standaloneSnapshotMode;
    }
    if (!MemoryLogBus::startClient(error, sendAppend)) return false;
    return true;
}

bool ErrorLog::setStandaloneSnapshotRoot(const QString &sharedRoot, QString *error, bool manageCaptureState)
{
    if (error) error->clear();
    QString path;
    int fd = -1;
    QString issue;
    if (!openStandaloneDirectory(sharedRoot, true, &path, &fd, &issue)) {
        QMutexLocker lock(&mutex);
        sharedStandaloneDirectory.clear();
        sharedStandaloneError = issue;
        if (error) *error = issue;
        return false;
    }
    ::close(fd);
    if (manageCaptureState && !writeStandaloneCaptureState(
            path, memoryDetailedEnabled.load(std::memory_order_relaxed), &issue)) {
        QMutexLocker lock(&mutex);
        sharedStandaloneDirectory.clear();
        sharedStandaloneError = issue;
        manageStandaloneCaptureState = false;
        if (error) *error = issue;
        return false;
    }
    {
        QMutexLocker lock(&mutex);
        sharedStandaloneDirectory = path;
        sharedStandaloneError.clear();
        manageStandaloneCaptureState = manageCaptureState;
    }
    return true;
}

bool ErrorLog::startStandaloneSnapshots(const QString &sharedRoot, const QString &applicationId,
                                        QString *error)
{
    if (!error) return false;
    error->clear();
    {
        QMutexLocker lock(&mutex);
        if (standaloneWriter.active) {
            *error = QStringLiteral("Standalone snapshot service is already running.");
            return false;
        }
    }
    QString issue;
    const bool rootReady = setStandaloneSnapshotRoot(sharedRoot, &issue);
    const bool validApplication = validStandaloneApplicationId(applicationId);
    {
        QMutexLocker lock(&mutex);
        standaloneSnapshotMode = true;
        standaloneWriter.active = true;
        standaloneWriter.directory = rootReady ? sharedStandaloneDirectory : QString();
        standaloneWriter.instance = newStandaloneInstanceId();
        standaloneWriter.applicationId = applicationId;
        standaloneWriter.error = rootReady ? QString() : issue;
        if (!validApplication)
            standaloneWriter.error = QStringLiteral("Standalone application identity is invalid.");
    }
    if (!rootReady || !validApplication) {
        *error = standaloneSnapshotError();
        return false;
    }
    if (!QCoreApplication::instance()) {
        *error = QStringLiteral("Standalone snapshot service is unavailable.");
        QMutexLocker lock(&mutex);
        standaloneWriter.error = *error;
        return false;
    }
    QTimer *timer = new QTimer(QCoreApplication::instance());
    timer->setInterval(2000);
    QObject::connect(timer, &QTimer::timeout, timer, []() {
        if (standaloneSnapshotBusy.load(std::memory_order_acquire)) return;
        if (standaloneSnapshotWorker.thread.joinable()) standaloneSnapshotWorker.thread.join();
        standaloneSnapshotBusy.store(true, std::memory_order_release);
        standaloneSnapshotWorker.thread = std::thread([]() {
            flushStandaloneWriter();
            standaloneSnapshotBusy.store(false, std::memory_order_release);
        });
    });
    QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, []() {
        finishCoreChannel();
        ErrorLog::flushStandaloneSnapshots();
    });
    timer->start();
    return true;
}

bool ErrorLog::flushStandaloneSnapshots()
{
    if (standaloneSnapshotWorker.thread.joinable()) standaloneSnapshotWorker.thread.join();
    return flushStandaloneWriter();
}

QString ErrorLog::standaloneSnapshotError()
{
    QMutexLocker lock(&mutex);
    return standaloneWriter.error.isEmpty() ? sharedStandaloneError : standaloneWriter.error;
}

bool ErrorLog::startPersistence(const QString &privateRoot, QString *error)
{
    if (!error) return false;
    error->clear();
    auto fail = [error](const QString &message) {
        *error = message;
        QMutexLocker lock(&mutex);
        storageError = message;
        return false;
    };
    if (!QCoreApplication::instance() || privateRoot.isEmpty() || !storagePath.isEmpty())
        return fail(QStringLiteral("Private log storage is unavailable."));
    if (!QDir().mkpath(privateRoot))
        return fail(QStringLiteral("Cannot create the private application directory."));
    const QFileInfo root(privateRoot);
    if (!root.isDir() || root.isSymLink() || root.canonicalFilePath().isEmpty())
        return fail(QStringLiteral("Invalid private application directory."));
    const QString folder = QDir(root.canonicalFilePath()).filePath(QStringLiteral("diagnostic-log"));
    const QByteArray nativeFolder = QFile::encodeName(folder);
    if (::mkdir(nativeFolder.constData(), 0700) < 0 && errno != EEXIST)
        return fail(QString::fromLocal8Bit(std::strerror(errno)));
    struct stat status;
    if (::lstat(nativeFolder.constData(), &status) < 0 || !S_ISDIR(status.st_mode) ||
        status.st_uid != ::geteuid() || (status.st_mode & (S_IRWXG | S_IRWXO)))
        return fail(QStringLiteral("Private log directory has unsafe ownership or permissions."));
    const QString path = QDir(folder).filePath(QStringLiteral("manager-state-v1.dat"));
    const QByteArray nativePath = QFile::encodeName(path);
    Snapshot old;
    if (::lstat(nativePath.constData(), &status) == 0) {
        if (!S_ISREG(status.st_mode) || status.st_uid != ::geteuid() || status.st_nlink != 1 ||
            (status.st_mode & (S_IRWXG | S_IRWXO)))
            return fail(QStringLiteral("Log snapshot has unsafe ownership or permissions."));
        if (!loadSnapshot(path, &old, error)) return fail(*error);
        QMutexLocker lock(&mutex);
        memoryDetailedEnabled = old.detailedEnabled;
        if (old.detailedEnabled) {
            memoryHistory = old.history;
            memoryDetailed = old.detailed;
            remoteHistory = old.remote;
            rejectedRemoteEvents = old.rejected;
        }
        exportedStandaloneSequences = old.standaloneExported;
        changed();
    } else if (errno != ENOENT) {
        return fail(QString::fromLocal8Bit(std::strerror(errno)));
    }
    storagePath = path;
    QTimer *timer = new QTimer(QCoreApplication::instance());
    timer->setInterval(5000);
    QObject::connect(timer, &QTimer::timeout, timer, []() { flushSnapshot(); });
    QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, []() {
        finishCoreChannel();
        if (storageWorker.thread.joinable()) storageWorker.thread.join();
        flushSnapshot();
        if (storageWorker.thread.joinable()) storageWorker.thread.join();
    });
    timer->start();
    return true;
}

QString ErrorLog::persistenceError()
{
    QMutexLocker lock(&mutex);
    return storageError;
}

bool ErrorLog::startStandaloneDiagnosticFile(QString *path, QString *error)
{
    if (path) path->clear();
    if (!path || !error) return false;
    error->clear();
    if (!QCoreApplication::instance() || !standaloneFilePath.isEmpty()) {
        *error = QStringLiteral("Standalone diagnostic file is unavailable.");
    } else {
        if (!writeText(reportHeader(), path, error, true)) {
            QMutexLocker lock(&mutex);
            standaloneFileError = *error;
            return false;
        }
        standaloneFilePath = *path;
        QTimer *timer = new QTimer(QCoreApplication::instance());
        timer->setInterval(5000);
        QObject::connect(timer, &QTimer::timeout, timer, []() { flushStandaloneFile(); });
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, []() {
            finishCoreChannel();
            if (standaloneFileWorker.thread.joinable()) standaloneFileWorker.thread.join();
            flushStandaloneFile();
            if (standaloneFileWorker.thread.joinable()) standaloneFileWorker.thread.join();
        });
        timer->start();
        return true;
    }
    QMutexLocker lock(&mutex);
    standaloneFileError = *error;
    return false;
}

QString ErrorLog::standaloneDiagnosticFileError()
{
    QMutexLocker lock(&mutex);
    return standaloneFileError;
}

namespace {
struct CorePartial {
    QByteArray text;
    quint32 total;
    int level;
    bool accepted;
    std::chrono::steady_clock::time_point updated;
};

void wakeCoreConsumer()
{
    const char wake = 1;
    if (::send(coreChannel.wakeSender, &wake, 1, MSG_DONTWAIT | MSG_NOSIGNAL) < 0 &&
        errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
        std::fprintf(stderr, "Error log channel wake failed: %s\n", std::strerror(errno));
}

void drainCoreMessages()
{
    char wake[256];
    while (::recv(coreChannel.wakeReceiver, wake, sizeof(wake), MSG_DONTWAIT) > 0) {}
    std::deque<CoreMessage> batch;
    bool remaining;
    {
        std::lock_guard<std::mutex> lock(coreChannel.mutex);
        for (int i = 0; i < 256 && !coreChannel.pending.empty(); ++i) {
            coreChannel.bytes -= size_t(coreChannel.pending.front().text.size()) + 32;
            batch.push_back(std::move(coreChannel.pending.front()));
            coreChannel.pending.pop_front();
        }
        remaining = !coreChannel.pending.empty();
    }
    if (remaining) wakeCoreConsumer();
    for (const CoreMessage &message : batch)
        ErrorLog::record(QStringLiteral("Android"), QString::fromUtf8(message.text),
                         message.level >= MEGLER_LOG_ERROR);
}

void receiveCoreMessages()
{
    std::unordered_map<quint32, CorePartial> partials;
    for (;;) {
        pollfd fd = {coreReceiver, POLLIN, 0};
        const int ready = ::poll(&fd, 1, coreChannel.stop.load(std::memory_order_relaxed) ? 0 : 250);
        if (ready == 0 && coreChannel.stop.load(std::memory_order_relaxed)) break;
        if (ready > 0 && !(fd.revents & POLLIN) && (fd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            std::fputs("Error log channel receiver closed unexpectedly.\n", stderr);
            break;
        }
        if (ready > 0 && (fd.revents & POLLIN)) {
            char packet[4096];
            const ssize_t count = ::recv(coreReceiver, packet, sizeof(packet), MSG_DONTWAIT | MSG_TRUNC);
            if (count == 0 && coreChannel.stop.load(std::memory_order_relaxed)) break;
            if (count < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                std::fprintf(stderr, "Error log channel read failed: %s\n", std::strerror(errno));
                break;
            }
            if (count > ssize_t(sizeof(packet))) coreDropped.fetch_add(1, std::memory_order_relaxed);
            if (count >= ssize_t(sizeof(CorePacket)) && count <= ssize_t(sizeof(packet))) {
                CorePacket header;
                std::memcpy(&header, packet, sizeof(header));
                const int payload = int(count - sizeof(header));
                auto it = partials.find(header.id);
                if (header.abort) {
                    if (it != partials.end()) {
                        if (it->second.accepted) {
                            std::lock_guard<std::mutex> lock(coreChannel.mutex);
                            coreChannel.bytes -= size_t(it->second.total) + 32;
                            coreIncomplete.fetch_add(1, std::memory_order_relaxed);
                        }
                        partials.erase(it);
                    }
                    continue;
                }
                if (it == partials.end() && header.offset == 0 &&
                    header.total <= MaxCoreQueueBytes && size_t(payload) <= header.total) {
                    bool accepted;
                    {
                        std::lock_guard<std::mutex> lock(coreChannel.mutex);
                        const size_t cost = size_t(header.total) + 32;
                        accepted = cost <= MaxCoreQueueBytes - coreChannel.bytes;
                        if (accepted) coreChannel.bytes += cost;
                    }
                    CorePartial partial{QByteArray(), header.total, header.level, accepted,
                                        std::chrono::steady_clock::now()};
                    if (accepted) partial.text.reserve(int(header.total));
                    it = partials.emplace(header.id, std::move(partial)).first;
                }
                if (it == partials.end()) continue;
                CorePartial &partial = it->second;
                if (header.total != partial.total || header.level != partial.level ||
                    header.offset > header.total || size_t(payload) > header.total - header.offset ||
                    (partial.accepted && header.offset != quint32(partial.text.size()))) {
                    if (partial.accepted) {
                        std::lock_guard<std::mutex> lock(coreChannel.mutex);
                        coreChannel.bytes -= size_t(partial.total) + 32;
                        coreDropped.fetch_add(1, std::memory_order_relaxed);
                    }
                    partials.erase(it);
                    continue;
                }
                partial.updated = std::chrono::steady_clock::now();
                if (partial.accepted) partial.text.append(packet + sizeof(header), payload);
                if (header.offset + quint32(payload) == header.total) {
                    if (partial.accepted) {
                        {
                            std::lock_guard<std::mutex> lock(coreChannel.mutex);
                            coreChannel.pending.push_back(CoreMessage{partial.level, std::move(partial.text)});
                        }
                        wakeCoreConsumer();
                    } else coreDropped.fetch_add(1, std::memory_order_relaxed);
                    partials.erase(it);
                }
            }
        } else if (ready < 0 && errno != EINTR) {
            std::fprintf(stderr, "Error log channel poll failed: %s\n", std::strerror(errno));
            break;
        }
        const auto now = std::chrono::steady_clock::now();
        for (auto it = partials.begin(); it != partials.end();) {
            if (now - it->second.updated < std::chrono::seconds(30)) {
                ++it;
                continue;
            }
            if (it->second.accepted) {
                std::lock_guard<std::mutex> lock(coreChannel.mutex);
                coreChannel.bytes -= size_t(it->second.total) + 32;
            }
            it = partials.erase(it);
        }
    }
    for (const auto &partial : partials) {
        if (partial.second.accepted) {
            std::lock_guard<std::mutex> lock(coreChannel.mutex);
            coreChannel.bytes -= size_t(partial.second.total) + 32;
            coreIncomplete.fetch_add(1, std::memory_order_relaxed);
        }
    }
}

void reportCoreLosses()
{
    const unsigned int dropped = coreDropped.exchange(0, std::memory_order_relaxed);
    if (dropped)
        ErrorLog::record(QStringLiteral("Android"),
                         QStringLiteral("Android log channel: %1 events dropped").arg(dropped), false);
    const unsigned int incomplete = coreIncomplete.exchange(0, std::memory_order_relaxed);
    if (incomplete)
        ErrorLog::record(QStringLiteral("Android"),
                         QStringLiteral("Android log channel: %1 incomplete events discarded").arg(incomplete),
                         false);
}

void finishCoreChannel()
{
    if (!coreChannel.worker.joinable()) return;
    if (::shutdown(coreSender, SHUT_WR) < 0)
        std::fprintf(stderr, "Error log channel shutdown failed: %s\n", std::strerror(errno));
    coreChannel.stop.store(true, std::memory_order_relaxed);
    coreChannel.worker.join();
    for (;;) {
        drainCoreMessages();
        std::lock_guard<std::mutex> lock(coreChannel.mutex);
        if (coreChannel.pending.empty()) break;
    }
    reportCoreLosses();
}
}

bool ErrorLog::startCoreChannel(QString *error)
{
    if (error) error->clear();
    if (coreSender >= 0) return true;
    int sockets[2];
    if (::socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, sockets) < 0) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }
    int wake[2];
    if (::socketpair(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0, wake) < 0) {
        if (error) *error = QString::fromLocal8Bit(std::strerror(errno));
        ::close(sockets[0]);
        ::close(sockets[1]);
        return false;
    }
    coreSender = sockets[0];
    coreReceiver = sockets[1];
    coreChannel.wakeSender = wake[0];
    coreChannel.wakeReceiver = wake[1];
    try {
        coreChannel.worker = std::thread(receiveCoreMessages);
    } catch (const std::system_error &failure) {
        if (error) *error = QString::fromLocal8Bit(failure.what());
        ::close(coreSender);
        ::close(coreReceiver);
        ::close(coreChannel.wakeSender);
        ::close(coreChannel.wakeReceiver);
        coreSender = coreReceiver = coreChannel.wakeSender = coreChannel.wakeReceiver = -1;
        return false;
    }
    QSocketNotifier *notifier = new QSocketNotifier(coreChannel.wakeReceiver, QSocketNotifier::Read);
    QObject::connect(notifier, &QSocketNotifier::activated, notifier, [](int) { drainCoreMessages(); });
    QTimer *lossTimer = new QTimer(notifier);
    lossTimer->setInterval(250);
    QObject::connect(lossTimer, &QTimer::timeout, notifier, []() {
        drainCoreMessages();
        reportCoreLosses();
    });
    QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, notifier,
                     []() { finishCoreChannel(); });
    lossTimer->start();
    return true;
}

void ErrorLog::sendCoreLine(int level, const char *line)
{
    if (coreSender < 0 || !line) return;
    const int savedErrno = errno;
    size_t length = 0;
    while (length <= MaxCoreQueueBytes && line[length]) ++length;
    if (length > MaxCoreQueueBytes) {
        coreDropped.fetch_add(1, std::memory_order_relaxed);
        errno = savedErrno;
        return;
    }
    const quint32 id = coreChannel.nextId.fetch_add(1, std::memory_order_relaxed);
    size_t offset = 0;
    do {
        const size_t chunk = qMin(length - offset, size_t(4096 - sizeof(CorePacket)));
        CorePacket header{id, quint32(offset), quint32(length), level, 0};
        iovec parts[2] = {{&header, sizeof(header)}, {const_cast<char *>(line + offset), chunk}};
        msghdr message = {};
        message.msg_iov = parts;
        message.msg_iovlen = 2;
        ssize_t sent;
        do {
            sent = ::sendmsg(coreSender, &message, MSG_DONTWAIT | MSG_NOSIGNAL);
        } while (sent < 0 && errno == EINTR);
        if (sent < 0) {
            coreDropped.fetch_add(1, std::memory_order_relaxed);
            header.abort = 1;
            ::send(coreSender, &header, sizeof(header), MSG_DONTWAIT | MSG_NOSIGNAL);
            break;
        }
        offset += chunk;
    } while (offset < length);
    errno = savedErrno;
}
