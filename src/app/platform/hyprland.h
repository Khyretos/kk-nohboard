// Hyprland ignores what other desktops listen to: "keep me on top" and "clicks go through me". It also
// adds blur, a shadow and a border. This asks for it in its own way, only while the program runs:
// nothing is written to the files of the user.
#pragma once

#include <string>

namespace kk::hyprland {

// Each kind of window has its own class here, because the rules must not touch the control panel.
constexpr const char* kKeys = "kk-nohboard-keys";
constexpr const char* kPrompts = "kk-nohboard-prompts";
constexpr const char* kMenu = "kk-nohboard-menu"; // of the keyboard

struct Rules {
    bool onTop = false, clickThrough = false, bare = false; // the keyboard; bare is without blur, shadow and border
    bool placing = false;                                    // the key prompts are being dragged
    bool operator==(const Rules&) const = default;
};

bool running();
// The rules in Hyprland's Lua. Every rule has a name, so asking again changes it instead of adding one.
std::string lua(const Rules& r);
// Before a window opens. Returns false when Hyprland didn't accept them (older than 0.55, or no Lua settings).
bool apply(const Rules& r);
// The rule for "on top" only counts for a window that opens; this is for one that is open.
void pin(const char* windowClass, bool on);
// Calls back, from its own thread, when Hyprland has read its settings again and forgot the rules.
void onReload(void (*callback)(void*), void* data);
void stop();

} // namespace kk::hyprland
