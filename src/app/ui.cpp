#include "ui.h"
#include "assets.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>
#include <nanosvg.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>

namespace kk::ui {

ImFont *regular = nullptr, *semibold = nullptr, *bold = nullptr;
bool animations = true;

namespace {

constexpr ImVec4 rgb(int c) { return {float(c >> 16) / 255, float(c >> 8 & 255) / 255, float(c & 255) / 255, 1}; }

Theme kThemes[5] = {
    {"kompas-dark", "Kompas dark", true, true, rgb(0x0C0917), rgb(0x1C1329), rgb(0x1C1329), rgb(0x0C0917), white, rgb(0xCECDD1), purple, orange, orange, purple, violet},
    {"kompas-light", "Kompas light", false, true, rgb(0xF4F4F4), white, white, white, ink, rgb(0x53534F), rgb(0xC9C9C8), purple, orange, purple, purple},
    {"dark", "Dark", true, false, rgb(0x1D1D1B), rgb(0x262624), rgb(0x2B2B29), rgb(0x1D1D1B), white, rgb(0xD2D2D1), rgb(0x5A5A57), orange, orange, purple, orange},
    {"light", "Light", false, false, white, rgb(0xF6F6F6), white, white, ink, rgb(0x53534F), rgb(0xC9C9C8), purple, orange, purple, purple},
    {"own", "My colours", true, false, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}},
};
const Theme* current = &kThemes[0];

struct Fonts {
    ImFont *regular, *semibold, *bold;
};
std::map<ImGuiContext*, Fonts> fontSets;
float unit = 15;
float roomWidth = 0;
float controlH() { return std::round(em(2.6f)); }
float round() { return em(0.7f); }

const char* const kSvg[] = {
#define ICON(name, svg) svg,
#include "icons.inc"
#undef ICON
};

NSVGimage* parsed(Icon i) {
    static std::map<Icon, NSVGimage*> cache;
    auto it = cache.find(i);
    if (it != cache.end()) return it->second;
    std::string s = std::string("<svg viewBox=\"0 0 24 24\" width=\"24\" height=\"24\" fill=\"none\" stroke=\"#fff\" stroke-width=\"2\">") +
                    kSvg[int(i)] + "</svg>";
    return cache[i] = nsvgParse(s.data(), "px", 96);
}

void shade(ImDrawList* d, int from, ImVec2 a, ImVec2 b, ImVec4 c0, ImVec4 c1) {
    ImGui::ShadeVertsLinearColorGradientKeepAlpha(d, from, d->VtxBuffer.Size, a, b, col(c0), col(c1));
}

// The frame that all controls share.
struct Frame {
    ImVec2 a, b;
    float hover;
    bool pressed;
};
Frame frame(const char* id, float w, float h, bool enabled = true) {
    ImGui::PushID(id);
    ImVec2 a = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton("b", {std::max(w, 1.f), std::max(h, 1.f)}, ImGuiButtonFlags_EnableNav) && enabled;
    float t = glide(ImGui::GetItemID(), enabled && ImGui::IsItemHovered());
    if (enabled && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopID();
    return {a, {a.x + w, a.y + h}, t, pressed};
}
void focusRing(ImDrawList* d, ImVec2 a, ImVec2 b) {
    if (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)
        d->AddRect({a.x - em(0.2f), a.y - em(0.2f)}, {b.x + em(0.2f), b.y + em(0.2f)}, col(theme().mark), round() + em(0.2f), em(0.13f));
}
const char* shownEnd(const char* t) { return ImGui::FindRenderedTextEnd(t); }

} // namespace

const Theme (&themes())[5] { return kThemes; }
void setTheme(const std::string& id) {
    for (auto& t : kThemes)
        if (id == t.id) current = &t;
}
const Theme& theme() { return *current; }

ImVec4 on(ImVec4 c) {
    auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * lin(c.x) + 0.7152f * lin(c.y) + 0.0722f * lin(c.z) > 0.2f ? ink : white;
}

void setOwnColors(Color background, Color accent, Color button) {
    auto v = [](Color c) { return ImVec4{c.r / 255.f, c.g / 255.f, c.b / 255.f, 1}; };
    Theme& t = kThemes[4];
    t.bg = v(background), t.text = on(t.bg);
    t.dark = t.text.x > 0.5f;
    t.band = mix(t.bg, t.text, 0.04f), t.card = t.dark ? mix(t.bg, white, 0.06f) : mix(t.bg, white, 0.6f), t.field = t.dark ? t.bg : t.card;
    t.text2 = mix(t.text, t.bg, 0.2f), t.line = mix(t.bg, t.text, 0.26f);
    t.mark = t.pick = t.light = v(accent), t.button = v(button);
}

ImVec4 mix(ImVec4 a, ImVec4 b, float t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t}; }
ImVec4 alpha(ImVec4 c, float a) { return {c.x, c.y, c.z, c.w * a}; }
ImU32 col(ImVec4 c) { return ImGui::ColorConvertFloat4ToU32(c); }

