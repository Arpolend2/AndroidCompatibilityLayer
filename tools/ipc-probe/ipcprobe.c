/*
 * A probe of the ways two app containers -- two of Megler's packages, each its own process -- can talk to each other, run
 * on a PC (tools/ipc-probe/run.sh): Google Play services in a process of their own need a channel between an app's process
 * and theirs. The phone's probe is app/IpcProbe (two packages); both use the channel of app/IpcProbe/chan.h.
 *
 *   ipcprobe parent <folder>          makes two app containers (profiles Megler.IpcProbe.A and .B), a folder both may
 *                                     use (as the publisher cache folder is both packages'), starts A and B in them, waits,
 *                                     ends A to see how fast B learns it, says what each found, and takes the profiles away
 *   ipcprobe child A|B <folder> <sid> what runs in a container (the parent starts it; <sid> is the other's)
 *
 * What A and B try, each said in <folder>\log-<letter>.txt:
 *  - a file both open in the shared folder, mapped by both (shared memory);
 *  - byte-range locks as the signal between them (chan.h): calls B -> A on 4 slots, their round trips timed with 64 bytes,
 *    4 KB and 60 KB each way, then four threads at once;
 *  - the end of a process seen by the other: A holds a byte while it lives, B waits on it, and the parent ends A;
 *  - named objects of one container opened by the other (an event and a named pipe, made with a DACL that lets both in);
 *  - TCP on the loopback address, A listening and B connecting.
 */
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#include <userenv.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "../../app/IpcProbe/chan.h"

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "userenv.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "onecore.lib")

static FILE *g_log;
static LARGE_INTEGER g_freq;

static void say(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vfprintf(g_log ? g_log : stdout, fmt, a);
    va_end(a);
    fputc('\n', g_log ? g_log : stdout);
    fflush(g_log ? g_log : stdout);
}

