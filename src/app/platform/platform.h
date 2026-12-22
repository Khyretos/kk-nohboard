// The few things that are different on each system.
#pragma once
#include <SDL3/SDL.h>

#include <filesystem>
#include <string>
#include <vector>

namespace kk {

// Mouse clicks go through the window to whatever is behind it. Returns false when this isn't possible.
bool setClickThrough(SDL_Window* w, bool on);

std::filesystem::path dataDir();
// Where the first version of this program kept its settings and keyboards.
std::vector<std::filesystem::path> oldDataDirs();
std::vector<std::filesystem::path> fontDirs();

// A hint for the settings page when the system doesn't let a program keep its own window on top.
bool onTopNeedsHelp();

} // namespace kk
