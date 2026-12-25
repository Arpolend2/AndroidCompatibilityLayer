/*
 * fd_kmt.c — loi D3DKMT cho winsys freedreno (Mesa) tren Windows 10 Mobile ARM32,
 * KMD Qualcomm qcdxkm8996.sys (Adreno 530). Cai dat giao dien
 * third_party/mesa/src/freedreno/drm/d3dkmt/fd_kmt.h.
 *
 * Chi dung API D3DKMT cong khai (WDDM 2.0, GpuMmu):
 *   open:   EnumAdapters2 -> CreateDevice -> CreateContextVirtual(node 0)
 *           -> CreatePagingQueue -> monitored fence (CreateSynchronizationObject2)
 *   alloc:  CreateAllocation2 (private data Qualcomm 0x130 + CRC) -> MakeResident
 *           -> MapGpuVirtualAddress
 *   map:    Lock2 (giu lock suot doi BO)
 *   submit: SubmitCommand(GPU VA cua IB) -> SignalSynchronizationObjectFromGpu2
 *   wait:   doc gia tri monitored fence (CPU VA)
 *
 * Layout private data cap phat: D:\Git\Driver\PHAN-TICH-SAU-RENDER-PATCH.md muc 5.
 * Da kiem chung tren may (kmtalloc -priv, 2026-11-18): CreateAllocation2/MakeResident/
 * MapGpuVirtualAddress/Lock2 deu OK.
 *
 * Bien moi truong (thu nghiem):
 *   FDKMT_DEBUG=1           in log ra stderr; hoac file %TEMP%\fdkmt_debug.on
 *                           (app UWP) -> ghi vao %TEMP%\fdkmt.log
 *   FDKMT_ALLOC_LOG=N       ghi vao fdkmt.log moi bo_alloc >= N ms (kich thuoc,
 *                           duong: cache/spare/new, thoi gian tung buoc); hoac
 *                           file %TEMP%\fdkmt_alloc_log.on (noi dung = N, rong = 5)
 *   FDKMT_PRIV_SIZE=N       kich thuoc private data submit (mac dinh 0; 0x20 va 948 bi tu choi)
 *   FDKMT_NODE=N            node cua context (mac dinh 0 = 3D)
 *   FDKMT_SPLIT_SUBMITS=1   (Megler) each piece of a submit its own SubmitCommand,
 *                           as before kmt_one_buffer (which hung GMEM passes)
 */

#include <windows.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <share.h>
#include <string.h>
#include <malloc.h>
#include <d3dkmthk.h>

#include "fd_kmt.h"
#include "fd_kmt_priv.h"

#ifndef STATUS_PENDING
#define STATUS_PENDING ((NTSTATUS)0x00000103L)
#endif

/* ------------------------------------------------------------------ */
/* Nap dong cac ham D3DKMT tu gdi32.dll                               */
/* ------------------------------------------------------------------ */

#define KMT_FUNCS(X)                                   \
   X(D3DKMTEnumAdapters2)                              \
   X(D3DKMTQueryAdapterInfo)                           \
   X(D3DKMTCloseAdapter)                               \
   X(D3DKMTCreateDevice)                               \
   X(D3DKMTDestroyDevice)                              \
   X(D3DKMTCreateContextVirtual)                       \
   X(D3DKMTDestroyContext)                             \
   X(D3DKMTCreatePagingQueue)                          \
   X(D3DKMTDestroyPagingQueue)                         \
   X(D3DKMTCreateAllocation2)                          \
   X(D3DKMTDestroyAllocation2)                         \
   X(D3DKMTMakeResident)                               \
   X(D3DKMTEvict)                                      \
   X(D3DKMTMapGpuVirtualAddress)                       \
   X(D3DKMTFreeGpuVirtualAddress)                      \
   X(D3DKMTLock2)                                      \
   X(D3DKMTUnlock2)                                    \
   X(D3DKMTSubmitCommand)                              \
   X(D3DKMTCreateSynchronizationObject2)               \
   X(D3DKMTDestroySynchronizationObject)               \
   X(D3DKMTSignalSynchronizationObjectFromGpu2)        \
   X(D3DKMTWaitForSynchronizationObjectFromCpu)      \
   X(D3DKMTQueryResourceInfo)                         \
   X(D3DKMTOpenResource)                              \
   X(D3DKMTQueryResourceInfoFromNtHandle)             \
   X(D3DKMTOpenResourceFromNtHandle)                  \
   X(D3DKMTGetDeviceState)

#define KMT_DECL(name) static NTSTATUS(APIENTRY *p##name)(void *);
KMT_FUNCS(KMT_DECL)
static NTSTATUS(APIENTRY *pD3DKMTQueryVideoMemoryInfo)(void *);
static NTSTATUS(APIENTRY *pD3DKMTWaitForSynchronizationObjectFromGpu)(void *);
#undef KMT_DECL

static int g_debug = -1;
static void st_log_line(const char *line);

/* Duong dan %TEMP%\<name>; false neu khong lay duoc. */
static bool
temp_path(char *p, const char *name)
{
   DWORD n = GetTempPathA(MAX_PATH, p);
   if (!n || n + strlen(name) + 1 >= MAX_PATH)
      return false;
   strcat_s(p, MAX_PATH, name);
   return true;
}

static void
dbg(const char *fmt, ...)
{
   if (g_debug < 0) {
      const char *e = getenv("FDKMT_DEBUG");
      if (e) {
         g_debug = *e && *e != '0';
      } else {
         /* app UWP khong dat duoc env: file co -> ghi vao fdkmt.log */
         char p[MAX_PATH];
         g_debug = temp_path(p, "fdkmt_debug.on") &&
                   GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES ? 2 : 0;
      }
   }
   if (!g_debug)
      return;
   va_list ap;
   va_start(ap, fmt);
   if (g_debug == 2) {
      char line[512];
      int n = snprintf(line, sizeof(line), "fdkmt: [t%lu] ",
                       (unsigned long)GetCurrentThreadId());
      vsnprintf(line + n, sizeof(line) - n, fmt, ap);
      st_log_line(line);
   } else {
      fputs("fdkmt: ", stderr);
      vfprintf(stderr, fmt, ap);
   }
   va_end(ap);
}

/* Megler: what fails is said always, on stderr, which Megler's log takes
 * ("mesa: fdkmt: ..."; core/src/ndk/mg_egl.c, mesa_load). Rare, unlike dbg --
 * and kept so: the first 20 of each kind (its format), then one in 1000 with
 * its count. A failure at every frame (a Lock2 the kernel refuses each read
 * back) wrote thousands of lines a minute and crowded out everything else.
 */
static void
err(const char *fmt, ...)
{
   static const char *volatile kinds[32];
   static volatile LONG counts[32];
   LONG n = 0;
   for (unsigned i = 0; i < 32; i++) {
      if (!kinds[i])
         InterlockedCompareExchangePointer((PVOID volatile *)&kinds[i], (PVOID)fmt, NULL);
      if (kinds[i] == fmt) {
         n = InterlockedIncrement(&counts[i]);
         break;
      }
   }
   if (n > 20 && n % 1000)
      return;
   va_list ap;
   va_start(ap, fmt);
   fputs("fdkmt: ", stderr);
   if (n > 20)
      fprintf(stderr, "(the %ldth time) ", (long)n);
   vfprintf(stderr, fmt, ap);
   va_end(ap);
   fflush(stderr);
}

