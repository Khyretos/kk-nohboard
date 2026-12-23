#include "app.h"

#include "assets.h"
#include "platform/hyprland.h"
#include "platform/platform.h"
#include "ui.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace kk {

namespace {
fs::path startData(const App::Options& o) { return o.data.empty() ? dataDir() : o.data; }

bool onScreen(int x, int y, int w, int h) {
    int n = 0;
    SDL_DisplayID* ids = SDL_GetDisplays(&n);
    bool on = false;
    for (int i = 0; i < n; ++i) {
        SDL_Rect r;
        // Enough of the window must be visible to take hold of it.
        if (SDL_GetDisplayBounds(ids[i], &r)) on |= x + w > r.x + 40 && x < r.x + r.w - 40 && y + h > r.y + 40 && y >= r.y - 10 && y < r.y + r.h - 40;
    }
    SDL_free(ids);
    return on;
}
bool isWayland() {
    const char* d = SDL_GetCurrentVideoDriver();
    return d && !std::strcmp(d, "wayland");
}
bool isX11() {
    const char* d = SDL_GetCurrentVideoDriver();
    return d && !std::strcmp(d, "x11");
}
SDL_HitTestResult SDLCALL dragAnywhere(SDL_Window*, const SDL_Point*, void*) {
    // The right button is for the menu; as part of a title bar it would open the menu of the system.
    return SDL_GetGlobalMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK ? SDL_HITTEST_NORMAL : SDL_HITTEST_DRAGGABLE;
}
void setIcon(SDL_Window* w) {
    Bytes b = asset(Asset::Icon);
    Pixels p = loadPixels({reinterpret_cast<const char*>(b.data), b.size}, true, 128, 128);
    if (SDL_Surface* s = SDL_CreateSurfaceFrom(p.w, p.h, SDL_PIXELFORMAT_RGBA32, p.rgba.data(), p.w * 4)) {
        SDL_SetWindowIcon(w, s);
        SDL_DestroySurface(s);
    }
}
} // namespace

App::App(Options o)
    : library(startData(o) / "keyboards"), input([this] {
          post(Keys);
      }),
      options(std::move(o)) {
    wakeEvent_ = SDL_RegisterEvents(1);
    firstRun();
    if (!options.theme.empty()) settings.theme = options.theme;
    applyTheme();
    applyKeys();
    if (!load(settings.category, settings.keyboard, settings.style, settings.globalStyle) &&
        !load("Normal", "us_qwerty", "dark", false))
        for (auto& e : library.entries())
            if (load(e.category, e.name, "", false)) break;
    message.clear();
}

App::~App() {
#ifdef __linux__
    hyprland::stop();
#endif
    input.stop();
    if (tray_) SDL_DestroyTray(tray_);
}

// Fills the folder with keyboards and takes over the settings of the first version. That version
// keeps working: its files are copied, not moved.
void App::firstRun() {
    fs::path data = library.root().parent_path(), file = data / "settings.json";
    std::error_code ec;
    if (fs::exists(file, ec)) {
        std::string text = readFile(file);
        settings = Settings::parse(text);
        // Damaged, for example by a full disk: the program starts with new ones, the old ones stay to look at.
        if (!Json::parse(text, nullptr, false).is_object()) fs::copy_file(file, data / "settings-damaged.json", fs::copy_options::overwrite_existing, ec);
    } else if (options.data.empty()) {
        for (auto& old : oldDataDirs()) {
            if (!fs::exists(old / "NohBoard.json", ec) && !fs::is_directory(old / "keyboards", ec)) continue;
            if (fs::exists(old / "NohBoard.json", ec)) settings = Settings::parse(readFile(old / "NohBoard.json"));
            if (settings.windowTitle.empty() || settings.windowTitle == "NohBoard Qt" || settings.windowTitle == "NohBoard") settings.windowTitle = "KK NohBoard";
            settings.hasPosition = settings.x >= 0 && settings.y >= 0;
            library.import(old);
            break;
        }
    }
    Bytes b = asset(Asset::Keyboards);
    try {
        unpackMissing(b.data, b.size, library.root());
    } catch (const std::exception& e) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "KK NohBoard", e.what(), nullptr);
    }
    library.scan();
}

// ---- the keyboard that is open ----

bool App::load(const std::string& category, const std::string& keyboard, const std::string& style, bool global) {
    Layout l;
    try {
        l = parseLayout(readFile(library.layoutFile(category, keyboard)));
    } catch (const std::exception& e) {
        say(e.what());
        return false;
    }
    doc.category = category, doc.keyboard = keyboard, doc.layout = std::move(l), doc.layoutChanged = false;
    savedLayout_ = dump(doc.layout);
    selected = -1;
    if (!loadStyle(style, global)) loadStyle("", false);
    settings.category = category, settings.keyboard = keyboard;
    settingsChanged();
    if (board) applyWindow();
    return true;
}

bool App::loadStyle(const std::string& name, bool global) {
    Style s = Style::standard();
    if (!name.empty()) {
        try {
            s = parseStyle(readFile(library.styleFile(doc.category, doc.keyboard, name, global)));
        } catch (const std::exception& e) {
            say(e.what());
            return false;
        }
    }
    doc.style = std::move(s), doc.styleName = name, doc.globalStyle = global && !name.empty(), doc.styleChanged = false;
    savedStyle_ = dump(doc.style);
    settings.style = name, settings.globalStyle = doc.globalStyle;
    undo_.clear(), redo_.clear();
    last_ = {doc.layout, doc.style}, stepOpen_ = false;
    input.wantMotion = doc.layout.uses(kk::Kind::MouseSpeed);
    settingsChanged();
    redraw();
    return true;
}

bool App::saveLayout() {
    if (doc.keyboard.empty()) return say("No keyboard is open. Choose one on the page Layouts."), false;
    try {
        std::string text = dump(doc.layout);
        writeFile(library.layoutFile(doc.category, doc.keyboard), text);
        savedLayout_ = std::move(text), ++saves;
    } catch (const std::exception& e) {
        say(e.what());
        return false;
    }
    doc.layoutChanged = false;
    return true;
}

bool App::saveLayoutAs(const std::string& category, const std::string& name) {
    std::string cat = fileName(category), nam = fileName(name);
    if (cat.empty() || nam.empty()) return say("Give the keyboard a name and a folder."), false;
    if (library.taken(cat, nam) && (cat != doc.category || nam != doc.keyboard)) return say("That name is already used in this folder."), false;
    std::string oldCategory = doc.category, oldKeyboard = doc.keyboard;
    doc.category = cat, doc.keyboard = nam;
    if (!saveLayout()) return doc.category = oldCategory, doc.keyboard = oldKeyboard, false;
    // Pictures are kept per folder, so the ones in use go along.
    std::vector<std::string*> images{&doc.style.backgroundImage, &doc.style.loose.image, &doc.style.pressed.image};
    for (auto& [id, k] : doc.style.keys)
        for (auto* l : {&k.loose, &k.pressed})
            if (*l) images.push_back(&(*l)->image);
    for (auto* i : images) {
        fs::path from = findImage(library.root(), oldCategory, oldKeyboard, *i);
        if (cat == oldCategory || from.empty() || from.lexically_relative(library.root() / fromUtf8(oldCategory)).string().starts_with("..")) continue;
        std::string there = addPicture(from, library.root() / fromUtf8(cat) / "images");
        if (!doc.globalStyle && there != utf8(from.filename())) *i = there;
    }
    library.scan();
    settings.category = cat, settings.keyboard = nam;
    settingsChanged();
    // A style of this keyboard only goes along; colours without a name get one.
    if (doc.globalStyle) return true;
    if (!doc.styleName.empty()) return doc.styleChanged = true, saveStyleAs(doc.styleName, false);
    return !doc.styleChanged || saveStyleAs(library.freeStyle(cat, nam, nam), false);
}

