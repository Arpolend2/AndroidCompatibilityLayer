// The phone's probe of a channel between two of Megler's packages (tools/build-ipc-probe.sh, tools/ipc-probe-phone.py):
// what Google Play services in a process of their own would talk to an app's process over. Built twice, as MeglerIpcA and
// MeglerIpcB; the user (or the script) starts B, which starts A out of sight through A's app service, as Megler starts the
// Play Store's package for an app's licence check (app/Megler/player/PlayService.h), and measures:
//
//  - the app service: the connection's opening (A's process started with no window), and its messages' round trips
//    (ValueSets of a number, of 4 KB and of 60 KB);
//  - the channel of chan.h in the publisher cache folder ("shared\ipcprobe"): a file both map, byte-range locks as the
//    signals; round trips of 64 bytes, 4 KB and 60 KB, and four threads at once -- A out of sight, B in front, as the
//    services' process and an app would be;
//  - A's named event and named pipe (a DACL that lets every app container in) opened by B by their full names, and TCP on
//    the loopback address from B to A;
//  - how fast A computes out of sight against B in front (the same loop in each);
//  - A's end: B waits on A's alive byte, and asks A to end itself.
//
// Each says what it found in LocalState\probe.log and in shared\ipcprobe\log-<letter>.txt; B shows "done" when it is.
//
// A code-only C++/WinRT XAML app, as Megler's own shell is (app/Megler/App.cpp): an Application with OnLaunched and
// OnBackgroundActivated (the single-process model's app service: no entry point in the manifest).
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.AppService.h>
#include <winrt/Windows.ApplicationModel.Background.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "chan.h"

using namespace winrt;
using namespace Windows::ApplicationModel;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::ApplicationModel::AppService;
using namespace Windows::ApplicationModel::Background;
using namespace Windows::Foundation;
using namespace Windows::Foundation::Collections;
using namespace Windows::Storage;
using namespace Windows::UI::Xaml;

