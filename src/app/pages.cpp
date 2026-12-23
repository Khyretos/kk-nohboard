// The pages Layouts, Look and Settings.
#include "app.h"
#include "platform/platform.h"
#include "ui.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace kk {
using namespace ui;

namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

// File dialogs answer later and from another thread, so the answer goes through the event queue.
void SDLCALL dropAnswer(void* window, const char* const* files, int) {
    if (!files || !*files) return;
    SDL_Event e{};
    e.type = SDL_EVENT_DROP_FILE;
    e.drop.windowID = SDL_WindowID(uintptr_t(window));
    // The queue doesn't copy the name; a few bytes per chosen file are never given back.
    e.drop.data = SDL_strdup(*files);
    SDL_PushEvent(&e);
}

struct Thumb {
    Layout layout;
    Style style;
    bool ok = false;
};
Thumb& thumb(App& a, const Entry& e) {
    static std::map<std::string, Thumb> cache;
    static int saves = 0;
    if (saves != a.saves) cache.clear(), saves = a.saves;
    std::string key = e.category + "/" + e.name;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    Thumb t;
    try {
        t.layout = parseLayout(readFile(a.library.layoutFile(e.category, e.name)));
        if (!e.styles.empty()) t.style = parseStyle(readFile(a.library.styleFile(e.category, e.name, e.styles[0], false)));
        else t.style = Style::standard();
        t.ok = true;
    } catch (const std::exception&) {
    }
    return cache[key] = std::move(t);
}

void layoutTile(App& a, const Entry& e, ImVec2 size) {
    const Theme& t = theme();
    ImGui::PushID(e.category.c_str()), ImGui::PushID(e.name.c_str());
    ImVec2 p = ImGui::GetCursorScreenPos(), b{p.x + size.x, p.y + size.y};
    bool hit = ImGui::InvisibleButton("tile", size, ImGuiButtonFlags_EnableNav);
    bool chosen = a.doc.category == e.category && a.doc.keyboard == e.name;
    float hover = glide(ImGui::GetItemID(), ImGui::IsItemHovered());
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    if (ImGui::IsItemVisible()) {
        auto* d = ImGui::GetWindowDrawList();
        float r = em(0.8f), foot = em(3.2f), pad = em(0.6f), up = -em(0.15f) * hover;
        p.y += up, b.y += up;
        if (hover > 0) glow(d, p, b, r, em(0.9f), alpha(t.light, 0.22f * hover));
        d->AddRectFilled(p, b, col(chosen ? mix(t.card, theme().pick, 0.26f) : mix(t.dark ? mix(t.card, white, 0.05f) : t.card, t.mark, 0.07f * hover)), r);
        d->AddRectFilled({p.x, p.y}, {b.x, b.y - foot}, col(t.field), r, ImDrawFlags_RoundTop);
        Thumb& th = thumb(a, e);
        float w = size.x - pad * 2, h = size.y - foot - pad * 2;
        if (th.ok) {
            BoardView v;
            v.layout = &th.layout, v.style = &th.style, v.root = a.library.root(), v.category = e.category, v.keyboard = e.name;
            v.scale = std::min({w / float(th.layout.width), h / float(th.layout.height), 1.f});
            v.at = {p.x + pad + (w - float(th.layout.width) * v.scale) / 2, p.y + pad + (h - float(th.layout.height) * v.scale) / 2};
            drawBoard(d, *a.panel, v);
        }
        d->AddRect(p, b, col(chosen ? theme().pick : mix(t.line, t.mark, hover)), r, em(chosen ? 0.14f : 0.08f));
        float room = size.x - em(1.6f) - (chosen ? em(1.8f) : 0);
        textFit(d, semibold, em(), {p.x + em(0.8f), b.y - foot + em(0.4f)}, room, t.text, e.name);
        textFit(d, regular, em(0.9f), {p.x + em(0.8f), b.y - foot + em(1.65f)}, room, t.text2, e.category);
        if (chosen) icon(d, Icon::Check, {b.x - em(1.4f), b.y - foot / 2}, em(1.4f), col(t.mark), 3);
    }
    if (hit) a.open(e.category, e.name, e.styles.empty() ? "" : e.styles[0], false);
    ImGui::PopID(), ImGui::PopID();
}

} // namespace

