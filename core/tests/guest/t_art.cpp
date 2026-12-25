/*
 * libart.so as protection code finds and hooks it (AppGuard, Ark ReCode's; tools/libc-so.py's art mode, tools/libart-calls.cpp):
 * its lines of /proc/self/maps, its file read by the path they name, ART 9's entry points among the file's dynamic symbols
 * at the library's base plus their values -- art::DexFileLoader::OpenCommon, art::ArtDexFileLoader::Open,
 * art::Runtime::instance_, art::Runtime::IsVerificationEnabled -- and OpenCommon hooked inline, its first instructions
 * copied to a trampoline that runs them and goes on, as a hook installer does.
 *
 * The hook is a protector's: it sees each DEX file the runtime opens (its bytes, location and checksum), and one whose bytes
 * are the DEX file's enciphered by the test's key it deciphers into a buffer of its own and opens through the original in
 * their place -- so the class the runtime then loads can only have come from what OpenCommon handed back.
 *
 * C++, with ART's signatures declared as libc++ and ART declare them (std::__1), so that the hook's arguments and its result
 * -- a std::unique_ptr, through the hidden pointer -- are passed as ART's own code passes them. Freestanding: no C++ library.
 */
#include "t_abi.h"

typedef unsigned char uint8_t;
typedef unsigned int uint32_t;

