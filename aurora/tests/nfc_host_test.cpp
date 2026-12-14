#include "../nfc_host.h"
#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <QThread>
#include <cstdio>
#include <cstdlib>

extern "C" void megler_nfc_push(const megler_nfc_event *) {}

static void check(bool condition, const char *description)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}

class NfcdMock : public QDBusVirtualObject {
public:
    bool enabled = true;
    bool powered = false;
    bool present = true;
    bool failTransmit = false;
    bool type2 = false;
    bool locked = false;
    bool delayMode = false;
    bool failMode = false;
    bool acquired = false;
    int hostRegistrations = 0;
    int dataWrites = 0;
    int failWriteNumber = 0;
    QByteArray type2Data = QByteArray::fromHex("0305d101015458fe") + QByteArray(40, char(0));
    int modeRequests = 0;
    int modeReleases = 0;
    QVariantList lastApdu;

    QString introspect(const QString &) const override { return QString(); }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override {
        const QString iface = message.interface();
        const QString method = message.member();
        QVariantList result;
        if (iface == QLatin1String("org.sailfishos.nfc.Daemon") && method == QLatin1String("GetAdapters")) {
            QList<QDBusObjectPath> list;
            list << QDBusObjectPath(QStringLiteral("/nfc0"));
            result << QVariant::fromValue(list);
        } else if (iface == QLatin1String("org.sailfishos.nfc.Daemon") && method == QLatin1String("RequestMode")) {
            ++modeRequests;
            if (failMode) {
                bus.send(message.createErrorReply(QStringLiteral("org.freedesktop.DBus.Error.AccessDenied"), QStringLiteral("denied")));
                return true;
            }
            if (delayMode) {
                message.setDelayedReply(true);
                QTimer::singleShot(150, [message, bus]() { bus.send(message.createReply(QVariantList() << uint(1))); });
                return true;
            }
            result << uint(1);
        } else if (iface == QLatin1String("org.sailfishos.nfc.Daemon") && method == QLatin1String("ReleaseMode")) {
            ++modeReleases;
        } else if (iface == QLatin1String("org.sailfishos.nfc.Daemon") &&
                   (method == QLatin1String("RegisterLocalHostService") ||
                    method == QLatin1String("RegisterLocalHostApp"))) {
            ++hostRegistrations;
        } else if (iface == QLatin1String("org.sailfishos.nfc.Adapter") && method == QLatin1String("GetAll2")) {
            QList<QDBusObjectPath> tags;
            if (present) tags << QDBusObjectPath(QStringLiteral("/nfc0/tag0"));
            result << 2 << enabled << powered << uint(10) << uint(powered ? 2 : 0) << present
                   << QVariant::fromValue(tags) << QVariant::fromValue(QList<QDBusObjectPath>());
        } else if (iface == QLatin1String("org.sailfishos.nfc.Tag") && method == QLatin1String("GetAll3")) {
            QVariantMap parameters;
            parameters.insert(QStringLiteral("NFCID1"), QByteArray::fromHex("01020304"));
            parameters.insert(QStringLiteral("SEL_RES"), QVariant::fromValue(quint8(0x20)));
            QList<QDBusObjectPath> records;
            records << QDBusObjectPath(QStringLiteral("/nfc0/tag0/ndef0"));
            result << 5 << true << uint(1) << uint(type2 ? 2 : 8) << uint(type2 ? 4 : 0) << QStringList()
                   << QVariant::fromValue(records) << parameters;
        } else if (iface == QLatin1String("org.sailfishos.nfc.Tag") && method == QLatin1String("Acquire2")) {
            acquired = true;
        } else if (iface == QLatin1String("org.sailfishos.nfc.Tag") && method == QLatin1String("Release2")) {
            acquired = false;
        } else if (iface == QLatin1String("org.sailfishos.nfc.TagType2") && method == QLatin1String("Read")) {
            if (acquired) {
                bus.send(message.createErrorReply(QStringLiteral("org.example.Locked"), QStringLiteral("non-sequenced read")));
                return true;
            }
            QByteArray header(12, char(0));
            if (locked) header[10] = 1;
            header += QByteArray::fromHex("e1100600");
            result << header;
        } else if (iface == QLatin1String("org.sailfishos.nfc.TagType2") && method == QLatin1String("ReadData")) {
            result << type2Data;
        } else if (iface == QLatin1String("org.sailfishos.nfc.TagType2") && method == QLatin1String("WriteData")) {
            const int offset = message.arguments().at(0).toUInt();
            const QByteArray bytes = message.arguments().at(1).toByteArray();
            if (offset < 0 || offset + bytes.size() > type2Data.size()) return false;
            ++dataWrites;
            if (dataWrites == failWriteNumber) {
                bus.send(message.createErrorReply(QStringLiteral("org.example.WriteFailed"), QStringLiteral("write failed")));
                return true;
            }
            type2Data.replace(offset, bytes.size(), bytes);
            result << uint(bytes.size());
        } else if (iface == QLatin1String("org.sailfishos.nfc.NDEF") && method == QLatin1String("GetRawData")) {
            result << QByteArray::fromHex("d101015458");
        } else if (iface == QLatin1String("org.sailfishos.nfc.IsoDep") && method == QLatin1String("Transmit")) {
            lastApdu = message.arguments();
            if (failTransmit) {
                bus.send(message.createErrorReply(QStringLiteral("org.sailfishos.nfc.Error.Failed"), QStringLiteral("failed")));
                return true;
            }
            result << QByteArray::fromHex("dead") << QVariant::fromValue(quint8(0x90)) << QVariant::fromValue(quint8(0));
        } else if (iface == QLatin1String("org.sailfishos.nfc.Tag") && method == QLatin1String("Transceive")) {
            if (type2 && acquired && message.arguments().at(0).toByteArray() == QByteArray::fromHex("3000")) {
                QByteArray header(12, char(0));
                if (locked) header[10] = 1;
                result << header + QByteArray::fromHex("e1100600");
            } else result << QByteArray::fromHex("abcd");
        } else return false;
        bus.send(message.createReply(result));
        return true;
    }
};