// Asks for a name and a folder. Returns true once when the person confirms.
bool nameDialog(App& a, const char* id, const char* title, const char* confirm, std::string* name, std::string* folder, bool* everywhere) {
    bool done = false;
    if (beginDialog(id, em(32))) {
        label(title);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        input("name", name, "Name");
        bool enter = ImGui::IsKeyPressed(ImGuiKey_Enter);
        if (folder) input("folder", folder, "Folder", Icon::Folder);
        if (everywhere) toggle("Offer it for every keyboard", everywhere);
        gap(0.3f);
        float w = (room() - gapSize()) / 2;
        bool ready = !fileName(*name).empty() && (!folder || !fileName(*folder).empty());
        if (button("yes", confirm, Icon::Check, w, Tone::Main, ready) || (enter && ready)) done = true;
        same();
        if (button("no", "Cancel", Icon::Close, w) || ImGui::IsKeyPressed(ImGuiKey_Escape) || done) ImGui::CloseCurrentPopup();
        endDialog();
    }
    return done;
}

void pageLayouts(App& a) {
    static std::string newName, newFolder;
    auto ids = a.library.categories();
    std::string find = lower(a.search);
    std::vector<const Entry*> shown;
    for (auto& e : a.library.entries())
        if ((a.categoryFilter.empty() || e.category == a.categoryFilter) && (find.empty() || lower(e.name + " " + e.category).find(find) != std::string::npos)) shown.push_back(&e);

    Row row("layouts", 1);
    row.card(("Keyboards (" + std::to_string(shown.size()) + ")###Keyboards").c_str(), Icon::Keyboard);
    float full = room(), g = gapSize(), one = (full - g * 3) / 4;
    input("search", &a.search, "Search", Icon::Search, one);
    same();
    if (beginCombo("category", a.categoryFilter.empty() ? "All folders" : a.categoryFilter, one, Icon::Folder)) {
        if (option("All folders", a.categoryFilter.empty())) a.categoryFilter.clear(), ImGui::CloseCurrentPopup();
        for (auto& c : ids)
            if (option(c.c_str(), c == a.categoryFilter)) a.categoryFilter = c, ImGui::CloseCurrentPopup();
        endCombo();
    }
    same();
    if (button("new", "New keyboard", Icon::Plus, one)) newName = "", newFolder = "My keyboards", ImGui::OpenPopup("new keyboard");
    same();
    if (button("import", "Add a folder", Icon::Import, one)) SDL_ShowOpenFolderDialog(dropAnswer, reinterpret_cast<void*>(uintptr_t(SDL_GetWindowID(a.panel->window))), a.panel->window, nullptr, false);
    tip("Pick a folder with keyboards made for NohBoard, or drop one on this window.");
    if (nameDialog(a, "new keyboard", "Name of the new keyboard", "Make it", &newName, &newFolder, nullptr)) {
        if (a.library.taken(fileName(newFolder), fileName(newName))) a.say("That name is already used in this folder.");
        else {
            Layout l;
            l.width = 600, l.height = 200;
            try {
                writeFile(a.library.layoutFile(fileName(newFolder), fileName(newName)), dump(l));
                a.library.scan();
                a.open(fileName(newFolder), fileName(newName), "", false);
                a.view = App::View::Edit;
            } catch (const std::exception& e) {
                a.say(e.what());
            }
            return;
        }
    }

    int n = std::max(2, int((full + g) / (em(16) + g)));
    float w = std::floor((full - g * float(n - 1)) / float(n));
    ImVec2 p = ImGui::GetCursorScreenPos();
    float h = std::round(w * 0.42f + em(3.2f));
    int i = 0;
    for (auto* e : shown) {
        ImGui::SetCursorScreenPos({std::round(p.x + float(i % n) * (full + g) / float(n)), p.y + float(i / n) * (h + g)});
        layoutTile(a, *e, {w, h});
        ++i;
    }
    if (shown.empty()) note("No keyboard with that name. Clear the search to see all of them.");
}

