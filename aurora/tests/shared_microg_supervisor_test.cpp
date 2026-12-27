#include "../shared_microg_supervisor.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QSocketNotifier>

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace {
enum { Ready = 1, Open = 2, Close = 3, Stop = 4, Ack = 5, Nack = 6, Disconnected = 7 };
enum { HeaderSize = 28, FrameHeaderSize = 64, FrameChunk = 60 * 1024 };

bool sawFrameDelivered = false;
bool sawFrameSuppressed = false;
bool sawInconsistentScene = false;

void captureDiagnostics(QtMsgType, const QMessageLogContext &, const QString &message)
{
    if (message.startsWith(QLatin1String("Shared microG UI frame delivered:")))
        sawFrameDelivered = true;
    if (message.startsWith(QLatin1String("Shared microG UI frame suppressed:")))
        sawFrameSuppressed = true;
    if (message.contains(QLatin1String("Inconsistent shared microG UI frame chunks")))
        sawInconsistentScene = true;
}

void write32(char *buffer, quint32 value)
{
    buffer[0] = static_cast<char>(value >> 24);
    buffer[1] = static_cast<char>(value >> 16);
    buffer[2] = static_cast<char>(value >> 8);
    buffer[3] = static_cast<char>(value);
}

void write64(char *buffer, quint64 value)
{
    for (int i = 7; i >= 0; --i) {
        buffer[i] = static_cast<char>(value);
        value >>= 8;
    }
}

quint32 read32(const char *buffer)
{
    return (static_cast<quint32>(static_cast<unsigned char>(buffer[0])) << 24) |
           (static_cast<quint32>(static_cast<unsigned char>(buffer[1])) << 16) |
           (static_cast<quint32>(static_cast<unsigned char>(buffer[2])) << 8) |
           static_cast<quint32>(static_cast<unsigned char>(buffer[3]));
}

quint64 read64(const char *buffer)
{
    quint64 value = 0;
    for (int i = 0; i < 8; ++i)
        value = (value << 8) | static_cast<unsigned char>(buffer[i]);
    return value;
}

bool sendReply(int fd, quint32 type, quint64 channelId)
{
    static quint64 generation = 0;
    char packet[HeaderSize] = { 'M', 'G', 'R', '1' };
    write32(packet + 4, type);
    write64(packet + 8, channelId);
    if (type == 8) ++generation;
    if (type == 8 || type == 9) write64(packet + 16, generation);
    return ::send(fd, packet, sizeof(packet), MSG_NOSIGNAL) == sizeof(packet);
}

bool sendFrameDiagnostic(int fd, quint32 type, quint64 channelId)
{
    char packet[HeaderSize] = { 'M', 'G', 'R', '1' };
    write32(packet + 4, type);
    write64(packet + 8, channelId);
    write32(packet + 16, 800);
    write32(packet + 20, 480);
    write32(packet + 24, 0);
    return ::send(fd, packet, sizeof(packet), MSG_NOSIGNAL) == sizeof(packet);
}

bool sendKeyboardShow(int fd, quint64 channelId, quint32 enter)
{
    char packet[HeaderSize] = { 'M', 'G', 'R', '1' };
    write32(packet + 4, 10);
    write64(packet + 8, channelId);
    write32(packet + 16, 3);
    write32(packet + 20, 128);
    write32(packet + 24, enter);
    return ::send(fd, packet, sizeof(packet), MSG_NOSIGNAL) == sizeof(packet);
}

bool sendWebViewRequest(int fd, quint64 channelId, quint64 generation,
                        quint32 id, quint32 operation, const QByteArray &payload)
{
    QByteArray packet(HeaderSize + 8 + payload.size(), '\0');
    std::memcpy(packet.data(), "MGR1", 4);
    write32(packet.data() + 4, 22);
    write64(packet.data() + 8, channelId);
    write32(packet.data() + 16, id);
    write32(packet.data() + 20, operation);
    write32(packet.data() + 24, quint32(8 + payload.size()));
    write64(packet.data() + HeaderSize, generation);
    std::memcpy(packet.data() + HeaderSize + 8, payload.constData(),
                static_cast<size_t>(payload.size()));
    return ::send(fd, packet.constData(), size_t(packet.size()), MSG_NOSIGNAL) == packet.size();
}

bool sendWebViewCallResult(int fd, quint64 channelId, quint64 generation,
                           quint32 token, const QByteArray &payload)
{
    QByteArray packet(HeaderSize + 8 + payload.size(), '\0');
    std::memcpy(packet.data(), "MGR1", 4);
    write32(packet.data() + 4, 24);
    write64(packet.data() + 8, channelId);
    write32(packet.data() + 16, token);
    write32(packet.data() + 20, 1);
    write32(packet.data() + 24, quint32(8 + payload.size()));
    write64(packet.data() + HeaderSize, generation);
    std::memcpy(packet.data() + HeaderSize + 8, payload.constData(),
                static_cast<size_t>(payload.size()));
    return ::send(fd, packet.constData(), size_t(packet.size()), MSG_NOSIGNAL) == packet.size();
}

bool sendFrame(int fd, quint64 channelId, quint64 sequence, bool nonzero)
{
    const quint32 width = 800, height = 480, stride = width * 4;
    const quint32 total = stride * height;
    char packet[FrameHeaderSize + FrameChunk];
    for (quint32 offset = 0; offset < total;) {
        quint32 chunk = total - offset;
        if (chunk > FrameChunk) chunk = FrameChunk;
        std::memcpy(packet, "MGUI", 4);
        write32(packet + 4, 3);
        write64(packet + 8, channelId);
        write64(packet + 16, sequence);
        write32(packet + 24, width);
        write32(packet + 28, height);
        write32(packet + 32, stride);
        write32(packet + 36, total);
        write32(packet + 40, offset);
        write32(packet + 44, chunk);
        write64(packet + 48, 1);
        write64(packet + 56, 42);
        unsigned char *pixels = reinterpret_cast<unsigned char *>(packet + FrameHeaderSize);
        for (quint32 i = 0; i < chunk; ++i)
            pixels[i] = nonzero ? static_cast<unsigned char>((offset + i) * 37 + 11) : 0;
        if (::send(fd, packet, FrameHeaderSize + chunk, MSG_NOSIGNAL) !=
            static_cast<ssize_t>(FrameHeaderSize + chunk))
            return false;
        offset += chunk;
    }
    return true;
}

bool sendSmallFrame(int fd, quint64 channelId, quint64 sequence = 1,
                    quint64 generation = 1, unsigned char fill = 1)
{
    char packet[FrameHeaderSize + 16];
    std::memcpy(packet, "MGUI", 4);
    write32(packet + 4, 3);
    write64(packet + 8, channelId);
    write64(packet + 16, sequence);
    write32(packet + 24, 2);
    write32(packet + 28, 2);
    write32(packet + 32, 8);
    write32(packet + 36, 16);
    write32(packet + 40, 0);
    write32(packet + 44, 16);
    write64(packet + 48, generation);
    write64(packet + 56, 42);
    for (int i = 0; i < 16; ++i)
        packet[FrameHeaderSize + i] = static_cast<char>(fill + i);
    return ::send(fd, packet, sizeof(packet), MSG_NOSIGNAL) ==
           static_cast<ssize_t>(sizeof(packet));
}

#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
bool sendGpuFixture(quint64 channel, quint64 generation, quint64 id, bool expected,
                    bool sceneResource = false)
{
    AuroraDmaBufFrame frame;
    frame.id = id;
    frame.channel = channel;
    frame.generation = generation;
    frame.sceneResource = sceneResource;
    frame.width = frame.height = 2;
    frame.fourcc = 0x34325241;
    frame.planeCount = 1;
    frame.strides[0] = 8;
    frame.fds[0] = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (frame.fds[0] < 0 || !EmbeddedGpuTransport::sendFramePacket(5, frame)) return false;
    struct pollfd ready = {5, POLLIN, 0};
    bool accepted = false;
    return ::poll(&ready, 1, 2000) > 0 &&
        EmbeddedGpuTransport::receiveReplyPacket(5, id, &accepted) && accepted == expected;
}

bool sendSceneFixture(quint64 channel, quint64 generation, quint64 sequence, quint64 resource,
                      bool inconsistent = false)
{
    PreviewSceneFrame commands;
    PreviewSceneCommand rectangle;
    rectangle.type = PreviewSceneCommand::Rectangle;
    for (int i = 0; i < 250; ++i) commands.append(rectangle);
    PreviewSceneCommand texture;
    texture.type = PreviewSceneCommand::EglTexture;
    texture.eglFrame = std::make_shared<PreviewSceneEglFrame>();
    commands.append(texture);
    QByteArray data;
    QString error;
    if (!PreviewSceneWire::encode(commands, generation == 1 ? 480 : 800,
                                  generation == 1 ? 800 : 480,
                                  [resource](const PreviewSceneEglFramePtr &) { return resource; },
                                  &data, &error) || data.size() <= FrameChunk) return false;
    for (int offset = 0; offset < data.size();) {
        const int chunk = qMin(int(FrameChunk), data.size() - offset);
        QByteArray packet(FrameHeaderSize + chunk, '\0');
        std::memcpy(packet.data(), "MGSC", 4);
        write32(packet.data() + 4, 2);
        write64(packet.data() + 8, channel);
        write64(packet.data() + 16, sequence);
        write32(packet.data() + 36, quint32(data.size() + (inconsistent && offset ? 1 : 0)));
        write32(packet.data() + 40, quint32(offset));
        write32(packet.data() + 44, quint32(chunk));
        write64(packet.data() + 48, generation);
        write64(packet.data() + 56, 42);
        std::memcpy(packet.data() + FrameHeaderSize, data.constData() + offset, size_t(chunk));
        if (::send(4, packet.constData(), size_t(packet.size()), MSG_NOSIGNAL) != packet.size())
            return false;
        offset += chunk;
    }
    struct pollfd ready = {4, POLLIN, 0};
    char reply[16];
    if (inconsistent)
        return ::poll(&ready, 1, 2000) > 0 && ::recv(4, reply, sizeof(reply), MSG_TRUNC) <= 0;
    return ::poll(&ready, 1, 2000) > 0 && ::recv(4, reply, sizeof(reply), MSG_TRUNC) == sizeof(reply) &&
        !std::memcmp(reply, "MGSA", 4) && read64(reply + 4) == sequence && read32(reply + 12) == 1;
}

int sceneFixtureWorker(bool inconsistent)
{
    if (!sendReply(3, Ready, 0)) return 90;
    char packet[HeaderSize + 255], ancillary[CMSG_SPACE(sizeof(int))];
    struct iovec vec = {packet, sizeof(packet)};
    struct msghdr message = {};
    message.msg_iov = &vec;
    message.msg_iovlen = 1;
    message.msg_control = ancillary;
    message.msg_controllen = sizeof(ancillary);
    if (::recvmsg(3, &message, MSG_CMSG_CLOEXEC) < HeaderSize || read32(packet + 4) != Open)
        return 91;
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    if (!header || header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS ||
        header->cmsg_len != CMSG_LEN(sizeof(int))) return 92;
    int client = -1;
    std::memcpy(&client, CMSG_DATA(header), sizeof(client));
    const quint64 channel = read64(packet + 8);
    if (!sendReply(3, 8, channel) || !sendReply(3, Ack, channel) ||
        !sendGpuFixture(channel, 1, 1, true, true) ||
        !sendSceneFixture(channel, 1, 1, 1)) return 93;
    if (inconsistent)
        return sendSceneFixture(channel, 1, 2, 1, true) ? 0 : 95;
    if (!sendReply(3, 9, channel) || !sendReply(3, 8, channel) ||
        !sendGpuFixture(channel, 1, 2, true, true) ||
        !sendSceneFixture(channel, 1, 2, 2) ||
        !sendGpuFixture(channel, 2, 3, true, true) ||
        !sendSceneFixture(channel, 2, 3, 3) ||
        ::send(client, "D", 1, MSG_NOSIGNAL) != 1) return 93;
    ::close(client);
    return 0;
}

int gpuFixtureWorker()
{
    if (!sendReply(3, Ready, 0)) return 60;
    char packet[HeaderSize + 255], ancillary[CMSG_SPACE(sizeof(int))];
    struct iovec vec = {packet, sizeof(packet)};
    struct msghdr message = {};
    message.msg_iov = &vec;
    message.msg_iovlen = 1;
    message.msg_control = ancillary;
    message.msg_controllen = sizeof(ancillary);
    if (::recvmsg(3, &message, MSG_CMSG_CLOEXEC) < HeaderSize || read32(packet + 4) != Open)
        return 61;
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    if (!header || header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS ||
        header->cmsg_len != CMSG_LEN(sizeof(int))) return 62;
    int client = -1;
    std::memcpy(&client, CMSG_DATA(header), sizeof(client));
    const quint64 channel = read64(packet + 8);
    if (!sendReply(3, 8, channel) || !sendReply(3, Ack, channel) ||
        !sendGpuFixture(channel, 1, 1, true) ||
        !sendReply(3, 9, channel) || !sendReply(3, 8, channel)) return 63;
    char marker = 0;
    if (::recv(client, &marker, 1, 0) != 1 || marker != '2' ||
        !sendGpuFixture(channel, 1, 2, false) ||
        !sendGpuFixture(channel, 2, 3, true) || !sendReply(3, 9, channel)) return 64;
    if (::recv(client, &marker, 1, 0) != 1 || marker != '3' ||
        !sendGpuFixture(channel, 2, 4, false) ||
        ::send(client, "D", 1, MSG_NOSIGNAL) != 1) return 65;
    ::close(client);
    return 0;
}
#endif

int fakeWorker(bool rejectOpen, bool disconnectOpen, bool disconnectOnClose, bool exitAfterReady,
               bool sendFrames, bool sendFrameBeforeUi, bool sendKeyboard, bool receiveResize,
               bool sendBurst, bool sendStaleFrame, bool webViewBridge, int settingsMode)
{
    struct Channel {
        quint64 id;
        int fd;
    };
    Channel channels[32];
    int channelCount = 0;
    quint64 settingsGeneration = 0;
    if (!sendReply(3, Ready, 0)) return 21;
    if (exitAfterReady) {
        usleep(200000);
        return 0;
    }
    for (;;) {
        char packet[HeaderSize + 255];
        char control[CMSG_SPACE(sizeof(int) * 8)];
        struct iovec vector;
        vector.iov_base = packet;
        vector.iov_len = sizeof(packet);
        struct msghdr message = {};
        message.msg_iov = &vector;
        message.msg_iovlen = 1;
        message.msg_control = control;
        message.msg_controllen = sizeof(control);
        const ssize_t count = ::recvmsg(3, &message, MSG_CMSG_CLOEXEC);
        if (count < HeaderSize || (message.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) ||
            std::memcmp(packet, "MGR1", 4) != 0) return 22;
        int receivedFd = -1;
        int receivedCount = 0;
        for (struct cmsghdr *header = CMSG_FIRSTHDR(&message); header;
             header = CMSG_NXTHDR(&message, header)) {
            if (header->cmsg_level != SOL_SOCKET || header->cmsg_type != SCM_RIGHTS ||
                header->cmsg_len != CMSG_LEN(sizeof(int))) return 23;
            std::memcpy(&receivedFd, CMSG_DATA(header), sizeof(receivedFd));
            ++receivedCount;
        }
        const quint32 type = read32(packet + 4);
        const quint64 channelId = read64(packet + 8);
        const quint32 uid = read32(packet + 16);
        const quint32 pid = read32(packet + 20);
        const quint32 packageLength = read32(packet + 24);
        if (type == Open) {
            if (count != HeaderSize + packageLength || receivedCount != 1 || !channelId ||
                uid != 12000 || pid != 50001 || packageLength != 15 ||
                std::memcmp(packet + HeaderSize, "org.example.app", packageLength) != 0) return 24;
            if (rejectOpen) {
                ::close(receivedFd);
                if (!sendReply(3, Nack, channelId)) return 25;
                continue;
            }
            if (channelCount == 32) return 26;
            channels[channelCount++] = Channel{channelId, receivedFd};
            if (sendFrameBeforeUi) {
                if (!sendSmallFrame(4, channelId)) return 39;
                if (!sendFrameDiagnostic(3, 18, channelId)) return 41;
                if (!sendReply(3, 8, channelId)) return 40;
            }
            if (sendBurst) {
                for (quint64 sequence = 1; sequence <= 64; ++sequence)
                    if (!sendSmallFrame(4, channelId, sequence)) return 49;
                if (!sendReply(3, 8, channelId)) return 50;
            }
            if (sendFrames) {
                if (!sendReply(3, 8, channelId)) return 36;
            }
            if ((sendKeyboard || receiveResize) && !sendReply(3, 8, channelId)) return 44;
            if (sendStaleFrame) {
                if (!sendReply(3, 8, channelId) || !sendReply(3, 9, channelId) ||
                    !sendReply(3, 8, channelId)) return 51;
            }
            if (!sendReply(3, Ack, channelId)) return 27;
            if (webViewBridge &&
                (!sendReply(3, 8, channelId) ||
                 !sendWebViewRequest(3, channelId, 1, 77, 9,
                                     QByteArray("{\"userAgent\":\"test\"}")))) return 70;
            if (sendStaleFrame &&
                (!sendSmallFrame(4, channelId, 1, 1, 17) ||
                 !sendSmallFrame(4, channelId, 2, 2, 33))) return 52;
            if (sendKeyboard && !sendKeyboardShow(3, channelId, 5)) return 45;
            if (sendFrames) {
                if (!sendFrame(4, channelId, 1, true)) return 37;
                if (!sendFrameDiagnostic(3, 18, channelId)) return 42;
                if (!sendFrame(4, channelId, 2, false)) return 38;
                if (!sendFrameDiagnostic(3, 19, channelId)) return 43;
            }
            if (disconnectOpen) {
                if (!sendReply(3, Disconnected, channelId)) return 28;
                ::close(receivedFd);
                --channelCount;
            }
        } else if (type == Close) {
            if (count != HeaderSize || receivedCount || uid || pid || packageLength) return 29;
            for (int i = 0; i < channelCount; ++i) {
                if (channels[i].id == channelId) {
                    ::close(channels[i].fd);
                    channels[i] = channels[--channelCount];
                    break;
                }
            }
            if ((sendKeyboard || receiveResize) && !sendReply(3, 9, channelId)) return 46;
            if (disconnectOnClose && !sendReply(3, Disconnected, channelId)) return 34;
            if (webViewBridge && !sendReply(3, 9, channelId)) return 76;
            if (!sendReply(3, Ack, channelId)) return 30;
            if (disconnectOnClose && !sendReply(3, Disconnected, channelId)) return 35;
        } else if (type == 25 && webViewBridge) {
            if (count != HeaderSize + 8 || receivedCount || packageLength != 8 ||
                channelId != 16 || uid != 77 || pid != ((6u << 16) | 7u) ||
                read64(packet + HeaderSize) != 1) return 71;
        } else if (type == 26 && webViewBridge) {
            const QByteArray expected("{\"operation\":\"editorState\"}");
            if (count != HeaderSize + 8 + expected.size() || receivedCount ||
                packageLength != quint32(8 + expected.size()) || channelId != 16 || uid != 77 ||
                read64(packet + HeaderSize) != 1 ||
                std::memcmp(packet + HeaderSize + 8, expected.constData(), size_t(expected.size())) != 0)
                return 72;
        } else if (type == 27 && webViewBridge) {
            if (count != HeaderSize + 8 + 11 || receivedCount || packageLength != 19 ||
                channelId != 16 || uid != 77 || read64(packet + HeaderSize) != 1 ||
                std::memcmp(packet + HeaderSize + 8, "{\"ok\":true}", 11) != 0) return 73;
        } else if (type == 23 && webViewBridge) {
            if (count != HeaderSize + 8 + 13 || receivedCount || packageLength != 21 ||
                channelId != 16 || uid != 77 || !pid ||
                read64(packet + HeaderSize) != 1 ||
                std::memcmp(packet + HeaderSize + 8, "{\"call\":true}", 13) != 0) return 74;
            if (!sendWebViewCallResult(3, channelId, 1, pid, QByteArray("{\"ok\":true}"))) return 75;
        } else if (type == 21 && receiveResize) {
            if (count != HeaderSize + 24 || receivedCount || packageLength != 24 ||
                read64(packet + HeaderSize) != 1 ||
                !((uid == 480 && pid == 800 && read32(packet + HeaderSize + 8) == 160 &&
                   read32(packet + HeaderSize + 12) == 0 && read64(packet + HeaderSize + 16) == 0) ||
                  (uid == 800 && pid == 480 && read32(packet + HeaderSize + 8) == 160 &&
                   read32(packet + HeaderSize + 12) == 1 && read64(packet + HeaderSize + 16) == 73)))
                return 47;
            if (!sendKeyboardShow(3, channelId, 5)) return 48;
        } else if (type == 30 && settingsMode) {
            if (count != HeaderSize || receivedCount || channelId != quint64(0x7fffffffffffffffULL) ||
                uid || pid || packageLength) return 80;
            if (settingsMode == 3) return 0;
            if (settingsMode == 6) {
                ++settingsGeneration;
                if (!sendReply(3, 8, channelId) || !sendReply(3, Ack, channelId)) return 87;
                continue;
            }
            if (settingsMode == 5) {
                if (!sendReply(3, 8, channelId)) return 85;
                sleep(10);
                return 86;
            }
            if (settingsMode == 4) {
                if (!sendReply(3, 8, channelId) || !sendReply(3, 9, channelId) ||
                    !sendReply(3, Nack, channelId)) return 84;
            } else if (settingsMode == 2) {
                if (!sendReply(3, Nack, channelId)) return 81;
            } else {
                if (!sendReply(3, 8, channelId)) return 82;
                usleep(300000);
                if (!sendReply(3, Ack, channelId) || !sendReply(3, 9, channelId)) return 83;
            }
        } else if (type == 31 && settingsMode == 6) {
            if (count != HeaderSize + 8 || receivedCount ||
                channelId != quint64(0x7fffffffffffffffULL) || uid || pid ||
                packageLength != 8 || read64(packet + HeaderSize) != settingsGeneration)
                return 88;
            if (!sendReply(3, 9, channelId)) return 89;
        } else if (type == Stop) {
            if (count != HeaderSize || receivedCount || channelId || uid || pid || packageLength) return 31;
            for (int i = 0; i < channelCount; ++i) ::close(channels[i].fd);
            return sendReply(3, Ack, 0) ? 0 : 32;
        } else {
            if (receivedFd >= 0) ::close(receivedFd);
            return 33;
        }
    }
}

bool openTestChannel(SharedMicrogSupervisor *supervisor, quint64 id, int *clientFd,
                     QString *error)
{
    int sockets[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0) return false;
    if (!supervisor->openChannel(QStringLiteral("org.example.app"), 12000, 50001, id,
                                 sockets[0], error)) {
        ::close(sockets[0]);
        ::close(sockets[1]);
        return false;
    }
    ::close(sockets[0]);
    *clientFd = sockets[1];
    return true;
}

bool check(bool value, const char *description)
{
    if (!value) std::fprintf(stderr, "FAIL: %s\n", description);
    return value;
}

#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
bool sceneTransportTest(bool inconsistent = false)
{
        QTemporaryDir directory;
        if (!directory.isValid()) return false;
        const QByteArray path = QFile::encodeName(directory.path() + QStringLiteral("/wayland"));
        sockaddr_un address = {};
        address.sun_family = AF_UNIX;
        if (path.size() >= int(sizeof(address.sun_path))) return false;
        std::memcpy(address.sun_path, path.constData(), size_t(path.size()) + 1);
        const int wayland = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (wayland < 0 || ::bind(wayland, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 ||
            ::listen(wayland, 1) != 0) {
            if (wayland >= 0) ::close(wayland);
            return false;
        }
        const QByteArray oldDisplay = qgetenv("WAYLAND_DISPLAY");
        qputenv("WAYLAND_DISPLAY", path);
        SharedMicrogSupervisor supervisor;
        int client = -1, scenes = 0;
        bool valid = true;
        bool died = false;
        sawInconsistentScene = false;
        QEventLoop loop;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::workerDied, &loop, [&]() {
            died = true;
            loop.quit();
        });
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationSceneChanged,
            [&](quint64 channel, quint64 generation, const PreviewSceneFrame &commands, int width, int height, quint64 surfaceEpoch) {
                ++scenes;
                valid = valid && channel == 78 && generation == quint64(scenes) &&
                        width == (scenes == 1 ? 480 : 800) &&
                        height == (scenes == 1 ? 800 : 480) && surfaceEpoch == 42 && commands.size() == 251 &&
                        commands.last().eglFrame && commands.last().eglFrame->importTexture;
            });
        QString error;
        bool ok = supervisor.configure(QCoreApplication::applicationFilePath(),
                        QStringList() << (inconsistent ? QStringLiteral("--fake-worker-scene-invalid")
                                                       : QStringLiteral("--fake-worker-scene")), &error) &&
                  openTestChannel(&supervisor, 78, &client, &error);
        if (ok) {
            QSocketNotifier marker(client, QSocketNotifier::Read);
            bool done = false;
            QObject::connect(&marker, &QSocketNotifier::activated, &loop, [&](int) {
                char byte = 0;
                done = ::recv(client, &byte, 1, 0) == 1 && byte == 'D';
                loop.quit();
            });
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            if (!died) loop.exec();
            ok = inconsistent ? died && sawInconsistentScene && valid && scenes == 1
                              : done && valid && scenes == 2;
            ::close(client);
        }
        supervisor.stop();
        if (oldDisplay.isEmpty()) qunsetenv("WAYLAND_DISPLAY");
        else qputenv("WAYLAND_DISPLAY", oldDisplay);
        ::close(wayland);
        return ok;
}

