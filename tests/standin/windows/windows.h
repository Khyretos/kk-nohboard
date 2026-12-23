// The small part of Windows that src/input/windows.cpp and src/app/platform/windows.cpp use, played by
// the test. It lets every check on a pull request go through that code on Linux. The same program
// is also tested on a real Windows computer (.forgejo/workflows/windows.yml).
#pragma once
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <utility>

using LONG = int32_t;
using DWORD = uint32_t;
using UINT = uint32_t;
using ULONG = uint32_t;
using USHORT = uint16_t;
using SHORT = int16_t;
using LONG_PTR = intptr_t;
using WPARAM = uintptr_t;
using LPARAM = intptr_t;
using LRESULT = intptr_t;
using HWND = struct Window*;
using HINSTANCE = void*;
using HRAWINPUT = struct RAWINPUT*;
using PWSTR = wchar_t*;
using HRESULT = int32_t;
#define CALLBACK

struct POINT { LONG x, y; };
struct MSG { HWND hwnd; UINT message; WPARAM wParam; LPARAM lParam; };
struct WNDCLASSW { LRESULT (*lpfnWndProc)(HWND, UINT, WPARAM, LPARAM); HINSTANCE hInstance; const wchar_t* lpszClassName; };
struct Window { LRESULT (*proc)(HWND, UINT, WPARAM, LPARAM); std::map<int, LONG_PTR> longs; int alpha = -1; };
struct RAWINPUTDEVICE { USHORT usUsagePage, usUsage; DWORD dwFlags; HWND hwndTarget; };
struct RAWKEYBOARD { USHORT MakeCode, Flags, Reserved, VKey; UINT Message; ULONG ExtraInformation; };
struct RAWMOUSE { USHORT usFlags, usButtonFlags, usButtonData; LONG lLastX, lLastY; };
struct RAWINPUTHEADER { DWORD dwType; };
struct RAWINPUT { RAWINPUTHEADER header; struct { RAWKEYBOARD keyboard; RAWMOUSE mouse; } data; };

enum { GWLP_USERDATA = -21, GWLP_HWNDPARENT = -8, GWL_EXSTYLE = -20 };
enum { WM_DESTROY = 0x0002, WM_CLOSE = 0x0010, WM_QUIT = 0x0012, WM_INPUT = 0x00FF,
       WM_NCRBUTTONDOWN = 0x00A4, WM_NCRBUTTONUP = 0x00A5, WM_NCRBUTTONDBLCLK = 0x00A6, WM_RBUTTONDOWN = 0x0204, WM_RBUTTONUP = 0x0205, WM_RBUTTONDBLCLK = 0x0206 };
#define LOWORD(l) (USHORT((l) & 0xFFFF))
#define HIWORD(l) (USHORT((l) >> 16 & 0xFFFF))
#define MAKELPARAM(a, b) (LPARAM(USHORT(a) | uint32_t(USHORT(b)) << 16))
enum { RIDEV_INPUTSINK = 0x100, RID_INPUT = 0x10000003, RIM_TYPEMOUSE = 0, RIM_TYPEKEYBOARD = 1, RI_KEY_BREAK = 1, RI_KEY_E0 = 2 };
enum { VK_CAPITAL = 0x14, VK_NUMLOCK = 0x90, VK_SCROLL = 0x91 };
enum { MOUSE_MOVE_ABSOLUTE = 1, MOUSE_VIRTUAL_DESKTOP = 2, SM_CXSCREEN = 0, SM_CYSCREEN = 1, SM_CXVIRTUALSCREEN = 78, SM_CYVIRTUALSCREEN = 79 };
enum { RI_MOUSE_LEFT_BUTTON_DOWN = 1, RI_MOUSE_LEFT_BUTTON_UP = 2, RI_MOUSE_RIGHT_BUTTON_DOWN = 4, RI_MOUSE_RIGHT_BUTTON_UP = 8,
       RI_MOUSE_MIDDLE_BUTTON_DOWN = 16, RI_MOUSE_MIDDLE_BUTTON_UP = 32, RI_MOUSE_BUTTON_4_DOWN = 64, RI_MOUSE_BUTTON_4_UP = 128,
       RI_MOUSE_BUTTON_5_DOWN = 256, RI_MOUSE_BUTTON_5_UP = 512, RI_MOUSE_WHEEL = 1024, RI_MOUSE_HWHEEL = 2048 };