// ---- look ----

namespace {

void fontControls(App& a, Look& k, bool& changed) {
    label("Letters");
    if (beginCombo("font", k.font.family, 0, Icon::Text)) {
        static std::string find;
        if (ImGui::IsWindowAppearing()) find.clear(), ImGui::SetKeyboardFocusHere();
        input("find", &find, "Search", Icon::Search);
        std::string f = lower(find);
        for (auto& n : fontFamilies())
            if (f.empty() || lower(n).find(f) != std::string::npos)
                if (option(n.c_str(), n == k.font.family)) k.font.family = n, k.font.extra = Json::object(), changed = true, ImGui::CloseCurrentPopup();
        endCombo();
    }
    int size = int(std::lround(k.font.size));
    if (slider("Size", &size, 4, 96, " pt")) k.font.size = float(size), changed = true;
    float g = gapSize(), w = (room() - g) / 2;
    if (button("bold", "Bold", Icon::None, w, k.font.style & 1 ? Tone::Chosen : Tone::Normal)) k.font.style ^= 1, changed = true;
    same();
    if (button("italic", "Italic", Icon::None, w, k.font.style & 2 ? Tone::Chosen : Tone::Normal)) k.font.style ^= 2, changed = true;
}

bool pictureChoice(App& a, const char* id, std::string* image) {
    bool changed = false;
    if (beginCombo(id, image->empty() ? "No picture" : *image, 0, Icon::Image)) {
        changed |= input("file", image, "Name of the file", Icon::Pencil);
        if (option("No picture", image->empty())) image->clear(), changed = true, ImGui::CloseCurrentPopup();
        std::error_code ec;
        std::vector<std::string> names;
        for (auto& f : fs::directory_iterator(a.library.root() / fromUtf8(a.doc.category) / "images", ec)) names.push_back(utf8(f.path().filename()));
        std::sort(names.begin(), names.end());
        for (auto& n : names)
            if (option(n.c_str(), n == *image)) *image = n, changed = true, ImGui::CloseCurrentPopup();
        if (names.empty()) note("Put pictures (PNG, JPG or SVG) in the folder \"images\" next to this keyboard. You find it with Settings > Open the folder.");
        endCombo();
    }
    return changed;
}

} // namespace

