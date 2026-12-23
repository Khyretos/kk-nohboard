// The few things that are different on each system.
#pragma once
#include <SDL3/SDL.h>

#include <filesystem>
#include <string>
#include <vector>

namespace kk {

// Mouse clicks go through the window to whatever is behind it. Returns false when this isn't possible.
bool setClickThrough(SDL_Window* w, bool on);

// Keeps the window in front of that other one, whatever happens to the two. Windows does this by itself
// for a window that belongs to another; elsewhere this does nothing and App::front() does it.
// Null: it belongs to no other window.
void belongsTo(SDL_Window* w, SDL_Window* other);

// Windows: a window that can be dragged anywhere is a title bar to SDL, which doesn't follow the mouse there
// and loses clicks with the right button. This takes them from the system itself.
void catchRightClicks(SDL_Window* w);

// When the desktop closes first, at logout, X11 programs are stopped in the middle of what they do.
// This makes that a quiet end instead of a crash.
void endWithDesktop();

std::filesystem::path dataDir();
// Where the first version of this program kept its settings and keyboards.
std::vector<std::filesystem::path> oldDataDirs();
std::vector<std::filesystem::path> fontDirs();

// A hint for the settings page when the system doesn't let a program keep its own window on top.
bool onTopNeedsHelp();

} // namespace kk
