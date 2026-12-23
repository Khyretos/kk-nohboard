// The control panel: header, preview, tabs and the questions on top of it.
#include "app.h"
#include "assets.h"
#include "ui.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>

namespace kk {
using namespace ui;

namespace {

// Soft coloured light behind the page, as on the website.
void light(ImDrawList* d, ImVec2 c, float r, ImVec4 v) {
    const int n = 40;
    int from = d->VtxBuffer.Size;
    ImVec2 uv = d->_Data->TexUvWhitePixel;
    const float rings[] = {0.33f, 0.66f, 1};
    const float strength[] = {0.55f, 0.16f, 0};
    d->PrimReserve(n * 15, 1 + n * 3);
    d->PrimWriteVtx(c, uv, col(v));
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < n; ++i) {
            float a = 6.2831853f * float(i) / n;
            d->PrimWriteVtx({c.x + std::cos(a) * r * rings[k], c.y + std::sin(a) * r * rings[k]}, uv, col(alpha(v, strength[k])));
        }
    auto idx = [&](int k, int i) { return ImDrawIdx(from + 1 + k * n + i % n); };
    for (int i = 0; i < n; ++i) {
        d->PrimWriteIdx(ImDrawIdx(from)), d->PrimWriteIdx(idx(0, i)), d->PrimWriteIdx(idx(0, i + 1));
        for (int k = 0; k < 2; ++k) {
            d->PrimWriteIdx(idx(k, i)), d->PrimWriteIdx(idx(k + 1, i)), d->PrimWriteIdx(idx(k + 1, i + 1));
            d->PrimWriteIdx(idx(k, i)), d->PrimWriteIdx(idx(k + 1, i + 1)), d->PrimWriteIdx(idx(k, i + 1));
        }
    }
}

void backdrop(ImVec2 size) {
    if (!theme().kompas) return;
    auto* d = ImGui::GetBackgroundDrawList();
    float t = float(ui::time()) * 0.25f, w = size.x, h = size.y, k = theme().dark ? 1.f : 0.55f;
    light(d, {w * (0.82f + 0.05f * std::sin(t)), h * (0.02f + 0.05f * std::cos(t * 0.8f))}, w * 0.5f, alpha(violet, 0.20f * k));
    light(d, {w * (0.08f + 0.05f * std::cos(t * 0.7f)), h * (0.98f + 0.04f * std::sin(t))}, w * 0.42f, alpha(pink, 0.13f * k));
    light(d, {w * (0.5f + 0.08f * std::sin(t * 0.6f)), h * 0.55f}, w * 0.3f, alpha(orange, 0.06f * k));
}

// A dot with a ring that keeps growing out of it.
void pulse(ImDrawList* d, ImVec2 c, float r, ImVec4 color) {
    float t = float(std::fmod(ui::time(), 1.6) / 1.6);
    if (animations) d->AddCircle(c, r * (1 + t * 1.6f), col(alpha(color, (1 - t) * 0.8f)), 24, em(0.13f));
    d->AddCircleFilled(c, r, col(color), 24);
}

void header(App& a, float width) {
    const Theme& t = theme();
    auto* d = ImGui::GetWindowDrawList();
    float h = em(4), pad = em(1.6f), bh = em(2.6f);
    d->AddRectFilled({0, 0}, {width, h}, col(t.dark ? alpha(t.bg, 0.72f) : white));
    d->AddLine({0, h}, {width, h}, col(t.line));
    float s = em(2.4f);
    Bytes b = asset(Asset::Icon);
    if (auto* icon = a.panel->images->svg("icon", {reinterpret_cast<const char*>(b.data), b.size}, int(s * a.panel->px)))
        d->AddImage(ImTextureID(intptr_t(icon)), {pad, (h - s) / 2}, {pad + s, (h + s) / 2});
    float x = pad + s + em(0.8f), size = em(1.35f);
    text(d, bold, size, {x, (h - size * 1.21f) / 2}, t.text, "KK NohBoard");
    x += textSize(bold, size, "KK NohBoard").x + em(1.2f);

    InputStatus st = a.input.status();
    bool shot = !a.options.shot.empty();
    const char* words = shot || st.level == InputStatus::Working ? "Watching your keys" : st.level == InputStatus::Starting ? "Starting"
                        : st.level == InputStatus::Limited ? "Sees only some programs" : "Can't see your keys yet";
    bool good = shot || st.level <= InputStatus::Working;
    float pw = textSize(semibold, em(), words).x + em(3.15f), py = (h - em(2)) / 2;
    d->AddRectFilled({x, py}, {x + pw, py + em(2)}, col(t.dark ? t.band : mix(white, ink, 0.05f)), em(1));
    d->AddRect({x, py}, {x + pw, py + em(2)}, col(t.line), em(1));
    pulse(d, {x + em(1.15f), h / 2}, em(0.3f), good ? t.mark : ImVec4{0.9f, 0.28f, 0.3f, 1});
    text(d, semibold, em(), {x + em(2.15f), (h - em(1.21f)) / 2}, t.text, words);

    float right = width - pad, y = (h - bh) / 2;
    const char* label = a.settings.prompts ? "Key prompts on" : "Key prompts off";
    float bw = em(11);
    ImGui::SetCursorScreenPos({right - bw - 3 * (bh + gapSize()), y});
    if (button("prompts", label, Icon::Prompt, bw, a.settings.prompts ? Tone::Chosen : Tone::Normal))
        a.settings.prompts = !a.settings.prompts, a.applyPrompts(), a.settingsChanged();
    tip("Shows shortcuts such as Ctrl + S large on the screen while you press them. Made for tutorials.");
    same();
    if (iconButton("shown", a.boardShown() ? Icon::Eye : Icon::EyeOff, a.boardShown() ? "Hide the keyboard" : "Show the keyboard", a.boardShown() ? Tone::Normal : Tone::Chosen))
        a.showBoard(!a.boardShown());
    same();
    if (iconButton("theme", Icon::Theme, "Colours of this panel")) ImGui::OpenPopup("themes");
    ImGui::SetNextWindowPos({right - em(13), y + bh + em(0.4f)});
    ImGui::SetNextWindowSize({em(13), 0});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em(0.4f), em(0.4f)});
    if (ImGui::BeginPopup("themes")) {
        for (auto& o : themes())
            if (option(o.name, &o == &t)) {
                a.settings.theme = o.id;
                a.applyTheme();
                a.settingsChanged();
                if (a.settings.theme == "own") a.view = App::View::Settings;
                ImGui::CloseCurrentPopup();
            }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
    same();
    if (iconButton("quit", Icon::Quit, "Quit KK NohBoard (Ctrl + Q)")) a.quit();
}