void pageLook(App& a) {
    static std::string saveName;
    static bool everywhere = false;
    Style& s = a.doc.style;
    const Entry* entry = a.library.find(a.doc.category, a.doc.keyboard);
    const Element* sel = a.doc.layout.find(a.selected);
    if (!sel || sel->kind == kk::Kind::MouseSpeed) a.onlySelected = false;
    float g = gapSize();

    Row row("look", 3);
    row.card("Style", Icon::Palette);
    if (beginCombo("style", a.doc.styleName.empty() ? "Default" : a.doc.styleName, 0, Icon::Palette)) {
        if (option("Default", a.doc.styleName.empty())) a.open(a.doc.category, a.doc.keyboard, "", false), ImGui::CloseCurrentPopup();
        if (entry)
            for (auto& n : entry->styles)
                if (option(n.c_str(), !a.doc.globalStyle && n == a.doc.styleName)) a.open(a.doc.category, a.doc.keyboard, n, false), ImGui::CloseCurrentPopup();
        for (auto& n : a.library.globalStyles())
            if (option((n + " (for every keyboard)###g" + n).c_str(), a.doc.globalStyle && n == a.doc.styleName)) a.open(a.doc.category, a.doc.keyboard, n, true), ImGui::CloseCurrentPopup();
        endCombo();
    }
    float half = (room() - g) / 2;
    if (button("save", "Save", Icon::Save, half, Tone::Main, a.doc.styleChanged)) {
        if (a.doc.styleName.empty()) saveName = "", everywhere = false, ImGui::OpenPopup("save style");
        else if (a.saveStyle()) a.say("Style saved.");
    }
    same();
    if (button("saveas", "Save as", Icon::Copy, half) | std::exchange(a.askName, false)) saveName = a.doc.styleName, everywhere = a.doc.globalStyle, ImGui::OpenPopup("save style");
    if (nameDialog(a, "save style", "Name of the style", "Save", &saveName, nullptr, &everywhere) && a.saveStyleAs(saveName, everywhere)) a.say("Style saved.");
    if (button("export", "Save as a file", Icon::Folder, -1)) a.askFile(true);

    label("Behind the keys");
    if (segments("background", &a.settings.background, {"Style", "See-through", "Own"})) a.settingsChanged(), a.applyWindow();
    if (a.settings.background == Settings::FromStyle) {
        bool c = color("Background", &s.background);
        c |= pictureChoice(a, "backpicture", &s.backgroundImage);
        if (c) a.touched(false, true);
    } else if (a.settings.background == Settings::OwnColor) {
        if (color("Own colour", &a.settings.ownColor)) a.settingsChanged(), a.redraw();
        note("Handy for a green screen in your streaming program.");
    } else {
        note("Only the keys are visible. In OBS, tick \"Allow transparency\" or \"Capture alpha\" where it is offered.");
    }

    // One set of controls for all keys or for the key that is picked in the preview.
    int which = a.onlySelected, state = a.pressedLook;
    Look k = a.onlySelected ? s.look(a.selected, a.pressedLook) : a.pressedLook ? s.pressed : s.loose;
    bool changed = false;
    row.card("Keys", Icon::Keyboard);
    if (segments("which", &which, {"All keys", "Picked key"})) {
        a.onlySelected = which && sel && sel->kind != kk::Kind::MouseSpeed;
        if (which && !a.onlySelected) a.say("Click a key in the preview first.");
        k = a.onlySelected ? s.look(a.selected, a.pressedLook) : a.pressedLook ? s.pressed : s.loose;
    }
    if (segments("state", &state, {"Not pressed", "Pressed"})) {
        a.pressedLook = state;
        k = a.onlySelected ? s.look(a.selected, a.pressedLook) : a.pressedLook ? s.pressed : s.loose;
    }
    half = (room() - g) / 2;
    changed |= color("Key", &k.background, half);
    same();
    changed |= color("Text", &k.text, half);
    changed |= pictureChoice(a, "picture", &k.image);
    changed |= toggle("Line around the key", &k.showOutline);
    if (k.showOutline) {
        changed |= color("Line", &k.outline);
        changed |= slider("Thickness", &k.outlineWidth, 1, 20);
    }

    row.card(a.doc.layout.uses(kk::Kind::MouseSpeed) ? "Letters and mouse###letters" : "Letters###letters", Icon::Text);
    fontControls(a, k, changed);
    if (a.onlySelected && s.keys.contains(a.selected))
        if (button("reset", "Same as all keys again", Icon::Undo, -1)) s.keys.erase(a.selected), a.touched(false, true), changed = false;
    if (a.doc.layout.uses(kk::Kind::MouseSpeed)) {
        label("Mouse movement");
        if (segments("pointer", &a.settings.mousePointer, {"Dot", "Arrow"})) a.settingsChanged(), a.redraw();
        half = (room() - g) / 2;
        bool c = color(a.settings.mousePointer ? "Slow" : "Disc", a.settings.mousePointer ? &s.mouse.inner : &s.mouse.outer, half);
        same();
        c |= color(a.settings.mousePointer ? "Fast" : "Dot##c", a.settings.mousePointer ? &s.mouse.outer : &s.mouse.inner, half);
        if (a.settings.mousePointer) c |= slider("Thickness of the ring", &s.mouse.outlineWidth, 1, 10);
        if (c) a.touched(false, true);
    }
    if (changed) {
        if (a.onlySelected) (a.pressedLook ? s.keys[a.selected].pressed : s.keys[a.selected].loose) = k;
        else (a.pressedLook ? s.pressed : s.loose) = k;
        a.touched(false, true);
    }
}

