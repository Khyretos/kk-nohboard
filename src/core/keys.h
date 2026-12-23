// Layout files use Windows key codes on every system. These tables turn the codes of each
// system into them. They go by the place of the key on the keyboard, so the language that is
// set (Russian, Greek, ...) makes no difference.
#pragma once
#include <string>

namespace kk {

int fromEvdev(int code);              // Linux: linux/input-event-codes.h
inline int fromX11(int keycode) { return keycode >= 8 ? fromEvdev(keycode - 8) : 0; } // X11 counts 8 higher
int fromMac(int keyCode);             // macOS: Carbon virtual key codes
int fromWindows(int vk, int scan, bool extended); // Raw Input gives left and right modifiers one code

// The national keyboards on which Windows gives a key another code than the US one in that place.
// Linux and macOS report the place, so there the difference is applied here.
enum class Keyboard { US, French, German, Nordic, British };
int forKeyboard(int usCode, Keyboard k);

std::string keyName(int code); // "Ctrl", "A", "Num 5"
bool isModifier(int code);
// Keys that put a character in a text: letters, digits, punctuation, numpad.
bool isTyping(int code);

} // namespace kk