void access(App& a) {
    InputStatus st = a.input.status();
    if (st.text.empty() || !a.options.shot.empty()) return;
    Row row("access", 1);
    row.card(st.level == InputStatus::Limited ? "Some programs are left out" : "KK NohBoard can't see your keys yet", Icon::Warning);
    note(st.text.c_str());
#ifdef __linux__
    if (st.level == InputStatus::NoDevices) return;
    static const char* command = "sudo usermod -aG input $USER";
    std::string shown = command;
    input("command", &shown, nullptr, Icon::Keyboard, room() - em(9) - gapSize());
    same();
    if (button("copy", "Copy", Icon::Copy, em(9), Tone::Main)) SDL_SetClipboardText(command), a.say("Copied. Paste it in a terminal.");
#elif defined(__APPLE__)
    if (button("open", "Open System Settings", Icon::Link, 0, Tone::Main))
        SDL_OpenURL("x-apple.systempreferences:com.apple.preference.security?Privacy_ListenEvent");
#endif
}

void checker(ImDrawList* d, ImVec2 a, ImVec2 b) {
    const Theme& t = theme();
    float s = em(0.9f);
    d->AddRectFilled(a, b, col(t.dark ? mix(t.bg, white, 0.05f) : white));
    ImU32 c = col(t.dark ? mix(t.bg, white, 0.13f) : mix(white, ink, 0.12f));
    d->PushClipRect(a, b, true);
    for (int j = 0; a.y + s * float(j) < b.y; ++j)
        for (int i = j % 2; a.x + s * float(i) < b.x; i += 2)
            d->AddRectFilled({a.x + s * float(i), a.y + s * float(j)}, {a.x + s * float(i + 1), a.y + s * float(j + 1)}, c);
    d->PopClipRect();
}

