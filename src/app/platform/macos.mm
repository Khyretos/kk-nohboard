#include "platform.h"

#import <Cocoa/Cocoa.h>

namespace kk {
namespace {
std::filesystem::path home() { return NSHomeDirectory().fileSystemRepresentation; }
} // namespace

bool setClickThrough(SDL_Window* w, bool on) {
    auto* window = (__bridge NSWindow*)SDL_GetPointerProperty(SDL_GetWindowProperties(w), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
    window.ignoresMouseEvents = on;
    return window != nil;
}

void belongsTo(SDL_Window*, SDL_Window*) {}
void catchRightClicks(SDL_Window*) {}
void endWithDesktop() {}

std::filesystem::path dataDir() { return home() / "Library/Application Support/KK NohBoard"; }
std::vector<std::filesystem::path> oldDataDirs() {
    return {home() / "Library/Application Support/NohBoard/NohBoard Qt", home() / "Library/Application Support/NohBoard"};
}
std::vector<std::filesystem::path> fontDirs() {
    return {home() / "Library/Fonts", "/Library/Fonts", "/System/Library/Fonts"};
}
bool onTopNeedsHelp() { return false; }

} // namespace kk
