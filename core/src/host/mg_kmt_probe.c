/*
 * The graphics kernel's probe, for the flag mesa-probe (mg_api.c): what Windows' kernel-mode graphics driver -- Qualcomm's
 * qcdxkm<SoC>.sys on a phone -- lets Mesa's D3DKMT core (drivers/mesa-arm32/src/src/fdkmt) do, step by step in the order
 * LV's README there checks a new GPU, in Megler's own process (a phone runs no loose program):
 *
 *   1. the adapters (LV's kmtquery): each one's type, its user-mode driver's names (whose last digits name the SoC, as the
 *      core reads them), its WDDM version, its registry strings, its memory segments, its GPU MMU's address bits, its
 *      engines;
 *   2. a device and a virtual 3D context on the hardware adapter (kmtctx), a paging queue and a monitored fence;
 *   3. an allocation with the private data of the core's kmd_qcom.c (kmtalloc and mkalloc.py: a 0x130-byte header and its
 *      CRC), made resident, mapped for the GPU and locked for the CPU, written and read; the same with the CPU-cached flag;
 *      and the private data the driver's own Direct3D 11 gives shared textures (2x2, 256x4 and 960x540 BGRA), read back by
 *      opening them on that device: the layout the kernel's driver takes, beside the one the core writes;
 *   4. command buffers submitted as the core submits them, by their GPU address (fdkmt_probe): one of NOPs, then one that
 *      has the command processor write 0xC0FFEE01 into the allocation (CP_MEM_WRITE) -- type-7 packets for an a5xx,
 *      type-3 for an a3xx or a4xx -- each followed by the fence, waited for 3 s at most, and the device's state after;
 *   5. ANGLE, the package's, as a reference: EGL's default display, a 64x64 pbuffer and an OpenGL ES 2 context, a clear
 *      read back, a triangle drawn and read back, 120 frames of both timed, then frames at 720x1280 timed three ways --
 *      fill (a clear and a triangle over it all), shading (24 sin and cos a pixel), draw calls (400 small triangles a
 *      frame, a uniform each), each frame finished;
 *   6. Mesa itself (egltest) the same way: its three DLLs from the package, EGL's default display (where the core opens
 *      its device; FDKMT_DEBUG=1 and FDKMT_DUMP_HANG=1 for the core's lines and a hang's command buffers).
 *
 * Each line goes into the log as "mesa-probe: ..." as it is found -- a step that hangs the GPU or ends the process leaves
 * those before it -- and into mesa-probe.txt in the data folder. Steps 4 to 6 give the GPU work: a hang there resets
 * that device (the probe's own, ANGLE's or Mesa's), not the shell's. On a thread of its own, once a process. Windows alone.
 */
#if defined(_WIN32)

/* (The kernel's graphics structures are in the SDK's desktop partition; nothing else of it is used.) */
#include <winapifamily.h>
#undef WINAPI_FAMILY
#define WINAPI_FAMILY WINAPI_FAMILY_DESKTOP_APP
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define COBJMACROS
#include <windows.h>
#include <winternl.h>
#include <d3dkmthk.h>
#include <d3d11.h>
#include <dxgi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mg_host.h"

typedef NTSTATUS(APIENTRY *kmt_fn)(void *);

#define PROBE_KMT(X)                        \
    X(EnumAdapters2)                        \
    X(QueryAdapterInfo)                     \
    X(CloseAdapter)                         \
    X(CreateDevice)                         \
    X(DestroyDevice)                        \
    X(CreateContextVirtual)                 \
    X(DestroyContext)                       \
    X(CreatePagingQueue)                    \
    X(DestroyPagingQueue)                   \
    X(CreateSynchronizationObject2)         \
    X(DestroySynchronizationObject)         \
    X(CreateAllocation2)                    \
    X(DestroyAllocation2)                   \
    X(MakeResident)                         \
    X(MapGpuVirtualAddress)                 \
    X(Lock2)                                \
    X(Unlock2)                              \
    X(SubmitCommand)                        \
    X(SignalSynchronizationObjectFromGpu2)  \
    X(WaitForSynchronizationObjectFromCpu)  \
    X(GetDeviceState)                       \
    X(QueryResourceInfo)                    \
    X(OpenResource)

#define PROBE_DECL(name) static kmt_fn k_##name;
PROBE_KMT(PROBE_DECL)
#undef PROBE_DECL

typedef struct probe {
    char *text;                 /* the report so far, for mesa-probe.txt */
    size_t len, cap;
    char path[700];
    bool begun;                 /* mesa-probe.txt begun anew by this probe */
    unsigned what;              /* MG_KMT_PROBE_* */
    char soc[16];               /* the user-mode driver's last digits, as the core reads them */
    int gen;                    /* the Adreno's generation for those digits (3, 4, 5), 0 where not known */
    D3DKMT_HANDLE adapter, device, context, paging, paging_sync, fence;
    volatile UINT64 *paging_cpu, *fence_cpu;
    UINT64 fence_value;
    HANDLE event;
} probe;

static void say(probe *p, const char *fmt, ...)
{
    char line[1200];
    va_list ap;
    size_t n;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    mg_warn("mesa-probe: %s", line);
    n = strlen(line);
    if (p->len + n + 2 > p->cap) {
        size_t cap = (p->cap ? p->cap * 2 : 16384) + n;
        char *t = (char *)realloc(p->text, cap);
        if (!t) return;
        p->text = t;
        p->cap = cap;
    }
    memcpy(p->text + p->len, line, n);
    p->len += n;
    p->text[p->len++] = '\n';
    /*
     * The line appended to mesa-probe.txt and put on the disk before the next step is tried: a step that takes the whole
     * phone down -- a Lumia 950 XL on 15254 arm64 restarted itself at Mesa's first command buffers (0.1.0.908) -- left what
     * was written in its last seconds as zeros, written and never on the disk. The file begun anew at the probe's first line.
     */
    if (p->path[0]) {
        mg_file *f = mg_file_open(p->path, MG_O_WRITE | MG_O_CREATE | (p->begun ? MG_O_APPEND : MG_O_TRUNC), NULL);
        if (f) {
            (void)mg_file_write(f, p->text + p->len - n - 1, n + 1, NULL);
            (void)mg_file_sync(f);
            mg_file_close(f);
            p->begun = true;
        }
    }
}

static void utf8(const WCHAR *w, char *out, size_t size)
{
    if (!size) return;
    out[0] = 0;
    if (w && !WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)size, NULL, NULL)) out[0] = 0;
    out[size - 1] = 0;
}

static NTSTATUS query(probe *p, D3DKMT_HANDLE adapter, KMTQUERYADAPTERINFOTYPE type, void *data, UINT size)
{
    D3DKMT_QUERYADAPTERINFO q;
    (void)p;
    memset(&q, 0, sizeof(q));
    q.hAdapter = adapter;
    q.Type = type;
    q.pPrivateDriverData = data;
    q.PrivateDriverDataSize = size;
    return k_QueryAdapterInfo(&q);
}

/* The Adreno's generation by the SoC's number: the packets the command processor reads differ (type-3 before a5xx). */
static int soc_gen(const char *soc)
{
    static const struct { const char *soc; int gen; } k[] = {
        { "8996", 5 }, { "8998", 5 }, { "8953", 5 }, { "8937", 5 }, { "8940", 5 }, { "8976", 5 }, { "8956", 5 },
        { "8994", 4 }, { "8992", 4 }, { "8084", 4 },
        { "8974", 3 }, { "8226", 3 }, { "8926", 3 }, { "8916", 3 }, { "8909", 3 }, { "8939", 3 }, { "8936", 3 },
    };
    size_t i;
    for (i = 0; i < sizeof(k) / sizeof(k[0]); i++)
        if (!strcmp(k[i].soc, soc)) return k[i].gen;
    return 0;
}