// ---- settings ----

void pageSettings(App& a) {
    Settings& s = a.settings;
    bool window = false, keys = false, other = false;
    float g = gapSize();
    {
        Row row("settings", 3);
        row.card("Keyboard window", Icon::Window);
        window |= slider("Size", &s.scale, 25, 400, "%");
        window |= toggle("Title bar", &s.frame, "Without it, drag the keyboard itself.");
        const char* top = a.desktop == App::Desktop::Hyprland      ? "Above full-screen programs too, on every workspace."
                          : a.desktop == App::Desktop::OldHyprland ? "Needs Hyprland 0.55 with Lua settings, or your own window rule."
                          : onTopNeedsHelp()                       ? "On Wayland your desktop decides this; see its window rules."
                                                                   : nullptr;
        window |= toggle("Stay on top", &s.onTop, top);
        window |= toggle("Clicks go through", &s.clickThrough, "The mouse works on what is behind the keyboard.");
        label("Name of the window");
        window |= input("title", &s.windowTitle, "KK NohBoard");

        row.card("Keys and mouse", Icon::Keyboard);
        keys |= slider("Keep keys lit", &s.pressHold, 0, 1000, " ms");
        keys |= slider("Keep the wheel lit", &s.scrollHold, 10, 1000, " ms");
        keys |= slider("Mouse sensitivity", &s.mouseSensitivity, 1, 500);
        label("Letters");
        keys |= segments("caps", &s.capitalization, {"As typed", "Capitals", "Small"});
        if (s.capitalization) {
            keys |= toggle("Shift changes letters", &s.shiftForLetters);
            keys |= toggle("Shift changes symbols", &s.shiftForSymbols);
        }
        keys |= toggle("Count the clicks of the wheel", &s.scrollCount);

        row.card("This panel", Icon::Theme);
        bool look = false;
        if (beginCombo("theme", theme().name, 0, Icon::Palette)) {
            for (auto& t : themes())
                if (option(t.name, &t == &theme())) s.theme = t.id, look = true, ImGui::CloseCurrentPopup();
            endCombo();
        }
        if (s.theme == "own") {
            look |= color("Background", &s.themeBackground);
            look |= color("Accent", &s.themeAccent);
            look |= color("Main buttons", &s.themeButton);
        }
        look |= toggle("Movement", &s.animations, "Moving light and bars in this panel.");
        if (look) a.applyTheme(), other = true;
        if (toggle("Icon in the system tray", &s.tray)) window = true;
        label("Keys that open this panel");
        std::string keyNames;
        for (int c : a.record == App::Record::Hotkey ? a.recorded : s.panelKeys) keyNames += (keyNames.empty() ? "" : " + ") + keyName(c);
        bool rec = a.record == App::Record::Hotkey;
        if (button("hotkey", rec ? (keyNames.empty() ? "Press the keys now" : keyNames.c_str()) : keyNames.empty() ? "None" : keyNames.c_str(), Icon::Record, -1, rec ? Tone::Chosen : Tone::Normal))
            a.record = rec ? App::Record::None : App::Record::Hotkey, a.recorded.clear();
    }
    gap(0.05f);
    {
        Row row("prompts", 3);
        row.card("Key prompts", Icon::Prompt);
        bool change = toggle("Show shortcuts on the screen", &s.prompts, "Large, while you press them. For tutorials.");
        change |= toggle("Also plain letters", &s.promptTyping, "Leave this off when you type passwords.");
        int inRow = s.promptRow;
        if (segments("row", &inRow, {"Below each other", "In a row"})) s.promptRow = inRow, change = true;

        row.card("How many, how long", Icon::Settings);
        change |= slider("Shown together", &s.promptLines, 1, 12);
        change |= slider("Stay for", &s.promptSeconds, 1, 15, " s");
        change |= slider("Text size", &s.promptSize, 16, 120);
        change |= slider("Dark behind the keys", &s.promptPlate, 0, 100, "%");
        float third = (room() - g * 2) / 3;
        change |= color("Key", &s.promptKey, third);
        same();
        change |= color("Text", &s.promptText, third);
        same();
        change |= color("Edge", &s.promptEdge, third);

        row.card("Where on the screen", Icon::Move);
        // A small screen with the nine places.
        float w = room(), h = std::round(w * 0.42f);
        ImVec2 p = ImGui::GetCursorScreenPos();
        auto* d = ImGui::GetWindowDrawList();
        const Theme& t = theme();
        d->AddRectFilled(p, {p.x + w, p.y + h}, col(t.field), em(0.7f));
        d->AddRect(p, {p.x + w, p.y + h}, col(t.line), em(0.7f), std::max(1.f, em(0.08f)));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        for (int i = 0; i < 9; ++i) {
            ImVec2 a0{p.x + w * float(i % 3) / 3, p.y + h * float(i / 3) / 3}, c0{a0.x + w / 6, a0.y + h / 6};
            ImGui::SetCursorScreenPos(a0);
            ImGui::PushID(i);
            if (ImGui::InvisibleButton("place", {w / 3, h / 3}, ImGuiButtonFlags_EnableNav)) s.promptPlace = i, a.placingPrompts = false, change = true;
            float hover = glide(ImGui::GetItemID(), ImGui::IsItemHovered());
            ImGui::PopID();
            bool chosen = s.promptPlace == i;
            float bw = w * 0.11f, bh = h * 0.075f;
            if (chosen) glow(d, {c0.x - bw, c0.y - bh}, {c0.x + bw, c0.y + bh}, em(0.3f), em(0.5f), alpha(t.pick, 0.35f));
            d->AddRectFilled({c0.x - bw, c0.y - bh}, {c0.x + bw, c0.y + bh}, col(chosen ? t.pick : mix(mix(t.card, t.text, 0.2f), t.mark, 0.6f * hover)), em(0.3f));
        }
        ImGui::PopStyleVar();
        ImGui::SetCursorScreenPos({p.x, p.y + h + g});
        if (button("drag", a.placingPrompts ? "Done" : s.promptPlace == 9 ? "Own place (drag again)" : "Drag it somewhere else", Icon::Move, -1, a.placingPrompts || s.promptPlace == 9 ? Tone::Chosen : Tone::Normal, s.prompts))
            a.placingPrompts = !a.placingPrompts, change = true;
        if (onTopNeedsHelp()) note("Your desktop places this window itself. Start the program without SDL_VIDEO_DRIVER=wayland to choose the place here.");
        if (change) a.applyKeys(), a.applyPrompts(), other = true;
    }
    gap(0.05f);
    {
        Row row("program", 2);
        row.card("Your files", Icon::Folder);
        float half = (room() - g) / 2;
        note("Your keyboards, styles and settings are plain files in one folder. Nothing you type is ever saved or sent.");
        if (button("folder", "Open the folder", Icon::Folder, half)) SDL_OpenURL(("file://" + std::string(utf8(a.library.root())[0] == '/' ? "" : "/") + utf8(a.library.root())).c_str());
        same();
        if (button("import", "Add keyboards", Icon::Import, half)) SDL_ShowOpenFolderDialog(dropAnswer, reinterpret_cast<void*>(uintptr_t(SDL_GetWindowID(a.panel->window))), a.panel->window, nullptr, false);

        row.card("Made by many", Icon::Heart);
        note("KK NohBoard " KK_VERSION " is based on NohBoard by Eric \"ThoNohT\" Bataille and everyone who helped on it. Free software under the GNU GPL 2.");
        if (button("original", "The original", Icon::Link, half)) SDL_OpenURL("https://github.com/ThoNohT/NohBoard");
        same();
        if (button("credits", "All credits", Icon::Heart, half)) SDL_OpenURL("https://github.com/Khyretos/kk-nohboard#credits");
    }
    if (window) a.applyWindow(), a.settingsChanged();
    if (keys) a.applyKeys(), a.settingsChanged();
    if (other) a.settingsChanged();
}

} // namespace kk
