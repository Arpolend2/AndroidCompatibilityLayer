#include "nfc_host.h"
#include "nfc_apdu.h"
#include "nfc_type2.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDebug>
#include <QMutexLocker>
#include <QThread>
#include <QUuid>

namespace {
const char *const Daemon = "org.sailfishos.nfc.Daemon";
const char *const Adapter = "org.sailfishos.nfc.Adapter";
const char *const TagInterface = "org.sailfishos.nfc.Tag";
const char *const IsoDep = "org.sailfishos.nfc.IsoDep";
const char *const Ndef = "org.sailfishos.nfc.NDEF";
const char *const Type2 = "org.sailfishos.nfc.TagType2";

QVariant unwrap(QVariant value)
{
    while (value.userType() == qMetaTypeId<QDBusVariant>()) value = value.value<QDBusVariant>().variant();
    return value;
}

QVariantMap variantMap(const QVariant &value)
{
    if (value.userType() == qMetaTypeId<QDBusArgument>())
        return qdbus_cast<QVariantMap>(value.value<QDBusArgument>());
    return value.toMap();
}

QList<QDBusObjectPath> paths(const QVariant &value)
{
    if (value.userType() == qMetaTypeId<QDBusArgument>())
        return qdbus_cast<QList<QDBusObjectPath>>(value.value<QDBusArgument>());
    return value.value<QList<QDBusObjectPath>>();
}
}

AuroraNfcHost::AuroraNfcHost(const QDBusConnection &bus, const QString &service,
                             const EventSink &sink, QObject *parent, const QString &ownedConnectionName)
    : QObject(parent), m_bus(bus), m_service(service), m_ownedConnectionName(ownedConnectionName), m_sink(sink)
{
    if (!m_bus.connect(m_service, QString(), QString::fromLatin1(TagInterface), QStringLiteral("Removed"),
                       this, SLOT(tagRemoved(QDBusMessage))))
        qWarning() << "nfc: cannot subscribe to tag removal";
    connect(&m_timer, &QTimer::timeout, this, &AuroraNfcHost::poll);
    connect(this, &AuroraNfcHost::readerRequested, this, [this](bool enabled) {
        if (m_stopped || m_reader == enabled) return;
        m_reader = enabled;
        if (enabled) m_modeRetry.invalidate();
        if (!enabled) updateTags(QList<QDBusObjectPath>());
        updateMode();
        poll();
    }, Qt::QueuedConnection);
    connect(this, &AuroraNfcHost::transceiveRequested, this, &AuroraNfcHost::transceive, Qt::QueuedConnection);
    connect(this, &AuroraNfcHost::writeRequested, this, &AuroraNfcHost::writeNdef, Qt::QueuedConnection);
    m_timer.start(500);
    poll();
}

void AuroraNfcHost::tagRemoved(const QDBusMessage &message)
{
    auto tag = m_tags.find(message.path());
    if (tag == m_tags.end()) return;
    if (tag->published) {
        megler_nfc_event event = {};
        event.kind = MEGLER_NFC_EVENT_TAG_LOST;
        event.tag = tag->id;
        m_sink(event);
    }
    m_tags.erase(tag);
}

megler_nfc_host AuroraNfcHost::callbacks()
{
    megler_nfc_host host = {};
    host.user = this;
    host.state = [](void *user, int *features) {
        AuroraNfcHost *self = static_cast<AuroraNfcHost *>(user);
        QMutexLocker lock(&self->m_mutex);
        if (!self->m_stateKnown && QThread::currentThread() != self->thread())
            self->m_stateReady.wait(&self->m_mutex, 1500);
        if (features) *features = self->m_features;
        return self->m_state;
    };
    host.reader = [](void *user, bool on) { emit static_cast<AuroraNfcHost *>(user)->readerRequested(on); };
    host.transceive = [](void *user, int tag, int request, int kind, const unsigned char *data, int size) {
        const QByteArray copy(reinterpret_cast<const char *>(data), size);
        emit static_cast<AuroraNfcHost *>(user)->transceiveRequested(tag, request, kind, copy);
    };
    host.write_ndef = [](void *user, int tag, int request, const unsigned char *data, int size) {
        emit static_cast<AuroraNfcHost *>(user)->writeRequested(tag, request,
            QByteArray(reinterpret_cast<const char *>(data), size));
    };
    return host;
}

