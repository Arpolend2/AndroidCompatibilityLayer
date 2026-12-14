#include "input_devices.h"

#include "../core/include/megler.h"

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QSocketNotifier>
#include <QTimer>
#include <QtGlobal>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>

#ifdef __linux__
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace AuroraInput {

Kind classify(const Capabilities &caps)
{
    // (A touch pad or screen reports absolute multi-touch: it is the Qt pointer's, not a mouse or a controller.)
    if (caps.hasAbs(AbsMtSlot)) return Kind::None;
    if (caps.hasKey(BtnGamepad) || (caps.hasKey(BtnJoystick) && caps.hasAbs(AbsX) && caps.hasAbs(AbsY))) return Kind::Gamepad;
    if (caps.hasKey(KeyQ) && caps.hasKey(KeyA) && caps.hasKey(KeyZ) && caps.hasKey(KeySpace)) return Kind::Keyboard;
    if (caps.hasRel(RelX) && caps.hasRel(RelY) && caps.hasKey(BtnLeft)) return Kind::Mouse;
    return Kind::None;
}

int androidGamepadKey(int code)
{
    switch (code) {
    case 0x130: return 96;   // BTN_SOUTH / BTN_A    KEYCODE_BUTTON_A
    case 0x131: return 97;   // BTN_EAST / BTN_B     KEYCODE_BUTTON_B
    case 0x132: return 98;   // BTN_C
    case 0x133: return 99;   // BTN_NORTH / BTN_X    KEYCODE_BUTTON_X
    case 0x134: return 100;  // BTN_WEST / BTN_Y     KEYCODE_BUTTON_Y
    case 0x135: return 101;  // BTN_Z
    case 0x136: return 102;  // BTN_TL               KEYCODE_BUTTON_L1
    case 0x137: return 103;  // BTN_TR               KEYCODE_BUTTON_R1
    case 0x138: return 104;  // BTN_TL2              KEYCODE_BUTTON_L2
    case 0x139: return 105;  // BTN_TR2              KEYCODE_BUTTON_R2
    case 0x13a: return 109;  // BTN_SELECT           KEYCODE_BUTTON_SELECT
    case 0x13b: return 108;  // BTN_START            KEYCODE_BUTTON_START
    case 0x13c: return 110;  // BTN_MODE             KEYCODE_BUTTON_MODE
    case 0x13d: return 106;  // BTN_THUMBL           KEYCODE_BUTTON_THUMBL
    case 0x13e: return 107;  // BTN_THUMBR           KEYCODE_BUTTON_THUMBR
    case BtnDpadUp: return 19;
    case BtnDpadDown: return 20;
    case BtnDpadLeft: return 21;
    case BtnDpadRight: return 22;
    default: break;
    }
    // A generic joystick's buttons (BTN_TRIGGER .. BTN_BASE6): KEYCODE_BUTTON_1 .. _12, as Generic.kl has them.
    if (code >= BtnJoystick && code <= BtnJoystick + 11) return 188 + (code - BtnJoystick);
    return 0;
}

std::array<int, 8> axisSources(const Capabilities &caps)
{
    // MEGLER_AXIS_X, Y, Z, RZ, LTRIGGER, RTRIGGER, HAT_X, HAT_Y
    std::array<int, 8> s{};
    s.fill(-1);
    auto take = [&](int slot, int code) { if (caps.hasAbs(code)) s[size_t(slot)] = code; };
    take(0, AbsX);
    take(1, AbsY);
    const bool rightRx = caps.hasAbs(AbsRx) && caps.hasAbs(AbsRy);
    const bool pedals = caps.hasAbs(AbsGas) || caps.hasAbs(AbsBrake);
    if (rightRx) {
        take(2, AbsRx);
        take(3, AbsRy);
    } else {
        take(2, AbsZ);
        take(3, AbsRz);
    }
    if (pedals) {
        take(4, AbsBrake);
        take(5, AbsGas);
    } else if (rightRx) {
        take(4, AbsZ);
        take(5, AbsRz);
    }
    take(6, AbsHat0X);
    take(7, AbsHat0Y);
    return s;
}

float normalizeStick(int value, const AxisRange &r)
{
    if (r.maximum <= r.minimum) return 0.0f;
    const double centre = (double(r.minimum) + double(r.maximum)) / 2.0;
    const double half = (double(r.maximum) - double(r.minimum)) / 2.0;
    const double offset = double(value) - centre;
    if (std::fabs(offset) <= double(r.flat)) return 0.0f;
    return float(std::max(-1.0, std::min(1.0, offset / half)));
}

float normalizeTrigger(int value, const AxisRange &r)
{
    if (r.maximum <= r.minimum) return 0.0f;
    const double v = (double(value) - double(r.minimum)) / (double(r.maximum) - double(r.minimum));
    return float(std::max(0.0, std::min(1.0, v)));
}

} // namespace AuroraInput

