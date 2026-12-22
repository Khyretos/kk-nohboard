#include "prompts.h"
#include "keys.h"

#include <algorithm>

namespace kk {
namespace {
std::vector<std::string> modifiers(const State& s) {
    std::vector<std::string> m;
    if (s.super()) m.push_back("Super");
    if (s.ctrl()) m.push_back("Ctrl");
    if (s.alt()) m.push_back("Alt");
    if (s.shift()) m.push_back("Shift");
    return m;
}
} // namespace

void Prompts::add(std::vector<std::string> keys, uint64_t now) {
    if (!list_.empty() && list_.back().keys == keys) {
        ++list_.back().repeat;
        list_.back().at = now;
        return;
    }
    list_.push_back({std::move(keys), 1, now});
    while (list_.size() > lines) list_.pop_front();
}

void Prompts::key(int code, bool down, const State& s, uint64_t now) {
    if (isModifier(code)) {
        if (down) lone_ = lone_ ? -1 : code;
        else {
            if (lone_ == code) add({keyName(code)}, now);
            if (modifiers(s).empty()) lone_ = 0;
        }
        return;
    }
    if (!down) return;
    lone_ = -1;
    auto keys = modifiers(s);
    if (keys.empty()) lone_ = 0;
    // Shift and AltGr with a letter are typing as well.
    bool shortcut = s.super() || (s.ctrl() && !s.keyDown(0xA5)) || s.keyDown(0xA4);
    if (isTyping(code) && !shortcut && !typing) return;
    keys.push_back(keyName(code));
    add(std::move(keys), now);
}

void Prompts::button(int b, const State& s, uint64_t now) {
    static const char* names[] = {"Left click", "Right click", "Middle click", "Mouse 4", "Mouse 5"};
    if (b < 0 || b > 4) return;
    auto keys = modifiers(s);
    lone_ = keys.empty() ? 0 : -1;
    if (keys.empty() && b == 0) return; // every plain click would be noise
    keys.push_back(names[b]);
    add(std::move(keys), now);
}

float Prompts::opacity(const Prompt& p, uint64_t now) const {
    uint64_t age = now > p.at ? now - p.at : 0;
    if (age <= showMs) return 1;
    return std::max(0.f, 1 - float(age - showMs) / FadeMs);
}

bool Prompts::tick(uint64_t now) {
    return std::erase_if(list_, [&](auto& p) { return now > p.at + showMs + FadeMs; }) > 0;
}

} // namespace kk
