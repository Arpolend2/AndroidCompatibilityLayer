#include "pch.h"

#include "player/InputDevices.h"

#include "shell/ShellLog.h"
#include "shell/Strings.h"

#include "megler.h"

#include <winrt/Windows.Devices.Input.h>
#include <winrt/Windows.Gaming.Input.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace megler::app::inputDevices {

using namespace winrt;
using namespace winrt::Windows::Gaming::Input;

namespace {

// Android's key codes (android.view.KeyEvent) of a gamepad's buttons and the D-pad's.
constexpr int BUTTON_A = 96, BUTTON_B = 97, BUTTON_C = 98, BUTTON_X = 99, BUTTON_Y = 100, BUTTON_Z = 101, BUTTON_L1 = 102, BUTTON_R1 = 103,
              BUTTON_L2 = 104, BUTTON_R2 = 105, BUTTON_THUMBL = 106, BUTTON_THUMBR = 107, BUTTON_START = 108, BUTTON_SELECT = 109,
              BUTTON_MODE = 110, BUTTON_1 = 188;
// Android's axes as megler_gamepad_axes takes them (MEGLER_AXIS_*), and the axes of a raw controller's reading they come from.
enum Axis { AX = MEGLER_AXIS_X, AY = MEGLER_AXIS_Y, AZ = MEGLER_AXIS_Z, ARZ = MEGLER_AXIS_RZ, ALT = MEGLER_AXIS_LTRIGGER, ART = MEGLER_AXIS_RTRIGGER, NONE = -1 };
// A stick within this of its middle is in it (InputDevice's MotionRange says the same flat); a change smaller than this is none.
constexpr float FLAT = 0.1f, FUZZ = 0.004f;
constexpr int MAX_BUTTONS = 64;

/*
 * How a raw controller's buttons and axes become Android's, as Android's key layout files have them for the same device:
 *  - a DualShock 4 or a DualSense (Sony, 054c), as Vendor_054c_Product_05c4.kl: square X, cross A, circle B, triangle Y, L1,
 *    R1, L2, R2, Share Select, Options Start, the sticks' presses, PS Mode; its axes in HID's order X, Y, Z, Rx, Ry, Rz --
 *    the left stick, the right stick's X, the two triggers, the right stick's Y;
 *  - any other as Linux's HID driver numbers a gamepad's buttons (BTN_GAMEPAD on: A, B, C, X, Y, Z, L1, R1, L2, R2, Select,
 *    Start, Mode, the sticks' presses) and Android's Generic.kl names them -- which is also what Android's own layout for the
 *    MOGA Pro 2 in HID mode (Vendor_20d6_Product_6271.kl) says of it -- its first four axes the two sticks, and a MOGA Pro 2's
 *    fifth and sixth the right and the left trigger (its gas and brake);
 *  - the first hat switch is the hat (AXIS_HAT_X, AXIS_HAT_Y), as Android has a HID gamepad's D-pad.
 * Not seen on a real controller of each kind here: the order of a raw controller's axes is Windows'.
 */
const int kGenericButtons[] = { BUTTON_A, BUTTON_B, BUTTON_C, BUTTON_X, BUTTON_Y, BUTTON_Z, BUTTON_L1, BUTTON_R1, BUTTON_L2, BUTTON_R2,
                                BUTTON_SELECT, BUTTON_START, BUTTON_MODE, BUTTON_THUMBL, BUTTON_THUMBR };
const int kSonyButtons[] = { BUTTON_X, BUTTON_A, BUTTON_B, BUTTON_Y, BUTTON_L1, BUTTON_R1, BUTTON_L2, BUTTON_R2, BUTTON_SELECT, BUTTON_START,
                             BUTTON_THUMBL, BUTTON_THUMBR, BUTTON_MODE };
const int kGenericAxes[] = { AX, AY, AZ, ARZ };
const int kSonyAxes[] = { AX, AY, AZ, ALT, ART, ARZ };
const int kMogaAxes[] = { AX, AY, AZ, ARZ, ART, ALT };

struct Pad {
    int id = 0;
    Gamepad gamepad{nullptr};
    RawGameController raw{nullptr};
    std::string name;
    int vendor = 0, product = 0;
    const int *buttons = kGenericButtons;
    size_t nbuttons = sizeof(kGenericButtons) / sizeof(kGenericButtons[0]);
    const int *axes = kGenericAxes;
    size_t naxes = sizeof(kGenericAxes) / sizeof(kGenericAxes[0]);
    std::vector<int> down;            // Android key codes held now
    float sent[MEGLER_GAMEPAD_AXES] = {};
    int rawSaid = 0;                  // a raw controller's changes said in the log (the first few)
    std::vector<bool> rawButtons;
};

std::mutex gMutex;                    // everything below
std::vector<Pad> gPads;
bool gRunning = false;
std::thread gThread;
event_token gGamepadAdded{}, gGamepadRemoved{}, gRawAdded{}, gRawRemoved{};
bool gKeyboardSaid = false, gMouseSaid = false;

std::string text(hstring const& s) { return narrow(s); }

/// The lowest id from MEGLER_DEVICE_ID_GAMEPADS that no controller has.
int freeId()
{
    int id = MEGLER_DEVICE_ID_GAMEPADS;
    for (bool used = true; used; ) {
        used = false;
        for (const auto& p : gPads)
            if (p.id == id) used = true, ++id;
    }
    return id;
}

void removeLocked(Gamepad const& gamepad, RawGameController const& raw);

/// A controller came: said to the core, with its name and ids. Called with gMutex held.
void addLocked(Gamepad const& gamepad, RawGameController const& raw)
{
    for (const auto& p : gPads)
        if ((gamepad && p.gamepad == gamepad) || (raw && p.raw == raw)) return;
    Pad pad;
    pad.gamepad = gamepad;
    pad.raw = raw;
    RawGameController info = raw;
    try {
        if (!info && gamepad) info = RawGameController::FromGameController(gamepad);
    } catch (const hresult_error&) {
    }
    try {
        if (info) {
            pad.name = text(info.DisplayName());
            pad.vendor = info.HardwareVendorId();
            pad.product = info.HardwareProductId();
        }
    } catch (const hresult_error&) {
    }
    if (pad.name.empty()) pad.name = gamepad ? "Xbox Wireless Controller" : "Game controller";
    // (A controller that is both is read as the Gamepad: one taken as a raw controller first, its Gamepad not known yet, goes.)
    if (gamepad && info)
        for (const auto& p : gPads)
            if (p.raw == info) {
                removeLocked(nullptr, info);
                break;
            }
    std::string layout = gamepad ? "gamepad" : "generic HID";
    if (raw && pad.vendor == 0x054c) {
        pad.buttons = kSonyButtons, pad.nbuttons = sizeof(kSonyButtons) / sizeof(kSonyButtons[0]);
        pad.axes = kSonyAxes, pad.naxes = sizeof(kSonyAxes) / sizeof(kSonyAxes[0]);
        layout = "Sony";
    } else if (raw && pad.vendor == 0x20d6 && pad.product == 0x6271) {
        pad.axes = kMogaAxes, pad.naxes = sizeof(kMogaAxes) / sizeof(kMogaAxes[0]);
        layout = "MOGA Pro 2 HID";
    }
    pad.id = freeId();
    std::string counts;
    try {
        if (raw) counts = format(", %d buttons, %d axes, %d switches", raw.ButtonCount(), raw.AxisCount(), raw.SwitchCount());
    } catch (const hresult_error&) {
    }
    shellLog::write(format("input: game controller %d: %s (%04x:%04x, read as a %s%s)", pad.id, pad.name.c_str(), pad.vendor & 0xffff,
                           pad.product & 0xffff, layout.c_str(), counts.c_str()));
    megler_input_device(pad.id, MEGLER_DEVICE_GAMEPAD, true, pad.name.c_str(), pad.vendor, pad.product);
    gPads.push_back(std::move(pad));
}

/// A raw controller that is also a Gamepad (an Xbox controller is both) is read as the Gamepad.
bool isGamepad(RawGameController const& raw)
{
    try {
        for (auto const& g : Gamepad::Gamepads())
            if (RawGameController::FromGameController(g) == raw) return true;
    } catch (const hresult_error&) {
    }
    return false;
}

void removeLocked(Gamepad const& gamepad, RawGameController const& raw)
{
    for (auto it = gPads.begin(); it != gPads.end(); ++it) {
        if (!((gamepad && it->gamepad == gamepad) || (raw && it->raw == raw))) continue;
        // (Its keys held go up first, and its sticks back to the middle, so that nothing stays pressed in the app.)
        for (int code : it->down) megler_device_key(it->id, code, false, 0);
        const float rest[MEGLER_GAMEPAD_AXES] = {};
        megler_gamepad_axes(it->id, rest);
        shellLog::write(format("input: game controller %d went", it->id));
        megler_input_device(it->id, MEGLER_DEVICE_GAMEPAD, false, nullptr, 0, 0);
        gPads.erase(it);
        return;
    }
}

float flat(float v) { return std::fabs(v) < FLAT ? 0.0f : v; }

/// Pad's keys held now are `now`: the ones that went down and up said to the core.
void keys(Pad& pad, const std::vector<int>& now)
{
    for (int code : pad.down)
        if (std::find(now.begin(), now.end(), code) == now.end()) megler_device_key(pad.id, code, false, 0);
    for (int code : now)
        if (std::find(pad.down.begin(), pad.down.end(), code) == pad.down.end()) megler_device_key(pad.id, code, true, 0);
    pad.down = now;
}

void axes(Pad& pad, const float (&now)[MEGLER_GAMEPAD_AXES])
{
    bool changed = false;
    for (int i = 0; i < MEGLER_GAMEPAD_AXES; i++)
        if (std::fabs(now[i] - pad.sent[i]) > FUZZ || (now[i] == 0.0f) != (pad.sent[i] == 0.0f)) changed = true;
    if (!changed) return;
    std::copy(std::begin(now), std::end(now), std::begin(pad.sent));
    megler_gamepad_axes(pad.id, now);
}

void hat(GameControllerSwitchPosition p, float& x, float& y)
{
    switch (p) {
    case GameControllerSwitchPosition::Up: y = -1; break;
    case GameControllerSwitchPosition::UpRight: x = 1, y = -1; break;
    case GameControllerSwitchPosition::Right: x = 1; break;
    case GameControllerSwitchPosition::DownRight: x = 1, y = 1; break;
    case GameControllerSwitchPosition::Down: y = 1; break;
    case GameControllerSwitchPosition::DownLeft: x = -1, y = 1; break;
    case GameControllerSwitchPosition::Left: x = -1; break;
    case GameControllerSwitchPosition::UpLeft: x = -1, y = -1; break;
    default: break;
    }
}

/// One reading of a controller, its changes said to the core. Called with gMutex held.
void read(Pad& pad)
{
    float now[MEGLER_GAMEPAD_AXES] = {};
    std::vector<int> held;
    if (pad.gamepad) {
        const GamepadReading r = pad.gamepad.GetCurrentReading();
        const auto b = r.Buttons;
        auto has = [b](GamepadButtons x) { return (b & x) == x; };
        if (has(GamepadButtons::A)) held.push_back(BUTTON_A);
        if (has(GamepadButtons::B)) held.push_back(BUTTON_B);
        if (has(GamepadButtons::X)) held.push_back(BUTTON_X);
        if (has(GamepadButtons::Y)) held.push_back(BUTTON_Y);
        if (has(GamepadButtons::LeftShoulder)) held.push_back(BUTTON_L1);
        if (has(GamepadButtons::RightShoulder)) held.push_back(BUTTON_R1);
        if (has(GamepadButtons::LeftThumbstick)) held.push_back(BUTTON_THUMBL);
        if (has(GamepadButtons::RightThumbstick)) held.push_back(BUTTON_THUMBR);
        if (has(GamepadButtons::Menu)) held.push_back(BUTTON_START);
        if (has(GamepadButtons::View)) held.push_back(BUTTON_SELECT);
        // Windows' y is up, Android's down.
        now[AX] = flat(float(r.LeftThumbstickX));
        now[AY] = flat(float(-r.LeftThumbstickY));
        now[AZ] = flat(float(r.RightThumbstickX));
        now[ARZ] = flat(float(-r.RightThumbstickY));
        now[ALT] = float(r.LeftTrigger);
        now[ART] = float(r.RightTrigger);
        // The D-pad is the hat, as Android has an Xbox controller's (Vendor_045e_Product_*.kl).
        now[MEGLER_AXIS_HAT_X] = has(GamepadButtons::DPadLeft) ? -1.0f : has(GamepadButtons::DPadRight) ? 1.0f : 0.0f;
        now[MEGLER_AXIS_HAT_Y] = has(GamepadButtons::DPadUp) ? -1.0f : has(GamepadButtons::DPadDown) ? 1.0f : 0.0f;
    } else if (pad.raw) {
        const int nb = std::min(pad.raw.ButtonCount(), MAX_BUTTONS), ns = pad.raw.SwitchCount(), na = pad.raw.AxisCount();
        std::unique_ptr<bool[]> buttons(new bool[nb > 0 ? nb : 1]());
        std::vector<GameControllerSwitchPosition> switches(ns > 0 ? ns : 1, GameControllerSwitchPosition::Center);
        std::vector<double> values(na > 0 ? na : 1, 0.0);
        pad.raw.GetCurrentReading(array_view<bool>(buttons.get(), buttons.get() + nb), array_view<GameControllerSwitchPosition>(switches.data(), switches.data() + ns),
                                  array_view<double>(values.data(), values.data() + na));
        pad.rawButtons.resize(nb);
        for (int i = 0; i < nb; i++) {
            if (buttons[i] != pad.rawButtons[i] && pad.rawSaid < 24) {
                // (Which of its buttons is which, for a controller read in a way of no one's knowing: the first few in the log.)
                ++pad.rawSaid;
                shellLog::write(format("input: game controller %d: button %d %s", pad.id, i, buttons[i] ? "down" : "up"));
            }
            pad.rawButtons[i] = buttons[i];
            if (!buttons[i]) continue;
            if (size_t(i) < pad.nbuttons) held.push_back(pad.buttons[i]);
            else if (pad.buttons == kGenericButtons && i - int(pad.nbuttons) < 16) held.push_back(BUTTON_1 + i - int(pad.nbuttons));
        }
        for (int i = 0; i < na && size_t(i) < pad.naxes; i++) {
            const int to = pad.axes[i];
            if (to == NONE) continue;
            const float v = float(values[i]);    // 0 to 1
            now[to] = to == ALT || to == ART ? v : flat(v * 2.0f - 1.0f);
        }
        if (ns > 0) hat(switches[0], now[MEGLER_AXIS_HAT_X], now[MEGLER_AXIS_HAT_Y]);
    }
    keys(pad, held);
    axes(pad, now);
}

/// The keyboard and the mouse as Windows says they are there now.
void sayKeyboardAndMouse()
{
    bool keyboard = false, mouse = false;
    try {
        keyboard = winrt::Windows::Devices::Input::KeyboardCapabilities().KeyboardPresent() != 0;
        mouse = winrt::Windows::Devices::Input::MouseCapabilities().MousePresent() != 0;
    } catch (const hresult_error&) {
    }
    std::lock_guard<std::mutex> lock(gMutex);
    if (keyboard && !gKeyboardSaid) megler_input_device(MEGLER_DEVICE_ID_KEYBOARD, MEGLER_DEVICE_KEYBOARD, true, "Keyboard", 0, 0), gKeyboardSaid = true;
    if (mouse && !gMouseSaid) megler_input_device(MEGLER_DEVICE_ID_MOUSE, MEGLER_DEVICE_MOUSE, true, "Mouse", 0, 0), gMouseSaid = true;
}

/// The reading thread: the controllers ~120 times a second, the keyboard and the mouse every two seconds.
void loop()
{
    unsigned ticks = 0;
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(gMutex);
            if (!gRunning) return;
            for (auto& pad : gPads) {
                try {
                    read(pad);
                } catch (const hresult_error&) {
                }
            }
        }
        if (++ticks % 250 == 0) sayKeyboardAndMouse();
        std::this_thread::sleep_for(std::chrono::milliseconds(8));
    }
}

} // namespace

