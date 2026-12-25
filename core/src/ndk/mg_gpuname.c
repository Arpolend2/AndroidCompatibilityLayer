/*
 * What an app is told of the graphics processor (mg_gpuname.h; docs/ARCHITECTURE.md, "What an app is told of the graphics
 * processor").
 *
 * A game chooses its detail, its shaders and its driver's workarounds by the name OpenGL ES gives the graphics processor,
 * and its tables of devices are written for the names Android's drivers give. Under Megler that name was the host's:
 * ANGLE's "ANGLE (Qualcomm, Qualcomm Adreno 530 (0x46363432) Direct3D11 vs_5_0 ps_5_0, D3D11-11.18.1052.29)" on the HP
 * Elite x3, which World of Tanks Blitz logged as its GPU model and placed in its Medium tier as one it did not know, and
 * Mesa's "FD530" by "freedreno". Android on the same Snapdragon 820 says "Adreno (TM) 530" by "Qualcomm"; so does Megler
 * now, for every app's code but Chromium's.
 */
#include "mg_gpuname.h"

#include <stdio.h>
#include <string.h>

#include "../host/mg_host.h"
#include "../mg_core.h"

#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01

static bool starts(const char *s, const char *prefix) { return !strncmp(s, prefix, strlen(prefix)); }

/* `n` characters of `from`, without the spaces at either end, into `out` (always ended). */
static void copy_trimmed(const char *from, size_t n, char *out, size_t size)
{
    while (n && *from == ' ') {
        from++;
        n--;
    }
    while (n && from[n - 1] == ' ') n--;
    if (!size) return;
    if (n >= size) n = size - 1;
    memcpy(out, from, n);
    out[n] = 0;
}

/* The length of a model's name at `p`: letters, digits and dashes with a digit among them ("530", "X1-85"; not "GPU"). */
static size_t model_at(const char *p)
{
    size_t n = 0;
    bool digit = false;
    while ((p[n] >= '0' && p[n] <= '9') || (p[n] >= 'A' && p[n] <= 'Z') || (p[n] >= 'a' && p[n] <= 'z') || p[n] == '-') {
        if (p[n] >= '0' && p[n] <= '9') digit = true;
        n++;
    }
    return digit ? n : 0;
}

/*
 * A Snapdragon X's Adreno by the chip's part number, where Windows' name of it has no model ("Snapdragon(R) X Elite -
 * X1E78100 - Qualcomm(R) Adreno(TM) GPU", as some of its drivers name it; others say "Qualcomm(R) Adreno(TM) X1-85 GPU"):
 * the X Elite's (X1E) and the ten-core X Plus's (X1P-6x) graphics processor is the Adreno X1-85, the eight-core X Plus's
 * (X1P-4x) and the Snapdragon X's (X1-26) the X1-45. NULL for any other.
 */
static const char *snapdragon_x_model(const char *name)
{
    const char *p;
    if (strstr(name, "X1E")) return "X1-85";
    if ((p = strstr(name, "X1P")) != NULL) {
        p += 3;
        if (*p == '-') p++;
        if (*p >= '6' && *p <= '9') return "X1-85";
        if (*p >= '0' && *p <= '5') return "X1-45";
        return NULL;
    }
    if (strstr(name, "X1-26") || strstr(name, "X126")) return "X1-45";
    return NULL;
}

/*
 * The model of an Adreno a name has "Adreno" in: "530" of Windows 10 Mobile's "Qualcomm Adreno 530", of a PC's
 * "Qualcomm(R) Adreno(TM) 690 GPU" and of Android's own "Adreno (TM) 530"; "X1-85" of "Qualcomm(R) Adreno(TM) X1-85 GPU".
 */
static bool adreno_model(const char *name, char *model, size_t size)
{
    const char *p = strstr(name, "Adreno"), *x;
    size_t n;
    if (!p) return false;
    p += 6;
    for (;;) {
        while (*p == ' ') p++;
        if (starts(p, "(TM)") || starts(p, "(tm)")) p += 4;
        else if (starts(p, "(R)")) p += 3;
        else if (starts(p, "\xE2\x84\xA2")) p += 3;     /* the trade mark sign, in UTF-8 */
        else break;
    }
    n = model_at(p);
    if (n) {
        copy_trimmed(p, n, model, size);
        return true;
    }
    x = snapdragon_x_model(name);
    if (!x) return false;
    mg_strlcpy(model, x, size);
    return true;
}