bool gpuOwnerBoundaryTest()
{
    QTemporaryDir directory;
    if (!directory.isValid()) return false;
    const QByteArray path = QFile::encodeName(directory.path() + QStringLiteral("/wayland"));
    sockaddr_un address = {};
    address.sun_family = AF_UNIX;
    if (path.size() >= int(sizeof(address.sun_path))) return false;
    std::memcpy(address.sun_path, path.constData(), size_t(path.size()) + 1);
    int wayland = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (wayland < 0 || ::bind(wayland, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 ||
        ::listen(wayland, 1) != 0) {
        if (wayland >= 0) ::close(wayland);
        return false;
    }
    const QByteArray oldDisplay = qgetenv("WAYLAND_DISPLAY");
    qputenv("WAYLAND_DISPLAY", path);
    SharedMicrogSupervisor supervisor;
    int client = -1, starts = 0, finishes = 0, accepted = 0;
    bool markerFailure = false;
    QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationUiChanged,
        [&](quint64, bool active) {
            if (active && ++starts == 2) {
                if (::send(client, "2", 1, MSG_NOSIGNAL) != 1) markerFailure = true;
            } else if (!active && ++finishes == 2) {
                if (::send(client, "3", 1, MSG_NOSIGNAL) != 1) markerFailure = true;
            }
        });
    supervisor.setGpuFrameHandler([&](AuroraDmaBufFrame &&frame,
                                      const std::function<void(quint64, bool)> &completion) {
        if (frame.channel != 77 || frame.generation != quint64(accepted + 1)) return false;
        ++accepted;
        completion(frame.id, true);
        return true;
    });
    QString error;
    bool ok = supervisor.configure(QCoreApplication::applicationFilePath(),
                                  QStringList() << QStringLiteral("--fake-worker-gpu-owner"), &error) &&
              openTestChannel(&supervisor, 77, &client, &error);
    if (ok) {
        QEventLoop loop;
        QSocketNotifier marker(client, QSocketNotifier::Read);
        bool done = false;
        QObject::connect(&marker, &QSocketNotifier::activated, &loop, [&](int) {
            char byte = 0;
            done = ::recv(client, &byte, 1, 0) == 1 && byte == 'D';
            loop.quit();
        });
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        loop.exec();
        ok = done && !markerFailure && starts == 2 && finishes == 2 && accepted == 2;
        ::close(client);
    }
    supervisor.stop();
    if (oldDisplay.isEmpty()) qunsetenv("WAYLAND_DISPLAY");
    else qputenv("WAYLAND_DISPLAY", oldDisplay);
    ::close(wayland);
    return ok;
}
#endif
}

