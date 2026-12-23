// The whole program, used as a person does: the test moves the mouse, clicks and types in the control
// panel and looks at the pixels of the windows. Needs a desktop; tests/desktop.sh makes a hidden one.
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest.h>

#include "app/app.h"
#include "app/platform/platform.h"
#include "app/ui.h"

#include <imgui_internal.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>

using namespace kk;

// ---- the clock and the mouse ----

// The tests have their own, so that a busy computer or somebody who uses the mouse meanwhile changes
// nothing. CMakeLists.txt gives ImGui and the program these functions in place of those of SDL.
namespace {
uint64_t now = 1000; // milliseconds; every turn of the loop takes 5
SDL_FPoint mouse{};  // on the screen
bool posting = false, drawing = false, rightClicks = false; // rightClicks: also those that the system sends
void post(SDL_Event& e) { posting = true, SDL_PushEvent(&e), posting = false; }
bool SDLCALL onlyOurs(void*, SDL_Event* e) {
    if (rightClicks && (e->type == SDL_EVENT_MOUSE_BUTTON_DOWN || e->type == SDL_EVENT_MOUSE_BUTTON_UP) && e->button.button == SDL_BUTTON_RIGHT) return true;
    switch (e->type) {
    case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_WINDOW_MOUSE_ENTER: case SDL_EVENT_WINDOW_MOUSE_LEAVE: case SDL_EVENT_WINDOW_FOCUS_LOST:
    case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP: case SDL_EVENT_TEXT_INPUT: case SDL_EVENT_TEXT_EDITING: return posting;
    default: return true;
    }
}
} // namespace
Uint64 SDLCALL kkTestCounter() { return now * SDL_GetPerformanceFrequency() / 1000; }
SDL_MouseButtonFlags SDLCALL kkTestMouse(float* x, float* y) {
    if (x) *x = mouse.x;
    if (y) *y = mouse.y;
    return 0;
}
// Without a graphics card, filling in the pixels takes nearly all the time. Only done when they are looked at.
extern "C" bool SDLCALL kkTestGeometry(SDL_Renderer* r, SDL_Texture* t, const float* xy, int xyStride, const SDL_FColor* color, int colorStride, const float* uv, int uvStride,
                            int vertices, const void* indices, int count, int size) {
    return !drawing || SDL_RenderGeometryRaw(r, t, xy, xyStride, color, colorStride, uv, uvStride, vertices, indices, count, size);
}

// ---- where the controls are ----

namespace {
struct Seen {
    ImRect box;
    ImGuiWindow* window;
};
std::map<std::pair<ImGuiContext*, ImGuiID>, Seen> controls;
} // namespace
void ImGuiTestEngineHook_ItemAdd(ImGuiContext* c, ImGuiID id, const ImRect& box, const ImGuiLastItemData*) { controls[{c, id}] = {box, c->CurrentWindow}; }
void ImGuiTestEngineHook_ItemInfo(ImGuiContext*, ImGuiID, const char*, ImGuiItemStatusFlags) {}
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext*, ImGuiID) { return nullptr; }