/* Mesa's freedreno names an Adreno "FD" and its model: "FD530" (the HP Elite x3's), "FD430", "FD304". */
static bool freedreno_model(const char *renderer, const char *vendor, char *model, size_t size)
{
    const char *p;
    size_t n;
    if (renderer[0] != 'F' || renderer[1] != 'D' || (vendor && *vendor && !strstr(vendor, "freedreno"))) return false;
    p = renderer + 2;
    if (*p == ' ') p++;
    n = model_at(p);
    if (!n || (p[n] && p[n] != ' ')) return false;
    copy_trimmed(p, n, model, size);
    return true;
}

/*
 * What ANGLE's GL_RENDERER says of the adapter: its vendor and Windows' name of it, out of "ANGLE (<vendor>, <name>
 * (0x<device id>) Direct3D11 vs_5_0 ps_5_0, D3D11-<driver>)" as ANGLE writes it now, or of "ANGLE (<name> Direct3D11
 * vs_5_0 ps_5_0)" as it did before it named the vendor (`vendor` empty). False for any other renderer.
 */
static bool angle_parts(const char *renderer, char *vendor, size_t vendor_size, char *name, size_t name_size)
{
    const char *p, *comma, *end, *device;
    if (!starts(renderer, "ANGLE (")) return false;
    p = renderer + 7;
    end = strstr(p, " Direct3D");
    comma = strstr(p, ", ");
    vendor[0] = 0;
    if (comma && (!end || comma < end)) {
        copy_trimmed(p, (size_t)(comma - p), vendor, vendor_size);
        p = comma + 2;
        end = strstr(p, " Direct3D");
    }
    if (!end) end = strstr(p, ", ");
    if (!end) end = strrchr(p, ')');
    if (!end) end = p + strlen(p);
    device = strstr(p, " (0x");
    if (device && device < end) end = device;
    copy_trimmed(p, (size_t)(end - p), name, name_size);
    return name[0] != 0;
}

/*
 * The vendor as its own drivers name themselves to OpenGL on Android and Linux, by ANGLE's name of the vendor or by the
 * start of the adapter's name: Mesa's Intel and AMD drivers say "Intel" and "AMD", NVIDIA's own "NVIDIA Corporation".
 */
static const char *android_vendor(const char *token, const char *name)
{
    static const struct { const char *host, *told; } k[] = {
        { "Qualcomm", "Qualcomm" }, { "Snapdragon", "Qualcomm" }, { "Intel", "Intel" }, { "NVIDIA", "NVIDIA Corporation" },
        { "AMD", "AMD" }, { "ATI", "AMD" }, { "Radeon", "AMD" }, { "Microsoft", "Microsoft" },
    };
    size_t i;
    for (i = 0; token[0] && i < MG_COUNT(k); i++)
        if (!strcmp(token, k[i].host)) return k[i].told;
    for (i = 0; i < MG_COUNT(k); i++)
        if (starts(name, k[i].host)) return k[i].told;
    return NULL;
}

bool mg_gpu_android_name(const char *renderer, const char *vendor, char *out_renderer, size_t renderer_size, char *out_vendor,
                         size_t vendor_size)
{
    char token[64], name[192], model[32];
    const char *told;
    bool angle;
    if (!renderer || !*renderer || !renderer_size || !vendor_size) return false;
    angle = angle_parts(renderer, token, sizeof(token), name, sizeof(name));
    if (!angle) {
        token[0] = 0;
        mg_strlcpy(name, renderer, sizeof(name));
    }
    /* Qualcomm's Android driver: "Adreno (TM) " and the model, by "Qualcomm", for every Adreno. */
    if (adreno_model(name, model, sizeof(model)) || (!angle && freedreno_model(renderer, vendor, model, sizeof(model)))) {
        snprintf(out_renderer, renderer_size, "Adreno (TM) %s", model);
        mg_strlcpy(out_vendor, "Qualcomm", vendor_size);
        return true;
    }
    /* Anyone else's: the adapter's name, by its vendor (ANGLE's word for one not in the list; the host's, for one ANGLE does not know). */
    told = android_vendor(token, name);
    if (!told && angle && token[0] && !starts(token, "Unknown")) told = token;
    if (!told && angle && vendor && *vendor) told = vendor;
    if (!told) return false;
    mg_strlcpy(out_renderer, name, renderer_size);
    mg_strlcpy(out_vendor, told, vendor_size);
    return true;
}

/* ------------------------------------------------------------ what is told */

