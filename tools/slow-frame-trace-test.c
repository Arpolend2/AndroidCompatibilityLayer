#include "../core/src/mg_core.h"
#include "../core/src/dvm/mg_dvm_frame_trace.h"
#include "../core/include/megler.h"

#include <stdio.h>

static int checks, failures, reports, stacks, intervals, breakdowns, layout_stacks, draw_stacks, sched_reports;
static char last_report[2048], last_sched[512];
static int budget_reports;
static char last_budget[1024];
static volatile i32 entered, release_frame, advance_draw, draw_entered;
static const mg_dvm_thread *target;
static bool worker_ok, contended_result, serial;
static unsigned expected_main = 1;
static bool background_gc_ok;
static u64 gc_begin, gc_end;

#define CHECK(x) do { checks++; if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); failures++; } } while (0)

static void capture(int level, const char *line, void *unused)
{
    (void)level;
    (void)unused;
    if (!strncmp(line, "slow frame: ", 12)) {
        reports++;
        mg_strlcpy(last_report, line, sizeof(last_report));
    } else if (!strncmp(line, "frame budget: ", 14)) {
        budget_reports++;
        mg_strlcpy(last_budget, line, sizeof(last_budget));
    } else if (!strncmp(line, "slow frame sched: ", 18)) {
        sched_reports++;
        mg_strlcpy(last_sched, line, sizeof(last_sched));
    } else if (!strncmp(line, "slow frame stack: ", 18)) {
        stacks++;
        layout_stacks += strstr(line, "phase=layout") != NULL;
        draw_stacks += strstr(line, "phase=draw") != NULL;
        CHECK(strstr(line, "phase=layout") != NULL || strstr(line, "phase=draw") != NULL);
        CHECK(strlen(line) < 1023);
        CHECK(strstr(line, "frames=12 from=") != NULL);
        if (strstr(line, "from=0:")) {
            CHECK(strstr(line, "t/SlowFrame.hold") != NULL);
            CHECK(strstr(line, "t/SlowFrame.inner") != NULL);
        } else {
            CHECK(strstr(line, "t/SlowFrame.recurse") != NULL);
        }
    } else if (!strncmp(line, "gc interval: ", 13)) {
        char mode[32];
        unsigned long long request, stop, stopped, resumed, unlocked;
        unsigned ok;
        int n = sscanf(line, "gc interval: mode=%31s request_ns=%llu stop_begin_ns=%llu stopped_ns=%llu resumed_ns=%llu heap_unlocked_ns=%llu ok=%u",
                       mode, &request, &stop, &stopped, &resumed, &unlocked, &ok);
        CHECK(n == 7);
        if (n != 7) return;
        CHECK(request <= stop && stop <= stopped && stopped <= resumed && resumed <= unlocked);
        CHECK(ok == 1);
        if (!strcmp(mode, "stw")) {
            gc_begin = request;
            gc_end = unlocked;
        }
        intervals++;
    } else if (!strncmp(line, "gc breakdown: ", 14)) {
        unsigned long long request;
        unsigned collector, main, roots, graph, cpu_available, wait_available;
        double root_wall, root_cpu, graph_wall, graph_cpu, other_roots, stacks_wall;
        int n = sscanf(line, "gc breakdown: request_ns=%llu collector_id=%u main=%u root_segments=%u root_wall_sum_ms=%lf"
                       " root_cpu_sum_ms=%lf graph_segments=%u graph_wall_sum_ms=%lf graph_cpu_sum_ms=%lf"
                       " other_roots_ms=%lf stacks_ms=%lf cpu_available=%u wait_available=%u",
                       &request, &collector, &main, &roots, &root_wall, &root_cpu, &graph,
                       &graph_wall, &graph_cpu, &other_roots, &stacks_wall, &cpu_available, &wait_available);
        CHECK(n == 13);
        if (n != 13) return;
        CHECK(request == gc_begin && collector > 0 && main == expected_main);
        CHECK(roots > 0 && graph > 0 && root_wall >= 0 && graph_wall >= 0);
        if (serial) CHECK(roots == 1);
        CHECK(root_cpu >= 0 && graph_cpu >= 0 && other_roots >= 0 && stacks_wall >= 0);
        CHECK(cpu_available <= 1 && wait_available == 0);
        CHECK(strlen(line) < 1023);
        breakdowns++;
    }
}

static mg_frame_clock point(u64 wall, u64 cpu)
{
    mg_frame_clock p;
    memset(&p, 0, sizeof(p));
    p.wall = wall;
    p.cpu = cpu;
    return p;
}

static void synthetic(u64 at, u64 length)
{
    mg_frame_clock p = point(at, 1000000);
    mg_dvm_frame_trace_mark(1, &p);
    p.wall += length;
    p.cpu += 1000000;
    mg_dvm_frame_trace_mark(3, &p);
}