void preview(App& a, float height) {
    const Theme& t = theme();
    auto* d = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x, foot = em(3), r = em(1), pad = em(0.9f);
    ImVec2 b{p.x + w, p.y + height};
    float breath = animations ? 0.5f + 0.5f * std::sin(float(ui::time()) * 1.8f) : 0.5f;
    glow(d, p, b, r, em(1.9f), alpha(t.light, (t.dark ? 0.12f : 0.05f) + 0.08f * breath + 0.12f * a.energy));
    d->AddRectFilled(p, b, col(t.card), r);
    ImVec2 ca{p.x, p.y}, cb{b.x, b.y - foot};
    d->AddRectFilled(ca, cb, col(t.dark ? t.field : mix(white, ink, 0.04f)), r, ImDrawFlags_RoundTop);

    const Layout& l = a.doc.layout;
    float room = std::max(10.f, w - pad * 2), high = std::max(10.f, cb.y - ca.y - pad * 2);
    float scale = std::min({room / float(l.width), high / float(l.height), 2.5f});
    ImVec2 at{std::round(ca.x + (w - float(l.width) * scale) / 2), std::round(ca.y + (cb.y - ca.y - float(l.height) * scale) / 2)};
    ImVec2 end{at.x + float(l.width) * scale, at.y + float(l.height) * scale};
    if (a.settings.background == Settings::Transparent) checker(d, at, end);
    if (a.settings.background == Settings::OwnColor) d->AddRectFilled(at, end, IM_COL32(a.settings.ownColor.r, a.settings.ownColor.g, a.settings.ownColor.b, 255));
    BoardView v = a.boardView(&a.state);
    v.at = at, v.scale = scale;
    d->PushClipRect(ca, cb, true);
    drawBoard(d, *a.panel, v);
    // Pressed keys give light in the panel; the keyboard window only shows its own style.
    if (animations)
        for (auto& e : l.elements)
            if (e.kind != kk::Kind::MouseSpeed && a.state.pressed(e, l)) {
                Rect q = e.bounds();
                glow(d, v.scale > 0 ? ImVec2{at.x + float(q.x) * scale, at.y + float(q.y) * scale} : at,
                     {at.x + float(q.x + q.w) * scale, at.y + float(q.y + q.h) * scale}, 0, em(0.9f), alpha(pink, 0.5f));
            }
    editCanvas(a, at, scale, a.view == App::View::Edit);
    d->PopClipRect();

    d->AddLine({p.x, cb.y}, {b.x, cb.y}, col(t.line));
    d->AddRect(p, b, col(t.mark), r, std::max(1.f, em(0.1f)));

    float cy = b.y - foot / 2, ty = cy - em(1.21f) / 2;
    pulse(d, {p.x + em(1.5f), cy}, em(0.32f), t.mark);
    float x = p.x + em(2.6f);
    text(d, bold, em(), {x, ty}, t.text, "Live");
    x += textSize(bold, em(), "Live").x + em(0.9f);
    d->AddLine({x, cy - em(0.6f)}, {x, cy + em(0.6f)}, col(t.line));
    x += em(0.9f);
    std::string name = a.doc.keyboard + "  \xC2\xB7  " + (a.doc.styleName.empty() ? "Default style" : a.doc.styleName) + (a.doc.changed() ? "  \xC2\xB7  not saved yet" : "");
    float bars = em(15);
    textFit(d, regular, em(), {x, ty}, b.x - em(1.4f) - bars - em(1) - x, t.text, name);
    // Moves along with how busy the keys are. It says nothing about which keys.
    int n = 26;
    float bw = em(0.22f), step = bars / float(n);
    for (int i = 0; i < n; ++i) {
        float f = float(i) / float(n - 1), wave = 0.5f + 0.5f * std::sin(float(ui::time()) * 5 + f * 9) * std::sin(float(ui::time()) * 2.3f + f * 23);
        float hh = em(0.12f) + (foot * 0.33f) * std::sin(f * 3.14159f) * (0.12f + 0.88f * a.energy) * wave;
        float bx = b.x - em(1.4f) - bars + step * float(i);
        d->AddRectFilled({bx, cy - hh}, {bx + bw, cy + hh}, col(alpha(t.mark, 0.35f + 0.65f * std::sin(f * 3.14159f))), bw / 2);
    }
    ImGui::SetCursorScreenPos({p.x, b.y});
    ImGui::Dummy({w, 0});
}

void tabs(App& a) {
    static const struct {
        const char* name;
        Icon icon;
        App::View view;
    } all[] = {{"Layouts", Icon::Layouts, App::View::Layouts}, {"Look", Icon::Palette, App::View::Look}, {"Edit", Icon::Pencil, App::View::Edit}, {"Settings", Icon::Settings, App::View::Settings}};
    float g = gapSize(), full = ImGui::GetContentRegionAvail().x, w = (full - g * 3) / 4;
    ImVec2 p = ImGui::GetCursorScreenPos();
    for (int i = 0; i < 4; ++i) {
        ImGui::SetCursorScreenPos({std::round(p.x + float(i) * (w + g)), p.y});
        if (button(all[i].name, all[i].name, all[i].icon, std::round(p.x + float(i + 1) * (w + g) - g) - std::round(p.x + float(i) * (w + g)),
                   a.view == all[i].view ? Tone::Chosen : Tone::Normal, true, em(3)))
            a.view = all[i].view;
    }
}