void start()
{
    std::lock_guard<std::mutex> lock(gMutex);
    if (gRunning) return;
    gRunning = true;
    try {
        gGamepadAdded = Gamepad::GamepadAdded([](auto&&, Gamepad const& g) {
            std::lock_guard<std::mutex> l(gMutex);
            if (gRunning) addLocked(g, nullptr);
        });
        gGamepadRemoved = Gamepad::GamepadRemoved([](auto&&, Gamepad const& g) {
            std::lock_guard<std::mutex> l(gMutex);
            removeLocked(g, nullptr);
        });
        gRawAdded = RawGameController::RawGameControllerAdded([](auto&&, RawGameController const& r) {
            if (isGamepad(r)) return;
            std::lock_guard<std::mutex> l(gMutex);
            if (gRunning) addLocked(nullptr, r);
        });
        gRawRemoved = RawGameController::RawGameControllerRemoved([](auto&&, RawGameController const& r) {
            std::lock_guard<std::mutex> l(gMutex);
            removeLocked(nullptr, r);
        });
        for (auto const& g : Gamepad::Gamepads()) addLocked(g, nullptr);
        for (auto const& r : RawGameController::RawGameControllers())
            if (!isGamepad(r)) addLocked(nullptr, r);
    } catch (const hresult_error& e) {
        shellLog::write(format("input: game controllers are not read here, 0x%08X: ", unsigned(e.code())) + narrow(e.message()));
    }
    gThread = std::thread(loop);
    // (The first look at the keyboard and the mouse on the reading thread: the capabilities' queries may take a moment.)
    std::thread([] { sayKeyboardAndMouse(); }).detach();
}

