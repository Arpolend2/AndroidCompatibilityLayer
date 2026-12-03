extern "C" {
#include "../../core/src/apk/mg_icon.h"
}

#include <QByteArray>
#include <QFile>
#include <QImage>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" void *mg_alloc(size_t n) { return std::calloc(1, n); }
extern "C" void *mg_realloc(void *p, size_t n) { return std::realloc(p, n); }
extern "C" size_t mg_strlcpy(char *dst, const char *src, size_t cap)
{
    const size_t n = std::strlen(src);
    if (cap) {
        const size_t copy = n < cap - 1 ? n : cap - 1;
        std::memcpy(dst, src, copy);
        dst[copy] = 0;
    }
    return n;
}
extern "C" bool mg_webp_size(const void *, size_t, int *, int *) { return false; }
extern "C" bool mg_webp_decode(const void *, size_t, void *, int, int, int) { return false; }

static void check(bool result, const char *message)
{
    if (!result) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static void put16(QByteArray &data, int offset, unsigned value)
{
    data[offset] = char(value);
    data[offset + 1] = char(value >> 8);
}

static void put32(QByteArray &data, int offset, unsigned value)
{
    for (int i = 0; i < 4; ++i) data[offset + i] = char(value >> (i * 8));
}

static QByteArray element(unsigned tag, bool hasColor = false, unsigned color = 0)
{
    QByteArray node(hasColor ? 56 : 36, 0);
    put16(node, 0, 0x0102); put16(node, 2, 16); put32(node, 4, node.size());
    put32(node, 20, tag);
    put16(node, 24, 20); put16(node, 26, 20); put16(node, 28, hasColor ? 1 : 0);
    if (hasColor) {
        put32(node, 40, 3);
        put16(node, 48, 8);
        node[51] = char(0x1c);
        put32(node, 52, color);
    }
    return node;
}

static QByteArray endElement()
{
    QByteArray end(24, 0);
    put16(end, 0, 0x0103); put16(end, 2, 16); put32(end, 4, end.size());
    return end;
}

static QByteArray fixture(bool adaptive, bool foreground)
{
    const char *strings[] = {"adaptive-icon", "background", "foreground", "drawable", "vector"};
    QByteArray pool(28 + 5 * 4, 0), encoded;
    for (int i = 0; i < 5; ++i) {
        put32(pool, 28 + i * 4, encoded.size());
        const int length = int(std::strlen(strings[i]));
        encoded.append(char(length)); encoded.append(char(length));
        encoded.append(strings[i]); encoded.append(char(0));
    }
    pool.append(encoded);
    while (pool.size() % 4) pool.append(char(0));
    put16(pool, 0, 1); put16(pool, 2, 28); put32(pool, 4, pool.size());
    put32(pool, 8, 5); put32(pool, 16, 0x100); put32(pool, 20, 48);
    QByteArray map(8 + 4 * 4, 0);
    put16(map, 0, 0x0180); put16(map, 2, 8); put32(map, 4, map.size());
    put32(map, 8 + 3 * 4, 0x01010199);
    QByteArray result(8, 0);
    result += pool; result += map;
    result += element(adaptive ? 0 : 4);
    result += element(1, true, 0xff20a050); result += endElement();
    if (foreground) { result += element(2, true, 0xffe02030); result += endElement(); }
    result += endElement();
    put16(result, 0, 3); put16(result, 2, 8); put32(result, 4, result.size());
    return result;
}

static u8 *readFixture(void *user, const char *, size_t *size)
{
    const QByteArray &bytes = *static_cast<QByteArray *>(user);
    *size = size_t(bytes.size());
    u8 *copy = static_cast<u8 *>(mg_alloc(*size));
    std::memcpy(copy, bytes.constData(), *size);
    return copy;
}

static bool noResources(void *, u32, u8 *, u32 *, char *, size_t) { return false; }

static QImage layer(mg_icon_src &src, bool foreground)
{
    size_t size = 0;
    u8 *data = mg_icon_adaptive_layer_png(&src, "icon.xml", 64, foreground, &size);
    if (!data) return QImage();
    const QImage image = QImage::fromData(data, int(size), "PNG");
    std::free(data);
    return image;
}

int main(int argc, char **argv)
{
    QByteArray xml = fixture(true, true);
    if (argc >= 2) {
        if (argc == 3) xml = fixture(true, false);
        QFile file(QString::fromLocal8Bit(argv[1]));
        check(file.open(QIODevice::WriteOnly) && file.write(xml) == xml.size(), "write fixture");
        return 0;
    }
    mg_icon_src src = {readFixture, noResources, &xml};
    QImage fg = layer(src, true), bg = layer(src, false);
    check(fg.size() == QSize(64, 64) && bg.size() == QSize(64, 64), "both layers decoded");
    check(fg.pixelColor(32, 32) == QColor(224, 32, 48), "foreground isolated");
    check(bg.pixelColor(32, 32) == QColor(32, 160, 80), "background isolated");
    check(bg.pixelColor(0, 0).alpha() == 255, "adaptive layers have no Android mask");
    u8 *original = mg_icon_rgba(&src, "icon.xml", 64);
    check(original && original[3] < 255, "ordinary icon retains Android mask");
    std::free(original);
    xml = fixture(true, false);
    check(layer(src, true).isNull() && !layer(src, false).isNull(), "missing foreground rejected");
    xml = fixture(false, true);
    check(layer(src, true).isNull() && layer(src, false).isNull(), "non-adaptive drawable rejected");
    std::puts("rpm_icon_layers_test passed");
    return 0;
}
