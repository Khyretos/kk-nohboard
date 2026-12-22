// The fonts of the system, found by the names in the font files, so the same list of names works on
// every system. Common Windows names lead to a font of the same width when the real one is missing.
#pragma once
#include "../core/model.h"

#include <imgui.h>

#include <map>
#include <string>
#include <vector>

namespace kk {

struct FontFile {
    fs::path path;
    int index = 0; // in a collection (.ttc)
    std::string family;
    bool bold = false, italic = false;
    int weight = 400;
};

const std::vector<FontFile>& systemFonts();
const std::vector<std::string>& fontFamilies(); // sorted, each name once

// Fonts of one window. ImGui draws letters at any size from the outlines, so text is always sharp.
class BoardFonts {
public:
    struct Face {
        ImFont* font = nullptr;
        float emToSize = 1.2f; // ImGui sizes count from the top to the bottom of the font, not the em
    };
    Face get(const Font& f);
    // Some letters may be missing in the font: borrow them from another one before they are drawn.
    void need(Face& f, const std::string& text);

private:
    Face load(const std::string& family, bool bold, bool italic);
    std::map<std::string, Face> faces_;
    std::map<std::pair<ImFont*, unsigned>, bool> asked_;
};

// Reads "distance between top and bottom / em" from a font file in memory.
float emToSize(const std::string& data, int index);

} // namespace kk
