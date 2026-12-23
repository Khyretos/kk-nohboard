// Turns key presses into the prompts of the tutorial mode, such as "Ctrl + Shift + S".
#pragma once
#include "state.h"

#include <deque>

namespace kk {

struct Prompt {
    std::vector<std::string> keys;
    int repeat = 1;
    uint64_t at = 0;
};

class Prompts {
public:
    bool typing = false; // also plain letters and digits
    uint64_t showMs = 2000;
    size_t lines = 3;
    static constexpr uint64_t FadeMs = 350;

    void key(int code, bool down, const State& s, uint64_t now);
    void button(int button, const State& s, uint64_t now);
    bool tick(uint64_t now); // removes what is done; true when something was removed
    void clear() { list_.clear(); }
    const std::deque<Prompt>& list() const { return list_; }
    float opacity(const Prompt& p, uint64_t now) const;

private:
    void add(std::vector<std::string> keys, uint64_t now);
    std::deque<Prompt> list_;
    int lone_ = 0; // a modifier pressed on its own, shown when it is released
};

} // namespace kk