static LONGLONG now(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

static double us_since(LONGLONG t0) { return (double)(now() - t0) * 1e6 / (double)g_freq.QuadPart; }

/* ---- A: the side that serves (Google Play services' process) */

static DWORD WINAPI serve_thread(void *p)
{
    chan_server *v = (chan_server *)p;
    DWORD r = chan_serve(v);
    say("A slot %d: %s", v->s, r ? "a wait failed" : "woken with no call: B has ended");
    return r;
}

static int run_a(const wchar_t *dir)
{
    HANDLE f = chan_open(dir, FALSE);
    chan_t *c;
    chan_locker alive;
    static chan_server v[CHAN_SLOTS];
    int s;
    if (f == INVALID_HANDLE_VALUE || !(c = chan_map(f))) { say("A: chan.dat: error %lu", GetLastError()); return 1; }
    say("A: chan.dat mapped at %p, %u bytes", (void *)c, (unsigned)sizeof(chan_t));
    if (!chan_locker_init(&alive, dir) || !chan_take(&alive, CHAN_ALIVE_A, 0)) { say("A: alive lock: error %lu", GetLastError()); return 1; }
    for (s = 0; s < CHAN_SLOTS; s++) {
        v[s].c = c; v[s].s = s; v[s].work = chan_echo_work;
        if (!chan_locker_init(&v[s].l, dir) || !chan_take(&v[s].l, CHAN_R(s, 0), 0)) { say("A: slot %d lock: error %lu", s, GetLastError()); return 1; }
    }

    /* named objects, with a DACL that lets every app container in (and so B) */
    {
        SECURITY_ATTRIBUTES sa;
        wchar_t path[512];
        HANDLE ev, pipe;
        if (!chan_open_sd(&sa)) say("A: no security descriptor: error %lu", GetLastError());
        ev = CreateEventExW(&sa, L"MeglerIpcProbeEvent", 0, EVENT_ALL_ACCESS);
        say("A: event MeglerIpcProbeEvent %s (error %lu)", ev ? "made" : "not made", ev ? 0 : GetLastError());
        chan_objects_path(path, 512);
        say("A: its named objects' folder: %ls", path[0] ? path : L"(none)");
        pipe = chan_make_pipe(L"\\\\.\\pipe\\LOCAL\\MeglerIpcProbe", &sa);
        say("A: pipe \\\\.\\pipe\\LOCAL\\MeglerIpcProbe %s (error %lu)", pipe != INVALID_HANDLE_VALUE ? "made" : "not made",
            pipe != INVALID_HANDLE_VALUE ? 0 : GetLastError());
        if (pipe != INVALID_HANDLE_VALUE) {
            static OVERLAPPED o;
            o.hEvent = CreateEventExW(NULL, NULL, CREATE_EVENT_MANUAL_RESET, EVENT_ALL_ACCESS);
            ConnectNamedPipe(pipe, &o);
        }
    }

    /* TCP on loopback */
    {
        WSADATA w;
        SOCKET ls;
        struct sockaddr_in a = {0};
        int alen = sizeof(a);
        WSAStartup(MAKEWORD(2, 2), &w);
        ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (ls != INVALID_SOCKET && !bind(ls, (struct sockaddr *)&a, sizeof(a)) && !listen(ls, 4) &&
            !getsockname(ls, (struct sockaddr *)&a, &alen)) {
            c->a_port = ntohs(a.sin_port);
            say("A: listening on 127.0.0.1:%d", c->a_port);
        } else {
            c->a_port = -1;
            say("A: cannot listen on loopback: %d", WSAGetLastError());
        }
    }

    for (s = 0; s < CHAN_SLOTS; s++) CreateThread(NULL, 64 * 1024, serve_thread, &v[s], STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    InterlockedExchange(&c->a_ready, 1);
    say("A: ready");
    Sleep(INFINITE);   /* the parent ends it */
    return 0;
}

/* ---- B: the side that calls (the app's process) */

static int cmp_d(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static void bench(chan_caller *cl, LONG n, int rounds)
{
    static unsigned char buf[CHAN_DATA];
    static double t[20000];
    LONG got = 0, i;
    int r, bad = 0;
    double sum = 0;
    for (i = 0; i < n; i++) buf[i] = (unsigned char)i;
    for (r = 0; r < rounds; r++) {
        LONGLONG t0 = now();
        if (!chan_call(cl, buf, n, &got) || got != n || cl->c->slot[cl->s].rep[n - 1] != (unsigned char)(buf[n - 1] + 1)) bad++;
        t[r] = us_since(t0);
        sum += t[r];
    }
    qsort(t, rounds, sizeof(double), cmp_d);
    say("B: %d calls of %ld bytes each way on slot %d: median %.1f us, mean %.1f, p90 %.1f, p99 %.1f, max %.1f; %d wrong",
        rounds, (long)n, cl->s, t[rounds / 2], sum / rounds, t[rounds * 9 / 10], t[rounds * 99 / 100], t[rounds - 1], bad);
}

typedef struct {
    chan_caller *cl;
    int rounds;
    double secs;
} par_t;

static DWORD WINAPI par_thread(void *p)
{
    par_t *q = (par_t *)p;
    unsigned char b[64] = {1};
    LONG got;
    LONGLONG t0 = now();
    int r;
    for (r = 0; r < q->rounds; r++) chan_call(q->cl, b, sizeof(b), &got);
    q->secs = us_since(t0) / 1e6;
    return 0;
}

static int run_b(const wchar_t *dir, const wchar_t *sid_a)
{
    HANDLE f = chan_open(dir, FALSE);
    chan_t *c;
    chan_locker alive, watch;
    static chan_caller cl[CHAN_SLOTS];
    int s, waited = 0;
    if (f == INVALID_HANDLE_VALUE || !(c = chan_map(f))) { say("B: chan.dat: error %lu", GetLastError()); return 1; }
    while (!c->a_ready && waited < 10000) { Sleep(10); waited += 10; }
    if (!c->a_ready) { say("B: A never said it was ready"); return 1; }
    say("B: A ready after %d ms", waited);
    chan_locker_init(&alive, dir);
    chan_take(&alive, CHAN_ALIVE_B, 0);
    for (s = 0; s < CHAN_SLOTS; s++) {
        cl[s].c = c; cl[s].s = s; cl[s].k = 0;
        if (!chan_locker_init(&cl[s].l, dir) || !chan_take(&cl[s].l, CHAN_Q(s, 0), 1000)) { say("B: slot %d lock: error %lu", s, GetLastError()); return 1; }
    }
    InterlockedExchange(&c->b_ready, 1);

    /* A's named objects */
    {
        wchar_t name[512];
        HANDLE h;
        LONG st;
        DWORD session = chan_session();
        swprintf(name, 512, L"\\Sessions\\%lu\\AppContainerNamedObjects\\%s\\MeglerIpcProbeEvent", session, sid_a);
        st = chan_open_event(name, &h);
        say("B: A's event %ls: status 0x%08lx%s", name, (unsigned long)st, st == 0 ? " (opened)" : "");
        swprintf(name, 512, L"\\\\.\\pipe\\Sessions\\%lu\\AppContainerNamedObjects\\%s\\MeglerIpcProbe", session, sid_a);
        h = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        say("B: A's pipe %ls: %s (error %lu)", name, h != INVALID_HANDLE_VALUE ? "opened" : "not opened",
            h != INVALID_HANDLE_VALUE ? 0 : GetLastError());
    }

    /* TCP to A on loopback, three seconds at most */
    if (c->a_port > 0) {
        WSADATA w;
        SOCKET s2;
        struct sockaddr_in a = {0};
        u_long nb = 1;
        fd_set wr, ex;
        struct timeval tv = {3, 0};
        int r;
        LONGLONG t0 = now();
        WSAStartup(MAKEWORD(2, 2), &w);
        s2 = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        ioctlsocket(s2, FIONBIO, &nb);
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        a.sin_port = htons((u_short)c->a_port);
        connect(s2, (struct sockaddr *)&a, sizeof(a));
        FD_ZERO(&wr); FD_ZERO(&ex); FD_SET(s2, &wr); FD_SET(s2, &ex);
        r = select(0, NULL, &wr, &ex, &tv);
        if (r > 0 && FD_ISSET(s2, &wr)) say("B: TCP to A on 127.0.0.1:%ld connected in %.0f us", (long)c->a_port, us_since(t0));
        else {
            int err = 0, el = sizeof(err);
            getsockopt(s2, SOL_SOCKET, SO_ERROR, (char *)&err, &el);
            say("B: TCP to A on 127.0.0.1:%ld not connected (%s, error %d, %.0f ms)", (long)c->a_port, r == 0 ? "no answer in 3 s" : "refused",
                err, us_since(t0) / 1000);
        }
        closesocket(s2);
    }

    /* calls */
    {
        static const LONG sizes[] = { 64, 4096, 60 * 1024 };
        for (s = 0; s < 3; s++) bench(&cl[0], sizes[s], s == 2 ? 2000 : 10000);
    }
    /* four threads at once, a slot each */
    {
        par_t q[CHAN_SLOTS];
        HANDLE h[CHAN_SLOTS];
        double most = 0;
        for (s = 0; s < CHAN_SLOTS; s++) { q[s].cl = &cl[s]; q[s].rounds = 5000; h[s] = CreateThread(NULL, 0, par_thread, &q[s], 0, NULL); }
        WaitForMultipleObjects(CHAN_SLOTS, h, TRUE, INFINITE);
        for (s = 0; s < CHAN_SLOTS; s++) if (q[s].secs > most) most = q[s].secs;
        say("B: %d threads, 5000 calls of 64 bytes each at once: %.0f calls a second in all", CHAN_SLOTS, CHAN_SLOTS * 5000 / most);
    }

    /* A's end: B waits on its alive byte, the parent ends A */
    chan_locker_init(&watch, dir);
    InterlockedExchange(&c->b_watching, 1);
    if (chan_take(&watch, CHAN_ALIVE_A, 30000)) {
        c->seen_qpc = now();
        c->seen_how = 1;
        say("B: A's alive byte granted: A has ended");
        {
            unsigned char b[8] = {0};
            LONG got;
            LONGLONG t0 = now();
            BOOL ok = chan_call(&cl[0], b, 8, &got);
            say("B: a call after A's end %s in %.0f us", ok ? "answered (!)" : "failed", us_since(t0));
        }
    } else say("B: A's alive byte not granted in 30 s");
    InterlockedExchange(&c->b_done, 1);
    return 0;
}

/* ---- the parent: two containers and the folder they share */

static PSID container(const wchar_t *name)
{
    PSID sid = NULL;
    HRESULT hr = CreateAppContainerProfile(name, name, L"Megler IPC probe", NULL, 0, &sid);
    if (hr == HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS)) hr = DeriveAppContainerSidFromAppContainerName(name, &sid);
    if (FAILED(hr)) { say("parent: container %ls: 0x%08lx", name, (unsigned long)hr); return NULL; }
    return sid;
}

static BOOL grant(const wchar_t *path, PSID sid)
{
    PACL old = NULL, acl = NULL;
    PSECURITY_DESCRIPTOR sd = NULL;
    EXPLICIT_ACCESSW ea = {0};
    DWORD r = GetNamedSecurityInfoW(path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, &old, NULL, &sd);
    if (r) return FALSE;
    ea.grfAccessPermissions = GENERIC_ALL;
    ea.grfAccessMode = GRANT_ACCESS;
    ea.grfInheritance = SUB_CONTAINERS_AND_OBJECTS_INHERIT;
    ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
    ea.Trustee.TrusteeType = TRUSTEE_IS_WELL_KNOWN_GROUP;
    ea.Trustee.ptstrName = (LPWSTR)sid;
    if (SetEntriesInAclW(1, &ea, old, &acl)) return FALSE;
    r = SetNamedSecurityInfoW((LPWSTR)path, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION, NULL, NULL, acl, NULL);
    LocalFree(acl);
    LocalFree(sd);
    return r == 0;
}

static HANDLE start(const wchar_t *exe, const wchar_t *args, PSID sid)
{
    SECURITY_CAPABILITIES caps = {0};
    SID_AND_ATTRIBUTES cap[2];
    PSID net1 = NULL, net2 = NULL;
    STARTUPINFOEXW si = {0};
    PROCESS_INFORMATION pi = {0};
    SIZE_T size = 0;
    wchar_t cmd[2048];
    /* internetClientServer, privateNetworkClientServer: what Megler's packages declare for the network */
    ConvertStringSidToSidW(L"S-1-15-3-2", &net1);
    ConvertStringSidToSidW(L"S-1-15-3-3", &net2);
    cap[0].Sid = net1; cap[0].Attributes = SE_GROUP_ENABLED;
    cap[1].Sid = net2; cap[1].Attributes = SE_GROUP_ENABLED;
    caps.AppContainerSid = sid;
    caps.Capabilities = cap;
    caps.CapabilityCount = 2;
    InitializeProcThreadAttributeList(NULL, 1, 0, &size);
    si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)HeapAlloc(GetProcessHeap(), 0, size);
    InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size);
    UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &caps, sizeof(caps), NULL, NULL);
    si.StartupInfo.cb = sizeof(si);
    swprintf(cmd, 2048, L"\"%s\" %s", exe, args);
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, NULL, NULL,
                        &si.StartupInfo, &pi)) {
        say("parent: cannot start %ls: %lu", args, GetLastError());
        return NULL;
    }
    CloseHandle(pi.hThread);
    return pi.hProcess;
}

