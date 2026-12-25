/*
 * A channel between two processes of different app containers, made of what both can open: a file in a folder both may use
 * (the publisher cache folder of Megler's packages), mapped by both, and byte-range locks on it as the signals.
 *
 * The memory: a header and SLOTS slots, each a call's request and answer (CHAN_DATA bytes each way).
 *
 * The signals: a waiter asks for a lock byte the other side holds (LockFileEx), and the holder lets it go to wake it.
 * A slot has four bytes, Q0 Q1 (the caller's: "a request is there") and R0 R1 (the server's: "the answer is there"), held in
 * turn: at the start the caller holds Q0 and the server R0. The caller's k-th call (k = 0, 1, 0, 1 ...) takes Q(1-k) (free:
 * the server let it go as it woke for the last call), lets Q(k) go (the server, waiting on it, wakes), and waits on R(k);
 * the server, woken with Q(k), lets it go at once, does the work, takes R(1-k) (free: the caller let it go as it woke last
 * time) and lets R(k) go. A byte let go before the other side waits on it is simply free when it asks: no signal is lost.
 *
 * Each side also holds an "alive" byte for as long as it runs. Windows lets a process's locks go when it ends, however it
 * ends: a wait on the other's alive byte is a notice of its death, and a wait on any byte it held ends too (a caller waiting
 * for an answer from a server that died is woken, and finds no answer).
 *
 * A thread that waits needs a handle of its own (the waits are overlapped, each with an event, so that they can end by
 * time): locks are the handle's, and a handle's own locks bind its other uses.
 *
 * Used by the PC probe (tools/ipc-probe/ipcprobe.c) and the phone probe (app/IpcProbe/App.cpp).
 */
#pragma once

#include <windows.h>
#include <string.h>

#define CHAN_SLOTS 4
#define CHAN_DATA (64 * 1024)
/* Lock bytes lie past the data: mapped views ignore locks, but reads and writes through a handle would not. */
#define CHAN_LOCK_BASE 0x40000000ull
#define CHAN_ALIVE_A (CHAN_LOCK_BASE + 0)
#define CHAN_ALIVE_B (CHAN_LOCK_BASE + 1)
#define CHAN_Q(s, i) (CHAN_LOCK_BASE + 16 + (s) * 4 + (i))
#define CHAN_R(s, i) (CHAN_LOCK_BASE + 16 + (s) * 4 + 2 + (i))

typedef struct {
    volatile LONG req_seq, rep_seq;
    volatile LONG req_len, rep_len;
    unsigned char req[CHAN_DATA];
    unsigned char rep[CHAN_DATA];
} chan_slot;

typedef struct {
    volatile LONG magic;
    volatile LONG a_ready, b_ready, b_done, a_port;
    volatile LONG b_watching;           /* B waits on A's alive byte */
    volatile LONGLONG kill_qpc;         /* when A was ended (the PC's parent) */
    volatile LONGLONG seen_qpc;         /* when B's wait ended */
    volatile LONG seen_how;             /* 1: B's lock on A's alive byte was granted */
    chan_slot slot[CHAN_SLOTS];
} chan_t;

static inline HANDLE chan_open(const wchar_t *dir, BOOL overlapped)
{
    wchar_t path[MAX_PATH];
    CREATEFILE2_EXTENDED_PARAMETERS p;
    memset(&p, 0, sizeof(p));
    p.dwSize = sizeof(p);
    p.dwFileAttributes = FILE_ATTRIBUTE_TEMPORARY;
    p.dwFileFlags = overlapped ? FILE_FLAG_OVERLAPPED : 0;
    wcscpy_s(path, MAX_PATH, dir);
    wcscat_s(path, MAX_PATH, L"\\chan.dat");
    return CreateFile2(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_ALWAYS, &p);
}

/* The file at the channel's size (it grows, never shrinks: the other side may have made it), mapped. */
static inline chan_t *chan_map(HANDLE f)
{
    HANDLE m;
    chan_t *c;
    LARGE_INTEGER size, cur;
    size.QuadPart = sizeof(chan_t);
    if (GetFileSizeEx(f, &cur) && cur.QuadPart < size.QuadPart) {
        if (!SetFilePointerEx(f, size, NULL, FILE_BEGIN) || !SetEndOfFile(f)) return NULL;
    }
    m = CreateFileMappingFromApp(f, NULL, PAGE_READWRITE, sizeof(chan_t), NULL);
    if (!m) return NULL;
    c = (chan_t *)MapViewOfFileFromApp(m, FILE_MAP_READ | FILE_MAP_WRITE, 0, sizeof(chan_t));
    CloseHandle(m);
    return c;
}

