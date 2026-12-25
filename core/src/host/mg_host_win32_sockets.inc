/* ---------------------------------------------------------------- sockets
 *
 * Every socket is non-blocking and has an event Winsock sets on each of its
 * network events (WSAEventSelect), which a wait of the thread pool watches.
 * When it fires the events are taken (WSAEnumNetworkEvents, which resets the
 * event), what they say that select() cannot is kept -- how a connection
 * attempt ended, that the other side closed -- and whoever mg_sock_set_notify
 * named is told. What holds at a given moment is select()'s answer with no
 * wait. WSAPoll is not used: on the Windows these phones have (before 10
 * 2004) it never reports a connection attempt that failed.
 *
 * Winsock's events are edges, and some are armed again only by a call that
 * fails: room to send (FD_WRITE) is announced only after a send that found
 * none. So a send that took part of what it was given is asked again with
 * the rest, until it has taken all of it or found no room (mg_sock_send).
 */
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#ifndef TCP_KEEPIDLE
#define TCP_KEEPIDLE 3
#endif
#ifndef TCP_KEEPCNT
#define TCP_KEEPCNT 16
#endif
#ifndef TCP_KEEPINTVL
#define TCP_KEEPINTVL 17
#endif

/*
 * Windows 10 Mobile's network can drop a connection's opening segment to a loopback port nobody listens on (mg_sock_connect
 * bounds the attempt there): every phone's, the 32-bit ARM ones and the ARM64 builds (15254 on the Lumia 950 and 950 XL).
 * An ARM64 Megler asks ntdll which Windows it is on, once: on a PC's it does nothing of the kind, as before.
 */
#if MG_UWP && (defined(_M_ARM) || defined(_M_ARM64))
#define MG_LOOPBACK_BOUND 1
#else
#define MG_LOOPBACK_BOUND 0
#endif

#if MG_LOOPBACK_BOUND
#ifndef DEVICEFAMILYINFOENUM_MOBILE
#define DEVICEFAMILYINFOENUM_MOBILE 0x00000004
#endif
static bool loopback_bounded(void)
{
#if defined(_M_ARM)
    return true;
#else
    static volatile LONG known; /* 0 not asked yet, 1 no, 2 yes */
    LONG k = known;
    if (!k) {
        typedef VOID(WINAPI * device_family_fn)(ULONGLONG *, DWORD *, DWORD *);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        device_family_fn fn = ntdll ? (device_family_fn)(void *)GetProcAddress(ntdll, "RtlGetDeviceFamilyInfoEnum") : NULL;
        ULONGLONG version = 0;
        DWORD family = 0, form = 0;
        if (fn) fn(&version, &family, &form);
        k = family == DEVICEFAMILYINFOENUM_MOBILE ? 2 : 1;
        InterlockedExchange(&known, k);
    }
    return k == 2;
#endif
}
#endif

struct mg_sock {
    SOCKET s;
    WSAEVENT ev;
    PTP_WAIT wait;
    int family, type;
    volatile LONG closing;
    volatile LONG connecting;          /* an attempt is under way: what select() then puts among the exceptions is its failure */
    volatile LONG connect_error;       /* how the last one ended, as FD_CONNECT said, until asked for (a WSA error) */
    volatile LONG failed;              /* an attempt failed: the socket is closed as far as anyone polling it can tell */
    volatile LONG error_pending;       /* ... and its error has not been asked for yet */
    volatile LONG peer_closed;         /* FD_CLOSE: the other side sends no more */
    volatile LONG reset;               /* ... because the connection was reset or aborted */
#if MG_LOOPBACK_BOUND
    volatile LONG loopback_connect;    /* 1: shortened TCP_MAXRT, 2: restored after this attempt */
    DWORD saved_maxrt;
#endif
    int reuseaddr;                     /* kept here, not given to Windows (mg_sock_set) */
    struct mg_ping *ping;              /* a ping socket's own (ping_open): no Windows socket then */
};

static void (*volatile g_sock_notify)(void);
void mg_sock_set_notify(void (*changed)(void)) { g_sock_notify = changed; }

static bool wsa_start(void)
{
    static volatile LONG state;        /* 0 not yet, 1 started, -1 refused */
    if (!state) {
        WSADATA d;
        int e = WSAStartup(MAKEWORD(2, 2), &d);
        if (e) mg_err("host: Winsock did not start (error %d): there are no sockets", e);
        InterlockedExchange(&state, e ? -1 : 1);
    }
    return state == 1;
}

static int net_err(int e)
{
    switch (e) {
    case 0: return MG_NE_OK;
    case WSAEWOULDBLOCK: return MG_NE_AGAIN;
    case WSAEINPROGRESS: return MG_NE_INPROGRESS;
    case WSAEALREADY: return MG_NE_ALREADY;
    case WSAEISCONN: return MG_NE_ISCONN;
    case WSAENOTCONN: return MG_NE_NOTCONN;
    case WSAECONNREFUSED: return MG_NE_CONNREFUSED;
    case WSAECONNRESET: return MG_NE_CONNRESET;
    case WSAECONNABORTED: return MG_NE_CONNABORTED;
    case WSAETIMEDOUT: return MG_NE_TIMEDOUT;
    case WSAENETUNREACH: return MG_NE_NETUNREACH;
    case WSAEHOSTUNREACH: case WSAEHOSTDOWN: return MG_NE_HOSTUNREACH;
    case WSAENETDOWN: return MG_NE_NETDOWN;
    case WSAENETRESET: return MG_NE_NETRESET;
    case WSAEADDRINUSE: return MG_NE_ADDRINUSE;
    case WSAEADDRNOTAVAIL: return MG_NE_ADDRNOTAVAIL;
    case WSAEAFNOSUPPORT: case WSAEPFNOSUPPORT: return MG_NE_AFNOSUPPORT;
    case WSAEPROTONOSUPPORT: case WSAEPROTOTYPE: return MG_NE_PROTONOSUPPORT;
    case WSAESOCKTNOSUPPORT: return MG_NE_SOCKTNOSUPPORT;
    case WSAEOPNOTSUPP: return MG_NE_OPNOTSUPP;
    case WSAENOPROTOOPT: return MG_NE_NOPROTOOPT;
    case WSAEINVAL: return MG_NE_INVAL;
    case WSAEACCES: return MG_NE_ACCES;
    case WSAEMSGSIZE: return MG_NE_MSGSIZE;
    case WSAENOBUFS: case WSA_NOT_ENOUGH_MEMORY: return MG_NE_NOBUFS;
    case WSAEMFILE: return MG_NE_MFILE;
    case WSAESHUTDOWN: return MG_NE_SHUTDOWN;
    case WSAEDESTADDRREQ: return MG_NE_DESTADDRREQ;
    case WSAEFAULT: return MG_NE_FAULT;
    default: return MG_NE_IO;
    }
}