static void deterministic(void)
{
    mg_frame_clock p = point(1000000000, 10000000);
    int before;
    synthetic(1, 49999999);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(reports == 0);
    CHECK(strstr(last_budget, "frames=1 over33ms=1 over50ms=0") != NULL);
    mg_dvm_frame_trace_mark(2, &p);
    mg_dvm_frame_trace_mark(3, &p);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(reports == 0);
    p.text_calls = 10;
    p.has_sched = true;
    p.sched.voluntary = 100;
    p.sched.involuntary = 7;
    p.sched.minor_faults = 1000;
    p.sched.major_faults = 1;
    mg_dvm_frame_trace_mark(1, &p);
    p.wall += 70000000;
    p.cpu += 5000000;
    p.waited = 30000000;
    p.text_calls = 16;
    p.sched.voluntary = 104;
    mg_dvm_frame_trace_mark(2, &p);
    p.wall += 20000000;
    p.cpu += 10000000;
    p.host = 4000000;
    p.present = 2000000;
    p.blocked = 3000000;
    p.text_calls = 20;
    p.sched.voluntary = 112;
    p.sched.involuntary = 10;
    p.sched.minor_faults = 1040;
    p.sched.major_faults = 3;
    mg_dvm_frame_trace_mark(3, &p);
    CHECK(reports == 0);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(reports == 1);
    CHECK(sched_reports == 1);
    CHECK(strstr(last_sched, " voluntary=12 involuntary=3 minor_faults=40 major_faults=2") != NULL);
    CHECK(strstr(last_report, "wall_ms=90.000 cpu_ms=15.000 cpu_available=1 layout_ms=70.000 draw_ms=20.000") != NULL);
    CHECK(strstr(last_report, "layout_cpu_ms=5.000 draw_cpu_ms=10.000 wait_ms=30.000 monitor_ms=3.000 host_ms=4.000 present_ms=2.000") != NULL);
    CHECK(strstr(last_report, "samples=0 missed=0 suppressed=0 probe_ms=0.000") != NULL);
    CHECK(strstr(last_report, "probe_ms=0.000 text_calls=10") != NULL);
    p = point(1200000000, 0);
    mg_dvm_frame_trace_mark(1, &p);
    p.wall += 50000000;
    mg_dvm_frame_trace_mark(3, &p);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(reports == 2);
    CHECK(sched_reports == 1);
    CHECK(strstr(last_report, "cpu_available=0 layout_ms=50.000 draw_ms=0.000") != NULL);
    synthetic(1300000000, 50000000);
    synthetic(1400000000, 50000000);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(reports == 2);
    CHECK(strstr(last_budget, "frames=2 over33ms=2 over50ms=0") != NULL);
    synthetic(7000000000, 50000000);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(reports == 3 && strstr(last_report, "suppressed=2") != NULL);
    before = reports;
    synthetic(13000000000ull, 50000000);
    synthetic(13100000000ull, 50000000);
    synthetic(19000000000ull, 50000000);
    synthetic(19100000000ull, 50000000);
    synthetic(25000000000ull, 50000000);
    mg_dvm_frame_trace_poll(NULL);
    mg_dvm_frame_trace_poll(NULL);
    mg_dvm_frame_trace_poll(NULL);
    mg_dvm_frame_trace_poll(NULL);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(reports == before + 4);
    synthetic(31000000000ull, 50000000);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(strstr(last_report, "suppressed=1") != NULL);
    before = budget_reports;
    synthetic(33000000000ull, 33000000);
    synthetic(34000000000ull, 33000001);
    synthetic(35000000000ull, 50000000);
    synthetic(39000000000ull, 50000001);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(budget_reports == before + 1);
    CHECK(strstr(last_budget, "frames=4 over33ms=3 over50ms=1") != NULL);
    CHECK(strstr(last_budget, "max_wall_ms=50.000 max_layout_ms=50.000 max_draw_ms=0.000") != NULL);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(budget_reports == before + 1);
}

static mg_frame_clock clock_now(void)
{
    mg_dvm_costs c;
    mg_frame_clock p;
    mg_dvm_thread_costs(&c);
    p = point(mg_time_monotonic_ns(), mg_thread_cpu_ns(NULL));
    p.waited = c.waited_ns;
    p.blocked = c.blocked_ns;
    return p;
}

static void hold(mg_jcall *call)
{
    mg_frame_clock p = clock_now();
    bool drawing = false;
    (void)call;
    target = mg_dvm_self();
    mg_dvm_frame_trace_mark(1, &p);
    mg_atomic_xchg(&entered, 1);
    while (!mg_atomic_add(&release_frame, 0)) {
        if (!drawing && mg_atomic_add(&advance_draw, 0)) {
            p = clock_now();
            mg_dvm_frame_trace_mark(2, &p);
            drawing = true;
            mg_atomic_xchg(&draw_entered, 1);
        }
        mg_sleep_ns(1000000);
    }
    p = clock_now();
    mg_dvm_frame_trace_mark(3, &p);
}

static void MG_HOSTCB worker(void *unused)
{
    char why[512];
    (void)unused;
    worker_ok = mg_dvm_call_static("t/SlowFrame", "outer", "()V", NULL, NULL);
    if (!worker_ok) fprintf(stderr, "fixture failed: %s\n", mg_dvm_describe_pending(why, sizeof(why)));
}