/* What apps are told for one host's GL_RENDERER: kept for the process's life, as the app may keep the text it was given. */
typedef struct told {
    char *host;
    char renderer[128], vendor[64];
    bool android;                      /* false: Android has no name known here for it, and the host's strings are told */
} told;

static told g_told[16];
static int g_told_count;
static mg_lock g_lock = MG_LOCK_INIT;
static volatile i32 g_host_names = -1;  /* the flag gpu-host-name: -1 not read yet */

/* The flag gpu-host-name, read once (said once when on), and the flag that is no more said if it is still there. */
static bool host_names(void)
{
    if (g_host_names >= 0) return g_host_names > 0;
    mg_lock_acquire(&g_lock);
    if (g_host_names < 0) {
        const bool on = mg_flag("gpu-host-name");
        if (on)
            mg_info("gl: the flag gpu-host-name: this app is told of the graphics processor as the host's OpenGL ES names it "
                    "(GL_RENDERER, GL_VENDOR, EGL_VENDOR), not as Android does");
        if (mg_flag("device-midrange-gpu"))
            mg_info("gl: the flag device-midrange-gpu is no more: an app is told of the graphics processor it runs on (device-midrange "
                    "still names a Moto G5 Plus in Build and the system properties)");
        g_host_names = on ? 1 : 0;
    }
    mg_lock_release(&g_lock);
    return g_host_names > 0;
}

/* What is told for the host's GL_RENDERER `renderer` (its GL_VENDOR `vendor`, or asked of `get`): worked out once. */
static const told *told_for(const char *renderer, const char *vendor, const u8 *(*get)(u32 name))
{
    told *t = NULL;
    int i;
    mg_lock_acquire(&g_lock);
    for (i = 0; i < g_told_count && !t; i++)
        if (!strcmp(g_told[i].host, renderer)) t = &g_told[i];
    if (!t && g_told_count < (int)MG_COUNT(g_told)) {
        char *copy = mg_strdup(renderer);
        if (copy) {
            if (!vendor && get) vendor = (const char *)get(GL_VENDOR);
            t = &g_told[g_told_count++];
            t->host = copy;
            t->android = mg_gpu_android_name(renderer, vendor, t->renderer, sizeof(t->renderer), t->vendor, sizeof(t->vendor));
            if (t->android)
                mg_info("gl: apps are told of \"%s\" by \"%s\", as Android names this graphics processor (the host's OpenGL ES says \"%s\" by \"%s\"; "
                        "GL_VERSION and the shading language's version are its own); Chromium's code is told the host's, and so is an app with the "
                        "flag gpu-host-name",
                        t->renderer, t->vendor, renderer, vendor ? vendor : "(nobody)");
            else
                mg_info("gl: apps are told of the graphics processor as the host's OpenGL ES names it, \"%s\" by \"%s\": no name of Android's is "
                        "known here for it",
                        renderer, vendor ? vendor : "(nobody)");
        }
    }
    mg_lock_release(&g_lock);
    return t;
}

const u8 *mg_gpu_told(u32 name, const u8 *host, const u8 *(*get)(u32 name))
{
    const told *t;
    const char *renderer;
    if (!host || (name != GL_RENDERER && name != GL_VENDOR) || host_names()) return host;
    renderer = name == GL_RENDERER ? (const char *)host : get ? (const char *)get(GL_RENDERER) : NULL;
    if (!renderer) return host;
    t = told_for(renderer, name == GL_VENDOR ? (const char *)host : NULL, get);
    if (!t || !t->android) return host;
    return (const u8 *)(name == GL_RENDERER ? t->renderer : t->vendor);
}

const char *mg_gpu_told_egl_vendor(const char *host)
{
    /* (Android's EGL loader answers EGL_VENDOR itself, the same on every device: frameworks/native's egl_display.cpp.) */
    return !host || host_names() ? host : "Android";
}

bool mg_gpu_told_to_library(const char *name)
{
    static const char *const k_chromium[] = { "libwebviewchromium", "libmonochrome", "libchrome.so" };
    const char *base, *p;
    size_t i;
    if (!name) return true;
    for (base = p = name; *p; p++)
        if (*p == '/' || *p == '\\' || *p == '!') base = p + 1;
    for (i = 0; i < MG_COUNT(k_chromium); i++)
        if (starts(base, k_chromium[i])) return false;
    return true;
}

void mg_gpu_forget(void) { g_host_names = -1; }