void setup() {
    auto* atlas = ImGui::GetIO().Fonts;
    auto load = [&](Asset a) {
        ImFontConfig c;
        c.FontDataOwnedByAtlas = false;
        Bytes b = asset(a), s = asset(Asset::Symbols);
        ImFont* f = atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(b.data), int(b.size), 0, &c);
        c.MergeMode = true;
        atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(s.data), int(s.size), 0, &c);
        return f;
    };
    fontSets[ImGui::GetCurrentContext()] = {load(Asset::Regular), load(Asset::SemiBold), load(Asset::Bold)};
}

void begin(float scale) {
    auto& f = fontSets.at(ImGui::GetCurrentContext());
    regular = f.regular, semibold = f.semibold, bold = f.bold;
    unit = std::round(15 * scale);
    ImGuiStyle& s = ImGui::GetStyle();
    const Theme& t = theme();
    s.FontSizeBase = s._NextFrameFontSizeBase = unit * 1.21f; // Inter is 1.21 em from top to bottom
    s.WindowPadding = {em(1.2f), em(1.2f)};
    s.FramePadding = {em(0.8f), (controlH() - s.FontSizeBase) / 2};
    s.ItemSpacing = {gapSize(), gapSize()};
    s.ItemInnerSpacing = {em(0.4f), em(0.4f)};
    s.FrameRounding = s.PopupRounding = s.GrabRounding = round();
    s.WindowRounding = 0;
    s.ScrollbarRounding = em(0.4f);
    s.ScrollbarSize = em(0.75f);
    s.FrameBorderSize = std::max(1.f, std::floor(scale));
    s.WindowBorderSize = 0;
    s.PopupBorderSize = 1;
    auto c = [&](ImGuiCol i, ImVec4 v) { s.Colors[i] = v; };
    c(ImGuiCol_Text, t.text);
    c(ImGuiCol_TextDisabled, t.text2);
    c(ImGuiCol_WindowBg, {0, 0, 0, 0});
    c(ImGuiCol_ChildBg, {0, 0, 0, 0});
    c(ImGuiCol_PopupBg, t.card);
    c(ImGuiCol_Border, t.line);
    c(ImGuiCol_FrameBg, t.field);
    c(ImGuiCol_FrameBgHovered, mix(t.field, t.mark, 0.08f));
    c(ImGuiCol_FrameBgActive, mix(t.field, t.mark, 0.12f));
    c(ImGuiCol_Header, alpha(t.pick, 0.28f));
    c(ImGuiCol_HeaderHovered, alpha(t.pick, 0.2f));
    c(ImGuiCol_HeaderActive, alpha(t.pick, 0.34f));
    c(ImGuiCol_ScrollbarBg, {0, 0, 0, 0});
    c(ImGuiCol_ScrollbarGrab, t.kompas && t.dark ? purple : mix(t.card, t.text, 0.3f));
    c(ImGuiCol_ScrollbarGrabHovered, t.mark);
    c(ImGuiCol_ScrollbarGrabActive, t.mark);
    c(ImGuiCol_TextSelectedBg, alpha(t.pick, 0.4f));
    c(ImGuiCol_InputTextCursor, t.text);
    c(ImGuiCol_NavCursor, t.mark);
    c(ImGuiCol_ModalWindowDimBg, {0, 0, 0, 0.6f});
    c(ImGuiCol_Separator, t.line);
    c(ImGuiCol_SliderGrab, t.mark);
    c(ImGuiCol_Button, t.card);
    c(ImGuiCol_CheckMark, t.mark);
}

