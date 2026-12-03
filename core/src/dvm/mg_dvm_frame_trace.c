#include "mg_dvm_internal.h"
#include "mg_dvm_frame_trace.h"

#include <stdio.h>

#define SLOW_NS 50000000ull
#define FRAME_BUDGET_NS 33000000ull
#define REPORT_NS 5000000000ull
#define TRACE_SAMPLES 8
#define TRACE_QUEUE 4
#define REPORT_LIMIT 2

typedef struct {
    mg_frame_stack stack;
    int phase;
} frame_sample;

typedef struct {
    u64 id, run, next_sample;
    mg_frame_clock point[3];
    frame_sample samples[TRACE_SAMPLES];
    u32 count, missed, suppressed;
    int phase;
} frame_trace;

typedef struct {
    u64 start, end, frames, over_budget, over50;
    u64 max_wall, max_layout, max_draw, max_host;
} frame_budget;

static mg_lock g_frame_trace_lock = MG_LOCK_INIT;
static struct {
    frame_trace current, queue[TRACE_QUEUE];
    u64 sequence, run, window;
    u32 read, queued, reports, suppressed;
    frame_budget budget;
} T;

static u64 delta(u64 end, u64 start) { return end >= start ? end - start : 0; }
static double ms(u64 ns) { return (double)ns / 1e6; }

void mg_dvm_frame_trace_mark(int phase, const mg_frame_clock *now)
{
    frame_trace *f = &T.current;
    mg_lock_acquire(&g_frame_trace_lock);
    if (phase == 1) {
        /* Samples are overwritten only when count advances; no need to clear their storage on every fast frame. */
        f->id = ++T.sequence;
        if (!T.run) T.run = now->wall;
        f->run = T.run;
        f->point[0] = *now;
        f->point[1] = *now;
        f->phase = 1;
        f->count = f->missed = 0;
        f->next_sample = now->wall + SLOW_NS;
    } else if (phase == 2 && f->phase == 1) {
        f->point[1] = *now;
        f->phase = 2;
    } else if (phase == 3 && f->phase) {
        u64 wall, layout, draw, host;
        frame_budget *budget = &T.budget;
        if (f->phase == 1) f->point[1] = *now;
        f->point[2] = *now;
        f->phase = 0;
        wall = delta(now->wall, f->point[0].wall);
        layout = delta(f->point[1].wall, f->point[0].wall);
        draw = delta(now->wall, f->point[1].wall);
        host = delta(now->host, f->point[0].host);
        if (!budget->frames) budget->start = f->point[0].wall;
        budget->end = now->wall;
        ++budget->frames;
        budget->over_budget += wall > FRAME_BUDGET_NS;
        budget->over50 += wall > SLOW_NS;
        if (wall > budget->max_wall) budget->max_wall = wall;
        if (layout > budget->max_layout) budget->max_layout = layout;
        if (draw > budget->max_draw) budget->max_draw = draw;
        if (host > budget->max_host) budget->max_host = host;
        if (delta(now->wall, f->point[0].wall) >= SLOW_NS) {
            if (!T.window || delta(now->wall, T.window) >= REPORT_NS) {
                T.window = now->wall;
                T.reports = 0;
            }
            if (T.reports < REPORT_LIMIT && T.queued < TRACE_QUEUE) {
                f->suppressed = T.suppressed;
                T.suppressed = 0;
                T.queue[(T.read + T.queued++) % TRACE_QUEUE] = *f;
                T.reports++;
            } else {
                T.suppressed++;
            }
        }
    }
    mg_lock_release(&g_frame_trace_lock);
}