/* A handle that takes lock bytes, waiting with its own event. */
typedef struct {
    HANDLE f;
    OVERLAPPED o;
} chan_locker;

static inline BOOL chan_locker_init(chan_locker *l, const wchar_t *dir)
{
    memset(l, 0, sizeof(*l));
    l->f = chan_open(dir, TRUE);
    l->o.hEvent = CreateEventExW(NULL, NULL, CREATE_EVENT_MANUAL_RESET, EVENT_ALL_ACCESS);
    return l->f != INVALID_HANDLE_VALUE && l->o.hEvent;
}

/* The byte at `at` taken, waiting for it up to `timeout_ms` (INFINITE: as long as it takes). */
static inline BOOL chan_take(chan_locker *l, unsigned long long at, DWORD timeout_ms)
{
    DWORD got;
    l->o.Offset = (DWORD)at;
    l->o.OffsetHigh = (DWORD)(at >> 32);
    ResetEvent(l->o.hEvent);
    if (LockFileEx(l->f, LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &l->o)) return TRUE;
    if (GetLastError() != ERROR_IO_PENDING) return FALSE;
    if (WaitForSingleObjectEx(l->o.hEvent, timeout_ms, FALSE) != WAIT_OBJECT_0) {
        CancelIoEx(l->f, &l->o);
        GetOverlappedResult(l->f, &l->o, &got, TRUE);
        return FALSE;
    }
    return GetOverlappedResult(l->f, &l->o, &got, FALSE);
}

static inline BOOL chan_give(chan_locker *l, unsigned long long at)
{
    OVERLAPPED o;
    memset(&o, 0, sizeof(o));
    o.Offset = (DWORD)at;
    o.OffsetHigh = (DWORD)(at >> 32);
    return UnlockFileEx(l->f, 0, 1, 0, &o);
}

/* ---- the server's side of a slot (A): one thread each */

typedef struct {
    chan_t *c;
    int s;
    chan_locker l;
    void (*work)(chan_slot *sl);
} chan_server;

static inline void chan_echo_work(chan_slot *sl)
{
    LONG n = sl->req_len, i;
    for (i = 0; i < n; i++) sl->rep[i] = (unsigned char)(sl->req[i] + 1);
    sl->rep_len = n;
}

/* Serves calls on its slot until the caller is gone (0) or a wait fails (1). */
static inline DWORD chan_serve(chan_server *v)
{
    chan_slot *sl = &v->c->slot[v->s];
    int k = 0;
    while (!v->c->b_ready) Sleep(1);   /* B holds its request bytes first: a wait on a free one would end at once */
    for (;;) {
        LONG seq;
        if (!chan_take(&v->l, CHAN_Q(v->s, k), INFINITE)) return 1;
        chan_give(&v->l, CHAN_Q(v->s, k));
        seq = sl->req_seq;
        if (seq == sl->rep_seq) return 0;   /* woken with no call: B ended (its locks went with it) */
        v->work(sl);
        MemoryBarrier();
        sl->rep_seq = seq;
        chan_take(&v->l, CHAN_R(v->s, 1 - k), INFINITE);   /* free: B let it go when it woke last time */
        chan_give(&v->l, CHAN_R(v->s, k));                 /* B wakes */
        k = 1 - k;
    }
}

/* ---- the caller's side of a slot (B) */

typedef struct {
    chan_t *c;
    int s, k;
    chan_locker l;
} chan_caller;

/* A call: `n` bytes in, the answer's length in *rep_n. False when the server ended without answering, or a wait ran out. */
static inline BOOL chan_call(chan_caller *cl, const unsigned char *data, LONG n, LONG *rep_n)
{
    chan_slot *sl = &cl->c->slot[cl->s];
    LONG seq = sl->req_seq + 1;
    memcpy(sl->req, data, n);
    sl->req_len = n;
    MemoryBarrier();
    sl->req_seq = seq;
    if (!chan_take(&cl->l, CHAN_Q(cl->s, 1 - cl->k), 5000)) return FALSE;
    chan_give(&cl->l, CHAN_Q(cl->s, cl->k));
    if (!chan_take(&cl->l, CHAN_R(cl->s, cl->k), 10000)) return FALSE;
    chan_give(&cl->l, CHAN_R(cl->s, cl->k));
    cl->k = 1 - cl->k;
    if (sl->rep_seq != seq) return FALSE;
    *rep_n = sl->rep_len;
    return TRUE;
}