using namespace AuroraInput;

namespace {
constexpr int kGamepadFirstId = MEGLER_DEVICE_ID_GAMEPADS;
constexpr int kMaxGamepads = 8;
}

AuroraInputDevices::AuroraInputDevices(QObject *parent) : QObject(parent)
{
#ifdef __linux__
    m_watcher = new QFileSystemWatcher(this);
    if (m_watcher->addPath(QStringLiteral("/dev/input")))
        connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, [this]() { QTimer::singleShot(300, this, &AuroraInputDevices::scan); });
    // (A node made before its permissions are set is opened on a later look; the watcher is not always given the change.)
    m_rescan = new QTimer(this);
    m_rescan->setInterval(3000);
    connect(m_rescan, &QTimer::timeout, this, &AuroraInputDevices::scan);
    m_rescan->start();
    scan();
#endif
}

AuroraInputDevices::~AuroraInputDevices() { shutdown(); }

void AuroraInputDevices::shutdown()
{
    if (m_stopped) return;
    m_stopped = true;
    if (m_rescan) m_rescan->stop();
    const QStringList paths = m_nodes.keys();
    for (const QString &path : paths) remove(path);
}

void AuroraInputDevices::scan()
{
#ifdef __linux__
    if (m_stopped) return;
    const QStringList now = QDir(QStringLiteral("/dev/input")).entryList(QStringList() << QStringLiteral("event*"), QDir::System);
    QStringList present;
    for (const QString &name : now) present << QStringLiteral("/dev/input/") + name;
    const QStringList known = m_nodes.keys();
    for (const QString &path : known)
        if (!present.contains(path)) remove(path);
    for (const QString &path : present)
        if (!m_nodes.contains(path)) open(path);
#endif
}

int AuroraInputDevices::freeGamepadId() const
{
    for (int id = kGamepadFirstId; id < kGamepadFirstId + kMaxGamepads; ++id) {
        bool used = false;
        for (const Node &n : m_nodes) used |= n.deviceId == id;
        if (!used) return id;
    }
    return -1;
}

void AuroraInputDevices::relistShared(Kind kind)
{
    const int id = kind == Kind::Keyboard ? MEGLER_DEVICE_ID_KEYBOARD : MEGLER_DEVICE_ID_MOUSE;
    const int megKind = kind == Kind::Keyboard ? MEGLER_DEVICE_KEYBOARD : MEGLER_DEVICE_MOUSE;
    // The first of its kind, by node, stands for every one: Android's apps see one hardware keyboard and one mouse here, as
    // their keys and pointer come through Qt without saying which node they came from.
    const Node *first = nullptr;
    for (const Node &n : m_nodes)
        if (n.kind == kind && (!first || n.path < first->path)) first = &n;
    if (first) megler_input_device(id, megKind, true, first->name.constData(), first->vendor, first->product);
    else megler_input_device(id, megKind, false, nullptr, 0, 0);
}