/* The core's way: the last run of digits in the file name before its dot (qcdx11um8996.dll: 8996). */
static void soc_of(const WCHAR *path, char *soc, size_t size)
{
    const WCHAR *name = path, *c;
    size_t n = 0;
    for (c = path; *c; c++)
        if (*c == L'\\' || *c == L'/') name = c + 1;
    for (c = name; *c && *c != L'.'; c++) {
        if (*c >= L'0' && *c <= L'9') {
            if (n + 1 < size) soc[n++] = (char)*c;
        } else {
            n = 0;
        }
    }
    soc[n] = 0;
}

/* ------------------------------------------------------------------------------------------------- 1. the adapters */

static void adapters(probe *p)
{
    D3DKMT_ADAPTERINFO infos[8];
    D3DKMT_ENUMADAPTERS2 ea;
    NTSTATUS st;
    ULONG i;
    memset(&ea, 0, sizeof(ea));
    memset(infos, 0, sizeof(infos));
    ea.NumAdapters = 8;
    ea.pAdapters = infos;
    st = k_EnumAdapters2(&ea);
    say(p, "1. EnumAdapters2: 0x%08lx, %lu adapters", (unsigned long)st, st ? 0ul : (unsigned long)ea.NumAdapters);
    if (st) return;
    for (i = 0; i < ea.NumAdapters && i < 8; i++) {
        D3DKMT_HANDLE h = infos[i].hAdapter;
        D3DKMT_ADAPTERTYPE at;
        D3DKMT_UMDFILENAMEINFO um;
        D3DKMT_OPENGLINFO gl;
        D3DKMT_DRIVERVERSION wddm = (D3DKMT_DRIVERVERSION)0;
        D3DKMT_SEGMENTSIZEINFO seg;
        D3DKMT_WDDM_2_0_CAPS caps;
        D3DKMT_QUERY_GPUMMU_CAPS mmu;
        D3DKMT_ADAPTERREGISTRYINFO *reg = (D3DKMT_ADAPTERREGISTRYINFO *)calloc(1, sizeof(*reg));
        char a[MAX_PATH * 3], b[MAX_PATH * 3];
        int v;
        UINT node;
        bool hardware;
        memset(&at, 0, sizeof(at));
        st = query(p, h, KMTQAITYPE_ADAPTERTYPE, &at, sizeof(at));
        hardware = !st && !at.SoftwareDevice;
        say(p, "1. adapter %lu: handle 0x%x, LUID %08lx:%08lx, %lu sources; type 0x%08x (0x%08lx): render %u, display %u, software %u",
            (unsigned long)i, h, (unsigned long)infos[i].AdapterLuid.HighPart, (unsigned long)infos[i].AdapterLuid.LowPart,
            (unsigned long)infos[i].NumOfSources, at.Value, (unsigned long)st, at.RenderSupported, at.DisplaySupported,
            at.SoftwareDevice);
        if (reg && !query(p, h, KMTQAITYPE_ADAPTERREGISTRYINFO, reg, sizeof(*reg))) {
            utf8(reg->AdapterString, a, sizeof(a));
            utf8(reg->ChipType, b, sizeof(b));
            say(p, "1. adapter %lu: registry: adapter \"%s\", chip \"%s\"", (unsigned long)i, a, b);
        }
        free(reg);
        for (v = KMTUMDVERSION_DX9; v <= KMTUMDVERSION_DX12; v++) {
            memset(&um, 0, sizeof(um));
            um.Version = (KMTUMDVERSION)v;
            st = query(p, h, KMTQAITYPE_UMDRIVERNAME, &um, sizeof(um));
            utf8(um.UmdFileName, a, sizeof(a));
            say(p, "1. adapter %lu: user-mode driver for DX%d: %s (0x%08lx)", (unsigned long)i, v == 0 ? 9 : v == 1 ? 10 : v == 2 ? 11 : 12,
                st ? "-" : a, (unsigned long)st);
            if (!st && v == KMTUMDVERSION_DX11 && hardware && !p->soc[0]) {
                soc_of(um.UmdFileName, p->soc, sizeof(p->soc));
                p->gen = soc_gen(p->soc);
                say(p, "1. adapter %lu: SoC \"%s\" by the core's reading of that name: %s", (unsigned long)i, p->soc,
                    p->gen ? (p->gen == 5 ? "an a5xx Adreno" : p->gen == 4 ? "an a4xx Adreno" : "an a3xx Adreno") : "a generation this probe does not know");
            }
        }
        memset(&gl, 0, sizeof(gl));
        st = query(p, h, KMTQAITYPE_UMOPENGLINFO, &gl, sizeof(gl));
        utf8(gl.UmdOpenGlIcdFileName, a, sizeof(a));
        say(p, "1. adapter %lu: OpenGL ICD: %s (0x%08lx), version %lu, flags 0x%lx", (unsigned long)i, st || !a[0] ? "-" : a,
            (unsigned long)st, (unsigned long)gl.Version, (unsigned long)gl.Flags);
        st = query(p, h, KMTQAITYPE_DRIVERVERSION, &wddm, sizeof(wddm));
        say(p, "1. adapter %lu: WDDM %d.%d (0x%08lx)", (unsigned long)i, (int)wddm / 1000, (int)wddm % 1000 / 100, (unsigned long)st);
        memset(&seg, 0, sizeof(seg));
        st = query(p, h, KMTQAITYPE_GETSEGMENTSIZE, &seg, sizeof(seg));
        say(p, "1. adapter %lu: segments (0x%08lx): dedicated video %llu MB, dedicated system %llu MB, shared system %llu MB",
            (unsigned long)i, (unsigned long)st, (unsigned long long)(seg.DedicatedVideoMemorySize >> 20),
            (unsigned long long)(seg.DedicatedSystemMemorySize >> 20), (unsigned long long)(seg.SharedSystemMemorySize >> 20));
        memset(&caps, 0, sizeof(caps));
        st = query(p, h, KMTQAITYPE_WDDM_2_0_CAPS, &caps, sizeof(caps));
        say(p, "1. adapter %lu: WDDM 2.0 caps 0x%08x (0x%08lx): 64-bit atomics %u, GPU MMU %u, IO MMU %u", (unsigned long)i,
            caps.Value, (unsigned long)st, caps.Support64BitAtomics, caps.GpuMmuSupported, caps.IoMmuSupported);
        memset(&mmu, 0, sizeof(mmu));
        st = query(p, h, KMTQAITYPE_QUERY_GPUMMU_CAPS, &mmu, sizeof(mmu));
        say(p, "1. adapter %lu: GPU MMU (0x%08lx): %u address bits, flags 0x%x (read-only %u, no-execute %u, cache-coherent %u)",
            (unsigned long)i, (unsigned long)st, mmu.Caps.VirtualAddressBitCount, mmu.Caps.Flags.Value,
            mmu.Caps.Flags.ReadOnlyMemorySupported, mmu.Caps.Flags.NoExecuteMemorySupported,
            mmu.Caps.Flags.CacheCoherentMemorySupported);
        for (node = 0; node < 8; node++) {
            D3DKMT_NODEMETADATA md;
            memset(&md, 0, sizeof(md));
            md.NodeOrdinalAndAdapterIndex = node;
            st = query(p, h, KMTQAITYPE_NODEMETADATA, &md, sizeof(md));
            if (st) {
                if (node == 0) say(p, "1. adapter %lu: node 0: no metadata (0x%08lx, %u bytes asked)", (unsigned long)i, (unsigned long)st, (unsigned)sizeof(md));
                break;
            }
            utf8(md.NodeData.FriendlyName, a, sizeof(a));
            say(p, "1. adapter %lu: node %u: engine type %d, \"%s\"", (unsigned long)i, node, (int)md.NodeData.EngineType, a);
        }
        if (hardware && !p->adapter) {
            p->adapter = h;
        } else {
            D3DKMT_CLOSEADAPTER ca;
            ca.hAdapter = h;
            k_CloseAdapter(&ca);
        }
    }
    if (!p->adapter) say(p, "1. no hardware adapter: nothing more to probe");
}

/* ------------------------------------------------------------------------------------- 2. the device and its context */

