#pragma once
#include "../core/keys.h"
#include "../core/library.h"
#include "../core/prompts.h"
#include "../core/state.h"
#include "../input/input.h"
#include "board.h"
#include "platform/hyprland.h"
#include "surface.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace kk {

class App {
public:
    enum class View { Layouts, Look, Edit, Settings };
    enum class Record { None, Element, Hotkey };

    struct Options {
        fs::path data;       // another folder than the usual one
        fs::path shot;       // draw one picture of a window and stop, for the documentation and tests
        std::string shotOf;  // board, panel or prompts
        std::string view, theme;
        std::vector<int> keys; // shown as pressed in that picture
        int width = 0, height = 0;
        float at = 1.2f; // the moment of the animations
        bool panel = false;
    };
    explicit App(Options o);
    ~App();
    int run();
    // The parts of run(), so that the tests can go through the loop one turn at a time.
    void start();
    void step(); // sleeps until there is something to do
    void finish();
    bool running() const { return !quit_; }
    void paint(Surface& s); // draws a window; it is only shown after SDL_RenderPresent

    // ---- the keyboard that is open ----
    struct Document {
        std::string category, keyboard, styleName; // no style name: the built-in one
        bool globalStyle = false;
        Layout layout;
        Style style = Style::standard();
        bool layoutChanged = false, styleChanged = false;
        bool changed() const { return layoutChanged || styleChanged; }
    } doc;
    bool load(const std::string& category, const std::string& keyboard, const std::string& style, bool global);
    bool loadStyle(const std::string& style, bool global);
    bool saveLayout();
    bool saveLayoutAs(const std::string& category, const std::string& name);
    bool saveStyle();
    bool saveStyleAs(const std::string& name, bool global);
    bool save(); // everything that changed
    // Call after changing doc: what = what the user did. Changes of one drag become one step back.
    void touched(bool layout, bool style);
    void undo();
    void redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // Asks what to do with unsaved changes first.
    void open(const std::string& category, const std::string& keyboard, const std::string& style, bool global);
    void quit();

    // ---- windows ----
    void openPanel();
    void closePanel();
    enum class Desktop { Other, Hyprland, OldHyprland } desktop = Desktop::Other;
    void applyWindow(); // after a change of the settings of the keyboard window
    void applyPrompts() { promptsApply_ = true; } // done by the loop: a window can't be made while another is being drawn
    void applyTheme();
    void settingsChanged(); // saved a moment later
    void applyKeys();       // settings that change what counts as pressed
    void say(std::string message);
    void redraw() { boardDirty_ = true; }

    int saves = 0; // so that the small pictures of the keyboards are made again
    Settings settings;
    Library library;
    State state;
    Prompts prompts;
    Input input;
    std::unique_ptr<Surface> board, panel, promptWindow;

    // ---- what the panel shows ----
    View view = View::Layouts;
    int selected = -1;
    bool pressedLook = false, onlySelected = false;
    Record record = Record::None;
    std::vector<int> recorded;
    std::string search, categoryFilter;
    std::string message;
    double messageUntil = 0;
    float energy = 0; // how busy the keys are, for the moving bars
    bool placingPrompts = false;

    struct Pending { // waits for an answer about unsaved changes
        bool quit = false;
        std::string category, keyboard, style;
        bool global = false;
    };
    std::optional<Pending> pending;
    void answer(bool saveFirst);

    BoardView boardView(const State* s) const;
    void drawPanel(); // panel.cpp
    void importFrom(const fs::path& p);

    Options options;
    std::function<uint64_t()> clock = SDL_GetTicks; // milliseconds; the tests have their own

private:
    struct Step {
        Layout layout;
        Style style;
    };
    std::vector<Step> undo_, redo_;
    Step last_;
    std::string savedLayout_, savedStyle_;
    bool stepOpen_ = false;

    void event(const SDL_Event& e);
    void takeInput();
    void key(int code, bool down, uint64_t now);
    void createBoard();
    void createPrompts(SDL_Rect place);
    void settlePrompts();
    void placePrompts();
    void detectKeyboard();
    void updateTray();
    void firstRun();
    int shot();
    size_t picture() const; // changes when the keyboard must be drawn again
    void closeStep();
    void compare(); // with what is in the files: is there something to save?

    Keyboard national_ = Keyboard::US;
    bool boardDirty_ = true, promptsDirty_ = false, quit_ = false, hotkeyHeld_ = false;
    bool promptsApply_ = false;
    std::optional<SDL_FPoint> grab_; // where the prompts are held while they are dragged
    std::optional<SDL_FPoint> hold_; // and the keyboard
    void askDesktop();               // tells Hyprland what the windows may do; nothing on other desktops
    std::optional<hyprland::Rules> asked_;
    bool pinned_ = false;
    int settle_ = 0; // how often the place of new key prompts must still be confirmed
    uint64_t settleAt_ = 0;
    SDL_Point promptAt_{};
    uint64_t promptsFrom_ = 0; // a key pressed while the place is confirmed is shown just after it
    bool promptsLate_ = false;
    // Some Wayland desktops put a window in the wrong place until it has drawn a few times.
    int again_ = 0;
    uint64_t againAt_ = 0;
    int panelFrames_ = 0;
    uint64_t nextPanel_ = 0, saveAt_ = 0;
    size_t lastPicture_ = 0;
    Uint32 wakeEvent_ = 0;
    SDL_Tray* tray_ = nullptr;
    SDL_TrayEntry *trayPrompts_ = nullptr, *trayThrough_ = nullptr;
};

// Pages of the panel.
void pageLayouts(App& a);
void pageLook(App& a);
void pageEdit(App& a);
void pageSettings(App& a);
// The editor on top of the preview. at and scale: where the keyboard is drawn.
void editCanvas(App& a, ImVec2 at, float scale, bool editing);

} // namespace kk
