// The screen saver's clock and its motion (ui/ScreenSaver.h draws it; tested by core/tests/mg_shell_windows.cpp): how long
// Megler's own screens have gone without a touch, against the delay Megler's Settings keep (Screen Saver: Off, 1, 2, 5 or
// 10 minutes), and the path Megler's mark takes across the black screen -- a straight line at one slow speed to the next
// edge, where it bounces off, turned a little, in another colour, as the DVD players' screen saver of old went.
//
// The owner asked for it (2026-11-22): the phone is left on for hours with Megler in front while the Device Portal and the
// tests need it awake (the flag keep-screen-on, Update All, an app's own package waiting for its app), and an AMOLED screen
// burns in what stays lit in one place -- the bars of the Library, a page's text. The phone's own screen timeout cannot
// help then: Megler's display request holds it off.
#pragma once

#include <cmath>
#include <cstdint>
#include <string>

namespace megler::app::screenSaver {

/// The delays Settings offer, in minutes (0: never), and the one where nothing is set.
constexpr int choices[] = {0, 1, 2, 5, 10};
constexpr int defaultMinutes = 2;

/// The setting (settings::screenSaver) as minutes: "off" 0, "1", "2", "5" or "10" those; empty, or anything else, the default.
inline int minutesOf(const std::string& value) {
    if (value == "off") return 0;
    for (const int minutes : choices)
        if (minutes > 0 && value == std::to_string(minutes)) return minutes;
    return defaultMinutes;
}

/// And the other way, as the settings' file keeps it.
inline std::string valueOf(int minutes) { return minutes <= 0 ? std::string("off") : std::to_string(minutes); }

/// How long Megler's own screens have gone without input, on a clock of milliseconds (GetTickCount64).
class IdleClock {
public:
    /// A touch, a key, the mouse, Back: the time starts again.
    void input(uint64_t ms) { since_ = ms; }

    /// At every poll. `eligible`: one of Megler's own screens is in front while Megler keeps the display on; anything
    /// else counts as input, and the time starts once it is so again. True: the saver is due, after `minutes` (0: never).
    /// A poll that comes more than `gapMs` after the one before starts the time again too: Megler was suspended in
    /// between, and nobody was shown its screens meanwhile (0.1.0.770 showed the saver at once when it was opened again).
    bool due(uint64_t ms, bool eligible, int minutes) {
        const bool gap = polled_ != unset && ms > polled_ && ms - polled_ > gapMs;
        polled_ = ms;
        if (since_ == unset || gap || !eligible || minutes <= 0 || ms < since_) {
            since_ = ms;
            return false;
        }
        return ms - since_ >= uint64_t(minutes) * 60000u;
    }

    /// Since when there has been no input; 0 before the first poll.
    uint64_t since() const { return since_ == unset ? 0 : since_; }

    static constexpr uint64_t gapMs = 5000;

private:
    static constexpr uint64_t unset = ~uint64_t(0);
    uint64_t since_ = unset, polled_ = unset;
};

/// The colours the mark takes, one after another at each bounce and never the same twice running: Megler's green and
/// Material's 300 tones, bright enough to be seen across a room, none of them white -- an AMOLED pixel wears with its light.
constexpr uint32_t colours[] = {0x3DDC84, 0x4FC3F7, 0x7986CB, 0xBA68C8, 0xF06292, 0xFF8A65, 0xFFD54F, 0x4DB6AC};
constexpr int colourCount = int(sizeof(colours) / sizeof(colours[0]));

/// One stretch of the mark's path: from a point to the edge it reaches next, in view pixels from the top left of the room
/// it has (the screen less the mark's own size), and how long it takes. 0 seconds: it has no room to move in.
struct Segment {
    double fromX = 0, fromY = 0, toX = 0, toY = 0;
    double seconds = 0;
    bool hitX = false, hitY = false; // the edges it ends on: left or right, top or bottom (both: a corner)
};

/// Where the mark goes. A straight line at one speed to an edge; there it turns back from that edge (both, in a corner) at
/// a new angle between 30 and 60 degrees and takes the next colour. The new angle keeps its path from running over the
/// same lines for hours, as a fixed one does on a screen whose sides are in a simple ratio.
class Motion {
public:
    /// View pixels a second: some five seconds across a phone held upright.
    static constexpr double speed = 48;
    static constexpr double minDegrees = 30, maxDegrees = 60;

    explicit Motion(uint32_t seed = 1) : state_(seed ? seed : 1) { colour_ = int(random() % uint32_t(colourCount)); }

