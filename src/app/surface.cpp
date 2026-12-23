#include "surface.h"

#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <stb_image.h>
#include <stb_image_write.h>

#define NANOSVG_IMPLEMENTATION
#define NANOSVG_ALL_COLOR_KEYWORDS
#include <nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvgrast.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace kk {

namespace {

// Averages the pixels under each new one, or blends between the nearest four when it grows. On
// colours times opacity, so edges don't get a dark or light rim.
Pixels resized(const Pixels& in, int w, int h) {
    if ((in.w == w && in.h == h) || in.w < 1 || in.h < 1) return in;
    struct Part {
        int from;
        std::vector<float> weight;
    };
    auto parts = [](int from, int to) {
        std::vector<Part> v;
        double ratio = double(from) / to, reach = std::max(1.0, ratio);
        for (int i = 0; i < to; ++i) {
            double c = (i + 0.5) * ratio - 0.5;
            Part p{int(std::ceil(c - reach)), {}};
            float sum = 0;
            for (int k = p.from; k <= int(std::floor(c + reach)); ++k) {
                float t = float(std::max(0.0, 1 - std::abs(k - c) / reach));
                p.weight.push_back(t), sum += t;
            }
            for (auto& t : p.weight) t /= sum;
            v.push_back(std::move(p));
        }
        return v;
    };
    auto xs = parts(in.w, w), ys = parts(in.h, h);
    std::vector<float> mid(size_t(w) * size_t(in.h) * 4);
    for (int y = 0; y < in.h; ++y)
        for (int x = 0; x < w; ++x) {
            float* o = &mid[(size_t(y) * size_t(w) + size_t(x)) * 4];
            for (size_t k = 0; k < xs[size_t(x)].weight.size(); ++k) {
                int sx = std::clamp(xs[size_t(x)].from + int(k), 0, in.w - 1);
                const unsigned char* s = &in.rgba[(size_t(y) * size_t(in.w) + size_t(sx)) * 4];
                float a = xs[size_t(x)].weight[k] * s[3];
                o[0] += a * s[0], o[1] += a * s[1], o[2] += a * s[2], o[3] += a;
            }
        }
    Pixels out{w, h, std::vector<unsigned char>(size_t(w) * size_t(h) * 4)};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float c[4] = {};
            for (size_t k = 0; k < ys[size_t(y)].weight.size(); ++k) {
                int sy = std::clamp(ys[size_t(y)].from + int(k), 0, in.h - 1);
                const float* s = &mid[(size_t(sy) * size_t(w) + size_t(x)) * 4];
                for (int i = 0; i < 4; ++i) c[i] += ys[size_t(y)].weight[k] * s[i];
            }
            unsigned char* o = &out.rgba[(size_t(y) * size_t(w) + size_t(x)) * 4];
            for (int i = 0; i < 3; ++i) o[i] = c[3] > 0 ? (unsigned char)std::lround(std::min(255.f, c[i] / c[3])) : 0;
            o[3] = (unsigned char)std::lround(std::min(255.f, c[3]));
        }
    return out;
}

} // namespace

Pixels loadPixels(const std::string& data, bool svg, int w, int h) {
    Pixels p;
    if (svg) {
        std::string copy = data; // it is changed while reading
        NSVGimage* image = nsvgParse(copy.data(), "px", 96);
        if (!image) return p;
        if (image->width > 0 && image->height > 0) {
            if (w <= 0) w = int(std::ceil(image->width));
            if (h <= 0) h = int(std::ceil(image->height));
            NSVGrasterizer* r = nsvgCreateRasterizer();
            p = {w, h, std::vector<unsigned char>(size_t(w) * size_t(h) * 4)};
            // Drawn with the same scale both ways and centred, then the pixels are not stretched.
            float s = std::min(float(w) / image->width, float(h) / image->height);
            nsvgRasterize(r, image, (float(w) - image->width * s) / 2, (float(h) - image->height * s) / 2, s, p.rgba.data(), w, h, w * 4);
            nsvgDeleteRasterizer(r);
        }
        nsvgDelete(image);
        return p;
    }
    int iw = 0, ih = 0, n = 0;
    unsigned char* px = stbi_load_from_memory(reinterpret_cast<const unsigned char*>(data.data()), int(data.size()), &iw, &ih, &n, 4);
    if (!px) return p;
    p = {iw, ih, std::vector<unsigned char>(px, px + size_t(iw) * size_t(ih) * 4)};
    stbi_image_free(px);
    return w > 0 && h > 0 ? resized(p, w, h) : p;
}

SDL_Texture* Images::get(const fs::path& file, int w, int h) {
    if (file.empty() || w < 1 || h < 1) return nullptr;
    w = std::min(w, 8192), h = std::min(h, 8192);
    std::string key = utf8(file) + "|" + std::to_string(w) + "x" + std::to_string(h);
    if (auto it = cache_.find(key); it != cache_.end()) return it->second.used = drawing_, it->second.texture;
    Pixels p;
    try {
        std::string ext = utf8(file.extension());
        for (auto& c : ext) c = char(std::tolower((unsigned char)c));
        p = loadPixels(readFile(file), ext == ".svg", w, h);
    } catch (const std::exception&) { // no such picture: the key gets its colour
    }
    return add(key, p);
}