struct Event {
    int kind, tag, status, value, request, flags, extra, sak;
    QByteArray id, data;
};

static bool waitFor(const std::function<bool()> &condition)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 5000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return condition();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<QList<QDBusObjectPath>>();
    QDBusConnection bus = QDBusConnection::sessionBus();
    check(bus.isConnected(), "session bus");
    const QString service = QStringLiteral("org.example.NfcTest");
    check(bus.registerService(service), "register mock service");
    NfcdMock mock;
    check(bus.registerVirtualObject(QStringLiteral("/"), &mock, QDBusConnection::SubPath), "register mock object");
    QDBusConnection client = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("nfc-test-client"));
    check(client.isConnected(), "client connection");
    QList<Event> events;
    AuroraNfcHost host(client, service, [&events](const megler_nfc_event &e) {
        Event copy = {e.kind, e.tag, e.status, e.value, e.request, e.flags, e.extra, e.sak,
                      QByteArray(reinterpret_cast<const char *>(e.id), e.id_size),
                      QByteArray(reinterpret_cast<const char *>(e.data), e.size)};
        events << copy;
    });
    megler_nfc_host callbacks = host.callbacks();
    check(waitFor([&] { int features = 0; return callbacks.state(callbacks.user, &features) == MEGLER_NFC_ON &&
                                                features == MEGLER_NFC_FEATURE_READER; }), "adapter state");
    check(!callbacks.register_group && !callbacks.activate && !callbacks.respond,
          "card emulation remains unsupported even when the adapter supports it");
    callbacks.reader(callbacks.user, true);
    check(waitFor([&] { return mock.modeRequests == 1; }), "request mode while enabled but not powered");
    for (const Event &e : events) check(e.kind != MEGLER_NFC_EVENT_TAG, "unpowered adapter does not publish tag");
    mock.powered = true;
    check(waitFor([&] { for (const Event &e : events) if (e.kind == MEGLER_NFC_EVENT_NDEF) return true; return false; }), "tag and NDEF");
    int tag = 0;
    for (const Event &e : events) {
        if (e.kind == MEGLER_NFC_EVENT_TAG) {
            tag = e.tag;
            check(e.id == QByteArray::fromHex("01020304"), "UID");
            check(e.sak == 0x20, "SAK");
            check((e.value & MEGLER_NFC_TECH_NFCA) && (e.value & MEGLER_NFC_TECH_ISODEP), "technologies");
        }
        if (e.kind == MEGLER_NFC_EVENT_NDEF) check(e.data == QByteArray::fromHex("d101015458"), "NDEF data");
    }
    check(tag != 0, "tag identifier");
    QByteArray command = QByteArray::fromHex("00a4040002aabb00");
    callbacks.transceive(callbacks.user, tag, 7, MEGLER_NFC_TX_APDU,
                         reinterpret_cast<const unsigned char *>(command.constData()), command.size());
    check(waitFor([&] { for (const Event &e : events) if (e.request == 7) return true; return false; }), "APDU response");
    check(events.last().data == QByteArray::fromHex("dead9000") && events.last().status == 0, "APDU response bytes");
    check(mock.lastApdu.size() == 6 && mock.lastApdu.at(4).toByteArray() == QByteArray::fromHex("aabb") &&
          mock.lastApdu.at(5).toUInt() == 256, "APDU arguments");
    mock.failTransmit = true;
    callbacks.transceive(callbacks.user, tag, 10, MEGLER_NFC_TX_APDU,
                         reinterpret_cast<const unsigned char *>(command.constData()), command.size());
    check(waitFor([&] { for (const Event &e : events) if (e.request == 10) return true; return false; }), "APDU failure response");
    check(events.last().status == MEGLER_NFC_ERROR_IO, "APDU failure status");
    callbacks.write_ndef(callbacks.user, tag, 8, nullptr, 0);
    check(waitFor([&] { for (const Event &e : events) if (e.request == 8) return true; return false; }), "write result");
    check(events.last().status == MEGLER_NFC_ERROR_UNSUPPORTED, "unsupported write is explicit");
    mock.present = false;
    check(waitFor([&] { for (const Event &e : events) if (e.kind == MEGLER_NFC_EVENT_TAG_LOST) return true; return false; }), "tag removed");
    callbacks.transceive(callbacks.user, tag, 9, MEGLER_NFC_TX_APDU,
                         reinterpret_cast<const unsigned char *>(command.constData()), command.size());
    check(waitFor([&] { for (const Event &e : events) if (e.request == 9) return true; return false; }), "lost response");
    check(events.last().status == MEGLER_NFC_ERROR_LOST, "lost status");
    callbacks.reader(callbacks.user, false);
    check(waitFor([&] { return mock.modeReleases == 1; }), "release reader mode");
    mock.type2 = true;
    mock.present = true;
    callbacks.reader(callbacks.user, true);
    check(waitFor([&] {
        for (const Event &e : events)
            if (e.kind == MEGLER_NFC_EVENT_NDEF && e.tag != tag) return true;
        return false;
    }), "type 2 NDEF");
    int type2Tag = 0;
    for (const Event &e : events) {
        if (e.kind == MEGLER_NFC_EVENT_NDEF && e.tag != tag) {
            type2Tag = e.tag;
            check(e.value == 2 && e.flags == MEGLER_NFC_NDEF_WRITABLE && e.extra == 45, "type 2 writable metadata");
        }
    }
    const QByteArray replacement = QByteArray::fromHex("d101015459");
    callbacks.write_ndef(callbacks.user, type2Tag, 11,
                         reinterpret_cast<const unsigned char *>(replacement.constData()), replacement.size());
    check(waitFor([&] { for (const Event &e : events) if (e.request == 11) return true; return false; }), "type 2 write");
    check(events.last().status == 0 && mock.dataWrites == 3 &&
          mock.type2Data.left(8) == QByteArray::fromHex("0305d101015459fe"), "safe type 2 write");
    const QByteArray shorter = QByteArray::fromHex("d00000");
    callbacks.write_ndef(callbacks.user, type2Tag, 13,
                         reinterpret_cast<const unsigned char *>(shorter.constData()), shorter.size());
    check(waitFor([&] { for (const Event &e : events) if (e.request == 13) return true; return false; }), "shorter type 2 write");
    check(events.last().status == 0 && mock.dataWrites == 6 &&
          mock.type2Data.left(8) == QByteArray::fromHex("0303d00000fe0000"), "trailing old data cleared");
    mock.failWriteNumber = 8;
    callbacks.write_ndef(callbacks.user, type2Tag, 14,
                         reinterpret_cast<const unsigned char *>(replacement.constData()), replacement.size());
    check(waitFor([&] { for (const Event &e : events) if (e.request == 14) return true; return false; }), "partial write failure");
    check(events.last().status == MEGLER_NFC_ERROR_IO && mock.dataWrites == 8 &&
          quint8(mock.type2Data[1]) == 0 && !mock.acquired, "failed write clears length and releases tag");
    mock.type2Data = QByteArray::fromHex("0303d00000fe") + QByteArray(42, char(0));
    mock.failWriteNumber = 0;
    mock.locked = true;
    callbacks.write_ndef(callbacks.user, type2Tag, 12,
                         reinterpret_cast<const unsigned char *>(replacement.constData()), replacement.size());
    check(waitFor([&] { for (const Event &e : events) if (e.request == 12) return true; return false; }), "locked type 2 write result");
    check(events.last().status == MEGLER_NFC_ERROR_UNSUPPORTED && mock.dataWrites == 8,
          "recheck locks before writing");
    callbacks.reader(callbacks.user, false);
    check(waitFor([&] { return mock.modeReleases == 2; }), "second mode release");
    const int oldRequests = mock.modeRequests;
    const int oldReleases = mock.modeReleases;
    mock.delayMode = true;
    callbacks.reader(callbacks.user, true);
    check(waitFor([&] { return mock.modeRequests > oldRequests; }), "delayed mode request");
    callbacks.reader(callbacks.user, false);
    const bool releasedDelayed = waitFor([&] { return mock.modeReleases > oldReleases; });
    if (!releasedDelayed) std::fprintf(stderr, "mode requests=%d releases=%d old=%d/%d\n", mock.modeRequests, mock.modeReleases, oldRequests, oldReleases);
    check(releasedDelayed, "release delayed mode after reader stops");
    mock.delayMode = false;
    mock.failMode = true;
    const int beforeDenied = mock.modeRequests;
    callbacks.reader(callbacks.user, true);
    check(waitFor([&] { return mock.modeRequests > beforeDenied; }), "denied mode request");
    bool intervalElapsed = false;
    QTimer::singleShot(1200, [&] { intervalElapsed = true; });
    check(waitFor([&] { return intervalElapsed; }), "mode retry interval");
    check(mock.modeRequests == beforeDenied + 1, "denied mode request is not retried continuously");
    callbacks.reader(callbacks.user, false);
    mock.failMode = false;
    callbacks.reader(callbacks.user, true);
    check(waitFor([&] { return mock.modeRequests > beforeDenied + 1; }), "reader restart retries mode");
    host.shutdown();
    check(mock.hostRegistrations == 0, "no local host service or app registration");
    std::puts("NFC D-Bus host tests passed");
    return 0;
}