void AuroraInputDevices::open(const QString &path)
{
#ifdef __linux__
    Node node;
    node.path = path;
    const QByteArray native = QFile::encodeName(path);
    const int fd = ::open(native.constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        if (!m_deniedLogged && (errno == EACCES || errno == EPERM)) {
            m_deniedLogged = true;
            qInfo("Input devices: %s is not readable here (%s); game controllers are not listed", native.constData(), std::strerror(errno));
        }
        // (Kept with no kind, so that it is not tried every look; a node whose permissions change is a new node.)
        m_nodes.insert(path, node);
        return;
    }
    Capabilities caps;
    char name[128] = {};
    input_id id{};
    ::ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(caps.keys)), caps.keys.data());
    ::ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(caps.abs)), caps.abs.data());
    ::ioctl(fd, EVIOCGBIT(EV_REL, sizeof(caps.rel)), caps.rel.data());
    ::ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
    ::ioctl(fd, EVIOCGID, &id);
    node.kind = classify(caps);
    node.name = QByteArray(name);
    node.vendor = id.vendor;
    node.product = id.product;
    if (node.kind != Kind::Gamepad) {
        ::close(fd);
        m_nodes.insert(path, node);
        if (node.kind != Kind::None) relistShared(node.kind);
        return;
    }
    node.deviceId = freeGamepadId();
    if (node.deviceId < 0) {
        ::close(fd);
        node.kind = Kind::None;
        m_nodes.insert(path, node);
        return;
    }
    node.fd = fd;
    node.sources = axisSources(caps);
    for (size_t i = 0; i < node.sources.size(); ++i) {
        if (node.sources[i] < 0) continue;
        input_absinfo info{};
        if (::ioctl(fd, EVIOCGABS(node.sources[i]), &info) == 0) {
            node.ranges[i] = AxisRange{info.minimum, info.maximum, info.flat};
            node.axes[i] = i == 4 || i == 5 ? normalizeTrigger(info.value, node.ranges[i]) : normalizeStick(info.value, node.ranges[i]);
        }
    }
    node.notifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
    connect(node.notifier, &QSocketNotifier::activated, this, [this, path]() { read(path); });
    m_nodes.insert(path, node);
    megler_input_device(node.deviceId, MEGLER_DEVICE_GAMEPAD, true, name, id.vendor, id.product);
    megler_gamepad_axes(node.deviceId, node.axes.data());
    qInfo("Input devices: game controller %d, %s (%04x:%04x)", node.deviceId, name, unsigned(id.vendor), unsigned(id.product));
#else
    Q_UNUSED(path);
#endif
}

void AuroraInputDevices::remove(const QString &path)
{
    auto it = m_nodes.find(path);
    if (it == m_nodes.end()) return;
    Node node = it.value();
    m_nodes.erase(it);
    if (node.notifier) {
        node.notifier->setEnabled(false);
        node.notifier->deleteLater();
    }
#ifdef __linux__
    if (node.fd >= 0) ::close(node.fd);
#endif
    if (node.kind == Kind::Gamepad && node.deviceId >= 0) megler_input_device(node.deviceId, MEGLER_DEVICE_GAMEPAD, false, nullptr, 0, 0);
    else if (node.kind == Kind::Keyboard || node.kind == Kind::Mouse) relistShared(node.kind);
}

void AuroraInputDevices::read(const QString &path)
{
#ifdef __linux__
    auto it = m_nodes.find(path);
    if (it == m_nodes.end() || it->fd < 0) return;
    Node &node = it.value();
    input_event events[32];
    for (;;) {
        const ssize_t got = ::read(node.fd, events, sizeof(events));
        if (got < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) return;
            // (ENODEV: it was unplugged; the next look takes its node away, here it is gone at once.)
            remove(path);
            return;
        }
        if (got == 0) return;
        const int count = int(got / ssize_t(sizeof(input_event)));
        for (int i = 0; i < count; ++i) {
            const input_event &e = events[i];
            if (e.type == EV_KEY) {
                const int key = androidGamepadKey(e.code);
                if (key) megler_device_key(node.deviceId, key, e.value != 0, 0);
            } else if (e.type == EV_ABS) {
                for (size_t slot = 0; slot < node.sources.size(); ++slot) {
                    if (node.sources[slot] != e.code) continue;
                    node.axes[slot] = slot == 4 || slot == 5 ? normalizeTrigger(e.value, node.ranges[slot]) : normalizeStick(e.value, node.ranges[slot]);
                    node.axesDirty = true;
                }
            } else if (e.type == EV_SYN && e.code == SYN_REPORT && node.axesDirty) {
                node.axesDirty = false;
                megler_gamepad_axes(node.deviceId, node.axes.data());
            }
        }
    }
#else
    Q_UNUSED(path);
#endif
}