int main(int argc, char **argv)
{
    bool workerMode = false, rejectOpen = false, disconnectOpen = false, disconnectOnClose = false;
    bool sendFrames = false, sendFrameBeforeUi = false, sendKeyboard = false, receiveResize = false, sendBurst = false, sendStaleFrame = false;
    bool exitAfterReady = false, gpu = false, failGpu = false, webViewBridge = false;
    bool delayedReady = false;
    int settingsMode = 0;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    bool gpuOwnerFixture = false, sceneFixture = false, sceneInconsistent = false;
#endif
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--shared-microg-worker") == 0) workerMode = true;
        else if (std::strcmp(argv[i], "--fake-worker-reject") == 0) rejectOpen = true;
        else if (std::strcmp(argv[i], "--fake-worker-disconnect") == 0) disconnectOpen = true;
        else if (std::strcmp(argv[i], "--fake-worker-disconnect-on-close") == 0) disconnectOnClose = true;
        else if (std::strcmp(argv[i], "--fake-worker-exit-after-ready") == 0) exitAfterReady = true;
        else if (std::strcmp(argv[i], "--fake-worker-frames") == 0) sendFrames = true;
        else if (std::strcmp(argv[i], "--fake-worker-frame-before-ui") == 0) sendFrameBeforeUi = true;
        else if (std::strcmp(argv[i], "--fake-worker-keyboard") == 0) sendKeyboard = true;
        else if (std::strcmp(argv[i], "--fake-worker-resize") == 0) receiveResize = true;
        else if (std::strcmp(argv[i], "--fake-worker-burst") == 0) sendBurst = true;
        else if (std::strcmp(argv[i], "--fake-worker-stale-frame") == 0) sendStaleFrame = true;
        else if (std::strcmp(argv[i], "--fake-worker-webview") == 0) webViewBridge = true;
        else if (std::strcmp(argv[i], "--fake-worker-delayed-ready") == 0) delayedReady = true;
        else if (std::strcmp(argv[i], "--fake-worker-settings") == 0) settingsMode = 1;
        else if (std::strcmp(argv[i], "--fake-worker-settings-reject") == 0) settingsMode = 2;
        else if (std::strcmp(argv[i], "--fake-worker-settings-exit") == 0) settingsMode = 3;
        else if (std::strcmp(argv[i], "--fake-worker-settings-launch-fails") == 0) settingsMode = 4;
        else if (std::strcmp(argv[i], "--fake-worker-settings-timeout") == 0) settingsMode = 5;
        else if (std::strcmp(argv[i], "--fake-worker-settings-close") == 0) settingsMode = 6;
        else if (std::strcmp(argv[i], "--gpu-canvas") == 0) gpu = true;
        else if (std::strcmp(argv[i], "--fake-worker-gpu-fails") == 0) failGpu = true;
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        else if (std::strcmp(argv[i], "--fake-worker-gpu-owner") == 0) gpuOwnerFixture = true;
        else if (std::strcmp(argv[i], "--fake-worker-scene") == 0) sceneFixture = true;
        else if (std::strcmp(argv[i], "--fake-worker-scene-invalid") == 0) {
            sceneFixture = true;
            sceneInconsistent = true;
        }
#endif
    }
    if (workerMode && gpu && failGpu) {
        QFile marker(QString::fromLocal8Bit(qgetenv("MEGLER_TEST_GPU_MARKER")));
        if (!marker.open(QIODevice::WriteOnly)) return 3;
        return 2;
    }
    if (workerMode) {
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
        if (gpuOwnerFixture) return gpu ? gpuFixtureWorker() : 66;
        if (sceneFixture) return gpu ? sceneFixtureWorker(sceneInconsistent) : 94;
#endif
        if (delayedReady) usleep(400000);
        return fakeWorker(rejectOpen, disconnectOpen, disconnectOnClose, exitAfterReady,
                          sendFrames, sendFrameBeforeUi, sendKeyboard, receiveResize,
                          sendBurst, sendStaleFrame, webViewBridge, settingsMode);
    }

    QCoreApplication app(argc, argv);
    qInstallMessageHandler(captureDiagnostics);
    {
        SharedMicrogSupervisor supervisor;
        QString error;
        if (!supervisor.configure(QCoreApplication::applicationFilePath(),
                                  QStringList() << QStringLiteral("--fake-worker-settings-close"), &error) ||
            !supervisor.startRetained(&error)) return 1;
        for (int attempt = 0; attempt < 2; ++attempt) {
            bool accepted = false, closed = false, sent = false;
            quint64 channel = 0;
            QEventLoop loop;
            QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationUiChanged,
                             &loop, [&](quint64 id, bool active) {
                if (active) channel = id;
                else { closed = true; loop.quit(); }
            });
            if (!supervisor.requestSettingsAsync([&](bool success, const QString &) {
                    accepted = success;
                    if (success) sent = supervisor.closeAuthenticationUi(channel);
                    else loop.quit();
                }, &error)) return 1;
            QTimer::singleShot(4000, &loop, &QEventLoop::quit);
            loop.exec();
            if (!check(accepted && sent && closed && !supervisor.authenticationGeneration(channel),
                       "settings close carries the active generation and permits reopening")) return 1;
        }
        supervisor.stop();
    }
    for (int mode = 1; mode <= 5; ++mode) {
        SharedMicrogSupervisor supervisor;
        QString error;
        const QString argument = mode == 1 ? QStringLiteral("--fake-worker-settings") :
            mode == 2 ? QStringLiteral("--fake-worker-settings-reject") :
            mode == 3 ? QStringLiteral("--fake-worker-settings-exit") :
            mode == 4 ? QStringLiteral("--fake-worker-settings-launch-fails") :
                        QStringLiteral("--fake-worker-settings-timeout");
        if (!supervisor.configure(QCoreApplication::applicationFilePath(), QStringList() << argument, &error) ||
            !supervisor.startRetained(&error)) return 1;
        int starts = 0, finishes = 0;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationUiChanged,
                         [&](quint64, bool active) { active ? ++starts : ++finishes; });
        const int attempts = mode == 1 ? 2 : 1;
        for (int i = 0; i < attempts; ++i) {
            bool done = false, accepted = false, timerFired = false;
            QEventLoop loop;
            QTimer::singleShot(50, &loop, [&]() { timerFired = !done; });
            QTimer::singleShot(mode == 5 ? 8000 : 4000, &loop, &QEventLoop::quit);
            if (!supervisor.requestSettingsAsync([&](bool success, const QString &) {
                    done = true;
                    accepted = success;
                    if (mode != 1) loop.quit();
                }, &error)) return 1;
            if (mode == 1) {
                QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationUiChanged,
                                 &loop, [&](quint64, bool active) { if (!active && done) loop.quit(); });
            }
            loop.exec();
            if (!check(done && accepted == (mode == 1) &&
                       (mode != 1 || (timerFired && starts == i + 1 && finishes == i + 1)) &&
                       (mode != 4 || (starts == 1 && finishes == 1)),
                       "settings request reports result without blocking and permits reopening")) return 1;
        }
        supervisor.stop();
    }
    {
        SharedMicrogSupervisor supervisor;
        QString error;
        bool completed = false, accepted = false;
        int client = -1;
        if (!supervisor.configure(QCoreApplication::applicationFilePath(),
                                  QStringList() << QStringLiteral("--fake-worker-settings"), &error) ||
            !supervisor.startRetained(&error) ||
            !supervisor.requestSettingsAsync([&](bool success, const QString &) {
                completed = true;
                accepted = success;
            }, &error) ||
            !openTestChannel(&supervisor, 123, &client, &error) ||
            !check(completed && accepted, "settings reply is handled while opening another channel"))
            return 1;
        supervisor.closeChannel(123);
        ::close(client);
        supervisor.stop();
    }
    {
        SharedMicrogSupervisor supervisor;
        QString error;
        bool timerBeforeReady = false;
        bool ready = false;
        QEventLoop loop;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::workerReady, &loop, [&]() {
            ready = true;
            loop.quit();
        });
        QTimer::singleShot(50, &loop, [&]() { timerBeforeReady = !ready; });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        if (!supervisor.configure(QCoreApplication::applicationFilePath(),
                                  QStringList() << QStringLiteral("--fake-worker-delayed-ready"), &error) ||
            !supervisor.startRetainedAsync(&error) || supervisor.isReady())
            return 1;
        loop.exec();
        if (!check(ready && timerBeforeReady && supervisor.isReady(),
                   "event loop remains responsive while worker starts")) return 1;
        supervisor.stop();
    }
