// The layout editor: the preview becomes the drawing table, the controls are below it.
#include "app.h"
#include "ui.h"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace kk {
using namespace ui;

bool nameDialog(App& a, const char* id, const char* title, const char* confirm, std::string* name, std::string* folder, bool* everywhere);

namespace {

bool cornerPoints = false;
int snapTo = 5;
enum Grab { Nothing, Whole, Corner, Side };
struct Drag {
    Grab what = Nothing;
    int index = 0; // corner: which point; side: bits 1 left, 2 right, 4 top, 8 bottom
    ImVec2 from;
    Element start;
    bool moved = false;
} drag;

int snapped(float v) {
    int s = ImGui::GetIO().KeyAlt ? 1 : std::max(1, snapTo);
    return int(std::lround(v / float(s))) * s;
}

Element* hitElement(Layout& l, Point p) {
    for (auto it = l.elements.rbegin(); it != l.elements.rend(); ++it)
        if (it->hit(p)) return &*it;
    return nullptr;
}

void add(App& a, kk::Kind kind) {
    Layout& l = a.doc.layout;
    Element e;
    e.id = l.nextId(), e.kind = kind;
    int s = 40;
    // In the first free place, from the top left.
    Point at{0, 0};
    for (int y = 0; y + s <= std::max(l.height, s); y += s)
        for (int x = 0; x + s <= l.width; x += s) {
            bool free = true;
            for (auto& o : l.elements) {
                Rect r = o.bounds();
                free &= r.x >= x + s || r.x + r.w <= x || r.y >= y + s || r.y + r.h <= y;
            }
            if (free) {
                at = {x, y};
                y = 1 << 28;
                break;
            }
        }
    if (kind == kk::Kind::MouseSpeed) e.radius = 40, e.center = {at.x + 40, at.y + 40};
    else {
        e.outline = {at, {at.x + s, at.y}, {at.x + s, at.y + s}, {at.x, at.y + s}};
        if (kind == kk::Kind::MouseButton) e.codes = {0}, e.text = "L";
        if (kind == kk::Kind::Scroll) e.codes = {0}, e.text = "\xE2\x86\x91";
        e.centerText();
    }
    l.elements.push_back(e);
    a.selected = e.id;
    a.touched(true, false);
    if (kind == kk::Kind::Key) a.record = App::Record::Element, a.recorded.clear();
}

void duplicate(App& a, Element e) {
    int old = e.id;
    e.id = a.doc.layout.nextId();
    e.move(snapTo * 2, snapTo * 2);
    a.doc.layout.elements.push_back(e);
    if (auto it = a.doc.style.keys.find(old); it != a.doc.style.keys.end()) a.doc.style.keys[e.id] = it->second;
    if (auto it = a.doc.style.mice.find(old); it != a.doc.style.mice.end()) a.doc.style.mice[e.id] = it->second;
    a.selected = e.id;
    a.touched(true, a.doc.style.keys.contains(old));
}

void remove(App& a) {
    int id = a.selected;
    std::erase_if(a.doc.layout.elements, [&](auto& e) { return e.id == id; });
    // A style for every keyboard may have it for a key of another one.
    bool style = !a.doc.globalStyle && a.doc.style.keys.erase(id) + a.doc.style.mice.erase(id) > 0;
    a.selected = -1;
    a.touched(true, style);
}

enum class Stack { Back, Lower, Higher, Front };
void restack(App& a, Stack to) {
    auto& v = a.doc.layout.elements;
    auto it = std::find_if(v.begin(), v.end(), [&](auto& e) { return e.id == a.selected; });
    if (it == v.end()) return;
    if (to == Stack::Front) std::rotate(it, it + 1, v.end());
    else if (to == Stack::Back) std::rotate(v.begin(), it, it + 1);
    else if (to == Stack::Higher && it + 1 != v.end()) std::iter_swap(it, it + 1);
    else if (to == Stack::Lower && it != v.begin()) std::iter_swap(it, it - 1);
    a.touched(true, false);
}

// The numbers of the keys, typed by hand: for a key that your own keyboard doesn't have, and for more
// than one key or another order.
bool codeNumbers(std::vector<int>* codes) {
    static std::string text;
    static bool typing = false;
    if (!typing) {
        text.clear();
        for (int c : *codes) text += (text.empty() ? "" : ", ") + std::to_string(c);
    }
    label("By number");
    bool changed = input("numbers", &text, "Such as 162, 75");
    typing = ImGui::IsItemActive();
    tip("For a key that your keyboard doesn't have. More than one: put a comma between them.");
    if (!changed) return false;
    codes->clear();
    int n = -1;
    for (char c : text + ",")
        if (c >= '0' && c <= '9') n = std::min(std::max(n, 0) * 10 + (c - '0'), 10000);
        else if (n >= 0) codes->push_back(n), n = -1;
    return true;
}

// Every corner with its place in numbers, in the order in which they are drawn.
bool cornerList(Element& e) {
    bool changed = false;
    auto& o = e.outline;
    float g = gapSize(), square = em(2.6f), w = (room() - 3 * (square + g) - g) / 2;
    for (size_t i = 0; i < o.size(); ++i) {
        ImGui::PushID(int(i));
        changed |= number("x", "X", &o[i].x, w), same();
        changed |= number("y", "Y", &o[i].y, w), same();
        if (iconButton("up", Icon::Up, "Earlier in the order", Tone::Normal, i > 0)) std::swap(o[i], o[i - 1]), changed = true;
        same();
        if (iconButton("down", Icon::Down, "Later in the order", Tone::Normal, i + 1 < o.size())) std::swap(o[i], o[i + 1]), changed = true;
        same();
        bool gone = iconButton("remove", Icon::Trash, "Remove this corner", Tone::Danger, o.size() > 3);
        ImGui::PopID();
        if (gone) {
            o.erase(o.begin() + long(i));
            return true;
        }
    }
    if (button("add", "Add a corner", Icon::Plus, -1)) { // halfway the last side
        Point p = o.empty() ? Point{0, 0} : o.back(), q = o.empty() ? p : o.front();
        o.push_back({(p.x + q.x) / 2, (p.y + q.y) / 2}), changed = true;
    }
    return changed;
}

} // namespace