bool App::saveStyle() {
    if (doc.keyboard.empty()) return say("No keyboard is open. Choose one on the page Layouts."), false;
    if (doc.styleName.empty()) return saveStyleAs(library.freeStyle(doc.category, doc.keyboard, "my style"), false);
    try {
        std::string text = dump(doc.style);
        writeFile(library.styleFile(doc.category, doc.keyboard, doc.styleName, doc.globalStyle), text);
        savedStyle_ = std::move(text), ++saves;
    } catch (const std::exception& e) {
        say(e.what());
        return false;
    }
    doc.styleChanged = false;
    return true;
}

bool App::saveStyleAs(const std::string& wanted, bool global) {
    std::string name = fileName(wanted);
    if (name.empty()) return say("Give the style a name."), false;
    std::string oldName = doc.styleName;
    bool oldGlobal = doc.globalStyle;
    if ((name != oldName || global != oldGlobal) && library.styleTaken(doc.category, doc.keyboard, name, global))
        return say("That name is already used by another style."), false;
    doc.styleName = name, doc.globalStyle = global;
    if (!saveStyle()) return doc.styleName = oldName, doc.globalStyle = oldGlobal, false;
    settings.style = name, settings.globalStyle = global;
    settingsChanged();
    library.scan();
    return true;
}

bool App::save() {
    std::string style = doc.styleName;
    bool ok = (!doc.layoutChanged || saveLayout()) && (!doc.styleChanged || saveStyle());
    if (ok) say(style == doc.styleName ? "Saved." : "Saved. Your colours are now the style \"" + doc.styleName + "\".");
    return ok;
}

void App::touched(bool layout, bool style) {
    if (!stepOpen_) {
        undo_.push_back(last_);
        if (undo_.size() > 200) undo_.erase(undo_.begin());
        redo_.clear();
        stepOpen_ = true;
    }
    if (layout && board && (last_.layout.width != doc.layout.width || last_.layout.height != doc.layout.height)) applyWindow();
    doc.layoutChanged |= layout, doc.styleChanged |= style;
    input.wantMotion = doc.layout.uses(kk::Kind::MouseSpeed);
    redraw();
}

void App::closeStep() {
    if (!stepOpen_) return;
    stepOpen_ = false;
    if (dump(doc.layout) == dump(last_.layout) && dump(doc.style) == dump(last_.style)) undo_.pop_back(); // moved and put back
    last_ = {doc.layout, doc.style};
    compare();
}

void App::compare() { doc.layoutChanged = dump(doc.layout) != savedLayout_, doc.styleChanged = dump(doc.style) != savedStyle_; }

void App::restore() {
    doc.layout = last_.layout, doc.style = last_.style;
    input.wantMotion = doc.layout.uses(kk::Kind::MouseSpeed);
    compare();
    applyWindow();
}
void App::undo() {
    closeStep();
    if (undo_.empty()) return;
    redo_.push_back(last_);
    last_ = undo_.back(), undo_.pop_back();
    restore();
}
void App::redo() {
    closeStep();
    if (redo_.empty()) return;
    undo_.push_back(last_);
    last_ = redo_.back(), redo_.pop_back();
    restore();
}

void App::open(const std::string& c, const std::string& k, const std::string& s, bool g) {
    if (doc.changed()) pending = Pending{false, c, k, s, g};
    else if (c == doc.category && k == doc.keyboard) loadStyle(s, g);
    else load(c, k, s, g);
}
void App::quit() {
    if (!doc.changed()) {
        quit_ = true;
        return;
    }
    pending = Pending{};
    pending->quit = true;
    openPanel();
}
void App::answer(bool saveFirst) {
    Pending p = *pending;
    pending.reset();
    if (saveFirst && !save()) return;
    if (p.quit) quit_ = true;
    else load(p.category, p.keyboard, p.style, p.global);
}

void App::importFrom(const fs::path& p) {
    bool incomplete = false;
    int n = library.import(p, &incomplete);
    if (incomplete) return say("Not everything could be copied. Is the disk full? Keyboards added: " + std::to_string(n) + ".");
    say(n == 0 ? "No keyboards found there. Pick a folder with a keyboard.json in it, or a whole keyboards folder."
               : n == 1 ? "1 keyboard added." : std::to_string(n) + " keyboards added.");
}

namespace {
struct Asked { // a question about a file that isn't answered yet
    std::function<void(const char*)> done, failed;
    std::function<void()> cancelled;
};
void SDLCALL answered(void* data, const char* const* files, int) { // from another thread
    std::unique_ptr<Asked> a(static_cast<Asked*>(data));
    if (!files) a->failed(SDL_GetError());
    else if (*files) a->done(*files);
    else a->cancelled();
}
} // namespace

void App::askFile(bool style) {
    if (asking_) return; // one at a time: some desktops pass a click on twice
    static const SDL_DialogFileFilter keyboards{"Keyboards", "json"}, styles{"Styles", "style"};
    std::string name = style ? (doc.styleName.empty() ? "my style" : doc.styleName) + ".style" : "keyboard.json";
    auto* asked = new Asked{[this, style](const char* f) { post(style ? CopyStyle : CopyLayout, SDL_strdup(f)); },
                            [this](const char* why) { post(NoDialog, SDL_strdup(why)); }, [this] { post(NoFile); }};
    ++asking_, stack();
    SDL_ShowSaveFileDialog(answered, asked, panel ? panel->window : nullptr, style ? &styles : &keyboards, 1, name.c_str());
}

void App::askFolder() {
    if (asking_) return;
    auto* asked = new Asked{[this](const char* f) { post(AddFolder, SDL_strdup(f)); }, [this](const char* why) { post(NoFolder, SDL_strdup(why)); }, [this] { post(NoFile); }};
    ++asking_, stack();
    SDL_ShowOpenFolderDialog(answered, asked, panel ? panel->window : nullptr, nullptr, false);
}

void App::openLink(const std::string& url) {
    away_ = true, stack();
    SDL_OpenURL(url.c_str());
}

void App::saveCopy(fs::path to, bool style) {
    if (!to.has_extension()) to += style ? ".style" : ".json";
    try {
        writeFile(to, style ? dump(doc.style) : dump(doc.layout));
        say("Saved as " + utf8(to.filename()) + ".");
    } catch (const std::exception& e) {
        say(e.what());
    }
}

