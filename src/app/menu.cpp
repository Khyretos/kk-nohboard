// The menu of the keyboard window, behind the right mouse button. It is a small window of its own,
// because the keyboard can be smaller than the menu.
#include "app.h"
#include "platform/platform.h"
#include "ui.h"

#include <algorithm>
#include <cmath>

namespace kk {
using namespace ui;

namespace {
constexpr float kWide = 17, kRow = 2.3f, kLine = 0.8f, kEdge = 0.5f; // in letters
constexpr int kRows = 11, kLines = 3;

bool item(const char* name, Icon i, bool enabled = true) {
    const Theme& t = theme();
    ImVec2 a = ImGui::GetCursorScreenPos(), size{ImGui::GetContentRegionAvail().x, em(kRow)}, b{a.x + size.x, a.y + size.y};
    ImGui::BeginDisabled(!enabled);
    bool hit = ImGui::InvisibleButton(name, size, ImGuiButtonFlags_EnableNav);
    ImGui::EndDisabled();
    bool on = enabled && (ImGui::IsItemHovered() || ImGui::IsItemFocused());
    auto* d = ImGui::GetWindowDrawList();
    if (on) d->AddRectFilled(a, b, col(mix(t.card, t.pick, 0.3f)), em(0.5f));
    float y = (a.y + b.y) / 2;
    icon(d, i, {a.x + em(1.2f), y}, em(1.25f), col(alpha(t.mark, enabled ? 1 : 0.4f)));
    text(d, semibold, em(), {a.x + em(2.5f), y - em(1.21f) / 2}, alpha(t.text, enabled ? 1 : 0.45f), name);
    return hit;
}
void line() {
    ImVec2 a = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, y = std::round(a.y + em(kLine) / 2);
    ImGui::GetWindowDrawList()->AddLine({a.x, y}, {a.x + w, y}, col(theme().line), std::max(1.f, em(0.07f)));
    ImGui::Dummy({w, em(kLine)});
}
} // namespace

void App::openMenu(int x, int y) {
    menu.reset(), chosen_ = nullptr;
    float k = board->scale() * 15; // the size of a letter
    Surface::Options o;
    o.title = "KK NohBoard - menu";
    o.w = int(std::ceil(k * kWide)), o.h = int(std::ceil(k * (kRow * kRows + kLine * kLines + 2 * kEdge)));
    o.x = x, o.y = y;
    // As high as the keyboard, or it opens behind it. The newest of two such windows is in front.
    o.flags = SDL_WINDOW_TRANSPARENT | (settings.onTop ? SDL_WINDOW_ALWAYS_ON_TOP : 0);
    o.events = true, o.menuOf = board->window;
    WindowClass name("kk-nohboard-menu");
    try {
        menu = std::make_unique<Surface>(o);
    } catch (const std::exception& e) { // everything in it is in the panel as well
        log(e.what());
        return openPanel();
    }
    ui::setup();
    SDL_ShowWindow(menu->window);
    // Windows doesn't always put it in front of the panel, which belongs to the keyboard as well.
    SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
    if (!onTopNeedsHelp()) SDL_RaiseWindow(menu->window);
    SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED);
    menuFrames_ = 4, menuUsed_ = clock(), menuGone_ = 0;
    // Hyprland draws pinned windows, such as the keyboard, above all others. The rule for the menu does
    // the same for the menu; this is for when it was open before Hyprland knew the rule.
    menuPinAt_ = desktop != Desktop::Other && settings.onTop ? menuUsed_ + 60 : 0;
}

void App::menuEvent(const SDL_Event& e) {
    if (menu->owns(e)) {
        if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return menu.reset();
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) return menu.reset();
        if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) menuUsed_ = clock(), menuGone_ = 0;
        menu->event(e);
        menuFrames_ = 4;
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) menu.reset(); // in another window of this program
    else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST && SDL_GetKeyboardFocus() != menu->window && SDL_GetKeyboardFocus() != board->window) menu.reset();
}

void App::drawMenu() {
    ui::begin(menu->scale());
    const Theme& t = theme();
    ImVec2 size = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em(kEdge), em(kEdge)});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
    ImGui::Begin("menu", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
    auto* d = ImGui::GetWindowDrawList();
    float r = em(0.8f), edge = std::max(1.f, em(0.1f));
    d->AddRectFilled({0, 0}, size, col(t.card), r);
    d->AddRect({edge / 2, edge / 2}, {size.x - edge / 2, size.y - edge / 2}, col(t.mark), r, edge);

    auto page = [this](View v, bool name = false) {
        return [this, v, name] { view = v, askName = name, openPanel(); };
    };
    auto save = [this](bool style) {
        return [this, style] {
            if (!(style ? saveStyle() : saveLayout())) openPanel(); // it tells what went wrong
        };
    };
    if (item("Control panel", Icon::Window)) chosen_ = [this] { openPanel(); };
    line();
    if (item("Load a keyboard", Icon::Layouts)) chosen_ = page(View::Layouts);
    if (item("Colours and letters", Icon::Palette)) chosen_ = page(View::Look);
    if (item("Edit this keyboard", Icon::Pencil)) chosen_ = page(View::Edit);
    if (item("Settings", Icon::Settings)) chosen_ = page(View::Settings);
    line();
    if (item("Save keyboard", Icon::Save, doc.layoutChanged)) chosen_ = save(false);
    if (item("Save keyboard as", Icon::Copy)) chosen_ = page(View::Edit, true);
    if (item("Save style", Icon::Save, doc.styleChanged)) chosen_ = save(true);
    if (item("Save style as", Icon::Copy)) chosen_ = page(View::Look, true);
    line();
    if (item("Hide keyboard", Icon::EyeOff)) chosen_ = [this] { showBoard(false); };
    if (item("Quit", Icon::Quit)) chosen_ = [this] { quit(); };
    ImGui::End();
    ImGui::PopStyleVar(2);
}

} // namespace kk