extern "C" {
int open(const char *, int, ...);
int close(int);
ssize_t read(int, void *, size_t);
void *malloc(size_t);
void free(void *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
int memcmp(const void *, const void *, size_t);
size_t strlen(const char *);
char *strstr(const char *, const char *);
int strcmp(const char *, const char *);
unsigned long strtoul(const char *, char **, int);
void *mmap(void *, size_t, int, int, int, long);
int mprotect(void *, size_t, int);
int munmap(void *, size_t);
void *dlopen(const char *, int);
void *dlsym(void *, const char *);
}

#define EXPORT extern "C" __attribute__((visibility("default")))

namespace std {
inline namespace __1 {
template <class C> struct char_traits;
template <class T> class allocator;
template <class C, class Tr, class A> class basic_string {
 public:
    size_t words[3];
};
typedef basic_string<char, char_traits<char>, allocator<char> > string;
template <class T> struct default_delete {};
template <class T, class D = default_delete<T> > class unique_ptr {
 public:
    T *p;
    unique_ptr() : p(0) {}
    explicit unique_ptr(T *q) : p(q) {}
    unique_ptr(unique_ptr &&o) : p(o.p) { o.p = 0; }
    ~unique_ptr() {}
    T *release() { T *q = p; p = 0; return q; }
};
}  // namespace __1
}  // namespace std

namespace art {
class DexFile;
class OatDexFile;
class DexFileContainer;
class Runtime;
enum class VerifyResult { kVerifyNotAttempted, kVerifySucceeded, kVerifyFailed };
class ArtDexFileLoader {
 public:
    const void *vtable;
};
}  // namespace art

typedef std::unique_ptr<art::DexFile> (*open_common_fn)(const uint8_t *, size_t, const uint8_t *, size_t, const std::string &, uint32_t,
                                                        const art::OatDexFile *, bool, bool, std::string *,
                                                        std::unique_ptr<art::DexFileContainer>, art::VerifyResult *);
/* ArtDexFileLoader::Open, a const member function: `this` first, as the ABI passes it. */
typedef std::unique_ptr<const art::DexFile> (*loader_open_fn)(const art::ArtDexFileLoader *, const uint8_t *, size_t, const std::string &, uint32_t,
                                                              const art::OatDexFile *, bool, bool, std::string *);
typedef bool (*verification_fn)(const art::Runtime *);

#if defined(__LP64__)
#define RTLD_DEFAULT ((void *)0)
#define ART_PATH "/system/lib64/libart.so"
#define SZ "m"
#else
#define RTLD_DEFAULT ((void *)0xffffffff)
#define ART_PATH "/system/lib/libart.so"
#define SZ "j"
#endif
#define STRING_REF "RKNSt3__112basic_stringIcNS3_11char_traitsIcEENS3_9allocatorIcEEEE"
static const char k_open_common[] = "_ZN3art13DexFileLoader10OpenCommonEPKh" SZ "S2_" SZ STRING_REF
                                    "jPKNS_10OatDexFileEbbPS9_NS3_10unique_ptrINS_16DexFileContainerENS3_14default_deleteISH_EEEEPNS0_12VerifyResultE";
static const char k_loader_open[] = "_ZNK3art16ArtDexFileLoader4OpenEPKh" SZ STRING_REF "jPKNS_10OatDexFileEbbPS9_";
static const char k_instance[] = "_ZN3art7Runtime9instance_E";
static const char k_verification[] = "_ZNK3art7Runtime21IsVerificationEnabledEv";

typedef struct t_line {
    t_word lo, hi, offset;
    char perms[5];
} t_line;

/* `path`'s lines of /proc/self/maps. */
static int lines_of(const char *path, t_line *out, int cap)
{
    static char text[256 * 1024];
    int fd = open("/proc/self/maps", 0), n = 0;
    ssize_t got, total = 0;
    char *line, *next;
    if (fd < 0) return -1;
    while (total < (ssize_t)sizeof(text) - 1 && (got = read(fd, text + total, sizeof(text) - 1 - total)) > 0) total += got;
    close(fd);
    text[total] = 0;
    for (line = text; *line && n < cap; line = next) {
        char *p = line, *at;
        for (next = line; *next && *next != '\n'; next++) { }
        if (*next) *next++ = 0;
        at = strstr(line, path);
        if (!at || strcmp(at, path) || at[-1] != ' ') continue;
        out[n].lo = (t_word)strtoul(p, &p, 16);
        out[n].hi = (t_word)strtoul(p + 1, &p, 16);
        memcpy(out[n].perms, p + 1, 4);
        out[n].perms[4] = 0;
        out[n].offset = (t_word)strtoul(p + 6, &p, 16);
        n++;
    }
    return n;
}

/* The line of `lines` that holds `p`, with `perm` among its permissions; -1 for none. */
static int line_of(const t_line *lines, int n, size_t p, char perm)
{
    int i;
    for (i = 0; i < n; i++)
        if (p >= lines[i].lo && p < lines[i].hi && (lines[i].perms[0] == perm || lines[i].perms[1] == perm || lines[i].perms[2] == perm)) return i;
    return -1;
}

/* `name`'s value in the DYNSYM of the ELF file `f` of `total` bytes (an exported symbol's); 0 where it has none. */
static size_t dynsym_value(const uint8_t *f, size_t total, const char *name)
{
    size_t shoff, shnum, shentsize, i, k;
#if defined(__LP64__)
    shoff = (size_t)*(const unsigned long long *)(f + 0x28);
    shentsize = *(const unsigned short *)(f + 0x3a);
    shnum = *(const unsigned short *)(f + 0x3c);
#else
    shoff = *(const unsigned *)(f + 0x20);
    shentsize = *(const unsigned short *)(f + 0x2e);
    shnum = *(const unsigned short *)(f + 0x30);
#endif
    if (!shoff || shoff + shnum * shentsize > total) return 0;
    for (i = 0; i < shnum; i++) {
        const uint8_t *sh = f + shoff + i * shentsize, *strs;
        unsigned type = *(const unsigned *)(sh + 4), link = *(const unsigned *)(sh + (sizeof(void *) == 8 ? 0x28 : 0x18));
#if defined(__LP64__)
        size_t off = (size_t)*(const unsigned long long *)(sh + 0x18), size = (size_t)*(const unsigned long long *)(sh + 0x20);
        size_t stroff = link < shnum ? (size_t)*(const unsigned long long *)(f + shoff + link * shentsize + 0x18) : 0;
#else
        size_t off = *(const unsigned *)(sh + 0x10), size = *(const unsigned *)(sh + 0x14);
        size_t stroff = link < shnum ? *(const unsigned *)(f + shoff + link * shentsize + 0x10) : 0;
#endif
        if (type != 11 || !stroff || off + size > total) continue;          /* SHT_DYNSYM */
        strs = f + stroff;
        for (k = sizeof(void *) == 8 ? 24 : 16; k + (sizeof(void *) == 8 ? 24 : 16) <= size; k += sizeof(void *) == 8 ? 24 : 16) {
            const uint8_t *s = f + off + k;
            unsigned nm = *(const unsigned *)s;
#if defined(__LP64__)
            size_t value = (size_t)*(const unsigned long long *)(s + 8);
            unsigned short shndx = *(const unsigned short *)(s + 6);
#else
            size_t value = *(const unsigned *)(s + 4);
            unsigned short shndx = *(const unsigned short *)(s + 14);
#endif
            if (shndx && stroff + nm < total && !strcmp((const char *)strs + nm, name)) return value;
        }
    }
    return 0;
}

/* What the protector found of libart.so: its base and ART's entry points there. */
static size_t g_open_common, g_loader_open, g_instance, g_verification;

static int find_art(t_line *lines, int *nl)
{
    static uint8_t *file;
    static size_t total;
    t_word base = 0;
    int i, fd;
    *nl = lines_of(ART_PATH, lines, 16);
    for (i = 0; i < *nl; i++)
        if (!lines[i].offset && (!base || lines[i].lo < base)) base = lines[i].lo;
    if (*nl <= 0 || !base) return 1;
    if (!file) {
        ssize_t got;
        size_t cap = 1 << 20;
        file = (uint8_t *)malloc(cap);
        fd = file ? open(ART_PATH, 0) : -1;
        if (fd < 0) return 2;
        while (total < cap && (got = read(fd, file + total, cap - total)) > 0) total += (size_t)got;
        close(fd);
    }
    if (total < 64 || memcmp(file, "\177ELF", 4)) return 3;
    g_open_common = dynsym_value(file, total, k_open_common);
    g_loader_open = dynsym_value(file, total, k_loader_open);
    g_instance = dynsym_value(file, total, k_instance);
    g_verification = dynsym_value(file, total, k_verification);
    if (!g_open_common || !g_loader_open || !g_instance || !g_verification) return 4;
    g_open_common += (size_t)base;
    g_loader_open += (size_t)base;
    g_instance += (size_t)base;
    g_verification += (size_t)base;
    return 0;
}

/*
 * ART's entry points where AppGuard finds them, each in a line of the library's of the kind it must be -- the functions in
 * code (r-x), instance_ in data -- dlsym agreeing; instance_ pointing at the Runtime in the library's writable data; and
 * IsVerificationEnabled's code reading verify_ at the offset its first instruction encodes (on 32-bit ARM the ldrb.w whose
 * word AppGuard takes the offset from), false for the runtime's (Megler's runtime verifies no bytecode: verifier::kNone)
 * and true while the byte there says kEnable. 0, or the step that failed.
 */
EXPORT int t_art_symbols(void)
{
    t_line lines[16];
    int nl = 0, r = find_art(lines, &nl);
    const art::Runtime *runtime;
    size_t offset = 0, code = g_verification & ~(size_t)1;
    verification_fn enabled = (verification_fn)g_verification;
    void *handle;
    if (r) return r;
    if (line_of(lines, nl, g_open_common & ~(size_t)1, 'x') < 0 || line_of(lines, nl, g_loader_open & ~(size_t)1, 'x') < 0 ||
        line_of(lines, nl, code, 'x') < 0)
        return 5;
    if (line_of(lines, nl, g_instance, 'x') >= 0 || line_of(lines, nl, g_instance, 'r') < 0) return 6;
    /* (Not a library an app may open, as on Android 9, whose namespaces keep it from an app's; dlsym's default search finds
       the entry points where it finds them at all where the file says.) */
    if (dlopen("libart.so", 0)) return 7;
    handle = dlsym(RTLD_DEFAULT, k_open_common);
    if (handle && (size_t)handle != g_open_common) return 7;
    runtime = *(const art::Runtime *const *)g_instance;
    if (!runtime || line_of(lines, nl, (size_t)runtime, 'w') < 0) return 8;
#if defined(__arm__)
    {
        const unsigned short *op = (const unsigned short *)code;
        unsigned word = op[0] | ((unsigned)op[1] << 16);
        if (op[0] != 0xf890 || (op[1] >> 12) != 0 || word < 0x02010000u || word > 0x03ffffffu) return 9;   /* ldrb.w r0, [r0, #imm12] */
        offset = op[1] & 0xfff;
    }
#elif defined(__aarch64__)
    {
        unsigned word = *(const unsigned *)code;
        if ((word & 0xffc003e0u) != 0x39400000u) return 9;                                             /* ldrb wN, [x0, #imm12] */
        offset = (word >> 10) & 0xfff;
    }
#elif defined(__x86_64__)
    {
        const uint8_t *op = (const uint8_t *)code;
        if (op[0] != 0x8a || op[1] != 0x87) return 9;                                                   /* movb off32(%rdi), %al */
        offset = *(const unsigned *)(op + 2);
    }
#else
    {
        const uint8_t *op = (const uint8_t *)code;
        if (memcmp(op, "\x8b\x44\x24\x04\x8a\x80", 6)) return 9;                                       /* movl 4(%esp), %eax; movb off32(%eax), %al */
        offset = *(const unsigned *)(op + 6);
    }
#endif
    if (offset < 0x100 || offset >= 0x1000 || line_of(lines, nl, (size_t)runtime + offset, 'w') < 0) return 10;
    if (enabled(runtime) || ((const uint8_t *)runtime)[offset] != 0) return 11;
    ((uint8_t *)runtime)[offset] = 1;
    r = enabled(runtime) ? 0 : 12;
    ((uint8_t *)runtime)[offset] = 0;
    return r;
}

/* ------------------------------------------------------------------------------------------------ the hook on OpenCommon */

static void code_flush(uint8_t *start, uint8_t *end)
{
#if defined(__arm__)
    void *libc = dlopen("libc.so", 0);
    int (*flush)(long, long, long) = libc ? (int (*)(long, long, long))dlsym(libc, "cacheflush") : 0;
    if (flush) flush((long)start, (long)end, 0);
#elif defined(__aarch64__)
    uint8_t *p;
    for (p = (uint8_t *)((size_t)start & ~(size_t)63); p < end; p += 64) __asm__ volatile("dc cvau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish" : : : "memory");
    for (p = (uint8_t *)((size_t)start & ~(size_t)63); p < end; p += 64) __asm__ volatile("ic ivau, %0" : : "r"(p) : "memory");
    __asm__ volatile("dsb ish\n isb" : : : "memory");
#else
    (void)start;
    (void)end;
#endif
}

/* The jump to `to` a hook writes at `at` (`thumb`: Thumb state, `to` with its bit); its length. */
static size_t code_jump(uint8_t *at, size_t to, int thumb)
{
#if defined(__arm__)
    unsigned op = 0xe51ff004u;                                      /* ldr pc, [pc, #-4] */
    unsigned short op16[2] = { 0xf8df, 0xf000 };                    /* ldr.w pc, [pc, #0] */
    unsigned addr = (unsigned)to;
    if (thumb) memcpy(at, op16, 4);
    else memcpy(at, &op, 4);
    memcpy(at + 4, &addr, 4);
    return 8;
#elif defined(__aarch64__)
    static const unsigned op[2] = { 0x58000051u, 0xd61f0220u };     /* ldr x17, #8; br x17; the address after them */
    (void)thumb;
    memcpy(at, op, 8);
    memcpy(at + 8, &to, 8);
    return 16;
#elif defined(__x86_64__)
    (void)thumb;
    at[0] = 0xff;                                                   /* jmp *0(%rip), the address after it */
    at[1] = 0x25;
    memset(at + 2, 0, 4);
    memcpy(at + 6, &to, 8);
    return 14;
#else
    int rel = (int)(to - ((size_t)at + 5));                         /* jmp rel32 */
    (void)thumb;
    at[0] = 0xe9;
    memcpy(at + 1, &rel, 4);
    return 5;
#endif
}

static open_common_fn g_original;
static uint8_t *g_tramp, g_saved[16];
static size_t g_hooked_n;
static int g_calls, g_deciphered, g_key;
static char g_location[128];
static size_t g_size;
static uint32_t g_checksum;
static const uint8_t *g_plain;
static const art::DexFile *g_returned;

static const char *string_data(const std::string &s, size_t *length)
{
    if (s.words[0] & 1) {
        *length = s.words[1];
        return (const char *)s.words[2];
    }
    *length = (size_t)((const uint8_t *)&s)[0] >> 1;
    return (const char *)&s + 1;
}

static std::unique_ptr<art::DexFile> open_common_hook(const uint8_t *base, size_t size, const uint8_t *data_base, size_t data_size,
                                                      const std::string &location, uint32_t checksum, const art::OatDexFile *oat,
                                                      bool verify, bool verify_checksum, std::string *error_msg,
                                                      std::unique_ptr<art::DexFileContainer> container, art::VerifyResult *verify_result)
{
    size_t n = 0, i;
    const char *name = string_data(location, &n);
    g_calls++;
    if (n >= sizeof(g_location)) n = sizeof(g_location) - 1;
    memcpy(g_location, name, n);
    g_location[n] = 0;
    g_size = size;
    g_checksum = checksum;
    /* Enciphered by the key: deciphered into a buffer of the hook's own (kept, as the DEX file is), opened in their place. */
    if (g_key && size >= 0x70 && base[0] == ('d' ^ g_key) && base[1] == ('e' ^ g_key) && base[2] == ('x' ^ g_key) && base[3] == ('\n' ^ g_key)) {
        uint8_t *plain = (uint8_t *)malloc(size);
        if (plain) {
            for (i = 0; i < size; i++) plain[i] = (uint8_t)(base[i] ^ g_key);
            base = plain;
            if (data_base) data_base = plain;
            g_plain = plain;
            g_deciphered++;
        }
    }
    std::unique_ptr<art::DexFile> d = g_original(base, size, data_base, data_size, location, checksum, oat, verify, verify_checksum, error_msg,
                                                 static_cast<std::unique_ptr<art::DexFileContainer> &&>(container), verify_result);
    g_returned = d.p;
    return d;
}

/*
 * OpenCommon hooked as AppGuard hooks it, with `key` the byte its enciphered DEX files are XORed with (0: none): found in the
 * file (t_art_symbols' way), its first instructions copied to a trampoline that jumps back past them, the page made
 * writable by mprotect, the jump to the hook written. The counts begin again. 0, or the step.
 */
EXPORT int t_art_hook(int key)
{
    t_line lines[16];
    int nl = 0, thumb = 0;
    uint8_t *code, jump[16];
    void *page;
    if (g_hooked_n) return 1;
    if (find_art(lines, &nl)) return 2;
#if defined(__arm__)
    thumb = (int)(g_open_common & 1);
#endif
    code = (uint8_t *)(g_open_common & ~(size_t)1);
    page = (void *)((size_t)code & ~(size_t)4095);
    g_hooked_n = code_jump(jump, (size_t)open_common_hook, thumb);
    if (((size_t)code & 4095) + g_hooked_n > 4096 || (thumb && ((size_t)code & 3))) return 3;
    g_tramp = (uint8_t *)mmap(0, 4096, 3, 0x22, -1, 0);
    if (g_tramp == (uint8_t *)-1) return 4;
    memcpy(g_saved, code, g_hooked_n);
    memcpy(g_tramp, g_saved, g_hooked_n);
    code_jump(g_tramp + g_hooked_n, ((size_t)(code + g_hooked_n)) | (size_t)thumb, thumb);
    code_flush(g_tramp, g_tramp + 32);
    if (mprotect(g_tramp, 4096, 5)) return 5;
    g_original = (open_common_fn)((size_t)g_tramp | (size_t)thumb);
    g_key = key;
    g_calls = g_deciphered = 0;
    g_plain = 0;
    g_returned = 0;
    g_location[0] = 0;
    if (mprotect(page, 4096, 7)) return 6;
    memcpy(code, jump, g_hooked_n);
    code_flush(code, code + g_hooked_n);
    return mprotect(page, 4096, 5) ? 7 : 0;
}

/* The hook taken off, the code put back as the file has it. 0, or the step. */
EXPORT int t_art_unhook(void)
{
    uint8_t *code = (uint8_t *)(g_open_common & ~(size_t)1);
    void *page = (void *)((size_t)code & ~(size_t)4095);
    if (!g_hooked_n) return 1;
    if (mprotect(page, 4096, 7)) return 2;
    memcpy(code, g_saved, g_hooked_n);
    code_flush(code, code + g_hooked_n);
    if (mprotect(page, 4096, 5)) return 3;
    munmap(g_tramp, 4096);
    g_hooked_n = 0;
    return 0;
}

/* What the hook saw: its calls, and of the last its location, size and checksum, whether it deciphered, and what it handed back. */
EXPORT int t_art_calls(void) { return g_calls; }
EXPORT const char *t_art_location(void) { return g_location; }
EXPORT size_t t_art_size(void) { return g_size; }
EXPORT unsigned t_art_checksum(void) { return g_checksum; }
EXPORT int t_art_deciphered(void) { return g_deciphered; }
EXPORT const void *t_art_plain(void) { return g_plain; }
EXPORT const void *t_art_returned(void) { return g_returned; }

/*
 * ArtDexFileLoader::Open called as an app's code calls it, at the address the file gave, on a loader of its own: the
 * art::DexFile it hands back (whose bytes the caller checks), or NULL. Through OpenCommon, as ART 9's, so the hook sees it.
 */
EXPORT const void *t_art_loader_open(const void *base, size_t size, const char *location)
{
    t_line lines[16];
    int nl = 0;
    std::string name, error;
    art::ArtDexFileLoader loader;
    size_t n = strlen(location);
    if (find_art(lines, &nl)) return 0;
    loader.vtable = 0;
    name.words[0] = (n + 16) | 1;
    name.words[1] = n;
    name.words[2] = (size_t)location;
    error.words[0] = error.words[1] = error.words[2] = 0;
    return ((loader_open_fn)g_loader_open)(&loader, (const uint8_t *)base, size, name, 0, 0, true, true, &error).release();
}