#if defined(MG_EXPERIMENTAL_GPU_COMPOSITION) && defined(MG_EXPERIMENTAL_GPU_CANVAS)
    if (!check(gpuOwnerBoundaryTest(), "GPU frames cannot cross sign-in generations")) return 1;
    if (!check(sceneTransportTest(), "scene resources and chunks respect UI generations")) return 1;
    if (!check(sceneTransportTest(true), "inconsistent scene chunk sizes terminate the worker")) return 1;
#endif
    const QString realWorker = QString::fromLocal8Bit(qgetenv("MEGLER_SHARED_MICROG_TEST_WORKER"));
    if (!realWorker.isEmpty()) {
        const QString apk = QString::fromLocal8Bit(qgetenv("MEGLER_SHARED_MICROG_TEST_APK"));
        const QString androidRoot = QString::fromLocal8Bit(qgetenv("MEGLER_SHARED_MICROG_TEST_ANDROID_ROOT"));
        if (apk.isEmpty() || androidRoot.isEmpty()) return 2;
        QTemporaryDir temporary;
        if (!temporary.isValid()) return 3;
        const QString dataDir = QDir(temporary.path()).filePath(QStringLiteral("data"));
        const QString appsDir = QDir(temporary.path()).filePath(QStringLiteral("apps"));
        if (!QDir().mkpath(dataDir) || !QDir().mkpath(appsDir)) return 4;
        QFile appsFile(QDir(appsDir).filePath(QStringLiteral("apps.txt")));
        if (!appsFile.open(QIODevice::WriteOnly | QIODevice::Text) ||
            appsFile.write("example.client1\t\tClient\t1.0\t1\n") < 0)
            return 5;
        appsFile.close();

        SharedMicrogSupervisor supervisor;
        const QStringList workerArguments = QStringList()
            << QStringLiteral("--apk=") + apk
            << QStringLiteral("--data-dir=") + dataDir
            << QStringLiteral("--android-root=") + androidRoot
            << QStringLiteral("--apps-dir=") + appsDir;
        QString error;
        if (!supervisor.configure(realWorker, workerArguments, &error)) return 6;
        int sockets[2];
        if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0) return 7;
        const bool opened = supervisor.openChannel(QStringLiteral("example.client1"), 11001, 50001,
                                                    1, sockets[0], &error);
        ::close(sockets[0]);
        if (opened) supervisor.closeChannel(1);
        char byte = 0;
        struct pollfd descriptor = { sockets[1], POLLIN | POLLHUP, 0 };
        const int ready = ::poll(&descriptor, 1, 15000);
        const ssize_t result = ready > 0 ? ::read(sockets[1], &byte, 1) : -1;
        ::close(sockets[1]);
        if (!opened || result != 0) {
            std::fprintf(stderr, "Real worker supervisor integration failed: %s\n", qPrintable(error));
            return 8;
        }
        std::puts("Real worker opened and closed through SharedMicrogSupervisor");
        return 0;
    }

    const QString program = QCoreApplication::applicationFilePath();
    QString error;
    bool ok = true;
    int clientFd = -1;
    {
        QTemporaryDir temporary;
        const QByteArray oldDisplay = qgetenv("WAYLAND_DISPLAY");
        const bool hadDisplay = std::getenv("WAYLAND_DISPLAY") != nullptr;
        const QByteArray socketPath = QFile::encodeName(temporary.path() + QStringLiteral("/wayland-test"));
        const QByteArray markerPath = QFile::encodeName(temporary.path() + QStringLiteral("/gpu-attempt"));
        int listener = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        struct sockaddr_un address = {};
        address.sun_family = AF_UNIX;
        ok &= check(temporary.isValid() && listener >= 0 &&
                    socketPath.size() < static_cast<int>(sizeof(address.sun_path)),
                    "create fake Wayland socket");
        if (listener >= 0 && socketPath.size() < static_cast<int>(sizeof(address.sun_path))) {
            std::memcpy(address.sun_path, socketPath.constData(), static_cast<size_t>(socketPath.size()) + 1);
            ok &= check(::bind(listener, reinterpret_cast<struct sockaddr *>(&address), sizeof(address)) == 0,
                        "bind fake Wayland socket");
            qputenv("WAYLAND_DISPLAY", socketPath);
            qputenv("MEGLER_TEST_GPU_MARKER", markerPath);
            SharedMicrogSupervisor supervisor;
            int deaths = 0;
            QObject::connect(&supervisor, &SharedMicrogSupervisor::workerDied, [&] { ++deaths; });
            ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-gpu-fails"), &error),
                        "configure GPU startup failure fixture");
            ok &= check(supervisor.startRetained(&error), "retry worker with software after GPU startup failure");
            ok &= check(QFile::exists(QString::fromLocal8Bit(markerPath)), "GPU startup was attempted");
            ok &= check(deaths == 0, "failed GPU attempt does not report worker death");
            ok &= check(openTestChannel(&supervisor, 19, &clientFd, &error),
                        "fallback worker accepts a client");
            if (clientFd >= 0) {
                supervisor.closeChannel(19);
                ::close(clientFd);
                clientFd = -1;
            }
            supervisor.releaseRetention();
            SharedMicrogSupervisor asyncSupervisor;
            int asyncDeaths = 0;
            bool asyncReady = false;
            QEventLoop asyncLoop;
            QObject::connect(&asyncSupervisor, &SharedMicrogSupervisor::workerDied,
                             [&]() { ++asyncDeaths; });
            QObject::connect(&asyncSupervisor, &SharedMicrogSupervisor::workerReady,
                             &asyncLoop, [&]() { asyncReady = true; asyncLoop.quit(); });
            QTimer::singleShot(3000, &asyncLoop, &QEventLoop::quit);
            ok &= check(asyncSupervisor.configure(program,
                        QStringList() << QStringLiteral("--fake-worker-gpu-fails"), &error),
                        "configure asynchronous GPU startup failure fixture");
            ok &= check(asyncSupervisor.startRetainedAsync(&error), "start asynchronous GPU worker");
            asyncLoop.exec();
            ok &= check(asyncReady && asyncDeaths == 0,
                        "asynchronous GPU startup retries without reporting worker death");
            asyncSupervisor.releaseRetention();
        }
        if (listener >= 0) ::close(listener);
        if (hadDisplay) qputenv("WAYLAND_DISPLAY", oldDisplay);
        else qunsetenv("WAYLAND_DISPLAY");
        qunsetenv("MEGLER_TEST_GPU_MARKER");
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList(), &error), "configure retained worker");
        ok &= check(supervisor.startRetained(&error), "start worker without clients");
        ok &= check(openTestChannel(&supervisor, 17, &clientFd, &error), "open retained worker channel");
        if (clientFd >= 0) {
            supervisor.closeChannel(17);
            ::close(clientFd);
            clientFd = -1;
            ok &= check(!openTestChannel(&supervisor, 17, &clientFd, &error),
                        "worker survives last channel and remembers its ID");
            ok &= check(openTestChannel(&supervisor, 18, &clientFd, &error),
                        "retained worker accepts another client");
            if (clientFd >= 0) {
                supervisor.closeChannel(18);
                ::close(clientFd);
                clientFd = -1;
            }
            supervisor.releaseRetention();
            ok &= check(openTestChannel(&supervisor, 17, &clientFd, &error),
                        "released worker stops and starts afresh");
            if (clientFd >= 0) {
                supervisor.closeChannel(17);
                ::close(clientFd);
                clientFd = -1;
            }
        }
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-exit-after-ready"),
                                         &error), "configure exiting retained worker");
        bool died = false;
        QEventLoop loop;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::workerDied, &loop, [&]() {
            died = true;
            loop.quit();
        });
        const bool started = supervisor.startRetained(&error);
        ok &= check(started, "start exiting retained worker");
        if (started) {
            QTimer::singleShot(3000, &loop, &QEventLoop::quit);
            loop.exec();
            ok &= check(died, "detect retained worker exit without clients");
            if (died)
                ok &= check(supervisor.startRetained(&error), "restart an exited retained worker");
        }
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-reject"),
                                         &error), "configure rejecting fixture");
        int sockets[2];
        ok &= check(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0,
                    "create rejected channel");
        if (ok) {
            ok &= check(!supervisor.openChannel(QStringLiteral("org.example.app"), 12000, 50001,
                                                11, sockets[0], &error) && !error.isEmpty(),
                        "propagate worker NACK without claiming a channel");
            ::close(sockets[0]);
            ::close(sockets[1]);
        }
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-disconnect-on-close"),
                                         &error), "configure worker fixture");
        clientFd = -1;
        ok &= check(openTestChannel(&supervisor, 12, &clientFd, &error),
                    "send OPEN with identity and one descriptor");
        int secondClientFd = -1;
        ok &= check(openTestChannel(&supervisor, 14, &secondClientFd, &error),
                    "open a second channel on the same worker");
        if (clientFd >= 0 && secondClientFd >= 0) {
            supervisor.closeChannel(12);
            char byte = 0;
            ok &= check(::read(clientFd, &byte, 1) == 0, "CLOSE shuts down the bridge descriptor");
            int sockets[2];
            ok &= check(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0,
                        "create duplicate channel");
            if (ok) {
                ok &= check(!supervisor.openChannel(QStringLiteral("org.example.app"), 12000, 50001,
                                                    12, sockets[0], &error) && !error.isEmpty(),
                            "reject channel ID reuse while worker is alive");
                ::close(sockets[0]);
                ::close(sockets[1]);
            }
            QEventLoop loop;
            QTimer::singleShot(50, &loop, &QEventLoop::quit);
            loop.exec();
            int thirdClientFd = -1;
            ok &= check(openTestChannel(&supervisor, 15, &thirdClientFd, &error),
                        "ignore late DISCONNECTED after local CLOSE");
            if (thirdClientFd >= 0) {
                supervisor.closeChannel(15);
                ::close(thirdClientFd);
            }
            supervisor.closeChannel(14);
            ::close(clientFd);
            ::close(secondClientFd);
        }
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-disconnect"),
                                         &error), "configure disconnect fixture");
        bool disconnected = false;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::channelDisconnected,
                         [&disconnected](quint64 channelId) { disconnected = channelId == 13; });
        clientFd = -1;
        ok &= check(openTestChannel(&supervisor, 13, &clientFd, &error),
                    "open channel before asynchronous disconnect");
        if (clientFd >= 0) {
            QEventLoop loop;
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            QObject::connect(&supervisor, &SharedMicrogSupervisor::channelDisconnected,
                             &loop, &QEventLoop::quit);
            timeout.start(3000);
            loop.exec();
            char byte = 0;
            ok &= check(disconnected && ::read(clientFd, &byte, 1) == 0,
                        "DISCONNECTED revokes the local bridge");
            ::close(clientFd);
        }
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-frame-before-ui"),
                                         &error), "configure frame-before-UiStarted fixture");
        int frameClientFd = -1;
        int frameCount = 0, uiStartedCount = 0;
        quint64 readyChannel = 0;
        quint64 nonzeroBytes = 0, receivedEpoch = 0;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationUiChanged,
                         [&uiStartedCount](quint64, bool active) {
            if (active) ++uiStartedCount;
        });
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationFrameChanged,
                         [&frameCount, &readyChannel, &nonzeroBytes, &receivedEpoch]
                         (quint64 channelId, const QImage &frame, quint64 surfaceEpoch) {
            ++frameCount;
            receivedEpoch = surfaceEpoch;
            if (!frame.isNull()) {
                readyChannel = channelId;
                const quint64 bytes = static_cast<quint64>(frame.width()) *
                                      static_cast<quint64>(frame.height()) * 4;
                const unsigned char *pixels = frame.constBits();
                for (quint64 i = 0; i < bytes; ++i)
                    if (pixels[i]) ++nonzeroBytes;
            }
        });
        ok &= check(openTestChannel(&supervisor, 20, &frameClientFd, &error),
                    "open frame-before-UiStarted channel");
        if (frameClientFd >= 0) {
            QEventLoop loop;
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            timeout.start(3000);
            loop.exec();
            supervisor.closeChannel(20);
            ::close(frameClientFd);
        }
        ok &= check(uiStartedCount == 1, "UiStarted activates frame-before-UiStarted channel");
        ok &= check(frameCount == 1 && readyChannel == 20,
                    "saved frame is emitted after UI activation without another frame");
        ok &= check(nonzeroBytes > 0 && receivedEpoch == 42, "saved frame carries pixels and surface epoch");
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-stale-frame"),
                                         &error), "configure stale frame fixture");
        int frameClientFd = -1, activeCount = 0, staleFrames = 0, currentFrames = 0, deaths = 0;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::workerDied, [&] { ++deaths; });
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationUiChanged,
                         [&](quint64, bool active) { if (active) ++activeCount; });
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationFrameChanged,
                         [&](quint64, const QImage &frame) {
            if (frame.constBits()[0] == 17) ++staleFrames;
            if (frame.constBits()[0] == 33) ++currentFrames;
        });
        ok &= check(openTestChannel(&supervisor, 21, &frameClientFd, &error),
                    "open stale frame fixture channel");
        if (frameClientFd >= 0) {
            QEventLoop loop;
            QTimer::singleShot(300, &loop, SLOT(quit()));
            loop.exec();
            supervisor.closeChannel(21);
            ::close(frameClientFd);
        }
        ok &= check(activeCount == 2 && !staleFrames && currentFrames == 1 && !deaths,
                    "late frames from the previous UI generation are not delivered");
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-frames"),
                                         &error), "configure frame fixture");
        int frameClientFd = -1;
        int frameCount = 0, readyCount = 0, uiStartedCount = 0;
        quint64 readyChannel = 0;
        quint64 nonzeroBytes = 0;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationUiChanged,
                         [&uiStartedCount](quint64, bool active) {
            if (active) ++uiStartedCount;
        });
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationFrameChanged,
                         [&frameCount, &readyCount, &readyChannel, &nonzeroBytes]
                         (quint64 channelId, const QImage &frame) {
            ++frameCount;
            if (!frame.isNull() && frame.width() == 800 && frame.height() == 480) {
                ++readyCount;
                readyChannel = channelId;
                for (int y = 0; y < frame.height(); ++y) {
                    const unsigned char *row = frame.constBits() + y * frame.bytesPerLine();
                    for (int x = 0; x < frame.width() * 4; ++x)
                        if (row[x]) ++nonzeroBytes;
                }
            }
        });
        ok &= check(openTestChannel(&supervisor, 19, &frameClientFd, &error),
                    "open frame fixture channel");
        if (frameClientFd >= 0) {
            QEventLoop loop;
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            timeout.start(3000);
            loop.exec();
            supervisor.closeChannel(19);
            ::close(frameClientFd);
        }
        ok &= check(uiStartedCount == 1, "UiStarted becomes ready before frames");
        ok &= check(frameCount == 2 && readyCount == 2,
                    "nonzero and later-zero complete frames are assembled");
        ok &= check(readyChannel == 19, "assembled frames retain the active channel");
        ok &= check(nonzeroBytes > 0, "first complete frame carries nonzero pixels");
        ok &= check(sawFrameDelivered && sawFrameSuppressed,
                    "frame diagnostics are accepted before and after ACK");
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-keyboard"),
                                         &error), "configure keyboard fixture");
        ok &= check(supervisor.startRetained(&error), "start retained keyboard worker");
        int keyboardCount = 0, deathCount = 0;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::workerDied,
                         [&deathCount]() { ++deathCount; });
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationKeyboardRequested,
                         [&keyboardCount](quint64 channel, int kind, int flags, int enter) {
            if ((channel == 31 || channel == 32) && kind == 3 && flags == 128 && enter == 5)
                ++keyboardCount;
        });
        for (quint64 channel = 31; channel <= 32; ++channel) {
            int clientFd = -1;
            ok &= check(openTestChannel(&supervisor, channel, &clientFd, &error),
                        "open keyboard channel");
            if (clientFd >= 0) {
                QEventLoop loop;
                QTimer::singleShot(100, &loop, SLOT(quit()));
                loop.exec();
                supervisor.closeChannel(channel);
                ::close(clientFd);
            }
        }
        ok &= check(keyboardCount == 2, "keyboard show survives channel reopen");
        ok &= check(deathCount == 0, "keyboard show does not kill retained worker");
        supervisor.releaseRetention();
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-resize"),
                                         &error), "configure resize fixture");
        bool beforeAck = false;
        int received = 0, deaths = 0;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationUiChanged,
                         [&supervisor, &beforeAck](quint64 channel, bool active) {
            if (active) beforeAck = supervisor.sendUiResize(channel, 480, 800, 160, 0);
        });
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationKeyboardRequested,
                         [&received](quint64, int, int, int) { ++received; });
        QObject::connect(&supervisor, &SharedMicrogSupervisor::workerDied,
                         [&deaths]() { ++deaths; });
        int clientFd = -1;
        ok &= check(openTestChannel(&supervisor, 40, &clientFd, &error), "open resize channel");
        ok &= check(beforeAck, "send portrait resize during channel opening");
        ok &= check(supervisor.sendUiResize(40, 800, 480, 160, 1, 73), "send landscape resize");
        ok &= check(!supervisor.sendUiResize(40, 2049, 480, 160, 1) &&
                    !supervisor.sendUiResize(40, 800, 480, 160, 4) &&
                    !supervisor.sendUiResize(41, 800, 480, 160, 1), "reject invalid resize");
        QEventLoop loop;
        QTimer::singleShot(100, &loop, SLOT(quit()));
        loop.exec();
        ok &= check(received == 2 && deaths == 0, "resize packets received without worker failure");
        if (clientFd >= 0) {
            supervisor.closeChannel(40);
            ::close(clientFd);
        }
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-burst"),
                                         &error), "configure frame burst fixture");
        int frames = 0, timerAtFrame = 0;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::authenticationFrameChanged,
                         [&supervisor, &frames, &timerAtFrame](quint64, const QImage &frame) {
            if (frame.isNull()) return;
            ++frames;
            if (frames == 1)
                QTimer::singleShot(0, &supervisor, [&frames, &timerAtFrame]() { timerAtFrame = frames; });
        });
        int clientFd = -1;
        ok &= check(openTestChannel(&supervisor, 41, &clientFd, &error), "open burst channel");
        QEventLoop loop;
        QTimer::singleShot(300, &loop, SLOT(quit()));
        loop.exec();
        ok &= check(frames == 64, "all queued frames are received");
        ok &= check(timerAtFrame > 0 && timerAtFrame < 64,
                    "frame burst yields to the GUI event loop");
        if (clientFd >= 0) {
            supervisor.closeChannel(41);
            ::close(clientFd);
        }
    }
    {
        SharedMicrogSupervisor supervisor;
        ok &= check(supervisor.configure(program, QStringList() << QStringLiteral("--fake-worker-webview"),
                                         &error), "configure WebView bridge fixture");
        bool completed = false, sendsAccepted = false;
        QObject::connect(&supervisor, &SharedMicrogSupervisor::webViewRequest, &supervisor,
                         [&](quint64 channel, quint64 generation, int operation,
                             int id, const QString &payload) {
            if (channel != 16 || generation != 1 || operation != 9 || id != 77 ||
                payload != QStringLiteral("{\"userAgent\":\"test\"}")) return;
            sendsAccepted = supervisor.sendWebViewAction(channel, id, 6, 7) &&
                    supervisor.sendWebViewText(channel, id,
                                               QStringLiteral("{\"operation\":\"editorState\"}")) &&
                    supervisor.sendWebViewProfileResult(channel, id,
                                                        QStringLiteral("{\"ok\":true}")) &&
                    supervisor.webViewCall(channel, id, QStringLiteral("{\"call\":true}")) ==
                        QStringLiteral("{\"ok\":true}");
            completed = true;
        });
        int client = -1;
        ok &= check(openTestChannel(&supervisor, 16, &client, &error),
                    "open WebView bridge fixture channel");
        if (client >= 0) {
            QEventLoop loop;
            QTimer timeout;
            timeout.setSingleShot(true);
            QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
            QObject::connect(&supervisor, &SharedMicrogSupervisor::webViewRequest,
                             &loop, &QEventLoop::quit);
            timeout.start(5000);
            loop.exec();
            ok &= check(completed && sendsAccepted,
                        "WebView requests, actions, profile replies, and synchronous bridge calls round-trip");
            supervisor.closeChannel(16);
            ::close(client);
        }
    }
    return ok ? 0 : 1;
}