namespace {

FILE *g_log, *g_shared_log;
std::mutex g_log_lock;
wchar_t g_me = L'?';
std::wstring g_dir;   // shared\ipcprobe
LARGE_INTEGER g_freq;

void say(const char *fmt, ...)
{
    char text[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(text, sizeof(text), fmt, a);
    va_end(a);
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::lock_guard<std::mutex> lock(g_log_lock);
    for (FILE *f : { g_log, g_shared_log }) {
        if (!f) continue;
        fprintf(f, "%02u:%02u:%02u.%03u %c: %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, (char)g_me, text);
        fflush(f);
    }
}

LONGLONG now()
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

double us_since(LONGLONG t0) { return double(now() - t0) * 1e6 / double(g_freq.QuadPart); }

std::string narrow(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(n > 0 ? n - 1 : 0, '\0');
    if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

void say_memory(const char *when)
{
    try {
        say("%s: memory limit %llu MB, in use %llu MB", when, Windows::System::MemoryManager::AppMemoryUsageLimit() >> 20,
            Windows::System::MemoryManager::AppMemoryUsage() >> 20);
    } catch (hresult_error const &e) {
        say("%s: memory: 0x%08x", when, (unsigned)e.code());
    }
}

bool open_shared()
{
    if (!g_dir.empty()) return true;
    try {
        std::wstring base = ApplicationData::Current().GetPublisherCacheFolder(L"shared").Path().c_str();
        g_dir = base + L"\\ipcprobe";
        CreateDirectoryW(g_dir.c_str(), nullptr);
        std::wstring log = g_dir + L"\\log-" + g_me + L".txt";
        g_shared_log = _wfopen(log.c_str(), L"w");
        return true;
    } catch (hresult_error const &e) {
        say("publisher cache folder: 0x%08x", (unsigned)e.code());
        return false;
    }
}

/// A fixed amount of arithmetic, timed: how fast this process computes where it is (in front, or out of sight).
double spin_ms()
{
    LONGLONG t0 = now();
    volatile unsigned x = 2463534242u;
    for (int i = 0; i < 30000000; i++) {
        unsigned y = x;
        y ^= y << 13; y ^= y >> 17; y ^= y << 5;
        x = y;
    }
    return us_since(t0) / 1000.0;
}

// ---- A: started out of sight by B's connection (the services' process)

struct ServerA {
    HANDLE file = INVALID_HANDLE_VALUE;
    chan_t *c = nullptr;
    chan_locker alive{};
    chan_server v[CHAN_SLOTS]{};
    HANDLE event = nullptr, pipe = INVALID_HANDLE_VALUE;
    OVERLAPPED pipe_o{};
    int port = -1;
    bool started = false;
};
ServerA g_a;
BackgroundTaskDeferral g_deferral{nullptr};
AppServiceConnection g_incoming{nullptr};

std::wstring objects_sid()
{
    wchar_t path[512];
    chan_objects_path(path, 512);
    const wchar_t *slash = wcsrchr(path, L'\\');
    return slash ? slash + 1 : path;
}

std::string serve()
{
    ServerA &a = g_a;
    if (a.started) return "already";
    if (!open_shared()) return "no shared folder";
    std::wstring chan = g_dir + L"\\chan.dat";
    DeleteFileW(chan.c_str());
    a.file = chan_open(g_dir.c_str(), FALSE);
    if (a.file == INVALID_HANDLE_VALUE || !(a.c = chan_map(a.file))) return "chan.dat: error " + std::to_string(GetLastError());
    if (!chan_locker_init(&a.alive, g_dir.c_str()) || !chan_take(&a.alive, CHAN_ALIVE_A, 0)) return "alive lock: error " + std::to_string(GetLastError());
    for (int s = 0; s < CHAN_SLOTS; s++) {
        a.v[s].c = a.c;
        a.v[s].s = s;
        a.v[s].work = chan_echo_work;
        if (!chan_locker_init(&a.v[s].l, g_dir.c_str()) || !chan_take(&a.v[s].l, CHAN_R(s, 0), 0))
            return "slot lock: error " + std::to_string(GetLastError());
    }
    SECURITY_ATTRIBUTES sa{};
    bool sd = chan_open_sd(&sa) != 0;
    say("serve: a DACL for every app container: %s", sd ? "made" : ("not made, error " + std::to_string(GetLastError())).c_str());
    a.event = CreateEventExW(sd ? &sa : nullptr, L"MeglerIpcProbeEvent", 0, EVENT_ALL_ACCESS);
    say("serve: event MeglerIpcProbeEvent %s (error %lu)", a.event ? "made" : "not made", a.event ? 0 : GetLastError());
    a.pipe = chan_make_pipe(L"\\\\.\\pipe\\LOCAL\\MeglerIpcProbe", sd ? &sa : nullptr);
    say("serve: pipe \\\\.\\pipe\\LOCAL\\MeglerIpcProbe %s (error %lu)", a.pipe != INVALID_HANDLE_VALUE ? "made" : "not made",
        a.pipe != INVALID_HANDLE_VALUE ? 0 : GetLastError());
    if (a.pipe != INVALID_HANDLE_VALUE) {
        a.pipe_o.hEvent = CreateEventExW(nullptr, nullptr, CREATE_EVENT_MANUAL_RESET, EVENT_ALL_ACCESS);
        ConnectNamedPipe(a.pipe, &a.pipe_o);
    }
    WSADATA w;
    WSAStartup(MAKEWORD(2, 2), &w);
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    int alen = sizeof(addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (ls != INVALID_SOCKET && !bind(ls, (sockaddr *)&addr, sizeof(addr)) && !listen(ls, 4) && !getsockname(ls, (sockaddr *)&addr, &alen)) {
        a.port = ntohs(addr.sin_port);
        say("serve: listening on 127.0.0.1:%d", a.port);
        std::thread([ls] {
            SOCKET s = accept(ls, nullptr, nullptr);
            say("serve: TCP: %s", s != INVALID_SOCKET ? "a connection accepted" : "accept failed");
        }).detach();
    } else say("serve: cannot listen on loopback: %d", WSAGetLastError());
    a.c->a_port = a.port;
    for (int s = 0; s < CHAN_SLOTS; s++)
        std::thread([s] {
            DWORD r = chan_serve(&g_a.v[s]);
            say("serve: slot %d: %s", s, r ? "a wait failed" : "woken with no call: B has ended");
        }).detach();
    InterlockedExchange(&a.c->a_ready, 1);
    a.started = true;
    return "";
}

void requested(AppServiceConnection const &, AppServiceRequestReceivedEventArgs const &args)
{
    auto deferral = args.GetDeferral();
    ValueSet in = args.Request().Message(), out;
    std::wstring op = in.HasKey(L"op") ? unbox_value_or<hstring>(in.Lookup(L"op"), L"").c_str() : L"";
    if (op == L"ping") {
        out.Insert(L"n", in.HasKey(L"n") ? in.Lookup(L"n") : box_value(0));
        if (in.HasKey(L"data")) out.Insert(L"data", in.Lookup(L"data"));
    } else if (op == L"hello") {
        say("hello from B");
        say_memory("A, out of sight");
        out.Insert(L"pid", box_value((int32_t)GetCurrentProcessId()));
        out.Insert(L"sid", box_value(hstring(objects_sid())));
        try {
            out.Insert(L"limit", box_value((int64_t)(Windows::System::MemoryManager::AppMemoryUsageLimit() >> 20)));
        } catch (...) {}
        out.Insert(L"session", box_value((int32_t)chan_session()));
    } else if (op == L"serve") {
        std::string why = serve();
        say("serve: %s", why.empty() ? "ready" : why.c_str());
        out.Insert(L"ok", box_value(why.empty() || why == "already"));
        out.Insert(L"port", box_value((int32_t)g_a.port));
    } else if (op == L"spin") {
        double ms = spin_ms();
        say("spin out of sight: %.0f ms", ms);
        out.Insert(L"ms", box_value(ms));
    } else if (op == L"memory") {
        say_memory("A, out of sight, later");
    } else if (op == L"exit") {
        say("asked to end: ending in 200 ms");
        std::thread([] {
            Sleep(200);
            TerminateProcess(GetCurrentProcess(), 3);
        }).detach();
    }
    args.Request().SendResponseAsync(out).get();
    deferral.Complete();
}

void background(IBackgroundTaskInstance const &task)
{
    auto details = task.TriggerDetails().try_as<AppServiceTriggerDetails>();
    if (!details) {
        say("a background task of no kind known here");
        return;
    }
    open_shared();
    say("=== started out of sight for %s, process %lu ===", narrow(details.CallerPackageFamilyName().c_str()).c_str(), GetCurrentProcessId());
    say_memory("A, at its activation");
    g_deferral = task.GetDeferral();
    task.Canceled([](IBackgroundTaskInstance const &, BackgroundTaskCancellationReason why) {
        say("the task was canceled, reason %d", int(why));
        if (g_deferral) g_deferral.Complete();
    });
    g_incoming = details.AppServiceConnection();
    g_incoming.RequestReceived(requested);
    g_incoming.ServiceClosed([](AppServiceConnection const &, AppServiceClosedEventArgs const &e) {
        say("the connection was closed, status %d", int(e.Status()));
    });
}

// ---- B: in front, the user's (the app's process)

int cmp_d(const void *x, const void *y)
{
    double a = *(const double *)x, b = *(const double *)y;
    return a < b ? -1 : a > b;
}

void report(const char *what, std::vector<double> &t, int bad)
{
    std::sort(t.begin(), t.end());
    double sum = 0;
    for (double v : t) sum += v;
    size_t n = t.size();
    say("%s: %zu, median %.1f us, mean %.1f, p90 %.1f, p99 %.1f, max %.1f; %d failed", what, n, t[n / 2], sum / n, t[n * 9 / 10],
        t[n * 99 / 100], t[n - 1], bad);
}

void lock_bench(chan_caller *cl, LONG n, int rounds)
{
    static unsigned char buf[CHAN_DATA];
    std::vector<double> t;
    LONG got = 0;
    int bad = 0;
    for (LONG i = 0; i < n; i++) buf[i] = (unsigned char)i;
    for (int r = 0; r < rounds; r++) {
        LONGLONG t0 = now();
        if (!chan_call(cl, buf, n, &got) || got != n || cl->c->slot[cl->s].rep[n - 1] != (unsigned char)(buf[n - 1] + 1)) bad++;
        t.push_back(us_since(t0));
    }
    char what[96];
    snprintf(what, sizeof(what), "locks: calls of %ld bytes each way", (long)n);
    report(what, t, bad);
}

void probe_b(std::function<void(std::string)> show)
{
    say("=== B, process %lu ===", GetCurrentProcessId());
    say_memory("B, in front");
    if (!open_shared()) return show("no shared folder");
    std::wstring family = Package::Current().Id().FamilyName().c_str();
    size_t at = family.find(L"MeglerIpcB");
    if (at == std::wstring::npos) return show("not MeglerIpcB");
    family.replace(at, 10, L"MeglerIpcA");

    // the app service
    AppServiceConnection c;
    c.AppServiceName(L"megler.ipcprobe");
    c.PackageFamilyName(family);
    std::atomic<LONGLONG> closed_at{0};
    c.ServiceClosed([&](AppServiceConnection const &, AppServiceClosedEventArgs const &e) {
        closed_at = now();
        say("the connection was closed by A's side, status %d", int(e.Status()));
    });
    LONGLONG t0 = now();
    AppServiceConnectionStatus st = c.OpenAsync().get();
    say("app service: OpenAsync %d in %.0f ms", int(st), us_since(t0) / 1000);
    if (st != AppServiceConnectionStatus::Success) return show("no connection");
    auto send = [&](ValueSet const &m) {
        AppServiceResponse r = c.SendMessageAsync(m).get();
        return r.Status() == AppServiceResponseStatus::Success ? r.Message() : ValueSet{nullptr};
    };
    ValueSet hello;
    hello.Insert(L"op", box_value(L"hello"));
    t0 = now();
    ValueSet h = send(hello);
    say("app service: first answer in %.0f ms", us_since(t0) / 1000);
    if (!h) return show("no answer");
    std::wstring sid = unbox_value_or<hstring>(h.Lookup(L"sid"), L"").c_str();
    say("A: process %d, out of sight with a memory limit of %lld MB, named objects of %s", unbox_value_or<int32_t>(h.Lookup(L"pid"), 0),
        h.HasKey(L"limit") ? unbox_value_or<int64_t>(h.Lookup(L"limit"), -1) : -1LL, narrow(sid.c_str()).c_str());
    for (int size : { 0, 4096, 60 * 1024 }) {
        std::vector<double> t;
        std::vector<uint8_t> data(size, 7);
        int bad = 0, rounds = size == 0 ? 300 : size == 4096 ? 100 : 30;
        for (int i = 0; i < rounds; i++) {
            ValueSet m;
            m.Insert(L"op", box_value(L"ping"));
            m.Insert(L"n", box_value(i));
            if (size) m.Insert(L"data", PropertyValue::CreateUInt8Array(data));
            LONGLONG s0 = now();
            ValueSet r = send(m);
            t.push_back(us_since(s0));
            if (!r || unbox_value_or<int32_t>(r.Lookup(L"n"), -1) != i) bad++;
        }
        char what[96];
        snprintf(what, sizeof(what), "app service: messages of %d bytes each way", size);
        report(what, t, bad);
    }

    // the channel
    ValueSet sv;
    sv.Insert(L"op", box_value(L"serve"));
    ValueSet sr = send(sv);
    if (!sr || !unbox_value_or<bool>(sr.Lookup(L"ok"), false)) return show("A could not serve");
    HANDLE f = chan_open(g_dir.c_str(), FALSE);
    chan_t *ch = f != INVALID_HANDLE_VALUE ? chan_map(f) : nullptr;
    if (!ch) return show("chan.dat");
    static chan_locker alive, watch;
    static chan_caller cl[CHAN_SLOTS];
    chan_locker_init(&alive, g_dir.c_str());
    chan_take(&alive, CHAN_ALIVE_B, 0);
    for (int s = 0; s < CHAN_SLOTS; s++) {
        cl[s].c = ch;
        cl[s].s = s;
        cl[s].k = 0;
        if (!chan_locker_init(&cl[s].l, g_dir.c_str()) || !chan_take(&cl[s].l, CHAN_Q(s, 0), 1000)) return show("slot locks");
    }
    InterlockedExchange(&ch->b_ready, 1);
    lock_bench(&cl[0], 64, 3000);
    lock_bench(&cl[0], 4096, 1000);
    lock_bench(&cl[0], 60 * 1024, 300);
    {
        std::vector<std::thread> th;
        std::vector<double> secs(CHAN_SLOTS);
        LONGLONG p0 = now();
        for (int s = 0; s < CHAN_SLOTS; s++)
            th.emplace_back([s, &secs, p0] {
                unsigned char b[64] = {1};
                LONG got;
                for (int r = 0; r < 1000; r++) chan_call(&cl[s], b, sizeof(b), &got);
                secs[s] = us_since(p0) / 1e6;
            });
        for (auto &t : th) t.join();
        say("locks: %d threads, 1000 calls of 64 bytes each at once: %.0f calls a second in all", CHAN_SLOTS,
            CHAN_SLOTS * 1000 / *std::max_element(secs.begin(), secs.end()));
    }

    // named objects and loopback
    {
        DWORD session = (DWORD)unbox_value_or<int32_t>(h.Lookup(L"session"), (int32_t)chan_session());
        wchar_t name[600];
        HANDLE e;
        swprintf(name, 600, L"\\Sessions\\%lu\\AppContainerNamedObjects\\%s\\MeglerIpcProbeEvent", session, sid.c_str());
        LONG nt = chan_open_event(name, &e);
        say("A's event %s: status 0x%08lx%s", narrow(name).c_str(), (unsigned long)nt, nt == 0 ? " (opened)" : "");
        swprintf(name, 600, L"\\\\.\\pipe\\Sessions\\%lu\\AppContainerNamedObjects\\%s\\MeglerIpcProbe", session, sid.c_str());
        CREATEFILE2_EXTENDED_PARAMETERS p{};
        p.dwSize = sizeof(p);
        HANDLE pipe = CreateFile2(name, GENERIC_READ | GENERIC_WRITE, 0, OPEN_EXISTING, &p);
        say("A's pipe %s: %s (error %lu)", narrow(name).c_str(), pipe != INVALID_HANDLE_VALUE ? "opened" : "not opened",
            pipe != INVALID_HANDLE_VALUE ? 0 : GetLastError());
        int port = unbox_value_or<int32_t>(sr.Lookup(L"port"), -1);
        if (port > 0) {
            WSADATA w;
            WSAStartup(MAKEWORD(2, 2), &w);
            SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            u_long nb = 1;
            ioctlsocket(s, FIONBIO, &nb);
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            a.sin_port = htons((u_short)port);
            LONGLONG c0 = now();
            connect(s, (sockaddr *)&a, sizeof(a));
            fd_set wr, ex;
            FD_ZERO(&wr);
            FD_ZERO(&ex);
            FD_SET(s, &wr);
            FD_SET(s, &ex);
            timeval tv{3, 0};
            int r = select(0, nullptr, &wr, &ex, &tv);
            int err = 0, el = sizeof(err);
            getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&err, &el);
            say("TCP to A on 127.0.0.1:%d: %s (select %d, error %d, %.0f ms)", port, r > 0 && FD_ISSET(s, &wr) && !err ? "connected" : "not connected",
                r, err, us_since(c0) / 1000);
            closesocket(s);
        }
    }

    // computing in front and out of sight
    {
        ValueSet m;
        m.Insert(L"op", box_value(L"spin"));
        ValueSet r = send(m);
        double here = spin_ms();
        say("the same arithmetic: %.0f ms in front (B), %.0f ms out of sight (A)", here, r ? unbox_value_or<double>(r.Lookup(L"ms"), -1) : -1.0);
        ValueSet mem;
        mem.Insert(L"op", box_value(L"memory"));
        send(mem);
    }

    // A's end
    chan_locker_init(&watch, g_dir.c_str());
    std::atomic<LONGLONG> granted{0};
    std::thread waiter([&] {
        if (chan_take(&watch, CHAN_ALIVE_A, 30000)) granted = now();
    });
    Sleep(100);
    ValueSet ex;
    ex.Insert(L"op", box_value(L"exit"));
    send(ex);
    LONGLONG asked = now();
    waiter.join();
    if (granted) say("A's end: its alive byte granted %.0f ms after its answer to \"exit\" (it ends itself 200 ms after answering)",
                     double(granted - asked) * 1000 / double(g_freq.QuadPart));
    else say("A's end: its alive byte not granted in 30 s");
    Sleep(2000);
    if (closed_at) say("A's end: the app service's ServiceClosed came %.0f ms after the answer", double(closed_at - asked) * 1000 / double(g_freq.QuadPart));
    else say("A's end: no ServiceClosed in 2 s");
    unsigned char b[8] = {0};
    LONG got;
    LONGLONG c1 = now();
    BOOL ok = chan_call(&cl[0], b, 8, &got);
    say("a call after A's end %s in %.0f us", ok ? "answered (!)" : "failed", us_since(c1));
    say("done");
    show("done");
}

struct App : ApplicationT<App, Markup::IXamlMetadataProvider> {
    Controls::TextBlock text_{nullptr};

    void OnLaunched(LaunchActivatedEventArgs const &)
    {
        text_ = Controls::TextBlock();
        text_.Text(g_me == L'B' ? L"IPC probe B: working..." : L"IPC probe A: start B instead");
        text_.Margin(ThicknessHelper::FromUniformLength(24));
        Window::Current().Content(text_);
        Window::Current().Activate();
        if (g_me != L'B') return;
        auto dispatcher = Window::Current().Dispatcher();
        Controls::TextBlock text = text_;
        std::thread([dispatcher, text] {
            init_apartment();
            try {
                probe_b([dispatcher, text](std::string what) {
                    dispatcher.RunAsync(Windows::UI::Core::CoreDispatcherPriority::Normal, [text, what] {
                        text.Text(L"IPC probe B: " + to_hstring(what));
                    });
                });
            } catch (hresult_error const &e) {
                say("B: 0x%08x %s", (unsigned)e.code(), narrow(e.message().c_str()).c_str());
            }
        }).detach();
    }

    void OnBackgroundActivated(BackgroundActivatedEventArgs const &args) { background(args.TaskInstance()); }

    Markup::IXamlType GetXamlType(Interop::TypeName const &) { return nullptr; }
    Markup::IXamlType GetXamlType(hstring const &) { return nullptr; }
    com_array<Markup::XmlnsDefinition> GetXmlnsDefinitions() { return {}; }
};

} // namespace

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    init_apartment(apartment_type::multi_threaded);
    QueryPerformanceFrequency(&g_freq);
    std::wstring name = Package::Current().Id().Name().c_str();   // MeglerIpcA or MeglerIpcB
    g_me = name.empty() ? L'?' : name.back();
    std::wstring log = std::wstring(ApplicationData::Current().LocalFolder().Path().c_str()) + L"\\probe.log";
    g_log = _wfopen(log.c_str(), L"a");
    Application::Start([](auto &&) { make<App>(); });
    return 0;
}
