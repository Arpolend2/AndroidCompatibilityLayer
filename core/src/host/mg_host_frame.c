#include "mg_host.h"

void mg_host_frame_bgra(u8 *out, const u8 *source, int width, int height, bool source_bgra)
{
    const size_t row = (size_t)width * 4;
    int y;

    for (y = 0; y < height; y++) {
        const u8 *from = source + (size_t)(height - 1 - y) * row;
        u8 *to = out + (size_t)y * row;
        int x;

        if (source_bgra) {
            memcpy(to, from, row);
            for (x = 0; x < width; x++) to[(size_t)x * 4 + 3] = 0xff;
        } else {
            for (x = 0; x < width; x++, from += 4, to += 4) {
                to[0] = from[2];
                to[1] = from[1];
                to[2] = from[0];
                to[3] = 0xff;
            }
        }
    }
}