static void MG_HOSTCB contended(void *unused)
{
    mg_frame_stack stack;
    (void)unused;
    contended_result = mg_dvm_frame_stack_sample(target, &stack);
    mg_dvm_frame_trace_poll(target);
}

static void MG_HOSTCB background_gc(void *unused)
{
    mg_dvm_gc_result gc;
    (void)unused;
    background_gc_ok = mg_dvm_gc("background trace fixture", &gc);
}

static void runtime(void)
{
    static const mg_jhle natives[] = {
        { "t/SlowFrame", "hold", "()V", hold },
        { NULL, NULL, NULL, NULL }
    };
    mg_thread *thread, *probe;
    mg_frame_stack stack;
    mg_dvm_gc_result gc;
    unsigned long long run, id, start, draw, end;
    double wall, cpu;
    u64 deadline = mg_time_monotonic_ns() + 2000000000;
    int before = reports, i;
    bool native = false, inner = false, outer = false;
    mg_dvm_register(natives);
    thread = mg_thread_start(worker, NULL, 256 * 1024, "slow frame fixture");
    CHECK(thread != NULL);
    if (!thread) return;
    while (!mg_atomic_add(&entered, 0) && mg_time_monotonic_ns() < deadline) mg_sleep_ns(1000000);
    CHECK(mg_atomic_add(&entered, 0));
    if (mg_atomic_add(&entered, 0)) {
        CHECK(mg_dvm_frame_stack_sample(target, &stack));
        CHECK(stack.count == MG_FRAME_STACK_DEPTH && stack.resumed >= stack.at);
        for (i = 0; i < stack.count; i++) {
            native |= !strcmp(stack.methods[i]->name, "hold");
            inner |= !strcmp(stack.methods[i]->name, "inner");
            outer |= !strcmp(stack.methods[i]->name, "outer");
        }
        CHECK(native && inner && !outer);
        CHECK(!mg_dvm_frame_stack_sample(mg_dvm_self(), &stack));
        mg_sleep_ns(60000000);
        mg_dvm_lock();
        probe = mg_thread_start(contended, NULL, 64 * 1024, "contended trace");
        CHECK(probe != NULL);
        if (probe) mg_thread_join(probe);
        mg_dvm_unlock();
        CHECK(!contended_result);
        mg_sleep_ns(55000000);
        mg_dvm_frame_trace_poll(target);
        mg_atomic_xchg(&advance_draw, 1);
        deadline = mg_time_monotonic_ns() + 2000000000;
        while (!mg_atomic_add(&draw_entered, 0) && mg_time_monotonic_ns() < deadline) mg_sleep_ns(1000000);
        CHECK(mg_atomic_add(&draw_entered, 0));
        for (i = 0; i < 10; i++) {
            mg_sleep_ns(55000000);
            mg_dvm_frame_trace_poll(target);
        }
        mg_dvm_gc_main_thread();
        CHECK(mg_dvm_gc("slow trace fixture", &gc));
        CHECK(intervals > 0 && gc_end >= gc_begin);
        CHECK(breakdowns == 1);
    }
    mg_atomic_xchg(&release_frame, 1);
    mg_thread_join(thread);
    CHECK(worker_ok);
    mg_dvm_frame_trace_poll(NULL);
    CHECK(reports == before + 1);
    CHECK(stacks == 24 && layout_stacks == 3 && draw_stacks == 21);
    CHECK(strstr(last_report, "samples=8 missed=1") != NULL);
    i = sscanf(last_report, "slow frame: run_ns=%llu id=%llu start_ns=%llu draw_ns=%llu end_ns=%llu wall_ms=%lf cpu_ms=%lf",
               &run, &id, &start, &draw, &end, &wall, &cpu);
    CHECK(i == 7);
    if (i == 7) {
        CHECK(start < draw && draw <= end && gc_begin >= start && gc_end <= end);
        CHECK(cpu < wall / 2);
    }
    CHECK(!mg_dvm_frame_stack_sample(target, &stack));
    expected_main = 0;
    probe = mg_thread_start(background_gc, NULL, 256 * 1024, "background gc fixture");
    CHECK(probe != NULL);
    if (probe) {
        mg_thread_join(probe);
        CHECK(background_gc_ok && breakdowns == 2);
    }
}

int main(int argc, char **argv)
{
    if (argc != 2 && argc != 3) return 2;
    if (argc == 3) {
        megler_config config;
        memset(&config, 0, sizeof(config));
        config.data_dir = argv[2];
        serial = true;
        if (!megler_init(&config)) return 1;
    } else if (!mg_core_init()) return 1;
    if (!mg_dvm_start(NULL, 0) || !mg_dvm_add_dex_file(argv[1])) return 1;
    mg_log_set_sink(capture, NULL);
    deterministic();
    runtime();
    mg_log_set_sink(NULL, NULL);
    printf("%d checks, %d failures\n", checks, failures);
    return failures != 0;
}
