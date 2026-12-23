#include "keys.h"

#include <unordered_map>

namespace kk {
namespace {

struct Row {
    const char* name;
    int code, evdev, mac; // -1: no such key
};
constexpr Row rows[] = {
    {"Backspace", 0x08, 14, 51},
    {"Tab", 0x09, 15, 48},
    {"Enter", 0x0D, 28, 36},
    {"Pause", 0x13, 119, -1},
    {"CapsLock", 0x14, 58, 57},
    {"Kana", 0x15, 90, 104},
    {"Esc", 0x1B, 1, 53},
    {"Space", 0x20, 57, 49},
    {"PageUp", 0x21, 104, 116},
    {"PageDown", 0x22, 109, 121},
    {"End", 0x23, 107, 119},
    {"Home", 0x24, 102, 115},
    {"Left", 0x25, 105, 123},
    {"Up", 0x26, 103, 126},
    {"Right", 0x27, 106, 124},
    {"Down", 0x28, 108, 125},
    {"PrintScreen", 0x2C, 99, 105},
    {"Insert", 0x2D, 110, 114},
    {"Delete", 0x2E, 111, 117},
    {"Help", 0x2F, 138, -1},
    {"0", 0x30, 11, 29},
    {"1", 0x31, 2, 18},
    {"2", 0x32, 3, 19},
    {"3", 0x33, 4, 20},
    {"4", 0x34, 5, 21},
    {"5", 0x35, 6, 23},
    {"6", 0x36, 7, 22},
    {"7", 0x37, 8, 26},
    {"8", 0x38, 9, 28},
    {"9", 0x39, 10, 25},
    {"A", 0x41, 30, 0},
    {"B", 0x42, 48, 11},
    {"C", 0x43, 46, 8},
    {"D", 0x44, 32, 2},
    {"E", 0x45, 18, 14},
    {"F", 0x46, 33, 3},
    {"G", 0x47, 34, 5},
    {"H", 0x48, 35, 4},
    {"I", 0x49, 23, 34},
    {"J", 0x4A, 36, 38},
    {"K", 0x4B, 37, 40},
    {"L", 0x4C, 38, 37},
    {"M", 0x4D, 50, 46},
    {"N", 0x4E, 49, 45},
    {"O", 0x4F, 24, 31},
    {"P", 0x50, 25, 35},
    {"Q", 0x51, 16, 12},
    {"R", 0x52, 19, 15},
    {"S", 0x53, 31, 1},
    {"T", 0x54, 20, 17},
    {"U", 0x55, 22, 32},
    {"V", 0x56, 47, 9},
    {"W", 0x57, 17, 13},
    {"X", 0x58, 45, 7},
    {"Y", 0x59, 21, 16},
    {"Z", 0x5A, 44, 6},
    {"Super", 0x5B, 125, 55},
    {"Super", 0x5C, 126, 54},
    {"Menu", 0x5D, 127, 110},
    {"Num 0", 0x60, 82, 82},
    {"Num 1", 0x61, 79, 83},
    {"Num 2", 0x62, 80, 84},
    {"Num 3", 0x63, 81, 85},
    {"Num 4", 0x64, 75, 86},
    {"Num 5", 0x65, 76, 87},
    {"Num 6", 0x66, 77, 88},
    {"Num 7", 0x67, 71, 89},
    {"Num 8", 0x68, 72, 91},
    {"Num 9", 0x69, 73, 92},
    {"Num *", 0x6A, 55, 67},
    {"Num +", 0x6B, 78, 69},
    {"Num -", 0x6D, 74, 78},
    {"Num .", 0x6E, 83, 65},
    {"Num /", 0x6F, 98, 75},
    {"F1", 0x70, 59, 122},
    {"F2", 0x71, 60, 120},
    {"F3", 0x72, 61, 99},
    {"F4", 0x73, 62, 118},
    {"F5", 0x74, 63, 96},
    {"F6", 0x75, 64, 97},
    {"F7", 0x76, 65, 98},
    {"F8", 0x77, 66, 100},
    {"F9", 0x78, 67, 101},
    {"F10", 0x79, 68, 109},
    {"F11", 0x7A, 87, 103},
    {"F12", 0x7B, 88, 111},
    {"F13", 0x7C, 183, -1},
    {"F14", 0x7D, 184, 107},
    {"F15", 0x7E, 185, 113},
    {"F16", 0x7F, 186, 106},
    {"F17", 0x80, 187, 64},
    {"F18", 0x81, 188, 79},
    {"F19", 0x82, 189, 80},
    {"F20", 0x83, 190, 90},
    {"F21", 0x84, 191, -1},
    {"F22", 0x85, 192, -1},
    {"F23", 0x86, 193, -1},
    {"F24", 0x87, 194, -1},
    {"NumLock", 0x90, 69, 71},
    {"ScrollLock", 0x91, 70, -1},
    {"Shift", 0xA0, 42, 56},
    {"Shift", 0xA1, 54, 60},
    {"Ctrl", 0xA2, 29, 59},
    {"Ctrl", 0xA3, 97, 62},
    {"Alt", 0xA4, 56, 58},
    {"Alt", 0xA5, 100, 61},
    {"Back", 0xA6, 158, -1},
    {"Forward", 0xA7, 159, -1},
    {"Refresh", 0xA8, 173, -1},
    {"Stop", 0xA9, 128, -1},
    {"Search", 0xAA, 217, -1},
    {"Home page", 0xAC, 172, -1},
    {"Mute", 0xAD, 113, 74},
    {"Volume down", 0xAE, 114, 73},
    {"Volume up", 0xAF, 115, 72},
    {"Next", 0xB0, 163, -1},
    {"Previous", 0xB1, 165, -1},
    {"Stop media", 0xB2, 166, -1},
    {"Play", 0xB3, 164, -1},
    {"Mail", 0xB4, 155, -1},
    {"Calculator", 0xB7, 140, -1},
    {";", 0xBA, 39, 41},
    {"=", 0xBB, 13, 24},
    {",", 0xBC, 51, 43},
    {"-", 0xBD, 12, 27},
    {".", 0xBE, 52, 47},
    {"/", 0xBF, 53, 44},
    {"`", 0xC0, 41, 50},
    {"[", 0xDB, 26, 33},
    {"\\", 0xDC, 43, 42},
    {"]", 0xDD, 27, 30},
    {"'", 0xDE, 40, 39},
    {"OEM 8", 0xDF, -1, -1},
    {"<", 0xE2, 86, 10},
    {"Num Enter", 1025, 96, 76},
    {"Caps Lock on", 1026, -1, -1},
    {"Num Lock on", 1027, -1, -1},
    {"Scroll Lock on", 1028, -1, -1},
};

using Map = std::unordered_map<int, int>;
Map build(int Row::*from) {
    Map m;
    for (auto& r : rows)
        if (r.*from >= 0) m.emplace(r.*from, r.code);
    return m;
}

// Codes without a place in the table get a number of their own, so they can still be used in a
// layout but never light up another key.
int lookup(const Map& m, int code) {
    auto it = m.find(code);
    return it != m.end() ? it->second : 2000 + code;
}

} // namespace

int fromEvdev(int code) {
    static const Map m = [] {
        Map t = build(&Row::evdev);
        t.emplace(139, 0x5D); // KEY_MENU, on some keyboards the menu key
        return t;
    }();
    return lookup(m, code);
}

int fromMac(int code) {
    static const Map m = build(&Row::mac);
    return lookup(m, code);
}

int fromWindows(int vk, int scan, bool ext) {
    switch (vk) {
    case 0x10: return scan == 0x36 ? 0xA1 : 0xA0;
    case 0x11: return ext ? 0xA3 : 0xA2;
    case 0x12: return ext ? 0xA5 : 0xA4;
    case 0x0D: return ext ? 1025 : 0x0D;
    }
    // With Num Lock off (or Shift held) the number pad reports the navigation keys.
    if (!ext) switch (vk) {
        case 0x2D: return 0x60;
        case 0x23: return 0x61;
        case 0x28: return 0x62;
        case 0x22: return 0x63;
        case 0x25: return 0x64;
        case 0x0C: return 0x65;
        case 0x27: return 0x66;
        case 0x24: return 0x67;
        case 0x26: return 0x68;
        case 0x21: return 0x69;
        case 0x2E: return 0x6E;
        }
    return vk;
}

int forKeyboard(int code, Keyboard k) {
    static const Map tables[] = {
        {},
        {{'Q', 'A'}, {'A', 'Q'}, {'W', 'Z'}, {'Z', 'W'}, {0xBA, 'M'}, {'M', 0xBC}, {0xBC, 0xBE}, {0xBE, 0xBF},
         {0xBF, 0xDF}, {0xC0, 0xDE}, {0xBD, 0xDB}, {0xDB, 0xDD}, {0xDD, 0xBA}, {0xDE, 0xC0}},
        {{'Y', 'Z'}, {'Z', 'Y'}, {0xC0, 0xDC}, {0xBD, 0xDB}, {0xBB, 0xDD}, {0xDB, 0xBA}, {0xDD, 0xBB}, {0xDC, 0xBF},
         {0xBA, 0xC0}, {0xBF, 0xBD}},
        {{0xC0, 0xDC}, {0xBD, 0xBB}, {0xBB, 0xDB}, {0xDB, 0xDD}, {0xDD, 0xBA}, {0xDC, 0xBF}, {0xBA, 0xC0}, {0xBF, 0xBD}},
        {{0xC0, 0xDF}, {0xDE, 0xC0}, {0xDC, 0xDE}, {0xE2, 0xDC}},
    };
    auto& t = tables[int(k)];
    auto it = t.find(code);
    return it != t.end() ? it->second : code;
}

std::string keyName(int code) {
    for (auto& r : rows)
        if (r.code == code) return r.name;
    return "Key " + std::to_string(code);
}

bool isModifier(int c) { return (c >= 0xA0 && c <= 0xA5) || c == 0x5B || c == 0x5C; }

bool isTyping(int c) {
    return (c >= 0x30 && c <= 0x5A) || (c >= 0x60 && c <= 0x6F) || (c >= 0xBA && c <= 0xC0) || (c >= 0xDB && c <= 0xE2) ||
           c == 0x20;
}

} // namespace kk