namespace {

struct TempDir {
    fs::path path = fs::temp_directory_path() / ("kk-ui-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TempDir() { fs::create_directories(path); }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

App::Options options(const fs::path& data) {
    App::Options o;
    o.data = data, o.panel = true, o.width = 1300, o.height = 1500;
    return o;
}

// Reads the pixels of a window.
Pixels pixels(Surface& s) {
    TempDir d;
    fs::path f = d.path / "shot.png";
    s.use();
    REQUIRE(s.save(f));
    if (const char* k = std::getenv("KK_KEEP")) fs::copy_file(f, k, fs::copy_options::overwrite_existing);
    return loadPixels(readFile(f), false, 0, 0);
}
// The program with a mouse and a keyboard.
struct Person {
    TempDir dir;
    App app;
    ImVec2 at;

    explicit Person(const std::string& settings = "") : app((prepare(dir, settings), options(dir.path))) {
        app.clock = [] { return now; };
        app.start();
        SDL_SetRenderVSync(app.panel->renderer, 0); // no waiting for the screen
        turns(8);
    }
    ~Person() {
        app.doc.layoutChanged = app.doc.styleChanged = false;
        app.finish();
    }
    static void prepare(const TempDir& d, const std::string& settings) {
        if (!settings.empty()) writeFile(d.path / "settings.json", settings);
    }

    void turns(int n) {
        for (int i = 0; i < n && app.running(); ++i) {
            SDL_Event e{};
            // Means nothing, but the program doesn't sleep and draws the panel again.
            e.type = SDL_EVENT_WINDOW_OCCLUDED, e.window.windowID = SDL_GetWindowID(app.panel ? app.panel->window : nullptr);
            post(e);
            if (app.panel) app.panel->context->TestEngineHookItems = true;
            if (app.menu) app.menu->context->TestEngineHookItems = true;
            app.step();
            now += 5;
        }
    }
    void wait(int ms) {
        for (uint64_t end = now + Uint64(ms); now < end && app.running();) turns(1);
    }
    // For what the desktop or another thread does. The long time is only used up when it goes wrong.
    template <class F> bool until(F&& done) {
        for (uint64_t end = SDL_GetTicks() + 30'000; !done() && SDL_GetTicks() < end; SDL_Delay(2)) turns(1);
        return done();
    }

    // ---- mouse ----
    SDL_Window* window() { return app.panel->window; }
    void move(ImVec2 p) {
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_MOTION, e.motion.windowID = SDL_GetWindowID(window()), e.motion.x = at.x = p.x, e.motion.y = at.y = p.y;
        int x = 0, y = 0;
        SDL_GetWindowPosition(window(), &x, &y);
        mouse = {float(x) + p.x, float(y) + p.y};
        post(e), turns(2);
    }
    void press(bool down, int button = SDL_BUTTON_LEFT) {
        SDL_Event e{};
        e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.windowID = SDL_GetWindowID(window()), e.button.button = Uint8(button), e.button.down = down, e.button.x = at.x, e.button.y = at.y;
        post(e), turns(2);
    }
    void clickAt(ImVec2 p, int button = SDL_BUTTON_LEFT) { move(p), press(true, button), press(false, button), turns(3), rest(); }
    void rest() { // the next click must not count as a double click
        if (app.panel) app.panel->use(), ImGui::GetIO().MouseClickedTime[0] = -100, ImGui::GetIO().MouseClickedTime[1] = -100;
    }
    void dragTo(ImVec2 from, ImVec2 to) {
        move(from), press(true);
        move({(from.x + to.x) / 2, (from.y + to.y) / 2}), move(to), press(false), turns(3), rest();
    }

    // In the menu of the keyboard, or anywhere in another window than the panel.
    ImVec2 inMenu(const char* item) {
        turns(4);
        app.menu->use();
        ImGuiWindow* w = ImGui::FindWindowByName("menu");
        REQUIRE(w);
        auto it = controls.find({ImGui::GetCurrentContext(), ImHashStr(item, 0, w->ID)});
        REQUIRE_MESSAGE(it != controls.end(), "not in the menu: " << item);
        return it->second.box.GetCenter();
    }
    void mouseOn(SDL_Window* w, Uint32 type, ImVec2 p, int button = 0) {
        SDL_Event e{};
        e.type = type;
        if (type == SDL_EVENT_MOUSE_MOTION) e.motion.windowID = SDL_GetWindowID(w), e.motion.x = p.x, e.motion.y = p.y;
        else e.button.windowID = SDL_GetWindowID(w), e.button.button = Uint8(button), e.button.down = type == SDL_EVENT_MOUSE_BUTTON_DOWN, e.button.x = p.x, e.button.y = p.y;
        post(e), turns(2);
    }
    void openMenu() { mouseOn(app.board->window, SDL_EVENT_MOUSE_BUTTON_UP, {5, 5}, SDL_BUTTON_RIGHT); }
    void pick(const char* item, bool works = true) {
        openMenu();
        REQUIRE(app.menu);
        ImVec2 p = inMenu(item);
        SDL_Window* w = app.menu->window;
        int x = 0, y = 0;
        SDL_GetWindowPosition(w, &x, &y), mouse = {float(x) + p.x, float(y) + p.y};
        mouseOn(w, SDL_EVENT_MOUSE_MOTION, p), mouseOn(w, SDL_EVENT_MOUSE_BUTTON_DOWN, p, SDL_BUTTON_LEFT);
        if (app.menu) mouseOn(w, SDL_EVENT_MOUSE_BUTTON_UP, p, SDL_BUTTON_LEFT);
        turns(4);
        CHECK(!app.menu == works); // it goes away when something is chosen
        app.menu.reset();
    }

    // ---- controls, named by the path to them: window > card > control ----
    ImGuiWindow* find(const std::string& name) {
        app.panel->use();
        ImGuiContext& g = *ImGui::GetCurrentContext();
        if (name == "popup") return g.OpenPopupStack.empty() ? nullptr : g.OpenPopupStack.back().Window;
        for (auto* w : g.Windows) {
            std::string n = w->Name;
            if (w->Active && n.substr(n.rfind('/') + 1).rfind(name, 0) == 0) return w;
        }
        return nullptr;
    }
    // The last part of a path is a control of ui.h, or the name of an ImGui one when it starts with #.
    Seen* lookup(const std::string& path) {
        size_t p = path.find('>');
        ImGuiWindow* w = find(path.substr(0, p));
        if (!w) return nullptr;
        ImGuiID id = w->ID;
        std::string last;
        while (p != std::string::npos) {
            size_t end = path.find('>', p + 1);
            last = path.substr(p + 1, end == std::string::npos ? end : end - p - 1), p = end;
            if (last[0] == '%') {
                int n = std::atoi(last.c_str() + 1);
                id = ImHashData(&n, sizeof n, id);
            } else id = ImHashStr(last.c_str(), 0, id);
        }
        auto it = controls.find({ImGui::GetCurrentContext(), id});
        return it == controls.end() ? nullptr : &it->second;
    }
    ImVec2 reveal(const std::string& path) {
        controls.clear();
        turns(4);
        Seen* s = lookup(path);
        REQUIRE_MESSAGE(s, "there is no " << path);
        if (ImRect in = s->window->InnerRect; s->box.GetCenter().y < in.Min.y || s->box.GetCenter().y > in.Max.y) {
            ImGui::SetScrollY(s->window, s->window->Scroll.y + s->box.GetCenter().y - in.GetCenter().y);
            turns(4);
            s = lookup(path);
        }
        return s->box.GetCenter();
    }
    bool exists(const std::string& path) {
        controls.clear();
        turns(4);
        return lookup(path) != nullptr;
    }
    void click(const std::string& path) { clickAt(reveal(path + ">b")); }
    void choose(const std::string& combo, const std::string& option) {
        click(combo);
        clickAt(reveal("popup>" + option + ">##o"));
    }
    // Along a slider: 0 is the left end.
    void slide(const std::string& path, float to) {
        reveal(path + ">##s");
        ImRect b = lookup(path + ">##s")->box;
        clickAt({std::clamp(b.Min.x + b.GetWidth() * to, b.Min.x + 1, b.Max.x - 2), b.GetCenter().y});
    }
    void tab(const char* name) { click(std::string("top_>") + name); }

    // ---- keyboard ----
    void hotkey(SDL_Keycode k, SDL_Keymod mod = SDL_KMOD_NONE) {
        for (bool down : {true, false}) {
            SDL_Event e{};
            e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            e.key.windowID = SDL_GetWindowID(window()), e.key.key = k, e.key.mod = down ? mod : SDL_Keymod(SDL_KMOD_NONE), e.key.down = down;
            post(e), turns(3);
        }
    }
    void type(const std::string& path, const char* text) {
        clickAt(reveal(path + ">##i"));
        hotkey(SDLK_A, SDL_KMOD_CTRL);
        if (!*text) return hotkey(SDLK_DELETE);
        SDL_Event e{};
        e.type = SDL_EVENT_TEXT_INPUT, e.text.windowID = SDL_GetWindowID(window()), e.text.text = text;
        post(e), turns(4);
    }
    // A key of the computer, as the reader in src/input reports it.
    void key(int code, bool down) { app.input.push({.type = InputEvent::Key, .code = code, .down = down}), turns(3); }
    void combo(std::initializer_list<int> codes) {
        for (int c : codes) key(c, true);
        for (int c : codes) key(c, false);
    }

    // ---- the keyboard in the preview, with the numbers of ImGui's own item "canvas" ----
    ImVec2 onBoard(double x, double y) {
        reveal("top_>canvas");
        ImRect b = lookup("top_>canvas")->box;
        float margin = ui::em(0.8f), k = (b.GetWidth() - 2 * margin) / float(app.doc.layout.width);
        return {b.Min.x + margin + float(x) * k, b.Min.y + margin + float(y) * k};
    }
    Element& first() { return app.doc.layout.elements.front(); }
    ImVec2 middle(const Element& e) { return onBoard(e.bounds().x + e.bounds().w / 2.0, e.bounds().y + e.bounds().h / 2.0); }
    // The pixels of a window, once the desktop has given it its size.
    Pixels look(Surface& s) {
        SDL_SyncWindow(s.window), turns(2);
        SDL_Event e{};
        e.type = SDL_EVENT_WINDOW_EXPOSED, e.window.windowID = SDL_GetWindowID(s.window);
        post(e), turns(1);
        drawing = true, app.paint(s), drawing = false; // once more: after showing it, the picture may be gone
        return pixels(s);
    }
    std::string saved() { return readFile(dir.path / "settings.json"); }
};

int count(const Pixels& p, Color c, int off = 3) {
    int n = 0;
    for (size_t i = 0; i + 3 < p.rgba.size(); i += 4)
        n += p.rgba[i + 3] == 255 && std::abs(p.rgba[i] - c.r) <= off && std::abs(p.rgba[i + 1] - c.g) <= off && std::abs(p.rgba[i + 2] - c.b) <= off;
    return n;
}
// Wayland doesn't let a program choose where its windows are.
bool ownPlaces() { return std::strcmp(SDL_GetCurrentVideoDriver(), "wayland") != 0; }
const char* const kQuiet = R"({"FirstRun":false,"Animations":false})";

} // namespace

TEST_CASE("the first start: keyboards are there, the panel opens, settings are kept") {
    TempDir d;
    {
        App app(options(d.path));
        app.options.panel = false;
        app.start();
        CHECK(app.panel); // the first time by itself
        CHECK(app.board);
        CHECK(app.library.entries().size() == 63);
        CHECK(app.doc.keyboard == "us_qwerty");
        app.closePanel();
        app.settings.scale = 150;
        app.finish();
    }
    App again(options(d.path));
    again.options.panel = false;
    again.start();
    CHECK_FALSE(again.panel);
    CHECK(again.settings.scale == 150);
    int w = 0;
    SDL_GetWindowSize(again.board->window, &w, nullptr);
    CHECK(w == again.doc.layout.width * 150 / 100);
}

TEST_CASE("damaged settings: the program starts, and they are kept") {
    TempDir d;
    writeFile(d.path / "settings.json", "{\"Scale\": 15");
    App app(options(d.path));
    CHECK(app.settings.scale == 100);
    CHECK(app.doc.keyboard == "us_qwerty");
    CHECK(readFile(d.path / "settings-damaged.json") == "{\"Scale\": 15");
}

TEST_CASE("layouts: search, folders, open, new") {
    Person p(kQuiet);
    p.tab("Layouts");
    CHECK(p.exists("page_>###Keyboards>Normal>us_qwerty>tile"));
    p.type("page_>###Keyboards>search", "SOFLE");
    CHECK_FALSE(p.exists("page_>###Keyboards>Normal>us_qwerty>tile"));
    p.clickAt(p.reveal("page_>###Keyboards>khyretos>sofle-left>tile"));
    CHECK(p.app.doc.keyboard == "sofle-left");
    CHECK(p.app.settings.keyboard == "sofle-left");
    int w = 0;
    SDL_GetWindowSize(p.app.board->window, &w, nullptr);
    CHECK(w == p.app.doc.layout.width);
    p.type("page_>###Keyboards>search", "zzzz");
    CHECK_FALSE(p.exists("page_>###Keyboards>khyretos>sofle-left>tile"));
    p.type("page_>###Keyboards>search", "");
    p.choose("page_>###Keyboards>category", "khyretos");
    CHECK(p.app.categoryFilter == "khyretos");
    CHECK_FALSE(p.exists("page_>###Keyboards>Normal>us_qwerty>tile"));
    p.choose("page_>###Keyboards>category", "All folders");
    CHECK(p.exists("page_>###Keyboards>Normal>us_qwerty>tile"));

    p.click("page_>###Keyboards>new");
    p.type("popup>name", "us_qwerty"), p.type("popup>folder", "Normal");
    p.click("popup>yes");
    CHECK(p.app.message == "That name is already used in this folder.");
    p.click("page_>###Keyboards>new");
    p.type("popup>name", "Mine: 1"), p.type("popup>folder", "Test");
    p.click("popup>yes");
    CHECK(p.app.doc.keyboard == "Mine_ 1");
    CHECK(p.app.view == App::View::Edit);
    CHECK(fs::exists(p.app.library.layoutFile("Test", "Mine_ 1")));
}

TEST_CASE("look: every colour can be changed and saved as an own style") {
    Person p(kQuiet);
    p.tab("Look");
    Style before = p.app.doc.style;
    // A colour: open the picker and click in the middle of it.
    p.click("page_>Keys>Key");
    p.clickAt(p.reveal("popup>##p>sv"));
    CHECK(p.app.doc.style.loose.background != before.loose.background);
    CHECK(p.app.doc.styleChanged);
    p.hotkey(SDLK_ESCAPE);
    p.click("page_>Keys>Line around the key");
    CHECK(p.app.doc.style.loose.showOutline != before.loose.showOutline);
    if (!p.app.doc.style.loose.showOutline) p.click("page_>Keys>Line around the key");
    p.slide("page_>Keys>Thickness", 1);
    CHECK(p.app.doc.style.loose.outlineWidth == 20);
    p.click("page_>Keys>state>Pressed");
    CHECK(p.app.pressedLook);
    p.click("page_>Letters###letters>bold");
    CHECK((p.app.doc.style.pressed.font.style & 1) != (before.pressed.font.style & 1));
    p.click("page_>Letters###letters>italic");
    CHECK((p.app.doc.style.pressed.font.style & 2) != (before.pressed.font.style & 2));
    p.slide("page_>Letters###letters>Size", 1);
    CHECK(p.app.doc.style.pressed.font.size == 96);
    CHECK(p.app.doc.style.loose.font.size == before.loose.font.size);

    p.click("page_>Style>saveas");
    p.type("popup>name", "bright");
    p.click("popup>yes");
    CHECK(p.app.doc.styleName == "bright");
    CHECK_FALSE(p.app.doc.styleChanged);
    CHECK(parseStyle(readFile(p.app.library.styleFile("Normal", "us_qwerty", "bright", false))).pressed.font.size == 96);
    // For every keyboard.
    p.click("page_>Style>saveas");
    p.type("popup>name", "everywhere");
    p.click("popup>Offer it for every keyboard");
    p.click("popup>yes");
    CHECK(p.app.doc.globalStyle);
    auto& all = p.app.library.globalStyles();
    CHECK(std::find(all.begin(), all.end(), "everywhere") != all.end());
    p.choose("page_>Style>style", "bright");
    CHECK(p.app.doc.styleName == "bright");
    CHECK_FALSE(p.app.doc.globalStyle);
    p.choose("page_>Style>style", "everywhere (for every keyboard)###geverywhere");
    CHECK(p.app.doc.globalStyle);
    p.choose("page_>Style>style", "Default");
    CHECK(p.app.doc.styleName.empty());
}

TEST_CASE("look: one key can differ from the rest") {
    Person p(kQuiet);
    p.tab("Look");
    p.click("page_>Keys>which>Picked key");
    CHECK(p.app.message == "Click a key in the preview first.");
    int id = p.first().id;
    p.clickAt(p.middle(p.first()));
    CHECK(p.app.selected == id);
    CHECK(p.app.onlySelected);
    p.slide("page_>Letters###letters>Size", 1);
    CHECK(p.app.doc.style.look(id, false).font.size == 96);
    CHECK(p.app.doc.style.loose.font.size != 96);
    p.click("page_>Letters###letters>reset");
    CHECK_FALSE(p.app.doc.style.keys.contains(id));
    CHECK(p.app.doc.style.look(id, false).font.size != 96);
    p.click("page_>Keys>which>All keys");
    CHECK_FALSE(p.app.onlySelected);
}

TEST_CASE("look: fonts, pictures and what is behind the keys") {
    Person p(kQuiet);
    writeFile(p.app.library.root() / "Normal" / "images" / "red.svg", R"(<svg xmlns="http://www.w3.org/2000/svg" width="10" height="10"><rect width="10" height="10" fill="#f00"/></svg>)");
    p.tab("Look");
    p.choose("page_>Keys>picture", "red.svg");
    CHECK(p.app.doc.style.loose.image == "red.svg");
    p.turns(4);
    CHECK(count(p.look(*p.app.board), {255, 0, 0}) > 5000);
    p.choose("page_>Keys>picture", "No picture");
    CHECK(p.app.doc.style.loose.image.empty());
    if (!fontFamilies().empty()) {
        std::string name = fontFamilies().back();
        p.click("page_>Letters###letters>font");
        p.type("popup>find", name.c_str());
        p.clickAt(p.reveal("popup>" + name + ">##o"));
        CHECK(p.app.doc.style.loose.font.family == name);
    }
    p.click("page_>Style>background>See-through");
    CHECK(p.app.settings.background == Settings::Transparent);
    p.turns(4);
    CHECK(p.look(*p.app.board).rgba[3] == 0);
    p.click("page_>Style>background>Own");
    p.click("page_>Style>Own colour");
    p.clickAt(p.reveal("popup>##p>sv"));
    Color own = p.app.settings.ownColor;
    CHECK(own != Color{0, 255, 0});
    p.hotkey(SDLK_ESCAPE), p.turns(4);
    CHECK(count(p.look(*p.app.board), own) > 500);
    p.click("page_>Style>background>Style");
    Color back = p.app.doc.style.background;
    p.click("page_>Style>Background");
    p.clickAt(p.reveal("popup>##p>sv"));
    CHECK(p.app.doc.style.background != back);
    p.hotkey(SDLK_ESCAPE);
    p.choose("page_>Style>backpicture", "red.svg");
    CHECK(p.app.doc.style.backgroundImage == "red.svg");
    p.click("page_>Style>save");
    CHECK_FALSE(p.app.doc.styleChanged);
}

TEST_CASE("edit: draw a keyboard from nothing") {
    Person p(kQuiet);
    p.app.doc.layout.elements.clear();
    p.app.touched(true, false);
    p.tab("Edit");
    auto& l = p.app.doc.layout;
    p.click("page_>tools>Key");
    REQUIRE(l.elements.size() == 1);
    CHECK(p.app.selected == p.first().id);
    p.key('Q', true), p.key('Q', false); // it asks for its key at once
    CHECK(p.first().codes == std::vector<int>{'Q'});
    CHECK(p.first().text == "Q");
    p.click("page_>Picked key###picked>record");
    CHECK(p.app.record == App::Record::Element);
    p.key(0xA2, true), p.key('W', true), p.key('W', false), p.key(0xA2, false);
    CHECK(p.first().codes == std::vector<int>{0xA2, 'W'});
    p.type("page_>Picked key###picked>text", "go"), p.type("page_>Picked key###picked>shift", "GO");
    p.hotkey(SDLK_RETURN);
    CHECK(p.first().text == "go");
    CHECK(p.first().shiftText == "GO");
    p.click("page_>Picked key###picked>Follows Caps Lock");
    CHECK(p.first().changeOnCaps);

    p.click("page_>tools>Mouse button");
    p.choose("page_>Picked key###picked>code", "Middle button");
    CHECK(l.elements.back().codes == std::vector<int>{2});
    CHECK(l.elements.back().bounds().x == 40); // next to the first one
    p.click("page_>tools>Wheel");
    p.choose("page_>Picked key###picked>code", "Wheel down");
    CHECK(l.elements.back().codes == std::vector<int>{1});
    p.click("page_>tools>Mouse movement");
    CHECK(l.elements.back().kind == Kind::MouseSpeed);
    CHECK(p.app.input.wantMotion);
    p.slide("page_>Place and size>Radius", 0);
    CHECK(l.elements.back().radius == 5);
    REQUIRE(l.elements.size() == 4);

    int id = p.app.selected;
    p.click("page_>tools>back");
    CHECK(l.elements.front().id == id);
    p.click("page_>tools>front");
    CHECK(l.elements.back().id == id);
    p.click("page_>tools>copy");
    CHECK(l.elements.size() == 5);
    p.click("page_>tools>remove");
    CHECK(l.elements.size() == 4);
    p.click("page_>tools>undo");
    CHECK(l.elements.size() == 5);
    p.click("page_>tools>redo");
    CHECK(l.elements.size() == 4);
    p.click("page_>Keyboard>fit");
    CHECK(l.width < 200);
    CHECK(l.elements.front().bounds().x == 5);

    p.click("page_>Keyboard>saveas");
    p.type("popup>name", "small"), p.type("popup>folder", "Test");
    p.click("popup>yes");
    CHECK(p.app.doc.keyboard == "small");
    CHECK(parseLayout(readFile(p.app.library.layoutFile("Test", "small"))).elements.size() == 4);
}

TEST_CASE("edit: the mouse moves, resizes and reshapes a key") {
    Person p(kQuiet);
    p.tab("Edit");
    Rect r = p.first().bounds();
    p.clickAt(p.middle(p.first()));
    CHECK(p.app.selected == p.first().id);
    p.dragTo(p.middle(p.first()), p.onBoard(r.x + r.w / 2.0 + 40, r.y + r.h / 2.0 + 20));
    Rect m = p.first().bounds();
    CHECK(std::abs(m.x - r.x - 40) <= 3);
    CHECK(std::abs(m.y - r.y - 20) <= 3);
    CHECK(m.x % 5 == 0);
    CHECK(m.w == r.w);
    p.hotkey(SDLK_Z, SDL_KMOD_CTRL); // the whole drag is one step
    CHECK(p.first().bounds().x == r.x);
    p.hotkey(SDLK_Y, SDL_KMOD_CTRL);
    CHECK(p.first().bounds().x == m.x);
    p.hotkey(SDLK_Z, SDL_KMOD_CTRL);
    // The bottom right corner, and then the left side.
    p.dragTo(p.onBoard(r.x + r.w, r.y + r.h), p.onBoard(r.x + r.w + 30, r.y + r.h + 10));
    CHECK(std::abs(p.first().bounds().w - r.w - 30) <= 5);
    CHECK(std::abs(p.first().bounds().h - r.h - 10) <= 5);
    m = p.first().bounds();
    p.dragTo(p.onBoard(m.x, m.y + m.h / 2.0), p.onBoard(m.x + 10, m.y + m.h / 2.0));
    CHECK(p.first().bounds().x > m.x);
    CHECK(p.first().bounds().x + p.first().bounds().w == m.x + m.w);

    p.click("page_>Place and size>Move the corners");
    m = p.first().bounds();
    size_t corners = p.first().outline.size();
    ImVec2 top = p.onBoard(m.x + m.w * 0.3, m.y);
    p.move(top), p.press(true), p.press(false), p.press(true), p.press(false), p.turns(3), p.rest();
    CHECK(p.first().outline.size() == corners + 1);
    p.dragTo(p.onBoard(p.first().outline[0].x, p.first().outline[0].y), p.onBoard(p.first().outline[0].x + 10, p.first().outline[0].y + 10));
    CHECK(p.first().bounds().w <= m.w);
    Point c = p.first().outline[1];
    p.clickAt(p.onBoard(c.x, c.y), SDL_BUTTON_RIGHT);
    CHECK(p.first().outline.size() == corners);
    p.click("page_>Place and size>Move the corners");
    p.first().textPos = {1, 1};
    p.click("page_>Place and size>center");
    CHECK(p.first().bounds().contains(p.first().textPos));
    // Numbers can be typed.
    int x = p.first().bounds().x;
    p.reveal("page_>Place and size>x>##n");
    p.at = p.reveal("page_>Place and size>x>##n");
    p.move(p.at), p.press(true), p.press(false), p.press(true), p.press(false), p.turns(3);
    p.hotkey(SDLK_A, SDL_KMOD_CTRL);
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_INPUT, e.text.windowID = SDL_GetWindowID(p.window()), e.text.text = "123";
    post(e), p.turns(3);
    p.hotkey(SDLK_RETURN);
    CHECK(p.first().bounds().x == 123);
    CHECK(x != 123);
    // The arrow keys, a copy and Delete.
    p.clickAt(p.middle(p.first()));
    size_t n = p.app.doc.layout.elements.size();
    p.hotkey(SDLK_D, SDL_KMOD_CTRL);
    CHECK(p.app.doc.layout.elements.size() == n + 1);
    p.hotkey(SDLK_DELETE);
    CHECK(p.app.doc.layout.elements.size() == n);
    p.hotkey(SDLK_S, SDL_KMOD_CTRL);
    CHECK(p.app.message == "Saved.");
    CHECK_FALSE(p.app.doc.changed());
}

TEST_CASE("unsaved changes: save, don't save, go back") {
    Person p(kQuiet);
    p.app.doc.layout.elements.pop_back();
    size_t left = p.app.doc.layout.elements.size();
    p.app.touched(true, false);
    p.tab("Layouts");
    p.type("page_>###Keyboards>search", "sofle");
    p.clickAt(p.reveal("page_>###Keyboards>khyretos>sofle-left>tile"));
    CHECK(p.app.doc.keyboard == "us_qwerty");
    p.click("popup>stay");
    CHECK_FALSE(p.app.pending);
    CHECK(p.app.doc.changed());
    p.clickAt(p.reveal("page_>###Keyboards>khyretos>sofle-left>tile"));
    p.click("popup>save");
    CHECK(p.app.doc.keyboard == "sofle-left");
    CHECK(parseLayout(readFile(p.app.library.layoutFile("Normal", "us_qwerty"))).elements.size() == left);
    p.app.doc.layout.elements.clear(), p.app.touched(true, false);
    p.click("panel>quit");
    CHECK(p.app.running());
    p.click("popup>drop");
    CHECK_FALSE(p.app.running());
    CHECK(parseLayout(readFile(p.app.library.layoutFile("khyretos", "sofle-left"))).elements.size() > 0);
}

TEST_CASE("settings: every switch does what it says") {
    Person p(kQuiet);
    p.tab("Settings");
    Settings& s = p.app.settings;
    std::string w = "page_>Keyboard window>", k = "page_>Keys and mouse>", o = "page_>This panel>";
    int width = 0, was = p.app.doc.layout.width;
    p.slide(w + "Size", 0);
    CHECK(s.scale == 25);
    CHECK(p.until([&] { return SDL_GetWindowSize(p.app.board->window, &width, nullptr) && std::abs(width - was / 4) <= 1; }));
    CHECK_FALSE(s.frame); // only when somebody wants it
    p.click(w + "Title bar");
    CHECK(s.frame);
    CHECK((SDL_GetWindowFlags(p.app.board->window) & SDL_WINDOW_BORDERLESS) == 0);
    p.click(w + "Title bar");
    CHECK((SDL_GetWindowFlags(p.app.board->window) & SDL_WINDOW_BORDERLESS) != 0);
    p.click(w + "Stay on top");
    CHECK_FALSE(s.onTop);
    p.click(w + "Clicks go through");
    CHECK(s.clickThrough);
    p.type(w + "title", "Kim's keys");
    CHECK(std::string(SDL_GetWindowTitle(p.app.board->window)) == "Kim's keys");

    p.slide(k + "Keep keys lit", 1);
    CHECK(p.app.state.options.pressHold == 1000);
    p.slide(k + "Keep the wheel lit", 1);
    CHECK(p.app.state.options.scrollHold == 1000);
    p.slide(k + "Mouse sensitivity", 1);
    CHECK(s.mouseSensitivity == 500);
    p.click(k + "caps>Capitals");
    CHECK(p.app.state.options.caps == Caps::Upper);
    p.click(k + "Shift changes letters");
    CHECK(p.app.state.options.shiftForLetters);
    p.click(k + "Shift changes symbols");
    CHECK_FALSE(p.app.state.options.shiftForSymbols);
    p.click(k + "Count the clicks of the wheel");
    CHECK(s.scrollCount);

    p.click(o + "Movement");
    CHECK(ui::animations);
    p.click(o + "Movement");
    CHECK_FALSE(ui::animations);
    p.choose(o + "theme", "Light");
    CHECK(s.theme == "light");
    p.turns(4);
    CHECK(count(p.look(*p.app.panel), {255, 255, 255}) > 100000);
    p.choose(o + "theme", "My colours");
    p.click(o + "Background");
    p.clickAt(p.reveal("popup>##p>sv"));
    p.hotkey(SDLK_ESCAPE);
    CHECK(ui::theme().bg.x == doctest::Approx(s.themeBackground.r / 255.f));
    CHECK(s.themeBackground != Settings{}.themeBackground);

    p.click(o + "hotkey");
    p.combo({0xA2, 0x7A}); // Ctrl + F11
    CHECK(s.panelKeys == std::vector<int>{0xA2, 0x7A});
    CHECK(p.app.panel); // recording it doesn't use it
    p.combo({0xA2, 0x7A});
    CHECK_FALSE(p.app.panel);
    p.combo({0xA2, 0x7A});
    CHECK(p.app.panel);
    p.wait(900); // saved by itself
    CHECK(Settings::parse(p.saved()).panelKeys == s.panelKeys);
    CHECK(Settings::parse(p.saved()).scale == 25);
}

TEST_CASE("key prompts: which keys, how many, where, in which colours") {
    Person p(R"({"FirstRun":false,"Animations":false,"PromptKey":"#0a14c8","PromptPlate":0,"PromptSeconds":1})");
    p.click("panel>prompts");
    REQUIRE(p.app.promptWindow);
    // Not in front of the key prompts: what the panel covers isn't drawn.
    SDL_SetWindowPosition(p.app.panel->window, -4000, 0), p.turns(3);
    p.combo({'A'});
    CHECK(p.app.prompts.list().empty()); // typing stays private
    p.combo({0xA2, 'S'});
    REQUIRE(p.app.prompts.list().size() == 1);
    p.wait(250);
    Pixels shown = p.look(*p.app.promptWindow);
    CHECK(count(shown, {10, 20, 200}) > 1000);
    CHECK(shown.rgba[3] == 0); // see-through around it
    p.combo({0xA2, 'S'}), p.combo({0xA2, 'S'});
    CHECK(p.app.prompts.list().back().repeat == 3);
    CHECK(p.until([&] { return p.app.prompts.list().empty(); }));
    p.turns(3);
    CHECK(count(p.look(*p.app.promptWindow), {10, 20, 200}) == 0);

    p.tab("Settings");
    Settings& s = p.app.settings;
    p.click("page_>Key prompts>Also plain letters");
    p.combo({'A'});
    CHECK(p.app.prompts.list().size() == 1);
    p.slide("page_>How many, how long>Shown together", 0);
    CHECK(s.promptLines == 1);
    p.combo({'B'}), p.combo({'C'});
    CHECK(p.app.prompts.list().size() == 1);
    p.slide("page_>How many, how long>Stay for", 1);
    CHECK(p.app.prompts.showMs == 15000);
    p.slide("page_>How many, how long>Shown together", 1);
    p.click("page_>Key prompts>row>In a row");
    CHECK(s.promptRow);
    for (int c = 'A'; c < 'T'; ++c) p.combo({c}); // more than fit in a row
    p.wait(200);
    CHECK(count(p.look(*p.app.promptWindow), {10, 20, 200}) > 1000);
    p.click("page_>Key prompts>row>Below each other");
    p.combo({0xA2, 0xA0, 0xA4, 0x5B, 0x91}); // so long that it gets smaller letters
    p.app.input.push({.type = InputEvent::Button, .code = 1, .down = true}), p.turns(2);
    p.app.input.push({.type = InputEvent::Button, .code = 1, .down = false}), p.turns(2);
    CHECK(p.app.prompts.list().back().keys.back() == "Right click");
    p.slide("page_>How many, how long>Text size", 1);
    CHECK(s.promptSize == 120);
    p.wait(200);
    p.slide("page_>How many, how long>Text size", 0);

    // The nine places: left to right, top to bottom.
    int x[9], y[9], wasX = 0, wasY = 0;
    SDL_GetWindowPosition(p.app.promptWindow->window, &wasX, &wasY);
    for (int i = 0; i < 9; ++i) {
        p.clickAt(p.reveal("page_>Where on the screen>%" + std::to_string(i) + ">place"));
        CHECK(s.promptPlace == i);
        auto moved = [&] { return SDL_GetWindowPosition(p.app.promptWindow->window, &x[i], &y[i]) && (x[i] != wasX || y[i] != wasY); };
        if (ownPlaces()) CHECK(p.until(moved));
        wasX = x[i], wasY = y[i];
    }
    if (ownPlaces()) {
        CHECK((x[0] < x[1] && x[1] < x[2] && y[0] < y[3] && y[3] < y[6]));
        CHECK((x[3] == x[0] && y[8] == y[6]));
    }
    // Somewhere else: take hold of it and drag.
    p.click("page_>Where on the screen>drag");
    CHECK(p.app.placingPrompts);
    p.wait(100);
    SDL_Event e{};
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN, e.button.windowID = SDL_GetWindowID(p.app.promptWindow->window), e.button.x = e.button.y = 10;
    post(e), p.turns(1);
    mouse = {210, 310};
    e = {}, e.type = SDL_EVENT_MOUSE_MOTION, e.motion.windowID = SDL_GetWindowID(p.app.promptWindow->window);
    post(e), p.turns(1);
    if (ownPlaces()) CHECK(s.promptPlace == 9);
    e = {}, e.type = SDL_EVENT_MOUSE_BUTTON_UP, e.button.windowID = SDL_GetWindowID(p.app.promptWindow->window);
    post(e), p.turns(1);
    if (ownPlaces()) {
        CHECK(s.promptX == 200);
        CHECK(s.promptY == 300);
    }
    p.click("page_>Where on the screen>drag");
    CHECK_FALSE(p.app.placingPrompts);
    if (ownPlaces()) CHECK(s.promptPlace == 9);
    p.click("page_>Key prompts>Show shortcuts on the screen");
    CHECK_FALSE(p.app.promptWindow);
}

TEST_CASE("the keyboard window lights up what is pressed") {
    Person p(R"({"FirstRun":false,"LoadedStyle":"","ScrollCount":true})");
    App& a = p.app;
    a.doc.style.loose.background = {1, 2, 3}, a.doc.style.pressed.background = {200, 10, 90};
    a.redraw(), p.turns(2);
    CHECK(count(p.look(*a.board), {200, 10, 90}) == 0);
    p.key('A', true);
    int one = count(p.look(*a.board), {200, 10, 90});
    CHECK(one > 300);
    p.key('S', true);
    CHECK(count(p.look(*a.board), {200, 10, 90}) > one * 3 / 2);
    p.wait(100); // the preview glows along
    a.input.push({.type = InputEvent::ReleaseAll}), p.turns(3);
    CHECK(count(p.look(*a.board), {200, 10, 90}) == 0);

    // Mouse: buttons, the wheel with its number, and both pointers.
    Layout l;
    l.width = 300, l.height = 100;
    Element b, w, m;
    b.id = 1, b.kind = Kind::MouseButton, b.codes = {0}, b.outline = {{0, 0}, {50, 0}, {50, 50}, {0, 50}};
    w.id = 2, w.kind = Kind::Scroll, w.codes = {0}, w.outline = {{60, 0}, {110, 0}, {110, 50}, {85, 20}, {60, 50}}; // not convex
    m.id = 3, m.kind = Kind::MouseSpeed, m.center = {200, 50}, m.radius = 45;
    l.elements = {b, w, m};
    a.doc.layout = l;
    a.doc.style.mouse.outer = {9, 90, 9}, a.doc.style.mouse.inner = {250, 200, 0};
    a.touched(true, true), a.applyWindow(), p.turns(6);
    CHECK(count(p.look(*a.board), {9, 90, 9}) > 4000); // the disc
    a.input.push({.type = InputEvent::Button, .code = 0, .down = true}), p.turns(2);
    CHECK(count(p.look(*a.board), {200, 10, 90}) > 2000);
    a.input.push({.type = InputEvent::Scroll, .code = 0, .steps = 3}), p.turns(2);
    CHECK(a.state.scrollCount(0) == 3);
    for (int pointer : {0, 1}) {
        a.settings.mousePointer = pointer, a.redraw();
        for (int i = 0; i < 6; ++i) a.input.motion(60, 0), p.wait(20);
        Pixels q = p.look(*a.board);
        CHECK(count(q, {250, 200, 0}, 12) > 30);
    }
    CHECK(p.until([&] { return a.state.speedX() == 0; }));
}

TEST_CASE("the keyboard window can be dragged, and closes the program") {
    Person p(kQuiet);
    App& a = p.app;
    auto send = [&](Uint32 type, int button, float x = 0, float y = 0) {
        SDL_Event e{};
        e.type = type, e.button.windowID = SDL_GetWindowID(a.board->window), e.button.button = Uint8(button), e.button.x = x, e.button.y = y;
        post(e), p.turns(1);
    };
        std::string driver = SDL_GetCurrentVideoDriver();
    if (driver == "x11") {
        send(SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_BUTTON_LEFT, 5, 5);
        mouse = {1605, 205};
        SDL_Event e{};
        e.type = SDL_EVENT_MOUSE_MOTION, e.motion.windowID = SDL_GetWindowID(a.board->window);
        post(e), p.turns(1);
        send(SDL_EVENT_MOUSE_BUTTON_UP, SDL_BUTTON_LEFT);
        CHECK(p.until([&] { return a.settings.x == 1600 && a.settings.y == 200; }));
    }
    SDL_Event e{};
    e.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED, e.window.windowID = SDL_GetWindowID(a.panel->window);
    post(e), p.turns(1);
    CHECK_FALSE(a.panel);
    CHECK(a.running());
    e = {}, e.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED, e.window.windowID = SDL_GetWindowID(a.board->window);
    post(e), p.turns(1);
    CHECK_FALSE(a.running());
}

TEST_CASE("the right button on the keyboard gives a menu") {
    Person p(kQuiet);
    App& a = p.app;
    auto pageOf = [&](const char* item) {
        a.closePanel(), p.turns(2);
        p.pick(item);
        REQUIRE(a.panel);
        return a.view;
    };
    for (bool top : {false, true}) { // in front of the keyboard, so as high as it is
        a.settings.onTop = top, a.applyWindow(), p.openMenu();
        CHECK(bool(SDL_GetWindowFlags(a.menu->window) & SDL_WINDOW_ALWAYS_ON_TOP) == top);
        a.menu.reset();
    }
    pageOf("Control panel");
    CHECK(pageOf("Load a keyboard") == App::View::Layouts);
    CHECK(pageOf("Colours and letters") == App::View::Look);
    CHECK(pageOf("Settings") == App::View::Settings);
    CHECK(pageOf("Edit this keyboard") == App::View::Edit);

    // It goes away without doing anything: Escape, a click next to it, and one in another program.
    p.openMenu();
    SDL_Event e{};
    e.type = SDL_EVENT_KEY_DOWN, e.key.windowID = SDL_GetWindowID(a.menu->window), e.key.key = SDLK_ESCAPE, e.key.down = true;
    post(e), p.turns(1);
    CHECK_FALSE(a.menu);
    p.openMenu();
    p.mouseOn(a.board->window, SDL_EVENT_MOUSE_BUTTON_DOWN, {3, 3}, SDL_BUTTON_MIDDLE);
    CHECK_FALSE(a.menu);
    p.openMenu(), p.wait(300);
    CHECK(a.menu);
    a.input.push({.type = InputEvent::Button, .code = 0, .down = true}), p.wait(150);
    CHECK_FALSE(a.menu);
    p.openMenu(), p.key(0x1B, true), p.key(0x1B, false); // Escape on a desktop that keeps the keyboard for another window
    CHECK_FALSE(a.menu);

    // Saving: only the keyboard, only the style, and both under another name.
    std::string layout = readFile(a.library.layoutFile("Normal", "us_qwerty")), style = readFile(a.library.styleFile("Normal", "us_qwerty", "dark", false));
    p.pick("Save keyboard", false), p.pick("Save style", false); // nothing to save: they do nothing
    CHECK(readFile(a.library.layoutFile("Normal", "us_qwerty")) == layout);
    p.first().text = "one", a.doc.style.background = {1, 2, 3}, a.touched(true, true), p.turns(2);
    p.pick("Save keyboard");
    CHECK_FALSE(a.doc.layoutChanged);
    CHECK(a.doc.styleChanged);
    CHECK(readFile(a.library.layoutFile("Normal", "us_qwerty")).find("\"one\"") != std::string::npos);
    CHECK(readFile(a.library.styleFile("Normal", "us_qwerty", "dark", false)) == style);
    p.pick("Save style");
    CHECK_FALSE(a.doc.changed());
    CHECK(readFile(a.library.styleFile("Normal", "us_qwerty", "dark", false)) != style);
    a.closePanel(), p.pick("Save keyboard as"), p.turns(4);
    p.type("popup>name", "mine"), p.click("popup>yes");
    CHECK(a.library.find("My keyboards", "mine"));
    a.closePanel(), p.pick("Save style as"), p.turns(4);
    p.type("popup>name", "my look"), p.click("popup>yes");
    CHECK(a.doc.styleName == "my look");

    p.pick("Quit");
    CHECK_FALSE(a.running());
}

TEST_CASE("the keyboard can be hidden, and always comes back") {
    Person p(kQuiet);
    App& a = p.app;
    auto hidden = [&] { return bool(SDL_GetWindowFlags(a.board->window) & SDL_WINDOW_HIDDEN); };
    CHECK_FALSE(Door::knock(p.dir.path)); // it isn't hidden: a second start is a second keyboard
    int x = 0, y = 0;
    a.settings.x = 300, a.settings.y = 200, a.settings.hasPosition = true;
    SDL_SetWindowPosition(a.board->window, 300, 200), SDL_SyncWindow(a.board->window), p.turns(3);

    a.closePanel();
    p.pick("Hide keyboard");
    CHECK(hidden());
    CHECK_FALSE(a.boardShown());
    CHECK(a.running());
    p.key(65, true), p.key(65, false); // goes on without a window

    // Start it again.
    CHECK_FALSE(Door::knock(p.dir.path / "other"));
    CHECK(Door::knock(p.dir.path));
    CHECK(p.until([&] { return !hidden(); }));
    CHECK(a.boardShown());
    CHECK_FALSE(Door::knock(p.dir.path));
    if (ownPlaces()) {
        SDL_SyncWindow(a.board->window), p.turns(3);
        SDL_GetWindowPosition(a.board->window, &x, &y);
        CHECK(x == 300); CHECK(y == 200);
    }
    CHECK(bool(SDL_GetWindowFlags(a.board->window) & SDL_WINDOW_ALWAYS_ON_TOP));
    CHECK(p.look(*a.board).w == a.doc.layout.width);

    // The panel, which the keys can always open.
    p.combo({0xA2, 0xA4, 'K'});
    REQUIRE(a.panel);
    p.click("panel>shown");
    CHECK(hidden());
    CHECK(a.message.rfind("The keyboard is hidden", 0) == 0);
    p.click("panel>shown");
    CHECK_FALSE(hidden());

    // A new start shows it, also when it was hidden at the end.
    a.showBoard(false), p.turns(2);
    a.finish();
    App again(options(p.dir.path));
    again.start();
    CHECK(again.boardShown());
    CHECK_FALSE(bool(SDL_GetWindowFlags(again.board->window) & SDL_WINDOW_HIDDEN));
}

TEST_CASE("Ctrl + Q stops the program, from both windows") {
    for (bool panel : {true, false}) {
        Person p(kQuiet);
        SDL_Event e{};
        e.type = SDL_EVENT_KEY_DOWN, e.key.windowID = SDL_GetWindowID(panel ? p.window() : p.app.board->window), e.key.key = SDLK_Q, e.key.mod = SDL_KMOD_LCTRL, e.key.down = true;
        post(e), p.turns(4);
        CHECK_FALSE(p.app.running());
    }
}

TEST_CASE("edit: numbers for keys and corners, one step up or down, and the menu of a key") {
    Person p(kQuiet);
    App& a = p.app;
    p.tab("Edit");
    auto& all = a.doc.layout.elements;
    int id = all[3].id;
    p.clickAt(p.middle(all[3]));
    REQUIRE(a.selected == id);
    auto at = [&] { return std::find_if(all.begin(), all.end(), [&](auto& e) { return e.id == id; }) - all.begin(); };
    p.click("page_>tools>higher"); CHECK(at() == 4);
    p.click("page_>tools>lower"), p.click("page_>tools>lower"); CHECK(at() == 2);
    p.click("page_>tools>back"), p.click("page_>tools>lower"); CHECK(at() == 0);
    p.click("page_>tools>front"), p.click("page_>tools>higher"); CHECK(at() == long(all.size()) - 1);

    p.type("page_>###picked>numbers", "162, 75");
    CHECK(all.back().codes == std::vector<int>{162, 75});
    p.type("page_>###picked>numbers", "99999 x 7");
    CHECK(all.back().codes == std::vector<int>{10000, 7});
    p.type("page_>###picked>numbers", "");
    CHECK(all.back().codes.empty());

    p.click("page_>Place and size>Move the corners");
    auto corners = all.back().outline;
    REQUIRE(corners.size() == 4);
    p.click("page_>Place and size>%1>up");
    CHECK(all.back().outline[0] == corners[1]); CHECK(all.back().outline[1] == corners[0]);
    p.click("page_>Place and size>%0>down");
    CHECK(all.back().outline == corners);
    p.click("page_>Place and size>add");
    REQUIRE(all.back().outline.size() == 5);
    CHECK(all.back().outline[4].x == (corners[3].x + corners[0].x) / 2);
    ImVec2 field = p.reveal("page_>Place and size>%4>x>##n"); // typed after a double click
    p.move(field), p.press(true), p.press(false), p.press(true), p.press(false), p.turns(3);
    p.hotkey(SDLK_A, SDL_KMOD_CTRL);
    SDL_Event e{};
    e.type = SDL_EVENT_TEXT_INPUT, e.text.windowID = SDL_GetWindowID(p.window()), e.text.text = "123";
    post(e), p.turns(4), p.hotkey(SDLK_RETURN), p.rest();
    CHECK(all.back().outline[4].x == 123);
    p.click("page_>Place and size>%4>remove");
    CHECK(all.back().outline == corners);
    p.click("page_>Place and size>%0>remove");
    REQUIRE(all.back().outline.size() == 3);
    p.click("page_>Place and size>%0>remove"); // three are needed
    CHECK(all.back().outline.size() == 3);
    p.click("page_>Place and size>Move the corners");

    // The right button on a key.
    Element other = all[5];
    p.clickAt(p.middle(other), SDL_BUTTON_RIGHT);
    CHECK(a.selected == other.id);
    auto choose = [&](const char* o) {
        id = other.id;
        if (!p.exists(std::string("popup>") + o + ">##o")) p.clickAt(p.middle(other), SDL_BUTTON_RIGHT);
        p.clickAt(p.reveal(std::string("popup>") + o + ">##o"));
    };
    choose("One step to the front"); CHECK(at() == 6);
    choose("One step to the back"); CHECK(at() == 5);
    choose("To the front"); CHECK(at() == long(all.size()) - 1);
    choose("To the back"); CHECK(at() == 0);
    size_t n = all.size();
    choose("Make a copy"); CHECK(all.size() == n + 1);
    choose("Remove"); CHECK(all.size() == n);
    other = all[7];
    choose("Its own look");
    CHECK(a.view == App::View::Look);
    CHECK(a.onlySelected);
}

TEST_CASE("look: a picture by its name, and the ring of the mouse") {
    Person p(kQuiet);
    p.app.load("BurningFish", "steelseries6gv2mousemove", "", false), p.turns(3);
    REQUIRE(p.app.doc.layout.uses(kk::Kind::MouseSpeed));
    p.tab("Look");
    p.click("page_>Keys>picture");
    p.type("popup>file", "mine.png");
    CHECK(p.app.doc.style.loose.image == "mine.png");
    p.hotkey(SDLK_ESCAPE), p.hotkey(SDLK_ESCAPE);
    CHECK_FALSE(p.exists("page_>###letters>Thickness of the ring>##s")); // the dot has no ring
    p.click("page_>###letters>pointer>Arrow");
    p.slide("page_>###letters>Thickness of the ring", 1);
    CHECK(p.app.doc.style.mouse.outlineWidth == 10);
}

TEST_CASE("a copy of a keyboard or style can go anywhere on the disk") {
    Person p(kQuiet);
    TempDir d;
    p.app.saveCopy(d.path / "there", false);
    CHECK(dump(parseLayout(readFile(d.path / "there.json"))) == dump(p.app.doc.layout));
    p.app.saveCopy(d.path / "there.style", true);
    CHECK(dump(parseStyle(readFile(d.path / "there.style"))) == dump(p.app.doc.style));
    CHECK(p.app.message == "Saved as there.style.");
    p.app.saveCopy(d.path / "there.style" / "no", true); // not a folder
    CHECK(p.app.message.rfind("Saved", 0) != 0);
    CHECK(p.app.doc.keyboard == "us_qwerty"); // goes on with its own
#ifdef __linux__
    // Without a portal and without zenity there is no window to choose a file in.
    SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "none");
    for (bool style : {false, true}) {
        p.app.message.clear(), p.app.askFile(style);
        CHECK(p.until([&] { return p.app.message.rfind("Not saved: the window to choose a file can't open.", 0) == 0; }));
    }
    p.app.askFolder();
    CHECK(p.until([&] { return p.app.message.rfind("Nothing added: the window to choose a folder can't open.", 0) == 0; }));
    SDL_ResetHint(SDL_HINT_FILE_DIALOG_DRIVER);
#endif
}

TEST_CASE("the panel opens by itself when the keys can't be read") {
    TempDir d;
    writeFile(d.path / "settings.json", kQuiet);
    App app(options(d.path));
    app.options.panel = false, app.options.debug = true;
    app.clock = [] { return now; };
    app.start();
    app.input.stop();
    CHECK_FALSE(app.panel);
    app.input.setStatus(InputStatus::Limited, "Some."), app.step();
    CHECK_FALSE(app.panel);
    app.input.setStatus(InputStatus::Blocked, "Not allowed."), app.step();
    CHECK(app.panel);
    app.closePanel();
    app.input.setStatus(InputStatus::Blocked, "Not allowed."), app.step(); // told once
    CHECK_FALSE(app.panel);
}

TEST_CASE("a folder dropped on the panel is added") {
    Person p(kQuiet);
    TempDir other;
    writeFile(other.path / "Desk" / "tiny" / "keyboard.json", dump(p.app.doc.layout));
    static std::string path;
    path = utf8(other.path / "Desk");
    SDL_Event e{};
    e.type = SDL_EVENT_DROP_FILE, e.drop.windowID = SDL_GetWindowID(p.window()), e.drop.data = path.c_str();
    post(e), p.turns(2);
    CHECK(p.app.message == "1 keyboard added.");
    CHECK(p.app.library.find("Desk", "tiny"));
    path = utf8(other.path / "nothing");
    post(e), p.turns(2);
    CHECK(p.app.message.rfind("No keyboards found", 0) == 0);
}

TEST_CASE("when the keys can't be read, the panel says so") {
    Person p(kQuiet);
    p.app.input.stop();
    p.app.input.setStatus(InputStatus::Blocked, "Not allowed yet.");
    p.turns(3);
#ifdef __linux__
    p.click("page_>KK NohBoard can't see your keys yet>copy");
    CHECK(p.app.message.rfind("Copied", 0) == 0);
    if (ownPlaces()) { // Wayland wants a real key press before it gives the clipboard
        char* c = SDL_GetClipboardText();
        CHECK(std::string(c) == "sudo usermod -aG input $USER");
        SDL_free(c);
    }
#endif
    p.app.input.setStatus(InputStatus::NoDevices, "No keyboard.");
    CHECK_FALSE(p.exists("page_>KK NohBoard can't see your keys yet>copy>b"));
    p.app.input.setStatus(InputStatus::Working, "");
    p.turns(3);
}

TEST_CASE("saving that goes wrong is told and loses nothing") {
    Person p(kQuiet);
    App& a = p.app;
    CHECK_FALSE(a.saveLayoutAs("", "x"));
    CHECK_FALSE(a.saveStyleAs("", false));
    CHECK_FALSE(a.saveLayoutAs("khyretos", "sofle-left"));
    CHECK(a.message == "That name is already used in this folder.");
    writeFile(a.library.root() / "file", "not a folder");
    a.doc.layoutChanged = a.doc.styleChanged = true;
    a.doc.category = "file";
    CHECK_FALSE(a.save());
    CHECK_FALSE(a.saveStyle());
    CHECK(a.doc.changed());
    CHECK_FALSE(a.load("Normal", "gone", "", false));
    CHECK_FALSE(a.message.empty());
    a.doc.category = "Normal";
    // Pictures go along to another folder.
    writeFile(a.library.root() / "Normal" / "images" / "p.png", "x");
    a.doc.style.keys[1].loose = a.doc.style.loose, a.doc.style.keys[1].loose->image = "p.png";
    a.doc.style.keys[1].pressed = a.doc.style.loose;
    CHECK(a.saveLayoutAs("Other", "copy"));
    CHECK(fs::exists(a.library.root() / "Other" / "images" / "p.png"));
    // Another picture there has the same name.
    writeFile(a.library.root() / "Third" / "images" / "p.png", "y");
    CHECK(a.saveLayoutAs("Third", "copy"));
    CHECK(a.doc.style.keys[1].loose->image == "p 2.png");
    CHECK(readFile(a.library.root() / "Third" / "images" / "p.png") == "y");
    CHECK(readFile(a.library.root() / "Third" / "images" / "p 2.png") == "x");
    CHECK(parseStyle(readFile(a.library.styleFile("Third", "copy", a.doc.styleName, false))).keys[1].loose->image == "p 2.png");
    a.doc.styleName.clear();
    CHECK(a.saveStyle());
    CHECK(a.doc.styleName == "my style");

    a.doc.keyboard.clear(), a.doc.layoutChanged = true; // nothing could be opened
    CHECK_FALSE(a.save());
    CHECK_FALSE(a.saveStyle());
}

TEST_CASE("saving never writes over another style or keyboard") {
    Person p(kQuiet);
    App& a = p.app;
    auto style = [&](const std::string& n, bool global = false) { return a.library.styleFile("Normal", "us_qwerty", n, global); };
    auto recolour = [&](Color c) { a.doc.style.background = c, a.touched(false, true), p.turns(3); };
    std::string mine = dump(Style::standard());
    for (auto& f : {style("my style"), style("us_qwerty"), style("shared", true)}) writeFile(f, mine);
    a.library.scan();
    a.open("Normal", "us_qwerty", "", false);

    // Moving a key and taking it back changes nothing, so there is nothing to save.
    Layout before = a.doc.layout;
    p.first().move(5, 0), a.touched(true, false), p.turns(3);
    CHECK(a.doc.layoutChanged);
    a.undo(), p.turns(3);
    CHECK_FALSE(a.doc.changed());
    a.redo(), p.turns(3);
    CHECK(a.doc.layoutChanged);
    CHECK_FALSE(a.doc.styleChanged);
    CHECK(a.save());
    CHECK(a.doc.styleName.empty());
    a.undo(), p.turns(3); // now the file has the moved key
    CHECK(a.doc.layoutChanged);
    CHECK(a.save());
    CHECK(dump(parseLayout(readFile(a.library.layoutFile("Normal", "us_qwerty")))) == dump(before));

    // A mouse speed that comes back moves again.
    CHECK_FALSE(a.input.wantMotion);
    Element ring;
    ring.id = 9000, ring.kind = Kind::MouseSpeed, ring.center = {50, 50}, ring.radius = 20;
    a.doc.layout.elements.push_back(ring), a.touched(true, false), p.turns(3);
    CHECK(a.input.wantMotion);
    a.doc.layout.elements.pop_back(), a.touched(true, false), p.turns(3);
    CHECK_FALSE(a.input.wantMotion);
    a.undo();
    CHECK(a.input.wantMotion);
    a.redo();
    CHECK_FALSE(a.input.wantMotion);
    CHECK_FALSE(a.doc.changed());

    // The built-in style can't be changed: the colours get a file with a name that is free.
    recolour({1, 2, 3});
    CHECK(a.save());
    CHECK(readFile(style("my style")) == mine);
    CHECK(a.doc.styleName == "my style 2");
    CHECK(parseStyle(readFile(style("my style 2"))).background == Color{1, 2, 3});
    recolour({4, 5, 6});
    CHECK(a.save()); // its own file, so no third one
    CHECK(a.doc.styleName == "my style 2");
    CHECK(parseStyle(readFile(style("my style 2"))).background == Color{4, 5, 6});

    // A name chosen in the panel.
    recolour({7, 8, 9});
    p.tab("Look");
    p.click("page_>Style>saveas");
    p.type("popup>name", "my style");
    p.click("popup>yes");
    CHECK(a.message == "That name is already used by another style.");
    CHECK(readFile(style("my style")) == mine);
    CHECK_FALSE(a.saveStyleAs("shared", true));
    CHECK(readFile(style("shared", true)) == mine);
    CHECK(a.doc.styleName == "my style 2");
    CHECK_FALSE(a.doc.globalStyle);
    CHECK(a.doc.styleChanged);
    CHECK(a.saveStyleAs("my style 2", false)); // its own name is fine

    // The keyboard under its own name, with colours that have no name yet.
    a.open("Normal", "us_qwerty", "", false);
    recolour({7, 8, 9});
    CHECK(a.saveLayoutAs("Normal", "us_qwerty"));
    CHECK(readFile(style("us_qwerty")) == mine);
    CHECK(parseStyle(readFile(style(a.doc.styleName))).background == Color{7, 8, 9});

    // A folder that was put there while the program was open.
    fs::path other = a.library.layoutFile("Later", "added");
    writeFile(other, "{}");
    CHECK_FALSE(a.saveLayoutAs("Later", "added"));
    CHECK(readFile(other) == "{}");
    p.tab("Layouts");
    p.click("page_>###Keyboards>new");
    p.type("popup>name", "added"), p.type("popup>folder", "Later");
    p.click("popup>yes");
    CHECK(a.message == "That name is already used in this folder.");
    CHECK(readFile(other) == "{}");
    // Only styles there, no keyboard: those stay as well.
    writeFile(a.library.styleFile("Later", "bare", a.doc.styleName, false), mine);
    CHECK_FALSE(a.saveLayoutAs("Later", "bare"));
    CHECK(readFile(a.library.styleFile("Later", "bare", a.doc.styleName, false)) == mine);

    // When saving fails, the next Save still goes to the keyboard that is open.
    writeFile(a.library.root() / "file", "not a folder");
    CHECK_FALSE(a.saveLayoutAs("file", "x"));
    CHECK(a.doc.category == "Normal");
    CHECK(a.doc.keyboard == "us_qwerty");
}

TEST_CASE("all themes and pages can be drawn, and the text is readable") {
    Person p(R"({"FirstRun":false,"Prompts":true})");
    for (auto& t : ui::themes()) {
        p.app.settings.theme = t.id, p.app.applyTheme();
        auto light = [](ImVec4 c) {
            auto f = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
            return 0.2126f * f(c.x) + 0.7152f * f(c.y) + 0.0722f * f(c.z);
        };
        for (ImVec4 back : {ui::theme().bg, ui::theme().card, ui::theme().field}) {
            float a = light(ui::theme().text), b = light(back);
            CHECK((std::max(a, b) + 0.05f) / (std::min(a, b) + 0.05f) > 7);
        }
        for (auto v : {App::View::Layouts, App::View::Look, App::View::Edit, App::View::Settings}) {
            p.app.view = v, p.app.selected = p.first().id;
            p.turns(6);
            Color c{Uint8(std::lround(ui::theme().text.x * 255)), Uint8(std::lround(ui::theme().text.y * 255)), Uint8(std::lround(ui::theme().text.z * 255))};
            CHECK(count(p.look(*p.app.panel), c) > 1000);
        }
    }
    p.app.settings.theme = "kompas-dark", p.app.applyTheme();
    p.click("panel>theme");
    p.clickAt(p.reveal("popup>Dark>##o"));
    CHECK(p.app.settings.theme == "dark");
}

TEST_CASE("pictures of any kind and size") {
    unsigned char bmp[] = {'B', 'M', 70, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, 0, 1, 0, 24, 0, 0, 0, 0, 0, 16, 0, 0, 0,
                           0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 255, 0, 0, 255, 0, 0, 0, 0, 255, 0, 0, 255, 0, 0};
    std::string red(reinterpret_cast<char*>(bmp), sizeof bmp);
    for (int size : {1, 2, 9}) {
        Pixels p = loadPixels(red, false, size, size);
        REQUIRE(p.w == size);
        CHECK(count(p, {255, 0, 0}) == size * size);
    }
    CHECK(loadPixels("nothing", false, 4, 4).rgba.empty());
    CHECK(loadPixels("<svg/>", true, 4, 4).rgba.empty());
    Pixels v = loadPixels(R"(<svg width="20" height="10"><rect width="20" height="10" fill="#00f"/></svg>)", true, 40, 40);
    CHECK(count(v, {0, 0, 255}) == 40 * 20); // keeps its proportions
    CHECK(v.rgba[3] == 0);
}

TEST_CASE("pictures in sizes that aren't used any more don't stay in memory") {
    Person p(kQuiet);
    TempDir d;
    fs::path file = d.path / "a.svg";
    writeFile(file, R"(<svg width="20" height="10"><rect width="20" height="10" fill="#00f"/></svg>)");
    Images i(p.app.board->renderer);
    const size_t one = 100 * 100 * 4, max = 4 * one;
    for (int n = 0; n < 50; ++n) { // a window that gets larger
        i.trim(max);
        CHECK(i.get(file, 100, 100 + n / 10));
        CHECK(i.get(file, 100, 200)); // another key with the same picture
        CHECK(i.bytes() < max + 2 * one);
    }
    SDL_Texture* kept = i.get(file, 100, 200);
    i.trim(max), i.trim(max);
    CHECK(i.get(file, 100, 200) == kept);
    // What is on the screen stays, however much it is.
    i.trim(1), i.get(file, 100, 100), i.get(file, 100, 200);
    i.trim(1);
    CHECK(i.bytes() == 3 * one);
    i.trim(1);
    CHECK(i.bytes() == 0);
}

#ifdef _WIN32
#include <windows.h>

// Windows keeps keys that a program sends from programs that run as administrator, such as Task Manager.
bool administratorInFront() {
    DWORD id = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &id);
    HANDLE p = id ? OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, id) : nullptr;
    bool refused = id && !p && GetLastError() == ERROR_ACCESS_DENIED;
    if (p) CloseHandle(p);
    return refused;
}

TEST_CASE("keys that Windows sends arrive") {
    Person p(kQuiet);
    REQUIRE(p.until([&] { return p.app.input.status().level == InputStatus::Working; }));
    auto send = [&](bool down) {
        INPUT i{};
        i.type = INPUT_KEYBOARD, i.ki.wVk = VK_F13, i.ki.wScan = 0x64, i.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
        SendInput(1, &i, sizeof i);
    };
    if (administratorInFront()) {
        // Still a success: nothing in this program can change it, and the check on the pull request is required.
        std::fprintf(stderr, "NOT TESTED: whether real keys arrive. A program that runs as administrator is in front, and Windows holds back keys then. Close it and run this again.\n");
    } else {
        send(true);
        CHECK(p.until([&] { return p.app.state.held(VK_F13); }));
        send(false);
        CHECK(p.until([&] { return !p.app.state.held(VK_F13); }));
    }
    p.app.settings.clickThrough = true, p.app.applyWindow();
    auto h = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(p.app.board->window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    CHECK((GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0);
    p.app.settings.clickThrough = false, p.app.applyWindow();
    CHECK((GetWindowLongPtrW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT) == 0);
    if (fs::exists("C:/Windows/Fonts/arial.ttf")) CHECK_FALSE(fontFamilies().empty());
}
#endif

#ifdef __linux__
// Not from the headers of X11: those have names that are ours too.
extern "C" int XGetClassHint(void* display, unsigned long window, char** nameAndClass);
extern "C" int XFree(void*);
extern "C" int XQueryTree(void* display, unsigned long window, unsigned long* root, unsigned long* parent, unsigned long** children, unsigned* count);
#endif

#ifdef _WIN32
HWND hwnd(Surface& s) {
    return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(s.window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}

TEST_CASE("Windows: every right-click on the keyboard opens the menu, wherever the mouse was before") {
    Person p(kQuiet);
    App& a = p.app;
    HWND w = hwnd(*a.board);
    POINT screen{20, 12};
    ClientToScreen(w, &screen);
    LPARAM inside = MAKELPARAM(20, 12), outside = MAKELPARAM(screen.x, screen.y);
    auto click = [&](UINT down, LPARAM at, UINT up, LPARAM to) {
        int x = 0, y = 0;
        a.menu.reset(), p.turns(2);
        rightClicks = true;
        PostMessageW(w, down, down == WM_RBUTTONDOWN ? MK_RBUTTON : HTCAPTION, at), PostMessageW(w, up, up == WM_RBUTTONUP ? 0 : HTCAPTION, to);
        bool open = p.until([&] { return a.menu != nullptr; });
        rightClicks = false;
        REQUIRE(open);
        SDL_GetWindowPosition(a.menu->window, &x, &y);
        p.turns(5);
        CHECK(a.menu); // still there
        return std::pair(x, y);
    };
    // Windows sees a title bar or the inside of a window, and that can change during the click.
    auto place = click(WM_RBUTTONDOWN, inside, WM_RBUTTONUP, inside);
    CHECK(click(WM_NCRBUTTONDOWN, outside, WM_NCRBUTTONUP, outside) == place);
    CHECK(click(WM_RBUTTONDOWN, inside, WM_NCRBUTTONUP, outside) == place);
    a.menu.reset(), a.showBoard(false), p.turns(3), a.showBoard(true), p.wait(200);
    CHECK(click(WM_RBUTTONDOWN, inside, WM_NCRBUTTONUP, outside) == place);
}
#endif

// As the desktop itself has them.
bool inFront(Surface& a, Surface& b) {
    auto pa = SDL_GetWindowProperties(a.window), pb = SDL_GetWindowProperties(b.window);
#ifdef _WIN32
    auto handle = [](SDL_PropertiesID p) { return static_cast<HWND>(SDL_GetPointerProperty(p, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)); };
    HWND w = handle(pa);
    while (w && w != handle(pb)) w = GetWindow(w, GW_HWNDNEXT); // from the front to the back
    return w != nullptr;
#elif defined(__linux__)
    void* x = SDL_GetPointerProperty(pa, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    unsigned long wa = (unsigned long)SDL_GetNumberProperty(pa, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0), wb = (unsigned long)SDL_GetNumberProperty(pb, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    unsigned long root = 0, parent = 0, *all = nullptr;
    unsigned n = 0, ia = 0, ib = 0;
    XQueryTree(x, wa, &root, &parent, &all, &n), XFree(all), all = nullptr;
    XQueryTree(x, root, &root, &parent, &all, &n); // from the back to the front
    for (unsigned i = 0; i < n; ++i) ia = all[i] == wa ? i : ia, ib = all[i] == wb ? i : ib;
    XFree(all);
    return ia > ib;
#else
    return true;
#endif
}

bool high(Surface& s) {
#ifdef _WIN32
    HWND w = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(s.window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    return (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
#else
    return (SDL_GetWindowFlags(s.window) & SDL_WINDOW_ALWAYS_ON_TOP) != 0;
#endif
}

TEST_CASE("the panel is in front of the keyboard, and the menu in front of both") {
    if (!ownPlaces()) return; // only the desktop decides there
    Person p(kQuiet);
    App& a = p.app;
    auto good = [&] { return inFront(*a.panel, *a.board); };
    for (bool top : {true, false, true}) {
        a.settings.onTop = top, a.applyWindow();
        CHECK(p.until(good));
        CHECK(high(*a.panel) == top);
        CHECK(high(*a.board) == top);
        // The keyboard comes to the front when it is clicked, but not for long.
        SDL_RaiseWindow(a.board->window);
        p.mouseOn(a.board->window, SDL_EVENT_MOUSE_BUTTON_DOWN, {3, 3}, SDL_BUTTON_LEFT);
        p.mouseOn(a.board->window, SDL_EVENT_MOUSE_BUTTON_UP, {3, 3}, SDL_BUTTON_LEFT);
        CHECK(p.until(good));
        // Hidden and shown, larger, with a title bar.
        a.showBoard(false), p.turns(3), a.showBoard(true), p.wait(200);
        CHECK(p.until(good));
        CHECK(high(*a.panel) == top);
        a.settings.scale = top ? 150 : 100, a.settings.frame = !a.settings.frame, a.applyWindow();
        CHECK(p.until(good));
#ifdef _WIN32
        // Windows itself can put the keyboard in front of the panel when both are on top. Wine only does it while
        // the panel doesn't belong to the keyboard.
        if (top) {
            belongsTo(a.panel->window, nullptr);
            SetWindowPos(hwnd(*a.panel), hwnd(*a.board), 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            belongsTo(a.panel->window, a.board->window);
            CHECK_FALSE(good());
            p.mouseOn(a.board->window, SDL_EVENT_MOUSE_BUTTON_DOWN, {3, 3}, SDL_BUTTON_LEFT);
            CHECK(p.until(good));
        }
#endif
        // The menu is in front as long as it is open.
        p.openMenu();
        REQUIRE(a.menu);
        CHECK(high(*a.menu) == top);
        CHECK(inFront(*a.menu, *a.board));
        CHECK(inFront(*a.menu, *a.panel));
        p.wait(300);
        REQUIRE(a.menu);
        CHECK(inFront(*a.menu, *a.panel));
        a.menu.reset();
        CHECK(p.until(good));
        // Closed and opened again, and asked for once more while it is open.
        a.closePanel(), p.turns(2), a.openPanel(), p.turns(2);
        CHECK(p.until(good));
        SDL_RaiseWindow(a.board->window), a.openPanel();
        CHECK(p.until(good));
        CHECK(high(*a.panel) == top);
    }
}

#ifdef __linux__
TEST_CASE("windows of other programs that the panel opens come in front of it") {
    if (!ownPlaces()) return;
    Person p(kQuiet);
    App& a = p.app;
    SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "none"); // the answer is there at once: no window
    a.askFile(false);
    CHECK_FALSE(high(*a.panel));
    CHECK_FALSE(high(*a.board));
    p.turns(3);
    CHECK(high(*a.panel)); // as before
    CHECK(high(*a.board));
    a.askFolder();
    CHECK_FALSE(high(*a.panel));
    p.turns(3);
    CHECK(high(*a.panel));
    SDL_ResetHint(SDL_HINT_FILE_DIALOG_DRIVER);

    a.openLink(""); // nothing to open
    CHECK_FALSE(high(*a.panel));
    CHECK(high(*a.board)); // that one stays where the user wants it
    p.turns(3);
    p.mouseOn(a.panel->window, SDL_EVENT_MOUSE_BUTTON_DOWN, {2, 2}, SDL_BUTTON_LEFT);
    p.mouseOn(a.panel->window, SDL_EVENT_MOUSE_BUTTON_UP, {2, 2}, SDL_BUTTON_LEFT);
    CHECK(high(*a.panel));
}
#endif

TEST_CASE("key prompts don't cover the panel") {
    if (!ownPlaces()) return;
    Person p(R"({"FirstRun":false,"Animations":false,"PromptKey":"#0a14c8","PromptPlate":0,"PromptSeconds":15,"Prompts":true})");
    App& a = p.app;
    REQUIRE(a.promptWindow);
    auto seen = [&] { return count(p.look(*a.promptWindow), {10, 20, 200}); };
    int x = 0, y = 0, w = 0, h = 0;
    SDL_GetWindowPosition(a.promptWindow->window, &x, &y), SDL_GetWindowSize(a.promptWindow->window, &w, &h);
    auto panelAt = [&](int px, int py) { SDL_SetWindowPosition(a.panel->window, px, py), SDL_SyncWindow(a.panel->window), p.turns(3); };
    p.combo({0xA2, 0xA0, 'S'}), p.wait(200);
    panelAt(x, y - 1000);
    CHECK(a.promptsBehind() > 0.9f);
    CHECK(seen() == 0);
    panelAt(x + w / 2, y - 1000); // half of it
    CHECK(a.promptsBehind() == doctest::Approx(0.5).epsilon(0.1));
    int half = seen();
    panelAt(0, y - 1510);
    CHECK(a.promptsBehind() == 0);
    int all = seen();
    CHECK(all > 1000);
    CHECK(half > all / 5);
    CHECK(half < all * 4 / 5);
    panelAt(x, y - 1000);
    a.placingPrompts = true, a.applyPrompts(), p.turns(3); // they must be in front to drag them
    CHECK(seen() > 1000);
    a.placingPrompts = false, a.applyPrompts(), p.turns(3);
    CHECK(seen() == 0);
    a.closePanel(), p.turns(3);
    CHECK(seen() > 1000);
}

#ifdef __linux__
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

TEST_CASE("settings and keyboards of the first version are taken over") {
    TempDir d;
    std::string before = std::getenv("XDG_DATA_HOME") ? std::getenv("XDG_DATA_HOME") : "";
    setenv("XDG_DATA_HOME", d.path.c_str(), 1);
    fs::path old = d.path / "NohBoard" / "NohBoard Qt";
    writeFile(old / "NohBoard.json", R"({"MouseSensitivity":80,"LoadedCategory":"Mine","LoadedKeyboard":"own","LoadedStyle":"","WindowTitle":"NohBoard Qt","X":30,"Y":40})");
    writeFile(old / "keyboards" / "Mine" / "own" / "keyboard.json", readFile(fs::path(KK_SOURCE) / "keyboards/Normal/us_qwerty/keyboard.json"));
    App a(App::Options{});
    CHECK(a.settings.mouseSensitivity == 80);
    CHECK(a.settings.windowTitle == "KK NohBoard");
    CHECK(a.settings.hasPosition);
    CHECK(a.doc.keyboard == "own");
    CHECK(fs::exists(d.path / "kk-nohboard/keyboards/Mine/own/keyboard.json"));
    CHECK(fs::exists(old / "keyboards/Mine/own/keyboard.json")); // the old ones stay
    before.empty() ? unsetenv("XDG_DATA_HOME") : setenv("XDG_DATA_HOME", before.c_str(), 1);
}

TEST_CASE("buttons that open a folder, a page or a dialog") {
    // Programs of the desktop, played by two small scripts.
    TempDir d;
    fs::create_directories(d.path / "Desk/tiny");
    fs::copy_file(fs::path(KK_SOURCE) / "keyboards/Normal/us_qwerty/keyboard.json", d.path / "Desk/tiny/keyboard.json");
    auto script = [&](const char* name, const std::string& text) {
        std::ofstream(d.path / name) << "#!/bin/sh\n" << text << "\n";
        fs::permissions(d.path / name, fs::perms::owner_all);
    };
    script("xdg-open", "echo \"$1\" >> " + (d.path / "opened").string());
    script("zenity", "[ \"$1\" = --version ] && echo 4.0.0 && exit; echo " + (d.path / "Desk").string());
    std::string path = std::getenv("PATH");
    setenv("PATH", (d.path.string() + ":" + path).c_str(), 1);
    SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "zenity");
    Person p(kQuiet);
    auto opened = [&] { return fs::exists(d.path / "opened") ? readFile(d.path / "opened") : ""; };
    p.tab("Settings");
    p.click("page_>Your files>folder");
    CHECK(p.until([&] { return opened().find("file://" + utf8(p.app.library.root())) == 0; }));
    p.click("page_>Made by many>original"), p.click("page_>Made by many>credits");
    CHECK(p.until([&] { return opened().find("ThoNohT/NohBoard") != std::string::npos && opened().find("#credits") != std::string::npos; }));
    p.click("page_>Your files>import");
    CHECK(p.until([&] { return p.app.library.find("Desk", "tiny") != nullptr; }));
    setenv("PATH", path.c_str(), 1);
}

TEST_CASE("Hyprland: a key pressed before the prompts have their place isn't lost" * doctest::skip(!std::getenv("DISPLAY"))) {
    TempDir d;
    fs::create_directories(d.path / "hypr/fake");
    std::string before = std::getenv("XDG_RUNTIME_DIR") ? std::getenv("XDG_RUNTIME_DIR") : "";
    std::atomic<int> asked{0}, menuPinned{0}, panelPinned{0}, panelRaised{0};
    int fds[2], i = 0;
    for (auto name : {".socket.sock", ".socket2.sock"}) {
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::strcpy(a.sun_path, (d.path / "hypr/fake" / name).c_str());
        fds[i] = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        REQUIRE(bind(fds[i], reinterpret_cast<sockaddr*>(&a), sizeof a) == 0);
        listen(fds[i++], 4);
    }
    std::thread desk([&] {
        for (int c; (c = accept(fds[0], nullptr, nullptr)) >= 0; close(c)) {
            char buf[8192];
            ssize_t n = recv(c, buf, sizeof buf, 0);
            auto has = [&](const char* what) { return std::string(buf, size_t(std::max<ssize_t>(n, 0))).find(what) != std::string::npos; };
            if (n > 0) ++asked, menuPinned += has("class:^kk-nohboard-menu$\", action = \"on\"");
            panelPinned += has("class:^kk-nohboard$\", action = \"on\""), panelRaised += has("mode = \"top\", window = \"class:^kk-nohboard$\"");
            send(c, "ok", 2, MSG_NOSIGNAL);
        }
    });
    setenv("XDG_RUNTIME_DIR", d.path.c_str(), 1), setenv("HYPRLAND_INSTANCE_SIGNATURE", "fake", 1);
    {
        Person p(R"({"FirstRun":false,"Prompts":true,"PromptKey":"#0a14c8","Animations":false})");
        CHECK(p.app.desktop == App::Desktop::Hyprland);
        CHECK(asked > 0);
        p.app.applyPrompts();
        p.combo({0xA2, 'S'});
        p.wait(400);
        CHECK(count(p.look(*p.app.promptWindow), {10, 20, 200}) > 1000);
        // The menu must be as high as the keyboard, and has its own class so that Hyprland can tell them apart.
        auto className = [](SDL_Window* w) {
            auto props = SDL_GetWindowProperties(w);
            char* h[2] = {};
            if (!XGetClassHint(SDL_GetPointerProperty(props, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr), (unsigned long)SDL_GetNumberProperty(props, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0), h))
                return std::string();
            std::string s = h[1];
            XFree(h[0]), XFree(h[1]);
            return s;
        };
        for (int round = 1; round < 3; ++round) {
            p.openMenu();
            CHECK(className(p.app.menu->window) == "kk-nohboard-menu");
            CHECK(p.until([&] { return menuPinned == round; }));
            p.wait(200);
            CHECK(menuPinned == round); // once
            CHECK(p.app.menu);
            p.pick("Hide keyboard"), p.app.showBoard(true), p.turns(3); // the same when it comes back
            menuPinned = round;
        }
        CHECK(className(p.app.board->window) == "kk-nohboard-keys");
        CHECK(className(p.app.panel->window) == "kk-nohboard");
        // The panel is pinned as well, and comes to the front after the keyboard was clicked.
        p.app.closePanel(), p.turns(2);
        int pinned = panelPinned, raised = panelRaised;
        p.app.openPanel();
        CHECK(p.until([&] { return panelPinned > pinned && panelRaised > raised; }));
        p.wait(100), raised = panelRaised;
        p.mouseOn(p.app.board->window, SDL_EVENT_MOUSE_BUTTON_DOWN, {3, 3}, SDL_BUTTON_LEFT);
        p.mouseOn(p.app.board->window, SDL_EVENT_MOUSE_BUTTON_UP, {3, 3}, SDL_BUTTON_LEFT);
        CHECK(p.until([&] { return panelRaised > raised; }));
        int n = asked;
        p.app.settings.onTop = false, p.app.applyWindow();
        CHECK(p.until([&] { return asked >= n + 2; })); // the rule and the open window
        n = asked;
        int events = accept(fds[1], nullptr, nullptr);
        send(events, "configreloaded>>\n", 17, 0);
        CHECK(p.until([&] { return asked > n; }));
        close(events);
    }
    shutdown(fds[0], SHUT_RDWR), desk.join(), close(fds[0]), close(fds[1]);
    unsetenv("HYPRLAND_INSTANCE_SIGNATURE");
    before.empty() ? unsetenv("XDG_RUNTIME_DIR") : setenv("XDG_RUNTIME_DIR", before.c_str(), 1);
}
#endif

TEST_CASE("the program itself: help, version and pictures") {
    TempDir d;
    fs::path out = d.path / "out.txt";
    auto run = [&](const std::string& args) {
        std::string line = "\"" + std::string(SDL_GetBasePath()) + "kk-nohboard\" " + args + " > \"" + utf8(out) + "\" 2>&1";
#ifdef _WIN32
        line = "\"" + line + "\""; // cmd takes the outer ones away
#endif
        return std::system(line.c_str());
    };
#ifndef _WIN32 // a program with windows has no text output there
    CHECK(run("--version") == 0);
    CHECK(readFile(out) == "KK NohBoard " KK_VERSION "\n");
    CHECK(run("--nonsense") != 0);
    CHECK(readFile(out).find("--panel") != std::string::npos);
    // The first version had --debug. A hidden keyboard answers a second start.
    {
        std::atomic<int> knocks = 0;
        Door door(d.path, [&] { ++knocks; });
        CHECK(run("--debug --data \"" + utf8(d.path) + "\"") == 0);
        CHECK(readFile(out).find("shown again") != std::string::npos);
        CHECK(knocks == 1);
    }
#endif
    std::string data = "--data \"" + utf8(d.path / "data") + "\" --shot \"" + utf8(d.path / "s.png") + "\" ";
    auto shot = [&] { return loadPixels(readFile(d.path / "s.png"), false, 0, 0); };
    CHECK(run(data + "--view edit --theme light --size 1000x800") == 0);
    CHECK(shot().w == 1000);
    CHECK(count(shot(), {255, 255, 255}) > 50000);
    CHECK(run(data + "--of board --keys 65,83") == 0);
    Pixels board = shot();
    CHECK(run(data + "--of board") == 0);
    CHECK(shot().rgba != board.rgba);
    CHECK(run(data + "--of prompts --keys 162,83") == 0);
    CHECK(count(shot(), {92, 57, 142}) > 500);
}

#ifdef _WIN32
constexpr int kNoWindows = 77; // windows can't be opened there

// Runs this program on a desktop of Windows that nobody sees. Returns nothing when there can't be one.
std::optional<int> runHidden() {
    HDESK desk = CreateDesktopW(L"kk-nohboard-tests", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk) return {};
    wchar_t name[] = L"kk-nohboard-tests", exe[1024];
    GetModuleFileNameW(nullptr, exe, 1024);
    STARTUPINFOW s{};
    s.cb = sizeof s, s.lpDesktop = name, s.dwFlags = STARTF_USESTDHANDLES;
    s.hStdInput = GetStdHandle(STD_INPUT_HANDLE), s.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), s.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION p{};
    SetEnvironmentVariableW(L"KK_HIDDEN", L"1");
    std::optional<int> result;
    if (CreateProcessW(exe, nullptr, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &s, &p)) {
        DWORD code = 1;
        WaitForSingleObject(p.hProcess, INFINITE), GetExitCodeProcess(p.hProcess, &code);
        CloseHandle(p.hProcess), CloseHandle(p.hThread);
        if (code != kNoWindows) result = int(code);
    }
    SetEnvironmentVariableW(L"KK_HIDDEN", nullptr);
    CloseDesktop(desk);
    return result;
}
#endif

// On Windows everything runs out of sight, except the one test that needs the keys of the real desktop.
// With arguments, such as -d, it all happens in sight.
int main(int argc, char** argv) {
    doctest::Context tests(argc, argv);
#ifdef _WIN32
    int before = 0;
    if (std::getenv("KK_HIDDEN")) tests.addFilter("test-case-exclude", "keys that Windows sends*");
    else if (argc == 1) {
        if (auto r = runHidden()) before = *r, tests.addFilter("test-case", "keys that Windows sends*");
        else std::fprintf(stderr, "There can be no hidden desktop here; the windows are in sight.\n");
    }
#endif
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "x11,wayland", SDL_HINT_DEFAULT);
#ifdef _WIN32
    SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
#endif
    if (!SDL_Init(SDL_INIT_VIDEO)) return std::fprintf(stderr, "No desktop: %s\n", SDL_GetError()), 77;
#ifdef _WIN32
    if (std::getenv("KK_HIDDEN")) {
        SDL_Window* w = SDL_CreateWindow("test", 100, 100, SDL_WINDOW_TRANSPARENT);
        SDL_Renderer* r = w ? SDL_CreateRenderer(w, nullptr) : nullptr;
        if (!r) return SDL_Quit(), kNoWindows;
        SDL_DestroyRenderer(r), SDL_DestroyWindow(w);
    }
#endif
    SDL_SetEventFilter(onlyOurs, nullptr);
    int failed = tests.run();
    SDL_Quit();
#ifdef _WIN32
    failed |= before;
#endif
    return failed;
}