static int addr_to_native(const mg_sockaddr *a, SOCKADDR_STORAGE *ss)
{
    memset(ss, 0, sizeof(*ss));
    if (a->family == MG_AF_INET) {
        SOCKADDR_IN *in = (SOCKADDR_IN *)ss;
        in->sin_family = AF_INET;
        in->sin_port = htons(a->port);
        memcpy(&in->sin_addr, a->addr, 4);
        return (int)sizeof(*in);
    }
    if (a->family == MG_AF_INET6) {
        SOCKADDR_IN6 *in6 = (SOCKADDR_IN6 *)ss;
        in6->sin6_family = AF_INET6;
        in6->sin6_port = htons(a->port);
        in6->sin6_flowinfo = a->flowinfo;
        memcpy(&in6->sin6_addr, a->addr, 16);
        in6->sin6_scope_id = a->scope_id;
        return (int)sizeof(*in6);
    }
    return 0;
}

static void addr_from_native(const struct sockaddr *sa, int len, mg_sockaddr *a)
{
    memset(a, 0, sizeof(*a));
    if (!sa) return;
    if (sa->sa_family == AF_INET && len >= (int)sizeof(SOCKADDR_IN)) {
        const SOCKADDR_IN *in = (const SOCKADDR_IN *)sa;
        a->family = MG_AF_INET;
        a->port = ntohs(in->sin_port);
        memcpy(a->addr, &in->sin_addr, 4);
    } else if (sa->sa_family == AF_INET6 && len >= (int)sizeof(SOCKADDR_IN6)) {
        const SOCKADDR_IN6 *in6 = (const SOCKADDR_IN6 *)sa;
        a->family = MG_AF_INET6;
        a->port = ntohs(in6->sin6_port);
        a->flowinfo = in6->sin6_flowinfo;
        memcpy(a->addr, &in6->sin6_addr, 16);
        a->scope_id = in6->sin6_scope_id;
    }
}

#if MG_LOOPBACK_BOUND
static int loopback_connect_finished(mg_sock *k, int error)
{
    LONG state = InterlockedCompareExchange(&k->loopback_connect, 2, 1);
    if (state == 1) {
        static volatile LONG said;
        if (setsockopt(k->s, IPPROTO_TCP, TCP_MAXRT, (const char *)&k->saved_maxrt, sizeof(k->saved_maxrt)) != 0 &&
            !InterlockedExchange(&said, 1))
            mg_log(MG_LOG_WARN, "network: could not restore the TCP retransmission timeout after loopback connect");
    }
    if (state && error == WSAETIMEDOUT) return WSAECONNREFUSED;
    return error;
}
#endif

/* The thread pool's wait fired: the socket's network events, taken and kept as far as select() cannot say them later, and the news passed on. */
static VOID CALLBACK sock_event(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WAIT wait, TP_WAIT_RESULT result)
{
    mg_sock *k = (mg_sock *)context;
    void (*notify)(void) = g_sock_notify;
    WSANETWORKEVENTS ne;
    (void)instance;
    (void)result;
    if (k->closing) return;
    memset(&ne, 0, sizeof(ne));
    if (WSAEnumNetworkEvents(k->s, k->ev, &ne) == 0) {
        if (ne.lNetworkEvents & FD_CONNECT) {
            int e = ne.iErrorCode[FD_CONNECT_BIT];
#if MG_LOOPBACK_BOUND
            e = loopback_connect_finished(k, e);
#endif
            if (e) {
                InterlockedExchange(&k->connect_error, e);
                InterlockedExchange(&k->error_pending, 1);
                InterlockedExchange(&k->failed, 1);
            }
            InterlockedExchange(&k->connecting, 0);
        }
        if (ne.lNetworkEvents & FD_CLOSE) {
            if (ne.iErrorCode[FD_CLOSE_BIT]) InterlockedExchange(&k->reset, 1);
            InterlockedExchange(&k->peer_closed, 1);
        }
    } else {
        WSAResetEvent(k->ev);
    }
    if (notify) notify();
    if (!k->closing) SetThreadpoolWait(wait, k->ev, NULL);
}

static mg_sock *sock_wrap(SOCKET s, int family, int type, int *err)
{
    mg_sock *k = (mg_sock *)mg_alloc(sizeof(*k));
    k->s = s;
    k->family = family;
    k->type = type;
    k->ev = WSACreateEvent();
    k->wait = k->ev != WSA_INVALID_EVENT ? CreateThreadpoolWait(sock_event, k, NULL) : NULL;
    /* (An accepted socket comes with the listening one's events, and its event: this gives it its own.) */
    if (!k->wait || WSAEventSelect(s, k->ev, FD_READ | FD_WRITE | FD_OOB | FD_ACCEPT | FD_CONNECT | FD_CLOSE) != 0) {
        int e = WSAGetLastError();
        *err = e ? net_err(e) : MG_NE_NOBUFS;
        if (k->wait) CloseThreadpoolWait(k->wait);
        if (k->ev != WSA_INVALID_EVENT) WSACloseEvent(k->ev);
        closesocket(s);
        free(k);
        return NULL;
    }
    SetThreadpoolWait(k->wait, k->ev, NULL);
    return k;
}

/*
 * Ping sockets: Linux's socket(AF_INET, SOCK_DGRAM, IPPROTO_ICMP) (and AF_INET6 with IPPROTO_ICMPV6), through which a
 * program without privileges sends ICMP echo requests and reads the replies. Android's InetAddress.isReachable tries one
 * first (libcore's Inet6AddressImpl.icmpEcho), then a TCP connection to port 7, which nothing answers; urent asks
 * isReachable of its hosts every few seconds and says "no internet connection" when none answers. Windows has no such
 * socket (ICMP takes a raw one, for administrators), but it sends echoes for an app: IcmpSendEcho2 and Icmp6SendEcho2.
 *
 * So the socket is made here: a request written to it (type 8, or 128 for ICMPv6, then the code, checksum, identifier,
 * sequence and data) becomes an echo sent by Windows on a thread of the pool, a second at most; its reply is kept, and
 * reading the socket gives it as Linux does, the ICMP header and the data with no IP header, the identifier the socket's
 * own (Linux puts its "port" there, which getsockname says) and the sequence the request's. No reply in time: nothing to
 * read, as on Linux. One echo at a time: a request written while one is under way is taken and not sent.
 *
 * A desktop app container gets no echo at all: IcmpCreateFile and Icmp6CreateFile fail there with ERROR_ACCESS_DENIED
 * whatever the package's capabilities. They open no device but register with the NSI service for the echo's replies,
 * which turns an app container away, and the echo itself goes to \\.\Nsi, which refuses any process of Low integrity, as
 * every app container is (Windows 11 26300, 2026-11-05: a probe in app containers with none, each and all of
 * internetClient, internetClientServer and privateNetworkClientServer; outside one the same program pings). Windows 10
 * Mobile's app container is let through. The socket is refused then with EACCES, Linux's answer to a program that may not
 * have one, and isReachable goes on to its TCP connection; the reason is said once.
 */
#define PING_DATA 2048