static int
load_kmt(void)
{
   static int loaded;
   if (loaded)
      return loaded > 0 ? 0 : -ENOSYS;
   HMODULE gdi = LoadLibraryA("gdi32.dll");
   if (!gdi) {
      loaded = -1;
      return -ENOSYS;
   }
#define KMT_LOAD(name)                                                    \
   p##name = (NTSTATUS(APIENTRY *)(void *))GetProcAddress(gdi, #name);    \
   if (!p##name) {                                                        \
      err("gdi32.dll has no %s\n", #name);                                \
      loaded = -1;                                                        \
      return -ENOSYS;                                                     \
   }
   KMT_FUNCS(KMT_LOAD)
#undef KMT_LOAD
   /* Tuy chon (chi de ghi log khi cap phat loi). */
   pD3DKMTQueryVideoMemoryInfo =
      (NTSTATUS(APIENTRY *)(void *))GetProcAddress(gdi, "D3DKMTQueryVideoMemoryInfo");
   /* Tuy chon: GPU cho paging fence (residency khong chan CPU). */
   pD3DKMTWaitForSynchronizationObjectFromGpu =
      (NTSTATUS(APIENTRY *)(void *))GetProcAddress(
         gdi, "D3DKMTWaitForSynchronizationObjectFromGpu");
   loaded = 1;
   return 0;
}

static int
st_to_errno(NTSTATUS st)
{
   switch ((unsigned long)st) {
   case 0xC0000017: return -ENOMEM;     /* NO_MEMORY */
   case 0xC000009A: return -ENOMEM;     /* INSUFFICIENT_RESOURCES */
   case 0xC000000D: return -EINVAL;     /* INVALID_PARAMETER */
   case 0xC0000102: return -EIO;
   default:         return -EIO;
   }
}

/* ------------------------------------------------------------------ */
/* Doi tuong                                                          */
/* ------------------------------------------------------------------ */


/* Thong ke (moi 2 s ghi MESA_LOG_DIR\fdkmt.log): so lan goi + tong thoi gian. */
enum { ST_ALLOC, ST_FREE, ST_MAP, ST_SUBMIT, ST_WAIT, ST_N };
static const char *st_name[ST_N] = { "alloc", "free", "map", "submit", "wait" };
static volatile LONG st_cnt[ST_N];
static volatile LONG64 st_ticks[ST_N];
static LONG64 st_last;
static FILE *st_log;
static CRITICAL_SECTION st_log_lock;
/* Khoa rieng cho danh sach callback: callback cua Mesa lay khoa cua Mesa
 * (ir3), con thread Mesa co the dang cho st_log_lock -> khong duoc giu
 * st_log_lock khi goi callback.
 */
static CRITICAL_SECTION stats_cb_lock;
static char st_log_path[MAX_PATH];
/* Thoi gian GPU ban (QPC tick), thread gpu_busy cong vao; in % trong dong 2s. */
static volatile LONG64 gpu_busy_ticks;
static volatile LONG gpu_busy_batches;
static volatile LONG gpu_busy_on;
static INIT_ONCE st_log_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK
st_log_init(PINIT_ONCE o, void *p, void **c)
{
   (void)o; (void)p; (void)c;
   InitializeCriticalSection(&st_log_lock);
   InitializeCriticalSection(&stats_cb_lock);
   return TRUE;
}

/* Megler: fdkmt.log -- the 2-second statistics, the memory line, what fails
 * -- is kept only where MESA_LOG_DIR names a folder for it, as the driver's
 * other log files are (Megler's patch megler-0025 to Mesa); else the core
 * writes no file at all (what fails is said on stderr in any case: err).
 */
static const char *
st_dir(void)
{
   static int known;
   static const char *dir;
   if (!known) {
      const char *e = getenv("MESA_LOG_DIR");
      dir = e && *e ? e : NULL;
      known = 1;
   }
   return dir;
}

/* Goi khi giu st_log_lock. */
static bool
st_log_open(void)
{
   if (!st_log) {
      char path[MAX_PATH];
      const char *dir = st_dir();
      int n = dir ? snprintf(path, sizeof(path), "%s\\fdkmt.log", dir) : -1;
      if (n > 0 && n < (int)sizeof(path)) {
         strcpy_s(st_log_path, MAX_PATH, path);
         /* Ghi noi: giu log cua lan chay truoc (vd tien trinh chet vi het
          * bo nho); moi lan chay bat dau bang dong "--- pid N, <gio> ---".
          */
         st_log = _fsopen(path, "a", _SH_DENYNO);
         /* Khong dem: moi fprintf xuong OS ngay, khong mat dong cuoi khi
          * tien trinh chet vi het bo nho (fflush sau moi dong van giu).
          */
         if (st_log) {
            setvbuf(st_log, NULL, _IONBF, 0);
            SYSTEMTIME t;
            GetLocalTime(&t);
            fprintf(st_log, "--- pid %lu, %04u-%02u-%02u %02u:%02u:%02u ---\n",
                    (unsigned long)GetCurrentProcessId(), t.wYear, t.wMonth,
                    t.wDay, t.wHour, t.wMinute, t.wSecond);
         }
      }
   }
   return st_log != NULL;
}

/* Hoat dong gan nhat cua loi (GetTickCount64), cho watchdog treo. */
static volatile LONG64 st_last_activity;

static void
st_add(int i, LARGE_INTEGER t0)
{
   LARGE_INTEGER t1, f;
   const char *dir = st_dir();
   if (!dir)
      return;
   QueryPerformanceCounter(&t1);
   InterlockedExchange64(&st_last_activity, (LONG64)GetTickCount64());
   QueryPerformanceFrequency(&f);
   InterlockedIncrement(&st_cnt[i]);
   InterlockedExchangeAdd64(&st_ticks[i], t1.QuadPart - t0.QuadPart);
   if (!st_last)
      st_last = t1.QuadPart;
   if (t1.QuadPart - st_last < 2 * f.QuadPart)
      return;
   LONG64 win = t1.QuadPart - st_last;
   st_last = t1.QuadPart;
   InitOnceExecuteOnce(&st_log_once, st_log_init, NULL, NULL);
   EnterCriticalSection(&st_log_lock);
   if (!st_log_open()) {
      LeaveCriticalSection(&st_log_lock);
      return;
   }
   fprintf(st_log, "2s:");
   for (int k = 0; k < ST_N; k++) {
      LONG c = InterlockedExchange(&st_cnt[k], 0);
      LONG64 t = InterlockedExchange64(&st_ticks[k], 0);
      fprintf(st_log, "  %s %ld/%.1fms", st_name[k], c, t * 1000.0 / f.QuadPart);
   }
   if (gpu_busy_on) {
      LONG64 b = InterlockedExchange64(&gpu_busy_ticks, 0);
      LONG nb = InterlockedExchange(&gpu_busy_batches, 0);
      fprintf(st_log, "  gpu busy %.0f%% (%.1fms, %ld submit)",
              win ? b * 100.0 / win : 0.0, b * 1000.0 / f.QuadPart, nb);
   }
   fprintf(st_log, "\n");
   fflush(st_log);
   LeaveCriticalSection(&st_log_lock);
}

static void
st_log_line(const char *line)
{
   InitOnceExecuteOnce(&st_log_once, st_log_init, NULL, NULL);
   EnterCriticalSection(&st_log_lock);
   if (st_log_open()) {
      fputs(line, st_log);
      fflush(st_log);
   }
   LeaveCriticalSection(&st_log_lock);
}

struct kmt_bo {
   D3DKMT_HANDLE handle;
   uint64_t size;          /* da lam tron */
   uint64_t iova;
   void *map;              /* Lock2, NULL neu chua map */
   uint32_t last_fence;    /* fence cua submit gan nhat tham chieu BO */
   uint32_t write_fence;   /* fence cua submit gan nhat GHI vao BO */
   uint32_t kflags;        /* FD_KMT_BO_CACHED (anh huong private data) */
   D3DKMT_HANDLE resource; /* != 0: BO nhap tu resource dung chung (khong cache) */
   uint8_t fresh;          /* moi tu KMD (da = 0, chua map): reuse khoi memset */
   DWORD cached_ms;        /* GetTickCount luc vao cache (co dan, bo cu nhat) */
   UINT64 paging_value;    /* paging fence can xong truoc khi CPU map (0 = san) */
};

struct fd_kmt {
   D3DKMT_HANDLE adapter;
   D3DKMT_HANDLE device;
   D3DKMT_HANDLE context;
   D3DKMT_HANDLE paging_queue;
   volatile UINT64 *paging_fence;
   D3DKMT_HANDLE paging_sync;     /* sync object cua paging queue */
   /* Residency khong dong bo: paging fence lon nhat chua cho. Truoc submit ke
    * tiep, context GPU cho fence nay (WaitForSynchronizationObjectFromGpu);
    * CPU chi cho khi map BO (bo->paging_value). Giong D3D12; tren KGSL
    * (Android) khong co residency nen blob khong can.
    */
   UINT64 paging_pending;
   bool async_resident;

   /* Do GPU ban: moi submit ghi (seq, QPC luc submit) vao vong; thread
    * gpu_busy cho tung fence xong, cong [max(submit, xong truoc), xong].
    * FDKMT_GPU_BUSY=0 tat. Sai so ~ do tre danh thuc thread (< 1 ms).
    */
   struct { uint32_t seq; LONG64 t; } gq[256];
   unsigned gq_head, gq_tail;      /* duoi k->lock */
   HANDLE gq_thread, gq_event, gq_stop;

   D3DKMT_HANDLE fence;               /* monitored fence */
   volatile UINT64 *fence_cpu;
   D3DGPU_VIRTUAL_ADDRESS fence_gpu;
   uint32_t seqno;

   CRITICAL_SECTION lock;
   DWORD wait_tls;          /* event cho moi thread */
   struct kmt_bo *bos;
   unsigned nr_bos, max_bos;

   /* BO da free nhung GPU con dung (fence chua xong): giai phong that khi
    * fence xong (kiem o lan free/alloc sau), thread GL khong phai cho GPU.
    */
   /* Khoi du phong: thread nen giu san spare_target BO spare_size trong cache
    * (CreateAllocation2+MakeResident+MapGpuVA mat 10-70 ms, chan luong GL
    * khi game nap texture giua tran dua).
    */
   HANDLE spare_thread, spare_event, spare_stop;
   unsigned spare_target;
   uint64_t spare_size;
   /* Kich thuoc lon (> spare_size) vua phai cap dong bo: giu san 1 BO moi
    * kich thuoc (texture lon thuong lap lai cung kich thuoc).
    */
   volatile uint64_t large_hint[2];
   volatile LONG nr_spare_made, nr_spare_used;

   struct { uint32_t handle, fence; } *zombies;
   unsigned nr_zombies, max_zombies;
   bool closing;            /* fd_kmt_close: free dong bo */

   /* Cache BO da giai phong (van resident + map VA) de tai su dung. */
   struct kmt_bo *free_bos;
   unsigned nr_free, max_free;
   uint64_t free_bytes;

   /* BO cho huy (DestroyAllocation2 o thread nen, nhu blob Android
    * FREEMEMONTIMESTAMP: luong GL khong ton thoi gian huy).
    */
   struct kmt_bo *dead;
   unsigned nr_dead, max_dead;
   uint64_t dead_bytes;
   volatile LONG nr_async_destroy, nr_evict_full, nr_evict_age;

   const struct fdkmt_gpu *gpu;   /* tu gpu_table.c */
   char soc[16];
   unsigned priv_size;

   /* Lich su submit (de dump khi GPU treo). */
   struct { uint32_t seq; struct fd_kmt_cmd cmd; LONG64 t; } hist[16];
   unsigned hist_pos;
   uint8_t *priv;

   /* Megler: the command buffers of one submit made one, in a buffer of
    * these, each reused once the GPU is done with it (kmt_one_buffer).
    */
   struct { uint32_t handle; uint64_t iova, size; uint8_t *map; uint32_t fence; } one[4];
   unsigned one_next;

   /* Megler: the device found lost (a submit refused, its execution state no
    * longer active): every submit after is refused here (fd_kmt_faults).
    */
   volatile LONG lost;

   /* Thong ke bo nho dinh ky (FDKMT_MEMSTATS_S, mac dinh 10 s; 0 = tat). */
   HANDLE mem_thread, mem_stop;
   volatile LONG nr_unmaps;   /* so lan fd_kmt_bo_unmap thanh cong */
   volatile LONG nr_alloc_fails;
   volatile LONG last_fail_status;
};

static struct kmt_bo *
find_bo(struct fd_kmt *k, uint32_t handle)
{
   for (unsigned i = 0; i < k->nr_bos; i++)
      if (k->bos[i].handle == handle)
         return &k->bos[i];
   return NULL;
}

/* ------------------------------------------------------------------ */
/* Megler: the bring-up journal (FDKMT_STEPS_FILE)                    */
/* ------------------------------------------------------------------ */

/* A GPU this core was never verified on (gpu_table.c, verified = false: the
 * Lumia 950 XL's Adreno 430, the 950's 418) can take the whole phone down at
 * its first command buffers: Windows 10 Mobile 15254 arm64 on a 950 XL (WOA's
 * desktop qcdx driver) restarted itself under Minecraft at Mesa's first frames
 * (Megler 0.1.0.908), and what was written in the seconds before -- the last
 * lines of megler.log, Mesa's shader cache -- came back as zeros: written,
 * never put on the disk. On Microsoft's own 8994 driver (ARM32) the GPU hung
 * at a game's first submit instead (0.1.0.826). So each step of bringing such
 * a GPU up is written to the file FDKMT_STEPS_FILE names and put on the disk
 * at once (write-through, then FlushFileBuffers), before the next step is
 * tried: what the adapter said, the device, context, paging queue and fence,
 * the first allocations with their GPU addresses, the core's self-test
 * (kmt_selftest) and the first submits -- the command buffers of each (IB1 and
 * the IB2s it calls) dumped beside it as fdkmt-submit-<n>.bin before
 * SubmitCommand, then how far the GPU's fence came. Its last line says where
 * the GPU, or the phone, stopped. Once the first JR_SUBMITS submits have all
 * passed, "ok: ..." ends it; a failed self-test or a lost device "failed:
 * ..."; the device closed before then "closed: ...". Megler reads it at the
 * app's next start (core/src/ndk/mg_egl.c, mesa_load): a journal that ends
 * with none of the three, or with "failed:", and Mesa is not tried again for
 * that app (its flag mesa-retry tries it). Written for an unverified GPU, or
 * any where FDKMT_STEPS=1; never where FDKMT_STEPS=0 or no file is named --
 * the Snapdragon 820's verified row writes nothing, as before.
 */
#define JR_BOS     24   /* allocations said, the first ones */
#define JR_SUBMITS 10   /* submits said, and waited for before "ok:" (the self-test's two among them) */
#define JR_DUMPS   6    /* of them, dumped with their command buffers (the self-test's two among them) */

static INIT_ONCE jr_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION jr_lock;
static int jr_state;              /* 0 not known yet (lines kept), 1 on, 2 off or ended */
static bool jr_begun;             /* the file begun (made anew) by this process */
static WCHAR jr_wpath[MAX_PATH];
static char jr_dir[MAX_PATH];
static char jr_pending[8192];
static size_t jr_pending_len;
static ULONGLONG jr_t0;
static volatile LONG jr_nr_bos;
static uint32_t jr_first_seq;     /* the first submit's sequence number said, 0 none yet */
static uint64_t jr_fence_said;    /* the fence value the journal last said the GPU reached */
static volatile LONG jr_live;     /* submits said whose fences are still awaited */

static BOOL CALLBACK
jr_init(PINIT_ONCE o, void *p, void **c)
{
   (void)o; (void)p; (void)c;
   InitializeCriticalSection(&jr_lock);
   jr_t0 = GetTickCount64();
   const char *f = getenv("FDKMT_STEPS_FILE");
   const char *e = getenv("FDKMT_STEPS");
   if (!f || !*f || (e && *e == '0') ||
       !MultiByteToWideChar(CP_UTF8, 0, f, -1, jr_wpath, MAX_PATH)) {
      jr_state = 2;
      return TRUE;
   }
   strncpy_s(jr_dir, sizeof(jr_dir), f, _TRUNCATE);
   char *slash = NULL;
   for (char *q = jr_dir; *q; q++)
      if (*q == '\\' || *q == '/')
         slash = q;
   if (slash)
      *slash = 0;
   else
      strcpy_s(jr_dir, sizeof(jr_dir), ".");
   jr_state = e && *e == '1' ? 1 : 0;
   return TRUE;
}

/* `n` bytes appended to `path` and put on the disk before this returns; the
 * file is opened and closed each time (the Device Portal copies no file a
 * process holds open for writing).
 */
static void
jr_put(const WCHAR *path, const void *data, size_t n, bool anew)
{
   HANDLE h = CreateFileW(path, anew ? GENERIC_WRITE : FILE_APPEND_DATA,
                          FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                          anew ? CREATE_ALWAYS : OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
   if (h == INVALID_HANDLE_VALUE)
      return;
   DWORD put = 0;
   WriteFile(h, data, (DWORD)n, &put, NULL);
   FlushFileBuffers(h);
   CloseHandle(h);
}

/* Called holding jr_lock. */
static void
jr_put_line(const char *line, size_t n)
{
   if (jr_state == 0) {
      if (jr_pending_len + n <= sizeof(jr_pending)) {
         memcpy(jr_pending + jr_pending_len, line, n);
         jr_pending_len += n;
      }
      return;
   }
   if (jr_state != 1)
      return;
   jr_put(jr_wpath, line, n, !jr_begun);
   jr_begun = true;
}

static void
jr(const char *fmt, ...)
{
   InitOnceExecuteOnce(&jr_once, jr_init, NULL, NULL);
   if (jr_state == 2)
      return;
   char line[640];
   int n = snprintf(line, sizeof(line), "%7.3f ", (GetTickCount64() - jr_t0) / 1000.0);
   va_list ap;
   va_start(ap, fmt);
   int m = vsnprintf(line + n, sizeof(line) - n - 2, fmt, ap);
   va_end(ap);
   if (m < 0)
      m = 0;
   n += m;
   if (n > (int)sizeof(line) - 3)
      n = (int)sizeof(line) - 3;
   if (n > 0 && line[n - 1] == '\n')
      n--;
   line[n++] = '\r';
   line[n++] = '\n';
   EnterCriticalSection(&jr_lock);
   jr_put_line(line, (size_t)n);
   LeaveCriticalSection(&jr_lock);
}

/* The GPU's row is known: the journal is kept (an unverified GPU, or
 * FDKMT_STEPS=1) or let go of, with what was said before.
 */
static void
jr_decide(bool unverified)
{
   InitOnceExecuteOnce(&jr_once, jr_init, NULL, NULL);
   EnterCriticalSection(&jr_lock);
   if (jr_state == 0) {
      jr_state = unverified ? 1 : 2;
      if (jr_state == 1 && jr_pending_len) {
         jr_put(jr_wpath, jr_pending, jr_pending_len, true);
         jr_begun = true;
      }
      jr_pending_len = 0;
   } else if (jr_state == 1 && !jr_begun && jr_pending_len) {
      jr_put(jr_wpath, jr_pending, jr_pending_len, true);
      jr_begun = true;
      jr_pending_len = 0;
   }
   LeaveCriticalSection(&jr_lock);
}

static bool
jr_on(void)
{
   InitOnceExecuteOnce(&jr_once, jr_init, NULL, NULL);
   return jr_state != 2;
}

/* The journal's last line ("ok:", "failed:", "closed:"): nothing is said
 * after it.
 */
static void
jr_end(const char *fmt, ...)
{
   if (!jr_on())
      return;
   char line[512];
   va_list ap;
   va_start(ap, fmt);
   vsnprintf(line, sizeof(line), fmt, ap);
   va_end(ap);
   jr("%s", line);
   EnterCriticalSection(&jr_lock);
   jr_state = 2;
   LeaveCriticalSection(&jr_lock);
   InterlockedExchange(&jr_live, 0);
}

/* How far the GPU's fence has come, said as it moves while the journal's
 * submits are awaited; once the first JR_SUBMITS have all passed, "ok:".
 */
static void
jr_fences(struct fd_kmt *k)
{
   if (!jr_live || !jr_on() || !k->fence_cpu)
      return;
   uint64_t done = *k->fence_cpu;
   bool say = false, all = false;
   EnterCriticalSection(&jr_lock);
   if (jr_state == 1 && done > jr_fence_said) {
      jr_fence_said = done;
      say = true;
      all = jr_first_seq && done >= (uint64_t)jr_first_seq + JR_SUBMITS - 1;
   }
   LeaveCriticalSection(&jr_lock);
   if (!say)
      return;
   jr("the GPU is done through fence %llu", (unsigned long long)done);
   if (all)
      jr_end("ok: the GPU ran the first %u submits (fences %u to %u); nothing more is journaled", JR_SUBMITS,
             jr_first_seq, jr_first_seq + JR_SUBMITS - 1);
}

/* The Adreno's generation, by Mesa's GPU id: 3, 4 (32-bit GPU addresses,
 * type-0 and type-3 packets) or 5 and up (64-bit, type-4 and type-7).
 */
static unsigned
gpu_gen(const struct fd_kmt *k)
{
   return k->gpu ? k->gpu->gpu_id / 100 : 5;
}

/* The IB2s an IB calls: CP_INDIRECT_BUFFER_PFE/_PFD (and a5xx's _CHAIN), as
 * type-7 packets with a 64-bit address on an a5xx, as type-3 ones with a
 * 32-bit address on an a3xx or a4xx -- the dumps had followed an a5xx's alone.
 */
typedef void (*ib_call_fn)(void *ctx, uint64_t iova, uint32_t dwords);

static void
ib_calls(unsigned gen, const uint32_t *p, uint32_t dw, ib_call_fn fn, void *ctx)
{
   for (uint32_t i = 0; i < dw;) {
      uint32_t hd = p[i];
      if (gen >= 5) {
         if ((hd >> 28) == 7) {
            uint32_t op = (hd >> 16) & 0x7f, cnt = hd & 0x3fff;
            if ((op == 0x3f || op == 0x37 || op == 0x57) && cnt >= 3 && i + 3 < dw)
               fn(ctx, p[i + 1] | ((uint64_t)p[i + 2] << 32), p[i + 3] & 0xfffff);
            i += 1 + cnt;
         } else if ((hd >> 28) == 4) {
            i += 1 + (hd & 0x7f);
         } else {
            i++;
         }
         continue;
      }
      switch (hd >> 30) {
      case 0: /* type 0: registers */
         i += 2 + ((hd >> 16) & 0x3fff);
         break;
      case 3: { /* type 3: an opcode */
         uint32_t op = (hd >> 8) & 0xff, cnt = ((hd >> 16) & 0x3fff) + 1;
         if ((op == 0x3f || op == 0x37) && cnt >= 2 && i + 2 < dw)
            fn(ctx, p[i + 1], p[i + 2] & 0xfffff);
         i += 1 + cnt;
         break;
      }
      case 1: /* type 1: two registers */
         i += 3;
         break;
      default: /* type 2: a NOP */
         i++;
         break;
      }
   }
}

static HANDLE thread_event(struct fd_kmt *k);
static void kmt_reap_zombies(struct fd_kmt *k);
static void spare_start(struct fd_kmt *k);
static void gpu_busy_start(struct fd_kmt *k);
static void dump_submit(struct fd_kmt *k, uint32_t seq, const struct fd_kmt_cmd *cmds, uint32_t nr_cmds);
static void jr_dump_submit(struct fd_kmt *k, uint32_t n, uint32_t seq,
                           const struct fd_kmt_cmd *cmds, uint32_t nr_cmds);
static bool kmt_selftest(struct fd_kmt *k);
static int device_execution_state(struct fd_kmt *k);
static void stall_start(void);

static int
wait_paging(struct fd_kmt *k, UINT64 value)
{
   if (*k->paging_fence >= value)
      return 0;
   /* Cho bang event (Sleep(1) tren W10M ~15,6 ms: moi alloc mat ~26 ms). */
   HANDLE ev = thread_event(k);
   if (ev && k->paging_sync) {
      D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU w = { 0 };
      w.hDevice = k->device;
      w.ObjectCount = 1;
      w.ObjectHandleArray = &k->paging_sync;
      w.FenceValueArray = &value;
      w.hAsyncEvent = ev;
      if (pD3DKMTWaitForSynchronizationObjectFromCpu(&w) == 0) {
         if (WaitForSingleObject(ev, 10000) == WAIT_OBJECT_0 ||
             *k->paging_fence >= value)
            return 0;
         return -ETIMEDOUT;
      }
   }
   for (unsigned i = 0; i < 200000; i++) {
      if (*k->paging_fence >= value)
         return 0;
      Sleep(0);
   }
   return -ETIMEDOUT;
}

/* FDKMT_ASYNC_RESIDENT=0 tat (CPU cho paging fence ngay khi cap). */
static bool
async_resident_enabled(void)
{
   static int v = -1;
   if (v < 0) {
      const char *e = getenv("FDKMT_ASYNC_RESIDENT");
      if (e) {
         v = atoi(e) != 0;
      } else {
         /* app UWP: file %TEMP%\fdkmt_sync_resident.on -> tat (CPU cho
          * paging fence nhu truoc 2026-11-27). */
         char p[MAX_PATH];
         v = !(temp_path(p, "fdkmt_sync_resident.on") &&
               GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES);
      }
      {
         char line[96];
         snprintf(line, sizeof(line), "fdkmt residency: %s\n",
                  v ? "async (GPU cho paging fence)" : "sync (CPU cho)");
         st_log_line(line);
      }
   }
   return v && pD3DKMTWaitForSynchronizationObjectFromGpu;
}

/* ------------------------------------------------------------------ */
/* Phien                                                              */
/* ------------------------------------------------------------------ */

static void kmt_bo_destroy(struct fd_kmt *k, struct kmt_bo *b);
static void kmt_bo_destroy_async(struct fd_kmt *k, struct kmt_bo *pb);
static void kmt_drain_dead(struct fd_kmt *k);
static bool cache_take_oldest_locked(struct fd_kmt *k, bool allow_fresh,
                                     struct kmt_bo *out);
static void mem_stats_start(struct fd_kmt *k);

/* Lay so SoC tu ten UMD (vd "qcdx11um8996.dll" -> "8996"), tra gpu_table.c.
 * FDKMT_SOC=xxxx ep SoC (thu GPU chua co trong bang / debug).
 */
static bool
detect_gpu(struct fd_kmt *k)
{
   const char *force = getenv("FDKMT_SOC");
   if (force && *force) {
      strncpy(k->soc, force, sizeof(k->soc) - 1);
   } else {
      D3DKMT_UMDFILENAMEINFO um = { 0 };
      um.Version = KMTUMDVERSION_DX11;
      D3DKMT_QUERYADAPTERINFO q = { 0 };
      q.hAdapter = k->adapter;
      q.Type = KMTQAITYPE_UMDRIVERNAME;
      q.pPrivateDriverData = &um;
      q.PrivateDriverDataSize = sizeof(um);
      NTSTATUS st = pD3DKMTQueryAdapterInfo(&q);
      if (st) {
         err("QueryAdapterInfo(UMDRIVERNAME) failed: 0x%08lx\n", (unsigned long)st);
         return false;
      }
      /* lay day chu so cuoi cung trong ten file */
      const WCHAR *name = um.UmdFileName, *p = name, *slash;
      for (slash = name; *p; p++)
         if (*p == L'\\' || *p == L'/')
            slash = p + 1;
      unsigned n = 0;
      for (p = slash; *p && *p != L'.'; p++) {
         if (*p >= L'0' && *p <= L'9') {
            if (n < sizeof(k->soc) - 1)
               k->soc[n++] = (char)*p;
         } else {
            n = 0;
         }
      }
      k->soc[n] = 0;
      dbg("UMD %ls -> SoC '%s'\n", slash, k->soc);
      jr("adapter: the user-mode driver for Direct3D 11 is %ls: SoC \"%s\"", slash, k->soc);
   }
   k->gpu = fdkmt_gpu_lookup(k->soc);
   if (!k->gpu) {
      err("SoC '%s' is not in gpu_table.c: no driver for it\n", k->soc);
      jr_decide(true);
      jr_end("failed: SoC \"%s\" is not in the core's GPU table", k->soc);
      return false;
   }
   if (!k->gpu->verified)
      dbg("canh bao: %s chua kiem chung (%s)\n", k->gpu->name,
          k->gpu->note ? k->gpu->note : "");
   /* (The journal from here on for a GPU never verified: kept or let go of now.) */
   jr_decide(!k->gpu->verified);
   jr("adapter: %s (%s), Mesa's GPU id %u, GMEM %u KB at 0x%llx, %u MHz, the kernel driver's ABI %s%s",
      k->gpu->name, k->gpu->devices, k->gpu->gpu_id, k->gpu->gmem_size / 1024,
      (unsigned long long)k->gpu->gmem_base, k->gpu->max_freq_mhz, k->gpu->kmd->name,
      k->gpu->verified ? "" : ", not verified on this GPU");
   return true;
}

/* Megler: what the kernel says of the adapter, for the journal alone (an
 * unverified GPU): WDDM's version, the segments, the GPU MMU's address bits --
 * an a3xx's or a4xx's command streams have 32-bit addresses -- and node 0.
 */
static void
jr_adapter(struct fd_kmt *k)
{
   if (!jr_on())
      return;
   D3DKMT_QUERYADAPTERINFO q = { 0 };
   D3DKMT_DRIVERVERSION wddm = (D3DKMT_DRIVERVERSION)0;
   q.hAdapter = k->adapter;
   q.Type = KMTQAITYPE_DRIVERVERSION;
   q.pPrivateDriverData = &wddm;
   q.PrivateDriverDataSize = sizeof(wddm);
   NTSTATUS st = pD3DKMTQueryAdapterInfo(&q);
   jr("adapter: WDDM %d.%d (0x%08lx)", (int)wddm / 1000, (int)wddm % 1000 / 100, (unsigned long)st);
   D3DKMT_SEGMENTSIZEINFO seg = { 0 };
   q.Type = KMTQAITYPE_GETSEGMENTSIZE;
   q.pPrivateDriverData = &seg;
   q.PrivateDriverDataSize = sizeof(seg);
   st = pD3DKMTQueryAdapterInfo(&q);
   jr("adapter: segments (0x%08lx): dedicated video %llu MB, dedicated system %llu MB, shared system %llu MB",
      (unsigned long)st, (unsigned long long)(seg.DedicatedVideoMemorySize >> 20),
      (unsigned long long)(seg.DedicatedSystemMemorySize >> 20),
      (unsigned long long)(seg.SharedSystemMemorySize >> 20));
   D3DKMT_WDDM_2_0_CAPS caps = { 0 };
   q.Type = KMTQAITYPE_WDDM_2_0_CAPS;
   q.pPrivateDriverData = &caps;
   q.PrivateDriverDataSize = sizeof(caps);
   st = pD3DKMTQueryAdapterInfo(&q);
   jr("adapter: WDDM 2.0 caps 0x%08x (0x%08lx): GPU MMU %u, IO MMU %u", caps.Value, (unsigned long)st,
      caps.GpuMmuSupported, caps.IoMmuSupported);
   D3DKMT_QUERY_GPUMMU_CAPS mmu = { 0 };
   q.Type = KMTQAITYPE_QUERY_GPUMMU_CAPS;
   q.pPrivateDriverData = &mmu;
   q.PrivateDriverDataSize = sizeof(mmu);
   st = pD3DKMTQueryAdapterInfo(&q);
   jr("adapter: GPU MMU (0x%08lx): %u address bits, flags 0x%x%s", (unsigned long)st,
      mmu.Caps.VirtualAddressBitCount, mmu.Caps.Flags.Value,
      gpu_gen(k) < 5 && mmu.Caps.VirtualAddressBitCount > 32
         ? " -- more than an a3xx or a4xx can address: its buffers are mapped below 4 GB"
         : "");
   D3DKMT_NODEMETADATA md = { 0 };
   md.NodeOrdinalAndAdapterIndex = 0;
   q.Type = KMTQAITYPE_NODEMETADATA;
   q.pPrivateDriverData = &md;
   q.PrivateDriverDataSize = sizeof(md);
   st = pD3DKMTQueryAdapterInfo(&q);
   jr("adapter: node 0 (0x%08lx): engine type %d, \"%ls\"", (unsigned long)st,
      st ? -1 : (int)md.NodeData.EngineType, st ? L"" : md.NodeData.FriendlyName);
}

/* Megler: the GPU addresses an a3xx or a4xx can reach: 32 bits (Mesa writes
 * their command streams' addresses as 32-bit words, and the GPU has no more).
 * A buffer the kernel mapped above 4 GB would be reached through its address's
 * low half alone -- another buffer's, or none: a fault in every draw. So their
 * buffers are mapped below 4 GB (MapGpuVirtualAddress's MaximumAddress); an a5xx
 * or later is mapped where the kernel likes, as before.
 */
static void
map_range(struct fd_kmt *k, D3DDDI_MAPGPUVIRTUALADDRESS *map)
{
   if (gpu_gen(k) < 5)
      map->MaximumAddress = 0xFFFFFFFFull;
}

int
fd_kmt_open(struct fd_kmt **out_kmt)
{
   NTSTATUS st;
   *out_kmt = NULL;

   int ret = load_kmt();
   if (ret)
      return ret;

   struct fd_kmt *k = calloc(1, sizeof(*k));
   if (!k)
      return -ENOMEM;
   InitializeCriticalSection(&k->lock);
   k->wait_tls = TlsAlloc();
   jr("open: the D3DKMT core of Megler's Mesa, built %s %s, pid %lu", __DATE__, __TIME__,
      (unsigned long)GetCurrentProcessId());

   /* Adapter phan cung dau tien (Adreno). */
   D3DKMT_ADAPTERINFO infos[8];
   D3DKMT_ENUMADAPTERS2 ea = { 0 };
   ea.NumAdapters = 8;
   ea.pAdapters = infos;
   st = pD3DKMTEnumAdapters2(&ea);
   if (st) {
      err("EnumAdapters2 failed: 0x%08lx\n", (unsigned long)st);
      goto fail;
   }
   for (ULONG i = 0; i < ea.NumAdapters; i++) {
      D3DKMT_ADAPTERTYPE at = { 0 };
      D3DKMT_QUERYADAPTERINFO q = { 0 };
      q.hAdapter = infos[i].hAdapter;
      q.Type = KMTQAITYPE_ADAPTERTYPE;
      q.pPrivateDriverData = &at;
      q.PrivateDriverDataSize = sizeof(at);
      pD3DKMTQueryAdapterInfo(&q);
      jr("adapter %lu: handle 0x%x, LUID %08lx:%08lx, render %u, display %u, software %u", (unsigned long)i,
         infos[i].hAdapter, (unsigned long)infos[i].AdapterLuid.HighPart,
         (unsigned long)infos[i].AdapterLuid.LowPart, at.RenderSupported, at.DisplaySupported,
         at.SoftwareDevice);
      if (!k->adapter && !at.SoftwareDevice) {
         k->adapter = infos[i].hAdapter;
      } else {
         D3DKMT_CLOSEADAPTER ca = { infos[i].hAdapter };
         pD3DKMTCloseAdapter(&ca);
      }
   }
   if (k->adapter && !detect_gpu(k)) {
      st = 0;
      goto fail;
   }
   if (!k->adapter) {
      err("no hardware adapter\n");
      goto fail;
   }
   jr_adapter(k);

   D3DKMT_CREATEDEVICE cd = { 0 };
   cd.hAdapter = k->adapter;
   st = pD3DKMTCreateDevice(&cd);
   jr("CreateDevice: 0x%08lx, device 0x%x", (unsigned long)st, cd.hDevice);
   if (st) {
      err("CreateDevice failed: 0x%08lx\n", (unsigned long)st);
      goto fail;
   }
   k->device = cd.hDevice;

   const char *node_env = getenv("FDKMT_NODE");
   D3DKMT_CREATECONTEXTVIRTUAL cv = { 0 };
   cv.hDevice = k->device;
   cv.NodeOrdinal = node_env ? (UINT)atoi(node_env) : 0;
   cv.EngineAffinity = 1;
   cv.ClientHint = D3DKMT_CLIENTHINT_OPENGL;
   st = pD3DKMTCreateContextVirtual(&cv);
   if (st) {
      dbg("CreateContextVirtual(OPENGL) 0x%08lx, thu DX11\n", (unsigned long)st);
      cv.ClientHint = D3DKMT_CLIENTHINT_DX11;
      st = pD3DKMTCreateContextVirtual(&cv);
   }
   jr("CreateContextVirtual (node %u, %s): 0x%08lx, context 0x%x", cv.NodeOrdinal,
      cv.ClientHint == D3DKMT_CLIENTHINT_OPENGL ? "OpenGL" : "Direct3D 11", (unsigned long)st, cv.hContext);
   if (st) {
      err("CreateContextVirtual failed: 0x%08lx\n", (unsigned long)st);
      goto fail;
   }
   k->context = cv.hContext;

   /* Thi nghiem treo GMEM: FDKMT_PRIO=<n> (-7..7) dat uu tien lap lich cua context */
   const char *prio_env = getenv("FDKMT_PRIO");
   if (prio_env && *prio_env) {
      NTSTATUS(APIENTRY *setprio)(void *) = (NTSTATUS(APIENTRY *)(void *))
         GetProcAddress(GetModuleHandleA("gdi32.dll"), "D3DKMTSetContextSchedulingPriority");
      D3DKMT_SETCONTEXTSCHEDULINGPRIORITY sp = { 0 };
      sp.hContext = k->context;
      sp.Priority = atoi(prio_env);
      NTSTATUS pst = setprio ? setprio(&sp) : (NTSTATUS)0xC0000002;
      dbg("SetContextSchedulingPriority(%d) 0x%08lx\n", sp.Priority, (unsigned long)pst);
   }

   D3DKMT_CREATEPAGINGQUEUE pq = { 0 };
   pq.hDevice = k->device;
   pq.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
   st = pD3DKMTCreatePagingQueue(&pq);
   jr("CreatePagingQueue: 0x%08lx, queue 0x%x", (unsigned long)st, pq.hPagingQueue);
   if (st) {
      err("CreatePagingQueue failed: 0x%08lx\n", (unsigned long)st);
      goto fail;
   }
   k->paging_queue = pq.hPagingQueue;
   k->paging_fence = (volatile UINT64 *)pq.FenceValueCPUVirtualAddress;
   k->paging_sync = pq.hSyncObject;
   k->async_resident = async_resident_enabled();

   D3DKMT_CREATESYNCHRONIZATIONOBJECT2 so = { 0 };
   so.hDevice = k->device;
   so.Info.Type = D3DDDI_MONITORED_FENCE;
   so.Info.MonitoredFence.InitialFenceValue = 0;
   st = pD3DKMTCreateSynchronizationObject2(&so);
   jr("CreateSynchronizationObject2 (a monitored fence): 0x%08lx, its GPU address 0x%llx", (unsigned long)st,
      (unsigned long long)so.Info.MonitoredFence.FenceValueGPUVirtualAddress);
   if (st) {
      err("CreateSynchronizationObject2(monitored fence) failed: 0x%08lx\n",
          (unsigned long)st);
      goto fail;
   }
   k->fence = so.hSyncObject;
   k->fence_cpu = (volatile UINT64 *)so.Info.MonitoredFence.FenceValueCPUVirtualAddress;
   k->fence_gpu = so.Info.MonitoredFence.FenceValueGPUVirtualAddress;

   const char *ps = getenv("FDKMT_PRIV_SIZE");
   k->priv_size = ps ? (unsigned)strtoul(ps, NULL, 0) : k->gpu->kmd->submit_privdata_size;
   if (k->priv_size)
      k->priv = calloc(1, k->priv_size);

   dbg("open OK: adapter=0x%x device=0x%x context=0x%x pq=0x%x fence=0x%x "
       "fenceGPU=0x%llx priv=%u\n", k->adapter, k->device, k->context,
       k->paging_queue, k->fence, (unsigned long long)k->fence_gpu,
       k->priv_size);

   {
      char line[MAX_PATH + 160];
      /* Ghi ngay luc mo: tao file log va cho biet ban build dang chay. */
      st_log_line("");
      snprintf(line, sizeof(line), "fdkmt open: build %s %s, soc %s, log %s\n",
               __DATE__, __TIME__, k->soc, st_log_path);
      OutputDebugStringA(line);
      st_log_line(line);
   }
   /* Megler: a GPU never verified runs the core's own command buffers before
    * Mesa's, or Mesa is not used at all (kmt_selftest).
    */
   if (!kmt_selftest(k)) {
      st = (NTSTATUS)0xC0000001;
      goto fail;
   }
   mem_stats_start(k);
   spare_start(k);
   gpu_busy_start(k);
   stall_start();
   *out_kmt = k;
   return 0;

fail:
   fd_kmt_close(k);
   return st ? st_to_errno(st) : -ENODEV;
}

void
fd_kmt_close(struct fd_kmt *k)
{
   if (!k)
      return;
   if (jr_on() && k->fence_cpu)
      jr_end("closed: the device closed; the GPU done through fence %llu of %u submitted",
             (unsigned long long)*k->fence_cpu, k->seqno);

   if (k->gq_thread) {
      SetEvent(k->gq_stop);
      WaitForSingleObject(k->gq_thread, INFINITE);
      CloseHandle(k->gq_thread);
      k->gq_thread = NULL;
   }
   if (k->gq_event)
      CloseHandle(k->gq_event);
   if (k->gq_stop)
      CloseHandle(k->gq_stop);

   if (k->spare_thread) {
      SetEvent(k->spare_stop);
      WaitForSingleObject(k->spare_thread, INFINITE);
      CloseHandle(k->spare_thread);
   }
   if (k->spare_stop)
      CloseHandle(k->spare_stop);
   if (k->spare_event)
      CloseHandle(k->spare_event);
   k->spare_thread = NULL;   /* tu day huy dong bo */
   kmt_drain_dead(k);

   if (k->mem_thread) {
      SetEvent(k->mem_stop);
      WaitForSingleObject(k->mem_thread, INFINITE);
      CloseHandle(k->mem_thread);
   }
   if (k->mem_stop)
      CloseHandle(k->mem_stop);

   k->closing = true;
   while (k->nr_bos)
      fd_kmt_bo_free(k, k->bos[k->nr_bos - 1].handle);
   free(k->zombies);
   for (unsigned i = 0; i < k->nr_free; i++)
      kmt_bo_destroy(k, &k->free_bos[i]);
   free(k->free_bos);
   kmt_drain_dead(k);
   free(k->dead);
   free(k->bos);
   free(k->priv);

   if (k->fence) {
      D3DKMT_DESTROYSYNCHRONIZATIONOBJECT d = { k->fence };
      pD3DKMTDestroySynchronizationObject(&d);
   }
   if (k->paging_queue) {
      D3DDDI_DESTROYPAGINGQUEUE d = { k->paging_queue };
      pD3DKMTDestroyPagingQueue(&d);
   }
   if (k->context) {
      D3DKMT_DESTROYCONTEXT d = { k->context };
      pD3DKMTDestroyContext(&d);
   }
   if (k->device) {
      D3DKMT_DESTROYDEVICE d = { k->device };
      pD3DKMTDestroyDevice(&d);
   }
   if (k->adapter) {
      D3DKMT_CLOSEADAPTER d = { k->adapter };
      pD3DKMTCloseAdapter(&d);
   }
   DeleteCriticalSection(&k->lock);
   free(k);
}

int
fd_kmt_get_info(struct fd_kmt *k, struct fd_kmt_info *info)
{
   const struct fdkmt_gpu *g = k->gpu;
   memset(info, 0, sizeof(*info));
   info->gpu_id = g->gpu_id;
   info->chip_id = g->chip_id;
   info->gmem_base = g->gmem_base;
   info->gmem_size = g->gmem_size;
   info->va_size = 0xFFFFFFFFull;
   info->nr_priorities = 1;
   info->max_freq = (uint64_t)g->max_freq_mhz * 1000000;
   return 0;
}

int
fd_kmt_get_timestamp(struct fd_kmt *k, uint64_t *ts)
{
   (void)k;
   *ts = 0;
   return -ENOSYS;
}

/* ------------------------------------------------------------------ */
/* BO                                                                 */
/* ------------------------------------------------------------------ */

/* Gioi han cache BO (MiB): FDKMT_CACHE_MB, mac dinh 64; 0 = tat cache. */
static uint64_t
cache_max(void)
{
   static int64_t v = -1;
   if (v < 0) {
      const char *e = getenv("FDKMT_CACHE_MB");
      v = (int64_t)(e ? strtoul(e, NULL, 0) : 64) * 1024 * 1024;
   }
   return (uint64_t)v;
}

static int kmt_bo_map_i(struct fd_kmt *k, uint32_t handle, void **out_ptr);

/* Chan doan bo_alloc cham (FDKMT_ALLOC_LOG): moi thread ghi duong di va
 * thoi gian tung buoc cua lan cap phat dang chay.
 */
enum { AS_CREATE, AS_RESIDENT, AS_MAPVA, AS_CLEAR, AS_PURGE, AS_REAP, AS_LOCK, AS_N };
static __declspec(thread) const char *tl_alloc_path;
static __declspec(thread) LONG64 tl_alloc_ticks[AS_N];

static inline LONG64
qpc_now(void)
{
   LARGE_INTEGER t;
   QueryPerformanceCounter(&t);
   return t.QuadPart;
}

/* Lay BO cung kich thuoc/co tu cache; xoa 0 noi dung (Mesa co the gia dinh
 * BO moi = 0 nhu GEM). Tra true neu dung lai duoc.
 */
static bool
kmt_bo_reuse(struct fd_kmt *k, uint64_t bytes, uint32_t kflags,
             uint32_t *out_handle, uint64_t *out_iova)
{
   LONG64 l0 = qpc_now();
   EnterCriticalSection(&k->lock);
   tl_alloc_ticks[AS_LOCK] += qpc_now() - l0;
   for (unsigned i = 0; i < k->nr_free; i++) {
      struct kmt_bo *f = &k->free_bos[i];
      if (f->size != bytes || f->kflags != kflags)
         continue;
      if (k->nr_bos == k->max_bos) {
         unsigned n = k->max_bos ? k->max_bos * 2 : 64;
         struct kmt_bo *b = realloc(k->bos, n * sizeof(*b));
         if (!b)
            break;
         k->bos = b;
         k->max_bos = n;
      }
      struct kmt_bo bo = *f;
      *f = k->free_bos[--k->nr_free];
      k->free_bytes -= bo.size;
      bool fresh = bo.fresh;
      bo.fresh = 0;
      bo.last_fence = 0;
      bo.write_fence = 0;
      k->bos[k->nr_bos++] = bo;
      LeaveCriticalSection(&k->lock);

      if (fresh) {
         /* Khoi du phong moi tu KMD: da = 0, chua map. */
         tl_alloc_path = "spare";
         InterlockedIncrement(&k->nr_spare_used);
         if (k->spare_event && bytes >= k->spare_size)
            SetEvent(k->spare_event);
         *out_handle = bo.handle;
         *out_iova = bo.iova;
         return true;
      }

      tl_alloc_path = "cache";
      LONG64 c0 = qpc_now();
      void *ptr = NULL;
      if (kmt_bo_map_i(k, bo.handle, &ptr) == 0 && ptr)
         memset(ptr, 0, (size_t)bo.size);
      /* Mesa tao fd_bo moi (map = NULL) va tu map khi can: khong giu Lock2
       * ngam (ton khong gian dia chi, Mesa khong biet de unmap).
       */
      fd_kmt_bo_unmap(k, bo.handle);
      tl_alloc_ticks[AS_CLEAR] += qpc_now() - c0;
      *out_handle = bo.handle;
      *out_iova = bo.iova;
      return true;
   }
   LeaveCriticalSection(&k->lock);
   return false;
}

/* Tao allocation moi: CreateAllocation2 + MakeResident + MapGpuVirtualAddress.
 * Tra NTSTATUS (0 = OK); *stage = buoc bi loi.
 */
static NTSTATUS
kmt_bo_create(struct fd_kmt *k, uint64_t bytes, uint32_t kflags,
              uint32_t *out_handle, uint64_t *out_iova, const char **stage)
{
   NTSTATUS st;
   const struct fdkmt_kmd_ops *kmd = k->gpu->kmd;

   uint32_t priv[256];
   *stage = "privdata";
   if (kmd->alloc_privdata_max > sizeof(priv))
      return (NTSTATUS)0xC000000D;
   unsigned priv_bytes = kmd->alloc_privdata(priv, bytes, kflags);

   D3DDDI_ALLOCATIONINFO2 ai = { 0 };
   ai.pPrivateDriverData = priv;
   ai.PrivateDriverDataSize = priv_bytes;

   D3DKMT_CREATEALLOCATION ca = { 0 };
   ca.hDevice = k->device;
   ca.NumAllocations = 1;
   ca.pAllocationInfo2 = &ai;
   *stage = "CreateAllocation2";
   LONG64 c0 = qpc_now();
   st = pD3DKMTCreateAllocation2(&ca);
   LONG64 c1 = qpc_now();
   tl_alloc_ticks[AS_CREATE] += c1 - c0;
   if (st) {
      if (jr_on())
         jr("allocation of %llu bytes, flags 0x%x: CreateAllocation2 FAILED 0x%08lx", (unsigned long long)bytes,
            kflags, (unsigned long)st);
      return st;
   }

   D3DDDI_MAKERESIDENT mr = { 0 };
   mr.hPagingQueue = k->paging_queue;
   mr.NumAllocations = 1;
   mr.AllocationList = &ai.hAllocation;
   *stage = "MakeResident";
   st = pD3DKMTMakeResident(&mr);
   UINT64 pending = 0;
   if (st == STATUS_PENDING) {
      if (k->async_resident) {
         pending = mr.PagingFenceValue;
         st = 0;
      } else {
         st = wait_paging(k, mr.PagingFenceValue) ? (NTSTATUS)0xC0000102 : 0;
      }
   }
   c0 = qpc_now();
   tl_alloc_ticks[AS_RESIDENT] += c0 - c1;
   if (st) {
      if (jr_on())
         jr("allocation of %llu bytes: MakeResident FAILED 0x%08lx", (unsigned long long)bytes, (unsigned long)st);
      goto fail_alloc;
   }

   D3DDDI_MAPGPUVIRTUALADDRESS map = { 0 };
   map.hPagingQueue = k->paging_queue;
   map.hAllocation = ai.hAllocation;
   map.SizeInPages = (D3DGPU_SIZE_T)(bytes / 4096);
   map.Protection.Write = 1;
   map_range(k, &map);
   *stage = "MapGpuVirtualAddress";
   st = pD3DKMTMapGpuVirtualAddress(&map);
   if (st == STATUS_PENDING) {
      if (k->async_resident) {
         if (map.PagingFenceValue > pending)
            pending = map.PagingFenceValue;
         st = 0;
      } else {
         st = wait_paging(k, map.PagingFenceValue) ? (NTSTATUS)0xC0000102 : 0;
      }
   }
   tl_alloc_ticks[AS_MAPVA] += qpc_now() - c0;
   if (!st && gpu_gen(k) < 5 && (map.VirtualAddress >> 32)) {
      /* (Asked below 4 GB and not given it: a buffer an a3xx or a4xx cannot reach.) */
      err("MapGpuVirtualAddress gave 0x%llx, above the 4 GB an a%uxx reaches\n",
          (unsigned long long)map.VirtualAddress, gpu_gen(k));
      st = (NTSTATUS)0xC0000017;
   }
   if (jr_on() && (st || InterlockedIncrement(&jr_nr_bos) <= JR_BOS))
      jr("allocation of %llu bytes, flags 0x%x, %u bytes of private data: %s 0x%08lx, handle 0x%x, GPU address 0x%llx",
         (unsigned long long)bytes, kflags, priv_bytes, st ? "FAILED at MapGpuVirtualAddress" : "made,",
         (unsigned long)st, ai.hAllocation, (unsigned long long)map.VirtualAddress);
   if (st) {
      goto fail_alloc;
   }

   *stage = "bo-table";
   EnterCriticalSection(&k->lock);
   if (k->nr_bos == k->max_bos) {
      unsigned n = k->max_bos ? k->max_bos * 2 : 64;
      struct kmt_bo *b = realloc(k->bos, n * sizeof(*b));
      if (!b) {
         LeaveCriticalSection(&k->lock);
         goto fail_alloc;
      }
      k->bos = b;
      k->max_bos = n;
   }
   struct kmt_bo *bo = &k->bos[k->nr_bos++];
   memset(bo, 0, sizeof(*bo));
   bo->handle = ai.hAllocation;
   bo->kflags = kflags;
   bo->size = bytes;
   bo->iova = map.VirtualAddress;
   bo->paging_value = pending;
   if (pending > k->paging_pending)
      k->paging_pending = pending;
   LeaveCriticalSection(&k->lock);

   dbg("bo_alloc %llu -> handle=0x%x iova=0x%llx\n", (unsigned long long)bytes,
       ai.hAllocation, (unsigned long long)map.VirtualAddress);
   *out_handle = ai.hAllocation;
   *out_iova = map.VirtualAddress;
   return 0;

fail_alloc:
   if (!st)
      st = (NTSTATUS)0xC0000017;   /* realloc bang BO loi */
   {
      D3DKMT_DESTROYALLOCATION2 da = { 0 };
      da.hDevice = k->device;
      da.phAllocationList = &ai.hAllocation;
      da.AllocationCount = 1;
      pD3DKMTDestroyAllocation2(&da);
   }
   return st;
}

/* Giai phong toan bo cache BO (con resident + map VA). Tra so byte. */
static uint64_t
kmt_bo_cache_purge(struct fd_kmt *k)
{
   EnterCriticalSection(&k->lock);
   struct kmt_bo *list = k->free_bos;
   unsigned n = k->nr_free;
   uint64_t bytes = k->free_bytes;
   k->free_bos = NULL;
   k->nr_free = k->max_free = 0;
   k->free_bytes = 0;
   LeaveCriticalSection(&k->lock);
   for (unsigned i = 0; i < n; i++)
      kmt_bo_destroy(k, &list[i]);
   free(list);
   EnterCriticalSection(&k->lock);
   bytes += k->dead_bytes;
   LeaveCriticalSection(&k->lock);
   kmt_drain_dead(k);
   return bytes;
}

/* Ghi vao fdkmt.log ly do cap phat that bai + ngan sach bo nho video. */
static void
log_alloc_failure(struct fd_kmt *k, uint64_t bytes, const char *stage,
                  NTSTATUS st, const char *what)
{
   struct fd_kmt_mem_stats s;
   char line[768];
   const double M = 1.0 / (1024 * 1024);
   int n;

   /* Khong duyet heap (cham, khoa heap) o day: chi phan BO. */
   memset(&s, 0, sizeof(s));
   EnterCriticalSection(&k->lock);
   for (unsigned i = 0; i < k->nr_bos; i++) {
      s.live_count++;
      s.live_bytes += k->bos[i].size;
      if (k->bos[i].map)
         s.mapped_bytes += k->bos[i].size;
   }
   s.cache_count = k->nr_free;
   s.cache_bytes = k->free_bytes;
   LeaveCriticalSection(&k->lock);

   n = snprintf(line, sizeof(line),
                "fdkmt alloc FAIL %s: %llu B (%.2fMB) %s NTSTATUS 0x%08lx | bo %u/%.2fMB "
                "map %.2fMB cache %u/%.2fMB",
                what, (unsigned long long)bytes, bytes * M, stage,
                (unsigned long)st, s.live_count, s.live_bytes * M,
                s.mapped_bytes * M, s.cache_count, s.cache_bytes * M);

   if (pD3DKMTQueryVideoMemoryInfo) {
      static const char *grp[2] = { "local", "nonlocal" };
      for (int g = 0; g < 2 && n > 0 && n < (int)sizeof(line); g++) {
         D3DKMT_QUERYVIDEOMEMORYINFO q = { 0 };
         q.hProcess = NULL;   /* tien trinh hien tai */
         q.hAdapter = k->adapter;
         q.MemorySegmentGroup = (D3DKMT_MEMORY_SEGMENT_GROUP)g;
         NTSTATUS qs = pD3DKMTQueryVideoMemoryInfo(&q);
         if (qs)
            n += snprintf(line + n, sizeof(line) - n, " | %s: query 0x%08lx",
                          grp[g], (unsigned long)qs);
         else
            n += snprintf(line + n, sizeof(line) - n,
                          " | %s budget %.1fMB usage %.1fMB reserve %.1fMB avail %.1fMB",
                          grp[g], q.Budget * M, q.CurrentUsage * M,
                          q.CurrentReservation * M, q.AvailableForReservation * M);
      }
   }

   MEMORYSTATUSEX ms = { sizeof(ms) };
   if (GlobalMemoryStatusEx(&ms) && n > 0 && n < (int)sizeof(line))
      n += snprintf(line + n, sizeof(line) - n,
                    " | phys avail %.1fMB commit avail %.1fMB/%.1fMB va avail %.1fMB",
                    ms.ullAvailPhys * M, ms.ullAvailPageFile * M,
                    ms.ullTotalPageFile * M, ms.ullAvailVirtual * M);

   if (n > 0 && n < (int)sizeof(line) - 2) {
      line[n] = '\n';
      line[n + 1] = 0;
   } else {
      line[sizeof(line) - 2] = '\n';
      line[sizeof(line) - 1] = 0;
   }
   OutputDebugStringA(line);
   st_log_line(line);
   /* Megler: and on stderr, which Megler's log takes. */
   err("%s", line + 6);
}


static DWORD WINAPI
gpu_busy_thread(void *arg)
{
   struct fd_kmt *k = arg;
   HANDLE fev = CreateEventW(NULL, FALSE, FALSE, NULL);
   LONG64 last_done = 0;
   for (;;) {
      EnterCriticalSection(&k->lock);
      bool have = k->gq_tail != k->gq_head;
      uint32_t seq = 0;
      LONG64 ts = 0;
      if (have) {
         seq = k->gq[k->gq_tail % 256].seq;
         ts = k->gq[k->gq_tail % 256].t;
      }
      LeaveCriticalSection(&k->lock);

      if (!have) {
         HANDLE h[2] = { k->gq_stop, k->gq_event };
         if (WaitForMultipleObjects(2, h, FALSE, INFINITE) == WAIT_OBJECT_0)
            break;
         continue;
      }

      if (*k->fence_cpu < seq) {
         UINT64 value = seq;
         D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU w = { 0 };
         w.hDevice = k->device;
         w.ObjectCount = 1;
         w.ObjectHandleArray = &k->fence;
         w.FenceValueArray = &value;
         w.hAsyncEvent = fev;
         if (fev && pD3DKMTWaitForSynchronizationObjectFromCpu(&w) == 0) {
            HANDLE h[2] = { k->gq_stop, fev };
            if (WaitForMultipleObjects(2, h, FALSE, 5000) == WAIT_OBJECT_0)
               break;
         } else {
            Sleep(1);
         }
         if (*k->fence_cpu < seq)
            continue;   /* treo/timeout: thu lai, khong tinh */
      }
      LONG64 done = qpc_now();
      LONG64 start = ts > last_done ? ts : last_done;
      if (done > start)
         InterlockedExchangeAdd64(&gpu_busy_ticks, done - start);
      InterlockedIncrement(&gpu_busy_batches);
      last_done = done;

      EnterCriticalSection(&k->lock);
      /* bo qua moi muc da xong (fence don dieu) */
      while (k->gq_tail != k->gq_head &&
             k->gq[k->gq_tail % 256].seq <= *k->fence_cpu)
         k->gq_tail++;
      LeaveCriticalSection(&k->lock);
   }
   if (fev)
      CloseHandle(fev);
   return 0;
}

static void
gpu_busy_start(struct fd_kmt *k)
{
   /* Megler: only where the 2-second line it feeds is written (MESA_LOG_DIR,
    * the flag mesa-diag), as the statistics are; FDKMT_GPU_BUSY=1 asks for it
    * in any case. Else no thread wakes at every fence for nothing.
    */
   const char *e = getenv("FDKMT_GPU_BUSY");
   if (e ? !atoi(e) : !st_dir())
      return;
   k->gq_event = CreateEventW(NULL, FALSE, FALSE, NULL);
   k->gq_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
   if (!k->gq_event || !k->gq_stop)
      return;
   k->gq_thread = CreateThread(NULL, 0, gpu_busy_thread, k, 0, NULL);
   if (k->gq_thread) {
      SetThreadPriority(k->gq_thread, THREAD_PRIORITY_ABOVE_NORMAL);
      InterlockedExchange(&gpu_busy_on, 1);
   }
}

/* ------------------------------------------------------------------ */
/* Khoi du phong (thread nen)                                         */
/* ------------------------------------------------------------------ */

static unsigned
spare_count_locked(struct fd_kmt *k, uint64_t size)
{
   unsigned n = 0;
   for (unsigned i = 0; i < k->nr_free; i++)
      if (k->free_bos[i].size == size && !k->free_bos[i].kflags)
         n++;
   return n;
}

/* Tao mot BO spare_size moi va dua thang vao cache (danh dau fresh). */
static bool
spare_make_one(struct fd_kmt *k, uint64_t size)
{
   uint32_t handle = 0;
   uint64_t iova = 0;
   const char *stage = "";
   if (kmt_bo_create(k, size, 0, &handle, &iova, &stage))
      return false;

   EnterCriticalSection(&k->lock);
   struct kmt_bo *bo = find_bo(k, handle);
   if (!bo) {
      LeaveCriticalSection(&k->lock);
      return false;
   }
   struct kmt_bo b = *bo;
   *bo = k->bos[--k->nr_bos];
   if (k->nr_free == k->max_free) {
      unsigned n = k->max_free ? k->max_free * 2 : 64;
      struct kmt_bo *f = realloc(k->free_bos, n * sizeof(*f));
      if (!f) {
         LeaveCriticalSection(&k->lock);
         kmt_bo_destroy(k, &b);
         return false;
      }
      k->free_bos = f;
      k->max_free = n;
   }
   b.fresh = 1;
   b.cached_ms = GetTickCount();
   k->free_bos[k->nr_free++] = b;
   k->free_bytes += b.size;
   LeaveCriticalSection(&k->lock);
   InterlockedIncrement(&k->nr_spare_made);
   return true;
}

/* Co dan cache (blob Android: moi swap bo 1 khoi cu nhat moi bucket): moi
 * nhip ~1 s, voi moi kich thuoc, bo 1 khoi cu nhat da nam yen qua
 * FDKMT_CACHE_AGE_MS (mac dinh 3000; 0 = tat). Khoi du phong (fresh) giu lai.
 */
static void
cache_decay(struct fd_kmt *k)
{
   static int age_ms = -1;
   if (age_ms < 0) {
      const char *e = getenv("FDKMT_CACHE_AGE_MS");
      age_ms = e ? atoi(e) : 3000;
   }
   if (age_ms <= 0)
      return;
   for (unsigned round = 0; round < 64; round++) {
      struct kmt_bo b;
      bool got = false;
      DWORD now = GetTickCount();
      EnterCriticalSection(&k->lock);
      /* kich thuoc nao cung bo 1 khoi/nhip: duyet tu khoi cu nhat */
      int best = -1;
      for (unsigned i = 0; i < k->nr_free; i++) {
         struct kmt_bo *f = &k->free_bos[i];
         if (f->fresh || (DWORD)(now - f->cached_ms) < (DWORD)age_ms)
            continue;
         if (best < 0 ||
             (LONG)(f->cached_ms - k->free_bos[best].cached_ms) < 0)
            best = (int)i;
      }
      if (best >= 0) {
         b = k->free_bos[best];
         uint64_t sz = b.size;
         k->free_bos[best] = k->free_bos[--k->nr_free];
         k->free_bytes -= sz;
         got = true;
         /* cac khoi con lai cung kich thuoc: danh dau "da xet nhip nay" */
         for (unsigned i = 0; i < k->nr_free; i++)
            if (k->free_bos[i].size == sz && !k->free_bos[i].fresh &&
                (DWORD)(now - k->free_bos[i].cached_ms) >= (DWORD)age_ms)
               k->free_bos[i].cached_ms = now - (DWORD)age_ms + 1000;
      }
      LeaveCriticalSection(&k->lock);
      if (!got)
         break;
      InterlockedIncrement(&k->nr_evict_age);
      kmt_bo_destroy(k, &b);
   }
}

static DWORD WINAPI
spare_thread(void *arg)
{
   struct fd_kmt *k = arg;
   HANDLE h[2] = { k->spare_stop, k->spare_event };
   DWORD last_decay = GetTickCount();
   for (;;) {
      DWORD r = WaitForMultipleObjects(2, h, FALSE, 1000);
      if (r == WAIT_OBJECT_0)
         break;
      kmt_drain_dead(k);
      if (GetTickCount() - last_decay >= 1000) {
         last_decay = GetTickCount();
         cache_decay(k);
      }
      for (;;) {
         if (WaitForSingleObject(k->spare_stop, 0) == WAIT_OBJECT_0)
            return 0;
         /* Khoi 4 MiB truoc, roi 1 BO cho moi kich thuoc lon gan day. */
         uint64_t size = 0;
         EnterCriticalSection(&k->lock);
         if (spare_count_locked(k, k->spare_size) < k->spare_target) {
            size = k->spare_size;
         } else {
            for (unsigned i = 0; i < 2 && !size; i++) {
               uint64_t h = k->large_hint[i];
               if (h && !spare_count_locked(k, h) &&
                   k->free_bytes + h <= cache_max())
                  size = h;
            }
         }
         LeaveCriticalSection(&k->lock);
         if (!size || !spare_make_one(k, size))
            break;
      }
   }
   return 0;
}

/* FDKMT_SPARE_BLOCKS (mac dinh 4, 0 = tat) khoi FDKMT_SPARE_MB (mac dinh 4 =
 * FD_BO_HEAP_BLOCK_SIZE cua Mesa) luon san trong cache.
 */
static void
spare_start(struct fd_kmt *k)
{
   const char *e = getenv("FDKMT_SPARE_BLOCKS");
   k->spare_target = e ? (unsigned)strtoul(e, NULL, 0) : 4;
   e = getenv("FDKMT_SPARE_MB");
   k->spare_size = (uint64_t)(e ? strtoul(e, NULL, 0) : 4) << 20;
   if (!k->spare_target || !k->spare_size)
      return;
   k->spare_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
   k->spare_event = CreateEventW(NULL, FALSE, TRUE, NULL);   /* lam ngay */
   if (!k->spare_stop || !k->spare_event)
      return;
   k->spare_thread = CreateThread(NULL, 0, spare_thread, k, 0, NULL);
   if (k->spare_thread)
      SetThreadPriority(k->spare_thread, THREAD_PRIORITY_BELOW_NORMAL);
}

/* Megler: the addresses Megler keeps in reserve for when they run short, given back for an allocation that found no room,
 * so that the kernel can put it there when it is asked again. A buffer of the Qualcomm kernel driver's is a range of the
 * process's own addresses, and in a 32-bit process a big one late in a run finds no stretch long enough with hundreds of
 * megabytes free in pieces (Asphalt 9's 32 and 40 MB buffers, 0.1.0.836 and 840). The process names the function in the
 * environment, FDKMT_RESERVE_FN, its address in hexadecimal (core/src/ndk/mg_egl.c, mg_egl_mesa_reserve_for): called with
 * the allocation's bytes, nonzero when it gave a stretch back. None where the variable is not set (LV's own runs).
 */
typedef int (*fdkmt_reserve_fn)(unsigned long long bytes);

static fdkmt_reserve_fn
megler_reserve_fn(void)
{
   static fdkmt_reserve_fn fn;
   static volatile LONG looked;
   if (!looked) {
      const char *e = getenv("FDKMT_RESERVE_FN");
      if (e && *e)
         fn = (fdkmt_reserve_fn)(uintptr_t)strtoull(e, NULL, 16);
      InterlockedExchange(&looked, 1);
   }
   return fn;
}

static int
kmt_bo_alloc_i(struct fd_kmt *k, uint64_t size, uint32_t flags,
                uint32_t *out_handle, uint64_t *out_iova)
{
   *out_handle = 0;
   *out_iova = 0;

   const struct fdkmt_kmd_ops *kmd = k->gpu->kmd;
   uint64_t bytes = (size + kmd->bo_align - 1) & ~(kmd->bo_align - 1);
   uint32_t kflags = kmd->has_cpu_cached ? (flags & FD_KMT_BO_CACHED) : 0;

   LONG64 r0 = qpc_now();
   kmt_reap_zombies(k);
   tl_alloc_ticks[AS_REAP] += qpc_now() - r0;
   if (kmt_bo_reuse(k, bytes, kflags, out_handle, out_iova))
      return 0;

   const char *stage = "";
   tl_alloc_path = "new";
   NTSTATUS st = kmt_bo_create(k, bytes, kflags, out_handle, out_iova, &stage);
   if (!st) {
      if (k->spare_event && !kflags) {
         if (bytes > k->spare_size && bytes <= cache_max() &&
             bytes != k->large_hint[0]) {
            /* nho 2 kich thuoc lon gan nhat */
            k->large_hint[1] = k->large_hint[0];
            k->large_hint[0] = bytes;
         }
         if (bytes >= k->spare_size)
            SetEvent(k->spare_event);   /* lam them du phong o nen */
      }
      return 0;
   }

   /* Het bo nho: tra cache BO (van resident) cho KMD roi thu lai mot lan. */
   log_alloc_failure(k, bytes, stage, st, "first");
   tl_alloc_path = "new+purge";
   LONG64 p0 = qpc_now();
   uint64_t freed = kmt_bo_cache_purge(k);
   tl_alloc_ticks[AS_PURGE] += qpc_now() - p0;
   if (freed) {
      st = kmt_bo_create(k, bytes, kflags, out_handle, out_iova, &stage);
      if (!st) {
         char line[128];
         snprintf(line, sizeof(line),
                  "fdkmt alloc retry OK, the cache's %.2fMB given back\n",
                  freed / (1024.0 * 1024.0));
         st_log_line(line);
         err("%s", line + 6);
         return 0;
      }
      log_alloc_failure(k, bytes, stage, st, "retry");
   }
   /* Megler: still no room: the addresses Megler keeps in reserve given back for this allocation, and it asked once more. */
   fdkmt_reserve_fn reserve = megler_reserve_fn();
   if (reserve && reserve((unsigned long long)bytes)) {
      st = kmt_bo_create(k, bytes, kflags, out_handle, out_iova, &stage);
      if (!st) {
         err("alloc retry OK: %.2fMB in the addresses Megler kept in reserve\n", bytes / (1024.0 * 1024.0));
         return 0;
      }
      log_alloc_failure(k, bytes, stage, st, "reserve");
   }
   InterlockedIncrement(&k->nr_alloc_fails);
   InterlockedExchange(&k->last_fail_status, (LONG)st);
   *out_handle = 0;
   *out_iova = 0;
   return st_to_errno(st);
}

static void kmt_bo_release(struct fd_kmt *k, uint32_t handle);

/* Giai phong that cac BO cho da xong fence. Khong cho GPU. */
static void
kmt_reap_zombies(struct fd_kmt *k)
{
   uint32_t done[64];
   unsigned n;
   do {
      n = 0;
      EnterCriticalSection(&k->lock);
      UINT64 cur = *k->fence_cpu;
      for (unsigned i = 0; i < k->nr_zombies && n < 64;) {
         if (cur >= k->zombies[i].fence) {
            done[n++] = k->zombies[i].handle;
            k->zombies[i] = k->zombies[--k->nr_zombies];
         } else {
            i++;
         }
      }
      LeaveCriticalSection(&k->lock);
      for (unsigned i = 0; i < n; i++)
         kmt_bo_release(k, done[i]);
   } while (n == 64);
}

static void
kmt_bo_free_i(struct fd_kmt *k, uint32_t handle)
{
   kmt_reap_zombies(k);

   /* GPU co the con dung: BO giu nguyen trong danh sach (watchdog dump treo
    * can tim thay BO chua IB) va vao hang cho; giai phong that khi fence cua
    * submit cuoi tham chieu no xong. Thread goi khong phai cho GPU.
    */
   EnterCriticalSection(&k->lock);
   struct kmt_bo *bo = find_bo(k, handle);
   uint32_t last = bo ? bo->last_fence : 0;
   if (bo && last && *k->fence_cpu < last && !k->closing) {
      if (k->nr_zombies == k->max_zombies) {
         unsigned m = k->max_zombies ? k->max_zombies * 2 : 64;
         void *z = realloc(k->zombies, m * sizeof(*k->zombies));
         if (z) {
            k->zombies = z;
            k->max_zombies = m;
         }
      }
      if (k->nr_zombies < k->max_zombies) {
         k->zombies[k->nr_zombies].handle = handle;
         k->zombies[k->nr_zombies].fence = last;
         k->nr_zombies++;
         LeaveCriticalSection(&k->lock);
         return;
      }
   }
   LeaveCriticalSection(&k->lock);
   if (!bo)
      return;
   if (last)
      fd_kmt_fence_wait(k, last, 5000000000ull);
   kmt_bo_release(k, handle);
}

static void
kmt_bo_release(struct fd_kmt *k, uint32_t handle)
{
   EnterCriticalSection(&k->lock);
   struct kmt_bo *bo = find_bo(k, handle);
   if (!bo) {
      LeaveCriticalSection(&k->lock);
      return;
   }
   struct kmt_bo b = *bo;
   *bo = k->bos[--k->nr_bos];
   /* Cache day: bo khoi cu nhat (nhu blob Android) thay vi huy khoi vua tra
    * (khoi vua tra hay duoc dung lai nhat). Khoi bi bo huy o thread nen.
    */
   struct kmt_bo ev[8];
   unsigned nev = 0;
   if (!b.resource && b.size <= cache_max()) {
      while (k->free_bytes + b.size > cache_max() && nev < 8 &&
             (cache_take_oldest_locked(k, false, &ev[nev]) ||
              cache_take_oldest_locked(k, true, &ev[nev])))
         nev++;
   }
   if (nev) {
      LeaveCriticalSection(&k->lock);
      InterlockedExchangeAdd(&k->nr_evict_full, (LONG)nev);
      for (unsigned i = 0; i < nev; i++)
         kmt_bo_destroy_async(k, &ev[i]);
      EnterCriticalSection(&k->lock);
   }
   if (!b.resource && k->free_bytes + b.size <= cache_max()) {
      if (k->nr_free == k->max_free) {
         unsigned n = k->max_free ? k->max_free * 2 : 64;
         struct kmt_bo *f = realloc(k->free_bos, n * sizeof(*f));
         if (f) {
            k->free_bos = f;
            k->max_free = n;
         }
      }
      if (k->nr_free < k->max_free) {
         /* Megler: a BO waiting in the cache keeps no CPU view: on a 32-bit
          * process each view takes its size in addresses, and the cache's
          * BOs are of no one's until one is given out again.
          */
         if (b.map) {
            D3DKMT_UNLOCK2 ul = { 0 };
            ul.hDevice = k->device;
            ul.hAllocation = b.handle;
            if (pD3DKMTUnlock2(&ul) == 0)
               b.map = NULL;
         }
         b.cached_ms = GetTickCount();
         k->free_bos[k->nr_free++] = b;
         k->free_bytes += b.size;
         LeaveCriticalSection(&k->lock);
         return;
      }
   }
   LeaveCriticalSection(&k->lock);
   kmt_bo_destroy_async(k, &b);
}

static void
kmt_bo_destroy(struct fd_kmt *k, struct kmt_bo *pb)
{
   struct kmt_bo b = *pb;
   if (b.map) {
      D3DKMT_UNLOCK2 ul = { 0 };
      ul.hDevice = k->device;
      ul.hAllocation = b.handle;
      pD3DKMTUnlock2(&ul);
   }
   if (b.iova) {
      D3DKMT_FREEGPUVIRTUALADDRESS fv = { 0 };
      fv.hAdapter = k->adapter;
      fv.BaseAddress = b.iova;
      fv.Size = b.size;
      pD3DKMTFreeGpuVirtualAddress(&fv);
   }
   D3DKMT_DESTROYALLOCATION2 da = { 0 };
   da.hDevice = k->device;
   if (b.resource) {
      da.hResource = b.resource; /* dong ca resource da mo */
   } else {
      da.phAllocationList = &b.handle;
      da.AllocationCount = 1;
   }
   pD3DKMTDestroyAllocation2(&da);
}

/* Huy o thread nen neu co; khong thi huy ngay. Goi khi KHONG giu k->lock. */
static void
kmt_bo_destroy_async(struct fd_kmt *k, struct kmt_bo *pb)
{
   if (k->spare_thread && !k->closing) {
      EnterCriticalSection(&k->lock);
      if (k->nr_dead == k->max_dead) {
         unsigned n = k->max_dead ? k->max_dead * 2 : 32;
         struct kmt_bo *d = realloc(k->dead, n * sizeof(*d));
         if (d) {
            k->dead = d;
            k->max_dead = n;
         }
      }
      if (k->nr_dead < k->max_dead) {
         k->dead[k->nr_dead++] = *pb;
         k->dead_bytes += pb->size;
         LeaveCriticalSection(&k->lock);
         InterlockedIncrement(&k->nr_async_destroy);
         SetEvent(k->spare_event);
         return;
      }
      LeaveCriticalSection(&k->lock);
   }
   kmt_bo_destroy(k, pb);
}

/* Huy het hang cho (thread nen, purge khi het bo nho, close). */
static void
kmt_drain_dead(struct fd_kmt *k)
{
   for (;;) {
      EnterCriticalSection(&k->lock);
      if (!k->nr_dead) {
         LeaveCriticalSection(&k->lock);
         return;
      }
      struct kmt_bo b = k->dead[--k->nr_dead];
      k->dead_bytes -= b.size;
      LeaveCriticalSection(&k->lock);
      kmt_bo_destroy(k, &b);
   }
}

/* Lay ra (khi giu k->lock) khoi cache cu nhat; khoi du phong (fresh) chi lay
 * khi allow_fresh. Tra false neu khong co.
 */
static bool
cache_take_oldest_locked(struct fd_kmt *k, bool allow_fresh, struct kmt_bo *out)
{
   int best = -1;
   for (unsigned i = 0; i < k->nr_free; i++) {
      if (k->free_bos[i].fresh && !allow_fresh)
         continue;
      if (best < 0 || (LONG)(k->free_bos[i].cached_ms -
                             k->free_bos[best].cached_ms) < 0)
         best = (int)i;
   }
   if (best < 0)
      return false;
   *out = k->free_bos[best];
   k->free_bos[best] = k->free_bos[--k->nr_free];
   k->free_bytes -= out->size;
   return true;
}

/* Nhap allocation dung chung (vd texture D3D11 MISC_SHARED) vao device cua
 * loi: mo resource (handle NT neu is_nt, khong thi handle KMT toan cuc), lay
 * allocation dau tien, MakeResident + map GPU VA. Kich thuoc lay tu private
 * data cua KMD (kmd->alloc_size_from_privdata).
 */
int
fd_kmt_bo_import(struct fd_kmt *k, void *share, int is_nt, uint32_t *out_handle,
                 uint64_t *out_iova, uint64_t *out_size)
{
   static char rt[4096];
   NTSTATUS st;
   UINT total = 0, rsize = 0, nalloc = 0, rtsize = 0;
   if (is_nt) {
      D3DKMT_QUERYRESOURCEINFOFROMNTHANDLE q = { 0 };
      q.hDevice = k->device;
      q.hNtHandle = share;
      q.pPrivateRuntimeData = rt;
      q.PrivateRuntimeDataSize = sizeof(rt);
      st = pD3DKMTQueryResourceInfoFromNtHandle(&q);
      rtsize = q.PrivateRuntimeDataSize;
      total = q.TotalPrivateDriverDataSize;
      rsize = q.ResourcePrivateDriverDataSize;
      nalloc = q.NumAllocations;
   } else {
      D3DKMT_QUERYRESOURCEINFO q = { 0 };
      q.hDevice = k->device;
      q.hGlobalShare = (D3DKMT_HANDLE)(UINT_PTR)share;
      q.pPrivateRuntimeData = rt;
      q.PrivateRuntimeDataSize = sizeof(rt);
      st = pD3DKMTQueryResourceInfo(&q);
      rtsize = q.PrivateRuntimeDataSize;
      total = q.TotalPrivateDriverDataSize;
      rsize = q.ResourcePrivateDriverDataSize;
      nalloc = q.NumAllocations;
   }
   if (st || nalloc < 1) {
      err("import: QueryResourceInfo failed: 0x%08lx, %u allocations\n", (unsigned long)st, nalloc);
      return st ? st_to_errno(st) : -EINVAL;
   }

   char *tot = calloc(1, total + 16);
   char *rp = calloc(1, rsize + 16);
   D3DDDI_OPENALLOCATIONINFO2 *oi = calloc(nalloc, sizeof(*oi));
   D3DKMT_HANDLE hres = 0;
   if (!tot || !rp || !oi) {
      st = (NTSTATUS)0xC0000017;
      goto out;
   }
   if (is_nt) {
      D3DKMT_OPENRESOURCEFROMNTHANDLE o = { 0 };
      o.hDevice = k->device;
      o.hNtHandle = share;
      o.NumAllocations = nalloc;
      o.pOpenAllocationInfo2 = oi;
      o.pPrivateRuntimeData = rt;
      o.PrivateRuntimeDataSize = rtsize;
      o.pResourcePrivateDriverData = rp;
      o.ResourcePrivateDriverDataSize = rsize;
      o.pTotalPrivateDriverDataBuffer = tot;
      o.TotalPrivateDriverDataBufferSize = total;
      st = pD3DKMTOpenResourceFromNtHandle(&o);
      hres = o.hResource;
   } else {
      D3DKMT_OPENRESOURCE o = { 0 };
      o.hDevice = k->device;
      o.hGlobalShare = (D3DKMT_HANDLE)(UINT_PTR)share;
      o.NumAllocations = nalloc;
      o.pOpenAllocationInfo2 = oi;
      o.pPrivateRuntimeData = rt;
      o.PrivateRuntimeDataSize = rtsize;
      o.pResourcePrivateDriverData = rp;
      o.ResourcePrivateDriverDataSize = rsize;
      o.pTotalPrivateDriverDataBuffer = tot;
      o.TotalPrivateDriverDataBufferSize = total;
      st = pD3DKMTOpenResource(&o);
      hres = o.hResource;
   }
   if (st) {
      err("import: OpenResource failed: 0x%08lx\n", (unsigned long)st);
      goto out;
   }

   D3DKMT_HANDLE h = oi[0].hAllocation;
   const struct fdkmt_kmd_ops *kmd = k->gpu->kmd;
   {
      const uint32_t *pw = oi[0].pPrivateDriverData;
      unsigned n = oi[0].PrivateDriverDataSize / 4;
      dbg("import privdata %u B:", oi[0].PrivateDriverDataSize);
      for (unsigned i = 0; pw && i < n && i < 0x20; i++)
         dbg(" [%x]=%x", i, pw[i]);
      dbg("\n");
   }
   uint64_t bytes = kmd->alloc_size_from_privdata
                       ? kmd->alloc_size_from_privdata(oi[0].pPrivateDriverData,
                                                       oi[0].PrivateDriverDataSize)
                       : 0;
   if (!bytes) {
      st = (NTSTATUS)0xC000000D;
      goto fail_res;
   }
   bytes = (bytes + 0xFFF) & ~0xFFFull;

   D3DDDI_MAKERESIDENT mr = { 0 };
   mr.hPagingQueue = k->paging_queue;
   mr.NumAllocations = 1;
   mr.AllocationList = &h;
   st = pD3DKMTMakeResident(&mr);
   if (st == STATUS_PENDING)
      st = wait_paging(k, mr.PagingFenceValue) ? (NTSTATUS)0xC0000102 : 0;
   if (st) {
      err("import: MakeResident of %llu bytes failed: 0x%08lx\n", (unsigned long long)bytes, (unsigned long)st);
      goto fail_res;
   }

   D3DDDI_MAPGPUVIRTUALADDRESS map = { 0 };
   map.hPagingQueue = k->paging_queue;
   map.hAllocation = h;
   map.SizeInPages = (D3DGPU_SIZE_T)(bytes / 4096);
   map.Protection.Write = 1;
   map_range(k, &map);
   st = pD3DKMTMapGpuVirtualAddress(&map);
   if (st == STATUS_PENDING)
      st = wait_paging(k, map.PagingFenceValue) ? (NTSTATUS)0xC0000102 : 0;
   if (!st && gpu_gen(k) < 5 && (map.VirtualAddress >> 32)) {
      err("import: MapGpuVirtualAddress gave 0x%llx, above the 4 GB an a%uxx reaches\n",
          (unsigned long long)map.VirtualAddress, gpu_gen(k));
      st = (NTSTATUS)0xC0000017;
   }
   if (jr_on()) {
      const uint32_t *pw = oi[0].pPrivateDriverData;
      unsigned nw = oi[0].PrivateDriverDataSize / 4;
      jr("import of a shared texture: %llu bytes, %u bytes of the kernel driver's private data ([0] 0x%x [4] 0x%x [0xC] 0x%x "
         "[0xF] 0x%x [0x11] 0x%x): 0x%08lx, GPU address 0x%llx", (unsigned long long)bytes, oi[0].PrivateDriverDataSize,
         pw && nw > 0 ? pw[0] : 0, pw && nw > 4 ? pw[4] : 0, pw && nw > 0xC ? pw[0xC] : 0, pw && nw > 0xF ? pw[0xF] : 0,
         pw && nw > 0x11 ? pw[0x11] : 0, (unsigned long)st, (unsigned long long)map.VirtualAddress);
   }
   if (st) {
      err("import: MapGpuVirtualAddress of %llu bytes failed: 0x%08lx\n", (unsigned long long)bytes, (unsigned long)st);
      goto fail_res;
   }

   EnterCriticalSection(&k->lock);
   if (k->nr_bos == k->max_bos) {
      unsigned n = k->max_bos ? k->max_bos * 2 : 64;
      struct kmt_bo *nb = realloc(k->bos, n * sizeof(*nb));
      if (!nb) {
         LeaveCriticalSection(&k->lock);
         st = (NTSTATUS)0xC0000017;
         goto fail_res;
      }
      k->bos = nb;
      k->max_bos = n;
   }
   struct kmt_bo *bo = &k->bos[k->nr_bos++];
   memset(bo, 0, sizeof(*bo));
   bo->handle = h;
   bo->size = bytes;
   bo->iova = map.VirtualAddress;
   bo->resource = hres;
   LeaveCriticalSection(&k->lock);

   dbg("bo_import -> handle=0x%x iova=0x%llx size %llu\n", h,
       (unsigned long long)map.VirtualAddress, (unsigned long long)bytes);
   *out_handle = h;
   *out_iova = map.VirtualAddress;
   *out_size = bytes;
   goto out;

fail_res: {
      D3DKMT_DESTROYALLOCATION2 da = { 0 };
      da.hDevice = k->device;
      da.hResource = hres;
      pD3DKMTDestroyAllocation2(&da);
   }
out:
   free(tot);
   free(rp);
   free(oi);
   return st ? st_to_errno(st) : 0;
}

static int
kmt_bo_map_i(struct fd_kmt *k, uint32_t handle, void **out_ptr)
{
   *out_ptr = NULL;
   EnterCriticalSection(&k->lock);
   struct kmt_bo *bo = find_bo(k, handle);
   if (!bo) {
      LeaveCriticalSection(&k->lock);
      return -EINVAL;
   }
   if (!bo->map && bo->paging_value) {
      UINT64 v = bo->paging_value;
      LeaveCriticalSection(&k->lock);
      if (*k->paging_fence < v)
         wait_paging(k, v);
      EnterCriticalSection(&k->lock);
      bo = find_bo(k, handle);
      if (!bo) {
         LeaveCriticalSection(&k->lock);
         return -EINVAL;
      }
      if (*k->paging_fence >= v)
         bo->paging_value = 0;
   }
   if (!bo->map) {
      D3DKMT_LOCK2 lk = { 0 };
      lk.hDevice = k->device;
      lk.hAllocation = handle;
      NTSTATUS st = pD3DKMTLock2(&lk);
      if (st) {
         uint64_t size = bo->size;
         LeaveCriticalSection(&k->lock);
         err("Lock2 of a BO of %llu bytes (the CPU's view of it) failed: 0x%08lx\n",
             (unsigned long long)size, (unsigned long)st);
         return st_to_errno(st);
      }
      bo->map = lk.pData;
   }
   *out_ptr = bo->map;
   LeaveCriticalSection(&k->lock);
   return 0;
}

/* ------------------------------------------------------------------ */
/* Thong ke bo nho dinh ky                                            */
/* ------------------------------------------------------------------ */

void
fd_kmt_get_mem_stats(struct fd_kmt *k, struct fd_kmt_mem_stats *s)
{
   memset(s, 0, sizeof(*s));
   EnterCriticalSection(&k->lock);
   for (unsigned i = 0; i < k->nr_bos; i++) {
      const struct kmt_bo *b = &k->bos[i];
      s->live_count++;
      s->live_bytes += b->size;
      if (b->map) {
         s->mapped_count++;
         s->mapped_bytes += b->size;
      }
      if (b->resource) {
         s->imported_count++;
         s->imported_bytes += b->size;
      }
   }
   for (unsigned i = 0; i < k->nr_free; i++) {
      const struct kmt_bo *b = &k->free_bos[i];
      s->cache_count++;
      s->cache_bytes += b->size;
      if (b->map)
         s->cache_mapped_bytes += b->size;
   }
   s->cache_limit = cache_max();
   s->unmaps = (uint32_t)k->nr_unmaps;
   s->alloc_fails = (uint32_t)k->nr_alloc_fails;
   s->last_fail_status = (uint32_t)k->last_fail_status;
   LeaveCriticalSection(&k->lock);

   /* Heap CRT cua module chua loi (libgallium_wgl.dll, /MT). UCRT dat heap
    * CRT = heap process nen so nay gom ca cap phat cua module khac trong
    * process. _heapwalk khoa heap luc duyet: chi goi tu thread thong ke.
    */
   static int walk = -1;
   if (walk < 0) {
      const char *e = getenv("FDKMT_HEAPWALK");
      walk = !(e && *e == '0');
   }
   if (!walk)
      return;

   /* HeapWalk khong khoa thi co the hong/lap mai khi thread khac cap phat:
    * khoa ca heap (moi malloc trong process cho) va do thoi gian.
    */
   LARGE_INTEGER t0, t1, f;
   QueryPerformanceCounter(&t0);
   HANDLE heap = GetProcessHeap();
   if (HeapLock(heap)) {
      PROCESS_HEAP_ENTRY e;
      memset(&e, 0, sizeof(e));
      while (HeapWalk(heap, &e)) {
         if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) {
            s->heap_used_count++;
            s->heap_used_bytes += e.cbData;
         } else if (!(e.wFlags & (PROCESS_HEAP_REGION |
                                  PROCESS_HEAP_UNCOMMITTED_RANGE))) {
            s->heap_free_bytes += e.cbData;
         }
      }
      s->heap_ok = GetLastError() == ERROR_NO_MORE_ITEMS;
      HeapUnlock(heap);
   }
   QueryPerformanceCounter(&t1);
   QueryPerformanceFrequency(&f);
   s->heap_walk_ms = (uint32_t)((t1.QuadPart - t0.QuadPart) * 1000 / f.QuadPart);
}

static struct { fd_kmt_stats_cb cb; void *data; } stats_cbs[4];

void
fd_kmt_add_stats_cb(fd_kmt_stats_cb cb, void *data)
{
   InitOnceExecuteOnce(&st_log_once, st_log_init, NULL, NULL);
   EnterCriticalSection(&stats_cb_lock);
   for (unsigned i = 0; i < 4; i++) {
      if (!stats_cbs[i].cb) {
         stats_cbs[i].cb = cb;
         stats_cbs[i].data = data;
         break;
      }
   }
   LeaveCriticalSection(&stats_cb_lock);
}

void
fd_kmt_remove_stats_cb(fd_kmt_stats_cb cb, void *data)
{
   InitOnceExecuteOnce(&st_log_once, st_log_init, NULL, NULL);
   EnterCriticalSection(&stats_cb_lock);
   for (unsigned i = 0; i < 4; i++)
      if (stats_cbs[i].cb == cb && stats_cbs[i].data == data)
         stats_cbs[i].cb = NULL;
   LeaveCriticalSection(&stats_cb_lock);
}

static void
mem_stats_log(struct fd_kmt *k)
{
   struct fd_kmt_mem_stats s;
   fd_kmt_get_mem_stats(k, &s);
   char line[2048];
   const double M = 1.0 / (1024 * 1024);
   snprintf(line, sizeof(line),
            "fdkmt mem: bo %u/%.2fMB (import %u/%.2fMB) | map %u/%.2fMB "
            "unmaps %u | cache %u/%.2fMB (map %.2fMB, limit %.0fMB) | "
            "heap used %u/%.2fMB free %.2fMB walk %ums%s | alloc fail %u last 0x%08x | spare made %ld used %ld | destroy bg %ld evict full %ld age %ld\n",
            s.live_count, s.live_bytes * M, s.imported_count,
            s.imported_bytes * M, s.mapped_count, s.mapped_bytes * M, s.unmaps,
            s.cache_count, s.cache_bytes * M, s.cache_mapped_bytes * M,
            s.cache_limit * M, s.heap_used_count, s.heap_used_bytes * M,
            s.heap_free_bytes * M, s.heap_walk_ms, s.heap_ok ? "" : " (heapwalk loi)",
            s.alloc_fails, s.last_fail_status, k->nr_spare_made, k->nr_spare_used,
            k->nr_async_destroy, k->nr_evict_full, k->nr_evict_age);
   size_t n = strlen(line) - 1;   /* bo '\n', them phan cua Mesa */
   InitOnceExecuteOnce(&st_log_once, st_log_init, NULL, NULL);
   EnterCriticalSection(&stats_cb_lock);
   for (unsigned i = 0; i < 4 && n + 4 < sizeof(line); i++) {
      if (!stats_cbs[i].cb)
         continue;
      memcpy(line + n, " | ", 4);
      n += 3;
      stats_cbs[i].cb(line + n, sizeof(line) - n - 2, stats_cbs[i].data);
      line[sizeof(line) - 3] = 0;
      n = strlen(line);
   }
   LeaveCriticalSection(&stats_cb_lock);
   line[n] = '\n';
   line[n + 1] = 0;
   OutputDebugStringA(line);
   st_log_line(line);
}

/* Megler: every 10 s by default only where MESA_LOG_DIR is (the flag
 * mesa-diag): the line goes into fdkmt.log and to OutputDebugString alone, and
 * walking the process's heap holds every malloc of the app's while it goes.
 * FDKMT_MEMSTATS_S given asks for it in any case.
 */
static DWORD
mem_stats_period_ms(void)
{
   const char *e = getenv("FDKMT_MEMSTATS_S");
   if (!e && !st_dir())
      return 0;
   return (e ? (DWORD)strtoul(e, NULL, 0) : 10) * 1000;
}

static DWORD WINAPI
mem_stats_thread(void *arg)
{
   struct fd_kmt *k = arg;
   DWORD period = mem_stats_period_ms();
   while (WaitForSingleObject(k->mem_stop, period) == WAIT_TIMEOUT)
      mem_stats_log(k);
   mem_stats_log(k);   /* lan cuoi luc dong */
   return 0;
}

static void
mem_stats_start(struct fd_kmt *k)
{
   if (!mem_stats_period_ms())
      return;
   k->mem_stop = CreateEventW(NULL, TRUE, FALSE, NULL);
   if (k->mem_stop)
      k->mem_thread = CreateThread(NULL, 0, mem_stats_thread, k, 0, NULL);
}

/* Bo map CPU (Unlock2). Lan fd_kmt_bo_map sau se Lock2 lai. */
int
fd_kmt_bo_unmap(struct fd_kmt *k, uint32_t handle)
{
   EnterCriticalSection(&k->lock);
   struct kmt_bo *bo = find_bo(k, handle);
   if (!bo || !bo->map) {
      LeaveCriticalSection(&k->lock);
      return bo ? 0 : -EINVAL;
   }
   D3DKMT_UNLOCK2 ul = { 0 };
   ul.hDevice = k->device;
   ul.hAllocation = handle;
   NTSTATUS st = pD3DKMTUnlock2(&ul);
   if (!st) {
      bo->map = NULL;
      InterlockedIncrement(&k->nr_unmaps);
   }
   LeaveCriticalSection(&k->lock);
   return st ? st_to_errno(st) : 0;
}

/* Thu nghiem: Unlock2 + Lock2 lai (xem KMD co don cache CPU khong).
 * Tra con tro moi (co the khac con tro cu).
 */
int
fd_kmt_bo_cpu_sync(struct fd_kmt *k, uint32_t handle, void **out_ptr)
{
   EnterCriticalSection(&k->lock);
   struct kmt_bo *bo = find_bo(k, handle);
   if (!bo || !bo->map) {
      LeaveCriticalSection(&k->lock);
      return -EINVAL;
   }
   D3DKMT_UNLOCK2 ul = { 0 };
   ul.hDevice = k->device;
   ul.hAllocation = handle;
   NTSTATUS st = pD3DKMTUnlock2(&ul);
   if (st) {
      LeaveCriticalSection(&k->lock);
      return st_to_errno(st);
   }
   D3DKMT_LOCK2 lk = { 0 };
   lk.hDevice = k->device;
   lk.hAllocation = handle;
   st = pD3DKMTLock2(&lk);
   bo->map = st ? NULL : lk.pData;
   *out_ptr = bo->map;
   LeaveCriticalSection(&k->lock);
   return st ? st_to_errno(st) : 0;
}

int
fd_kmt_bo_wait(struct fd_kmt *k, uint32_t handle, uint32_t op,
               uint64_t timeout_ns)
{
   /* Nhu msm: CPU chi doc -> chi can cho lan GPU GHI cuoi; CPU ghi -> cho
    * moi lan GPU dung (doc lan ghi). IB (cmds) khong co co -> last_fence.
    * Luu y: Mesa softpin dat moi BO la READ|WRITE (FD_RELOC_FLAGS_INIT) nen
    * hien write_fence == last_fence; co tac dung khi Mesa gan co chinh xac.
    */
   EnterCriticalSection(&k->lock);
   struct kmt_bo *bo = find_bo(k, handle);
   uint32_t f = 0;
   if (bo)
      f = (op & FD_KMT_PREP_WRITE) || !(op & FD_KMT_PREP_READ) ? bo->last_fence
                                                              : bo->write_fence;
   LeaveCriticalSection(&k->lock);
   if (!f)
      return 0;
   if (timeout_ns == 0)
      return (*k->fence_cpu >= f) ? 0 : -EBUSY;
   return fd_kmt_fence_wait(k, f, timeout_ns);
}

/* ------------------------------------------------------------------ */
/* Submit / fence                                                     */
/* ------------------------------------------------------------------ */

/* FDKMT_DUMP_FAIL=1: ghi IB bi KMD tu choi ra %TEMP%/fdkmt_fail_<n>.bin
 * (header 16 byte: iova lo/hi, so dword, NTSTATUS; sau do la cac dword IB).
 */
static void
dump_failed_ib(struct fd_kmt *k, const struct fd_kmt_cmd *c, NTSTATUS st)
{
   static LONG n;
   const char *e = getenv("FDKMT_DUMP_FAIL");
   if (!e || *e == '0')
      return;
   struct kmt_bo *bo = find_bo(k, c->handle);
   if (!bo || !bo->map || c->iova < bo->iova)
      return;
   const uint8_t *p = (const uint8_t *)bo->map + (size_t)(c->iova - bo->iova);
   char path[MAX_PATH];
   DWORD len = GetTempPathA(MAX_PATH, path);
   if (!len || len > MAX_PATH - 32)
      return;
   sprintf(path + len, "fdkmt_fail_%ld.bin", (long)InterlockedIncrement(&n));
   FILE *f = fopen(path, "wb");
   if (!f)
      return;
   uint32_t hdr[4] = { (uint32_t)c->iova, (uint32_t)(c->iova >> 32), c->size_dw,
                       (uint32_t)st };
   fwrite(hdr, 4, 4, f);
   fwrite(p, 4, c->size_dw, f);
   fclose(f);
}

static void dump_hang(struct fd_kmt *k, uint32_t waiting);
static int kmt_fence_wait_i(struct fd_kmt *k, uint32_t fence, uint64_t timeout_ns);

/* Megler: a submit's command buffers copied one after another into one
 * buffer, submitted as one command: Mesa's primary ring grows in pieces (a
 * GMEM pass of GTA: Vice City at 2560x1440 was three, of 3, 32 and 11 KB),
 * and the kernel makes each SubmitCommand a DMA packet of its own, which the
 * scheduler may run another context's between -- the compositor's, every
 * frame. A pass cut there went on after the compositor's had used GMEM, the
 * CCU and the registers its first piece had set up, and hung the GPU
 * (drivers/mesa-arm32/src/ISSUES.md, 1). On Linux the kernel runs a submit's
 * pieces back to back in its ring. The buffer is the slot's (*slot); false
 * where a piece has no CPU view to copy from, or no buffer could be had: then
 * the pieces go one by one, as before.
 */
static bool
kmt_one_buffer(struct fd_kmt *k, const struct fd_kmt_cmd *cmds, uint32_t nr,
               struct fd_kmt_cmd *out, unsigned *slot)
{
   uint64_t total = 0;
   for (uint32_t i = 0; i < nr; i++)
      total += cmds[i].size_dw * 4ull;
   unsigned s = (unsigned)InterlockedIncrement((volatile LONG *)&k->one_next) % 4;
   if (k->one[s].fence && *k->fence_cpu < k->one[s].fence &&
       kmt_fence_wait_i(k, k->one[s].fence, 5000000000ull))
      return false;
   if (k->one[s].size < total || !k->one[s].map) {
      if (k->one[s].handle) {
         EnterCriticalSection(&k->lock);
         struct kmt_bo *bo = find_bo(k, k->one[s].handle);
         struct kmt_bo b = bo ? *bo : (struct kmt_bo){ 0 };
         if (bo)
            *bo = k->bos[--k->nr_bos];
         LeaveCriticalSection(&k->lock);
         if (b.handle)
            kmt_bo_destroy(k, &b);
         memset(&k->one[s], 0, sizeof(k->one[s]));
      }
      uint64_t want = total < 0x40000 ? 0x40000 : (total + 0xFFFF) & ~0xFFFFull;
      /* (Write-combined, as Mesa's own command buffers: written once, in order,
       * and read by the GPU alone.)
       */
      uint32_t kflags = 0;
      uint32_t h = 0;
      uint64_t iova = 0;
      void *map = NULL;
      const char *stage = "";
      if (kmt_bo_create(k, want, kflags, &h, &iova, &stage))
         return false;
      k->one[s].handle = h;
      k->one[s].iova = iova;
      k->one[s].size = want;
      if (kmt_bo_map_i(k, h, &map) || !map)
         return false;
      k->one[s].map = map;
   }
   uint8_t *dst = k->one[s].map;
   for (uint32_t i = 0; i < nr; i++) {
      size_t n = cmds[i].size_dw * 4u;
      EnterCriticalSection(&k->lock);
      struct kmt_bo *bo = find_bo(k, cmds[i].handle);
      const uint8_t *src = bo && bo->map && cmds[i].iova >= bo->iova
                              ? (const uint8_t *)bo->map + (size_t)(cmds[i].iova - bo->iova) : NULL;
      LeaveCriticalSection(&k->lock);
      if (!src)
         return false;
      memcpy(dst, src, n);
      dst += n;
   }
   out->iova = k->one[s].iova;
   out->size_dw = (uint32_t)(total / 4);
   out->handle = k->one[s].handle;
   *slot = s;
   return true;
}

/* Megler: what the kernel says of the device the first time a submit is
 * refused -- its execution state (3: hung, 6 and 7: a DMA or page fault) and,
 * for a page fault, where -- and the last submits before it, with how long
 * ago each was made: a hung GPU otherwise showed only as submits refused with
 * 0xc01e0200 from then on. FDKMT_DUMP_HANG=1 also writes them to %TEMP%.
 */
static void
device_lost_report(struct fd_kmt *k, NTSTATUS why)
{
   static LONG said;
   if (InterlockedExchange(&said, 1))
      return;
   D3DKMT_GETDEVICESTATE ds = { 0 };
   ds.hDevice = k->device;
   ds.StateType = D3DKMT_DEVICESTATE_EXECUTION;
   NTSTATUS st = pD3DKMTGetDeviceState(&ds);
   err("device lost (0x%08lx): execution state %d (GetDeviceState 0x%08lx)\n", (unsigned long)why,
       (int)ds.ExecutionState, (unsigned long)st);
   memset(&ds, 0, sizeof(ds));
   ds.hDevice = k->device;
   ds.StateType = D3DKMT_DEVICESTATE_PAGE_FAULT;
   st = pD3DKMTGetDeviceState(&ds);
   err("page fault state (0x%08lx): address 0x%llx, stage %d, bind entry %u, flags 0x%x, error 0x%x, primitive %llu\n",
       (unsigned long)st, (unsigned long long)ds.PageFaultState.FaultedVirtualAddress,
       (int)ds.PageFaultState.FaultedPipelineStage, ds.PageFaultState.FaultedBindTableEntry,
       *(const UINT *)&ds.PageFaultState.PageFaultFlags, *(const UINT *)&ds.PageFaultState.FaultErrorCode,
       (unsigned long long)ds.PageFaultState.FaultedPrimitiveAPISequenceNumber);
   LARGE_INTEGER now, f;
   QueryPerformanceCounter(&now);
   QueryPerformanceFrequency(&f);
   err("fence done %llu of %u submitted\n", (unsigned long long)*k->fence_cpu, k->seqno);
   jr_end("failed: a submit was refused (0x%08lx): the device's execution state %d (3 hung, 6 or 7 a fault), the page "
          "fault at 0x%llx; the GPU done through fence %llu of %u", (unsigned long)why, (int)device_execution_state(k),
          (unsigned long long)ds.PageFaultState.FaultedVirtualAddress, (unsigned long long)*k->fence_cpu, k->seqno);
   for (unsigned h = 0; h < 16; h++) {
      unsigned i = (k->hist_pos + h) % 16;
      if (!k->hist[i].seq)
         continue;
      err("  submit %u: iova 0x%llx, %u dwords, %.1f ms ago%s\n", k->hist[i].seq,
          (unsigned long long)k->hist[i].cmd.iova, k->hist[i].cmd.size_dw,
          (now.QuadPart - k->hist[i].t) * 1000.0 / f.QuadPart,
          k->hist[i].seq <= *k->fence_cpu ? " (done)" : "");
   }
   dump_hang(k, k->seqno);
}

/* Megler: the device's execution state (D3DKMT_DEVICEEXECUTION_*), 0 where
 * the kernel does not say it.
 */
static int
device_execution_state(struct fd_kmt *k)
{
   D3DKMT_GETDEVICESTATE ds = { 0 };
   ds.hDevice = k->device;
   ds.StateType = D3DKMT_DEVICESTATE_EXECUTION;
   return pD3DKMTGetDeviceState(&ds) ? 0 : (int)ds.ExecutionState;
}

static int
kmt_submit_i(struct fd_kmt *k, const struct fd_kmt_cmd *cmds,
              uint32_t nr_cmds, const struct fd_kmt_bo_ref *bos,
              uint32_t nr_bos, uint32_t *out_fence)
{
   NTSTATUS st;
   *out_fence = 0;

   /* Megler: a device the kernel has reset takes nothing more; every submit
    * into it was refused (0xc01e0200) and said so, at 55 frames a second.
    * Mesa writes the refused submit's fence itself and lets go of what it
    * used (megler-0031), and tells the app (FD_GLOBAL_FAULTS: fd_kmt_faults).
    */
   if (k->lost)
      return -EIO;

   /* Megler: one command for the submit, its pieces in one buffer
    * (kmt_one_buffer); FDKMT_SPLIT_SUBMITS=1 submits them one by one, as before.
    */
   static int split = -1;
   if (split < 0) {
      const char *e = getenv("FDKMT_SPLIT_SUBMITS");
      split = e && *e == '1';
   }
   const struct fd_kmt_cmd *all = cmds;
   uint32_t nr_all = nr_cmds;
   struct fd_kmt_cmd one;
   unsigned one_slot = ~0u;
   if (nr_cmds > 1 && !split && kmt_one_buffer(k, cmds, nr_cmds, &one, &one_slot)) {
      cmds = &one;
      nr_cmds = 1;
   }

   jr_fences(k);
   EnterCriticalSection(&k->lock);

   /* Megler: the journal's first submits (an unverified GPU): each said, and
    * the first ones dumped, before the kernel has them.
    */
   uint32_t next = k->seqno + 1;
   bool said = false;
   if (jr_on()) {
      if (!jr_first_seq)
         jr_first_seq = next;
      said = next < jr_first_seq + JR_SUBMITS;
   }
   if (said) {
      uint32_t n = next - jr_first_seq + 1;
      bool dumped = n <= JR_DUMPS;
      if (dumped)
         jr_dump_submit(k, n, next, cmds, nr_cmds);
      char where[48] = "";
      if (dumped)
         snprintf(where, sizeof(where), "; its command buffers in fdkmt-submit-%u.bin", n);
      jr("submit %u (fence %u): %u dwords at 0x%llx in %u command(s) (%u piece(s) from Mesa), %u buffers; the GPU done "
         "through fence %llu%s", n, next, cmds[0].size_dw, (unsigned long long)cmds[0].iova, nr_cmds, nr_all, nr_bos,
         (unsigned long long)*k->fence_cpu, where);
   }

   if (k->paging_pending && *k->paging_fence < k->paging_pending) {
      /* BO moi chua resident xong: context GPU cho paging fence. */
      D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMGPU wg = { 0 };
      UINT64 v = k->paging_pending;
      wg.hContext = k->context;
      wg.ObjectCount = 1;
      wg.ObjectHandleArray = &k->paging_sync;
      wg.MonitoredFenceValueArray = &v;
      if (pD3DKMTWaitForSynchronizationObjectFromGpu(&wg)) {
         /* loi: cho tren CPU cho chac */
         LeaveCriticalSection(&k->lock);
         wait_paging(k, v);
         EnterCriticalSection(&k->lock);
      }
      k->paging_pending = 0;
   } else {
      k->paging_pending = 0;
   }

   for (uint32_t i = 0; i < nr_cmds; i++) {
      D3DKMT_SUBMITCOMMAND sc = { 0 };
      sc.Commands = cmds[i].iova;
      sc.CommandLength = cmds[i].size_dw * 4;
      sc.BroadcastContextCount = 1;
      sc.BroadcastContext[0] = k->context;
      sc.pPrivateDriverData = k->priv;
      sc.PrivateDriverDataSize = k->priv_size;
      st = pD3DKMTSubmitCommand(&sc);
      if (st) {
         device_lost_report(k, st);
         /* (Hung, reset, a fault: lost for good, said once -- whatever the
          * report above said, which is said once a process. Active: refused
          * for something else, and the device goes on.)
          */
         int state = device_execution_state(k);
         if (state != D3DKMT_DEVICEEXECUTION_ACTIVE && !InterlockedExchange(&k->lost, 1))
            err("device lost for good (0x%08lx): execution state %d; every submit is refused from now on\n",
                (unsigned long)st, state);
         LeaveCriticalSection(&k->lock);
         err("SubmitCommand(iova=0x%llx len=%u priv=%u) failed: 0x%08lx\n",
             (unsigned long long)cmds[i].iova, cmds[i].size_dw * 4,
             k->priv_size, (unsigned long)st);
         dump_failed_ib(k, &cmds[i], st);
         return st_to_errno(st);
      }
   }

   uint32_t seq = ++k->seqno;
   if (said) {
      jr("submit %u (fence %u): SubmitCommand 0", seq - jr_first_seq + 1, seq);
      InterlockedExchange(&jr_live, 1);
   }
   dump_submit(k, seq, cmds, nr_cmds);
   if (k->gq_thread) {
      if (k->gq_head - k->gq_tail >= 256)
         k->gq_tail++;   /* day: bo muc cu nhat */
      k->gq[k->gq_head % 256].seq = seq;
      k->gq[k->gq_head % 256].t = qpc_now();
      k->gq_head++;
      SetEvent(k->gq_event);
   }
   for (uint32_t i = 0; i < nr_cmds; i++) {
      k->hist[k->hist_pos % 16].seq = seq;
      k->hist[k->hist_pos % 16].cmd = cmds[i];
      {
         LARGE_INTEGER now;
         QueryPerformanceCounter(&now);
         k->hist[k->hist_pos % 16].t = now.QuadPart;
      }
      k->hist_pos++;
   }
   UINT64 value = seq;
   D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 sg = { 0 };
   sg.ObjectCount = 1;
   sg.ObjectHandleArray = &k->fence;
   sg.BroadcastContextCount = 1;
   sg.BroadcastContextArray = &k->context;
   sg.MonitoredFenceValueArray = &value;
   st = pD3DKMTSignalSynchronizationObjectFromGpu2(&sg);
   if (st) {
      LeaveCriticalSection(&k->lock);
      err("SignalSynchronizationObjectFromGpu2 failed: 0x%08lx\n", (unsigned long)st);
      return st_to_errno(st);
   }

   for (uint32_t i = 0; i < nr_bos; i++) {
      struct kmt_bo *bo = find_bo(k, bos[i].handle);
      if (bo) {
         bo->last_fence = seq;
         if (bos[i].flags & FD_KMT_PREP_WRITE)
            bo->write_fence = seq;
      }
   }
   for (uint32_t i = 0; i < nr_all; i++) {
      struct kmt_bo *bo = find_bo(k, all[i].handle);
      if (bo)
         bo->last_fence = seq;
   }
   if (one_slot != ~0u)
      k->one[one_slot].fence = seq;
   LeaveCriticalSection(&k->lock);

   dbg("submit %u IB -> fence %u\n", nr_cmds, seq);
   *out_fence = seq;
   return 0;
}


/* ---- Dump khi GPU treo (FDKMT_DUMP_HANG=1) ------------------------------
 * File %TEMP%/fdkmt_hang_<n>.bin: chuoi khoi { u32 magic 'IBDP', u32 fence,
 * u64 iova, u32 so dword, u32 cap (1 = IB1, 2 = IB2), dword... }.
 */
static FILE *
hang_open(void)
{
   static LONG n;
   char path[MAX_PATH];
   /* Megler: beside fdkmt.log where MESA_LOG_DIR names a folder (the flag
    * mesa-diag: the app's LocalState, whose log copies take the first two
    * dumps, Save All Logs) -- an app's %TEMP% is nowhere a user can reach.
    */
   const char *dir = st_dir();
   if (dir) {
      int m = snprintf(path, sizeof(path), "%s\\fdkmt_hang_%ld.bin", dir, (long)InterlockedIncrement(&n));
      return m > 0 && m < (int)sizeof(path) ? fopen(path, "wb") : NULL;
   }
   DWORD len = GetTempPathA(MAX_PATH, path);
   if (!len || len > MAX_PATH - 32)
      return NULL;
   sprintf(path + len, "fdkmt_hang_%ld.bin", (long)InterlockedIncrement(&n));
   return fopen(path, "wb");
}

static const uint32_t *
iova_to_ptr(struct fd_kmt *k, uint64_t iova, uint32_t dw)
{
   for (unsigned i = 0; i < k->nr_bos; i++) {
      struct kmt_bo *b = &k->bos[i];
      if (b->map && iova >= b->iova && iova + dw * 4ull <= b->iova + b->size)
         return (const uint32_t *)((const uint8_t *)b->map + (size_t)(iova - b->iova));
   }
   return NULL;
}

static void
hang_write(FILE *f, uint32_t fence, uint64_t iova, const uint32_t *p, uint32_t dw,
           uint32_t level)
{
   uint32_t hdr[6] = { 0x50444249u, fence, (uint32_t)iova, (uint32_t)(iova >> 32), dw,
                       level };
   fwrite(hdr, 4, 6, f);
   fwrite(p, 4, dw, f);
}

/* An IB2 written after the IB1 that calls it (ib_calls), where the core has a
 * CPU view of it.
 */
struct ib2_out {
   struct fd_kmt *k;
   FILE *f;
   uint32_t seq;
};

static void
ib2_write(void *ctx, uint64_t iova, uint32_t dw)
{
   struct ib2_out *o = ctx;
   const uint32_t *q = iova_to_ptr(o->k, iova, dw);
   if (q)
      hang_write(o->f, o->seq, iova, q, dw, 2);
}

/* Megler: the journal's dump of a submit (kmt_submit_i): its IB1s and the
 * IB2s they call, then the BOs alive ('BOLS', as dump_hang), in
 * fdkmt-submit-<n>.bin beside the journal -- put on the disk before the submit
 * goes to the kernel, so that it is there whatever the GPU does with it.
 * Called holding k->lock.
 */
struct membuf {
   uint8_t *p;
   size_t len, cap;
};

static void
mb_add(struct membuf *b, const void *data, size_t n)
{
   if (b->len + n > b->cap) {
      size_t cap = (b->cap ? b->cap * 2 : 65536) + n;
      uint8_t *q = realloc(b->p, cap);
      if (!q)
         return;
      b->p = q;
      b->cap = cap;
   }
   memcpy(b->p + b->len, data, n);
   b->len += n;
}

static void
mb_ib(struct membuf *b, uint32_t seq, uint64_t iova, const uint32_t *p,
      uint32_t dw, uint32_t level)
{
   uint32_t hdr[6] = { 0x50444249u, seq, (uint32_t)iova, (uint32_t)(iova >> 32), dw,
                       level };
   mb_add(b, hdr, sizeof(hdr));
   mb_add(b, p, dw * 4u);
}

struct ib2_mem {
   struct fd_kmt *k;
   struct membuf *b;
   uint32_t seq;
};

static void
ib2_mem(void *ctx, uint64_t iova, uint32_t dw)
{
   struct ib2_mem *o = ctx;
   const uint32_t *q = iova_to_ptr(o->k, iova, dw);
   if (q)
      mb_ib(o->b, o->seq, iova, q, dw, 2);
}

static void
jr_dump_submit(struct fd_kmt *k, uint32_t n, uint32_t seq,
               const struct fd_kmt_cmd *cmds, uint32_t nr_cmds)
{
   char path[MAX_PATH];
   WCHAR wpath[MAX_PATH];
   int m = snprintf(path, sizeof(path), "%s\\fdkmt-submit-%u.bin", jr_dir, n);
   if (m <= 0 || m >= (int)sizeof(path) ||
       !MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath, MAX_PATH))
      return;
   struct membuf b = { 0 };
   struct ib2_mem o = { k, &b, seq };
   for (uint32_t c = 0; c < nr_cmds; c++) {
      const uint32_t *p = iova_to_ptr(k, cmds[c].iova, cmds[c].size_dw);
      if (!p)
         continue;
      mb_ib(&b, seq, cmds[c].iova, p, cmds[c].size_dw, 1);
      ib_calls(gpu_gen(k), p, cmds[c].size_dw, ib2_mem, &o);
   }
   uint32_t bh[2] = { 0x534c4f42u, k->nr_bos };
   mb_add(&b, bh, sizeof(bh));
   for (unsigned i = 0; i < k->nr_bos; i++) {
      uint64_t e2[2] = { k->bos[i].iova, k->bos[i].size };
      mb_add(&b, e2, sizeof(e2));
   }
   if (b.p && b.len)
      jr_put(wpath, b.p, b.len, true);
   free(b.p);
}

