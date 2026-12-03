#ifndef MG_DVM_FRAME_TRACE_H
#define MG_DVM_FRAME_TRACE_H

#include "mg_dvm_internal.h"

#define MG_FRAME_STACK_DEPTH 12

typedef struct {
    u64 wall, cpu, waited, blocked, host, present, text_calls;
    /* The thread's scheduling counts (mg_thread_sched_read); has_sched false where the host has none. */
    mg_thread_sched sched;
    bool has_sched;
} mg_frame_clock;

typedef struct {
    const mg_dvm_method *methods[MG_FRAME_STACK_DEPTH];
    u32 pcs[MG_FRAME_STACK_DEPTH];
    u64 at, resumed;
    int count;
} mg_frame_stack;

/* The sampler never reads a live frame chain without suspending its owner. */
bool mg_dvm_frame_stack_sample(const mg_dvm_thread *target, mg_frame_stack *out);
void mg_dvm_frame_trace_mark(int phase, const mg_frame_clock *now);
void mg_dvm_frame_trace_poll(const mg_dvm_thread *target);

#endif