/* Waits for a monitored fence's value: the event the kernel sets, 3 s at most. */
static bool fence_wait(probe *p, D3DKMT_HANDLE sync, volatile UINT64 *cpu, UINT64 value, NTSTATUS *status)
{
    D3DKMT_WAITFORSYNCHRONIZATIONOBJECTFROMCPU w;
    *status = 0;
    if (cpu && *cpu >= value) return true;
    memset(&w, 0, sizeof(w));
    w.hDevice = p->device;
    w.ObjectCount = 1;
    w.ObjectHandleArray = &sync;
    w.FenceValueArray = &value;
    w.hAsyncEvent = p->event;
    ResetEvent(p->event);
    *status = k_WaitForSynchronizationObjectFromCpu(&w);
    if (*status) return false;
    return WaitForSingleObject(p->event, 3000) == WAIT_OBJECT_0 || (cpu && *cpu >= value);
}

static bool device(probe *p)
{
    D3DKMT_CREATEDEVICE cd;
    D3DKMT_CREATECONTEXTVIRTUAL cv;
    D3DKMT_CREATEPAGINGQUEUE pq;
    D3DKMT_CREATESYNCHRONIZATIONOBJECT2 so;
    NTSTATUS st;
    memset(&cd, 0, sizeof(cd));
    cd.hAdapter = p->adapter;
    st = k_CreateDevice(&cd);
    say(p, "2. CreateDevice: 0x%08lx, device 0x%x", (unsigned long)st, cd.hDevice);
    if (st) return false;
    p->device = cd.hDevice;
    memset(&cv, 0, sizeof(cv));
    cv.hDevice = p->device;
    cv.NodeOrdinal = 0;
    cv.EngineAffinity = 1;
    cv.ClientHint = D3DKMT_CLIENTHINT_OPENGL;
    st = k_CreateContextVirtual(&cv);
    say(p, "2. CreateContextVirtual (node 0, OpenGL): 0x%08lx, context 0x%x", (unsigned long)st, cv.hContext);
    if (st) {
        cv.ClientHint = D3DKMT_CLIENTHINT_DX11;
        st = k_CreateContextVirtual(&cv);
        say(p, "2. CreateContextVirtual (node 0, DX11): 0x%08lx, context 0x%x", (unsigned long)st, cv.hContext);
    }
    /* (Without a context nothing can be submitted, but allocations can still be made and looked at: step 3 goes on.) */
    if (!st) p->context = cv.hContext;
    memset(&pq, 0, sizeof(pq));
    pq.hDevice = p->device;
    pq.Priority = D3DDDI_PAGINGQUEUE_PRIORITY_NORMAL;
    st = k_CreatePagingQueue(&pq);
    say(p, "2. CreatePagingQueue: 0x%08lx, queue 0x%x, its fence 0x%x at %p", (unsigned long)st, pq.hPagingQueue, pq.hSyncObject,
        pq.FenceValueCPUVirtualAddress);
    if (st) return false;
    p->paging = pq.hPagingQueue;
    p->paging_sync = pq.hSyncObject;
    p->paging_cpu = (volatile UINT64 *)pq.FenceValueCPUVirtualAddress;
    memset(&so, 0, sizeof(so));
    so.hDevice = p->device;
    so.Info.Type = D3DDDI_MONITORED_FENCE;
    st = k_CreateSynchronizationObject2(&so);
    say(p, "2. CreateSynchronizationObject2 (monitored fence): 0x%08lx, 0x%x, CPU %p, GPU 0x%llx", (unsigned long)st, so.hSyncObject,
        so.Info.MonitoredFence.FenceValueCPUVirtualAddress, (unsigned long long)so.Info.MonitoredFence.FenceValueGPUVirtualAddress);
    if (st) return false;
    p->fence = so.hSyncObject;
    p->fence_cpu = (volatile UINT64 *)so.Info.MonitoredFence.FenceValueCPUVirtualAddress;
    return true;
}

/* ------------------------------------------------------------------------------------------------- 3. allocations */

/* kmd_qcom.c's private data for a linear allocation of `bytes` (checked on qcdxkm8996.sys): its header and CRC. */
#define QC_HEADER 0x130
static uint32_t qc_crc(const uint32_t *blob, unsigned dwords)
{
    static const unsigned runtime[] = { 1, 8, 9, 0xA, 0xB, 0xC, 0xD, 0x2E, 0x2F, 0x30, 0x31 };
    uint32_t c = 1;
    unsigned k, r;
    for (k = 0; k < dwords; k++) {
        uint32_t v = blob[k];
        for (r = 0; r < sizeof(runtime) / sizeof(runtime[0]); r++)
            if (runtime[r] == k) v = 0;
        c = ((c & 0x80000000u) ? 0x04C11DB7u : 0) ^ (c << 1) ^ v;
    }
    return c;
}

static unsigned qc_privdata(uint32_t *blob, uint64_t bytes, bool cached)
{
    memset(blob, 0, QC_HEADER);
    blob[0x00] = QC_HEADER;
    blob[0x04] = (uint32_t)((bytes + 0xFFF) & ~0xFFFull);
    blob[0x0E] = 1;
    blob[0x0F] = cached ? 0x80 : 0;
    blob[0x11] = 1;
    blob[0x12] = (uint32_t)bytes;
    blob[0x14] = (uint32_t)bytes;
    blob[0x01] = qc_crc(blob, QC_HEADER / 4);
    return QC_HEADER;
}

typedef struct probe_bo {
    D3DKMT_HANDLE handle;
    UINT64 va;
    void *cpu;
    UINT64 bytes;
} probe_bo;

static void bo_free(probe *p, probe_bo *b)
{
    D3DKMT_DESTROYALLOCATION2 da;
    if (!b->handle) return;
    if (b->cpu) {
        D3DKMT_UNLOCK2 ul;
        memset(&ul, 0, sizeof(ul));
        ul.hDevice = p->device;
        ul.hAllocation = b->handle;
        k_Unlock2(&ul);
    }
    memset(&da, 0, sizeof(da));
    da.hDevice = p->device;
    da.phAllocationList = &b->handle;
    da.AllocationCount = 1;
    k_DestroyAllocation2(&da);
    memset(b, 0, sizeof(*b));
}

