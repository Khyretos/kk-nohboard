// The Windows parts, with a stand-in for Windows itself (tests/standin/windows).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <windows.h>

#include "app/platform/platform.h"
#include "watch.h"

using namespace kk;

namespace {
void key(USHORT vk, USHORT scan, bool down, bool extended = false) {
    auto* r = new RAWINPUT{};
    r->header.dwType = RIM_TYPEKEYBOARD;
    r->data.keyboard.VKey = vk, r->data.keyboard.MakeCode = scan;
    r->data.keyboard.Flags = USHORT((down ? 0 : RI_KEY_BREAK) | (extended ? RI_KEY_E0 : 0));
    PostMessageW(standin::inputWindow, WM_INPUT, 0, LPARAM(r));
}
void mouse(RAWMOUSE m) {
    auto* r = new RAWINPUT{};
    r->header.dwType = RIM_TYPEMOUSE, r->data.mouse = m;
    PostMessageW(standin::inputWindow, WM_INPUT, 0, LPARAM(r));
}
} // namespace

TEST_CASE("keys: repeats and the Shift that Windows makes up are left out") {
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    key('A', 0x1E, true), key('A', 0x1E, true), key('A', 0x1E, false);
    CHECK(w.gets("+65 -65"));
    // Print Screen and the arrows come with a Shift around them, and Pause in two parts.
    key(0x10, 0x2A, true, true), key(0x25, 0x4B, true, true), key(0xFF, 0x1D, true), key(0x25, 0x4B, false, true);
    CHECK(w.gets("+37 -37"));
    key(0x10, 0x36, true), key(0x10, 0x36, false), key(0x0D, 0x1C, true, true), key(0x0D, 0x1C, false, true);
    CHECK(w.gets("+161 -161 +1025 -1025"));
}

TEST_CASE("the locks follow their keys, once per press") {
    standin::toggled = VK_NUMLOCK;
    Watch w;
    w.input.start();
    CHECK(w.until([&] { return w.locks.num; }));
    key(VK_CAPITAL, 0x3A, true), key(VK_CAPITAL, 0x3A, true), key(VK_CAPITAL, 0x3A, false);
    CHECK(w.gets("+20 -20"));
    CHECK(w.locks.caps);
    CHECK(w.locks.num);
    key(VK_CAPITAL, 0x3A, true), key(VK_CAPITAL, 0x3A, false);
    CHECK(w.gets("+20 -20"));
    CHECK_FALSE(w.locks.caps);
    standin::toggled = 0;
}

TEST_CASE("mouse: movement, buttons, wheel, and a remote desktop that sends places") {
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    mouse({0, 0, 0, 7, -3});
    CHECK(w.until([&] { return w.dx == 7 && w.dy == -3; }));
    for (int down : {RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_5_DOWN})
        mouse({0, USHORT(down), 0, 0, 0}), mouse({0, USHORT(down * 2), 0, 0, 0});
    CHECK(w.gets("b0+ b0- b1+ b1- b2+ b2- b3+ b3- b4+ b4-"));
    mouse({0, RI_MOUSE_WHEEL, 120, 0, 0}), mouse({0, RI_MOUSE_WHEEL, USHORT(-240), 0, 0});
    mouse({0, RI_MOUSE_HWHEEL, 120, 0, 0}), mouse({0, RI_MOUSE_HWHEEL, USHORT(-120), 0, 0});
    CHECK(w.gets("w0x1 w1x2 w2x1 w3x1"));
    w.dx = w.dy = 0;
    mouse({MOUSE_MOVE_ABSOLUTE, 0, 0, 0, 0}); // only a place, no movement yet
    mouse({MOUSE_MOVE_ABSOLUTE, 0, 0, 65535, 0});
    CHECK(w.until([&] { return w.dx == 1920; }));
    mouse({MOUSE_MOVE_ABSOLUTE | MOUSE_VIRTUAL_DESKTOP, 0, 0, 65535, 65535});
    CHECK(w.until([&] { return w.dx == 3840 && w.dy == 2160; }));
    PostMessageW(standin::inputWindow, WM_INPUT, 0, 0); // data that can't be read is skipped
    mouse({0, 0, 0, 1, 0});
    CHECK(w.until([&] { return w.dx == 3841; }));
}

TEST_CASE("Windows says no") {
    standin::allowRawInput = false;
    Watch w;
    w.input.start();
    CHECK(w.level(InputStatus::Blocked));
    CHECK_FALSE(w.input.status().text.empty());
    standin::allowRawInput = true;
}