void App::log(const std::string& what) const {
    if (options.debug) std::fprintf(stderr, "%8.3f  %s\n", double(clock()) / 1000, what.c_str()), std::fflush(stderr);
}

void App::post(Note n, void* data) const {
    SDL_Event e{};
    e.type = wakeEvent_, e.user.code = n, e.user.data1 = data;
    SDL_PushEvent(&e);
}

void App::say(std::string m) {
    log(m);
    message = std::move(m);
    messageUntil = double(clock()) / 1000 + 5;
    panelFrames_ = 3;
}

// ---- settings ----

void App::settingsChanged() {
    if (options.shot.empty()) saveAt_ = clock() + 800;
}

void App::applyKeys() {
    state.options = {settings.pressHold, settings.scrollHold, Caps(settings.capitalization), settings.shiftForSymbols, settings.shiftForLetters};
    prompts.typing = settings.promptTyping;
    prompts.showMs = uint64_t(settings.promptSeconds) * 1000;
    prompts.lines = size_t(settings.promptLines);
    redraw();
}

// ---- windows ----

void App::askDesktop() {
#ifdef __linux__
    if (!options.shot.empty() || !hyprland::running()) return;
    hyprland::Rules r{settings.onTop && !asking_, settings.clickThrough, settings.background == Settings::Transparent || !settings.frame, placingPrompts, asking_ > 0};
    if (asked_ == r) return;
    asked_ = r;
    desktop = hyprland::apply(r) ? Desktop::Hyprland : Desktop::OldHyprland;
#endif
}

void App::createBoard() {
    askDesktop();
    WindowClass name("kk-nohboard-keys");
    Surface::Options o;
    o.title = settings.windowTitle;
    o.flags = SDL_WINDOW_TRANSPARENT;
    if (!settings.frame) o.flags |= SDL_WINDOW_BORDERLESS;
    pinned_ = settings.onTop && !asking_;
    if (pinned_) o.flags |= SDL_WINDOW_ALWAYS_ON_TOP;
    o.w = std::max(1, doc.layout.width * settings.scale / 100), o.h = std::max(1, doc.layout.height * settings.scale / 100);
    board = std::make_unique<Surface>(o);
    setIcon(board->window);
    // On X11 the program moves the window itself: not every desktop does it when a program asks.
    if (!isX11()) SDL_SetWindowHitTest(board->window, dragAnywhere, nullptr);
    catchRightClicks(board->window);
    applyWindow();
    if (settings.hasPosition && onScreen(settings.x, settings.y, o.w, o.h)) SDL_SetWindowPosition(board->window, settings.x, settings.y);
    SDL_ShowWindow(board->window);
}

void App::applyWindow() {
    redraw();
    if (!board) return;
    SDL_Window* w = board->window;
    float k = board->scale() * float(settings.scale) / 100;
    int bw = std::max(1, int(std::lround(float(doc.layout.width) * k))), bh = std::max(1, int(std::lround(float(doc.layout.height) * k)));
    int ow = 0, oh = 0;
    SDL_GetWindowSize(w, &ow, &oh);
    bool resized = ow != bw || oh != bh, framed = bool(SDL_GetWindowFlags(w) & SDL_WINDOW_BORDERLESS) == settings.frame;
    if (resized) SDL_SetWindowSize(w, bw, bh);
    SDL_SetWindowTitle(w, settings.windowTitle.empty() ? "KK NohBoard" : settings.windowTitle.c_str());
    if (framed) SDL_SetWindowBordered(w, settings.frame);
    stack(resized || framed);
    setClickThrough(w, settings.clickThrough);
    updateTray();
}

void App::stack(bool raised) {
    askDesktop();
    bool top = settings.onTop && !asking_;
    // Not compared with the flag of the window: on Wayland SDL never changes it.
    auto set = [&](Surface* s, bool& now, bool on, [[maybe_unused]] const char* windowClass) {
        if (!s || now == on) return;
        now = on, raised = true;
        // Windows doesn't take "on top" away from a window that belongs to another.
        if (s == panel.get()) belongsTo(s->window, nullptr);
        SDL_SetWindowAlwaysOnTop(s->window, on);
        if (s == panel.get() && board) belongsTo(s->window, board->window);
#ifdef __linux__
        if (hyprland::running()) hyprland::pin(windowClass, on);
#endif
    };
    set(board.get(), pinned_, top, hyprland::kKeys);
    set(panel.get(), panelPinned_, top && !away_, hyprland::kPanel);
    if (raised) desktop == Desktop::Other ? front(false) : frontSoon(60);
}

void App::front([[maybe_unused]] bool activate) {
    frontAt_ = 0;
    if (!panel || asking_ || away_ || SDL_GetWindowFlags(panel->window) & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED)) return;
#ifdef _WIN32
    // The panel belongs to the keyboard there, and Windows itself keeps it in front. But not when both
    // are on top and the keyboard is put on top again, such as after it was hidden.
    if (!panelPinned_) return;
    activate = false;
#endif
#ifdef __linux__
    if (desktop == Desktop::Hyprland) {
        // Also when the rule for the panel was too late: only what is pinned can be in front of what is pinned.
        if (panelPinned_) hyprland::pin(hyprland::kPanel, true);
        return hyprland::raise(hyprland::kPanel);
    }
#endif
    if (isWayland()) return; // only the desktop decides there
    if (!activate) SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
    SDL_RaiseWindow(panel->window);
    SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED);
}

void App::showBoard(bool on) {
    shown_ = on, shownApply_ = true;
    panelFrames_ = 3;
    post(Wake);
}

void App::applyShown() {
    shownApply_ = false;
    if (shown_ == !(SDL_GetWindowFlags(board->window) & SDL_WINDOW_HIDDEN)) return updateTray();
    if (shown_) {
        door_.reset();
        // Desktops forget the place and "on top" of a window that was away.
        bool place = settings.hasPosition && onScreen(settings.x, settings.y, 1, 1);
        int x = settings.x, y = settings.y;
        if (place) SDL_SetWindowPosition(board->window, x, y);
        SDL_ShowWindow(board->window);
        if (place) SDL_SetWindowPosition(board->window, x, y);
        if (pinned_) SDL_SetWindowAlwaysOnTop(board->window, false), pinned_ = false;
        again_ = 4, againAt_ = 0;
        applyWindow();
        frontSoon(150);
        log("The keyboard is shown");
    } else {
        hold_.reset(), menu.reset();
        SDL_HideWindow(board->window);
        // Starting the program again knocks here instead of opening a second keyboard.
        door_ = std::make_unique<Door>(library.root().parent_path(), [this] { post(KnockedOn); });
        updateTray();
        say(tray_ ? "The keyboard is hidden. Bring it back here, with the icon in the system tray, or by starting KK NohBoard again."
                  : "The keyboard is hidden. Bring it back here, or by starting KK NohBoard again.");
    }
}