float em(float n) { return unit * n; }
float gapSize() { return std::round(em(0.75f)); }
double time() { return animations ? ImGui::GetTime() : 0; }

float glide(ImGuiID id, bool on, float speed) {
    float* v = ImGui::GetStateStorage()->GetFloatRef(id ^ 0x5bd1e995, on ? 1.f : 0.f);
    float target = on ? 1.f : 0.f;
    if (!animations) return *v = target;
    *v += (target - *v) * std::min(1.f, ImGui::GetIO().DeltaTime * speed);
    if (std::abs(*v - target) < 0.004f) *v = target;
    return *v;
}

void icon(ImDrawList* d, Icon i, ImVec2 c, float size, ImU32 color, float width) {
    if (i == Icon::None) return;
    NSVGimage* image = parsed(i);
    if (!image) return;
    float k = size / 24, w = std::max(1.f, width * k);
    auto at = [&](const float* p) { return ImVec2{c.x + (p[0] - 12) * k, c.y + (p[1] - 12) * k}; };
    for (NSVGshape* s = image->shapes; s; s = s->next)
        for (NSVGpath* p = s->paths; p; p = p->next) {
            ImVec2 first = at(p->pts), last = first;
            d->PathLineTo(first);
            for (int n = 0; n + 3 < p->npts; n += 3) {
                last = at(&p->pts[(n + 3) * 2]);
                d->PathBezierCubicCurveTo(at(&p->pts[(n + 1) * 2]), at(&p->pts[(n + 2) * 2]), last, 0);
            }
            if (p->closed && d->_Path.Size > 2) {
                d->_Path.pop_back();
                if (s->fill.type != NSVG_PAINT_NONE) d->PathFillConvex(color);
                else d->PathStroke(color, w, ImDrawFlags_Closed);
            } else {
                d->PathStroke(color, w);
                d->AddCircleFilled(first, w / 2, color, 8);
                d->AddCircleFilled(last, w / 2, color, 8);
            }
        }
}

void text(ImDrawList* d, ImFont* f, float size, ImVec2 p, ImVec4 c, const char* t, const char* end) {
    d->AddText(f, size * 1.21f, {std::round(p.x), std::round(p.y)}, col(c), t, end);
}
ImVec2 textSize(ImFont* f, float size, const char* t, float wrap) { return f->CalcTextSizeA(size * 1.21f, FLT_MAX, wrap, t, shownEnd(t)); }

void textFit(ImDrawList* d, ImFont* f, float size, ImVec2 p, float width, ImVec4 c, const std::string& t) {
    if (textSize(f, size, t.c_str()).x <= width) return text(d, f, size, p, c, t.c_str());
    std::string s = t;
    while (!s.empty() && textSize(f, size, (s + "...").c_str()).x > width) {
        while (!s.empty() && (s.back() & 0xC0) == 0x80) s.pop_back();
        if (!s.empty()) s.pop_back();
    }
    text(d, f, size, p, c, (s + "...").c_str());
}

void glow(ImDrawList* d, ImVec2 a, ImVec2 b, float rounding, float reach, ImVec4 c) {
    const int n = 10;
    float w = reach / n;
    for (int i = 0; i < n; ++i) {
        float t = (float(i) + 0.5f) / n, o = t * reach;
        d->AddRect({a.x - o, a.y - o}, {b.x + o, b.y + o}, col(alpha(c, (1 - t) * (1 - t))), rounding + o, w + 1);
    }
}

