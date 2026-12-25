#ifndef MG_HOST_NAMES_H
#define MG_HOST_NAMES_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

/* The shared UTF-8 spelling of Windows paths, used by both the host and the translated host bridge.
 * The encoder needs a destination of at least 3 * strlen(path) + 1 bytes. */
static bool same3(const char *s, const char *upper)
{
    int i;
    for (i = 0; i < 3; i++)
        if ((s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32 : s[i]) != upper[i]) return false;
    return true;
}

/* CON, PRN, AUX, NUL, COM0-9, LPT0-9: what comes before the first dot, without the spaces at its end, in any case. */
static bool device_name(const char *s, size_t n)
{
    size_t stem = 0;
    while (stem < n && s[stem] != '.') stem++;
    while (stem > 0 && s[stem - 1] == ' ') stem--;
    if (stem == 3) return same3(s, "CON") || same3(s, "PRN") || same3(s, "AUX") || same3(s, "NUL");
    if ((stem == 6 || stem == 7) && same3(s, "CON")) {
        const char a = s[3] | 32, b = s[4] | 32;
        if (stem == 6 && a == 'i' && b == 'n' && s[5] == '$') return true;
        if (stem == 7 && a == 'o' && b == 'u' && (s[5] | 32) == 't' && s[6] == '$') return true;
    }
    if (stem == 5 && (same3(s, "COM") || same3(s, "LPT")) && (unsigned char)s[3] == 0xC2) {
        const unsigned char digit = (unsigned char)s[4];
        if (digit == 0xB9 || digit == 0xB2 || digit == 0xB3) return true;
    }
    return stem == 4 && (same3(s, "COM") || same3(s, "LPT")) && s[3] >= '0' && s[3] <= '9';
}

static bool refused_char(unsigned char c, bool backslash)
{
    return (c >= 1 && c < 32) || c == '<' || c == '>' || c == ':' || c == '"' || c == '|' || c == '?' || c == '*' || (backslash && c == '\\');
}

static bool is_sep(char c, bool host) { return c == '/' || (host && c == '\\'); }

static inline void mg_encode_host_name(char *out, const char *path, bool host)
{
    size_t n = strlen(path), i = 0, start, len, k;


    char *o = out;
    if (host) {
        /* What names a place to Windows, not a file: \\?\ or \\.\, then a drive's letter and colon. */
        if (n >= 4 && is_sep(path[0], true) && is_sep(path[1], true) && (path[2] == '?' || path[2] == '.') && is_sep(path[3], true)) i = 4;
        if (n >= i + 2 && ((path[i] >= 'A' && path[i] <= 'Z') || (path[i] >= 'a' && path[i] <= 'z')) && path[i + 1] == ':' && (n == i + 2 || is_sep(path[i + 2], true)))
            i += 2;
        memcpy(o, path, i);
        o += i;
    }
    while (i <= n) {
        const char *s;
        bool dots, device;
        start = i;
        while (i < n && !is_sep(path[i], host)) i++;
        s = path + start;
        len = i - start;
        dots = (len == 1 && s[0] == '.') || (len == 2 && s[0] == '.' && s[1] == '.');
        device = !dots && len && device_name(s, len);
        for (k = 0; k < len; k++) {
            unsigned char c = (unsigned char)s[k];
            if (!dots && ((k == 0 && device) || refused_char(c, !host) || (k == len - 1 && (c == '.' || c == ' ')))) {
                unsigned cp = 0xF000u + c;
                *o++ = (char)0xEF;
                *o++ = (char)(0x80 | ((cp >> 6) & 0x3F));
                *o++ = (char)(0x80 | (cp & 0x3F));
            } else {
                *o++ = (char)c;
            }
        }
        if (i < n) *o++ = path[i];
        i++;
    }
    *o = 0;

}

static inline void mg_decode_host_name(char *name)
{
    char *r = name, *w = name;
    while (*r) {
        unsigned char a = (unsigned char)r[0], b = (unsigned char)r[1], c = b ? (unsigned char)r[2] : 0;
        if (a == 0xEF && (b == 0x80 || b == 0x81) && (c & 0xC0) == 0x80) {
            unsigned v = ((unsigned)(b & 0x3F) << 6) | (c & 0x3Fu);
            if (v >= 1 && v < 0x80) {
                *w++ = (char)v;
                r += 3;
                continue;
            }
        }
        *w++ = *r++;
    }
    *w = 0;
}

#endif