// Without a panel nobody would see why the keyboard stays dark.
void App::watchInput() {
    InputStatus s = input.status();
    if (s.level == inputLevel_) return;
    inputLevel_ = s.level;
    static const char* const names[] = {"starting", "working", "sees only some programs", "not allowed", "no keyboard or mouse"};
    log(std::string("Reading the keys: ") + names[s.level] + (s.text.empty() ? "" : ". ") + s.text);
    if ((s.level == InputStatus::Blocked || s.level == InputStatus::NoDevices) && !panel) openPanel();
}

void App::openPanel() {
    panelFrames_ = 4;
    if (panel) {
        away_ = false, stack();
        SDL_RaiseWindow(panel->window);
        return front(true);
    }
    float k = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    if (k <= 0) k = 1;
    Surface::Options o;
    o.title = "KK NohBoard - control panel";
    o.w = options.width ? options.width : int(1120 * k), o.h = options.height ? options.height : int(940 * k);
    SDL_Rect r;
    if (!options.width && SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &r)) o.w = std::min(o.w, r.w * 95 / 100), o.h = std::min(o.h, r.h * 92 / 100);
    panelPinned_ = settings.onTop && !asking_, away_ = false;
    o.flags = SDL_WINDOW_RESIZABLE | (panelPinned_ ? SDL_WINDOW_ALWAYS_ON_TOP : 0);
    o.events = true, o.vsync = options.shot.empty();
    // i3 and Sway put it next to the other windows otherwise, and that is behind the keyboard.
    if (std::getenv("I3SOCK") || std::getenv("SWAYSOCK")) SDL_SetHint(SDL_HINT_X11_WINDOW_TYPE, "_NET_WM_WINDOW_TYPE_DIALOG");
    WindowClass name("kk-nohboard");
    panel = std::make_unique<Surface>(o);
    SDL_ResetHint(SDL_HINT_X11_WINDOW_TYPE);
    if (board) belongsTo(panel->window, board->window);
    setIcon(panel->window);
    SDL_SetWindowMinimumSize(panel->window, int(860 * k), int(600 * k));
    ui::setup();
    SDL_ShowWindow(panel->window);
    SDL_StartTextInput(panel->window);
    if (desktop != Desktop::Other) frontSoon(60); // it isn't there yet
    promptsDirty_ = true;
}

void App::closePanel() {
    panel.reset(); // gives its memory back
    asking_ = 0, frontAt_ = 0, promptsDirty_ = true;
    stack();
    record = Record::None;
    settings.firstRun = false;
    if (placingPrompts) placingPrompts = false, applyPrompts();
    settingsChanged();
}

void App::createPrompts(SDL_Rect place) {
    // Nothing manages this window on X11, so it stays above everything on every desktop.
    SDL_SetHint(SDL_HINT_X11_FORCE_OVERRIDE_REDIRECT, "1");
    WindowClass name("kk-nohboard-prompts");
    Surface::Options o;
    o.title = "KK NohBoard - key prompts";
    o.flags = SDL_WINDOW_TRANSPARENT | SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALWAYS_ON_TOP | SDL_WINDOW_NOT_FOCUSABLE | SDL_WINDOW_UTILITY;
    o.x = place.x, o.y = place.y, o.w = place.w, o.h = place.h;
    promptWindow = std::make_unique<Surface>(o);
    SDL_SetHint(SDL_HINT_X11_FORCE_OVERRIDE_REDIRECT, "0");
    ui::setup();
}

void App::placePrompts() {
    promptsApply_ = false;
    if (!settings.prompts) {
        prompts.clear();
        promptWindow.reset();
        placingPrompts = false;
        updateTray();
        return;
    }
    askDesktop();
    bool isNew = !promptWindow;
    SDL_Rect r{0, 0, 1280, 720};
    SDL_DisplayID screen = board ? SDL_GetDisplayForWindow(board->window) : 0;
    SDL_GetDisplayUsableBounds(screen ? screen : SDL_GetPrimaryDisplay(), &r);
    Surface* on = promptWindow ? promptWindow.get() : board.get();
    float k = (on ? on->scale() : 1) * float(settings.promptSize);
    int pw = int(settings.promptRow ? std::min(k * 6 * float(settings.promptLines) + k, float(r.w) * 0.96f) : std::min(k * 18, float(r.w) * 0.96f));
    int ph = int(k * 2.1f * float(settings.promptRow ? 1 : settings.promptLines) + k * 0.6f);
    ph = std::min(ph, r.h);
    int edge = int(k * 0.4f), col = settings.promptPlace % 3, row = settings.promptPlace / 3;
    int x = r.x + (col == 0 ? edge : col == 1 ? (r.w - pw) / 2 : r.w - pw - edge), y = r.y + (row == 0 ? edge : row == 1 ? (r.h - ph) / 2 : r.h - ph - edge);
    if (settings.promptPlace == 9 && onScreen(settings.promptX, settings.promptY, pw, ph)) x = settings.promptX, y = settings.promptY;
    else if (settings.promptPlace == 9) x = r.x + (r.w - pw) / 2, y = r.y + r.h - ph - edge;
    // A new window gets its size and place at once: moving it while it opens can get lost.
    promptAt_ = {x, y};
    if (isNew) createPrompts({x, y, pw, ph});
    SDL_Window* w = promptWindow->window;
    if (!isNew) SDL_SetWindowSize(w, pw, ph), SDL_SetWindowPosition(w, x, y);
    if (isNew) {
        SDL_ShowWindow(w);
        settle_ = isX11() && desktop != Desktop::Other ? 3 : 0;
        settleAt_ = clock() + 150;
        promptsFrom_ = settle_ ? settleAt_ + 50 : 0;
    }
    setClickThrough(w, !placingPrompts);
    promptsDirty_ = true;
    updateTray();
}

// Hyprland can miss where a window went while it opened. It only looks again when the window moves,
// so it is moved a little and back. That is only done while the window is empty.
void App::settlePrompts() {
    uint64_t now = clock();
    if (settle_ < 3 && !prompts.list().empty()) {
        settleAt_ = now + 300;
        return;
    }
    --settle_, settleAt_ = now + 300;
    if (!promptWindow || grab_ || placingPrompts) return;
    SDL_Window* w = promptWindow->window;
    SDL_SetWindowPosition(w, promptAt_.x, promptAt_.y + 8);
    SDL_SyncWindow(w);
    SDL_SetWindowPosition(w, promptAt_.x, promptAt_.y);
    SDL_SyncWindow(w);
    promptsFrom_ = clock() + 50; // Hyprland needs a moment to follow
}