typedef struct mg_ping {
    HANDLE icmp;                       /* IcmpCreateFile's or Icmp6CreateFile's */
    PTP_WORK work;                     /* the echo under way, on the pool */
    u16 ident;                         /* the identifier Linux gives the socket: its port */
    volatile LONG busy;                /* an echo is under way */
    volatile LONG ready;               /* its reply is in `reply`, not read yet */
    mg_sockaddr to;                    /* where the echo goes */
    mg_sockaddr peer;                  /* connect's; family 0: none */
    u8 request[8 + PING_DATA];
    u32 request_len;
    u8 reply[8 + PING_DATA];
    u32 reply_len;
} mg_ping;

static u16 internet_checksum(const u8 *p, u32 n)
{
    u32 sum = 0, i;
    for (i = 0; i + 1 < n; i += 2) sum += (u32)p[i] << 8 | p[i + 1];
    if (n & 1) sum += (u32)p[n - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (u16)~sum;
}

static VOID CALLBACK ping_work(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WORK work)
{
    mg_sock *k = (mg_sock *)context;
    mg_ping *p = k->ping;
    /* Room for a reply structure, the data echoed and an ICMP error's 8 bytes, as the functions ask. */
    u8 replies[sizeof(ICMPV6_ECHO_REPLY) + sizeof(ICMP_ECHO_REPLY) + PING_DATA + 64];
    const u8 *data = p->request + 8;
    WORD size = (WORD)(p->request_len - 8);
    DWORD n;
    bool ok = false;
    (void)instance;
    (void)work;
    if (k->family == MG_AF_INET) {
        IPAddr to;
        memcpy(&to, p->to.addr, 4);
        n = IcmpSendEcho2(p->icmp, NULL, NULL, NULL, to, (LPVOID)data, size, NULL, replies, sizeof(replies), 1000);
        ok = n > 0 && ((const ICMP_ECHO_REPLY *)replies)->Status == IP_SUCCESS;
    } else {
        SOCKADDR_IN6 from, to;
        memset(&from, 0, sizeof(from));
        memset(&to, 0, sizeof(to));
        from.sin6_family = to.sin6_family = AF_INET6;
        memcpy(&to.sin6_addr, p->to.addr, 16);
        to.sin6_scope_id = p->to.scope_id;
        n = Icmp6SendEcho2(p->icmp, NULL, NULL, NULL, &from, &to, (LPVOID)data, size, NULL, replies, sizeof(replies), 1000);
        ok = n > 0 && ((const ICMPV6_ECHO_REPLY *)replies)->Status == IP_SUCCESS;
    }
    if (ok && !k->closing) {
        u16 sum;
        p->reply[0] = k->family == MG_AF_INET ? 0 : 129;   /* an echo reply */
        p->reply[1] = 0;
        p->reply[2] = p->reply[3] = 0;
        p->reply[4] = (u8)(p->ident >> 8);
        p->reply[5] = (u8)p->ident;
        p->reply[6] = p->request[6];
        p->reply[7] = p->request[7];
        memcpy(p->reply + 8, data, size);
        p->reply_len = 8u + size;
        /* (ICMPv6's checksum takes the IP addresses in; nobody reading a ping socket checks it.) */
        if (k->family == MG_AF_INET) {
            sum = internet_checksum(p->reply, p->reply_len);
            p->reply[2] = (u8)(sum >> 8);
            p->reply[3] = (u8)sum;
        }
        InterlockedExchange(&p->ready, 1);
    }
    InterlockedExchange(&p->busy, 0);
    if (ok && g_sock_notify) g_sock_notify();
}

static mg_sock *ping_open(int family, int type, int *err)
{
    static volatile LONG next, said;
    mg_sock *k = (mg_sock *)mg_alloc(sizeof(*k));
    mg_ping *p = (mg_ping *)mg_alloc(sizeof(*p));
    LONG id;
    DWORD error;
    k->s = INVALID_SOCKET;
    k->ev = WSA_INVALID_EVENT;
    k->family = family;
    k->type = type;
    k->ping = p;
    p->icmp = family == MG_AF_INET ? IcmpCreateFile() : Icmp6CreateFile();
    error = GetLastError();
    p->work = p->icmp != INVALID_HANDLE_VALUE ? CreateThreadpoolWork(ping_work, k, NULL) : NULL;
    if (p->icmp == INVALID_HANDLE_VALUE || !p->work) {
        if (p->icmp == INVALID_HANDLE_VALUE && !InterlockedExchange(&said, 1))
            mg_warn("host: no ping socket: %s failed with error %lu%s", family == MG_AF_INET ? "IcmpCreateFile" : "Icmp6CreateFile",
                    (unsigned long)error, error == ERROR_ACCESS_DENIED ? " (Windows gives an app container no ICMP echo)" : "");
        *err = p->icmp != INVALID_HANDLE_VALUE ? MG_NE_NOBUFS : error == ERROR_ACCESS_DENIED ? MG_NE_ACCES : MG_NE_PROTONOSUPPORT;
        if (p->icmp != INVALID_HANDLE_VALUE) IcmpCloseHandle(p->icmp);
        free(p);
        free(k);
        return NULL;
    }
    if (!next) InterlockedCompareExchange(&next, (LONG)((GetCurrentProcessId() * 2654435761u ^ GetTickCount()) & 0xFFFF), 0);
    do id = InterlockedIncrement(&next) & 0xFFFF;
    while (!id);
    p->ident = (u16)id;
    return k;
}

static void ping_close(mg_sock *k)
{
    mg_ping *p = k->ping;
    InterlockedExchange(&k->closing, 1);
    WaitForThreadpoolWorkCallbacks(p->work, FALSE);
    CloseThreadpoolWork(p->work);
    IcmpCloseHandle(p->icmp);
    free(p);
    free(k);
}

static i32 ping_send(mg_sock *k, const void *buf, u32 n, const mg_sockaddr *to, int *err)
{
    mg_ping *p = k->ping;
    const u8 *b = (const u8 *)buf;
    const mg_sockaddr *dest = to ? to : p->peer.family ? &p->peer : NULL;
    if (!dest) {
        *err = MG_NE_DESTADDRREQ;
        return -1;
    }
    if (dest->family != k->family) {
        *err = MG_NE_AFNOSUPPORT;
        return -1;
    }
    /* Linux takes echo requests only, a whole header at least. */
    if (n < 8 || b[0] != (k->family == MG_AF_INET ? 8 : 128) || b[1] != 0) {
        *err = MG_NE_INVAL;
        return -1;
    }
    if (n > 8 + PING_DATA) {
        *err = MG_NE_MSGSIZE;
        return -1;
    }
    if (InterlockedCompareExchange(&p->busy, 1, 0) != 0) return (i32)n;
    p->to = *dest;
    memcpy(p->request, b, n);
    p->request_len = n;
    InterlockedExchange(&p->ready, 0);
    SubmitThreadpoolWork(p->work);
    return (i32)n;
}

static i32 ping_recv(mg_sock *k, void *buf, u32 n, int flags, mg_sockaddr *from, int *said, int *err)
{
    mg_ping *p = k->ping;
    u32 len;
    if (!p->ready) {
        *err = MG_NE_AGAIN;
        return -1;
    }
    len = p->reply_len < n ? p->reply_len : n;
    memcpy(buf, p->reply, len);
    if (said && len < p->reply_len) *said = MG_MSG_TRUNCATED;
    if (from) {
        *from = p->to;
        from->port = 0;
    }
    if (!(flags & MG_MSG_PEEK)) InterlockedExchange(&p->ready, 0);
    return (i32)len;
}

static bool ping_name(mg_sock *k, bool peer, mg_sockaddr *a, int *err)
{
    mg_ping *p = k->ping;
    if (peer) {
        if (!p->peer.family) {
            *err = MG_NE_NOTCONN;
            return false;
        }
        *a = p->peer;
        return true;
    }
    memset(a, 0, sizeof(*a));
    a->family = k->family;
    a->port = p->ident;
    return true;
}

mg_sock *mg_sock_open(int family, int type, int protocol, int *err)
{
    int af = family == MG_AF_INET ? AF_INET : family == MG_AF_INET6 ? AF_INET6 : 0;
    int st = type == MG_SOCK_STREAM ? SOCK_STREAM : type == MG_SOCK_DGRAM ? SOCK_DGRAM : type == MG_SOCK_RAW ? SOCK_RAW : 0;
    SOCKET s;
    if (!wsa_start()) {
        *err = MG_NE_NETDOWN;
        return NULL;
    }
    if (!af || !st) {
        *err = !af ? MG_NE_AFNOSUPPORT : MG_NE_SOCKTNOSUPPORT;
        return NULL;
    }
    if (st == SOCK_DGRAM && ((af == AF_INET && protocol == IPPROTO_ICMP) || (af == AF_INET6 && protocol == IPPROTO_ICMPV6))) return ping_open(family, type, err);
    s = WSASocketW(af, st, protocol, NULL, 0, WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
    if (s == INVALID_SOCKET) {
        *err = net_err(WSAGetLastError());
        return NULL;
    }
    if (af == AF_INET6) {
        /* Linux's default, and Android counts on it: libcore makes every socket an IPv6 one and reaches IPv4 addresses through it. */
        DWORD off = 0;
        setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&off, sizeof(off));
    }
    if (st == SOCK_DGRAM) {
        /* Windows would answer a later receive with WSAECONNRESET when something sent was refused by its destination (ICMP port unreachable); Linux says nothing of it on a socket with no peer. */
        BOOL no = FALSE;
        DWORD got = 0;
        WSAIoctl(s, SIO_UDP_CONNRESET, &no, sizeof(no), NULL, 0, &got, NULL, NULL);
    }
    return sock_wrap(s, family, type, err);
}

void mg_sock_close(mg_sock *k)
{
    u_long blocking = 0;
    if (!k) return;
    if (k->ping) {
        ping_close(k);
        return;
    }
    InterlockedExchange(&k->closing, 1);
    /* Twice: a callback still running when the wait was first taken away may have set it again before it saw `closing`. */
    SetThreadpoolWait(k->wait, NULL, NULL);
    WaitForThreadpoolWaitCallbacks(k->wait, TRUE);
    SetThreadpoolWait(k->wait, NULL, NULL);
    WaitForThreadpoolWaitCallbacks(k->wait, TRUE);
    CloseThreadpoolWait(k->wait);
    /* Blocking again for the close itself: with a linger time set, a non-blocking socket refuses to be closed (WSAEWOULDBLOCK) and stays open. */
    WSAEventSelect(k->s, NULL, 0);
    ioctlsocket(k->s, FIONBIO, &blocking);
    closesocket(k->s);
    WSACloseEvent(k->ev);
    free(k);
}

bool mg_sock_bind(mg_sock *k, const mg_sockaddr *a, int *err)
{
    SOCKADDR_STORAGE ss;
    int len;
    if (k->ping) {
        /* (A port asked for is the identifier, as on Linux.) */
        if (a->port) k->ping->ident = a->port;
        return true;
    }
    len = addr_to_native(a, &ss);
    if (!len) {
        *err = MG_NE_AFNOSUPPORT;
        return false;
    }
    if (bind(k->s, (const struct sockaddr *)&ss, len) != 0) {
        *err = net_err(WSAGetLastError());
        return false;
    }
    return true;
}

bool mg_sock_listen(mg_sock *k, int backlog, int *err)
{
    if (k->ping) {
        *err = MG_NE_OPNOTSUPP;
        return false;
    }
    if (backlog < 1) backlog = 1;
    if (listen(k->s, backlog) != 0) {
        int e = WSAGetLastError();
        if (e == WSAEINVAL) {
            /* Not bound: Linux binds it to a port of its choosing first, Windows refuses. */
            mg_sockaddr any;
            memset(&any, 0, sizeof(any));
            any.family = k->family;
            if (mg_sock_bind(k, &any, err) && listen(k->s, backlog) == 0) return true;
            e = WSAGetLastError();
        }
        *err = net_err(e);
        return false;
    }
    return true;
}

mg_sock *mg_sock_accept(mg_sock *k, mg_sockaddr *peer, int *err)
{
    if (k->ping) {
        *err = MG_NE_OPNOTSUPP;
        return NULL;
    }
    SOCKADDR_STORAGE ss;
    int len = (int)sizeof(ss);
    SOCKET n = accept(k->s, (struct sockaddr *)&ss, &len);
    if (n == INVALID_SOCKET) {
        *err = net_err(WSAGetLastError());
        return NULL;
    }
    if (peer) addr_from_native((const struct sockaddr *)&ss, len, peer);
    return sock_wrap(n, k->family, k->type, err);
}

static bool is_loopback(const mg_sockaddr *a)
{
    static const u8 one[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 }, mapped[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF };
    if (a->family == MG_AF_INET) return a->addr[0] == 127;
    return a->family == MG_AF_INET6 && (!memcmp(a->addr, one, 16) || (!memcmp(a->addr, mapped, 12) && a->addr[12] == 127));
}

bool mg_sock_connect(mg_sock *k, const mg_sockaddr *a, int *err)
{
    SOCKADDR_STORAGE ss;
    int len, e;
    if (k->ping) {
        if (a->family && a->family != k->family) {
            *err = MG_NE_AFNOSUPPORT;
            return false;
        }
        k->ping->peer = *a;
        return true;
    }
    if (!a->family) {
        /* No peer any more: Windows takes an address of zeros for that. */
        memset(&ss, 0, sizeof(ss));
        ss.ss_family = (ADDRESS_FAMILY)(k->family == MG_AF_INET6 ? AF_INET6 : AF_INET);
        len = k->family == MG_AF_INET6 ? (int)sizeof(SOCKADDR_IN6) : (int)sizeof(SOCKADDR_IN);
    } else if (!(len = addr_to_native(a, &ss))) {
        *err = MG_NE_AFNOSUPPORT;
        return false;
    }
#if MG_LOOPBACK_BOUND
    InterlockedExchange(&k->loopback_connect, 0);
#endif
    if (k->type == MG_SOCK_STREAM && a->family && is_loopback(a)) {
        /*
         * Windows answers a connection to a port of this machine that nobody
         * listens on only after sending its opening segment twice more, a
         * second or so later; Linux says ECONNREFUSED at once. With no
         * retransmission of that segment the refusal comes at once here too.
         * Only for this machine's own addresses: on a real network a lost
         * opening segment has to be sent again.
         */
        TCP_INITIAL_RTO_PARAMETERS p;
        DWORD got = 0;
        p.Rtt = TCP_INITIAL_RTO_UNSPECIFIED_RTT;
        p.MaxSynRetransmissions = TCP_INITIAL_RTO_NO_SYN_RETRANSMISSIONS;
        WSAIoctl(k->s, SIO_TCP_INITIAL_RTO, &p, sizeof(p), NULL, 0, &got, NULL, NULL);
#if MG_LOOPBACK_BOUND
        /*
         * On Windows 10 Mobile a closed loopback port can silently drop the
         * SYN. Bound the attempt at the socket, even if the guest waits in
         * poll. Restore the TCP setting when the attempt completes.
         */
        if (loopback_bounded()) {
            /* (mg_log, not the core's mg_note_once: on an ARM64 Windows this layer is Megler.exe's, the core an ELF apart.) */
            static volatile LONG said;
            DWORD timeout = 2;
            int size = sizeof(k->saved_maxrt);
            if (getsockopt(k->s, IPPROTO_TCP, TCP_MAXRT, (char *)&k->saved_maxrt, &size) == 0 &&
                setsockopt(k->s, IPPROTO_TCP, TCP_MAXRT, (const char *)&timeout, sizeof(timeout)) == 0)
                InterlockedExchange(&k->loopback_connect, 1);
            else if (!InterlockedExchange(&said, 1))
                mg_log(MG_LOG_WARN, "network: could not shorten the loopback TCP connect timeout");
        }
#endif
    }
    if (k->type == MG_SOCK_DGRAM) {
        /*
         * A datagram socket with a peer of its own hears of that peer's refusal (an ICMP port or host unreachable), as
         * Linux's does: its next receive or send fails, with ECONNREFUSED (mg_net.c). Without a peer it hears nothing of it,
         * as on Linux (mg_sock_open turns that off). A QUIC client connects its socket and, told so, goes over to TCP at
         * once; not told, it waited out its handshake's time (Facebook's start, behind a network that refuses UDP).
         */
        BOOL tell = a->family != 0;
        DWORD got = 0;
        WSAIoctl(k->s, SIO_UDP_CONNRESET, &tell, sizeof(tell), NULL, 0, &got, NULL, NULL);
    }
    InterlockedExchange(&k->connect_error, 0);
    InterlockedExchange(&k->connecting, 1);
    if (connect(k->s, (const struct sockaddr *)&ss, len) == 0) {
#if MG_LOOPBACK_BOUND
        loopback_connect_finished(k, 0);
#endif
        InterlockedExchange(&k->connecting, 0);
        return true;
    }
    e = WSAGetLastError();
    if (e == WSAEWOULDBLOCK) {
        *err = MG_NE_INPROGRESS;
        return false;
    }
#if MG_LOOPBACK_BOUND
    e = loopback_connect_finished(k, e);
#endif
    InterlockedExchange(&k->connecting, 0);
    *err = net_err(e);
    return false;
}

static int native_flags(int flags)
{
    return ((flags & MG_MSG_PEEK) ? MSG_PEEK : 0) | ((flags & MG_MSG_OOB) ? MSG_OOB : 0) | ((flags & MG_MSG_DONTROUTE) ? MSG_DONTROUTE : 0);
}

i32 mg_sock_send(mg_sock *k, const void *buf, u32 n, int flags, const mg_sockaddr *to, int *err)
{
    SOCKADDR_STORAGE ss;
    int len = 0, f = native_flags(flags);
    u32 done = 0;
    BEFORE_SYSTEM_READ(buf, n);
    if (k->ping) return ping_send(k, buf, n, to, err);
    if (to && !(len = addr_to_native(to, &ss))) {
        *err = MG_NE_AFNOSUPPORT;
        return -1;
    }
    for (;;) {
        int chunk = n - done > 0x7FFFFFFFu ? 0x7FFFFFFF : (int)(n - done), r;
        r = to ? sendto(k->s, (const char *)buf + done, chunk, f, (const struct sockaddr *)&ss, len) : send(k->s, (const char *)buf + done, chunk, f);
        if (r == SOCKET_ERROR) {
            int e = WSAGetLastError();
            if (done) return (i32)done;
            *err = net_err(e);
            return -1;
        }
        done += (u32)r;
        /* (A datagram is never sent twice.) */
        if (done >= n || k->type != MG_SOCK_STREAM || r == 0) return (i32)done;
    }
}

i32 mg_sock_recv(mg_sock *k, void *buf, u32 n, int flags, mg_sockaddr *from, int *said, int *err)
{
    SOCKADDR_STORAGE ss;
    int len = (int)sizeof(ss), r;
    if (said) *said = 0;
    if (k->ping) return ping_recv(k, buf, n, flags, from, said, err);
    memset(&ss, 0, sizeof(ss));
    BEFORE_SYSTEM_WRITE(buf, n);
    r = recvfrom(k->s, (char *)buf, n > 0x7FFFFFFFu ? 0x7FFFFFFF : (int)n, native_flags(flags), from ? (struct sockaddr *)&ss : NULL, from ? &len : NULL);
    if (r == SOCKET_ERROR) {
        int e = WSAGetLastError();
        if (e != WSAEMSGSIZE) {
            *err = net_err(e);
            return -1;
        }
        /* A datagram larger than the buffer: Windows fills it and drops the rest, as Linux does, but calls that an error. */
        r = n > 0x7FFFFFFFu ? 0x7FFFFFFF : (int)n;
        if (said) *said = MG_MSG_TRUNCATED;
    }
    if (from) addr_from_native((const struct sockaddr *)&ss, len, from);
    return r;
}

bool mg_sock_shutdown(mg_sock *k, int how, int *err)
{
    if (k->ping) return true;
    if (shutdown(k->s, how == 0 ? SD_RECEIVE : how == 1 ? SD_SEND : SD_BOTH) != 0) {
        *err = net_err(WSAGetLastError());
        return false;
    }
    return true;
}

bool mg_sock_name(mg_sock *k, bool peer, mg_sockaddr *a, int *err)
{
    SOCKADDR_STORAGE ss;
    int len = (int)sizeof(ss), r;
    if (k->ping) return ping_name(k, peer, a, err);
    r = peer ? getpeername(k->s, (struct sockaddr *)&ss, &len) : getsockname(k->s, (struct sockaddr *)&ss, &len);
    if (r != 0) {
        int e = WSAGetLastError();
        if (!peer && e == WSAEINVAL) {
            /* Not bound yet: Linux says its family's wildcard address and port 0, Windows refuses. */
            memset(a, 0, sizeof(*a));
            a->family = k->family;
            return true;
        }
        *err = net_err(e);
        return false;
    }
    addr_from_native((const struct sockaddr *)&ss, len, a);
    return true;
}

int mg_sock_ready(mg_sock *k)
{
    fd_set r, w, x;
    struct timeval none = { 0, 0 };
    int out = 0;
    if (k->ping) return MG_SOCK_OUT | (k->ping->ready ? MG_SOCK_IN : 0);
    FD_ZERO(&r);
    FD_ZERO(&w);
    FD_ZERO(&x);
    FD_SET(k->s, &r);
    FD_SET(k->s, &w);
    FD_SET(k->s, &x);
    if (select(0, &r, &w, &x, &none) > 0) {
        if (FD_ISSET(k->s, &r)) out |= MG_SOCK_IN;
        if (FD_ISSET(k->s, &w)) out |= MG_SOCK_OUT;
        /* Among the exceptions while connecting: the attempt failed (otherwise it is urgent data, which nothing here waits for). */
        if (FD_ISSET(k->s, &x) && k->connecting && !k->failed) {
            InterlockedExchange(&k->error_pending, 1);
            InterlockedExchange(&k->failed, 1);
            InterlockedExchange(&k->connecting, 0);
        }
    }
    /* As Linux has a socket whose attempt failed: closed both ways, the error there until asked for. */
    if (k->failed) out |= MG_SOCK_IN | MG_SOCK_OUT | MG_SOCK_HUP | (k->error_pending ? MG_SOCK_ERR : 0);
    if (k->peer_closed) out |= MG_SOCK_IN | MG_SOCK_RDHUP;
    if (k->reset) out |= MG_SOCK_ERR | MG_SOCK_HUP;
    return out;
}

int mg_sock_error(mg_sock *k)
{
    int e = 0, len = (int)sizeof(e);
    LONG kept;
    if (k->ping) return MG_NE_OK;
    /* Windows says a failed attempt's error every time it is asked; Linux once, and 0 after. */
    if (k->failed && !k->error_pending) return MG_NE_OK;
    kept = InterlockedExchange(&k->connect_error, 0);
    if (getsockopt(k->s, SOL_SOCKET, SO_ERROR, (char *)&e, &len) != 0) e = 0;
    if (!e) e = (int)kept;
#if MG_LOOPBACK_BOUND
    if (e) e = loopback_connect_finished(k, e);
#endif
    if (e) InterlockedExchange(&k->failed, 1);
    InterlockedExchange(&k->error_pending, 0);
    return net_err(e);
}

i32 mg_sock_pending(mg_sock *k)
{
    u_long n = 0;
    if (k->ping) return k->ping->ready ? (i32)k->ping->reply_len : 0;
    if (ioctlsocket(k->s, FIONREAD, &n) != 0) return 0;
    return n > 0x7FFFFFFFu ? 0x7FFFFFFF : (i32)n;
}

/* Windows says only whether urgent data is waiting, not whether the next byte is its mark: never, here. */
bool mg_sock_at_mark(mg_sock *k) { (void)k; return false; }

/* The level and name of an option as Windows has it; 0 for one it has none of. */
static int option_of(int option, int *level)
{
    *level = SOL_SOCKET;
    switch (option) {
    case MG_SO_KEEPALIVE: return SO_KEEPALIVE;
    case MG_SO_BROADCAST: return SO_BROADCAST;
    case MG_SO_OOBINLINE: return SO_OOBINLINE;
    case MG_SO_RCVBUF: return SO_RCVBUF;
    case MG_SO_SNDBUF: return SO_SNDBUF;
    case MG_SO_DONTROUTE: return SO_DONTROUTE;
    case MG_SO_LINGER: return SO_LINGER;
    }
    *level = IPPROTO_TCP;
    switch (option) {
    case MG_TCP_NODELAY: return TCP_NODELAY;
    case MG_TCP_KEEPIDLE: return TCP_KEEPIDLE;
    case MG_TCP_KEEPINTVL: return TCP_KEEPINTVL;
    case MG_TCP_KEEPCNT: return TCP_KEEPCNT;
    case MG_TCP_MAXSEG: return TCP_MAXSEG;
    }
    *level = IPPROTO_IP;
    switch (option) {
    case MG_IP_TOS: return IP_TOS;
    case MG_IP_TTL: return IP_TTL;
    case MG_IP_MULTICAST_TTL: return IP_MULTICAST_TTL;
    case MG_IP_MULTICAST_LOOP: return IP_MULTICAST_LOOP;
    case MG_IP_MULTICAST_IF: return IP_MULTICAST_IF;
    }
    *level = IPPROTO_IPV6;
    switch (option) {
    case MG_IPV6_V6ONLY: return IPV6_V6ONLY;
    case MG_IPV6_UNICAST_HOPS: return IPV6_UNICAST_HOPS;
    case MG_IPV6_MULTICAST_HOPS: return IPV6_MULTICAST_HOPS;
    case MG_IPV6_MULTICAST_LOOP: return IPV6_MULTICAST_LOOP;
    case MG_IPV6_MULTICAST_IF: return IPV6_MULTICAST_IF;
    case MG_IPV6_TCLASS: return IPV6_TCLASS;
    }
    return 0;
}

/* What setsockopt's refusal means: for the options of TCP's keep-alive, which Windows has only from 10 1709, that this one does not know them. */
static int option_err(int option, int e)
{
    if ((option == MG_TCP_KEEPIDLE || option == MG_TCP_KEEPINTVL || option == MG_TCP_KEEPCNT) && (e == WSAEINVAL || e == WSAENOPROTOOPT)) return MG_NE_NOPROTOOPT;
    return net_err(e);
}

bool mg_sock_set(mg_sock *k, int option, int value, int *err)
{
    int level, name;
    DWORD dw = (DWORD)value;
    struct linger lg;
    const char *p = (const char *)&dw;
    int len = (int)sizeof(dw);
    /* A ping socket's options (its time to live, its buffers) are Windows' own for each echo. */
    if (k->ping) return true;
    if (option == MG_SO_REUSEADDR) {
        /*
         * Linux's SO_REUSEADDR lets a server bind a port that connections of
         * its last run still hold in TIME_WAIT, which Windows allows without
         * being asked. Windows' own lets a second socket take a port another
         * one is listening on, which Linux's never does: for a stream it is
         * kept here and not passed on. For datagrams the two are one: sockets
         * that all ask for it share a port, as multicast receivers do. Google
         * Play services' mDNS discovery (Cast's) binds 5353, which another
         * socket on the phone holds, and failed with EADDRINUSE (YouTube, 576).
         */
        k->reuseaddr = value != 0;
        if (k->type != MG_SOCK_DGRAM) return true;
        if (setsockopt(k->s, SOL_SOCKET, SO_REUSEADDR, p, len) != 0) {
            *err = option_err(option, WSAGetLastError());
            return false;
        }
        return true;
    }
    if (!(name = option_of(option, &level))) {
        *err = MG_NE_NOPROTOOPT;
        return false;
    }
    if (option == MG_SO_LINGER) {
        lg.l_onoff = value >= 0;
        lg.l_linger = (u_short)(value < 0 ? 0 : value > 65535 ? 65535 : value);
        p = (const char *)&lg;
        len = (int)sizeof(lg);
    }
    if (setsockopt(k->s, level, name, p, len) != 0) {
        *err = option_err(option, WSAGetLastError());
        return false;
    }
    return true;
}

bool mg_sock_get(mg_sock *k, int option, int *value, int *err)
{
    int level, name, len;
    DWORD dw = 0;
    struct linger lg;
    if (k->ping) {
        *value = 0;
        return true;
    }
    if (option == MG_SO_REUSEADDR) {
        *value = k->reuseaddr;
        return true;
    }
    if (!(name = option_of(option, &level))) {
        *err = MG_NE_NOPROTOOPT;
        return false;
    }
    if (option == MG_SO_LINGER) {
        memset(&lg, 0, sizeof(lg));
        len = (int)sizeof(lg);
        if (getsockopt(k->s, level, name, (char *)&lg, &len) != 0) {
            *err = net_err(WSAGetLastError());
            return false;
        }
        *value = lg.l_onoff ? (int)lg.l_linger : -1;
        return true;
    }
    len = (int)sizeof(dw);
    if (getsockopt(k->s, level, name, (char *)&dw, &len) != 0) {
        *err = option_err(option, WSAGetLastError());
        return false;
    }
    /* (Some come back as a single byte.) */
    *value = len == 1 ? (int)(dw & 0xFF) : (int)dw;
    return true;
}

bool mg_sock_multicast(mg_sock *k, bool join, const mg_sockaddr *group, const mg_sockaddr *iface, u32 index, int *err)
{
    int r;
    if (k->ping) {
        *err = MG_NE_OPNOTSUPP;
        return false;
    }
    if (group->family == MG_AF_INET) {
        IP_MREQ m;
        memset(&m, 0, sizeof(m));
        memcpy(&m.imr_multiaddr, group->addr, 4);
        if (iface && iface->family == MG_AF_INET) memcpy(&m.imr_interface, iface->addr, 4);
        else if (index) m.imr_interface.s_addr = htonl(index);  /* Windows' way of naming an interface by its index here: 0.0.0.index */
        r = setsockopt(k->s, IPPROTO_IP, join ? IP_ADD_MEMBERSHIP : IP_DROP_MEMBERSHIP, (const char *)&m, sizeof(m));
    } else if (group->family == MG_AF_INET6) {
        IPV6_MREQ m;
        memset(&m, 0, sizeof(m));
        memcpy(&m.ipv6mr_multiaddr, group->addr, 16);
        m.ipv6mr_interface = index;
        r = setsockopt(k->s, IPPROTO_IPV6, join ? IPV6_ADD_MEMBERSHIP : IPV6_DROP_MEMBERSHIP, (const char *)&m, sizeof(m));
    } else {
        *err = MG_NE_AFNOSUPPORT;
        return false;
    }
    if (r != 0) {
        *err = net_err(WSAGetLastError());
        return false;
    }
    return true;
}

/* ---------------------------------------------------- names and interfaces */

static wchar_t *wide_of(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = (wchar_t *)mg_alloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
    return w;
}

static int eai_of(int e)
{
    switch (e) {
    case WSAHOST_NOT_FOUND: return MG_EAI_NONAME;
    case WSATRY_AGAIN: return MG_EAI_AGAIN;
    case WSANO_RECOVERY: return MG_EAI_FAIL;
    case WSANO_DATA: return MG_EAI_NODATA;
    case WSAEAFNOSUPPORT: return MG_EAI_FAMILY;
    case WSA_NOT_ENOUGH_MEMORY: return MG_EAI_MEMORY;
    default: return MG_EAI_FAIL;
    }
}

int mg_net_resolve(const char *name, int family, int flags, mg_sockaddr **addrs, int *count, char **canonical)
{
    ADDRINFOW hints, *res = NULL, *ai;
    mg_sockaddr *out = NULL;
    wchar_t *w;
    int e, got = 0, cap = 0, i;
    *addrs = NULL;
    *count = 0;
    if (canonical) *canonical = NULL;
    if (!wsa_start()) return MG_EAI_SYSTEM;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = family == MG_AF_INET ? AF_INET : family == MG_AF_INET6 ? AF_INET6 : AF_UNSPEC;
    /* (One answer for each address: with no type every address would come once for each.) */
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = ((flags & MG_RESOLVE_CANONICAL) ? AI_CANONNAME : 0) | ((flags & MG_RESOLVE_ADDRCONFIG) ? AI_ADDRCONFIG : 0);
    w = wide_of(name);
    e = GetAddrInfoW(w, NULL, &hints, &res);
    free(w);
    if (e) return eai_of(e);
    for (ai = res; ai; ai = ai->ai_next) {
        mg_sockaddr a;
        addr_from_native(ai->ai_addr, (int)ai->ai_addrlen, &a);
        if (!a.family) continue;
        for (i = 0; i < got && memcmp(&out[i], &a, sizeof(a)); i++) { }
        if (i < got) continue;
        if (got == cap) {
            cap = cap ? cap * 2 : 8;
            out = (mg_sockaddr *)mg_realloc(out, sizeof(*out) * (size_t)cap);
        }
        out[got++] = a;
    }
    if (canonical && res && res->ai_canonname) *canonical = utf8_of(res->ai_canonname);
    FreeAddrInfoW(res);
    if (!got) {
        free(out);
        if (canonical) {
            free(*canonical);
            *canonical = NULL;
        }
        return MG_EAI_NODATA;
    }
    *addrs = out;
    *count = got;
    return MG_EAI_OK;
}

int mg_net_name_of(const mg_sockaddr *a, char *name, size_t size)
{
    SOCKADDR_STORAGE ss;
    wchar_t host[NI_MAXHOST];
    int len = addr_to_native(a, &ss), e;
    char *u;
    if (!wsa_start()) return MG_EAI_SYSTEM;
    if (!len) return MG_EAI_FAMILY;
    e = GetNameInfoW((const SOCKADDR *)&ss, len, host, NI_MAXHOST, NULL, 0, NI_NAMEREQD);
    if (e) return eai_of(e);
    u = utf8_of(host);
    mg_strlcpy(name, u, size);
    free(u);
    return MG_EAI_OK;
}

static int interfaces_now(mg_netif *out, int max)
{
    ULONG size = 16 * 1024, r = ERROR_BUFFER_OVERFLOW;
    IP_ADAPTER_ADDRESSES *list = NULL, *ad;
    int n = 0, tries;
    for (tries = 0; tries < 4 && r == ERROR_BUFFER_OVERFLOW; tries++) {
        list = (IP_ADAPTER_ADDRESSES *)mg_realloc(list, size);
        r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME, NULL, list, &size);
    }
    if (r != NO_ERROR) {
        free(list);
        return r == ERROR_NO_DATA ? 0 : -1;
    }
    for (ad = list; ad; ad = ad->Next) {
        IP_ADAPTER_UNICAST_ADDRESS *u;
        mg_netif *f;
        if (n >= max) {
            n++;
            continue;
        }
        f = &out[n++];
        memset(f, 0, sizeof(*f));
        f->index = ad->IfIndex ? ad->IfIndex : ad->Ipv6IfIndex;
        switch (ad->IfType) {
        case IF_TYPE_SOFTWARE_LOOPBACK: f->kind = MG_IF_LOOPBACK; break;
        case IF_TYPE_IEEE80211: f->kind = MG_IF_WIFI; break;
        case IF_TYPE_ETHERNET_CSMACD: f->kind = MG_IF_ETHERNET; break;
        case IF_TYPE_WWANPP: case IF_TYPE_WWANPP2: f->kind = MG_IF_CELLULAR; break;
        case IF_TYPE_TUNNEL: f->kind = MG_IF_TUNNEL; break;
        default: f->kind = MG_IF_OTHER; break;
        }
        if (ad->OperStatus == IfOperStatusUp) f->flags |= MG_IFF_UP | MG_IFF_RUNNING;
        if (!(ad->Flags & IP_ADAPTER_NO_MULTICAST) && f->kind != MG_IF_LOOPBACK) f->flags |= MG_IFF_MULTICAST;
        if (f->kind == MG_IF_WIFI || f->kind == MG_IF_ETHERNET) f->flags |= MG_IFF_BROADCAST;
        if (ad->IfType == IF_TYPE_PPP || f->kind == MG_IF_CELLULAR) f->flags |= MG_IFF_POINTOPOINT;
        /* (The loopback says it has no limit; Linux's has 65536.) */
        f->mtu = ad->Mtu == 0xFFFFFFFFu ? 65536 : ad->Mtu;
        if (ad->PhysicalAddressLength > 0 && ad->PhysicalAddressLength <= sizeof(f->hw)) {
            memcpy(f->hw, ad->PhysicalAddress, ad->PhysicalAddressLength);
            f->hw_len = (int)ad->PhysicalAddressLength;
        }
        for (u = ad->FirstUnicastAddress; u && f->naddrs < MG_NETIF_ADDRS; u = u->Next) {
            mg_sockaddr a;
            addr_from_native(u->Address.lpSockaddr, u->Address.iSockaddrLength, &a);
            if (!a.family) continue;
            f->addrs[f->naddrs].addr = a;
            f->addrs[f->naddrs].prefix = u->OnLinkPrefixLength;
            f->naddrs++;
        }
    }
    free(list);
    return n;
}