    /// The room it has, `roomX` by `roomY` (less than 0 taken as 0): put at a spot of it and set off, both by chance.
    void place(double roomX, double roomY) {
        roomX_ = roomX > 0 ? roomX : 0;
        roomY_ = roomY > 0 ? roomY : 0;
        x_ = roomX_ * double(random() % 1000u) / 1000.0;
        y_ = roomY_ * double(random() % 1000u) / 1000.0;
        signX_ = random() & 1u ? 1 : -1;
        signY_ = random() & 1u ? 1 : -1;
        bounced_ = false;
        aim();
    }

    /// The room changed (the window resized, the phone's bars gone): the mark kept where it was at (x, y), within the room,
    /// going the way it went -- away from an edge it now lies on. The stretch it was on is cut short: no bounce, no colour.
    void resize(double roomX, double roomY, double x, double y) {
        roomX_ = roomX > 0 ? roomX : 0;
        roomY_ = roomY > 0 ? roomY : 0;
        x_ = x < 0 ? 0 : x > roomX_ ? roomX_ : x;
        y_ = y < 0 ? 0 : y > roomY_ ? roomY_ : y;
        if (x_ >= roomX_) signX_ = -1;
        if (x_ <= 0) signX_ = 1;
        if (y_ >= roomY_) signY_ = -1;
        if (y_ <= 0) signY_ = 1;
        bounced_ = false;
        aim();
    }

    /// From where it is to the next edge, in the colour() it has after this call: the next colour when the last stretch
    /// ended on an edge, the same one at first and after a resize.
    Segment next() {
        if (bounced_) {
            colour_ = (colour_ + 1 + int(random() % uint32_t(colourCount - 1))) % colourCount;
            ++bounces_;
            bounced_ = false;
        }
        Segment s;
        s.fromX = s.toX = x_;
        s.fromY = s.toY = y_;
        const double tx = vx_ > 0 ? (roomX_ - x_) / vx_ : vx_ < 0 ? x_ / -vx_ : HUGE_VAL;
        const double ty = vy_ > 0 ? (roomY_ - y_) / vy_ : vy_ < 0 ? y_ / -vy_ : HUGE_VAL;
        const double t = tx < ty ? tx : ty;
        if (t == HUGE_VAL) return s; // no room either way: nothing to move
        // (Within a hundredth of a pixel of both edges at once: a corner.)
        s.hitX = vx_ != 0 && (tx - t) * std::fabs(vx_) < 0.01;
        s.hitY = vy_ != 0 && (ty - t) * std::fabs(vy_) < 0.01;
        x_ = s.hitX ? (vx_ > 0 ? roomX_ : 0) : x_ + vx_ * t;
        y_ = s.hitY ? (vy_ > 0 ? roomY_ : 0) : y_ + vy_ * t;
        s.toX = x_;
        s.toY = y_;
        s.seconds = t;
        if (s.hitX) signX_ = -signX_;
        if (s.hitY) signY_ = -signY_;
        aim();
        bounced_ = true;
        return s;
    }

    /// Where along `s` it is after `seconds` of it.
    static void at(const Segment& s, double seconds, double& x, double& y) {
        const double f = s.seconds <= 0 ? 1 : seconds <= 0 ? 0 : seconds >= s.seconds ? 1 : seconds / s.seconds;
        x = s.fromX + (s.toX - s.fromX) * f;
        y = s.fromY + (s.toY - s.fromY) * f;
    }

    int colour() const { return colour_; }
    double x() const { return x_; }
    double y() const { return y_; }
    double vx() const { return vx_; }
    double vy() const { return vy_; }
    int bounces() const { return bounces_; }

private:
    uint32_t random() {
        // xorshift32: plenty for a screen saver's chances.
        state_ ^= state_ << 13;
        state_ ^= state_ >> 17;
        state_ ^= state_ << 5;
        return state_;
    }

    /// A new angle, the way it goes kept; along the one axis it has room on when it has room on one only.
    void aim() {
        const double degrees = minDegrees + (maxDegrees - minDegrees) * double(random() % 1001u) / 1000.0;
        const double radians = degrees * 3.14159265358979323846 / 180.0;
        if (roomX_ <= 0 && roomY_ <= 0) {
            vx_ = vy_ = 0;
        } else if (roomX_ <= 0) {
            vx_ = 0;
            vy_ = speed * signY_;
        } else if (roomY_ <= 0) {
            vx_ = speed * signX_;
            vy_ = 0;
        } else {
            vx_ = speed * std::cos(radians) * signX_;
            vy_ = speed * std::sin(radians) * signY_;
        }
    }

    double roomX_ = 0, roomY_ = 0, x_ = 0, y_ = 0, vx_ = 0, vy_ = 0;
    int signX_ = 1, signY_ = 1;
    int colour_ = 0;
    int bounces_ = 0;     // colours taken at an edge
    bool bounced_ = false; // the last stretch ended on an edge: the next one is in the next colour
    uint32_t state_;
};

} // namespace megler::app::screenSaver