/* FDKMT_DUMP_SUBMITS=N: ghi IB1 + IB2 cua N submit dau tien vao
 * %TEMP%\fdkmt_sub.bin (cung format voi dump treo). Goi khi giu k->lock.
 */
static void
dump_submit(struct fd_kmt *k, uint32_t seq, const struct fd_kmt_cmd *cmds,
            uint32_t nr_cmds)
{
   static int lim = -1;
   static LONG done;
   if (lim < 0) {
      const char *e = getenv("FDKMT_DUMP_SUBMITS");
      lim = e ? atoi(e) : 0;
   }
   if (lim <= 0 || done >= lim)
      return;
   done++;
   char path[MAX_PATH];
   DWORD len = GetTempPathA(MAX_PATH, path);
   if (!len || len > MAX_PATH - 32)
      return;
   strcpy(path + len, "fdkmt_sub.bin");
   FILE *f = fopen(path, done == 1 ? "wb" : "ab");
   if (!f)
      return;
   for (uint32_t c = 0; c < nr_cmds; c++) {
      const uint32_t *p = iova_to_ptr(k, cmds[c].iova, cmds[c].size_dw);
      if (!p)
         continue;
      hang_write(f, seq, cmds[c].iova, p, cmds[c].size_dw, 1);
      struct ib2_out o = { k, f, seq };
      ib_calls(gpu_gen(k), p, cmds[c].size_dw, ib2_write, &o);
   }
   fclose(f);
}

