/*
 * Where the process's processor time goes (run/mg_cpu.c, docs/PERFORMANCE.md): every thread the layer started, sampled at a
 * low rate, its time split by what it runs -- bytecode interpreted or compiled, the runtime's own work, the collector, the
 * JIT, the app's and the platform's native code, Megler's own code, graphics, Windows -- in a line of the log every 20 s.
 */
#ifndef MG_CPU_H
#define MG_CPU_H

#include "../mg_base.h"
#include "../host/mg_host.h"

/* The profile started with the app (mg_run.c), once a process: always, unless the flag no-cpu or MEGLER_CPU=off; denser
   under the flag cpu-profile or MEGLER_CPU=dense. */
void mg_cpu_start(void);

/* The runtime's record of a thread (dvm/mg_dvm_object.c, as a thread becomes one of the runtime's): what it does is read from it. */
void mg_cpu_java_thread(mg_thread *host, void *dvm_thread);

/*
 * The app's main thread (drivers/mg_java.c, as its sampler begins to watch it): where its native code ran, said apart every
 * window -- the modules its stopped pc was in (the app's libraries, Megler's own code, Windows'), and the places sampled most.
 */
void mg_cpu_main_thread(void *dvm_thread);

/*
 * The steps of an app's start, each said once, on the thread that takes it (the app's main thread): the startup's line at the
 * first frame says when each came and how the time to it went.
 */
enum {
    MG_CPU_RUNTIME,          /* the runtime started on libcore */
    MG_CPU_DEX,              /* the framework's and the app's DEX files registered */
    MG_CPU_NATIVES,          /* the framework's natives registered: megler.AppRunner.run is called */
    MG_CPU_MAIN,             /* AppRunner.run began (megler.Native.mainStarted) */
    MG_CPU_APP_MADE,         /* the Application begins to be made, attached and given its providers (megler.Native.startStep) */
    MG_CPU_ON_CREATE,        /* its onCreate begins */
    MG_CPU_ON_CREATE_DONE,   /* and has returned */
    MG_CPU_ACTIVITY,         /* the first activity is launched */
    MG_CPU_LAYOUT,           /* the first frame's measure and layout begin (the frame meter) */
    MG_CPU_DRAW,             /* its draw traversal begins */
    MG_CPU_FIRST_FRAME,      /* the first frame that drew has ended */
    MG_CPU_STEPS
};
void mg_cpu_mark(int step);
/* The run has ended (mg_run_ended, not for a crash): the last window and the whole run said, on the calling thread. */
void mg_cpu_end(void);

#endif /* MG_CPU_H */
