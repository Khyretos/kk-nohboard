// A window with what is needed to draw in it. Every window has its own ImGui context, so the
// keyboard can stay untouched while the panel animates.
#pragma once
#include "fonts.h"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <functional>
#include <map>
#include <memory>
#include <string>

namespace kk {

// Reads a PNG, JPG, BMP, GIF or SVG file as pixels of w x h (0: its own size).
struct Pixels {
    int w = 0, h = 0;
    std::vector<unsigned char> rgba;
};
Pixels loadPixels(const std::string& data, bool svg, int w, int h);

class Images {
public:
    explicit Images(SDL_Renderer* r) : r_(r) {}
    ~Images() { clear(); }
    // The picture scaled to w x h pixels (SVG is drawn at that size). Null when it can't be read.
    SDL_Texture* get(const fs::path& file, int w, int h);
    SDL_Texture* svg(const std::string& name, const std::string& data, int size);
    void clear();
    // Before a window is drawn. A picture is kept in every size it was drawn in; when that is more than
    // max bytes, for example while a window gets another size, the ones not used for longest go away.
    void trim(size_t max = size_t(96) << 20);
    size_t bytes() const { return bytes_; }

private:
    struct Kept {
        SDL_Texture* texture = nullptr;
        size_t bytes = 0;
        uint64_t used = 0; // which drawing of the window
    };
    SDL_Texture* add(const std::string& key, const Pixels& p);
    SDL_Renderer* r_;
    std::map<std::string, Kept> cache_;
    size_t bytes_ = 0;
    uint64_t drawing_ = 0;
};

class Surface {
public:
    struct Options {
        std::string title;
        int w = 800, h = 600;
        int x = SDL_WINDOWPOS_UNDEFINED, y = SDL_WINDOWPOS_UNDEFINED;
        SDL_WindowFlags flags = 0;
        bool events = false; // mouse and keyboard for ImGui; the keyboard window has no controls
        bool vsync = false;
        SDL_Window* menuOf = nullptr; // a menu of that window; x and y count from its corner
    };
    explicit Surface(const Options& o);
    ~Surface();
    Surface(const Surface&) = delete;

    void draw(const std::function<void()>& content, ImVec4 clear);
    void event(const SDL_Event& e);
    bool owns(const SDL_Event& e) const { return SDL_GetWindowFromEvent(&e) == window; }
    void use() const { ImGui::SetCurrentContext(context); }
    // Pixels per unit of window size: more than 1 on macOS and Wayland with a sharp screen.
    float density() const;
    // How much larger things should be on this screen, in the units that are drawn in.
    float scale() const;
    bool visible() const;
    bool save(const fs::path& png);

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    ImGuiContext* context = nullptr;
    std::unique_ptr<BoardFonts> fonts;
    std::unique_ptr<Images> images;

    float px = 1; // real pixels per unit that is drawn in

private:
    bool events_;
};

} // namespace kk