void AuroraNfcHost::shutdown()
{
    if (m_stopped) return;
    m_reader = false;
    updateMode();
    m_stopped = true;
    m_timer.stop();
    updateTags(QList<QDBusObjectPath>());
    setState(MEGLER_NFC_NONE, 0);
    if (!m_ownedConnectionName.isEmpty()) QDBusConnection::disconnectFromBus(m_ownedConnectionName);
}

void AuroraNfcHost::call(const QString &path, const QString &interface, const QString &method,
                         const QVariantList &args, const std::function<void(const QDBusMessage &)> &done)
{
    QDBusMessage message = QDBusMessage::createMethodCall(m_service, path, interface, method);
    message.setArguments(args);
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, 5000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, done](QDBusPendingCallWatcher *call) {
        const QDBusMessage reply = call->reply();
        call->deleteLater();
        if (!m_stopped) done(reply);
    });
}

void AuroraNfcHost::setState(int state, int features)
{
    {
        QMutexLocker lock(&m_mutex);
        const bool changed = m_state != state || m_features != features;
        m_state = state;
        m_features = features;
        m_stateKnown = true;
        m_stateReady.wakeAll();
        if (!changed) return;
    }
    megler_nfc_event event = {};
    event.kind = MEGLER_NFC_EVENT_STATE;
    event.value = state;
    event.extra = features;
    m_sink(event);
}

void AuroraNfcHost::poll()
{
    if (m_stopped || m_pollPending) return;
    if (!m_bus.isConnected()) {
        if (m_lastError != QStringLiteral("system bus unavailable")) {
            m_lastError = QStringLiteral("system bus unavailable");
            qWarning() << "nfc:" << m_lastError;
        }
        setState(MEGLER_NFC_NONE, 0);
        updateTags(QList<QDBusObjectPath>());
        return;
    }
    m_pollPending = true;
    call(QStringLiteral("/"), QString::fromLatin1(Daemon), QStringLiteral("GetAdapters"), {},
         [this](const QDBusMessage &reply) {
        const QList<QDBusObjectPath> adapters = reply.arguments().isEmpty()
            ? QList<QDBusObjectPath>() : paths(reply.arguments().at(0));
        if (reply.type() == QDBusMessage::ErrorMessage || adapters.isEmpty()) {
            m_pollPending = false;
            const QString error = reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage() : QStringLiteral("no NFC adapter");
            if (m_lastError != error) { m_lastError = error; qWarning() << "nfc:" << error; }
            m_adapter.clear();
            m_modeId = 0;
            setState(MEGLER_NFC_NONE, 0);
            updateTags(QList<QDBusObjectPath>());
            return;
        }
        m_adapter = adapters.first().path();
        call(m_adapter, QString::fromLatin1(Adapter), QStringLiteral("GetAll2"), {},
             [this](const QDBusMessage &adapter) {
            m_pollPending = false;
            processAdapter(adapter);
        });
    });
}

void AuroraNfcHost::processAdapter(const QDBusMessage &reply)
{
    const QVariantList args = reply.arguments();
    if (reply.type() == QDBusMessage::ErrorMessage || args.size() < 7) {
        const QString error = reply.type() == QDBusMessage::ErrorMessage ? reply.errorMessage() : QStringLiteral("invalid adapter response");
        if (m_lastError != error) { m_lastError = error; qWarning() << "nfc:" << error; }
        setState(MEGLER_NFC_NONE, 0);
        updateTags(QList<QDBusObjectPath>());
        return;
    }
    m_lastError.clear();
    const bool enabled = args.at(1).toBool();
    const bool powered = args.at(2).toBool();
    const int features = (args.at(3).toUInt() & 2) ? MEGLER_NFC_FEATURE_READER : 0;
    setState(enabled ? MEGLER_NFC_ON : MEGLER_NFC_OFF, features);
    updateMode();
    updateTags(enabled && powered && m_reader && features && m_modeId ? paths(args.at(6)) : QList<QDBusObjectPath>());
}

