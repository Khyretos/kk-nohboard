#include "state.h"

#include <algorithm>
#include <cmath>

namespace kk {

bool State::set(Presses& p, int code, bool down, uint64_t now) {
    auto it = p.find(code);
    if (down) {
        if (it == p.end()) return p[code] = {now, false}, true;
        // Pressed again while still held on screen, or the keyboard repeating the key.
        if (it->second.released) it->second = {now, false};
        return false;
    }
    if (it == p.end()) return false;
    if (it->second.start + uint64_t(options.pressHold) <= now) return p.erase(it), true;
    it->second.released = true;
    return false;
}

bool State::key(int code, bool down, uint64_t now) { return set(keys_, code, down, now); }
bool State::button(int b, bool down, uint64_t now) { return set(buttons_, b, down, now); }

bool State::scroll(int dir, int steps, uint64_t now) {
    if (dir < 0 || dir > 3 || steps <= 0) return false;
    auto& w = wheel_[size_t(dir)];
    w.count += steps;
    w.until = now + uint64_t(std::max(options.scrollHold, 1));
    return true;
}

bool State::locks(bool caps, bool num, bool scroll) {
    bool changed = caps != caps_ || num != num_ || scroll != scroll_;
    caps_ = caps, num_ = num, scroll_ = scroll;
    return changed;
}

bool State::releaseAll() {
    bool had = !keys_.empty() || !buttons_.empty();
    keys_.clear(), buttons_.clear();
    return had;
}

bool State::tick(uint64_t now) {
    bool changed = false;
    for (auto* p : {&keys_, &buttons_})
        changed |= std::erase_if(*p, [&](auto& k) {
            return k.second.released && k.second.start + uint64_t(options.pressHold) <= now;
        }) > 0;
    for (auto& w : wheel_)
        if (w.count && w.until <= now) w = {}, changed = true;

    bool moving = dx_ != 0 || dy_ != 0 || vx_ != 0 || vy_ != 0;
    if (moving && now >= lastSample_ + SampleMs) {
        double dt = double(std::clamp<uint64_t>(now - lastSample_, SampleMs, 100));
        samples_[sample_++ % samples_.size()] = {dx_ / dt, dy_ / dt};
        dx_ = dy_ = vx_ = vy_ = 0;
        for (auto [x, y] : samples_) vx_ += x / samples_.size(), vy_ += y / samples_.size();
        if (std::hypot(vx_, vy_) < 1e-6) vx_ = vy_ = 0;
        lastSample_ = now;
        changed = true;
    }
    return changed;
}

int State::nextTick(uint64_t now) const {
    int64_t best = -1;
    auto at = [&](uint64_t t) {
        int64_t d = t > now ? int64_t(t - now) : 0;
        best = best < 0 ? d : std::min(best, d);
    };
    for (auto* p : {&keys_, &buttons_})
        for (auto& [code, k] : *p)
            if (k.released) at(k.start + uint64_t(options.pressHold));
    for (auto& w : wheel_)
        if (w.count) at(w.until);
    if (dx_ != 0 || dy_ != 0 || vx_ != 0 || vy_ != 0) at(lastSample_ + SampleMs);
    return int(best);
}

bool State::keyDown(int code) const {
    switch (code) {
    case CodeCapsOn: return caps_;
    case CodeNumOn: return num_;
    case CodeScrollOn: return scroll_;
    default: return keys_.contains(code);
    }
}

bool State::held(int code) const {
    auto it = keys_.find(code);
    return it != keys_.end() && !it->second.released;
}

int State::scrollCount(int dir) const { return dir >= 0 && dir < 4 ? wheel_[size_t(dir)].count : 0; }

bool State::pressed(const Element& e, const Layout& l) const {
    if (e.codes.empty()) return false;
    auto allDown = [&](const Element& k) {
        return !k.codes.empty() && std::all_of(k.codes.begin(), k.codes.end(), [&](int c) { return keyDown(c); });
    };
    switch (e.kind) {
    case Kind::Key:
        if (!allDown(e)) return false;
        // A key made for a combination takes over from the single keys in it.
        if (e.codes.size() == 1)
            for (auto& o : l.elements)
                if (o.kind == Kind::Key && o.codes.size() > 1 &&
                    std::find(o.codes.begin(), o.codes.end(), e.codes[0]) != o.codes.end() && allDown(o))
                    return false;
        return true;
    case Kind::MouseButton:
        return std::any_of(e.codes.begin(), e.codes.end(), [&](int c) { return buttonDown(c); });
    case Kind::Scroll:
        return std::any_of(e.codes.begin(), e.codes.end(), [&](int c) { return scrollCount(c) > 0; });
    case Kind::MouseSpeed: return false;
    }
    return false;
}

const std::string& State::textOf(const Element& e) const {
    if (e.kind != Kind::Key) return e.text;
    bool sh = keyDown(0xA0) || keyDown(0xA1) || keyDown(0x10), caps = caps_;
    if (options.caps != Caps::Follow) {
        caps = options.caps == Caps::Upper;
        sh = sh && (e.changeOnCaps ? options.shiftForLetters : options.shiftForSymbols);
    }
    bool upper = e.changeOnCaps ? caps != sh : sh;
    return upper && !e.shiftText.empty() ? e.shiftText : e.text;
}

} // namespace kk
