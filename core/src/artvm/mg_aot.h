/*
 * The app's code compiled ahead of time (artvm/mg_artvm.c, compile_app): what dex2oat is given by the phone's memory, the
 * compiles that their process's end cut off, counted, and the lighter compile after them, and the compile process's memory
 * said as it goes. Apart from mg_artvm.c, which is 32-bit ARM's alone, so that every host's tests try it.
 */
#ifndef MG_AOT_H
#define MG_AOT_H

#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------------------------------ the plan */

/*
 * What dex2oat is given (mg_aot_plan_for): its threads (-j), its heap's start and most (-Xms, -Xmx, MB), and a swap file for
 * the code it compiles (--swap-fd), which it takes for an app of 2 DEX files and 20 MB of DEX or more, or for any where
 * `swap_always` (the flag art-aot-swap-always: a test app's small compile tries it). `weak`: a phone of WEAK_PHONE_MB or
 * less. `physical`: the memory it went by, bytes (0: not known); `said`: where that came from ("the phone's", "the flag
 * art-aot-memory-<MB>'s").
 */
typedef struct mg_aot_plan {
    u32 threads;
    u32 heap_start_mb, heap_max_mb;
    bool swap, swap_always;
    bool weak;
    u64 physical;
    const char *said;
} mg_aot_plan;

/* A weak phone: 1.5 GB or less, as Windows counts it (the Lumia 650's 1 GB is 927 MB; the Lumia 930's 2 GB, 1.88 GB). */
#define MG_AOT_WEAK_PHONE_MB 1536u

/* The plan for a phone of `physical` bytes (0: not known, as a phone of more) with `cores` processors (0: not known). */
void mg_aot_plan_for(u64 physical, u32 cores, mg_aot_plan *out);
/*
 * The plan here: by the machine's memory (mg_mem_physical; the flag art-aot-memory-<MB> to try another's), then the flags
 * art-aot-threads-<n> (1 to 8) and art-aot-no-swap. Said in `said` (one clause, for the log).
 */
void mg_aot_plan_here(mg_aot_plan *out, char *said, size_t cap);

/* ------------------------------------------------------------------------------------- the cut-off compiles */

/*
 * Whether a stamp file's text (compile_app's .megler) says a compile began and never ended: its process ended during it --
 * ": started", ": started out of sight", ": started out of sight again", or the base compiled and its splits not ("; splits
 * started"). An unfinished compile of another APK's counts as well.
 */
bool mg_aot_stamp_cut(const char *text, size_t n);

/* How heavy the app's compile is: as the app's DEX and profile say (full), quickened only (light), or none any more. */
typedef enum { MG_AOT_FULL, MG_AOT_LIGHT, MG_AOT_NONE } mg_aot_level;

/* The light compile after this many cut off, and none after this many (two light ones cut off as well). */
#define MG_AOT_LIGHT_AFTER 2u
#define MG_AOT_NONE_AFTER 4u

/*
 * The level for an app whose compiles were cut off `cutoffs` times, by the flags art-aot-full and art-aot-light (`full`,
 * `light`; full wins); `why` says it, for the log (a literal).
 */
mg_aot_level mg_aot_level_for(u32 cutoffs, bool full, bool light, const char **why);

/* The app's count of cut-off compiles, kept in the file at `path` (beside its code); 0 where there is none. */
u32 mg_aot_cutoffs_read(const char *path);
bool mg_aot_cutoffs_write(const char *path, u32 cutoffs, const char *last);
/* Whether the last compile cut off was of an APK of `apk_size` bytes (its stamp, "apk <size> ...", said in the file). */
bool mg_aot_cutoffs_of_apk(const char *path, u64 apk_size);

/* ------------------------------------------------------------------------------------------ the census */

/* The compile process's memory at a moment (mg_aot_census_take). */
typedef struct mg_aot_census {
    double seconds;                    /* since the watch began */
    bool commit_said;                  /* the host says the process's commit (Windows) */
    u64 commit_private, commit_shared; /* the process's own, and of the sections it made ((u64)-1: not said) */
    bool peak_said;
    u64 commit_peak;                   /* the most of its own so far, as Windows keeps it */
    u64 limit;                         /* what Windows allows the app now (0: not said) */
    u64 anon, copies;                  /* the app's mappings committed: anonymous, and copies of files */
    u64 zero_mapped, zero_touched;     /* ART's spaces committed as touched: mapped so, and touched */
    u64 views_files, views_shm;        /* views of files and of shared memory: addresses, not commit */
    u32 shared_views;                  /* writable views of files made so far */
    u64 malloc_bytes;                  /* the app's malloc */
    char largest[700];                 /* the largest mappings (mg_mmap_census), or empty */
} mg_aot_census;

void mg_aot_census_take(mg_aot_census *c, bool largest);
/* The figure the peak goes by: the process's commit where the host says it, the layer's own count elsewhere. */
u64 mg_aot_census_figure(const mg_aot_census *c);
/* The census said in `out`: "the compile's memory <when>, <seconds> s in: ..." (`when`: "of com.spotify.music at its peak"). */
void mg_aot_census_say(char *out, size_t cap, const char *when, const mg_aot_census *c);

/*
 * The watch over a compile (compile_app's, compile_gms's): its census at its start said now, and then sampled every 100 ms
 * on a thread of its own until mg_aot_watch_end, which says it at its peak and at its end. `what`: which compile.
 */
void mg_aot_watch_begin(const char *what);
void mg_aot_watch_end(void);

#ifdef __cplusplus
}
#endif

#endif