void tip(const char* t) {
    if (!t || !ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) return;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em(0.7f), em(0.5f)});
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(em(24));
    ImGui::TextUnformatted(t);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
    ImGui::PopStyleVar();
}

namespace {
void paint(ImDrawList* d, const Frame& f, Tone k, bool enabled) {
    const Theme& t = theme();
    float r = round();
    if (k == Tone::Main && enabled) {
        if (f.hover > 0) glow(d, f.a, f.b, r, em(0.9f), alpha(t.light, 0.35f * f.hover));
        int from = d->VtxBuffer.Size;
        d->AddRectFilled(f.a, f.b, IM_COL32_WHITE, r);
        shade(d, from, f.a, {f.b.x, f.a.y}, t.button, t.kompas ? mix(t.button, violet, 0.3f + 0.15f * f.hover) : mix(t.button, on(t.button), 0.12f * f.hover));
    } else if (k == Tone::Chosen && enabled) {
        glow(d, f.a, f.b, r, em(0.6f), alpha(t.pick, t.dark ? 0.3f : 0.2f));
        d->AddRectFilled(f.a, f.b, col(mix(t.pick, white, 0.12f * f.hover)), r);
    } else {
        ImVec4 base = t.dark ? mix(t.card, white, 0.05f) : mix(t.card, ink, 0.03f);
        d->AddRectFilled(f.a, f.b, col(mix(base, t.mark, 0.13f * f.hover)), r);
        d->AddRect(f.a, f.b, col(mix(t.line, k == Tone::Danger ? rgb(0xE5484D) : t.mark, enabled ? f.hover : 0)), r, std::max(1.f, em(0.08f)));
    }
}
ImVec4 onTone(Tone k, bool enabled) {
    if (!enabled) return alpha(theme().text, 0.45f);
    return k == Tone::Main ? ui::on(theme().button) : k == Tone::Chosen ? ui::on(theme().pick) : theme().text;
}
} // namespace

bool button(const char* id, const char* label, Icon i, float width, Tone k, bool enabled, float height) {
    const Theme& t = theme();
    float h = height > 0 ? height : controlH(), size = em(), is = em(1.25f);
    ImVec2 ts = textSize(semibold, size, label);
    float inner = ts.x + (i == Icon::None ? 0 : is + em(0.55f));
    float w = width < 0 ? room() : width > 0 ? width : std::round(inner + em(2));
    Frame f = frame(id, w, h, enabled);
    auto* d = ImGui::GetWindowDrawList();
    paint(d, f, k, enabled);
    focusRing(d, f.a, f.b);
    float x = f.a.x + std::max(em(0.6f), (w - inner) / 2), cy = (f.a.y + f.b.y) / 2;
    ImVec4 c = onTone(k, enabled);
    if (i != Icon::None) {
        ImVec4 ic = k == Tone::Main || k == Tone::Chosen || !enabled ? c : k == Tone::Danger ? rgb(0xE5484D) : t.mark;
        icon(d, i, {x + is / 2, cy}, is, col(ic));
        x += is + em(0.55f);
    }
    textFit(d, semibold, size, {x, cy - ts.y / 2}, f.b.x - em(0.4f) - x, c, std::string(label, shownEnd(label)));
    return f.pressed;
}

bool iconButton(const char* id, Icon i, const char* help, Tone k, bool enabled) {
    float h = controlH();
    Frame f = frame(id, h, h, enabled);
    auto* d = ImGui::GetWindowDrawList();
    paint(d, f, k, enabled);
    focusRing(d, f.a, f.b);
    icon(d, i, {(f.a.x + f.b.x) / 2, (f.a.y + f.b.y) / 2}, em(1.25f),
         col(k == Tone::Main || k == Tone::Chosen || !enabled ? onTone(k, enabled) : k == Tone::Danger ? rgb(0xE5484D) : theme().mark));
    tip(help);
    return f.pressed;
}