void editCanvas(App& a, ImVec2 at, float k, bool editing) {
    Layout& l = a.doc.layout;
    if (!editing && a.view != App::View::Look) return;
    auto* d = ImGui::GetWindowDrawList();
    ImVec2 cursor = ImGui::GetCursorScreenPos();
    ImVec2 size{float(l.width) * k, float(l.height) * k};
    float margin = em(0.8f);
    ImGui::SetCursorScreenPos({at.x - margin, at.y - margin});
    ImGui::InvisibleButton("canvas", {size.x + margin * 2, size.y + margin * 2});
    bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    ImVec2 m = ImGui::GetIO().MousePos;
    ImVec2 u{(m.x - at.x) / k, (m.y - at.y) / k};
    Point p{int(std::lround(u.x)), int(std::lround(u.y))};
    auto to = [&](float x, float y) { return ImVec2{at.x + x * k, at.y + y * k}; };

    Element* sel = l.find(a.selected);
    if (!editing) {
        if (hovered && ImGui::IsMouseClicked(0)) {
            Element* e = hitElement(l, p);
            a.selected = e ? e->id : -1;
            a.onlySelected = e && e->kind != kk::Kind::MouseSpeed;
        }
        sel = l.find(a.selected);
        if (sel && a.onlySelected) elementPath(d, *sel, at, k), d->PathStroke(col(theme().pick), em(0.2f), ImDrawFlags_Closed);
        ImGui::SetCursorScreenPos(cursor);
        return;
    }

    d->AddRect(at, {at.x + size.x, at.y + size.y}, col(alpha(theme().text2, 0.5f)));
    float grip = em(0.42f);
    struct Handle {
        ImVec2 at;
        Grab what;
        int index;
    };
    std::vector<Handle> handles;
    if (sel) {
        Rect r = sel->bounds();
        if (cornerPoints && sel->kind != kk::Kind::MouseSpeed)
            for (size_t i = 0; i < sel->outline.size(); ++i) handles.push_back({to(float(sel->outline[i].x), float(sel->outline[i].y)), Corner, int(i)});
        else
            for (int y = 0; y < 3; ++y)
                for (int x = 0; x < 3; ++x)
                    if (x != 1 || y != 1) handles.push_back({to(float(r.x) + float(r.w * x) / 2, float(r.y) + float(r.h * y) / 2), Side, (x == 0) | (x == 2) << 1 | (y == 0) << 2 | (y == 2) << 3});
    }
    const Handle* over = nullptr;
    for (auto& h : handles)
        if (std::hypot(h.at.x - m.x, h.at.y - m.y) < em(0.75f)) over = &h;
    Element* under = hovered && !over ? hitElement(l, p) : nullptr;

    if (hovered && ImGui::IsMouseClicked(0)) {
        drag = {};
        if (over) drag.what = over->what, drag.index = over->index;
        else {
            // A key that lies under the picked one can only be reached when the picked one doesn't keep the click.
            if (!(sel && sel->hit(p) && under == sel)) a.selected = under ? under->id : -1, sel = l.find(a.selected);
            if (sel) drag.what = Whole;
        }
        if (sel) drag.start = *sel;
        drag.from = u;
    }
    if (sel && cornerPoints && sel->kind != kk::Kind::MouseSpeed && hovered) {
        if (over && ImGui::IsMouseClicked(1) && sel->outline.size() > 3) {
            sel->outline.erase(sel->outline.begin() + over->index);
            a.touched(true, false);
            over = nullptr;
        } else if (!over && ImGui::IsMouseDoubleClicked(0)) { // a new point on the nearest side
            float best = 1e9f;
            size_t where = 0;
            for (size_t i = 0; i < sel->outline.size(); ++i) {
                Point p0 = sel->outline[i], p1 = sel->outline[(i + 1) % sel->outline.size()];
                ImVec2 q = ImLineClosestPoint({float(p0.x), float(p0.y)}, {float(p1.x), float(p1.y)}, u);
                float far = std::hypot(q.x - u.x, q.y - u.y);
                if (far < best) best = far, where = i + 1;
            }
            sel->outline.insert(sel->outline.begin() + long(where), {snapped(u.x), snapped(u.y)});
            drag = {};
            a.touched(true, false);
        }
    }
    if (active && drag.what != Nothing && sel && ImGui::IsMouseDragging(0, em(0.2f))) {
        Element e = drag.start;
        float dx = u.x - drag.from.x, dy = u.y - drag.from.y;
        Rect r = e.bounds();
        if (drag.what == Whole) e.move(snapped(float(r.x) + dx) - r.x, snapped(float(r.y) + dy) - r.y);
        if (drag.what == Corner) e.outline[size_t(drag.index)] = {snapped(u.x), snapped(u.y)};
        if (drag.what == Side) {
            int x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h, least = 2;
            if (drag.index & 1) x0 = std::min(snapped(float(x0) + dx), x1 - least);
            if (drag.index & 2) x1 = std::max(snapped(float(x1) + dx), x0 + least);
            if (drag.index & 4) y0 = std::min(snapped(float(y0) + dy), y1 - least);
            if (drag.index & 8) y1 = std::max(snapped(float(y1) + dy), y0 + least);
            e.resizeTo({x0, y0, x1 - x0, y1 - y0});
        }
        *sel = e;
        a.touched(true, false);
    }
    if (!active) drag.what = Nothing;

    // The right button gives a menu, except on a corner: there it removes it.
    if (hovered && ImGui::IsMouseClicked(1) && !over && under) {
        a.selected = under->id, sel = under;
        ImGui::OpenPopup("element");
    }
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {em(0.4f), em(0.4f)});
    ImGui::SetNextWindowSize({em(14), 0});
    if (ImGui::BeginPopup("element")) {
        bool done = true;
        if (option("To the front", false)) restack(a, Stack::Front);
        else if (option("One step to the front", false)) restack(a, Stack::Higher);
        else if (option("One step to the back", false)) restack(a, Stack::Lower);
        else if (option("To the back", false)) restack(a, Stack::Back);
        else if (option("Its own look", false)) a.onlySelected = sel && sel->kind != kk::Kind::MouseSpeed, a.view = App::View::Look;
        else if (option("Make a copy", false)) duplicate(a, *l.find(a.selected));
        else if (option("Remove", false)) remove(a);
        else done = false;
        if (done) ImGui::CloseCurrentPopup();
        sel = l.find(a.selected), under = nullptr; // the list may have moved
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();

    if (under && under != sel) elementPath(d, *under, at, k), d->PathStroke(col(alpha(theme().pick, 0.6f)), em(0.13f), ImDrawFlags_Closed);
    if (sel) {
        elementPath(d, *sel, at, k);
        d->PathStroke(col(theme().pick), em(0.2f), ImDrawFlags_Closed);
        for (auto& h : handles) {
            bool hot = over && over->index == h.index;
            if (hot) d->AddCircleFilled(h.at, grip * 1.9f, col(alpha(theme().light, 0.4f)), 20);
            d->AddCircleFilled(h.at, grip, col(theme().pick), 20);
            d->AddCircleFilled(h.at, grip * 0.55f, col(on(theme().pick)), 20);
        }
        if (over || active) {
            static const int shape[] = {0, 2, 2, 0, 3, 5, 4, 0, 3, 4, 5};
            int c = over && over->what == Side ? shape[std::min(over->index, 10)] : 0;
            ImGui::SetMouseCursor(c == 2 ? ImGuiMouseCursor_ResizeEW : c == 3 ? ImGuiMouseCursor_ResizeNS : c == 4 ? ImGuiMouseCursor_ResizeNESW : c == 5 ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeAll);
        }
    }

    auto& io = ImGui::GetIO();
    if (sel && !io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup) && a.record == App::Record::None) {
        int by = io.KeyShift ? std::max(1, snapTo) : 1, dx = 0, dy = 0;
        dx = by * (ImGui::IsKeyPressed(ImGuiKey_RightArrow) - ImGui::IsKeyPressed(ImGuiKey_LeftArrow));
        dy = by * (ImGui::IsKeyPressed(ImGuiKey_DownArrow) - ImGui::IsKeyPressed(ImGuiKey_UpArrow));
        if (dx || dy) sel->move(dx, dy), a.touched(true, false);
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) remove(a);
        else if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false)) duplicate(a, *sel);
        else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) a.selected = -1;
    }
    ImGui::SetCursorScreenPos(cursor);
}