void stop()
{
    std::thread thread;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (!gRunning) return;
        gRunning = false;
        try {
            Gamepad::GamepadAdded(gGamepadAdded);
            Gamepad::GamepadRemoved(gGamepadRemoved);
            RawGameController::RawGameControllerAdded(gRawAdded);
            RawGameController::RawGameControllerRemoved(gRawRemoved);
        } catch (const hresult_error&) {
        }
        // (The core keeps the list across runs: the controllers go from it, as they are read no more.)
        while (!gPads.empty()) {
            Pad& p = gPads.back();
            megler_input_device(p.id, MEGLER_DEVICE_GAMEPAD, false, nullptr, 0, 0);
            gPads.pop_back();
        }
        thread = std::move(gThread);
    }
    if (thread.joinable()) thread.join();
}

void keyboardUsed()
{
    std::lock_guard<std::mutex> lock(gMutex);
    if (gKeyboardSaid) return;
    gKeyboardSaid = true;
    megler_input_device(MEGLER_DEVICE_ID_KEYBOARD, MEGLER_DEVICE_KEYBOARD, true, "Keyboard", 0, 0);
}

void mouseUsed()
{
    std::lock_guard<std::mutex> lock(gMutex);
    if (gMouseSaid) return;
    gMouseSaid = true;
    megler_input_device(MEGLER_DEVICE_ID_MOUSE, MEGLER_DEVICE_MOUSE, true, "Mouse", 0, 0);
}

} // namespace megler::app::inputDevices