/* ---- named objects of another container, and the APIs a packaged app's headers hide (found in the loaded system DLLs) */

#ifdef __cplusplus
extern "C"
#endif
WINBASEAPI HMODULE WINAPI GetModuleHandleW(LPCWSTR lpModuleName);

static inline FARPROC chan_api(const wchar_t *dll, const char *name)
{
    HMODULE m = GetModuleHandleW(dll);
    return m ? GetProcAddress(m, name) : NULL;
}

/* A security descriptor that lets Everyone and every app container (ALL APPLICATION PACKAGES) in, with a low label. */
static inline BOOL chan_open_sd(SECURITY_ATTRIBUTES *sa)
{
    typedef BOOL (WINAPI *sddl_fn)(LPCWSTR, DWORD, PSECURITY_DESCRIPTOR *, PULONG);
    sddl_fn sddl = (sddl_fn)chan_api(L"sechost.dll", "ConvertStringSecurityDescriptorToSecurityDescriptorW");
    PSECURITY_DESCRIPTOR sd = NULL;
    if (!sddl) sddl = (sddl_fn)chan_api(L"advapi32.dll", "ConvertStringSecurityDescriptorToSecurityDescriptorW");
    if (!sddl || !sddl(L"D:(A;;GA;;;WD)(A;;GA;;;AC)S:(ML;;NW;;;LW)", 1, &sd, NULL)) return FALSE;
    sa->nLength = sizeof(*sa);
    sa->lpSecurityDescriptor = sd;
    sa->bInheritHandle = FALSE;
    return TRUE;
}

/* This process's named objects' folder ("AppContainerNamedObjects\S-1-15-2-..."), empty where it has none. */
static inline void chan_objects_path(wchar_t *out, ULONG cap)
{
    typedef BOOL (WINAPI *path_fn)(HANDLE, PSID, ULONG, LPWSTR, PULONG);
    path_fn get_path = (path_fn)chan_api(L"kernelbase.dll", "GetAppContainerNamedObjectPath");
    ULONG len = 0;
    out[0] = 0;
    if (!get_path || !get_path(NULL, NULL, cap, out, &len)) out[0] = 0;
}

static inline HANDLE chan_make_pipe(const wchar_t *name, SECURITY_ATTRIBUTES *sa)
{
    typedef HANDLE (WINAPI *pipe_fn)(LPCWSTR, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, LPSECURITY_ATTRIBUTES);
    pipe_fn make = (pipe_fn)chan_api(L"kernelbase.dll", "CreateNamedPipeW");
    if (!make) make = (pipe_fn)chan_api(L"kernel32.dll", "CreateNamedPipeW");
    if (!make) { SetLastError(ERROR_PROC_NOT_FOUND); return INVALID_HANDLE_VALUE; }
    return make(name, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, 0 /* PIPE_TYPE_BYTE | PIPE_WAIT */, 1, 4096, 4096, 0, sa);
}

/* NtOpenEvent of an absolute name ("\Sessions\1\AppContainerNamedObjects\<sid>\<name>"): its NTSTATUS, and the handle. */
static inline LONG chan_open_event(const wchar_t *name, HANDLE *h)
{
    typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } ustr;
    typedef struct { ULONG Length; HANDLE RootDirectory; ustr *ObjectName; ULONG Attributes; void *sd, *qos; } oattr;
    typedef LONG (NTAPI *open_fn)(HANDLE *, ACCESS_MASK, oattr *);
    open_fn nt_open_event = (open_fn)chan_api(L"ntdll.dll", "NtOpenEvent");
    ustr u;
    oattr oa;
    *h = NULL;
    if (!nt_open_event) return -1;
    u.Buffer = (PWSTR)name;
    u.Length = (USHORT)(wcslen(name) * 2);
    u.MaximumLength = u.Length + 2;
    memset(&oa, 0, sizeof(oa));
    oa.Length = sizeof(oa);
    oa.ObjectName = &u;
    oa.Attributes = 0x40;   /* OBJ_CASE_INSENSITIVE */
    return nt_open_event(h, EVENT_MODIFY_STATE | SYNCHRONIZE, &oa);
}

static inline DWORD chan_session(void)
{
    typedef BOOL (WINAPI *sess_fn)(DWORD, DWORD *);
    sess_fn f = (sess_fn)chan_api(L"kernelbase.dll", "ProcessIdToSessionId");
    DWORD s = 1;
    if (!f) f = (sess_fn)chan_api(L"kernel32.dll", "ProcessIdToSessionId");
    if (f) f(GetCurrentProcessId(), &s);
    return s;
}