void pageEdit(App& a) {
    static std::string saveName, saveFolder;
    Layout& l = a.doc.layout;
    Element* sel = l.find(a.selected);
    float g = gapSize();
    {
        float full = ImGui::GetContentRegionAvail().x, square = em(2.6f), wide = (full - 8 * (square + g) - 3 * g) / 4;
        bool narrow = wide < em(11.5f); // then there are two rows, with words on every button
        if (narrow) wide = (full - 3 * g) / 4;
        static const struct {
            const char* name;
            Icon icon;
            kk::Kind kind;
        } kinds[] = {{"Key", Icon::Plus, kk::Kind::Key}, {"Mouse button", Icon::Mouse, kk::Kind::MouseButton}, {"Wheel", Icon::ArrowUpDown, kk::Kind::Scroll}, {"Mouse movement", Icon::Pointer, kk::Kind::MouseSpeed}};
        ImGui::PushID("tools");
        for (auto& k : kinds) {
            if (button(k.name, k.name, k.icon, wide)) add(a, k.kind);
            tip("Adds one to the keyboard");
            if (!narrow || &k != std::end(kinds) - 1) same();
        }
        sel = l.find(a.selected);
        auto tool = [&](const char* id, const char* name, Icon i, const char* help, bool enabled, Tone tone = Tone::Normal) {
            if (!narrow) return iconButton(id, i, help, tone, enabled);
            bool hit = button(id, name, i, (full - 7 * g) / 8, tone, enabled);
            tip(help);
            return hit;
        };
        if (tool("copy", "Copy", Icon::Copy, "Make a copy (Ctrl + D)", sel)) duplicate(a, *sel);
        same();
        if (tool("remove", "Delete", Icon::Trash, "Remove (Delete)", sel, Tone::Danger)) remove(a);
        same();
        if (tool("front", "Front", Icon::Front, "To the front", sel)) restack(a, Stack::Front);
        same();
        if (tool("higher", "Up", Icon::Up, "One step to the front", sel)) restack(a, Stack::Higher);
        same();
        if (tool("lower", "Down", Icon::Down, "One step to the back", sel)) restack(a, Stack::Lower);
        same();
        if (tool("back", "Back", Icon::Back, "To the back", sel)) restack(a, Stack::Back);
        same();
        if (tool("undo", "Undo", Icon::Undo, "Undo (Ctrl + Z)", a.canUndo())) a.undo();
        same();
        if (tool("redo", "Redo", Icon::Redo, "Redo (Ctrl + Y)", a.canRedo())) a.redo();
        ImGui::PopID();
    }
    sel = l.find(a.selected);

    Row row("edit", 3);
    row.card("Picked key###picked", Icon::Pointer);
    bool changed = false;
    if (!sel) {
        note("Click a key in the preview to change it. Drag it to move it, drag its edges to make it larger. Hold Alt to move freely.");
    } else {
        float half = (room() - g) / 2;
        if (sel->kind != kk::Kind::MouseSpeed) {
            label(sel->kind == kk::Kind::Key ? "Text, and with Shift" : "Text");
            changed |= input("text", &sel->text, "Text", Icon::None, sel->kind == kk::Kind::Key ? half : 0);
            if (sel->kind == kk::Kind::Key) {
                same();
                changed |= input("shift", &sel->shiftText, "With Shift", Icon::None, half);
                changed |= toggle("Follows Caps Lock", &sel->changeOnCaps);
            }
        }
        if (sel->kind == kk::Kind::Key) {
            bool rec = a.record == App::Record::Element;
            std::string names;
            for (int c : rec ? a.recorded : sel->codes) names += (names.empty() ? "" : " + ") + keyName(c);
            label("Lights up with");
            if (button("record", names.empty() ? (rec ? "Press the key now" : "Click and press a key") : names.c_str(), Icon::Record, -1, rec ? Tone::Chosen : Tone::Normal))
                a.record = rec ? App::Record::None : App::Record::Element, a.recorded.clear();
            tip("Click, then press the key. Press several together for a combination.");
            if (!rec) changed |= codeNumbers(&sel->codes);
        } else if (sel->kind != kk::Kind::MouseSpeed) {
            static const char* const buttons[] = {"Left button", "Right button", "Middle button", "Side button back", "Side button forward"};
            static const char* const wheel[] = {"Wheel up", "Wheel down", "Wheel right", "Wheel left"};
            bool mouse = sel->kind == kk::Kind::MouseButton;
            auto names = mouse ? buttons : wheel;
            int n = mouse ? 5 : 4, code = sel->codes.empty() ? -1 : sel->codes[0];
            label("Lights up with");
            if (beginCombo("code", code >= 0 && code < n ? names[code] : "Nothing yet", 0, mouse ? Icon::Mouse : Icon::ArrowUpDown)) {
                for (int i = 0; i < n; ++i)
                    if (option(names[i], i == code)) sel->codes = {i}, changed = true, ImGui::CloseCurrentPopup();
                endCombo();
            }
            changed |= codeNumbers(&sel->codes);
        } else {
            note("Shows where the mouse is going and how fast. Set the sensitivity in Settings and the colours in Look.");
        }
    }

    row.card("Place and size", Icon::Move);
    if (sel) {
        float half = (room() - g) / 2;
        Rect r = sel->bounds(), o = r;
        number("x", "Left", &r.x, half), same(), number("y", "Top", &r.y, half);
        if (sel->kind == kk::Kind::MouseSpeed) {
            if (slider("Radius", &sel->radius, 5, 300)) changed = true;
            if (r.x != o.x || r.y != o.y) sel->move(r.x - o.x, r.y - o.y), changed = true;
        } else {
            number("w", "Wide", &r.w, half), same(), number("h", "High", &r.h, half);
            r.w = std::max(r.w, 1), r.h = std::max(r.h, 1);
            if (r.w != o.w || r.h != o.h) sel->resizeTo(r), changed = true;
            else if (r.x != o.x || r.y != o.y) sel->move(r.x - o.x, r.y - o.y), changed = true;
            changed |= number("tx", "Text left", &sel->textPos.x, half);
            same();
            changed |= number("ty", "Text top", &sel->textPos.y, half);
            if (button("center", "Text in the middle", Icon::Fit, -1)) sel->centerText(), changed = true;
            toggle("Move the corners", &cornerPoints, "Double-click a side for a new corner, right-click a corner to remove it.");
            if (cornerPoints) changed |= cornerList(*sel);
        }
    } else {
        note("Nothing is picked.");
    }

    row.card("Keyboard", Icon::Keyboard);
    float half = (room() - g) / 2;
    changed |= number("lw", "Wide", &l.width, half);
    same();
    changed |= number("lh", "High", &l.height, half);
    l.width = std::clamp(l.width, 10, 10000), l.height = std::clamp(l.height, 10, 10000);
    if (button("fit", "Fit around the keys", Icon::Fit, -1, Tone::Normal, !l.elements.empty())) {
        int x0 = 1 << 30, y0 = 1 << 30, x1 = 0, y1 = 0;
        for (auto& e : l.elements) {
            Rect r = e.bounds();
            x0 = std::min(x0, r.x), y0 = std::min(y0, r.y), x1 = std::max(x1, r.x + r.w), y1 = std::max(y1, r.y + r.h);
        }
        int m = 5;
        for (auto& e : l.elements) e.move(m - x0, m - y0);
        l.width = x1 - x0 + 2 * m, l.height = y1 - y0 + 2 * m;
        changed = true;
    }
    slider("Steps while dragging", &snapTo, 1, 25);
    if (button("save", "Save", Icon::Save, half, Tone::Main, a.doc.changed())) a.save();
    same();
    if (button("saveas", "Save as", Icon::Copy, half) | std::exchange(a.askName, false)) saveName = a.doc.keyboard, saveFolder = "My keyboards", ImGui::OpenPopup("save keyboard");
    if (button("export", "Save as a file", Icon::Folder, -1)) a.askFile(false);
    if (nameDialog(a, "save keyboard", "Name of the keyboard", "Save", &saveName, &saveFolder, nullptr) && a.saveLayoutAs(saveFolder, saveName)) a.say("Keyboard saved.");
    if (changed) a.touched(true, false);
}

} // namespace kk