// ---- cards ----

float room() { return roomWidth > 0 ? roomWidth : ImGui::GetContentRegionAvail().x; }

namespace {
std::vector<float> rooms; // popups are as wide as themselves, not as the card they were opened from
void enter() { rooms.push_back(roomWidth), roomWidth = 0; }
void leave() { roomWidth = rooms.back(), rooms.pop_back(); }
} // namespace

bool beginDialog(const char* id, float width) {
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5f, 0.5f});
    ImGui::SetNextWindowSize({width, 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em(1.6f), em(1.5f)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, em(1));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, std::max(1.f, em(0.1f)));
    ImGui::PushStyleColor(ImGuiCol_Border, theme().mark);
    bool open = ImGui::BeginPopupModal(id, nullptr, ImGuiWindowFlags_NoDecoration);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    if (open) enter();
    return open;
}
void endDialog() {
    leave();
    ImGui::EndPopup();
}

Row::Row(const char* id, int columns) : id_(ImGui::GetID(id)), columns_(columns) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    x_ = p.x, y_ = p.y, width_ = ImGui::GetContentRegionAvail().x;
    height_ = ImGui::GetStateStorage()->GetFloat(id_, em(10));
}

void Row::card(const char* title, Icon i, int span) {
    end();
    const Theme& t = theme();
    float g = gapSize(), one = (width_ - g * float(columns_ - 1)) / float(columns_), pad = em(1.1f), head = em(2.9f);
    cardX_ = std::round(x_ + (one + g) * float(at_));
    cardW_ = std::round(one * float(span) + g * float(span - 1));
    at_ += span, open_ = true;
    ImVec2 a{cardX_, y_}, b{cardX_ + cardW_, y_ + height_};
    auto* d = ImGui::GetWindowDrawList();
    float r = em(1);
    d->AddRectFilled(a, b, col(t.card), r);
    d->AddRectFilled(a, {b.x, a.y + head}, col(t.dark ? (t.kompas ? rgb(0x2C1F3F) : mix(t.card, white, 0.06f)) : mix(t.card, ink, 0.045f)), r, ImDrawFlags_RoundTop);
    d->AddLine({a.x, a.y + head}, {b.x, a.y + head}, col(t.line));
    d->AddRect(a, b, col(t.line), r, std::max(1.f, em(0.07f)));
    icon(d, i, {a.x + pad + em(0.65f), a.y + head / 2}, em(1.3f), col(t.mark));
    textFit(d, bold, em(1.05f), {a.x + pad + em(1.9f), a.y + (head - em(1.05f) * 1.21f) / 2}, cardW_ - pad * 2 - em(1.9f), t.text, std::string(title, shownEnd(title)));
    ImGui::SetCursorScreenPos({a.x + pad, a.y + head + pad});
    ImGui::PushID(title);
    ImGui::BeginGroup();
    roomWidth = cardW_ - pad * 2;
}

void Row::end() {
    if (!open_) return;
    open_ = false;
    ImGui::EndGroup();
    ImGui::PopID();
    roomWidth = 0;
    most_ = std::max(most_, ImGui::GetItemRectMax().y - y_ + em(1.1f));
}

Row::~Row() {
    end();
    ImGui::GetStateStorage()->SetFloat(id_, std::ceil(most_));
    ImGui::SetCursorScreenPos({x_, y_});
    ImGui::Dummy({width_, std::ceil(most_)});
}

// ---- controls ----

void gap(float ems) { ImGui::Dummy({1, std::max(0.f, em(ems))}); }
void same() { ImGui::SameLine(0, gapSize()); }

void label(const char* t, const char* right) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    auto* d = ImGui::GetWindowDrawList();
    text(d, semibold, em(), p, theme().text, t, shownEnd(t));
    if (right) text(d, semibold, em(), {p.x + room() - textSize(semibold, em(), right).x, p.y}, theme().text, right);
    ImGui::Dummy({room(), em(1.1f)});
}