void AuroraNfcHost::updateMode()
{
    int state, features;
    {
        QMutexLocker lock(&m_mutex);
        state = m_state;
        features = m_features;
    }
    const bool wanted = m_reader && state == MEGLER_NFC_ON && (features & MEGLER_NFC_FEATURE_READER);
    if (!wanted && m_modeId) {
        const uint id = m_modeId;
        m_modeId = 0;
        call(QStringLiteral("/"), QString::fromLatin1(Daemon), QStringLiteral("ReleaseMode"),
             QVariantList() << id, [](const QDBusMessage &reply) {
            if (reply.type() == QDBusMessage::ErrorMessage)
                qWarning() << "nfc: cannot release reader mode:" << reply.errorMessage();
        });
    }
    if (!wanted || m_modeId || m_modePending) return;
    if (m_modeRetry.isValid() && m_modeRetry.elapsed() < 5000) return;
    m_modePending = true;
    call(QStringLiteral("/"), QString::fromLatin1(Daemon), QStringLiteral("RequestMode"),
         QVariantList() << uint(2) << uint(0), [this](const QDBusMessage &reply) {
        m_modePending = false;
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty() ||
            !(m_modeId = reply.arguments().at(0).toUInt())) {
            m_modeRetry.start();
            qWarning() << "nfc: reader mode request failed:" << reply.errorMessage();
            return;
        }
        m_modeRetry.invalidate();
        updateMode();
        poll();
    });
}

void AuroraNfcHost::updateTags(const QList<QDBusObjectPath> &pathsNow)
{
    QSet<QString> present;
    for (const QDBusObjectPath &path : pathsNow) present.insert(path.path());
    for (auto it = m_tags.begin(); it != m_tags.end();) {
        if (present.contains(it.key())) { ++it; continue; }
        if (it->published) {
            megler_nfc_event event = {};
            event.kind = MEGLER_NFC_EVENT_TAG_LOST;
            event.tag = it->id;
            m_sink(event);
        }
        it = m_tags.erase(it);
    }
    for (const QDBusObjectPath &path : pathsNow) {
        if (m_tags.contains(path.path())) continue;
        Tag tag;
        tag.id = m_nextTag++;
        m_tags.insert(path.path(), tag);
        readTag(path.path(), tag.id);
    }
}

void AuroraNfcHost::readTag(const QString &path, int id)
{
    call(path, QString::fromLatin1(TagInterface), QStringLiteral("GetAll3"), {},
         [this, path, id](const QDBusMessage &reply) {
        auto it = m_tags.find(path);
        if (it == m_tags.end() || it->id != id) return;
        const QVariantList args = reply.arguments();
        if (reply.type() == QDBusMessage::ErrorMessage || args.size() < 8 || !args.at(1).toBool()) {
            qWarning() << "nfc: tag metadata unavailable:" << reply.errorMessage();
            m_tags.erase(it);
            return;
        }
        const uint technology = args.at(2).toUInt();
        it->version = args.at(0).toInt();
        const uint protocol = args.at(3).toUInt();
        const uint type = args.at(4).toUInt();
        if (technology == 1) it->technologies |= MEGLER_NFC_TECH_NFCA;
        if (technology == 2) it->technologies |= MEGLER_NFC_TECH_NFCB;
        if (protocol == 8 || protocol == 16) it->technologies |= MEGLER_NFC_TECH_ISODEP;
        if (type == 4) it->technologies |= MEGLER_NFC_TECH_MIFARE_ULTRALIGHT;
        if (type == 2) it->ndefType = 101;
        else if (protocol == 1) it->ndefType = 1;
        else if (protocol == 2) it->ndefType = 2;
        else if (protocol == 4) it->ndefType = 3;
        else if (protocol == 8 || protocol == 16) it->ndefType = 4;
        const QVariantMap params = variantMap(args.at(7));
        it->uid = unwrap(params.value(technology == 2 ? QStringLiteral("NFCID0") : QStringLiteral("NFCID1"))).toByteArray();
        const QVariant sak = unwrap(params.value(QStringLiteral("SEL_RES")));
        if (sak.isValid()) it->sak = int(sak.toUInt() & 0xff);
        it->records = paths(args.at(6));
        if (it->records.size() > 128) {
            qWarning() << "nfc: too many NDEF records";
            it->records.clear();
        }
        if (protocol == 2) probeType2(path, id, false, [this, path, id]() { readRecord(path, id); });
        else readRecord(path, id);
    });
}