enum { WS_EX_TRANSPARENT = 0x20, WS_EX_LAYERED = 0x80000, WS_EX_APPWINDOW = 0x40000, LWA_ALPHA = 2 };
inline const HWND HWND_MESSAGE = nullptr;

// What the test decides and sees.
namespace standin {
inline std::mutex mutex;
inline std::condition_variable more;
inline std::deque<MSG> queue;
inline WNDCLASSW lastClass;
inline HWND inputWindow = nullptr;
inline bool allowRawInput = true;
inline int toggled = 0; // the lock key that is on
inline bool (*hook)(void*, MSG*) = nullptr; // sees every message before SDL does
inline POINT corner{-300, 40}; // of the inside of a window, on a screen to the left
} // namespace standin

inline void SDL_SetWindowsMessageHook(bool (*hook)(void*, MSG*), void*) { standin::hook = hook; }
inline bool ScreenToClient(HWND, POINT* p) { return p->x -= standin::corner.x, p->y -= standin::corner.y, true; }
inline HINSTANCE GetModuleHandleW(const wchar_t*) { return nullptr; }
inline int RegisterClassW(const WNDCLASSW* c) { return standin::lastClass = *c, 1; }
inline HWND CreateWindowExW(DWORD, const wchar_t*, const wchar_t*, DWORD, int, int, int, int, HWND, void*, HINSTANCE, void*) {
    return new Window{standin::lastClass.lpfnWndProc, {}};
}
inline LONG_PTR SetWindowLongPtrW(HWND w, int i, LONG_PTR v) { return std::exchange(w->longs[i], v); }
inline LONG_PTR GetWindowLongPtrW(HWND w, int i) { return w->longs[i]; }
inline bool SetLayeredWindowAttributes(HWND w, DWORD, int alpha, DWORD) { return w->alpha = alpha, true; }
inline bool RegisterRawInputDevices(const RAWINPUTDEVICE* d, UINT n, UINT) {
    if (!standin::allowRawInput || n != 2 || d[0].usUsage != 6 || d[1].usUsage != 2) return false;
    return standin::inputWindow = d[0].hwndTarget, true;
}
inline SHORT GetKeyState(int key) { return key == standin::toggled; }
inline int GetSystemMetrics(int i) { return i == SM_CXSCREEN ? 1920 : i == SM_CYSCREEN ? 1080 : i == SM_CXVIRTUALSCREEN ? 3840 : 2160; }
inline int MulDiv(int a, int b, int c) { return int((int64_t(a) * b + c / 2) / c); }
inline void PostMessageW(HWND w, UINT m, WPARAM a, LPARAM b) {
    { std::lock_guard l(standin::mutex); standin::queue.push_back({w, m, a, b}); }
    standin::more.notify_all();
}
inline void PostQuitMessage(int) { PostMessageW(nullptr, WM_QUIT, 0, 0); }
inline int GetMessageW(MSG* m, HWND, UINT, UINT) {
    std::unique_lock l(standin::mutex);
    standin::more.wait(l, [] { return !standin::queue.empty(); });
    *m = standin::queue.front(), standin::queue.pop_front();
    return m->message != WM_QUIT;
}
inline LRESULT DispatchMessageW(const MSG* m) { return m->hwnd->proc(m->hwnd, m->message, m->wParam, m->lParam); }
inline LRESULT DefWindowProcW(HWND, UINT, WPARAM, LPARAM) { return 0; }
inline void DestroyWindow(HWND w) { w->proc(w, WM_DESTROY, 0, 0), delete w; }
inline UINT GetRawInputData(HRAWINPUT h, UINT, void* out, UINT*, UINT) {
    if (!h) return UINT(-1);
    *static_cast<RAWINPUT*>(out) = *h, delete h;
    return sizeof(RAWINPUT);
}