std::optional<SDL_FRect> App::behindPanel() const {
    if (!panel || !promptWindow || placingPrompts || isWayland()) return {};
    SDL_WindowFlags f = SDL_GetWindowFlags(panel->window);
    // Without "on top" another program can be in front of the panel, and the key prompts belong in front of that.
    if (f & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED) || !(panelPinned_ || f & SDL_WINDOW_INPUT_FOCUS)) return {};
    int x = 0, y = 0, w = 0, h = 0, top = 0, left = 0, bottom = 0, right = 0;
    SDL_GetWindowPosition(panel->window, &x, &y), SDL_GetWindowSize(panel->window, &w, &h);
    SDL_GetWindowBordersSize(panel->window, &top, &left, &bottom, &right);
    SDL_Rect p{x - left, y - top, w + left + right, h + top + bottom}, own{promptAt_.x, promptAt_.y, 0, 0}, both;
    SDL_GetWindowSize(promptWindow->window, &own.w, &own.h);
    if (!SDL_GetRectIntersection(&p, &own, &both)) return {};
    return SDL_FRect{float(both.x - own.x), float(both.y - own.y), float(both.w), float(both.h)};
}

float App::promptsBehind() const {
    auto r = behindPanel();
    int w = 1, h = 1;
    if (r) SDL_GetWindowSize(promptWindow->window, &w, &h);
    return r ? r->w * r->h / float(w * h) : 0;
}

void App::applyTheme() {
    ui::setOwnColors(settings.themeBackground, settings.themeAccent, settings.themeButton);
    ui::setTheme(settings.theme);
    ui::animations = settings.animations;
}

void App::updateTray() {
    if (!options.shot.empty()) return;
    if (!settings.tray && shown_) { // while the keyboard is hidden there is always one
        if (tray_) SDL_DestroyTray(tray_), tray_ = nullptr, trayShown_ = trayPrompts_ = trayThrough_ = nullptr;
        return;
    }
    if (!tray_) {
        Bytes b = asset(Asset::Icon);
        Pixels p = loadPixels({reinterpret_cast<const char*>(b.data), b.size}, true, 64, 64);
        SDL_Surface* s = SDL_CreateSurfaceFrom(p.w, p.h, SDL_PIXELFORMAT_RGBA32, p.rgba.data(), p.w * 4);
        tray_ = SDL_CreateTray(s, "KK NohBoard");
        SDL_DestroySurface(s);
        if (!tray_) return;
        SDL_TrayMenu* m = SDL_CreateTrayMenu(tray_);
        auto add = [&](const char* name, SDL_TrayEntryFlags f, SDL_TrayCallback c) {
            SDL_TrayEntry* e = SDL_InsertTrayEntryAt(m, -1, name, f);
            if (e) SDL_SetTrayEntryCallback(e, c, this);
            return e;
        };
        add("Control panel", SDL_TRAYENTRY_BUTTON, [](void* a, SDL_TrayEntry*) { static_cast<App*>(a)->openPanel(); });
        trayShown_ = add("Show keyboard", SDL_TRAYENTRY_CHECKBOX, [](void* a, SDL_TrayEntry* e) { static_cast<App*>(a)->showBoard(SDL_GetTrayEntryChecked(e)); });
        trayPrompts_ = add("Key prompts", SDL_TRAYENTRY_CHECKBOX, [](void* a, SDL_TrayEntry* e) {
            auto& app = *static_cast<App*>(a);
            app.settings.prompts = SDL_GetTrayEntryChecked(e);
            app.applyPrompts(), app.settingsChanged(), app.post(Wake);
        });
        trayThrough_ = add("Clicks go through the keyboard", SDL_TRAYENTRY_CHECKBOX, [](void* a, SDL_TrayEntry* e) {
            auto& app = *static_cast<App*>(a);
            app.settings.clickThrough = SDL_GetTrayEntryChecked(e);
            app.applyWindow(), app.settingsChanged(), app.post(Wake);
        });
        add("Quit", SDL_TRAYENTRY_BUTTON, [](void* a, SDL_TrayEntry*) { static_cast<App*>(a)->quit(), static_cast<App*>(a)->post(Wake); });
    }
    if (trayShown_) SDL_SetTrayEntryChecked(trayShown_, shown_);
    if (trayPrompts_) SDL_SetTrayEntryChecked(trayPrompts_, settings.prompts);
    if (trayThrough_) SDL_SetTrayEntryChecked(trayThrough_, settings.clickThrough);
}

// ---- drawing ----

BoardView App::boardView(const State* s) const {
    BoardView v;
    v.layout = &doc.layout, v.style = &doc.style, v.state = s;
    v.root = library.root(), v.category = doc.category, v.keyboard = doc.keyboard;
    v.mousePointer = settings.mousePointer, v.mouseSensitivity = settings.mouseSensitivity, v.scrollCount = settings.scrollCount;
    v.background = settings.background == Settings::FromStyle;
    return v;
}

size_t App::picture() const {
    size_t h = 0;
    auto add = [&](size_t v) { h = h * 1000003 + v + 1; };
    for (auto& e : doc.layout.elements) {
        if (e.kind == Kind::MouseSpeed) {
            add(std::hash<double>{}(state.speedX())), add(std::hash<double>{}(state.speedY()));
            continue;
        }
        add(state.pressed(e, doc.layout));
        add(&state.textOf(e) == &e.shiftText);
        if (e.kind == Kind::Scroll && settings.scrollCount)
            for (int c : e.codes) add(size_t(state.scrollCount(c)));
    }
    return h;
}

namespace {
struct PromptPainter {
    App& a;
    ImDrawList* d;
    uint64_t now;
    float size, cap, gap, plus, r;
    ImVec4 key, words, edge;