static void
dump_hang(struct fd_kmt *k, uint32_t waiting)
{
   /* Bat: env FDKMT_DUMP_HANG=1 hoac file %TEMP%\fdkmt_dump_hang.on (app UWP). */
   static int on = -1;
   if (on < 0) {
      const char *e = getenv("FDKMT_DUMP_HANG");
      if (e) {
         on = *e && *e != '0';
      } else {
         char p[MAX_PATH];
         on = temp_path(p, "fdkmt_dump_hang.on") &&
              GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
      }
   }
   if (!on)
      return;
   /* moi fence treo chi dump 1 lan (app cho lai nhieu lan voi timeout 1 s) */
   static uint32_t last_dumped;
   if (waiting <= last_dumped)
      return;
   last_dumped = waiting;
   {
      char line[128];
      snprintf(line, sizeof(line), "fdkmt hang: dump fence %u (gpu xong %llu)\n",
               waiting, (unsigned long long)*k->fence_cpu);
      st_log_line(line);
   }
   EnterCriticalSection(&k->lock);
   FILE *f = hang_open();
   if (f) {
      uint64_t done = *k->fence_cpu;
      for (unsigned h = 0; h < 16; h++) {
         const struct fd_kmt_cmd *c = &k->hist[h].cmd;
         if (!k->hist[h].seq || k->hist[h].seq <= done)
            continue;
         const uint32_t *p = iova_to_ptr(k, c->iova, c->size_dw);
         if (!p)
            continue;
         hang_write(f, k->hist[h].seq, c->iova, p, c->size_dw, 1);
         /* IB2: CP_INDIRECT_BUFFER(_PFE/_PFD/_CHAIN), type 7 or type 3 (ib_calls) */
         struct ib2_out o = { k, f, k->hist[h].seq };
         ib_calls(gpu_gen(k), p, c->size_dw, ib2_write, &o);
      }
      /* Danh sach BO dang song: khoi 'BOLS' { u32 magic, u32 n, n x {u64 iova,
       * u64 size} } - de doi chieu dia chi trong IB voi BO con ton tai.
       */
      uint32_t bh[2] = { 0x534c4f42u, k->nr_bos };
      fwrite(bh, 4, 2, f);
      for (unsigned i = 0; i < k->nr_bos; i++) {
         uint64_t e2[2] = { k->bos[i].iova, k->bos[i].size };
         fwrite(e2, 8, 2, f);
      }
      fclose(f);
   }
   dbg("GPU treo? cho fence %u, da xong %llu -> da dump IB\n", waiting,
       (unsigned long long)*k->fence_cpu);
   LeaveCriticalSection(&k->lock);
}

