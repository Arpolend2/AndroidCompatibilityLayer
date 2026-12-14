#pragma once

// Aurora's keyboards, mice and game controllers for Android's InputDevice list (megler_input_device), and a game
// controller's buttons and axes (megler_device_key, megler_gamepad_axes), read from the kernel's evdev nodes. Keyboards and
// mice are only listed: their keys and pointer reach the app through Qt. Upstream Megler 071aca6b reads them through
// Windows.Gaming.Input; Aurora has no Qt Gamepad module, so the evdev nodes the app's sandbox exposes are read directly.

#include <QHash>
#include <QObject>
#include <QString>
#include <QVector>

#include <array>
#include <cstdint>

class QSocketNotifier;
class QTimer;
class QFileSystemWatcher;

namespace AuroraInput {

// Linux input codes this module uses (linux/input-event-codes.h), kept here so the mapping is testable off Linux.
enum : int {
    EvSyn = 0x00, EvKey = 0x01, EvRel = 0x02, EvAbs = 0x03,
    SynReport = 0,
    RelX = 0x00, RelY = 0x01,
    AbsX = 0x00, AbsY = 0x01, AbsZ = 0x02, AbsRx = 0x03, AbsRy = 0x04, AbsRz = 0x05,
    AbsGas = 0x09, AbsBrake = 0x0a, AbsHat0X = 0x10, AbsHat0Y = 0x11, AbsMtSlot = 0x2f,
    KeyQ = 16, KeyA = 30, KeyZ = 44, KeySpace = 57,
    BtnLeft = 0x110, BtnJoystick = 0x120, BtnGamepad = 0x130,
    BtnDpadUp = 0x220, BtnDpadDown = 0x221, BtnDpadLeft = 0x222, BtnDpadRight = 0x223,
};

enum class Kind { None, Keyboard, Mouse, Gamepad };

struct Capabilities {
    std::array<std::uint8_t, 96> keys{};   // EV_KEY bits, KEY_MAX 0x2ff
    std::array<std::uint8_t, 8> abs{};     // EV_ABS bits, ABS_MAX 0x3f
    std::array<std::uint8_t, 2> rel{};     // EV_REL bits, REL_MAX 0x0f
    bool hasKey(int code) const { return code >= 0 && code < int(keys.size() * 8) && (keys[code / 8] >> (code % 8)) & 1; }
    bool hasAbs(int code) const { return code >= 0 && code < int(abs.size() * 8) && (abs[code / 8] >> (code % 8)) & 1; }
    bool hasRel(int code) const { return code >= 0 && code < int(rel.size() * 8) && (rel[code / 8] >> (code % 8)) & 1; }
    void setKey(int code) { keys[code / 8] |= std::uint8_t(1u << (code % 8)); }
    void setAbs(int code) { abs[code / 8] |= std::uint8_t(1u << (code % 8)); }
    void setRel(int code) { rel[code / 8] |= std::uint8_t(1u << (code % 8)); }
};

// What a node is: a game controller has gamepad buttons (or joystick buttons with a stick), a keyboard letters and space,
// a mouse relative X and Y with a left button. A touch pad or touch screen (absolute multi-touch) is none of them.
Kind classify(const Capabilities &caps);

// A game controller's button as Android's Generic.kl maps it (BTN_SOUTH KEYCODE_BUTTON_A 96, ...), 0 when it has none.
int androidGamepadKey(int linuxCode);

// Which evdev axis feeds each MEGLER_AXIS_* slot for this controller (-1: none), as Android's key layouts lay them out: the
// right stick is RX/RY where the controller has them (xpad, hid-sony, hid-nintendo), else Z/RZ; the triggers GAS/BRAKE where
// it has them, else Z/RZ beside an RX/RY right stick.
std::array<int, 8> axisSources(const Capabilities &caps);

struct AxisRange {
    int minimum = 0, maximum = 0, flat = 0;
    AxisRange() = default;
    AxisRange(int min, int max, int flatZone) : minimum(min), maximum(max), flat(flatZone) {}
};
// A stick's or hat's value -1..1 (centre and flat zone 0), a trigger's 0..1.
float normalizeStick(int value, const AxisRange &range);
float normalizeTrigger(int value, const AxisRange &range);

} // namespace AuroraInput

class AuroraInputDevices : public QObject {
    Q_OBJECT
public:
    explicit AuroraInputDevices(QObject *parent = nullptr);
    ~AuroraInputDevices() override;
    void shutdown();

private:
    struct Node {
        QString path;
        QByteArray name;
        int vendor = 0, product = 0;
        AuroraInput::Kind kind = AuroraInput::Kind::None;
        int deviceId = -1;
        int fd = -1;
        QSocketNotifier *notifier = nullptr;
        std::array<int, 8> sources{};
        std::array<AuroraInput::AxisRange, 8> ranges{};
        std::array<float, 8> axes{};
        bool axesDirty = false;
    };
    void scan();
    void open(const QString &path);
    void remove(const QString &path);
    void read(const QString &path);
    int freeGamepadId() const;
    void relistShared(AuroraInput::Kind kind);

    QHash<QString, Node> m_nodes;
    QTimer *m_rescan = nullptr;
    QFileSystemWatcher *m_watcher = nullptr;
    bool m_deniedLogged = false;
    bool m_stopped = false;
};
