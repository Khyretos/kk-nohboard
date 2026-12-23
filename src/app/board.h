// Draws a keyboard. Used by the keyboard window, the preview, the editor and the small pictures.
#pragma once
#include "../core/library.h"
#include "../core/state.h"
#include "surface.h"

namespace kk {

struct BoardView {
    const Layout* layout = nullptr;
    const Style* style = nullptr;
    const State* state = nullptr; // null: nothing is pressed
    fs::path root;                // of the library, to find pictures
    std::string category, keyboard;

    ImVec2 at;       // pixel of the top left corner
    float scale = 1; // pixels per unit of the layout
    int mousePointer = 0, mouseSensitivity = 50;
    bool scrollCount = false;
    bool background = true; // the colour and picture of the style behind the keys
    float opacity = 1;
};

void drawBoard(ImDrawList* d, Surface& s, const BoardView& v);

// One element, for a mark around it.
void elementPath(ImDrawList* d, const Element& e, ImVec2 at, float scale);

} // namespace kk