static HANDLE
thread_event(struct fd_kmt *k)
{
   HANDLE ev = (HANDLE)TlsGetValue(k->wait_tls);
   if (!ev) {
      ev = CreateEventA(NULL, FALSE, FALSE, NULL);
      TlsSetValue(k->wait_tls, ev);
   }
   return ev;
}

static int
kmt_fence_wait_i(struct fd_kmt *k, uint32_t fence, uint64_t timeout_ns)
{
   if (*k->fence_cpu >= fence)
      return 0;
   if (timeout_ns == 0)
      return -ETIMEDOUT;

   /* Cho bang event cua kernel (Sleep(1) tren W10M ~15,6 ms -> rat cham). */
   HANDLE ev = thread_event(k);
   UINT64 value = fence;
   D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU w = { 0 };
   w.hDevice = k->device;
   w.ObjectCount = 1;
   w.ObjectHandleArray = &k->fence;
   w.FenceValueArray = &value;
   w.hAsyncEvent = ev;
   NTSTATUS st = ev ? pD3DKMTWaitForSynchronizationObjectFromCpu(&w) : -1;
   if (st == 0) {
      DWORD ms = timeout_ns == UINT64_MAX ? INFINITE
                 : (DWORD)((timeout_ns + 999999) / 1000000);
      DWORD r;
      if (ms >= 1000) {
         /* sau 900 ms chua xong: co the GPU treo -> dump IB roi cho tiep
          * (Megler cho khung voi timeout 1 s nen nguong phai < 1 s). */
         r = WaitForSingleObject(ev, 900);
         if (r != WAIT_OBJECT_0 && *k->fence_cpu < fence) {
            dump_hang(k, fence);
            r = WaitForSingleObject(ev, ms == INFINITE ? INFINITE : ms - 900);
         }
      } else {
         r = WaitForSingleObject(ev, ms);
      }
      if (r == WAIT_OBJECT_0 || *k->fence_cpu >= fence) {
         jr_fences(k);
         return 0;
      }
      dbg("fence_wait %u timeout (hien tai %llu)\n", fence,
          (unsigned long long)*k->fence_cpu);
      if (jr_live)
         jr("fence %u: not reached in %lu ms; the GPU done through %llu, the device's execution state %d", fence,
            (unsigned long)ms, (unsigned long long)*k->fence_cpu, device_execution_state(k));
      return -ETIMEDOUT;
   }

   /* Du phong: poll. */
   dbg("WaitForSynchronizationObjectFromCpu 0x%08lx, poll\n", (unsigned long)st);
   ULONGLONG start = GetTickCount64();
   ULONGLONG limit_ms = timeout_ns == UINT64_MAX ? ~0ull : timeout_ns / 1000000;
   for (unsigned spin = 0;; spin++) {
      if (*k->fence_cpu >= fence)
         return 0;
      if (GetTickCount64() - start >= limit_ms)
         return -ETIMEDOUT;
      Sleep(spin < 1000 ? 0 : 1);
   }
}