void AuroraNfcHost::probeType2(const QString &path, int id, bool acquired, const std::function<void()> &done)
{
    auto tag = m_tags.find(path);
    if (tag == m_tags.end() || tag->id != id) { done(); return; }
    tag->ndefKnown = false;
    tag->ndefWritable = false;
    const QVariantList arguments = acquired ? QVariantList() << QByteArray::fromHex("3000") : QVariantList() << uint(0) << uint(0);
    call(path, QString::fromLatin1(acquired ? TagInterface : Type2),
         acquired ? QStringLiteral("Transceive") : QStringLiteral("Read"), arguments,
         [this, path, id, done](const QDBusMessage &reply) {
        auto current = m_tags.find(path);
        if (current == m_tags.end() || current->id != id) { done(); return; }
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) { done(); return; }
        const QByteArray header = reply.arguments().at(0).toByteArray();
        if (header.size() < 16 || quint8(header[12]) != 0xe1 ||
            (quint8(header[13]) >> 4) != 1 || (quint8(header[15]) >> 4) != 0) { done(); return; }
        const uint size = uint(quint8(header[14])) * 8;
        if (!size || size > 48) { done(); return; }
        call(path, QString::fromLatin1(Type2), QStringLiteral("ReadData"), QVariantList() << uint(0) << size,
             [this, path, id, done, header](const QDBusMessage &dataReply) {
            auto current = m_tags.find(path);
            if (current == m_tags.end() || current->id != id) { done(); return; }
            if (dataReply.type() == QDBusMessage::ErrorMessage || dataReply.arguments().isEmpty()) { done(); return; }
            AuroraNfc::Type2Layout layout;
            if (current->version >= 4 && AuroraNfc::writableType2(header, dataReply.arguments().at(0).toByteArray(), &layout)) {
                current->ndefKnown = true;
                current->ndefWritable = true;
                current->ndefOffset = layout.lengthOffset;
                current->ndefCapacity = layout.maxMessage;
            }
            done();
        });
    });
}

void AuroraNfcHost::readRecord(const QString &path, int id)
{
    auto it = m_tags.find(path);
    if (it == m_tags.end() || it->id != id) return;
    if (it->recordIndex == it->records.size()) { publishTag(path, id); return; }
    const QString record = it->records.at(it->recordIndex).path();
    call(record, QString::fromLatin1(Ndef), QStringLiteral("GetRawData"), {},
         [this, path, id](const QDBusMessage &reply) {
        auto tag = m_tags.find(path);
        if (tag == m_tags.end() || tag->id != id) return;
        if (reply.type() == QDBusMessage::ErrorMessage || reply.arguments().isEmpty()) {
            qWarning() << "nfc: NDEF record unavailable:" << reply.errorMessage();
            tag->records.clear();
            tag->ndef.clear();
            tag->recordIndex = 0;
            publishTag(path, id);
            return;
        }
        const QByteArray record = reply.arguments().at(0).toByteArray();
        if (record.size() > 10 * 1024 * 1024 - tag->ndef.size()) {
            qWarning() << "nfc: NDEF message exceeds size limit";
            tag->records.clear();
            tag->ndef.clear();
            tag->recordIndex = 0;
            publishTag(path, id);
            return;
        }
        tag->ndef += record;
        ++tag->recordIndex;
        readRecord(path, id);
    });
}

void AuroraNfcHost::publishTag(const QString &path, int id)
{
    auto tag = m_tags.find(path);
    if (tag == m_tags.end() || tag->id != id || !m_reader) return;
    tag->published = true;
    megler_nfc_event event = {};
    event.kind = MEGLER_NFC_EVENT_TAG;
    event.tag = id;
    event.value = tag->technologies;
    event.flags = MEGLER_NFC_TAG_ATQA_UNKNOWN;
    event.id = reinterpret_cast<const unsigned char *>(tag->uid.constData());
    event.id_size = tag->uid.size();
    event.sak = tag->sak;
    event.data = reinterpret_cast<const unsigned char *>(tag->iso.constData());
    event.size = tag->iso.size();
    m_sink(event);
    if (!tag->records.isEmpty() || tag->ndefKnown) {
        event = {};
        event.kind = MEGLER_NFC_EVENT_NDEF;
        event.tag = id;
        event.value = tag->ndefType;
        event.flags = tag->ndefWritable ? MEGLER_NFC_NDEF_WRITABLE : MEGLER_NFC_NDEF_STATE_UNKNOWN;
        event.extra = tag->ndefCapacity;
        event.data = reinterpret_cast<const unsigned char *>(tag->ndef.constData());
        event.size = tag->ndef.size();
        m_sink(event);
    }
}

QString AuroraNfcHost::pathForTag(int id) const
{
    for (auto it = m_tags.constBegin(); it != m_tags.constEnd(); ++it)
        if (it->id == id && it->published) return it.key();
    return QString();
}

bool AuroraNfcHost::currentTag(const QString &path, int id) const
{
    auto tag = m_tags.constFind(path);
    return tag != m_tags.constEnd() && tag->id == id && tag->published && m_reader;
}

