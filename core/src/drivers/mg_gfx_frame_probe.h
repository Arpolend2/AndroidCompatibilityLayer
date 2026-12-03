#ifndef MG_GFX_FRAME_PROBE_H
#define MG_GFX_FRAME_PROBE_H

#include "../mg_base.h"

#define MG_GFX_FRAME_PROBE_CAPACITY 16
#define MG_GFX_FRAME_PROBE_SLOW_NS UINT64_C(50000000)

enum mg_gfx_frame_phase {
    MG_GFX_FRAME_SETUP, MG_GFX_FRAME_END_RECORD, MG_GFX_FRAME_PREPARE,
    MG_GFX_FRAME_SNAPSHOT, MG_GFX_FRAME_LOCK, MG_GFX_FRAME_BUSY,
    MG_GFX_FRAME_VALIDATE, MG_GFX_FRAME_PUBLISH, MG_GFX_FRAME_INLINE,
    MG_GFX_FRAME_PHASES
};

enum mg_gfx_frame_status {
    MG_GFX_FRAME_INVALID, MG_GFX_FRAME_QUEUED, MG_GFX_FRAME_SYNC, MG_GFX_FRAME_SNAPSHOT_INVALID
};

enum mg_gfx_render_status {
    MG_GFX_RENDER_NONE, MG_GFX_RENDER_SCENE_SUBMITTED, MG_GFX_RENDER_SCENE_REJECTED,
    MG_GFX_RENDER_BITMAP_DISPATCH, MG_GFX_RENDER_NO_PRESENTER,
    MG_GFX_RENDER_NOT_REQUESTED, MG_GFX_RENDER_HOST_CLOSING
};

typedef struct mg_gfx_frame_probe {
    /* Exclusive producer stages; inline contains, rather than adds to, the render record.
       A queued end_ns is the logical handoff boundary, immediately before unlocking the renderer. */
    u64 seq, start_ns, end_ns, cpu_ns;
    u64 phase_ns[MG_GFX_FRAME_PHASES];
    u64 nodes, bitmaps, bitmap_bytes, outline_bytes, root_bytes;
    u64 snapshot_lock_ns, snapshot_writer_ns, snapshot_settle_ns, snapshot_gpu_capture_ns;
    enum mg_gfx_frame_status status;
    bool cpu_ok;
} mg_gfx_frame_probe;

typedef struct mg_gfx_render_probe {
    u64 seq, producer_end_ns, start_ns, replay_end_ns, end_ns, cpu_ns;
    u64 log_start_ns, log_end_ns;
    enum mg_gfx_render_status status;
    bool cpu_ok;
} mg_gfx_render_probe;

typedef struct mg_gfx_frame_sample {
    mg_gfx_frame_probe producer;
    mg_gfx_render_probe previous, current;
} mg_gfx_frame_sample;

/* Access is serialized by the graphics render lock, including the drop count. */
typedef struct mg_gfx_frame_probe_buffer {
    mg_gfx_frame_sample samples[MG_GFX_FRAME_PROBE_CAPACITY];
    unsigned head, used;
    u64 dropped;
} mg_gfx_frame_probe_buffer;

static inline void mg_gfx_frame_probe_stamp(mg_gfx_frame_probe *probe, enum mg_gfx_frame_phase phase, u64 now)
{
    probe->phase_ns[phase] += now - probe->end_ns;
    probe->end_ns = now;
}

static inline u64 mg_gfx_render_dispatch_ns(const mg_gfx_render_probe *probe)
{
    return probe->producer_end_ns && probe->start_ns >= probe->producer_end_ns
        ? probe->start_ns - probe->producer_end_ns : 0;
}

static inline bool mg_gfx_frame_probe_cpu(u64 start, u64 end, u64 *duration)
{
    bool available = start && end >= start;
    *duration = available ? end - start : 0;
    return available;
}

/* This is nested inside dispatch, not another exclusive stage. */
static inline u64 mg_gfx_render_log_overlap_ns(const mg_gfx_render_probe *probe)
{
    u64 start = probe->producer_end_ns > probe->log_start_ns ? probe->producer_end_ns : probe->log_start_ns;
    u64 end = probe->start_ns < probe->log_end_ns ? probe->start_ns : probe->log_end_ns;
    return probe->producer_end_ns && end > start ? end - start : 0;
}

static inline bool mg_gfx_frame_sample_slow(const mg_gfx_frame_sample *sample)
{
    return sample->producer.end_ns - sample->producer.start_ns >= MG_GFX_FRAME_PROBE_SLOW_NS ||
        sample->current.end_ns - sample->current.start_ns >= MG_GFX_FRAME_PROBE_SLOW_NS ||
        mg_gfx_render_dispatch_ns(&sample->current) >= MG_GFX_FRAME_PROBE_SLOW_NS;
}

static inline bool mg_gfx_frame_probe_push(mg_gfx_frame_probe_buffer *buffer, const mg_gfx_frame_sample *sample)
{
    if (!mg_gfx_frame_sample_slow(sample)) return false;
    if (buffer->used == MG_GFX_FRAME_PROBE_CAPACITY) {
        ++buffer->dropped;
        return false;
    }
    buffer->samples[(buffer->head + buffer->used) % MG_GFX_FRAME_PROBE_CAPACITY] = *sample;
    ++buffer->used;
    return true;
}

static inline bool mg_gfx_frame_probe_pop(mg_gfx_frame_probe_buffer *buffer, mg_gfx_frame_sample *out)
{
    if (!buffer->used) return false;
    *out = buffer->samples[buffer->head];
    buffer->head = (buffer->head + 1) % MG_GFX_FRAME_PROBE_CAPACITY;
    --buffer->used;
    return true;
}

#endif
