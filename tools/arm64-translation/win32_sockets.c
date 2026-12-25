/* The translated core checks guest buffers at the bridge before calling the Windows socket backend. */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define MG_UWP 1
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <icmpapi.h>
#include <mstcpip.h>
#include <stdio.h>
#include <stdlib.h>
#include "host/mg_host.h"

static void *network_alloc(size_t size)
{
    void *data = calloc(1, size);
    if (!data) abort();
    return data;
}

static void *network_realloc(void *data, size_t size)
{
    void *next = realloc(data, size);
    if (!next) abort();
    return next;
}

static size_t network_strlcpy(char *dst, const char *src, size_t cap)
{
    const size_t size = strlen(src);
    if (cap) {
        const size_t copied = size < cap - 1 ? size : cap - 1;
        memcpy(dst, src, copied);
        dst[copied] = 0;
    }
    return size;
}

static void network_log(int level, const char *message, ...)
{
    va_list args;
    (void)level;
    va_start(args, message);
    vfprintf(stderr, message, args);
    fputc('\n', stderr);
    va_end(args);
}

#define mg_alloc network_alloc
#define mg_realloc network_realloc
#define mg_log network_log
#define mg_strlcpy network_strlcpy
#define BEFORE_SYSTEM_READ(p, n) ((void)0)
#define BEFORE_SYSTEM_WRITE(p, n) ((void)0)

static char *utf8_of(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = (char *)mg_alloc((size_t)(n > 0 ? n : 1) + 1);
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}

#include "host/mg_host_win32_sockets.inc"