void questions(App& a) {
    if (a.pending && !ImGui::IsPopupOpen("unsaved")) ImGui::OpenPopup("unsaved");
    if (beginDialog("unsaved", em(34))) {
        label("Save your changes first?");
        note(("\"" + a.doc.keyboard + "\" has changes that aren't saved yet.").c_str());
        gap(0.3f);
        float w = (room() - gapSize() * 2) / 3;
        int answer = button("save", "Save", Icon::Save, w, Tone::Main) ? 1 : 0;
        same();
        if (button("drop", "Don't save", Icon::Trash, w)) answer = 2;
        same();
        if (button("stay", "Go back", Icon::Close, w) || ImGui::IsKeyPressed(ImGuiKey_Escape)) answer = 3;
        if (answer) ImGui::CloseCurrentPopup();
        if (answer == 3) a.pending.reset();
        else if (answer) a.answer(answer == 1);
        endDialog();
    }
}

void toast(App& a, ImVec2 size) {
    double left = a.messageUntil - double(a.clock()) / 1000;
    if (a.message.empty() || left <= 0) return;
    const Theme& t = theme();
    auto* d = ImGui::GetForegroundDrawList();
    float o = std::min(1.f, float(left) * 3), wrap = std::min(size.x - em(8), em(44));
    ImVec2 s = textSize(semibold, em(), a.message.c_str(), wrap);
    ImVec2 q{(size.x - s.x) / 2, size.y - em(3.2f) - s.y};
    ImVec2 p0{q.x - em(1.4f), q.y - em(0.8f)}, p1{q.x + s.x + em(1.4f), q.y + s.y + em(0.8f)};
    glow(d, p0, p1, em(1), em(1.2f), alpha(theme().pick, 0.3f * o));
    d->AddRectFilled(p0, p1, col(alpha(t.card, o)), em(1));
    d->AddRect(p0, p1, col(alpha(theme().pick, o)), em(1), em(0.13f));
    d->AddText(semibold, em(1.21f), q, col(alpha(t.text, o)), a.message.c_str(), nullptr, wrap);
}

} // namespace

void App::drawPanel() {
    ui::begin(panel->scale());
    ImVec2 size = ImGui::GetIO().DisplaySize;
    backdrop(size);
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
    ImGui::Begin("panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    header(*this, size.x);

    float pad = em(1.6f), top = em(4) + pad;
    ImGui::SetCursorScreenPos({pad, top});
    float w = size.x - pad * 2, left = size.y - top;
    // The preview is as high as the keyboard needs, but always leaves room for what is below it.
    float want = (w - em(1.8f)) * float(doc.layout.height) / float(doc.layout.width) + em(4.8f);
    float most = left * (view == View::Edit ? 0.52f : 0.42f);
    ImGui::BeginChild("top", {w + pad, 0}, 0, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground);
    ImGui::PushClipRect({0, 0}, size, false); // the light around the preview
    ImGui::BeginGroup();
    ImGui::PushItemWidth(w);
    {
        ImVec2 save = ImGui::GetCurrentWindow()->WorkRect.Max;
        ImGui::GetCurrentWindow()->WorkRect.Max.x -= pad, ImGui::GetCurrentWindow()->ContentRegionRect.Max.x -= pad;
        preview(*this, std::clamp(want, em(10), std::max(em(10), most)));
        gap(0.1f);
        tabs(*this);
        ImGui::GetCurrentWindow()->WorkRect.Max = save, ImGui::GetCurrentWindow()->ContentRegionRect.Max.x += pad;
    }
    ImGui::PopItemWidth();
    ImGui::EndGroup();
    ImGui::PopClipRect();
    gap(0.1f);

    ImGui::BeginChild("page", {w + pad - em(0.3f), 0}, 0, ImGuiWindowFlags_NoBackground);
    {
        // The scroll bar lives in the margin, so the cards end where the preview ends.
        auto* win = ImGui::GetCurrentWindow();
        win->WorkRect.Max.x = win->ContentRegionRect.Max.x = pad + w;
        access(*this);
        switch (view) {
        case View::Layouts: pageLayouts(*this); break;
        case View::Look: pageLook(*this); break;
        case View::Edit: pageEdit(*this); break;
        case View::Settings: pageSettings(*this); break;
        }
        gap(1);
    }
    ImGui::EndChild();
    ImGui::EndChild();
    questions(*this);
    toast(*this, size);
    ImGui::End();

    auto& io = ImGui::GetIO();
    if (!io.WantTextInput && io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_Z)) io.KeyShift ? redo() : undo();
        if (ImGui::IsKeyPressed(ImGuiKey_Y)) redo();
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false) && record == Record::None) quit();
        if (ImGui::IsKeyPressed(ImGuiKey_S) && doc.changed()) save();
    }
}

} // namespace kk