/* ------------------------------------------------------------------ */
/* API cong khai: bao lop do thoi gian                               */
/* ------------------------------------------------------------------ */
/* Nguong (ms) ghi log bo_alloc cham; -1 = tat. */
static int
alloc_log_ms(void)
{
   static volatile LONG v = -2;
   if (v != -2)
      return v;
   int r = -1;
   const char *e = getenv("FDKMT_ALLOC_LOG");
   if (e) {
      r = (*e >= '0' && *e <= '9') ? atoi(e) : -1;
   } else {
      char p[MAX_PATH];
      /* Chi can file ton tai (nhu fdkmt_wait_stacks.on): file tao qua telnet
       * mang ACL cua SYSTEM, app UWP doc thuoc tinh duoc nhung fopen bi tu
       * choi -> truoc day lang lang tat. Doc duoc noi dung thi lay nguong.
       */
      if (temp_path(p, "fdkmt_alloc_log.on") &&
          GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) {
         r = 5;
         FILE *fp = fopen(p, "r");
         if (fp) {
            char buf[16] = "";
            if (fgets(buf, sizeof(buf), fp) && buf[0] >= '0' && buf[0] <= '9')
               r = atoi(buf);
            fclose(fp);
         }
      }
   }
   if (InterlockedCompareExchange(&v, r, -2) == -2 && r >= 0) {
      char line[96];
      snprintf(line, sizeof(line), "fdkmt alloc log: >= %d ms\n", r);
      st_log_line(line);
   }
   return v;
}

