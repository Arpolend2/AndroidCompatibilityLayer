#include "../input_devices.h"
#include "../../core/include/megler.h"

#include <cmath>
#include <cstdio>

extern "C" {
void megler_input_device(int, int, bool, const char *, int, int) {}
void megler_device_key(int, int, bool, int) {}
void megler_gamepad_axes(int, const float *) {}
}

using namespace AuroraInput;

static int failures;
static void check(bool ok, const char *what)
{
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}
static bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

int main()
{
    Capabilities xpad;
    for (int code = 0x130; code <= 0x13e; ++code) xpad.setKey(code);
    for (int code : { AbsX, AbsY, AbsZ, AbsRx, AbsRy, AbsRz, AbsHat0X, AbsHat0Y }) xpad.setAbs(code);
    check(classify(xpad) == Kind::Gamepad, "xpad is a game controller");
    const std::array<int, 8> xs = axisSources(xpad);
    check(xs[0] == AbsX && xs[1] == AbsY && xs[2] == AbsRx && xs[3] == AbsRy, "xpad right stick is RX/RY");
    check(xs[4] == AbsZ && xs[5] == AbsRz && xs[6] == AbsHat0X && xs[7] == AbsHat0Y, "xpad triggers Z/RZ, hat");

    Capabilities bluetooth;
    bluetooth.setKey(BtnGamepad);
    for (int code : { AbsX, AbsY, AbsZ, AbsRz, AbsGas, AbsBrake }) bluetooth.setAbs(code);
    const std::array<int, 8> bs = axisSources(bluetooth);
    check(bs[2] == AbsZ && bs[3] == AbsRz && bs[4] == AbsBrake && bs[5] == AbsGas && bs[6] == -1, "pedal triggers, Z/RZ stick");

    Capabilities joystick;
    joystick.setKey(BtnJoystick);
    joystick.setAbs(AbsX);
    joystick.setAbs(AbsY);
    check(classify(joystick) == Kind::Gamepad, "generic joystick");
    check(androidGamepadKey(BtnJoystick) == 188 && androidGamepadKey(BtnJoystick + 11) == 199, "joystick buttons 1..12");

    Capabilities keyboard;
    for (int code : { KeyQ, KeyA, KeyZ, KeySpace }) keyboard.setKey(code);
    check(classify(keyboard) == Kind::Keyboard, "keyboard");
    Capabilities consumer;
    consumer.setKey(113);
    check(classify(consumer) == Kind::None, "media keys alone are no keyboard");

    Capabilities mouse;
    mouse.setRel(RelX);
    mouse.setRel(RelY);
    mouse.setKey(BtnLeft);
    check(classify(mouse) == Kind::Mouse, "mouse");
    Capabilities touchpad = mouse;
    touchpad.setAbs(AbsMtSlot);
    check(classify(touchpad) == Kind::None, "multi-touch pad is the Qt pointer's");

    check(androidGamepadKey(0x130) == 96 && androidGamepadKey(0x131) == 97 && androidGamepadKey(0x133) == 99
              && androidGamepadKey(0x134) == 100, "face buttons as Generic.kl");
    check(androidGamepadKey(0x13b) == 108 && androidGamepadKey(0x13a) == 109 && androidGamepadKey(0x13c) == 110, "start, select, mode");
    check(androidGamepadKey(BtnDpadLeft) == 21 && androidGamepadKey(KeyA) == 0, "d-pad buttons; keyboard keys none");

    const AxisRange stick{-32768, 32767, 128};
    check(near(normalizeStick(-32768, stick), -1.0f) && near(normalizeStick(32767, stick), 1.0f), "stick ends");
    check(normalizeStick(100, stick) == 0.0f, "stick flat zone");
    const AxisRange unsignedStick{0, 255, 0};
    check(near(normalizeStick(0, unsignedStick), -1.0f) && std::fabs(normalizeStick(128, unsignedStick)) < 0.01f, "unsigned stick");
    const AxisRange trigger{0, 1023, 0};
    check(near(normalizeTrigger(0, trigger), 0.0f) && near(normalizeTrigger(1023, trigger), 1.0f)
              && near(normalizeTrigger(2000, trigger), 1.0f), "trigger 0..1 clamped");
    check(normalizeStick(5, AxisRange{}) == 0.0f && normalizeTrigger(5, AxisRange{}) == 0.0f, "empty range");

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("Input devices OK\n");
    return 0;
}
