#include "input.h"

#include <utility>

namespace kk {

void Input::start() {
    if (!reader_) reader_ = createReader(*this);
}

void Input::stop() {
    reader_.reset();
    push({.type = InputEvent::ReleaseAll});
}

Input::Batch Input::take() {
    std::lock_guard l(mutex_);
    pending_ = false;
    return std::exchange(batch_, {});
}

InputStatus Input::status() {
    std::lock_guard l(mutex_);
    return status_;
}

// Called with the lock held; the callback only posts an event to the main thread.
void Input::wake() {
    if (pending_) return;
    pending_ = true;
    wake_();
}

void Input::push(const InputEvent& e) {
    std::lock_guard l(mutex_);
    batch_.events.push_back(e);
    wake();
}

void Input::motion(double dx, double dy) {
    if (!wantMotion.load(std::memory_order_relaxed)) return;
    std::lock_guard l(mutex_);
    batch_.dx += dx, batch_.dy += dy;
    wake();
}

void Input::setStatus(InputStatus::Level level, std::string text) {
    std::lock_guard l(mutex_);
    status_ = {level, std::move(text)};
    wake();
}

void Input::setLocks(bool caps, bool num, bool scroll) {
    int all = caps | num << 1 | scroll << 2;
    if (all == locks_) return;
    locks_ = all;
    push({.type = InputEvent::Locks, .caps = caps, .num = num, .scroll = scroll});
}

void Input::wheel(int dir, int value) {
    wheel_[dir ^ 1] = 0; // turned the other way: start over
    wheel_[dir] += value;
    int steps = wheel_[dir] / 120;
    wheel_[dir] %= 120;
    if (steps) push({.type = InputEvent::Scroll, .code = dir, .steps = steps});
}

} // namespace kk
