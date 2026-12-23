#include "platform.h"

#include <windows.h>

#include <cstdlib>
#include <shlobj.h>

namespace kk {
namespace {
HWND handle(SDL_Window* w) {
    return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}
std::filesystem::path known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::filesystem::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) out = p;
    CoTaskMemFree(p);
    return out;
}

SDL_WindowID clicked = 0; // the window that rightClicks() is for

bool SDLCALL rightClicks(void*, MSG* m) {
    bool down = false, title = false; // is it a click on a title bar? Then its place is on the screen.
    switch (m->message) {
    case WM_NCRBUTTONDOWN:
    case WM_NCRBUTTONDBLCLK: title = true; [[fallthrough]];
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK: down = true; break;
    case WM_NCRBUTTONUP: title = true; break;
    case WM_RBUTTONUP: break;
    default: return true;
    }
    SDL_Window* w = SDL_GetWindowFromID(clicked);
    if (!w || m->hwnd != handle(w)) return true;
    POINT at{short(LOWORD(m->lParam)), short(HIWORD(m->lParam))}; // below zero on a screen to the left
    if (title) ScreenToClient(m->hwnd, &at);
    SDL_Event e{};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.windowID = clicked, e.button.button = SDL_BUTTON_RIGHT, e.button.down = down, e.button.clicks = 1;
    e.button.x = float(at.x), e.button.y = float(at.y);
    SDL_PushEvent(&e);
    return false; // SDL doesn't get it, so it can't come twice
}
} // namespace

bool setClickThrough(SDL_Window* w, bool on) {
    HWND h = handle(w);
    if (!h) return false;
    LONG_PTR style = GetWindowLongPtrW(h, GWL_EXSTYLE);
    if (on) {
        SetWindowLongPtrW(h, GWL_EXSTYLE, style | WS_EX_TRANSPARENT | WS_EX_LAYERED);
        SetLayeredWindowAttributes(h, 0, 255, LWA_ALPHA); // a layered window stays empty without this
    } else {
        SetWindowLongPtrW(h, GWL_EXSTYLE, style & ~LONG_PTR(WS_EX_TRANSPARENT | WS_EX_LAYERED));
    }
    return true;
}

void belongsTo(SDL_Window* w, SDL_Window* other) {
    HWND h = handle(w), o = other ? handle(other) : nullptr;
    if (!h || (other && !o)) return;
    SetWindowLongPtrW(h, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(o));
    SetWindowLongPtrW(h, GWL_EXSTYLE, GetWindowLongPtrW(h, GWL_EXSTYLE) | WS_EX_APPWINDOW); // still a button in the taskbar
}

void catchRightClicks(SDL_Window* w) {
    clicked = SDL_GetWindowID(w);
    SDL_SetWindowsMessageHook(rightClicks, nullptr);
}

void endWithDesktop() {}

std::filesystem::path dataDir() { return known(FOLDERID_LocalAppData) / "Kreative Kompas" / "KK NohBoard"; }
std::vector<std::filesystem::path> oldDataDirs() {
    auto roaming = known(FOLDERID_RoamingAppData);
    return {roaming / "NohBoard" / "NohBoard Qt", roaming / "NohBoard", known(FOLDERID_LocalAppData) / "NohBoard" / "NohBoard Qt"};
}
std::vector<std::filesystem::path> fontDirs() {
    return {known(FOLDERID_Fonts), known(FOLDERID_LocalAppData) / "Microsoft/Windows/Fonts"};
}
bool onTopNeedsHelp() { return false; }

} // namespace kk