void AuroraNfcHost::finishWrite(const QString &path, int tag, int request, bool acquire2, int status)
{
    if (!currentTag(path, tag)) status = MEGLER_NFC_ERROR_LOST;
    call(path, QString::fromLatin1(TagInterface), acquire2 ? QStringLiteral("Release2") : QStringLiteral("Release"), {},
         [this, path, tag, request, status](const QDBusMessage &reply) {
        if (reply.type() == QDBusMessage::ErrorMessage)
            qWarning() << "nfc: tag release failed:" << reply.errorMessage();
        auto current = m_tags.find(path);
        const bool present = current != m_tags.end() && current->id == tag && m_reader;
        if (present) current->writing = false;
        const int result = !present ? MEGLER_NFC_ERROR_LOST :
            (status == 0 && reply.type() == QDBusMessage::ErrorMessage ? MEGLER_NFC_ERROR_IO : status);
        complete(tag, request, MEGLER_NFC_EVENT_WRITTEN, result);
    });
}

void AuroraNfcHost::writeNdef(int tag, int request, const QByteArray &data)
{
    const QString path = pathForTag(tag);
    if (path.isEmpty()) { complete(tag, request, MEGLER_NFC_EVENT_WRITTEN, MEGLER_NFC_ERROR_LOST); return; }
    auto current = m_tags.find(path);
    if (!current->ndefWritable || data.size() > current->ndefCapacity || current->writing) {
        complete(tag, request, MEGLER_NFC_EVENT_WRITTEN, MEGLER_NFC_ERROR_UNSUPPORTED);
        return;
    }
    current->writing = true;
    const bool acquire2 = current->version >= 5;
    call(path, QString::fromLatin1(TagInterface), acquire2 ? QStringLiteral("Acquire2") : QStringLiteral("Acquire"),
         QVariantList() << false, [this, path, tag, request, data, acquire2](const QDBusMessage &reply) {
        if (reply.type() == QDBusMessage::ErrorMessage) {
            finishWrite(path, tag, request, acquire2, MEGLER_NFC_ERROR_IO);
            return;
        }
        probeType2(path, tag, true, [this, path, tag, request, data, acquire2]() {
            auto current = m_tags.find(path);
            if (current == m_tags.end() || current->id != tag) {
                finishWrite(path, tag, request, acquire2, MEGLER_NFC_ERROR_LOST);
                return;
            }
            if (!current->ndefWritable || data.size() > current->ndefCapacity) {
                finishWrite(path, tag, request, acquire2, MEGLER_NFC_ERROR_UNSUPPORTED);
                return;
            }
            const uint lengthOffset = uint(current->ndefOffset);
            const int capacity = current->ndefCapacity;
            const QByteArray empty(1, char(0));
            call(path, QString::fromLatin1(Type2), QStringLiteral("WriteData"), QVariantList() << lengthOffset << empty,
                 [this, path, tag, request, data, acquire2, lengthOffset, capacity](const QDBusMessage &clearReply) {
                if (!currentTag(path, tag)) {
                    finishWrite(path, tag, request, acquire2, MEGLER_NFC_ERROR_LOST);
                    return;
                }
                if (clearReply.type() == QDBusMessage::ErrorMessage || clearReply.arguments().isEmpty() ||
                    clearReply.arguments().at(0).toUInt() != 1) {
                    finishWrite(path, tag, request, acquire2, MEGLER_NFC_ERROR_IO);
                    return;
                }
                QByteArray payload = data;
                payload.append(char(0xfe));
                payload.append(QByteArray(capacity - data.size(), char(0)));
                call(path, QString::fromLatin1(Type2), QStringLiteral("WriteData"),
                     QVariantList() << (lengthOffset + 1) << payload,
                     [this, path, tag, request, data, acquire2, lengthOffset, payload](const QDBusMessage &payloadReply) {
                    if (!currentTag(path, tag)) {
                        finishWrite(path, tag, request, acquire2, MEGLER_NFC_ERROR_LOST);
                        return;
                    }
                    if (payloadReply.type() == QDBusMessage::ErrorMessage || payloadReply.arguments().isEmpty() ||
                        payloadReply.arguments().at(0).toUInt() != uint(payload.size())) {
                        finishWrite(path, tag, request, acquire2, MEGLER_NFC_ERROR_IO);
                        return;
                    }
                    const QByteArray length(1, char(data.size()));
                    call(path, QString::fromLatin1(Type2), QStringLiteral("WriteData"),
                         QVariantList() << lengthOffset << length,
                         [this, path, tag, request, acquire2](const QDBusMessage &lengthReply) {
                        if (!currentTag(path, tag)) {
                            finishWrite(path, tag, request, acquire2, MEGLER_NFC_ERROR_LOST);
                            return;
                        }
                        const bool ok = lengthReply.type() != QDBusMessage::ErrorMessage &&
                            !lengthReply.arguments().isEmpty() && lengthReply.arguments().at(0).toUInt() == 1;
                        finishWrite(path, tag, request, acquire2, ok ? 0 : MEGLER_NFC_ERROR_IO);
                    });
                });
            });
        });
    });
}