static void frame_say(const frame_trace *f)
{
    const mg_frame_clock *a = &f->point[0], *b = &f->point[1], *c = &f->point[2];
    bool cpu = a->cpu && b->cpu && c->cpu && a->cpu <= b->cpu && b->cpu <= c->cpu;
    u64 probe = 0;
    u32 i;
    for (i = 0; i < f->count; i++) probe += delta(f->samples[i].stack.resumed, f->samples[i].stack.at);
    mg_info("slow frame: run_ns=%llu id=%llu start_ns=%llu draw_ns=%llu end_ns=%llu"
            " wall_ms=%.3f cpu_ms=%.3f cpu_available=%u layout_ms=%.3f draw_ms=%.3f"
            " layout_cpu_ms=%.3f draw_cpu_ms=%.3f wait_ms=%.3f monitor_ms=%.3f"
            " host_ms=%.3f present_ms=%.3f samples=%u missed=%u suppressed=%u probe_ms=%.3f"
            " text_calls=%llu",
            (unsigned long long)f->run, (unsigned long long)f->id,
            (unsigned long long)a->wall, (unsigned long long)b->wall, (unsigned long long)c->wall,
            ms(delta(c->wall, a->wall)), cpu ? ms(c->cpu - a->cpu) : 0.0, (unsigned)cpu,
            ms(delta(b->wall, a->wall)), ms(delta(c->wall, b->wall)),
            cpu ? ms(b->cpu - a->cpu) : 0.0, cpu ? ms(c->cpu - b->cpu) : 0.0,
            ms(delta(c->waited, a->waited)), ms(delta(c->blocked, a->blocked)),
            ms(delta(c->host, a->host)), ms(delta(c->present, a->present)),
            (unsigned)f->count, (unsigned)f->missed, (unsigned)f->suppressed, ms(probe),
            (unsigned long long)delta(c->text_calls, a->text_calls));
    /* Where the frame's time off the processor went: waits (I/O, locks, sleeps), preemption, and page faults. */
    if (a->has_sched && c->has_sched)
        mg_info("slow frame sched: run_ns=%llu id=%llu voluntary=%llu involuntary=%llu minor_faults=%llu major_faults=%llu",
                (unsigned long long)f->run, (unsigned long long)f->id,
                (unsigned long long)delta(c->sched.voluntary, a->sched.voluntary),
                (unsigned long long)delta(c->sched.involuntary, a->sched.involuntary),
                (unsigned long long)delta(c->sched.minor_faults, a->sched.minor_faults),
                (unsigned long long)delta(c->sched.major_faults, a->sched.major_faults));
    for (i = 0; i < f->count; i++) {
        const frame_sample *s = &f->samples[i];
        int first = 0;
        do {
            char line[1024];
            size_t used;
            int j;
            used = (size_t)snprintf(line, sizeof(line),
                "slow frame stack: run_ns=%llu id=%llu at_ns=%llu resumed_ns=%llu phase=%s frames=%d from=%d:",
                (unsigned long long)f->run, (unsigned long long)f->id,
                (unsigned long long)s->stack.at, (unsigned long long)s->stack.resumed,
                s->phase == 1 ? "layout" : "draw", s->stack.count, first);
            /* mg_logv has a 1024-byte line buffer. Four bounded names also fit at maximal IDs/timestamps. */
            for (j = first; j < s->stack.count && j < first + 4; j++) {
                const mg_dvm_method *m = s->stack.methods[j];
                used += (size_t)snprintf(line + used, sizeof(line) - used, " %.80s%s.%.60s%s@%u%s",
                    m->cls->name, strlen(m->cls->name) > 80 ? "..." : "",
                    m->name, strlen(m->name) > 60 ? "..." : "", (unsigned)s->stack.pcs[j],
                    m->flags & DVM_ACC_NATIVE ? "(native)" : "");
            }
            mg_info("%s", line);
            first = j;
        } while (first < s->stack.count);
    }
}

void mg_dvm_frame_trace_poll(const mg_dvm_thread *target)
{
    frame_trace ready;
    frame_budget budget = {0};
    mg_frame_stack sample;
    u64 id = 0, budget_run = 0, now = mg_time_monotonic_ns();
    int phase = 0;
    bool have_ready = false, sampled;
    mg_lock_acquire(&g_frame_trace_lock);
    if (T.budget.frames && delta(now, T.budget.start) >= REPORT_NS) {
        budget = T.budget;
        budget_run = T.run;
        memset(&T.budget, 0, sizeof(T.budget));
    }
    if (T.queued) {
        ready = T.queue[T.read];
        T.read = (T.read + 1) % TRACE_QUEUE;
        T.queued--;
        have_ready = true;
    }
    if (target && T.current.phase && now >= T.current.next_sample &&
            T.current.count < TRACE_SAMPLES &&
            (!T.window || delta(now, T.window) >= REPORT_NS || T.reports < REPORT_LIMIT)) {
        id = T.current.id;
        phase = T.current.phase;
        T.current.next_sample = now + SLOW_NS;
    }
    mg_lock_release(&g_frame_trace_lock);
    if (id && !mg_dvm_gc_busy()) {
        sampled = mg_dvm_frame_stack_sample(target, &sample);
        mg_lock_acquire(&g_frame_trace_lock);
        /* The frame or phase can end while the sampler takes the VM lock. Do not assign a later stack to it. */
        if (T.current.id == id && T.current.phase == phase) {
            if (sampled) {
                frame_sample *s = &T.current.samples[T.current.count++];
                s->stack = sample;
                s->phase = phase;
            } else {
                T.current.missed++;
            }
        }
        mg_lock_release(&g_frame_trace_lock);
    }
    if (have_ready) frame_say(&ready);
    if (budget.frames)
        mg_info("frame budget: run_ns=%llu start_ns=%llu end_ns=%llu frames=%llu over33ms=%llu over50ms=%llu"
                " max_wall_ms=%.3f max_layout_ms=%.3f max_draw_ms=%.3f max_host_ms=%.3f",
                (unsigned long long)budget_run,
                (unsigned long long)budget.start, (unsigned long long)budget.end,
                (unsigned long long)budget.frames, (unsigned long long)budget.over_budget,
                (unsigned long long)budget.over50, ms(budget.max_wall), ms(budget.max_layout),
                ms(budget.max_draw), ms(budget.max_host));
}