void note(const char* t) {
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImVec2 s = textSize(regular, em(0.92f), t, room());
    ImGui::GetWindowDrawList()->AddText(regular, em(0.92f) * 1.21f, p, col(theme().text2), t, nullptr, room());
    ImGui::Dummy({room(), s.y});
}

bool toggle(const char* t, bool* v, const char* help) {
    const Theme& th = theme();
    float w = room(), sw = em(2.7f), sh = em(1.5f), tw = w - sw - em(0.8f);
    ImVec2 ts = textSize(semibold, em(), t, tw), hs = help ? textSize(regular, em(0.92f), help, tw) : ImVec2{};
    float h = std::max(std::round(em(1.9f)), ts.y + (help ? hs.y + em(0.2f) : 0));
    Frame f = frame(t, w, h);
    if (f.pressed) *v = !*v;
    ImGui::PushID(t);
    float on = glide(ImGui::GetID("on"), *v, 14);
    ImGui::PopID();
    auto* d = ImGui::GetWindowDrawList();
    float y = f.a.y + (help ? 0 : (h - ts.y) / 2);
    d->AddText(semibold, em() * 1.21f, {f.a.x, std::round(y)}, col(th.text), t, shownEnd(t), tw);
    if (help) d->AddText(regular, em(0.92f) * 1.21f, {f.a.x, std::round(y + ts.y + em(0.2f))}, col(th.text2), help, nullptr, tw);
    ImVec2 a{f.b.x - sw, f.a.y + (help ? em(0.1f) : (h - sh) / 2)}, b{f.b.x, a.y + sh};
    ImVec4 off = th.dark ? mix(th.card, white, 0.18f) : mix(white, ink, 0.4f);
    if (on > 0 && th.dark) glow(d, a, b, sh / 2, em(0.45f), alpha(th.mark, 0.3f * on));
    d->AddRectFilled(a, b, col(mix(off, th.mark, on)), sh / 2);
    float k = sh / 2 - em(0.2f);
    d->AddCircleFilled({a.x + sh / 2 + (sw - sh) * on, (a.y + b.y) / 2}, k + em(0.05f) * f.hover, col(mix(white, ui::on(th.mark), on)), 32);
    focusRing(d, f.a, f.b);
    return f.pressed;
}

bool slider(const char* t, int* v, int min, int max, const char* unitName) {
    const Theme& th = theme();
    std::string shown = std::to_string(*v) + unitName;
    label(t, shown.c_str());
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - em(0.45f));
    ImGui::PushID(t);
    ImGui::SetNextItemWidth(room());
    ImVec2 a = ImGui::GetCursorScreenPos();
    float h = std::round(em(1.5f));
    // ImGui does the work (dragging, arrow keys, typing with Ctrl + click); only the look is ours.
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {em(0.3f), (h - ImGui::GetStyle().FontSizeBase) / 2});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, em(1.3f));
    bool typing = ImGui::TempInputIsActive(ImGui::GetID("##s"));
    if (!typing)
        for (auto c : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab, ImGuiCol_SliderGrabActive}) ImGui::PushStyleColor(c, ImVec4{});
    bool changed = ImGui::SliderInt("##s", v, min, max, "", ImGuiSliderFlags_AlwaysClamp);
    if (!typing) ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(3);
    float hover = glide(ImGui::GetItemID(), ImGui::IsItemHovered() || ImGui::IsItemActive());
    if (!typing) {
        auto* d = ImGui::GetWindowDrawList();
        float r = em(0.65f), x0 = a.x + r, x1 = a.x + room() - r, y = a.y + h / 2;
        float x = x0 + (x1 - x0) * std::clamp(float(*v - min) / float(std::max(1, max - min)), 0.f, 1.f), half = em(0.2f);
        d->AddRectFilled({a.x, y - half}, {a.x + room(), y + half}, col(th.dark ? mix(th.card, white, 0.2f) : mix(white, ink, 0.2f)), half);
        d->AddRectFilled({a.x, y - half}, {x, y + half}, col(th.mark), half);
        if (hover > 0) d->AddCircleFilled({x, y}, r + em(0.4f) * hover, col(alpha(th.light, 0.25f * hover)), 32);
        d->AddCircleFilled({x, y}, r, col(th.mark), 32);
        d->AddCircleFilled({x, y}, r - em(0.22f), col(th.field), 32);
    }
    ImGui::PopID();
    return changed;
}