    float keyWidth(const std::string& k) const { return std::max(cap, ui::textSize(ui::bold, size, k.c_str()).x + size * 1.1f); }
    static std::string times(const Prompt& p) { return p.repeat > 1 ? "\xC3\x97" + std::to_string(p.repeat) : ""; }
    float width(const Prompt& p) const {
        float w = size * 0.7f;
        for (size_t i = 0; i < p.keys.size(); ++i) w += keyWidth(p.keys[i]) + (i ? plus : 0);
        if (std::string t = times(p); !t.empty()) w += ui::textSize(ui::bold, size * 0.8f, t.c_str()).x + gap;
        return w;
    }
    void draw(const Prompt& p, float x, float y) const {
        float o = a.prompts.opacity(p, now), pop = a.settings.animations ? std::min(1.f, float(now - p.at) / 110.f) : 1;
        y += (1 - pop) * size * 0.25f;
        d->AddRectFilled({x, y - size * 0.14f}, {x + width(p), y + cap + size * 0.2f}, ui::col({0.047f, 0.035f, 0.09f, float(a.settings.promptPlate) / 100 * o}), r + size * 0.12f);
        x += size * 0.35f;
        for (size_t i = 0; i < p.keys.size(); ++i) {
            if (i) {
                ImVec2 ps = ui::textSize(ui::bold, size * 0.9f, "+");
                ui::text(d, ui::bold, size * 0.9f, {x + (plus - ps.x) / 2, y + (cap - ps.y) / 2}, ui::alpha(edge, o), "+");
                x += plus;
            }
            float w = keyWidth(p.keys[i]);
            ImVec2 ka{x, y}, kb{x + w, y + cap};
            if (pop < 1) ui::glow(d, ka, kb, r, size * 0.5f, ui::alpha(edge, (1 - pop) * 0.6f * o));
            d->AddRectFilled(ka, {kb.x, kb.y + size * 0.08f}, ui::col(ui::alpha(edge, o)), r); // the edge of a key
            d->AddRectFilled(ka, {kb.x, kb.y - size * 0.03f}, ui::col(ui::alpha(key, o)), r);
            ImVec2 ts = ui::textSize(ui::bold, size, p.keys[i].c_str());
            ui::text(d, ui::bold, size, {x + (w - ts.x) / 2, y + (cap - ts.y) / 2}, ui::alpha(words, o), p.keys[i].c_str());
            x += w;
        }
        if (std::string t = times(p); !t.empty()) {
            ImVec2 ts = ui::textSize(ui::bold, size * 0.8f, t.c_str());
            ui::text(d, ui::bold, size * 0.8f, {x + gap, y + (cap - ts.y) / 2}, ui::alpha(ui::white, o), t.c_str());
        }
    }
};
ImVec4 vec(Color c) { return {c.r / 255.f, c.g / 255.f, c.b / 255.f, 1}; }

void drawPromptList(App& a, Surface& s, uint64_t now) {
    auto painter = [&](float size) {
        ui::begin(size / 15);
        const Settings& t = a.settings;
        return PromptPainter{a, ImGui::GetBackgroundDrawList(), now, size, size * 1.7f, size * 0.4f, size * 1.1f, size * 0.35f, vec(t.promptKey), vec(t.promptText), vec(t.promptEdge)};
    };
    float size = float(a.settings.promptSize) * s.density() * s.scale();
    PromptPainter p = painter(size);
    ImVec2 area = ImGui::GetIO().DisplaySize;
    std::deque<Prompt> list = a.prompts.list();
    if (a.placingPrompts) {
        p.d->AddRectFilled({0, 0}, area, IM_COL32(12, 9, 23, 120), size * 0.5f);
        p.d->AddRect({2, 2}, {area.x - 2, area.y - 2}, ui::col(p.edge), size * 0.5f, std::max(2.f, size * 0.08f));
        if (list.empty()) list.push_back({{"Drag", "me"}, 1, now});
    }
    // Lines up with the side of the screen where it is; the newest is closest to the edge.
    int place = a.settings.promptPlace == 9 ? 7 : a.settings.promptPlace, col = place % 3;
    bool top = place < 3;
    auto align = [&](float w) { return col == 0 ? size * 0.3f : col == 1 ? (area.x - w) / 2 : area.x - w - size * 0.3f; };
    float cap = size * 1.7f, y = top ? size * 0.3f : area.y - size * 0.4f - cap;
    if (a.settings.promptRow) {
        while (list.size() > 1) {
            float w = -size * 0.4f;
            for (auto& q : list) w += p.width(q) + size * 0.4f;
            if (w <= area.x - size * 0.6f) break;
            list.pop_front(); // no room for the oldest
        }
        float w = -size * 0.4f;
        for (auto& q : list) w += p.width(q) + size * 0.4f;
        float x = align(w);
        for (auto& q : list) p.draw(q, x, y), x += p.width(q) + size * 0.4f;
        return;
    }
    for (auto it = list.rbegin(); it != list.rend(); ++it) {
        float w = p.width(*it), fit = std::min(1.f, (area.x - size * 0.6f) / w);
        if (fit < 1) { // a long combination on a narrow place: smaller letters
            PromptPainter small = painter(size * fit);
            small.draw(*it, align(w * fit), y + cap * (1 - fit) / 2);
            painter(size);
        } else p.draw(*it, align(w), y);
        y += (top ? 1 : -1) * size * 2.1f;
    }
}
} // namespace