#define TIMED(i, expr) do { LARGE_INTEGER t0_; QueryPerformanceCounter(&t0_); expr; st_add(i, t0_); } while (0)

int
fd_kmt_bo_alloc(struct fd_kmt *k, uint64_t size, uint32_t flags,
                uint32_t *out_handle, uint64_t *out_iova)
{
   int r;
   int thr = alloc_log_ms();
   if (thr < 0) {
      TIMED(ST_ALLOC, r = kmt_bo_alloc_i(k, size, flags, out_handle, out_iova));
      return r;
   }
   tl_alloc_path = "?";
   memset(tl_alloc_ticks, 0, sizeof(tl_alloc_ticks));
   LARGE_INTEGER t0, f;
   QueryPerformanceCounter(&t0);
   r = kmt_bo_alloc_i(k, size, flags, out_handle, out_iova);
   LONG64 dt = qpc_now() - t0.QuadPart;
   st_add(ST_ALLOC, t0);
   QueryPerformanceFrequency(&f);
   double ms = dt * 1000.0 / f.QuadPart;
   if (ms >= thr) {
      double m = 1000.0 / f.QuadPart;
      char line[400];
      EnterCriticalSection(&k->lock);
      unsigned long long fb = k->free_bytes, h0 = k->large_hint[0],
                         h1 = k->large_hint[1];
      unsigned nf = k->nr_free;
      LeaveCriticalSection(&k->lock);
      snprintf(line, sizeof(line),
               "alloc slow: %.1fms size %llu (%.2fMB) flags 0x%x %s%s r=%d "
               "[create %.1f resident %.1f mapva %.1f clear %.1f purge %.1f reap %.1f lock %.1f] "
               "cache %u/%.1fMB hint %.1f/%.1fMB t%lu\n",
               ms, (unsigned long long)size, size / 1048576.0, flags,
               tl_alloc_path, size > (32ull << 20) ? " >32MB" : "", r,
               tl_alloc_ticks[AS_CREATE] * m, tl_alloc_ticks[AS_RESIDENT] * m,
               tl_alloc_ticks[AS_MAPVA] * m, tl_alloc_ticks[AS_CLEAR] * m,
               tl_alloc_ticks[AS_PURGE] * m, tl_alloc_ticks[AS_REAP] * m,
               tl_alloc_ticks[AS_LOCK] * m, nf, fb / 1048576.0, h0 / 1048576.0,
               h1 / 1048576.0, (unsigned long)GetCurrentThreadId());
      st_log_line(line);
   }
   return r;
}

void
fd_kmt_bo_free(struct fd_kmt *k, uint32_t handle)
{
   TIMED(ST_FREE, kmt_bo_free_i(k, handle));
}

int
fd_kmt_bo_map(struct fd_kmt *k, uint32_t handle, void **out_ptr)
{
   int r;
   TIMED(ST_MAP, r = kmt_bo_map_i(k, handle, out_ptr));
   return r;
}

int
fd_kmt_submit(struct fd_kmt *k, const struct fd_kmt_cmd *cmds,
              uint32_t nr_cmds, const struct fd_kmt_bo_ref *bos,
              uint32_t nr_bos, uint32_t *out_fence)
{
   int r;
   TIMED(ST_SUBMIT, r = kmt_submit_i(k, cmds, nr_cmds, bos, nr_bos, out_fence));
   return r;
}