/* As the core makes a BO (fd_kmt.c, kmt_bo_create): created, resident, mapped for the GPU, locked for the CPU. */
static bool bo_make(probe *p, const char *what, UINT64 bytes, bool cached, probe_bo *b)
{
    uint32_t priv[QC_HEADER / 4];
    D3DDDI_ALLOCATIONINFO2 ai;
    D3DKMT_CREATEALLOCATION ca;
    D3DDDI_MAKERESIDENT mr;
    D3DDDI_MAPGPUVIRTUALADDRESS map;
    D3DKMT_LOCK2 lk;
    NTSTATUS st, wst;
    bool waited;
    memset(b, 0, sizeof(*b));
    memset(&ai, 0, sizeof(ai));
    ai.pPrivateDriverData = priv;
    ai.PrivateDriverDataSize = qc_privdata(priv, bytes, cached);
    memset(&ca, 0, sizeof(ca));
    ca.hDevice = p->device;
    ca.NumAllocations = 1;
    ca.pAllocationInfo2 = &ai;
    st = k_CreateAllocation2(&ca);
    say(p, "3. %s: CreateAllocation2 of %llu bytes with kmd_qcom's %u-byte private data (CRC 0x%08x%s): 0x%08lx, allocation 0x%x%s",
        what, (unsigned long long)bytes, (unsigned)ai.PrivateDriverDataSize, priv[1], cached ? ", CPU-cached 0x80" : "", (unsigned long)st,
        ai.hAllocation, ai.GpuVirtualAddress ? " (a GPU address given at once)" : "");
    if (st) return false;
    b->handle = ai.hAllocation;
    b->bytes = bytes;
    memset(&mr, 0, sizeof(mr));
    mr.hPagingQueue = p->paging;
    mr.NumAllocations = 1;
    mr.AllocationList = &b->handle;
    st = k_MakeResident(&mr);
    waited = true;
    wst = 0;
    if (st == STATUS_PENDING) waited = fence_wait(p, p->paging_sync, p->paging_cpu, mr.PagingFenceValue, &wst);
    say(p, "3. %s: MakeResident: 0x%08lx%s, paging fence %llu%s", what, (unsigned long)st, st == STATUS_PENDING ? " (pending)" : "",
        (unsigned long long)mr.PagingFenceValue, waited ? "" : " NOT REACHED in 3 s");
    if ((st && st != STATUS_PENDING) || !waited) {
        bo_free(p, b);
        return false;
    }
    memset(&map, 0, sizeof(map));
    map.hPagingQueue = p->paging;
    map.hAllocation = b->handle;
    map.SizeInPages = (D3DGPU_SIZE_T)((bytes + 4095) / 4096);
    map.Protection.Write = 1;
    st = k_MapGpuVirtualAddress(&map);
    waited = true;
    if (st == STATUS_PENDING) waited = fence_wait(p, p->paging_sync, p->paging_cpu, map.PagingFenceValue, &wst);
    say(p, "3. %s: MapGpuVirtualAddress: 0x%08lx, GPU address 0x%llx%s%s", what, (unsigned long)st, (unsigned long long)map.VirtualAddress,
        map.VirtualAddress >> 32 ? " (above 4 GB: an a4xx's 32-bit addresses cannot reach it)" : "", waited ? "" : ", its paging fence NOT REACHED in 3 s");
    if ((st && st != STATUS_PENDING) || !waited) {
        bo_free(p, b);
        return false;
    }
    b->va = map.VirtualAddress;
    memset(&lk, 0, sizeof(lk));
    lk.hDevice = p->device;
    lk.hAllocation = b->handle;
    st = k_Lock2(&lk);
    if (!st && lk.pData) {
        volatile uint32_t *w = (volatile uint32_t *)lk.pData;
        w[0] = 0x12345678u;
        w[1] = 0x9abcdef0u;
        b->cpu = lk.pData;
        say(p, "3. %s: Lock2: 0x%08lx, CPU view %p, written and read back: %s", what, (unsigned long)st, lk.pData,
            w[0] == 0x12345678u && w[1] == 0x9abcdef0u ? "the same" : "NOT the same");
        w[0] = w[1] = 0;
    } else {
        say(p, "3. %s: Lock2: 0x%08lx, CPU view %p", what, (unsigned long)st, lk.pData);
        bo_free(p, b);
        return false;
    }
    return true;
}

static const GUID g_iid_dxgi_resource = { 0x035f3ab4, 0x482e, 0x4e50, { 0xb4, 0x1f, 0x8a, 0x7f, 0x8b, 0xd8, 0x96, 0x0b } };

/* A shared texture of the driver's own Direct3D 11, opened on the probe's device: the private data the kernel's driver has for it. */
static void shared_texture(probe *p, ID3D11Device *d3d, UINT width, UINT height)
{
    static char rt[4096];
    D3D11_TEXTURE2D_DESC td;
    ID3D11Texture2D *tex = NULL;
    IDXGIResource *res = NULL;
    HANDLE share = NULL;
    D3DKMT_QUERYRESOURCEINFO q;
    D3DKMT_OPENRESOURCE o;
    D3DDDI_OPENALLOCATIONINFO2 oi[4];
    char *total = NULL, *rp = NULL;
    NTSTATUS st;
    HRESULT hr;
    memset(&td, 0, sizeof(td));
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    td.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    hr = ID3D11Device_CreateTexture2D(d3d, &td, NULL, &tex);
    if (SUCCEEDED(hr)) hr = ID3D11Texture2D_QueryInterface(tex, &g_iid_dxgi_resource, (void **)&res);
    if (SUCCEEDED(hr)) hr = IDXGIResource_GetSharedHandle(res, &share);
    if (FAILED(hr) || !share) {
        say(p, "3. Direct3D 11's shared texture %ux%u BGRA: not made (0x%08lx)", width, height, (unsigned long)hr);
        goto out;
    }
    memset(&q, 0, sizeof(q));
    q.hDevice = p->device;
    q.hGlobalShare = (D3DKMT_HANDLE)(UINT_PTR)share;
    q.pPrivateRuntimeData = rt;
    q.PrivateRuntimeDataSize = sizeof(rt);
    st = k_QueryResourceInfo(&q);
    say(p, "3. Direct3D 11's shared texture %ux%u BGRA (share 0x%x): QueryResourceInfo 0x%08lx: %u allocations, runtime data %u bytes, "
        "resource private data %u, all private data %u", width, height, (unsigned)(UINT_PTR)share, (unsigned long)st, q.NumAllocations,
        q.PrivateRuntimeDataSize, q.ResourcePrivateDriverDataSize, q.TotalPrivateDriverDataSize);
    if (st || q.NumAllocations < 1 || q.NumAllocations > 4) goto out;
    total = (char *)calloc(1, q.TotalPrivateDriverDataSize + 16);
    rp = (char *)calloc(1, q.ResourcePrivateDriverDataSize + 16);
    if (!total || !rp) goto out;
    memset(oi, 0, sizeof(oi));
    memset(&o, 0, sizeof(o));
    o.hDevice = p->device;
    o.hGlobalShare = q.hGlobalShare;
    o.NumAllocations = q.NumAllocations;
    o.pOpenAllocationInfo2 = oi;
    o.pPrivateRuntimeData = rt;
    o.PrivateRuntimeDataSize = q.PrivateRuntimeDataSize;
    o.pResourcePrivateDriverData = rp;
    o.ResourcePrivateDriverDataSize = q.ResourcePrivateDriverDataSize;
    o.pTotalPrivateDriverDataBuffer = total;
    o.TotalPrivateDriverDataBufferSize = q.TotalPrivateDriverDataSize;
    st = k_OpenResource(&o);
    say(p, "3. Direct3D 11's shared texture %ux%u: OpenResource 0x%08lx, resource 0x%x, allocation 0x%x with %u bytes of private data",
        width, height, (unsigned long)st, o.hResource, oi[0].hAllocation, oi[0].PrivateDriverDataSize);
    if (!st && oi[0].pPrivateDriverData) {
        const uint32_t *w = (const uint32_t *)oi[0].pPrivateDriverData;
        unsigned n = oi[0].PrivateDriverDataSize / 4, i, j;
        for (i = 0; i < n && i < 0x60; i += 8) {
            char line[160];
            size_t m = (size_t)snprintf(line, sizeof(line), "3.   [%02x]", i);
            for (j = i; j < i + 8 && j < n && m < sizeof(line); j++) m += (size_t)snprintf(line + m, sizeof(line) - m, " %08x", w[j]);
            say(p, "%s", line);
        }
        if (n > 0x14 && w[0] == QC_HEADER)
            say(p, "3.   as kmd_qcom reads 8996's: a 0x130-byte header, [4] %u = pitch x height + %d, [0xC] size %u, [0xE] %u, [0xF] 0x%x, [0x11] %u",
                w[4], (int)(w[4] - width * 4u * height), w[0xC], w[0xE], w[0xF], w[0x11]);
        else if (n)
            say(p, "3.   not kmd_qcom's layout: its first word is 0x%x, where 8996's driver has the header's size, 0x130", w[0]);
    }
    if (!st && o.hResource) {
        D3DKMT_DESTROYALLOCATION2 da;
        memset(&da, 0, sizeof(da));
        da.hDevice = p->device;
        da.hResource = o.hResource;
        k_DestroyAllocation2(&da);
    }
out:
    free(total);
    free(rp);
    if (res) IDXGIResource_Release(res);
    if (tex) ID3D11Texture2D_Release(tex);
}

static void allocations(probe *p)
{
    probe_bo b;
    ID3D11Device *d3d = NULL;
    D3D_FEATURE_LEVEL level = (D3D_FEATURE_LEVEL)0;
    HRESULT hr;
    if (bo_make(p, "a 64 KB allocation", 65536, false, &b)) {
        say(p, "3. a 64 KB allocation: made as the core makes its buffers");
        bo_free(p, &b);
    }
    if (bo_make(p, "a 4 KB CPU-cached allocation", 4096, true, &b)) bo_free(p, &b);
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &d3d, &level, NULL);
    say(p, "3. Direct3D 11 on the hardware: 0x%08lx, feature level 0x%x", (unsigned long)hr, (unsigned)level);
    if (SUCCEEDED(hr) && d3d) {
        shared_texture(p, d3d, 2, 2);
        shared_texture(p, d3d, 256, 4);
        shared_texture(p, d3d, 960, 540);
        ID3D11Device_Release(d3d);
    }
}