TEST_CASE("clicks go through and come back") {
    REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* w = SDL_CreateWindow("test", 10, 10, SDL_WINDOW_HIDDEN);
    REQUIRE(w);
    CHECK_FALSE(setClickThrough(w, true)); // no window of Windows behind it
    Window real{};
    real.longs[GWL_EXSTYLE] = 0x8;
    SDL_SetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, &real);
    CHECK(setClickThrough(w, true));
    CHECK(real.longs[GWL_EXSTYLE] == (0x8 | WS_EX_TRANSPARENT | WS_EX_LAYERED));
    CHECK(real.alpha == 255);
    CHECK(setClickThrough(w, false));
    CHECK(real.longs[GWL_EXSTYLE] == 0x8);

    // The panel belongs to the keyboard, so Windows keeps it in front.
    SDL_Window* k = SDL_CreateWindow("keyboard", 10, 10, SDL_WINDOW_HIDDEN);
    belongsTo(w, k); // no window of Windows behind that one
    CHECK(real.longs[GWLP_HWNDPARENT] == 0);
    Window keyboard{};
    SDL_SetPointerProperty(SDL_GetWindowProperties(k), SDL_PROP_WINDOW_WIN32_HWND_POINTER, &keyboard);
    belongsTo(w, k);
    CHECK(real.longs[GWLP_HWNDPARENT] == reinterpret_cast<LONG_PTR>(&keyboard));
    CHECK(real.longs[GWL_EXSTYLE] == (0x8 | WS_EX_APPWINDOW));
    belongsTo(w, nullptr);
    CHECK(real.longs[GWLP_HWNDPARENT] == 0);
    SDL_DestroyWindow(k);
    SDL_DestroyWindow(w);
    SDL_Quit();
}

TEST_CASE("right-clicks on the keyboard come from Windows itself") {
    REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window* w = SDL_CreateWindow("keyboard", 10, 10, SDL_WINDOW_HIDDEN);
    REQUIRE(w);
    Window real{}, other{};
    SDL_SetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, &real);
    catchRightClicks(w);
    REQUIRE(standin::hook);
    auto sent = [](HWND h, UINT m, int x, int y) { // is it left to SDL?
        MSG msg{h, m, 0, MAKELPARAM(x, y)};
        return standin::hook(nullptr, &msg);
    };
    auto arrives = [&](Uint32 type) {
        SDL_Event e{};
        REQUIRE(SDL_PeepEvents(&e, 1, SDL_GETEVENT, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP) == 1);
        CHECK(e.type == type);
        CHECK(e.button.windowID == SDL_GetWindowID(w));
        CHECK(e.button.button == SDL_BUTTON_RIGHT);
        CHECK(e.button.down == (type == SDL_EVENT_MOUSE_BUTTON_DOWN));
        CHECK((e.button.x == 20 && e.button.y == 12));
    };
    // Inside the window, and on what Windows takes for a title bar: that place is on the screen.
    for (UINT m : {WM_RBUTTONDOWN, WM_RBUTTONDBLCLK}) {
        CHECK_FALSE(sent(&real, m, 20, 12));
        arrives(SDL_EVENT_MOUSE_BUTTON_DOWN);
    }
    for (UINT m : {WM_NCRBUTTONDOWN, WM_NCRBUTTONDBLCLK}) {
        CHECK_FALSE(sent(&real, m, -280, 52));
        arrives(SDL_EVENT_MOUSE_BUTTON_DOWN);
    }
    CHECK_FALSE(sent(&real, WM_RBUTTONUP, 20, 12));
    arrives(SDL_EVENT_MOUSE_BUTTON_UP);
    CHECK_FALSE(sent(&real, WM_NCRBUTTONUP, -280, 52));
    arrives(SDL_EVENT_MOUSE_BUTTON_UP);
    // Everything else is for SDL, and so is a window that is gone.
    CHECK(sent(&real, WM_INPUT, 20, 12));
    CHECK(sent(&other, WM_RBUTTONUP, 20, 12));
    SDL_DestroyWindow(w);
    CHECK(sent(&real, WM_RBUTTONUP, 20, 12));
    SDL_Quit();
}

TEST_CASE("folders") {
    CHECK(dataDir() == "/Users/Kim/AppData/Local/Kreative Kompas/KK NohBoard");
    CHECK(oldDataDirs().front() == "/Users/Kim/AppData/Roaming/NohBoard/NohBoard Qt");
    CHECK(fontDirs().size() == 2);
    CHECK_FALSE(onTopNeedsHelp());
    endWithDesktop();
}