bool segments(const char* id, int* v, std::initializer_list<const char*> names) {
    const Theme& th = theme();
    bool changed = false;
    int i = 0, n = int(names.size());
    float g = em(0.5f), full = room(), w = (full - g * float(n - 1)) / float(n);
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    for (auto name : names) {
        ImGui::SetCursorScreenPos({std::round(p.x + float(i) * (w + g)), p.y});
        Frame f = frame(name, std::round(w), controlH());
        auto* d = ImGui::GetWindowDrawList();
        bool on = *v == i;
        ImVec4 base = th.dark ? mix(th.card, white, 0.05f) : mix(th.card, ink, 0.03f);
        d->AddRectFilled(f.a, f.b, col(on ? mix(th.card, th.pick, 0.26f) : mix(base, th.mark, 0.13f * f.hover)), round());
        d->AddRect(f.a, f.b, col(on ? th.pick : mix(th.line, th.mark, f.hover)), round(), em(on ? 0.13f : 0.08f));
        ImVec2 ts = textSize(semibold, em(), name);
        textFit(d, semibold, em(), {f.a.x + std::max(em(0.3f), (w - ts.x) / 2), f.a.y + (controlH() - ts.y) / 2}, w - em(0.5f), th.text, name);
        focusRing(d, f.a, f.b);
        if (f.pressed && !on) *v = i, changed = true;
        ++i;
    }
    ImGui::PopID();
    return changed;
}