/* ---------------------------------------------------------------------------------------------- 4. command buffers */

static unsigned odd_parity(unsigned v)
{
    return (~0x6996u >> ((v ^ (v >> 16) ^ (v >> 8) ^ (v >> 4)) & 0xf)) & 1;
}

/* a5xx's type-7 packet header (Mesa's pm4_pkt7_hdr); a3xx/a4xx's type-3 (CP_TYPE3_PKT), and type-2 for a NOP. */
static uint32_t pkt7(unsigned opcode, unsigned cnt)
{
    return 0x70000000u | (cnt & 0x3fff) | (odd_parity(cnt) << 15) | ((opcode & 0x7f) << 16) | (odd_parity(opcode) << 23);
}
static uint32_t pkt3(unsigned opcode, unsigned cnt) { return 0xc0000000u | ((cnt - 1) << 16) | ((opcode & 0xff) << 8); }
#define CP_NOP 0x10
#define CP_MEM_WRITE 0x3d
#define PROBE_MAGIC 0xC0FFEE01u

static int execution_state(probe *p)
{
    D3DKMT_GETDEVICESTATE ds;
    memset(&ds, 0, sizeof(ds));
    ds.hDevice = p->device;
    ds.StateType = D3DKMT_DEVICESTATE_EXECUTION;
    return k_GetDeviceState(&ds) ? -1 : (int)ds.ExecutionState;
}

/* One command buffer of `dwords` at the start of `cmd`, submitted by its GPU address, then the fence: what came of it. */
static bool submit(probe *p, const char *what, probe_bo *cmd, unsigned dwords)
{
    D3DKMT_SUBMITCOMMAND sc;
    D3DKMT_SIGNALSYNCHRONIZATIONOBJECTFROMGPU2 sg;
    NTSTATUS st, wst = 0;
    UINT64 value;
    LARGE_INTEGER t0, t1, f;
    bool done;
    memset(&sc, 0, sizeof(sc));
    sc.Commands = cmd->va;
    sc.CommandLength = dwords * 4;
    sc.BroadcastContextCount = 1;
    sc.BroadcastContext[0] = p->context;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
    st = k_SubmitCommand(&sc);
    if (st) {
        say(p, "4. %s: SubmitCommand of %u dwords at 0x%llx: 0x%08lx; the device's execution state %d", what, dwords,
            (unsigned long long)cmd->va, (unsigned long)st, execution_state(p));
        return false;
    }
    value = ++p->fence_value;
    memset(&sg, 0, sizeof(sg));
    sg.ObjectCount = 1;
    sg.ObjectHandleArray = &p->fence;
    sg.BroadcastContextCount = 1;
    sg.BroadcastContextArray = &p->context;
    sg.MonitoredFenceValueArray = &value;
    st = k_SignalSynchronizationObjectFromGpu2(&sg);
    if (st) {
        say(p, "4. %s: submitted; SignalSynchronizationObjectFromGpu2: 0x%08lx", what, (unsigned long)st);
        return false;
    }
    done = fence_wait(p, p->fence, p->fence_cpu, value, &wst);
    QueryPerformanceCounter(&t1);
    say(p, "4. %s: SubmitCommand of %u dwords at 0x%llx: 0; fence %llu %s in %.2f ms (fence at %llu, wait 0x%08lx); the device's execution state %d",
        what, dwords, (unsigned long long)cmd->va, (unsigned long long)value, done ? "passed" : "NOT PASSED",
        (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)f.QuadPart, p->fence_cpu ? (unsigned long long)*p->fence_cpu : 0ull,
        (unsigned long)wst, execution_state(p));
    return done;
}

static void commands(probe *p)
{
    probe_bo cmd, data;
    volatile uint32_t *c, *d;
    unsigned n = 0;
    if (p->gen != 3 && p->gen != 4 && p->gen != 5) {
        say(p, "4. no command buffer submitted: this probe knows no packets for SoC \"%s\"", p->soc);
        return;
    }
    if (!bo_make(p, "the command buffer", 65536, false, &cmd)) return;
    if (!bo_make(p, "the data", 4096, false, &data)) {
        bo_free(p, &cmd);
        return;
    }
    c = (volatile uint32_t *)cmd.cpu;
    d = (volatile uint32_t *)data.cpu;
    /* NOPs alone: the safest submit there is. */
    for (n = 0; n < 4; n++) c[n] = p->gen >= 5 ? pkt7(CP_NOP, 0) : 0x80000000u;
    if (!submit(p, p->gen >= 5 ? "4 NOPs (type 7)" : "4 NOPs (type 2)", &cmd, 4)) goto out;
    n = 0;
    d[0] = 0;
    if (p->gen >= 5) {
        c[n++] = pkt7(CP_MEM_WRITE, 3);
        c[n++] = (uint32_t)data.va;
        c[n++] = (uint32_t)(data.va >> 32);
        c[n++] = PROBE_MAGIC;
        while (n & 3) c[n++] = pkt7(CP_NOP, 0);
    } else {
        c[n++] = pkt3(CP_MEM_WRITE, 2);
        c[n++] = (uint32_t)data.va;
        c[n++] = PROBE_MAGIC;
        while (n & 3) c[n++] = 0x80000000u;
    }
    if (submit(p, p->gen >= 5 ? "CP_MEM_WRITE (type 7)" : "CP_MEM_WRITE (type 3, a 32-bit address)", &cmd, n))
        say(p, "4. the data's first word: 0x%08x -- %s", d[0], d[0] == PROBE_MAGIC ? "PASS, the GPU ran the command buffer" : "FAIL, not 0xC0FFEE01");
out:
    bo_free(p, &data);
    bo_free(p, &cmd);
}

/* ------------------------------------------------------------------------------------------ 5. Mesa, 6. ANGLE */

typedef void *(APIENTRY *egl_get_display_fn)(void *);
typedef unsigned(APIENTRY *egl_initialize_fn)(void *, int *, int *);
typedef unsigned(APIENTRY *egl_terminate_fn)(void *);
typedef const char *(APIENTRY *egl_query_string_fn)(void *, int);
typedef unsigned(APIENTRY *egl_choose_config_fn)(void *, const int *, void **, int, int *);
typedef unsigned(APIENTRY *egl_bind_api_fn)(unsigned);
typedef void *(APIENTRY *egl_create_pbuffer_fn)(void *, void *, const int *);
typedef void *(APIENTRY *egl_create_context_fn)(void *, void *, void *, const int *);
typedef unsigned(APIENTRY *egl_make_current_fn)(void *, void *, void *, void *);
typedef unsigned(APIENTRY *egl_destroy_fn)(void *, void *);
typedef int(APIENTRY *egl_get_error_fn)(void);
typedef const unsigned char *(APIENTRY *gl_get_string_fn)(unsigned);
typedef void(APIENTRY *gl_clear_color_fn)(float, float, float, float);
typedef void(APIENTRY *gl_u_fn)(unsigned);
typedef void(APIENTRY *gl_void_fn)(void);
typedef void(APIENTRY *gl_read_pixels_fn)(int, int, int, int, unsigned, unsigned, void *);
typedef unsigned(APIENTRY *gl_get_error_fn)(void);
typedef unsigned(APIENTRY *gl_create_shader_fn)(unsigned);
typedef void(APIENTRY *gl_shader_source_fn)(unsigned, int, const char *const *, const int *);
typedef unsigned(APIENTRY *gl_create_program_fn)(void);
typedef void(APIENTRY *gl_attach_shader_fn)(unsigned, unsigned);
typedef void(APIENTRY *gl_bind_attrib_fn)(unsigned, unsigned, const char *);
typedef void(APIENTRY *gl_get_iv_fn)(unsigned, unsigned, int *);
typedef void(APIENTRY *gl_get_log_fn)(unsigned, int, int *, char *);
typedef int(APIENTRY *gl_get_uniform_location_fn)(unsigned, const char *);
typedef void(APIENTRY *gl_uniform4f_fn)(int, float, float, float, float);
typedef void(APIENTRY *gl_attrib_pointer_fn)(unsigned, int, unsigned, unsigned char, int, const void *);
typedef void(APIENTRY *gl_draw_arrays_fn)(unsigned, int, int);
typedef void(APIENTRY *gl_viewport_fn)(int, int, int, int);