SDL_Texture* Images::svg(const std::string& name, const std::string& data, int size) {
    std::string key = name + "|" + std::to_string(size);
    auto it = cache_.find(key);
    if (it != cache_.end()) it->second.used = drawing_;
    return it != cache_.end() ? it->second.texture : add(key, loadPixels(data, true, size, size));
}

SDL_Texture* Images::add(const std::string& key, const Pixels& p) {
    SDL_Texture* t = nullptr;
    if (!p.rgba.empty() && (t = SDL_CreateTexture(r_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, p.w, p.h))) {
        SDL_UpdateTexture(t, nullptr, p.rgba.data(), p.w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    }
    size_t bytes = t ? p.rgba.size() : 0;
    bytes_ += bytes;
    cache_[key] = {t, bytes, drawing_};
    return t;
}

void Images::trim(size_t max) {
    ++drawing_;
    while (bytes_ > max) {
        auto oldest = cache_.end();
        for (auto it = cache_.begin(); it != cache_.end(); ++it)
            if (it->second.bytes && (oldest == cache_.end() || it->second.used < oldest->second.used)) oldest = it;
        if (oldest->second.used + 1 >= drawing_) return; // all of them are on the screen
        SDL_DestroyTexture(oldest->second.texture);
        bytes_ -= oldest->second.bytes;
        cache_.erase(oldest);
    }
}

void Images::clear() {
    for (auto& [k, t] : cache_)
        if (t.texture) SDL_DestroyTexture(t.texture);
    cache_.clear();
    bytes_ = 0;
}

Surface::Surface(const Options& o) : events_(o.events) {
    SDL_PropertiesID p = SDL_CreateProperties();
    SDL_SetStringProperty(p, SDL_PROP_WINDOW_CREATE_TITLE_STRING, o.title.c_str());
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_X_NUMBER, o.x);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_Y_NUMBER, o.y);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, o.w);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, o.h);
    SDL_SetNumberProperty(p, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, Sint64(o.flags | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN));
    if (o.menuOf) SDL_SetPointerProperty(p, SDL_PROP_WINDOW_CREATE_PARENT_POINTER, o.menuOf), SDL_SetBooleanProperty(p, SDL_PROP_WINDOW_CREATE_MENU_BOOLEAN, true);
    window = SDL_CreateWindowWithProperties(p);
    SDL_DestroyProperties(p);
    if (!window) throw std::runtime_error(std::string("Can't open a window: ") + SDL_GetError());
    // OpenGL is the one that keeps a see-through window see-through on Windows and Linux.
#ifndef __APPLE__
    if (o.flags & SDL_WINDOW_TRANSPARENT) renderer = SDL_CreateRenderer(window, "opengl");
#endif
    if (!renderer) renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        std::string why = SDL_GetError();
        SDL_DestroyWindow(window);
        throw std::runtime_error("Can't draw in the window: " + why);
    }
    SDL_SetRenderVSync(renderer, o.vsync ? 1 : 0);
    context = ImGui::CreateContext();
    use();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    if (events_) ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);
    fonts = std::make_unique<BoardFonts>();
    images = std::make_unique<Images>(renderer);
}

Surface::~Surface() {
    use();
    images.reset();
    ImGui_ImplSDLRenderer3_Shutdown();
    if (events_) ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext(context);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
}

float Surface::density() const {
    float d = SDL_GetWindowPixelDensity(window);
    return d > 0 ? d : 1;
}
float Surface::scale() const {
    float s = SDL_GetWindowDisplayScale(window);
    return s > 0 ? s / px : 1;
}
bool Surface::visible() const {
    return !(SDL_GetWindowFlags(window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED));
}

void Surface::event(const SDL_Event& e) {
    use();
    if (events_) ImGui_ImplSDL3_ProcessEvent(&e);
}

void Surface::draw(const std::function<void()>& content, ImVec4 clear) {
    use();
    if (images) images->trim();
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    if (events_) {
        ImGui_ImplSDL3_NewFrame(); // counts in units of window size
        px = density();
    } else {
        int w = 0, h = 0;
        SDL_GetRenderOutputSize(renderer, &w, &h);
        io.DisplaySize = {float(w), float(h)};
        io.DeltaTime = 1 / 60.f;
    }
    ImGui::NewFrame();
    content();
    ImGui::Render();
    SDL_SetRenderDrawColorFloat(renderer, clear.x * clear.w, clear.y * clear.w, clear.z * clear.w, clear.w);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
}

bool Surface::save(const fs::path& png) {
    SDL_Surface* s = SDL_RenderReadPixels(renderer, nullptr);
    if (!s) return false;
    SDL_Surface* c = SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(s);
    if (!c) return false;
    bool ok = stbi_write_png(utf8(png).c_str(), c->w, c->h, 4, c->pixels, c->pitch);
    SDL_DestroySurface(c);
    return ok;
}

} // namespace kk