bool color(const char* t, Color* c, float width) {
    const Theme& th = theme();
    float w = width > 0 ? width : room(), h = controlH();
    Frame f = frame(t, w, h);
    auto* d = ImGui::GetWindowDrawList();
    paint(d, f, Tone::Normal, true);
    float in = em(0.4f), s = h - in * 2;
    ImVec2 a{f.a.x + in, f.a.y + in};
    d->AddRectFilled(a, {a.x + s * 1.3f, a.y + s}, IM_COL32(c->r, c->g, c->b, 255), em(0.4f));
    d->AddRect(a, {a.x + s * 1.3f, a.y + s}, col(alpha(th.text, 0.5f)), em(0.4f));
    textFit(d, semibold, em(), {a.x + s * 1.3f + em(0.6f), f.a.y + (h - em(1.21f)) / 2}, f.b.x - a.x - s * 1.3f - em(1), th.text, std::string(t, shownEnd(t)));
    focusRing(d, f.a, f.b);
    ImGui::PushID(t);
    if (f.pressed) ImGui::OpenPopup("pick");
    bool changed = false;
    ImGui::SetNextWindowPos({f.a.x, f.b.y + em(0.3f)}, ImGuiCond_Appearing);
    if (ImGui::BeginPopup("pick")) {
        float v[3] = {c->r / 255.f, c->g / 255.f, c->b / 255.f};
        ImGui::SetNextItemWidth(em(17));
        if (ImGui::ColorPicker3("##p", v, ImGuiColorEditFlags_DisplayHex | ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_NoSmallPreview | ImGuiColorEditFlags_NoLabel)) {
            *c = {uint8_t(std::lround(v[0] * 255)), uint8_t(std::lround(v[1] * 255)), uint8_t(std::lround(v[2] * 255))};
            changed = true;
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();
    return changed;
}

bool input(const char* id, std::string* s, const char* hint, Icon i, float width) {
    float w = width > 0 ? width : room();
    ImVec2 a = ImGui::GetCursorScreenPos();
    ImVec2 pad = ImGui::GetStyle().FramePadding;
    if (i != Icon::None) ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {em(2.4f), pad.y});
    ImGui::SetNextItemWidth(w);
    ImGui::PushID(id);
    bool changed = ImGui::InputTextWithHint("##i", hint ? hint : "", s);
    ImGui::PopID();
    if (i != Icon::None) {
        ImGui::PopStyleVar();
        icon(ImGui::GetWindowDrawList(), i, {a.x + em(1.3f), a.y + controlH() / 2}, em(1.2f), col(theme().mark));
    }
    if (ImGui::IsItemActive()) ImGui::GetWindowDrawList()->AddRect(a, {a.x + w, a.y + controlH()}, col(theme().mark), round(), em(0.13f));
    return changed;
}

bool number(const char* id, const char* prefix, int* v, float width) {
    ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    ImGui::SetNextItemWidth(width);
    bool typing = ImGui::TempInputIsActive(ImGui::GetID("##n"));
    bool changed = ImGui::DragInt("##n", v, 1, 0, 0, typing ? "%d" : "");
    if (typing) ImGui::GetWindowDrawList()->AddRect(a, {a.x + width, a.y + controlH()}, col(theme().mark), round(), em(0.13f));
    ImGui::PopID();
    if (!typing) {
        auto* d = ImGui::GetWindowDrawList();
        float y = a.y + (controlH() - em(1.21f)) / 2;
        std::string n = std::to_string(*v);
        text(d, regular, em(), {a.x + em(0.8f), y}, theme().text2, prefix);
        text(d, semibold, em(), {a.x + width - em(0.8f) - textSize(semibold, em(), n.c_str()).x, y}, theme().text, n.c_str());
        tip("Drag sideways, or double-click to type a number.");
    }
    return changed;
}

bool beginCombo(const char* id, const std::string& shown, float width, Icon i) {
    const Theme& th = theme();
    float w = width > 0 ? width : room(), h = controlH();
    Frame f = frame(id, w, h);
    auto* d = ImGui::GetWindowDrawList();
    d->AddRectFilled(f.a, f.b, col(mix(th.field, th.mark, 0.08f * f.hover)), round());
    d->AddRect(f.a, f.b, col(mix(th.line, th.mark, f.hover)), round(), std::max(1.f, em(0.08f)));
    float x = f.a.x + em(0.8f);
    if (i != Icon::None) icon(d, i, {x + em(0.6f), (f.a.y + f.b.y) / 2}, em(1.2f), col(th.mark)), x += em(1.7f);
    textFit(d, semibold, em(), {x, f.a.y + (h - em(1.21f)) / 2}, f.b.x - em(2.1f) - x, th.text, shown);
    icon(d, Icon::Down, {f.b.x - em(1.2f), (f.a.y + f.b.y) / 2}, em(1.15f), col(th.text), 2.4f);
    focusRing(d, f.a, f.b);
    ImGui::PushID(id);
    if (f.pressed) ImGui::OpenPopup("list");
    ImGui::SetNextWindowPos({f.a.x, f.b.y + em(0.3f)}, ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints({w, 0}, {std::max(w, em(22)), em(22)});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em(0.4f), em(0.4f)});
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {em(0.4f), em(0.2f)});
    if (ImGui::BeginPopup("list")) return enter(), true;
    ImGui::PopStyleVar(2);
    ImGui::PopID();
    return false;
}
bool option(const char* t, bool chosen) {
    ImVec2 a = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, h = em(2.1f);
    ImGui::PushID(t);
    bool hit = ImGui::Selectable("##o", chosen, 0, {w, h});
    ImGui::PopID();
    if (chosen && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY();
    textFit(ImGui::GetWindowDrawList(), chosen ? semibold : regular, em(), {a.x + em(0.6f), a.y + (h - em(1.21f)) / 2}, w - em(1), theme().text, std::string(t, shownEnd(t)));
    return hit;
}
void endCombo() {
    leave();
    ImGui::EndPopup();
    ImGui::PopStyleVar(2);
    ImGui::PopID();
}

} // namespace kk::ui