/*
 * The interfaces as they were at most a second ago. GetAdaptersAddresses asks the DHCP client service for each adapter, a
 * call to another process each time: a thread of Yandex Maps' that listed them over and over (getifaddrs, if_nametoindex)
 * took 0.3 to 0.6 of a core in dhcpcsvc.dll and IPHLPAPI.DLL (package 534). An interface that comes or goes is seen a
 * second later at most, as Android's apps see one through its network callbacks a moment after it changed.
 */
#define IFS_KEPT 64
static SRWLOCK g_ifs_lock = SRWLOCK_INIT;
static mg_netif g_ifs[IFS_KEPT];
static int g_nifs = -1;
static ULONGLONG g_ifs_at;

int mg_net_interfaces(mg_netif *out, int max)
{
    ULONGLONG now = GetTickCount64();
    int n;
    AcquireSRWLockExclusive(&g_ifs_lock);
    if (g_nifs < 0 || now - g_ifs_at >= 1000) {
        g_nifs = interfaces_now(g_ifs, IFS_KEPT);
        g_ifs_at = now;
    }
    n = g_nifs;
    if (n > 0 && max > 0) memcpy(out, g_ifs, sizeof(mg_netif) * (size_t)(n < max ? (n < IFS_KEPT ? n : IFS_KEPT) : (max < IFS_KEPT ? max : IFS_KEPT)));
    ReleaseSRWLockExclusive(&g_ifs_lock);
    /* (More than are kept, for a caller that has room for more: listed for it.) A failure is asked about again the next time. */
    if (n > IFS_KEPT && max > IFS_KEPT) n = interfaces_now(out, max);
    return n;
}