typedef struct gles {
    gl_get_string_fn GetString;
    gl_clear_color_fn ClearColor;
    gl_u_fn Clear, CompileShader, LinkProgram, UseProgram, EnableVertexAttribArray;
    gl_void_fn Finish;
    gl_read_pixels_fn ReadPixels;
    gl_get_error_fn GetError;
    gl_create_shader_fn CreateShader;
    gl_shader_source_fn ShaderSource;
    gl_create_program_fn CreateProgram;
    gl_attach_shader_fn AttachShader;
    gl_bind_attrib_fn BindAttribLocation;
    gl_get_iv_fn GetShaderiv, GetProgramiv;
    gl_get_log_fn GetShaderInfoLog, GetProgramInfoLog;
    gl_get_uniform_location_fn GetUniformLocation;
    gl_uniform4f_fn Uniform4f;
    gl_attrib_pointer_fn VertexAttribPointer;
    gl_draw_arrays_fn DrawArrays;
    gl_viewport_fn Viewport;
} gles;

static const char *text_or(const char *s) { return s ? s : "(none)"; }

static double now_ms(void)
{
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&f);
    return (double)t.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* A program of the vertex shader below and `fragment`, its attribute 0 the position; 0 where it did not compile or link. */
static unsigned program(probe *p, int step, const gles *g, const char *fragment)
{
    static const char *const vertex = "attribute vec2 p; uniform vec4 o; void main() { gl_Position = vec4(p * o.zw + o.xy, 0.0, 1.0); }";
    const char *text[2] = { vertex, fragment };
    unsigned s[2], prog;
    int ok = 0, i;
    char log[300] = "";
    for (i = 0; i < 2; i++) {
        s[i] = g->CreateShader(i ? 0x8B30 : 0x8B31);
        g->ShaderSource(s[i], 1, &text[i], NULL);
        g->CompileShader(s[i]);
        g->GetShaderiv(s[i], 0x8B81 /* GL_COMPILE_STATUS */, &ok);
        if (!ok) {
            g->GetShaderInfoLog(s[i], (int)sizeof(log), NULL, log);
            say(p, "%d. the %s shader did not compile: %s", step, i ? "fragment" : "vertex", log);
            return 0;
        }
    }
    prog = g->CreateProgram();
    g->AttachShader(prog, s[0]);
    g->AttachShader(prog, s[1]);
    g->BindAttribLocation(prog, 0, "p");
    g->LinkProgram(prog);
    g->GetProgramiv(prog, 0x8B82 /* GL_LINK_STATUS */, &ok);
    if (!ok) {
        g->GetProgramInfoLog(prog, (int)sizeof(log), NULL, log);
        say(p, "%d. a program did not link: %s", step, log);
        return 0;
    }
    return prog;
}

/*
 * The frames timed, each finished (glFinish): `frames` of what `kind` says over the current surface of w x h --
 * 0: a clear and one triangle over all of it (fill); 1: the same triangle with the ALU shader (shading); 2: a clear and
 * 400 small triangles, each with its own uniform (draw calls). Their time in ms.
 */
static double frames_ms(const gles *g, unsigned flat, unsigned alu, int w, int h, int frames, int kind)
{
    unsigned prog = kind == 1 ? alu : flat;
    int o = g->GetUniformLocation(prog, "o"), c = g->GetUniformLocation(prog, "c");
    double t0;
    int i, j;
    g->UseProgram(prog);
    g->Viewport(0, 0, w, h);
    t0 = now_ms();
    for (i = 0; i < frames; i++) {
        g->ClearColor(0.0f, 0.0f, (float)(i & 1), 1.0f);
        g->Clear(0x4000);
        if (kind < 2) {
            g->Uniform4f(o, 0.0f, 0.0f, 1.0f, 1.0f);
            g->Uniform4f(c, 0.0f, 1.0f, 0.0f, 1.0f);
            g->DrawArrays(0x0004, 0, 3);
        } else {
            for (j = 0; j < 400; j++) {
                g->Uniform4f(o, (float)(j % 20) / 10.0f - 0.95f, (float)(j / 20) / 10.0f - 0.95f, 0.02f, 0.02f);
                g->Uniform4f(c, (float)(j & 1), (float)(j & 2) / 2.0f, (float)(j & 4) / 4.0f, 1.0f);
                g->DrawArrays(0x0004, 0, 3);
            }
        }
        g->Finish();
    }
    return now_ms() - t0;
}

/*
 * One OpenGL ES's EGL (`gles_dll`, `egl_dll`, loaded from the package as the core loads them), step `step`: the default
 * display, a 64x64 pbuffer and an ES 2 context, a clear and a triangle read back, then frames timed at 720x1280 (fill,
 * shading, draw calls) -- the same for Mesa and ANGLE, so the two can be set side by side.
 */
