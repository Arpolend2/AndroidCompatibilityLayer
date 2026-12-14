#include "../nfc_apdu.h"
#include <cstdio>

static void check(bool condition, const char *description)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}

int main()
{
    AuroraNfc::Apdu apdu;
    check(AuroraNfc::parseShortApdu(QByteArray::fromHex("00a40400"), &apdu) &&
          apdu.cla == 0 && apdu.ins == 0xa4 && apdu.data.isEmpty() && apdu.le == 0, "case 1");
    check(AuroraNfc::parseShortApdu(QByteArray::fromHex("00b0000000"), &apdu) && apdu.le == 256, "case 2");
    check(AuroraNfc::parseShortApdu(QByteArray::fromHex("00a4040002aabb"), &apdu) &&
          apdu.data == QByteArray::fromHex("aabb") && apdu.le == 0, "case 3");
    check(AuroraNfc::parseShortApdu(QByteArray::fromHex("00a4040002aabb00"), &apdu) &&
          apdu.data == QByteArray::fromHex("aabb") && apdu.le == 256, "case 4");
    check(!AuroraNfc::parseShortApdu(QByteArray::fromHex("00a4040002aa"), &apdu), "truncated data");
    check(!AuroraNfc::parseShortApdu(QByteArray::fromHex("00a40400000001ff"), &apdu), "extended length");
    check(!AuroraNfc::parseShortApdu(QByteArray::fromHex("00a4"), &apdu), "truncated header");
    return 0;
}
