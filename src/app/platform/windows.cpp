#include "platform.h"

#include <windows.h>

#include <cstdlib>
#include <shlobj.h>

namespace kk {
namespace {
std::filesystem::path known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::filesystem::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) out = p;
    CoTaskMemFree(p);
    return out;
}
} // namespace

bool setClickThrough(SDL_Window* w, bool on) {
    auto h = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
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