void AuroraNfcHost::complete(int tag, int request, int kind, int status, const QByteArray &data)
{
    megler_nfc_event event = {};
    event.kind = kind;
    event.tag = tag;
    event.request = request;
    event.status = status;
    event.data = reinterpret_cast<const unsigned char *>(data.constData());
    event.size = data.size();
    m_sink(event);
}

void AuroraNfcHost::transceive(int tag, int request, int kind, const QByteArray &data)
{
    const QString path = pathForTag(tag);
    if (path.isEmpty()) { complete(tag, request, MEGLER_NFC_EVENT_TRANSCEIVED, MEGLER_NFC_ERROR_LOST); return; }
    if (m_tags.value(path).writing) { complete(tag, request, MEGLER_NFC_EVENT_TRANSCEIVED, MEGLER_NFC_ERROR_IO); return; }
    QVariantList args;
    QString interface, method;
    if (kind == MEGLER_NFC_TX_NFCA) {
        interface = QString::fromLatin1(TagInterface);
        method = QStringLiteral("Transceive");
        args << data;
    } else if (kind == MEGLER_NFC_TX_APDU) {
        AuroraNfc::Apdu apdu;
        if (!AuroraNfc::parseShortApdu(data, &apdu)) {
            complete(tag, request, MEGLER_NFC_EVENT_TRANSCEIVED, MEGLER_NFC_ERROR_UNSUPPORTED);
            return;
        }
        interface = QString::fromLatin1(IsoDep);
        method = QStringLiteral("Transmit");
        args << QVariant::fromValue(apdu.cla) << QVariant::fromValue(apdu.ins)
             << QVariant::fromValue(apdu.p1) << QVariant::fromValue(apdu.p2)
             << apdu.data << QVariant::fromValue(apdu.le);
    } else {
        complete(tag, request, MEGLER_NFC_EVENT_TRANSCEIVED, MEGLER_NFC_ERROR_UNSUPPORTED);
        return;
    }
    call(path, interface, method, args, [this, path, tag, request, kind](const QDBusMessage &reply) {
        if (pathForTag(tag) != path) { complete(tag, request, MEGLER_NFC_EVENT_TRANSCEIVED, MEGLER_NFC_ERROR_LOST); return; }
        const QVariantList result = reply.arguments();
        if (reply.type() == QDBusMessage::ErrorMessage || result.size() < (kind == MEGLER_NFC_TX_APDU ? 3 : 1)) {
            qWarning() << "nfc: transceive failed:" << reply.errorMessage();
            complete(tag, request, MEGLER_NFC_EVENT_TRANSCEIVED, MEGLER_NFC_ERROR_IO);
            return;
        }
        QByteArray response = result.at(0).toByteArray();
        if (kind == MEGLER_NFC_TX_APDU) {
            response.append(char(result.at(1).toUInt()));
            response.append(char(result.at(2).toUInt()));
        }
        complete(tag, request, MEGLER_NFC_EVENT_TRANSCEIVED, 0, response);
    });
}

static AuroraNfcHost *g_nfc;
megler_nfc_host auroraNfcHost()
{
    if (!g_nfc) {
        const QString name = QStringLiteral("acl-nfc-") + QUuid::createUuid().toString();
        g_nfc = new AuroraNfcHost(QDBusConnection::connectToBus(QDBusConnection::SystemBus, name),
                                  QStringLiteral("org.sailfishos.nfc.daemon"),
                                  [](const megler_nfc_event &event) { megler_nfc_push(&event); },
                                  QCoreApplication::instance(), name);
    }
    return g_nfc->callbacks();
}
void auroraNfcShutdown()
{
    if (g_nfc) { g_nfc->shutdown(); g_nfc->deleteLater(); g_nfc = nullptr; }
}
