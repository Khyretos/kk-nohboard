// Which keys, buttons and wheel directions are shown as pressed right now.
// Only the current state is held in memory; nothing about what is typed is stored or logged.
#pragma once
#include "model.h"

#include <array>
#include <cstdint>
#include <map>
#include <set>

namespace kk {

enum class Caps { Follow = 0, Upper = 1, Lower = 2 };

struct StateOptions {
    int pressHold = 0;   // ms a key stays lit at least
    int scrollHold = 50; // ms a wheel direction stays lit
    Caps caps = Caps::Follow;
    bool shiftForSymbols = true;  // with Upper/Lower: keys that ignore Caps Lock still follow Shift
    bool shiftForLetters = false; // with Upper/Lower: letters still follow Shift
};

// Key codes that mean "this lock is on", as in the original NohBoard.
enum { CodeNumEnter = 1025, CodeCapsOn = 1026, CodeNumOn = 1027, CodeScrollOn = 1028 };

class State {
public:
    StateOptions options;

    // Each returns true when the picture changes. Times are in ms and only need to increase.
    bool key(int code, bool down, uint64_t now);
    bool button(int button, bool down, uint64_t now);
    bool scroll(int direction, int steps, uint64_t now);
    bool locks(bool caps, bool num, bool scroll);
    void motion(double dx, double dy) { dx_ += dx, dy_ += dy; }
    bool releaseAll();

    // Moves time on: ends holds and slows the mouse pointer down. Returns true when the picture changes.
    bool tick(uint64_t now);
    // ms until tick() has work to do, or -1 when nothing is waiting.
    int nextTick(uint64_t now) const;

    bool keyDown(int code) const; // shown as pressed; a short press can stay lit longer
    bool held(int code) const;    // really pressed right now
    bool buttonDown(int button) const { return buttons_.contains(button); }
    int scrollCount(int direction) const;
    bool shift() const { return held(0xA0) || held(0xA1) || held(0x10); }
    bool ctrl() const { return held(0xA2) || held(0xA3); }
    bool alt() const { return held(0xA4) || held(0xA5); }
    bool super() const { return held(0x5B) || held(0x5C); }
    bool capsOn() const { return caps_; }
    size_t downCount() const { return keys_.size() + buttons_.size(); }

    // Average mouse speed in pixels per ms.
    double speedX() const { return vx_; }
    double speedY() const { return vy_; }

    bool pressed(const Element& e, const Layout& l) const;
    const std::string& textOf(const Element& e) const;

private:
    struct Press {
        uint64_t start = 0;
        bool released = false;
    };
    using Presses = std::map<int, Press>;
    bool set(Presses& p, int code, bool down, uint64_t now);

    Presses keys_, buttons_;
    struct Wheel {
        int count = 0;
        uint64_t until = 0;
    };
    std::array<Wheel, 4> wheel_{};
    bool caps_ = false, num_ = false, scroll_ = false;

    static constexpr uint64_t SampleMs = 16;
    double dx_ = 0, dy_ = 0, vx_ = 0, vy_ = 0;
    std::array<std::pair<double, double>, 8> samples_{};
    size_t sample_ = 0;
    uint64_t lastSample_ = 0;
};

} // namespace kk