static void egl_run(probe *p, int step, const char *what, const char *gles_dll, const char *egl_dll, bool mesa)
{
    static const float tri[] = { -1.0f, -1.0f, 3.0f, -1.0f, -1.0f, 3.0f };
    egl_get_display_fn get_display;
    egl_initialize_fn initialize;
    egl_terminate_fn terminate;
    egl_query_string_fn query_string;
    egl_choose_config_fn choose_config;
    egl_bind_api_fn bind_api;
    egl_create_pbuffer_fn create_pbuffer;
    egl_create_context_fn create_context;
    egl_make_current_fn make_current;
    egl_destroy_fn destroy_surface, destroy_context;
    egl_get_error_fn egl_error;
    gles g;
    void *lgles, *legl, *d, *config = NULL, *surface = NULL, *big = NULL, *context = NULL;
    int major = 0, minor = 0, configs = 0;
    unsigned char px[4] = { 0 };
    unsigned flat, alu;
    double t0, ms;
    bool caught;
    const int config_attribs[] = { 0x3033, 0x0001, 0x3040, 0x0004, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038 };
    const int small_attribs[] = { 0x3057, 64, 0x3056, 64, 0x3038 };
    const int big_attribs[] = { 0x3057, 720, 0x3056, 1280, 0x3038 };
    const int context_attribs[] = { 0x3098, 2, 0x3038 };
    caught = mesa && mg_host_stderr_to_log_begin("mesa: ");
    lgles = mg_dl_open(gles_dll);
    legl = lgles ? mg_dl_open(egl_dll) : NULL;
    if (caught) mg_host_stderr_to_log_end();
    say(p, "%d. %s: %s %s, %s %s%s", step, what, gles_dll, lgles ? "loaded" : "NOT loaded", egl_dll, legl ? "loaded" : "NOT loaded",
        mesa ? " (what Mesa says on stderr is in the log as \"mesa: \")" : "");
    if (!lgles || !legl) return;
#define EGL(var, type, name) var = (type)(void *)mg_dl_sym(legl, "egl" #name)
    EGL(get_display, egl_get_display_fn, GetDisplay);
    EGL(initialize, egl_initialize_fn, Initialize);
    EGL(terminate, egl_terminate_fn, Terminate);
    EGL(query_string, egl_query_string_fn, QueryString);
    EGL(choose_config, egl_choose_config_fn, ChooseConfig);
    EGL(bind_api, egl_bind_api_fn, BindAPI);
    EGL(create_pbuffer, egl_create_pbuffer_fn, CreatePbufferSurface);
    EGL(create_context, egl_create_context_fn, CreateContext);
    EGL(make_current, egl_make_current_fn, MakeCurrent);
    EGL(destroy_surface, egl_destroy_fn, DestroySurface);
    EGL(destroy_context, egl_destroy_fn, DestroyContext);
    EGL(egl_error, egl_get_error_fn, GetError);
#undef EGL
#define GL(type, name) g.name = (type)(void *)mg_dl_sym(lgles, "gl" #name)
    GL(gl_get_string_fn, GetString); GL(gl_clear_color_fn, ClearColor); GL(gl_u_fn, Clear); GL(gl_u_fn, CompileShader);
    GL(gl_u_fn, LinkProgram); GL(gl_u_fn, UseProgram); GL(gl_u_fn, EnableVertexAttribArray); GL(gl_void_fn, Finish);
    GL(gl_read_pixels_fn, ReadPixels); GL(gl_get_error_fn, GetError); GL(gl_create_shader_fn, CreateShader);
    GL(gl_shader_source_fn, ShaderSource); GL(gl_create_program_fn, CreateProgram); GL(gl_attach_shader_fn, AttachShader);
    GL(gl_bind_attrib_fn, BindAttribLocation); GL(gl_get_iv_fn, GetShaderiv); GL(gl_get_iv_fn, GetProgramiv);
    GL(gl_get_log_fn, GetShaderInfoLog); GL(gl_get_log_fn, GetProgramInfoLog); GL(gl_get_uniform_location_fn, GetUniformLocation);
    GL(gl_uniform4f_fn, Uniform4f); GL(gl_attrib_pointer_fn, VertexAttribPointer); GL(gl_draw_arrays_fn, DrawArrays);
    GL(gl_viewport_fn, Viewport);
#undef GL
    if (!get_display || !initialize || !terminate || !query_string || !choose_config || !bind_api || !create_pbuffer || !create_context ||
        !make_current || !destroy_surface || !destroy_context || !egl_error || !g.GetString || !g.ClearColor || !g.Clear ||
        !g.CompileShader || !g.LinkProgram || !g.UseProgram || !g.EnableVertexAttribArray || !g.Finish || !g.ReadPixels ||
        !g.GetError || !g.CreateShader || !g.ShaderSource || !g.CreateProgram || !g.AttachShader || !g.BindAttribLocation ||
        !g.GetShaderiv || !g.GetProgramiv || !g.GetShaderInfoLog || !g.GetProgramInfoLog || !g.GetUniformLocation || !g.Uniform4f ||
        !g.VertexAttribPointer || !g.DrawArrays || !g.Viewport) {
        say(p, "%d. %s: its DLLs lack a function of EGL's or OpenGL ES 2's this probe calls", step, what);
        return;
    }
    t0 = now_ms();
    d = get_display(NULL);
    if (!d || !initialize(d, &major, &minor)) {
        say(p, "%d. %s: eglInitialize of the default display FAILED (EGL error 0x%x) in %.0f ms%s", step, what, (unsigned)egl_error(),
            now_ms() - t0, mesa ? " -- the core's open: the lines \"mesa: \" before say why" : "");
        return;
    }
    say(p, "%d. %s: eglInitialize: EGL %d.%d in %.0f ms; vendor \"%s\", version \"%s\"", step, what, major, minor, now_ms() - t0,
        text_or(query_string(d, 0x3053)), text_or(query_string(d, 0x3054)));
    bind_api(0x30A0);
    if (!choose_config(d, config_attribs, &config, 1, &configs) || configs < 1) {
        say(p, "%d. %s: eglChooseConfig (RGBA8, pbuffer, ES 2): none (EGL error 0x%x)", step, what, (unsigned)egl_error());
        goto done;
    }
    surface = create_pbuffer(d, config, small_attribs);
    context = surface ? create_context(d, config, NULL, context_attribs) : NULL;
    if (!surface || !context || !make_current(d, surface, surface, context)) {
        say(p, "%d. %s: a 64x64 pbuffer and an ES 2 context: %s, %s, not current (EGL error 0x%x)", step, what, surface ? "made" : "NOT made",
            context ? "made" : "NOT made", (unsigned)egl_error());
        goto done;
    }
    say(p, "%d. %s: renderer \"%s\", version \"%s\", GLSL \"%s\"", step, what, text_or((const char *)g.GetString(0x1F01)),
        text_or((const char *)g.GetString(0x1F02)), text_or((const char *)g.GetString(0x8B8C)));
    g.Viewport(0, 0, 64, 64);
    g.ClearColor(1.0f, 0.0f, 0.0f, 1.0f);
    g.Clear(0x4000);
    t0 = now_ms();
    g.ReadPixels(32, 32, 1, 1, 0x1908, 0x1401, px);
    ms = now_ms() - t0;
    say(p, "%d. %s: a clear to red read back: %u,%u,%u,%u in %.1f ms (GL error 0x%x) -- %s", step, what, px[0], px[1], px[2], px[3], ms,
        g.GetError(), px[0] == 255 && px[1] == 0 && px[2] == 0 ? "PASS" : "FAIL");
    t0 = now_ms();
    flat = program(p, step, &g, "precision mediump float; uniform vec4 c; void main() { gl_FragColor = c; }");
    alu = program(p, step, &g,
                  "precision mediump float; uniform vec4 c; void main() { vec2 q = gl_FragCoord.xy * 0.01; float a = 0.0; "
                  "for (int i = 0; i < 24; i++) { a += sin(q.x + float(i)) * cos(q.y - float(i)); q = q.yx * 1.01; } "
                  "gl_FragColor = vec4(c.rgb * fract(a), 1.0); }");
    if (!flat || !alu) goto done;
    say(p, "%d. %s: two programs compiled and linked in %.0f ms", step, what, now_ms() - t0);
    g.UseProgram(flat);
    g.Uniform4f(g.GetUniformLocation(flat, "o"), 0.0f, 0.0f, 1.0f, 1.0f);
    g.Uniform4f(g.GetUniformLocation(flat, "c"), 0.0f, 1.0f, 0.0f, 1.0f);
    g.VertexAttribPointer(0, 2, 0x1406, 0, 0, tri);
    g.EnableVertexAttribArray(0);
    g.ClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    g.Clear(0x4000);
    g.DrawArrays(0x0004, 0, 3);
    memset(px, 0, sizeof(px));
    g.ReadPixels(32, 32, 1, 1, 0x1908, 0x1401, px);
    say(p, "%d. %s: a green triangle over the window read back: %u,%u,%u,%u (GL error 0x%x) -- %s", step, what, px[0], px[1], px[2], px[3],
        g.GetError(), px[0] == 0 && px[1] == 255 && px[2] == 0 ? "PASS" : "FAIL");
    ms = frames_ms(&g, flat, alu, 64, 64, 120, 0);
    say(p, "%d. %s: 120 frames of a clear and the triangle at 64x64, each finished: %.1f ms a frame", step, what, ms / 120.0);
    big = create_pbuffer(d, config, big_attribs);
    if (big && make_current(d, big, big, context)) {
        static const char *const kinds[] = { "fill (a clear and a triangle over it all)", "shading (24 sin and cos a pixel)",
                                             "draw calls (a clear and 400 small triangles, a uniform each)" };
        static const int counts[] = { 30, 10, 20 };
        int k;
        for (k = 0; k < 3; k++) {
            ms = frames_ms(&g, flat, alu, 720, 1280, counts[k], k);
            say(p, "%d. %s: 720x1280, %s: %d frames, each finished, %.1f ms a frame, %.1f a second (GL error 0x%x)", step, what, kinds[k],
                counts[k], ms / counts[k], ms > 0 ? counts[k] * 1000.0 / ms : 0.0, g.GetError());
        }
        memset(px, 0, sizeof(px));
        g.ReadPixels(360, 640, 1, 1, 0x1908, 0x1401, px);
        say(p, "%d. %s: the last frame's middle: %u,%u,%u,%u", step, what, px[0], px[1], px[2], px[3]);
    } else {
        say(p, "%d. %s: a 720x1280 pbuffer: not made or not current (EGL error 0x%x)", step, what, (unsigned)egl_error());
    }
    say(p, "%d. %s: done", step, what);
done:
    make_current(d, NULL, NULL, NULL);
    if (big) destroy_surface(d, big);
    if (surface) destroy_surface(d, surface);
    if (context) destroy_context(d, context);
    terminate(d);
}

