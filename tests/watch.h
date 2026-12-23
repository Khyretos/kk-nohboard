// Collects what a reader reports, and waits for it.
#pragma once
#include "input/input.h"

#include <chrono>
#include <condition_variable>

struct Watch {
    std::mutex mutex;
    std::condition_variable change;
    kk::Input input{[this] {
        std::lock_guard l(mutex);
        change.notify_all();
    }};
    std::vector<kk::InputEvent> events; // without the locks
    kk::InputEvent locks{};
    double dx = 0, dy = 0;

    Watch() { input.wantMotion = true; }
    void collect() {
        auto b = input.take();
        for (auto& e : b.events) e.type == kk::InputEvent::Locks ? void(locks = e) : events.push_back(e);
        dx += b.dx, dy += b.dy;
    }
    // Returns false when it didn't happen within twenty seconds: long, for a busy computer.
    template <class F> bool until(F&& done) {
        auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
        for (;;) {
            collect();
            if (done()) return true;
            std::unique_lock l(mutex);
            if (change.wait_until(l, std::min(end, std::chrono::steady_clock::now() + std::chrono::milliseconds(20))) == std::cv_status::timeout &&
                std::chrono::steady_clock::now() >= end)
                return false;
        }
    }
    bool level(kk::InputStatus::Level l) {
        return until([&] { return input.status().level == l; });
    }
    // Short words for what happened, such as "+65 -65 b0+ w1x2".
    std::string text() {
        std::string s;
        for (auto& e : events) {
            std::string c = std::to_string(e.code);
            if (e.type == kk::InputEvent::Key) s += (e.down ? "+" : "-") + c + " ";
            if (e.type == kk::InputEvent::Button) s += "b" + c + (e.down ? "+ " : "- ");
            if (e.type == kk::InputEvent::Scroll) s += "w" + c + "x" + std::to_string(e.steps) + " ";
        }
        events.clear();
        if (!s.empty()) s.pop_back();
        return s;
    }
    bool gets(const std::string& wanted) {
        std::string all;
        bool ok = until([&] {
            std::string t = text();
            if (!t.empty()) all += (all.empty() ? "" : " ") + t;
            return all.size() >= wanted.size();
        });
        if (!ok || all != wanted) std::fprintf(stderr, "wanted \"%s\", got \"%s\"\n", wanted.c_str(), all.c_str());
        return all == wanted;
    }
};