bool
fd_kmt_fence_signaled(struct fd_kmt *k, uint32_t fence)
{
   if (*k->fence_cpu < fence)
      return false;
   jr_fences(k);
   return true;
}

/* Megler: the core's self-test of a GPU it was never verified on (or any,
 * FDKMT_SELFTEST=1; none, FDKMT_SELFTEST=0), as fd_kmt_open's last step: LV's
 * fdkmt_probe in the open itself -- a command buffer of NOPs, then one that has
 * the command processor write 0xC0FFEE01 into a buffer (CP_MEM_WRITE: a type-7
 * packet and a 64-bit address on an a5xx, a type-3 one and a 32-bit address on
 * an a3xx or a4xx), each submitted as Mesa's are and its fence waited for 3 s
 * at most. A GPU that does not run them is not given Mesa's: the open fails,
 * EGL's display with it, and Megler draws the app with ANGLE (mesa_load), the
 * reason in its log ("mesa: fdkmt: self-test ..."). Each step is in the
 * journal before it is tried, so that a phone that restarts at one of them
 * says which.
 */
static unsigned
odd_parity(unsigned v)
{
   return (~0x6996u >> ((v ^ (v >> 16) ^ (v >> 8) ^ (v >> 4)) & 0xf)) & 1;
}

static uint32_t
pkt7(unsigned opcode, unsigned cnt)
{
   return 0x70000000u | (cnt & 0x3fff) | (odd_parity(cnt) << 15) | ((opcode & 0x7f) << 16) |
          (odd_parity(opcode) << 23);
}

static uint32_t
pkt3(unsigned opcode, unsigned cnt)
{
   return 0xc0000000u | ((cnt - 1) << 16) | ((opcode & 0xff) << 8);
}

#define SELFTEST_MAGIC 0xC0FFEE01u

static bool
selftest_run(struct fd_kmt *k, const char *what, uint32_t cmd_h, uint64_t cmd_va, unsigned dwords,
             uint32_t data_h)
{
   struct fd_kmt_cmd c = { 0 };
   struct fd_kmt_bo_ref refs[2] = { { 0 } };
   uint32_t fence = 0;
   c.iova = cmd_va;
   c.size_dw = dwords;
   c.handle = cmd_h;
   refs[0].handle = cmd_h;
   refs[0].flags = FD_KMT_PREP_READ;
   refs[1].handle = data_h;
   refs[1].flags = FD_KMT_PREP_WRITE;
   jr("self-test: %s, %u dwords at 0x%llx: submitting", what, dwords, (unsigned long long)cmd_va);
   LONG64 t0 = qpc_now();
   int r = kmt_submit_i(k, &c, 1, refs, 2, &fence);
   if (r) {
      err("self-test: %s: the kernel refused the submit (%d): Mesa is not used on this GPU\n", what, r);
      jr_end("failed: the self-test: %s was refused (%d)", what, r);
      return false;
   }
   r = kmt_fence_wait_i(k, fence, 3000000000ull);
   LARGE_INTEGER f;
   QueryPerformanceFrequency(&f);
   double ms = (qpc_now() - t0) * 1000.0 / f.QuadPart;
   if (r) {
      err("self-test: %s: its fence %u not reached in %.0f ms (the device's execution state %d): the GPU did not run "
          "it, and Mesa is not used on this GPU\n", what, fence, ms, device_execution_state(k));
      jr_end("failed: the self-test: %s did not finish in %.0f ms (fence %u; the GPU done through %llu; the device's "
             "execution state %d)", what, ms, fence, (unsigned long long)*k->fence_cpu, device_execution_state(k));
      return false;
   }
   jr("self-test: %s: done in %.1f ms (fence %u)", what, ms, fence);
   return true;
}

static bool
kmt_selftest(struct fd_kmt *k)
{
   const char *e = getenv("FDKMT_SELFTEST");
   bool on = e && *e ? *e != '0' : !k->gpu->verified;
   if (!on)
      return true;
   unsigned gen = gpu_gen(k);
   uint32_t cmd_h = 0, data_h = 0;
   uint64_t cmd_va = 0, data_va = 0;
   void *cmd_p = NULL, *data_p = NULL;
   bool ok = false;
   jr("self-test: the core's own command buffers first, as packets of an a%uxx", gen);
   if (kmt_bo_alloc_i(k, 65536, 0, &cmd_h, &cmd_va) || kmt_bo_alloc_i(k, 4096, 0, &data_h, &data_va) ||
       kmt_bo_map_i(k, cmd_h, &cmd_p) || kmt_bo_map_i(k, data_h, &data_p) || !cmd_p || !data_p) {
      err("self-test: its buffers could not be made: Mesa is not used on this GPU\n");
      jr_end("failed: the self-test's buffers could not be made");
      goto out;
   }
   volatile uint32_t *c = cmd_p, *d = data_p;
   unsigned n = 0;
   /* NOPs alone: the safest submit there is. */
   for (n = 0; n < 4; n++)
      c[n] = gen >= 5 ? pkt7(0x10 /* CP_NOP */, 0) : 0x80000000u /* type 2 */;
   MemoryBarrier();
   if (!selftest_run(k, gen >= 5 ? "4 NOPs (type 7)" : "4 NOPs (type 2)", cmd_h, cmd_va, n, data_h))
      goto out;
   n = 0;
   d[0] = 0;
   if (gen >= 5) {
      c[n++] = pkt7(0x3d /* CP_MEM_WRITE */, 3);
      c[n++] = (uint32_t)data_va;
      c[n++] = (uint32_t)(data_va >> 32);
      c[n++] = SELFTEST_MAGIC;
      while (n & 3)
         c[n++] = pkt7(0x10, 0);
   } else {
      c[n++] = pkt3(0x3d /* CP_MEM_WRITE */, 2);
      c[n++] = (uint32_t)data_va;
      c[n++] = SELFTEST_MAGIC;
      while (n & 3)
         c[n++] = 0x80000000u;
   }
   MemoryBarrier();
   if (!selftest_run(k, gen >= 5 ? "CP_MEM_WRITE (type 7)" : "CP_MEM_WRITE (type 3)", cmd_h, cmd_va, n, data_h))
      goto out;
   if (d[0] != SELFTEST_MAGIC) {
      err("self-test: the GPU ran CP_MEM_WRITE, but its buffer at 0x%llx holds 0x%08x, not 0x%08x: Mesa is not used on "
          "this GPU\n", (unsigned long long)data_va, d[0], SELFTEST_MAGIC);
      jr_end("failed: the self-test: CP_MEM_WRITE left 0x%08x at 0x%llx, not 0x%08x", d[0],
             (unsigned long long)data_va, SELFTEST_MAGIC);
      goto out;
   }
   jr("self-test: passed: the GPU ran the core's command buffers and wrote 0x%08x where they said; Mesa's own next",
      SELFTEST_MAGIC);
   ok = true;
out:
   if (data_h)
      kmt_bo_free_i(k, data_h);
   if (cmd_h)
      kmt_bo_free_i(k, cmd_h);
   return ok;
}

/* FDKMT_WAIT_STACKS=1: gom fd_kmt_fence_wait theo chuoi goi (toi da
 * WS_DEPTH frame, bo frame cua chinh ham nay), ghi moi 2 s vao fdkmt.log:
 * so lan, so lan that su phai cho (fence chua xong), tong/max thoi gian,
 * va chuoi goi dang module+offset (map bang llvm-symbolizer).
 */
#define WS_DEPTH 10
#define WS_SLOTS 64
struct ws_entry {
   void *pc[WS_DEPTH];
   unsigned depth;
   LONG count, blocked;
   LONG64 ticks, max_ticks;
};
static struct ws_entry ws_tab[WS_SLOTS];
static LONG ws_dropped;
static LONG64 ws_last;
static SRWLOCK ws_lock = SRWLOCK_INIT;
static int ws_enabled = -1;

static void
ws_print_pc(char *buf, size_t sz, void *pc)
{
   HMODULE mod = NULL;
   char name[MAX_PATH];
   if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                          GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          (LPCSTR)pc, &mod) && mod &&
       GetModuleFileNameA(mod, name, sizeof(name))) {
      const char *b = strrchr(name, '\\');
      snprintf(buf, sz, "%s+0x%x", b ? b + 1 : name,
               (unsigned)((char *)pc - (char *)mod));
   } else {
      snprintf(buf, sz, "%p", pc);
   }
}

static void
ws_dump(LARGE_INTEGER f)
{
   struct ws_entry snap[WS_SLOTS];
   AcquireSRWLockExclusive(&ws_lock);
   memcpy(snap, ws_tab, sizeof(snap));
   memset(ws_tab, 0, sizeof(ws_tab));
   LONG dropped = ws_dropped;
   ws_dropped = 0;
   ReleaseSRWLockExclusive(&ws_lock);

   /* sap xep theo tong thoi gian cho, giam dan */
   for (int i = 1; i < WS_SLOTS; i++)
      for (int j = i; j > 0 && snap[j].ticks > snap[j - 1].ticks; j--) {
         struct ws_entry t = snap[j];
         snap[j] = snap[j - 1];
         snap[j - 1] = t;
      }

   char line[2048];
   int n = snprintf(line, sizeof(line), "wait stacks (2s)%s:\n",
                    dropped ? " [bang day, bo bot]" : "");
   st_log_line(line);
   for (int i = 0; i < WS_SLOTS && snap[i].count; i++) {
      n = snprintf(line, sizeof(line),
                   "  %ld lan (cho that %ld) tong %.2fms max %.2fms:",
                   snap[i].count, snap[i].blocked,
                   snap[i].ticks * 1000.0 / f.QuadPart,
                   snap[i].max_ticks * 1000.0 / f.QuadPart);
      for (unsigned d = 0; d < snap[i].depth && n < (int)sizeof(line) - 80; d++) {
         line[n++] = ' ';
         ws_print_pc(line + n, sizeof(line) - n, snap[i].pc[d]);
         n += (int)strlen(line + n);
      }
      line[n++] = '\n';
      line[n] = 0;
      st_log_line(line);
   }
}

static void
ws_record(void **pc, unsigned depth, bool blocked, LONG64 ticks)
{
   LARGE_INTEGER now, f;
   QueryPerformanceCounter(&now);
   QueryPerformanceFrequency(&f);

   AcquireSRWLockExclusive(&ws_lock);
   struct ws_entry *e = NULL;
   for (unsigned i = 0; i < WS_SLOTS; i++) {
      struct ws_entry *s = &ws_tab[i];
      if (!s->count) {
         e = s;
         memcpy(e->pc, pc, depth * sizeof(void *));
         e->depth = depth;
         break;
      }
      if (s->depth == depth && !memcmp(s->pc, pc, depth * sizeof(void *))) {
         e = s;
         break;
      }
   }
   if (e) {
      e->count++;
      e->blocked += blocked;
      e->ticks += ticks;
      if (ticks > e->max_ticks)
         e->max_ticks = ticks;
   } else {
      ws_dropped++;
   }
   bool dump = false;
   if (!ws_last)
      ws_last = now.QuadPart;
   if (now.QuadPart - ws_last >= 2 * f.QuadPart) {
      ws_last = now.QuadPart;
      dump = true;
   }
   ReleaseSRWLockExclusive(&ws_lock);

   if (dump)
      ws_dump(f);
}

/* Chuoi goi cua ham goi ws_backtrace (bo frame cua chinh no).
 * RtlCaptureStackBackTrace tra 0 frame tren ARM32 -> unwind bang
 * RtlVirtualUnwind nhu crash handler cua wgl.c (patch Mesa 0015).
 */
static __declspec(noinline) unsigned
ws_backtrace(void **pc)
{
#if defined(_M_ARM)
   CONTEXT c;
   unsigned n = 0, skip = 2; /* ws_backtrace, fd_kmt_fence_wait */
   RtlCaptureContext(&c);
   while (n < WS_DEPTH && c.Pc) {
      if (skip)
         skip--;
      else
         pc[n++] = (void *)(uintptr_t)c.Pc;
      DWORD base = 0;
      PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Pc, &base, NULL);
      if (!fn) {
         if (!c.Lr || c.Lr == c.Pc)
            break;
         c.Pc = c.Lr; /* ham la */
         c.Lr = 0;
         continue;
      }
      PVOID hd = NULL;
      DWORD est = 0;
      DWORD oldpc = c.Pc, oldsp = c.Sp;
      RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Pc, fn, &c, &hd, &est, NULL);
      if (c.Pc == oldpc && c.Sp == oldsp)
         break;
      if (c.Pc)
         c.Pc -= 1; /* tro vao lenh goi */
   }
   return n;
#else
   return RtlCaptureStackBackTrace(2, WS_DEPTH, pc, NULL);
#endif
}

/* ------------------------------------------------------------------ */
/* Watchdog treo: qua FDKMT_STALL_S giay (mac dinh 10, 0 = tat) khong co  */
/* hoat dong nao cua loi -> dump stack moi thread trong tien trinh vao  */
/* fdkmt.log (module+offset, map bang llvm-symbolizer). Dump 1 lan moi  */
/* dot treo. Thu PC khi cac thread dang Suspend (khong cap phat, khong  */
/* goi loader), resume het roi moi tra ten module + ghi log.            */
/* ------------------------------------------------------------------ */
#include <tlhelp32.h>
#define SD_THREADS 64
#define SD_DEPTH 16
static struct { DWORD tid; unsigned n; DWORD pc[SD_DEPTH]; } sd_buf[SD_THREADS];

#if defined(_M_ARM)
static unsigned
sd_unwind(CONTEXT *c, DWORD *pc)
{
   unsigned n = 0;
   while (n < SD_DEPTH && c->Pc) {
      pc[n++] = c->Pc;
      DWORD base = 0;
      PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c->Pc, &base, NULL);
      if (!fn) {
         if (!c->Lr || c->Lr == c->Pc)
            break;
         c->Pc = c->Lr;
         c->Lr = 0;
         continue;
      }
      PVOID hd = NULL;
      DWORD est = 0, oldpc = c->Pc, oldsp = c->Sp;
      RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c->Pc, fn, c, &hd, &est, NULL);
      if (c->Pc == oldpc && c->Sp == oldsp)
         break;
      if (c->Pc)
         c->Pc -= 1;
   }
   return n;
}
#endif

static void
stall_dump(DWORD self)
{
#if defined(_M_ARM)
   typedef HANDLE(WINAPI * snap_fn)(DWORD, DWORD);
   typedef BOOL(WINAPI * t32_fn)(HANDLE, LPTHREADENTRY32);
   HMODULE k32 = GetModuleHandleA("kernel32.dll");
   if (!k32)
      k32 = GetModuleHandleA("kernelbase.dll");
   snap_fn snap = k32 ? (snap_fn)GetProcAddress(k32, "CreateToolhelp32Snapshot") : NULL;
   t32_fn first = k32 ? (t32_fn)GetProcAddress(k32, "Thread32First") : NULL;
   t32_fn next = k32 ? (t32_fn)GetProcAddress(k32, "Thread32Next") : NULL;
   if (!snap || !first || !next) {
      st_log_line("fdkmt stall: khong co Toolhelp32, bo qua dump\n");
      return;
   }
   DWORD pid = GetCurrentProcessId();
   DWORD tids[SD_THREADS];
   unsigned nt = 0;
   HANDLE h = snap(TH32CS_SNAPTHREAD, 0);
   if (h == INVALID_HANDLE_VALUE)
      return;
   THREADENTRY32 te;
   te.dwSize = sizeof(te);
   for (BOOL ok = first(h, &te); ok && nt < SD_THREADS; ok = next(h, &te)) {
      if (te.th32OwnerProcessID == pid && te.th32ThreadID != self)
         tids[nt++] = te.th32ThreadID;
      te.dwSize = sizeof(te);
   }
   CloseHandle(h);

   unsigned nd = 0;
   for (unsigned i = 0; i < nt; i++) {
      HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
                             THREAD_QUERY_INFORMATION, FALSE, tids[i]);
      if (!th)
         continue;
      if (SuspendThread(th) != (DWORD)-1) {
         CONTEXT c;
         memset(&c, 0, sizeof(c));
         c.ContextFlags = CONTEXT_FULL;
         if (GetThreadContext(th, &c)) {
            sd_buf[nd].tid = tids[i];
            sd_buf[nd].n = sd_unwind(&c, sd_buf[nd].pc);
            nd++;
         }
         ResumeThread(th);
      }
      CloseHandle(th);
   }

   char line[1024];
   snprintf(line, sizeof(line), "fdkmt stall: %u thread\n", nd);
   st_log_line(line);
   for (unsigned i = 0; i < nd; i++) {
      int n = snprintf(line, sizeof(line), "  t%lu:", (unsigned long)sd_buf[i].tid);
      for (unsigned j = 0; j < sd_buf[i].n && n < (int)sizeof(line) - 80; j++) {
         HMODULE m = NULL;
         char name[MAX_PATH] = "?";
         if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCSTR)(uintptr_t)sd_buf[i].pc[j], &m) && m) {
            char full[MAX_PATH];
            if (GetModuleFileNameA(m, full, MAX_PATH)) {
               const char *b = strrchr(full, '\\');
               strcpy_s(name, sizeof(name), b ? b + 1 : full);
            }
         }
         n += snprintf(line + n, sizeof(line) - n, " %s+0x%lx", name,
                       (unsigned long)(sd_buf[i].pc[j] - (DWORD)(uintptr_t)m));
      }
      snprintf(line + n, sizeof(line) - n, "\n");
      st_log_line(line);
   }
#else
   (void)self;
#endif
}

static DWORD WINAPI
stall_thread(void *arg)
{
   (void)arg;
   const char *e = getenv("FDKMT_STALL_S");
   int lim = e ? atoi(e) : 10;
   if (lim <= 0)
      return 0;
   bool dumped = false;
   for (;;) {
      Sleep(2000);
      LONG64 last = st_last_activity;
      if (!last)
         continue;
      LONG64 idle = (LONG64)GetTickCount64() - last;
      if (idle >= (LONG64)lim * 1000) {
         if (!dumped) {
            dumped = true;
            stall_dump(GetCurrentThreadId());
         }
      } else {
         dumped = false;
      }
   }
   return 0;
}

static void
stall_start(void)
{
   static volatile LONG started;
   if (InterlockedExchange(&started, 1))
      return;
   HANDLE t = CreateThread(NULL, 0, stall_thread, NULL, 0, NULL);
   if (t)
      CloseHandle(t);
}

uint32_t
fd_kmt_faults(struct fd_kmt *k)
{
   return k && k->lost ? 1 : 0;
}

int
fd_kmt_fence_wait(struct fd_kmt *k, uint32_t fence, uint64_t timeout_ns)
{
   int r;
   if (ws_enabled < 0) {
      /* env, hoac file co %TEMP%\fdkmt_wait_stacks.on (app UWP kho dat env) */
      const char *e = getenv("FDKMT_WAIT_STACKS");
      int on = e && atoi(e);
      if (!e) {
         char p[MAX_PATH];
         DWORD n = GetTempPathA(MAX_PATH, p);
         if (n && n < MAX_PATH - 32) {
            strcat_s(p, MAX_PATH, "fdkmt_wait_stacks.on");
            on = GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
         }
      }
      ws_enabled = on;
   }
   if (!ws_enabled) {
      TIMED(ST_WAIT, r = kmt_fence_wait_i(k, fence, timeout_ns));
      return r;
   }

   void *pc[WS_DEPTH];
   unsigned depth = ws_backtrace(pc);
   bool blocked = !fd_kmt_fence_signaled(k, fence);
   LARGE_INTEGER t0, t1;
   QueryPerformanceCounter(&t0);
   r = kmt_fence_wait_i(k, fence, timeout_ns);
   QueryPerformanceCounter(&t1);
   st_add(ST_WAIT, t0);
   ws_record(pc, depth, blocked, t1.QuadPart - t0.QuadPart);
   return r;
}