static void print_file(const wchar_t *dir, const wchar_t *name)
{
    wchar_t path[MAX_PATH];
    FILE *f;
    char line[1024];
    swprintf(path, MAX_PATH, L"%s\\%s", dir, name);
    f = _wfopen(path, L"r");
    if (!f) { say("(no %ls)", name); return; }
    while (fgets(line, sizeof(line), f)) fputs(line, stdout);
    fclose(f);
}

static int run_parent(const wchar_t *dir)
{
    PSID a = container(L"Megler.IpcProbe.A"), b = container(L"Megler.IpcProbe.B");
    wchar_t *sa = NULL, *sb = NULL, exe[MAX_PATH], args[1024];
    HANDLE pa, pb, f;
    chan_t *c;
    int waited = 0;
    if (!a || !b) return 1;
    ConvertSidToStringSidW(a, &sa);
    ConvertSidToStringSidW(b, &sb);
    say("parent: A is %ls, B is %ls", sa, sb);
    if (!grant(dir, a) || !grant(dir, b)) { say("parent: cannot open %ls to the containers", dir); return 1; }
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    {
        wchar_t path[MAX_PATH];
        swprintf(path, MAX_PATH, L"%s\\chan.dat", dir);
        DeleteFileW(path);
    }
    f = chan_open(dir, FALSE);
    if (f == INVALID_HANDLE_VALUE || !(c = chan_map(f))) { say("parent: chan.dat: %lu", GetLastError()); return 1; }
    swprintf(args, 1024, L"child A \"%s\" %s", dir, sb);
    pa = start(exe, args, a);
    swprintf(args, 1024, L"child B \"%s\" %s", dir, sa);
    pb = start(exe, args, b);
    if (!pa || !pb) return 1;
    while (!c->b_watching && waited < 120000) {
        if (WaitForSingleObject(pb, 0) == WAIT_OBJECT_0) break;
        Sleep(5);
        waited += 5;
    }
    if (c->b_watching) {
        Sleep(200);   /* B's wait begun */
        c->kill_qpc = now();
        TerminateProcess(pa, 9);
        WaitForSingleObject(pb, 35000);
        if (c->seen_how == 1)
            say("parent: B saw A's end %.0f us after A was ended", (double)(c->seen_qpc - c->kill_qpc) * 1e6 / (double)g_freq.QuadPart);
    } else {
        TerminateProcess(pa, 9);
        say("parent: B never got to the end test");
    }
    TerminateProcess(pb, 9);
    say("---- A");
    print_file(dir, L"log-A.txt");
    say("---- B");
    print_file(dir, L"log-B.txt");
    DeleteAppContainerProfile(L"Megler.IpcProbe.A");
    DeleteAppContainerProfile(L"Megler.IpcProbe.B");
    return 0;
}

int wmain(int argc, wchar_t **argv)
{
    QueryPerformanceFrequency(&g_freq);
    if (argc >= 3 && !wcscmp(argv[1], L"parent")) return run_parent(argv[2]);
    if (argc >= 5 && !wcscmp(argv[1], L"child")) {
        wchar_t path[MAX_PATH];
        swprintf(path, MAX_PATH, L"%s\\log-%s.txt", argv[3], argv[2]);
        g_log = _wfopen(path, L"w");
        if (!wcscmp(argv[2], L"A")) return run_a(argv[3]);
        return run_b(argv[3], argv[4]);
    }
    fprintf(stderr, "usage: ipcprobe parent <folder>\n");
    return 2;
}