/*
 * Windows says fec0:0:0:ffff::1 to ::3, site-local addresses an old draft gave name servers, for an interface that has no
 * IPv6 server of its own: nothing answers there.
 */
static bool dns_placeholder(const SOCKADDR *sa)
{
    static const u8 site[14] = { 0xfe, 0xc0, 0, 0, 0, 0, 0xff, 0xff, 0, 0, 0, 0, 0, 0 };
    const SOCKADDR_IN6 *in6 = (const SOCKADDR_IN6 *)sa;
    return sa->sa_family == AF_INET6 && !memcmp(in6->sin6_addr.s6_addr, site, sizeof(site)) && in6->sin6_addr.s6_addr[14] == 0
           && in6->sin6_addr.s6_addr[15] >= 1 && in6->sin6_addr.s6_addr[15] <= 3;
}

int mg_net_dns_servers(char (*out)[48], int max)
{
    ULONG size = 16 * 1024, r = ERROR_BUFFER_OVERFLOW;
    IP_ADAPTER_ADDRESSES *list = NULL, *ad;
    int n = 0, tries, pass, i;
    for (tries = 0; tries < 4 && r == ERROR_BUFFER_OVERFLOW; tries++) {
        list = (IP_ADAPTER_ADDRESSES *)mg_realloc(list, size);
        r = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_FRIENDLY_NAME | GAA_FLAG_INCLUDE_GATEWAYS, NULL,
                                 list, &size);
    }
    if (r != NO_ERROR) {
        free(list);
        return 0;
    }
    /* The interfaces with a way out first (Wi-Fi or the cell network as it is now), then any other that is up. */
    for (pass = 0; pass < 2; pass++)
        for (ad = list; ad; ad = ad->Next) {
            IP_ADAPTER_DNS_SERVER_ADDRESS *d;
            if (ad->OperStatus != IfOperStatusUp || ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            if ((ad->FirstGatewayAddress != NULL) != (pass == 0)) continue;
            for (d = ad->FirstDnsServerAddress; d && n < max; d = d->Next) {
                const SOCKADDR *sa = d->Address.lpSockaddr;
                char text[48] = { 0 };
                bool seen = false;
                if (!sa || dns_placeholder(sa)) continue;
                if (sa->sa_family == AF_INET) inet_ntop(AF_INET, &((const SOCKADDR_IN *)sa)->sin_addr, text, sizeof(text));
                else if (sa->sa_family == AF_INET6) inet_ntop(AF_INET6, &((const SOCKADDR_IN6 *)sa)->sin6_addr, text, sizeof(text));
                if (!text[0]) continue;
                for (i = 0; i < n && !seen; i++) seen = !strcmp(out[i], text);
                if (!seen) mg_strlcpy(out[n++], text, sizeof(out[0]));
            }
        }
    free(list);
    return n;
}

