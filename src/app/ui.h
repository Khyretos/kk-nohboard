// The look of the panel: the Kreative Kompas colours and the controls made from them.
#pragma once
#include "surface.h"

#include <imgui.h>

namespace kk::ui {

enum class Icon {
#define ICON(name, svg) name,
#include "icons.inc"
#undef ICON
    None
};

struct Theme {
    const char* id;
    const char* name;
    bool dark, kompas;
    ImVec4 bg, band, card, field; // from the back to the front
    ImVec4 text, text2, line;
    ImVec4 mark;   // icons, and what shows a running thing
    ImVec4 pick;   // the chosen tab, row or key
    ImVec4 button; // main buttons
    ImVec4 light;  // glow
};
// The last one is made from the colours that the person picked.
const Theme (&themes())[5];
void setTheme(const std::string& id);
void setOwnColors(Color background, Color accent, Color button);
ImVec4 on(ImVec4 fill); // white or near-black, whichever reads best on it
const Theme& theme();

inline const ImVec4 purple{0x5C / 255.f, 0x39 / 255.f, 0x8E / 255.f, 1};
inline const ImVec4 orange{0xF3 / 255.f, 0x94 / 255.f, 0x1F / 255.f, 1};
inline const ImVec4 ink{0x1D / 255.f, 0x1D / 255.f, 0x1B / 255.f, 1};
inline const ImVec4 white{1, 1, 1, 1};
inline const ImVec4 violet{0xBF / 255.f, 0x4E / 255.f, 1, 1};     // only for light
inline const ImVec4 pink{0xF1 / 255.f, 0x5B / 255.f, 0xB5 / 255.f, 1}; // only for light

ImVec4 mix(ImVec4 a, ImVec4 b, float t);
ImVec4 alpha(ImVec4 c, float a);
ImU32 col(ImVec4 c);

// Loads the fonts of the program in a new window.
void setup();
// Call at the start of every frame of a window: sets the sizes and colours for it.
void begin(float scale);
float em(float n = 1); // n x the height of a control's letter, follows the scale
extern ImFont* regular;
extern ImFont* semibold;
extern ImFont* bold;

extern bool animations;
double time(); // stands still when animations are off
// Moves towards on (1) or off (0), for soft hover effects.
float glide(ImGuiID id, bool on, float speed = 9);

void icon(ImDrawList* d, Icon i, ImVec2 center, float size, ImU32 color, float width = 2);
void text(ImDrawList* d, ImFont* f, float size, ImVec2 pos, ImVec4 c, const char* t, const char* end = nullptr);
ImVec2 textSize(ImFont* f, float size, const char* t, float wrap = 0);
// Text that ends in dots when it doesn't fit.
void textFit(ImDrawList* d, ImFont* f, float size, ImVec2 pos, float width, ImVec4 c, const std::string& t);
// Soft light around a rectangle.
void glow(ImDrawList* d, ImVec2 a, ImVec2 b, float rounding, float reach, ImVec4 c);

enum class Tone { Normal, Main, Chosen, Danger };
// Width 0: as wide as the text needs; -1: all the room that is left.
bool button(const char* id, const char* label, Icon i, float width = 0, Tone k = Tone::Normal, bool enabled = true, float height = 0);
bool iconButton(const char* id, Icon i, const char* tip, Tone k = Tone::Normal, bool enabled = true);
void tip(const char* t); // for the last control

// Cards next to each other, all as high as the highest one. Every control is in a card.
class Row {
public:
    explicit Row(const char* id, int columns);
    ~Row();
    // Starts the next card; it covers more than one column when span is larger.
    void card(const char* title, Icon i, int span = 1);
    void end();
private:
    ImGuiID id_;
    int columns_, at_ = 0;
    float x_, y_, width_, height_, most_ = 0, cardX_ = 0, cardW_ = 0;
    bool open_ = false;
};
float room(); // width left for controls in the card or window

// A question in the middle of the window. Open it with ImGui::OpenPopup(id); call endDialog() when it returned true.
bool beginDialog(const char* id, float width);
void endDialog();

// Controls of a card, all as wide as the card unless a width is given.
void label(const char* t, const char* right = nullptr);
void note(const char* t); // smaller text under a control
bool toggle(const char* t, bool* v, const char* help = nullptr);
bool slider(const char* t, int* v, int min, int max, const char* unit = "");
bool segments(const char* id, int* v, std::initializer_list<const char*> names);
bool color(const char* t, Color* c, float width = 0);
bool input(const char* id, std::string* s, const char* hint = nullptr, Icon i = Icon::None, float width = 0);
bool number(const char* id, const char* prefix, int* v, float width);
bool beginCombo(const char* id, const std::string& shown, float width = 0, Icon i = Icon::None);
bool option(const char* t, bool chosen);
void endCombo();
void gap(float ems = 0.5f);
float gapSize(); // between controls and cards
void same();     // the next control comes beside the last one

} // namespace kk::ui