static void mesa(probe *p, const char *data_dir)
{
    /* Mesa's own diagnosis, as the flag mesa-diag asks it: the core's debugging lines (the UMD's name, the SoC, each BO)
       and a hung GPU's command buffers in the data folder (fdkmt_hang_<n>.bin). */
    mg_host_setenv("FDKMT_DEBUG", "1");
    mg_host_setenv("FDKMT_DUMP_HANG", "1");
    mg_host_setenv("MESA_LOG_DIR", data_dir);
    /* And the core's bring-up journal, whatever the GPU, each step on the disk before the next (fd_kmt.c; mg_egl.c,
       mesa_journal): fdkmt-steps-probe.txt, with the first submits' command buffers in fdkmt-submit-<n>.bin. */
    {
        char journal[760];
        snprintf(journal, sizeof(journal), "%s/fdkmt-steps-probe.txt", data_dir);
        mg_host_setenv("FDKMT_STEPS_FILE", journal);
        mg_host_setenv("FDKMT_STEPS", "1");
        say(p, "6. the D3DKMT core's bring-up journal: %s", journal);
    }
    if (p->what & MG_KMT_PROBE_SYSMEM) {
        mg_host_setenv("FD_D3DKMT_GMEM", "0");
        say(p, "6. Mesa renders every batch in system memory (FD_D3DKMT_GMEM=0: the flag mesa-sysmem)");
    } else if (p->what & MG_KMT_PROBE_GMEM) {
        mg_host_setenv("FD_D3DKMT_GMEM", "1");
        say(p, "6. Mesa renders in GMEM tiles, an a4xx too (FD_D3DKMT_GMEM=1: the flag mesa-gmem)");
    }
    egl_run(p, 6, "Mesa", "libGLESv2_mesa.dll", "libEGL_mesa.dll", true);
}

/* ------------------------------------------------------------------------------------------------------ the thread */

typedef struct probe_args {
    char package_dir[700], data_dir[700];
    unsigned what;
} probe_args;

/*
 * The step that gives the GPU work (4 to 6), written to mesa-probe-step.txt before it begins and removed once it is over:
 * where the process ended in one -- a crash in a driver, Megler's own process ending at every start while the flag is
 * there -- the next start finds it, says so, leaves that step out and removes the file: the start after tries it again.
 */
static void step_mark(const char *file, int step)
{
    char text[8];
    int n = snprintf(text, sizeof(text), "%d", step);
    if (step) {
        /* (On the disk before the step: a phone that restarts in it keeps what was not yet there as zeros.) */
        mg_file *f = mg_file_open(file, MG_O_WRITE | MG_O_CREATE | MG_O_TRUNC, NULL);
        if (f) {
            (void)mg_file_write(f, text, (size_t)n, NULL);
            (void)mg_file_sync(f);
            mg_file_close(f);
        }
    } else {
        mg_path_remove(file, NULL);
    }
}

static DWORD WINAPI probe_thread(void *arg)
{
    probe_args *a = (probe_args *)arg;
    probe p;
    HMODULE gdi;
    char step_file[720];
    u8 *last;
    size_t last_size = 0;
    memset(&p, 0, sizeof(p));
    p.what = a->what;
    snprintf(p.path, sizeof(p.path), "%s/mesa-probe.txt", a->data_dir);
    snprintf(step_file, sizeof(step_file), "%s/mesa-probe-step.txt", a->data_dir);
    last = mg_file_read_all(step_file, &last_size);
    if (last) {
        static const unsigned bits[] = { 0, 0, 0, 0, MG_KMT_PROBE_SUBMIT, MG_KMT_PROBE_ANGLE, MG_KMT_PROBE_MESA };
        int step = last_size ? last[0] - '0' : 0;
        if (step >= 4 && step <= 6) p.what &= ~bits[step];
        free(last);
        step_mark(step_file, 0);
        say(&p, "the probe's last run ended in step %d, the process with it: step %d is left out this time", step, step);
    }
    say(&p, "the graphics kernel's probe (the flag mesa-probe): adapters, device, allocations%s%s%s", (p.what & MG_KMT_PROBE_SUBMIT) ? ", command buffers" : "",
        (p.what & MG_KMT_PROBE_ANGLE) ? ", ANGLE" : "", (p.what & MG_KMT_PROBE_MESA) ? ", Mesa" : "");
    gdi = LoadLibraryExW(L"gdi32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
#define PROBE_LOAD(name) k_##name = gdi ? (kmt_fn)(void *)GetProcAddress(gdi, "D3DKMT" #name) : NULL;
    PROBE_KMT(PROBE_LOAD)
#undef PROBE_LOAD
#define PROBE_CHECK(name) || !k_##name
    if (!gdi PROBE_KMT(PROBE_CHECK)) {
        say(&p, "gdi32.dll %s, or it lacks a D3DKMT function the probe calls", gdi ? "loaded" : "NOT loaded");
        goto out;
    }
#undef PROBE_CHECK
    p.event = CreateEventW(NULL, TRUE, FALSE, NULL);
    adapters(&p);
    if (p.adapter && device(&p)) {
        allocations(&p);
        if ((p.what & MG_KMT_PROBE_SUBMIT) && p.context) {
            step_mark(step_file, 4);
            commands(&p);
            step_mark(step_file, 0);
        } else if (p.what & MG_KMT_PROBE_SUBMIT) {
            say(&p, "4. no command buffer submitted: no context was made");
        }
    }
    if (p.fence) {
        D3DKMT_DESTROYSYNCHRONIZATIONOBJECT ds;
        ds.hSyncObject = p.fence;
        k_DestroySynchronizationObject(&ds);
    }
    if (p.paging) {
        D3DDDI_DESTROYPAGINGQUEUE dq;
        dq.hPagingQueue = p.paging;
        k_DestroyPagingQueue(&dq);
    }
    if (p.context) {
        D3DKMT_DESTROYCONTEXT dc;
        dc.hContext = p.context;
        k_DestroyContext(&dc);
    }
    if (p.device) {
        D3DKMT_DESTROYDEVICE dd;
        dd.hDevice = p.device;
        k_DestroyDevice(&dd);
    }
    if (p.adapter) {
        D3DKMT_CLOSEADAPTER ca;
        ca.hAdapter = p.adapter;
        k_CloseAdapter(&ca);
    }
    /* (ANGLE first: the same frames on Direct3D 11, to set Mesa's beside, and had before Mesa can hang the GPU.) */
    if (p.what & MG_KMT_PROBE_ANGLE) {
        step_mark(step_file, 5);
        egl_run(&p, 5, "ANGLE", "libGLESv2.dll", "libEGL.dll", false);
        step_mark(step_file, 0);
    }
    if (p.what & MG_KMT_PROBE_MESA) {
        step_mark(step_file, 6);
        mesa(&p, a->data_dir);
        step_mark(step_file, 0);
    }
out:
    say(&p, "the probe is over");
    if (p.event) CloseHandle(p.event);
    free(p.text);
    free(a);
    return 0;
}

bool mg_host_kmt_probe(const char *package_dir, const char *data_dir, unsigned what)
{
    static LONG started;
    probe_args *a;
    HANDLE t;
    if (InterlockedExchange(&started, 1)) return false;
    a = (probe_args *)calloc(1, sizeof(*a));
    if (!a) return false;
    snprintf(a->package_dir, sizeof(a->package_dir), "%s", package_dir ? package_dir : ".");
    snprintf(a->data_dir, sizeof(a->data_dir), "%s", data_dir ? data_dir : ".");
    a->what = what;
    t = CreateThread(NULL, 1 << 20, probe_thread, a, 0, NULL);
    if (!t) {
        free(a);
        return false;
    }
    CloseHandle(t);
    return true;
}

#else

#include "mg_host.h"

bool mg_host_kmt_probe(const char *package_dir, const char *data_dir, unsigned what)
{
    (void)package_dir;
    (void)data_dir;
    (void)what;
    mg_warn("mesa-probe: the graphics kernel's probe is for Windows alone");
    return false;
}

#endif