void App::paint(Surface& s) {
    if (&s == panel.get()) return panel->draw([&] { drawPanel(); }, ui::theme().bg);
    if (&s == menu.get()) return menu->draw([&] { drawMenu(); }, {0, 0, 0, 0});
    if (&s == promptWindow.get()) {
        uint64_t now = clock();
        s.draw([&] {
            if (now >= promptsFrom_) drawPromptList(*this, s, now);
        }, {0, 0, 0, 0});
        // This window is in front of everything on every desktop. What the panel should cover is left out.
        if (auto r = behindPanel()) {
            float k = s.density();
            SDL_FRect cut{r->x * k, r->y * k, r->w * k, r->h * k};
            SDL_SetRenderDrawBlendMode(s.renderer, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(s.renderer, 0, 0, 0, 0);
            SDL_RenderFillRect(s.renderer, &cut);
        }
        return;
    }
    int w = 0, h = 0;
    SDL_GetRenderOutputSize(board->renderer, &w, &h);
    BoardView v = boardView(&state);
    // The window may have been given another size by the desktop: fill it and stay in proportion.
    v.scale = std::min(float(w) / float(doc.layout.width), float(h) / float(doc.layout.height));
    v.at = {(float(w) - v.scale * float(doc.layout.width)) / 2, (float(h) - v.scale * float(doc.layout.height)) / 2};
    ImVec4 clear{0, 0, 0, 0};
    if (settings.background == Settings::OwnColor) clear = {settings.ownColor.r / 255.f, settings.ownColor.g / 255.f, settings.ownColor.b / 255.f, 1};
    if (settings.background == Settings::FromStyle) clear = {doc.style.background.r / 255.f, doc.style.background.g / 255.f, doc.style.background.b / 255.f, 1};
    board->draw([&] { drawBoard(ImGui::GetBackgroundDrawList(), *board, v); }, clear);
}

// ---- keys ----

// Linux and macOS tell which place on the keyboard a key has. Some national keyboards have other
// letters there; an alphabet that isn't Latin, such as Russian, changes nothing.
void App::detectKeyboard() {
    auto at = [](SDL_Scancode s) { return SDL_GetKeyFromScancode(s, SDL_KMOD_NONE, false); };
    SDL_Keycode q = at(SDL_SCANCODE_Q);
    if (q < 'a' || q > 'z') return; // keep what it was before switching to that alphabet
    if (q == 'a') national_ = Keyboard::French;
    else if (at(SDL_SCANCODE_Y) == 'z') national_ = Keyboard::German;
    else if (at(SDL_SCANCODE_LEFTBRACKET) == 0xE5) national_ = Keyboard::Nordic;
    else if (at(SDL_SCANCODE_BACKSLASH) == '#' || at(SDL_SCANCODE_NONUSHASH) == '#') national_ = Keyboard::British;
    else national_ = Keyboard::US;
}

void App::key(int code, bool down, uint64_t now) {
#ifndef _WIN32
    code = forKeyboard(code, national_);
#endif
    bool isNew = down && !state.held(code);
    state.key(code, down, now);
    if (isNew) energy = std::min(1.f, energy + 0.35f);
    if (isNew && code == 0x1B) menu.reset(); // not every desktop lets a menu have the keyboard
    if (record != Record::None) {
        if (down) {
            if (std::find(recorded.begin(), recorded.end(), code) == recorded.end()) recorded.push_back(code);
        } else if (!recorded.empty()) { // the first release ends the combination
            if (record == Record::Hotkey) settings.panelKeys = recorded, settingsChanged();
            else if (Element* e = doc.layout.find(selected); e && e->kind == Kind::Key) {
                e->codes = recorded;
                if (e->text.empty()) e->text = e->shiftText = keyName(recorded.back());
                touched(true, false);
            }
            record = Record::None;
            hotkeyHeld_ = true;
        }
        panelFrames_ = 3;
        return;
    }
    if (settings.prompts && (isNew || !down)) prompts.key(code, down, state, now), promptsDirty_ = true;
    bool all = !settings.panelKeys.empty() && std::all_of(settings.panelKeys.begin(), settings.panelKeys.end(), [&](int c) { return state.held(c); });
    if (all && !hotkeyHeld_) panel ? closePanel() : openPanel();
    hotkeyHeld_ = all;
}

void App::takeInput() {
    auto batch = input.take();
    uint64_t now = clock();
    for (auto& e : batch.events) switch (e.type) {
        case InputEvent::Key: key(e.code, e.down, now); break;
        case InputEvent::Button:
            state.button(e.code, e.down, now);
            if (e.down) energy = std::min(1.f, energy + 0.25f);
            // A click in another program closes the menu. Whether it was one is only known a moment later.
            if (e.down && menu && now > menuUsed_ + 200) menuGone_ = now + 100;
            if (e.down && settings.prompts) prompts.button(e.code, state, now), promptsDirty_ = true;
            break;
        case InputEvent::Scroll: state.scroll(e.code, e.steps, now); break;
        case InputEvent::Locks: state.locks(e.caps, e.num, e.scroll); break;
        case InputEvent::ReleaseAll: state.releaseAll(); break;
        }
    state.motion(batch.dx, batch.dy);
}

// ---- the loop ----

void App::note(const SDL_UserEvent& e) {
    auto answered = [&] { asking_ = std::max(0, asking_ - 1), stack(); };
    switch (e.code) {
    case Keys: watchInput(), takeInput(); break;
    case DesktopChanged: asked_.reset(), askDesktop(); break;
    case KnockedOn: showBoard(true); break;
    case CopyLayout:
    case CopyStyle:
        answered();
        saveCopy(fromUtf8(static_cast<const char*>(e.data1)), e.code == CopyStyle);
        SDL_free(e.data1);
        break;
    case AddFolder:
        answered();
        importFrom(fromUtf8(static_cast<const char*>(e.data1)));
        SDL_free(e.data1);
        break;
    case NoFile: answered(); break;
    case NoFolder:
    case NoDialog: {
        std::string what = e.code == NoFolder ? "Nothing added: the window to choose a folder" : "Not saved: the window to choose a file";
        answered();
        log(static_cast<const char*>(e.data1));
#ifdef __linux__
        say(what + " can't open. Install zenity or a desktop portal (xdg-desktop-portal).");
#else
        say(what + " can't open. " + static_cast<const char*>(e.data1));
#endif
        SDL_free(e.data1);
        break;
    }
    }
}

void App::event(const SDL_Event& e) {
    if (e.type == wakeEvent_) return note(e.user);
    if (e.type == SDL_EVENT_QUIT) return quit();
    if (e.type == SDL_EVENT_KEYMAP_CHANGED) return detectKeyboard();
    if (menu) menuEvent(e);
    if (panel && panel->owns(e)) {
        if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) return closePanel();
        switch (e.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            if (away_) away_ = false, stack();
            [[fallthrough]];
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WINDOW_MOVED:
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_MINIMIZED:
        case SDL_EVENT_WINDOW_RESTORED: promptsDirty_ = true; break; // the panel covers another part of them
        }
        if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) importFrom(fromUtf8(e.drop.data));
        // While a key is being recorded, it must not press buttons as well.
        if (record == Record::None || (e.type != SDL_EVENT_KEY_DOWN && e.type != SDL_EVENT_KEY_UP && e.type != SDL_EVENT_TEXT_INPUT)) panel->event(e);
        panelFrames_ = 4; // ImGui needs a few frames to settle
    } else if (board && board->owns(e)) {
        switch (e.type) {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED: quit(); break;
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: applyWindow(); break;
        case SDL_EVENT_WINDOW_MOVED:
            if (!isWayland() && shown_) settings.x = e.window.data1, settings.y = e.window.data2, settings.hasPosition = true, settingsChanged();
            break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            frontSoon(60);
            if (e.button.button == SDL_BUTTON_LEFT && isX11()) hold_ = SDL_FPoint{e.button.x, e.button.y}, SDL_CaptureMouse(true);
            break;
        case SDL_EVENT_MOUSE_MOTION:
            if (hold_) {
                float mx = 0, my = 0;
                SDL_GetGlobalMouseState(&mx, &my);
                SDL_SetWindowPosition(board->window, int(mx - hold_->x), int(my - hold_->y));
            }
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (hold_ && e.button.button == SDL_BUTTON_LEFT) hold_.reset(), SDL_CaptureMouse(false);
            if (e.button.button == SDL_BUTTON_RIGHT) openMenu(int(e.button.x), int(e.button.y));
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            if (!isX11()) frontSoon(60); // the system keeps the click for itself when it drags the keyboard
            break;
        case SDL_EVENT_KEY_DOWN:
            if (e.key.key == SDLK_Q && e.key.mod & SDL_KMOD_CTRL) quit();
            break;
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: redraw(), again_ = 4, againAt_ = 0; break;
        }
    } else if (promptWindow && promptWindow->owns(e)) {
        SDL_Window* w = promptWindow->window;
        float mx = 0, my = 0;
        switch (e.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN: grab_ = SDL_FPoint{e.button.x, e.button.y}; break;
        case SDL_EVENT_MOUSE_BUTTON_UP: grab_.reset(); break;
        case SDL_EVENT_MOUSE_MOTION:
            if (!grab_ || !placingPrompts || isWayland()) break; // there a window can't choose its place
            SDL_GetGlobalMouseState(&mx, &my);
            settings.promptX = int(mx - grab_->x), settings.promptY = int(my - grab_->y), settings.promptPlace = 9;
            promptAt_ = {settings.promptX, settings.promptY};
            SDL_SetWindowPosition(w, promptAt_.x, promptAt_.y);
            settingsChanged();
            break;
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_SHOWN:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED: promptsDirty_ = true; break;
        }
    }
}

int App::run() {
    detectKeyboard();
    if (!options.shot.empty()) return shot();
    start();
    while (!quit_) step();
    finish();
    return 0;
}

void App::start() {
    createBoard();
    log(std::string("KK NohBoard " KK_VERSION " on ") + SDL_GetPlatform() + ", windows: " + SDL_GetCurrentVideoDriver() + ", drawing: " + SDL_GetRendererName(board->renderer));
    log("Files: " + utf8(library.root().parent_path()) + ", " + std::to_string(library.entries().size()) + " keyboards");
    log("Keyboard: " + doc.category + "/" + doc.keyboard + ", style: " + (doc.styleName.empty() ? "Default" : doc.styleName));
    placePrompts();
    if (settings.firstRun || options.panel) openPanel();
#ifdef __linux__
    // Hyprland forgets the rules when its own settings change.
    hyprland::onReload([](void* type) {
        SDL_Event e{};
        e.type = *static_cast<uint32_t*>(type), e.user.code = DesktopChanged;
        SDL_PushEvent(&e);
    }, &wakeEvent_);
#endif
    input.start();
}

void App::step() {
    // Sleep until something happens or until there is something to finish.
    uint64_t now = clock();
    int64_t wait = -1;
    auto within = [&](int64_t ms) { wait = wait < 0 ? std::max<int64_t>(ms, 0) : std::min(wait, std::max<int64_t>(ms, 0)); };
    if (boardDirty_ || promptsDirty_ || promptsApply_ || shownApply_) within(0);
    if (settle_ > 0) within(int64_t(settleAt_) - int64_t(now));
    if (again_ > 0) within(int64_t(againAt_) - int64_t(now));
    if (int t = state.nextTick(now); t >= 0) within(t);
    if (saveAt_) within(int64_t(saveAt_) - int64_t(now));
    if (settings.prompts && !prompts.list().empty()) {
        uint64_t until = UINT64_MAX;
        for (auto& p : prompts.list()) {
            bool moving = now < p.at + 120 || now >= p.at + prompts.showMs;
            until = std::min(until, moving ? now + 16 : p.at + prompts.showMs);
        }
        within(int64_t(until - now));
        if (now < promptsFrom_) within(int64_t(promptsFrom_ - now));
    }
    if (menu && menuFrames_ > 0) within(0);
    if (menu && menuGone_) within(int64_t(menuGone_) - int64_t(now));
    if (frontAt_) within(int64_t(frontAt_) - int64_t(now));
    if (menu && menuPinAt_) within(int64_t(menuPinAt_) - int64_t(now));
    bool panelOn = panel && panel->visible();
    if (panelOn && panelFrames_ > 0) within(0);
    else if (panelOn && (settings.animations || now / 1000.0 < messageUntil)) within(int64_t(nextPanel_) - int64_t(now));

    SDL_Event e;
    if (wait < 0 ? SDL_WaitEvent(&e) : SDL_WaitEventTimeout(&e, Sint32(std::min<int64_t>(wait, 60000)))) {
        do event(e);
        while (!quit_ && SDL_PollEvent(&e));
    }
    if (quit_) return;

    if (shownApply_) applyShown();
    if (promptsApply_) placePrompts();
    now = clock();
    state.tick(now);
    if (size_t p = picture(); p != lastPicture_) lastPicture_ = p, boardDirty_ = true;
    if (settle_ > 0 && now >= settleAt_) settlePrompts();
    if (again_ > 0 && now >= againAt_) --again_, againAt_ = now + 120, boardDirty_ = true;
    if (boardDirty_ && board->visible()) paint(*board), SDL_RenderPresent(board->renderer);
    boardDirty_ = false;

    if (promptWindow) {
        bool moving = prompts.tick(now);
        for (auto& p : prompts.list()) moving |= now < p.at + 150 || now >= p.at + prompts.showMs;
        // Asked again here: confirming the place takes a moment.
        bool early = clock() < promptsFrom_;
        if (moving || promptsDirty_ || (promptsLate_ && !early)) paint(*promptWindow), SDL_RenderPresent(promptWindow->renderer);
        promptsLate_ = early && !prompts.list().empty();
    }
    promptsDirty_ = false;

    if (menu && menuGone_ && now >= menuGone_) menu.reset();
#ifdef __linux__
    if (menu && menuPinAt_ && now >= menuPinAt_) menuPinAt_ = 0, hyprland::pin(hyprland::kMenu, true);
#endif
    if (menu && menuFrames_ > 0) {
        --menuFrames_;
        paint(*menu), SDL_RenderPresent(menu->renderer);
        if (chosen_) {
            menu.reset();
            std::exchange(chosen_, nullptr)();
        }
    }

    if (frontAt_ && now >= frontAt_) {
        // Not in the middle of a drag, and not in front of the menu.
        if (menu || hold_ || grab_ || SDL_GetGlobalMouseState(nullptr, nullptr)) frontSoon(50);
        else front(true);
    }

    if (panel && panel->visible() && (panelFrames_ > 0 || now >= nextPanel_)) {
        if (panelFrames_ > 0) --panelFrames_;
        // 30 pictures a second for the movement; slower when another program is in front.
        nextPanel_ = now + (SDL_GetWindowFlags(panel->window) & SDL_WINDOW_INPUT_FOCUS ? 33 : 66);
        energy *= 0.86f;
        paint(*panel);
        if (!ImGui::IsAnyItemActive()) closeStep();
        SDL_RenderPresent(panel->renderer);
    }
    if (saveAt_ && now >= saveAt_) {
        saveAt_ = 0;
        try {
            writeFile(library.root().parent_path() / "settings.json", settings.dump());
        } catch (const std::exception& x) {
            say(x.what());
        }
    }
}

void App::finish() {
    try {
        writeFile(library.root().parent_path() / "settings.json", settings.dump());
    } catch (const std::exception&) {
    }
}

int App::shot() {
    for (int k : options.keys) state.key(k, true, 0), prompts.key(k, true, state, clock());
    energy = 0.8f;
    static const std::pair<const char*, View> views[] = {{"layouts", View::Layouts}, {"look", View::Look}, {"edit", View::Edit}, {"settings", View::Settings}};
    for (auto& [n, v] : views)
        if (options.view == n) view = v;
    if (view == View::Edit || view == View::Look) selected = doc.layout.elements.empty() ? -1 : doc.layout.elements[doc.layout.elements.size() / 3].id;
    Surface* s = nullptr;
    if (options.shotOf == "panel") {
        openPanel();
        s = panel.get();
        SDL_SyncWindow(s->window);
        for (int i = 0; i < 6; ++i) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) event(e);
            energy = 0.8f;
            panel->draw([&] {
                if (i == 5) ImGui::GetCurrentContext()->Time = double(options.at);
                drawPanel();
            }, ui::theme().bg);
            if (i < 5) SDL_RenderPresent(s->renderer);
        }
    } else if (options.shotOf == "prompts") {
        settings.prompts = true;
        placePrompts();
        s = promptWindow.get();
        for (int k : options.keys) state.key(k, true, 0), prompts.key(k, true, state, clock() - 200);
        SDL_ShowWindow(s->window), SDL_SyncWindow(s->window);
        paint(*s);
    } else {
        createBoard();
        s = board.get();
        SDL_SyncWindow(s->window);
        if (options.shotOf == "menu") {
            openMenu(20, 20);
            s = menu.get();
            for (int i = 0; i < 3; ++i) paint(*s);
        }
        paint(*s);
    }
    return s->save(options.shot) ? 0 : 1;
}

} // namespace kk
