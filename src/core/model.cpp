#include "model.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <set>
#include <sstream>
#include <stdexcept>

namespace kk {

const char* kindName(Kind k) {
    switch (k) {
    case Kind::Key: return "Key";
    case Kind::MouseButton: return "Mouse button";
    case Kind::Scroll: return "Mouse wheel";
    case Kind::MouseSpeed: return "Mouse movement";
    }
    return "";
}

// ---- geometry ----

Rect Element::bounds() const {
    if (kind == Kind::MouseSpeed) return {center.x - radius, center.y - radius, 2 * radius, 2 * radius};
    if (outline.empty()) return {};
    int x0 = outline[0].x, x1 = x0, y0 = outline[0].y, y1 = y0;
    for (auto p : outline) {
        x0 = std::min(x0, p.x), x1 = std::max(x1, p.x);
        y0 = std::min(y0, p.y), y1 = std::max(y1, p.y);
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

bool Element::hit(Point p) const {
    if (kind == Kind::MouseSpeed) {
        int dx = p.x - center.x, dy = p.y - center.y;
        return dx * dx + dy * dy <= radius * radius;
    }
    bool in = false;
    for (size_t i = 0, j = outline.size() - 1; i < outline.size(); j = i++) {
        Point a = outline[i], b = outline[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < double(b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}

void Element::move(int dx, int dy) {
    for (auto& p : outline) p.x += dx, p.y += dy;
    textPos.x += dx, textPos.y += dy;
    center.x += dx, center.y += dy;
}

void Element::resizeTo(Rect r) {
    r.w = std::max(r.w, 4), r.h = std::max(r.h, 4);
    if (kind == Kind::MouseSpeed) {
        radius = std::max(5, std::min(r.w, r.h) / 2);
        center = {r.x + r.w / 2, r.y + r.h / 2};
        return;
    }
    Rect o = bounds();
    auto fit = [](int v, int from, int len, int to, int toLen) {
        return len ? to + int(std::lround(double(v - from) * toLen / len)) : to;
    };
    for (auto& p : outline) p = {fit(p.x, o.x, o.w, r.x, r.w), fit(p.y, o.y, o.h, r.y, r.h)};
    textPos = {fit(textPos.x, o.x, o.w, r.x, r.w), fit(textPos.y, o.y, o.h, r.y, r.h)};
}

void Element::centerText() {
    Rect b = bounds();
    textPos = {b.x + b.w / 2, b.y + b.h / 2};
}

Element* Layout::find(int id) {
    for (auto& e : elements)
        if (e.id == id) return &e;
    return nullptr;
}
const Element* Layout::find(int id) const { return const_cast<Layout*>(this)->find(id); }

int Layout::nextId() const {
    int id = 0;
    for (auto& e : elements) id = std::max(id, e.id + 1);
    return id;
}

bool Layout::uses(Kind k) const {
    return std::any_of(elements.begin(), elements.end(), [&](auto& e) { return e.kind == k; });
}

// ---- style ----

Style Style::standard() {
    Style s;
    s.background = {30, 30, 30};
    s.loose.background = {70, 70, 70};
    s.loose.text = {220, 220, 220};
    s.loose.outline = {120, 120, 120};
    s.loose.font.size = 9;
    s.pressed = s.loose;
    s.pressed.background = {180, 100, 0};
    s.pressed.text = {255, 255, 255};
    s.pressed.outline = {255, 160, 0};
    s.pressed.outlineWidth = 2;
    s.mouse.inner = {0, 200, 0};
    s.mouse.outer = {200, 200, 200};
    return s;
}

const Look& Style::look(int id, bool down) const {
    if (auto it = keys.find(id); it != keys.end()) {
        auto& own = down ? it->second.pressed : it->second.loose;
        if (own) return *own;
    }
    return down ? pressed : loose;
}

const MouseStyle& Style::mouseLook(int id) const {
    auto it = mice.find(id);
    return it != mice.end() ? it->second : mouse;
}

// ---- reading ----

namespace {

int num(const Json& o, const char* k, int fallback) {
    auto it = o.find(k);
    if (it == o.end() || !it->is_number()) return fallback;
    double v = std::clamp(it->get<double>(), -1e6, 1e6);
    return int(std::lround(v));
}
std::string str(const Json& o, const char* k) {
    auto it = o.find(k);
    return it != o.end() && it->is_string() ? it->get<std::string>() : std::string();
}
bool flag(const Json& o, const char* k, bool fallback) {
    auto it = o.find(k);
    return it != o.end() && it->is_boolean() ? it->get<bool>() : fallback;
}
const Json& child(const Json& o, const char* k) {
    static const Json none = Json::object();
    auto it = o.find(k);
    return it != o.end() && it->is_object() ? *it : none;
}
Point point(const Json& o) { return {num(o, "X", 0), num(o, "Y", 0)}; }

Json without(Json o, std::initializer_list<const char*> known) {
    for (auto k : known) o.erase(k);
    return o;
}

Json parse(const std::string& text) {
    std::string_view v = text;
    if (v.substr(0, 3) == "\xEF\xBB\xBF") v.remove_prefix(3);
    Json j = Json::parse(v, nullptr, false, true);
    if (!j.is_object()) throw std::runtime_error("This file isn't a NohBoard file, or it is damaged.");
    return j;
}

Element element(const Json& o) {
    Element e;
    e.id = num(o, "Id", -1);
    std::string type = str(o, "__type");
    if (o.contains("Location") && o.contains("Radius")) {
        e.kind = Kind::MouseSpeed;
        e.center = point(child(o, "Location"));
        e.radius = std::clamp(num(o, "Radius", 25), 1, 5000);
    } else if (type.starts_with("MouseScroll")) {
        e.kind = Kind::Scroll;
    } else if (type.starts_with("KeyboardKey") ||
               (!type.starts_with("MouseKey") && (o.contains("ShiftText") || o.contains("ChangeOnCaps")))) {
        e.kind = Kind::Key; // old files have no __type
    } else {
        e.kind = Kind::MouseButton;
    }
    if (auto b = o.find("Boundaries"); b != o.end() && b->is_array())
        for (auto& p : *b)
            if (p.is_object()) e.outline.push_back(point(p));
    if (auto c = o.find("KeyCodes"); c != o.end() && c->is_array())
        for (auto& k : *c)
            if (k.is_number()) e.codes.push_back(int(std::clamp(k.get<double>(), -1e6, 1e6)));
    e.text = str(o, "Text");
    e.shiftText = o.contains("ShiftText") ? str(o, "ShiftText") : e.text;
    e.changeOnCaps = flag(o, "ChangeOnCaps", true);
    if (o.contains("TextPosition")) e.textPos = point(child(o, "TextPosition"));
    else e.centerText();
    e.extra = without(o, {"__type", "Id", "Boundaries", "KeyCodes", "Text", "TextPosition", "Location", "Radius"});
    if (e.kind == Kind::Key) e.extra.erase("ShiftText"), e.extra.erase("ChangeOnCaps");
    return e;
}

Color color(const Json& parent, const char* k, Color fallback) {
    if (!parent.contains(k)) return fallback;
    auto& o = child(parent, k);
    auto c = [&](const char* n) { return uint8_t(std::clamp(num(o, n, 128), 0, 255)); };
    return {c("Red"), c("Green"), c("Blue")};
}

Look look(const Json& o) {
    Look l;
    l.background = color(o, "Background", l.background);
    l.text = color(o, "Text", l.text);
    l.outline = color(o, "Outline", l.outline);
    l.showOutline = flag(o, "ShowOutline", true);
    l.outlineWidth = std::clamp(num(o, "OutlineWidth", 1), 0, 100);
    if (o.contains("Font")) {
        auto& f = child(o, "Font");
        if (auto n = str(f, "FontFamily"); !n.empty()) l.font.family = n;
        if (auto it = f.find("Size"); it != f.end() && it->is_number())
            l.font.size = std::clamp(it->get<float>(), 1.f, 400.f);
        l.font.style = num(f, "Style", 0);
        l.font.extra = without(f, {"FontFamily", "Size", "Style"});
    }
    l.image = str(o, "BackgroundImageFileName");
    if (l.image == "null" || l.image == "NULL") l.image.clear();
    l.extra = without(o, {"Background", "Text", "Outline", "ShowOutline", "OutlineWidth", "Font", "BackgroundImageFileName"});
    return l;
}

KeyStyle keyStyle(const Json& o) {
    KeyStyle k;
    if (o.contains("Loose") && o["Loose"].is_object()) k.loose = look(o["Loose"]);
    if (o.contains("Pressed") && o["Pressed"].is_object()) k.pressed = look(o["Pressed"]);
    k.extra = without(o, {"__type", "Loose", "Pressed"});
    return k;
}

MouseStyle mouseStyle(const Json& o) {
    MouseStyle m;
    m.inner = color(o, "InnerColor", m.inner);
    m.outer = color(o, "OuterColor", m.outer);
    m.outlineWidth = std::clamp(num(o, "OutlineWidth", 3), 0, 100);
    m.extra = without(o, {"__type", "InnerColor", "OuterColor", "OutlineWidth"});
    return m;
}

void elementStyle(Style& s, int id, const Json& o) {
    if (o.contains("InnerColor") || o.contains("OuterColor")) s.mice[id] = mouseStyle(o);
    else s.keys[id] = keyStyle(o);
}

// ---- writing ----

Json json(Point p) { return {{"X", p.x}, {"Y", p.y}}; }
Json json(Color c) { return {{"Red", c.r}, {"Green", c.g}, {"Blue", c.b}}; }
void append(Json& to, const Json& extra) {
    for (auto& [k, v] : extra.items())
        if (!to.contains(k)) to[k] = v;
}

// A file name on Linux can hold bytes that aren't text; that must not stop the rest from being saved.
std::string text(const Json& j) { return j.dump(2, ' ', false, Json::error_handler_t::replace); }

Json json(const Look& l) {
    Json f = {{"FontFamily", l.font.family}, {"Size", std::round(double(l.font.size) * 1e4) / 1e4}, {"Style", l.font.style}};
    append(f, l.font.extra);
    Json o;
    o["Background"] = json(l.background);
    o["BackgroundImageFileName"] = l.image.empty() ? Json(nullptr) : Json(l.image);
    o["Font"] = f;
    o["Outline"] = json(l.outline);
    o["OutlineWidth"] = l.outlineWidth;
    o["ShowOutline"] = l.showOutline;
    o["Text"] = json(l.text);
    append(o, l.extra);
    return o;
}

Json json(const MouseStyle& m) {
    Json o;
    o["InnerColor"] = json(m.inner);
    o["OuterColor"] = json(m.outer);
    o["OutlineWidth"] = m.outlineWidth;
    append(o, m.extra);
    return o;
}

} // namespace

Layout parseLayout(const std::string& text) {
    Json j = parse(text);
    if (!j.contains("Elements") || !j["Elements"].is_array())
        throw std::runtime_error("This file has no keys in it, so it isn't a keyboard layout.");
    Layout l;
    l.version = num(j, "Version", 2);
    l.width = std::clamp(num(j, "Width", 800), 1, 10000);
    l.height = std::clamp(num(j, "Height", 300), 1, 10000);
    std::set<int> seen;
    std::vector<size_t> again;
    for (auto& o : j["Elements"]) {
        if (!o.is_object()) continue;
        Element e = element(o);
        // Made by hand: two with the same number, or none. All of them stay.
        if (e.id == -1 || !seen.insert(e.id).second) again.push_back(l.elements.size());
        l.elements.push_back(std::move(e));
    }
    for (size_t i : again) l.elements[i].id = l.nextId();
    l.extra = without(j, {"Version", "Width", "Height", "Elements"});
    return l;
}

std::string dump(const Layout& l) {
    Json j;
    j["Version"] = l.version;
    j["Width"] = l.width;
    j["Height"] = l.height;
    j["Elements"] = Json::array();
    for (auto& e : l.elements) {
        // The original program reads __type only when it comes first.
        static const char* type[] = {"KeyboardKey", "MouseKey", "MouseScroll", "MouseSpeedIndicator"};
        Json o;
        o["__type"] = type[int(e.kind)];
        o["Id"] = e.id;
        if (e.kind == Kind::MouseSpeed) {
            o["Location"] = json(e.center);
            o["Radius"] = e.radius;
        } else {
            o["Boundaries"] = Json::array();
            for (auto p : e.outline) o["Boundaries"].push_back(json(p));
            o["KeyCodes"] = e.codes;
            o["Text"] = e.text;
            o["TextPosition"] = json(e.textPos);
            if (e.kind == Kind::Key) {
                o["ChangeOnCaps"] = e.changeOnCaps;
                o["ShiftText"] = e.shiftText;
            }
        }
        append(o, e.extra);
        j["Elements"].push_back(std::move(o));
    }
    append(j, l.extra);
    return text(j);
}

Style parseStyle(const std::string& text) {
    Json j = parse(text);
    Style s;
    s.background = color(j, "BackgroundColor", s.background);
    s.backgroundImage = str(j, "BackgroundImageFileName");
    if (auto& d = child(j, "DefaultKeyStyle"); !d.empty()) {
        s.loose = look(child(d, "Loose"));
        s.pressed = look(child(d, "Pressed"));
    }
    // The second name is used by older files.
    for (auto k : {"DefaultMouseSpeedIndicatorStyle", "DefaultMouseIndicatorStyle"})
        if (auto& d = child(j, k); !d.empty()) {
            s.mouse = mouseStyle(d);
            break;
        }
    if (auto it = j.find("ElementStyles"); it != j.end()) {
        if (it->is_array()) {
            for (auto& o : *it)
                if (o.is_object()) elementStyle(s, num(o, "Key", -1), child(o, "Value"));
        } else if (it->is_object()) {
            for (auto& [k, v] : it->items())
                if (v.is_object()) elementStyle(s, std::atoi(k.c_str()), v);
        }
    }
    s.extra = without(j, {"BackgroundColor", "BackgroundImageFileName", "DefaultKeyStyle", "DefaultMouseSpeedIndicatorStyle",
                          "DefaultMouseIndicatorStyle", "ElementStyles"});
    return s;
}

std::string dump(const Style& s) {
    Json j;
    j["BackgroundColor"] = json(s.background);
    j["BackgroundImageFileName"] = s.backgroundImage.empty() ? Json(nullptr) : Json(s.backgroundImage);
    j["DefaultKeyStyle"]["Loose"] = json(s.loose);
    j["DefaultKeyStyle"]["Pressed"] = json(s.pressed);
    j["DefaultMouseSpeedIndicatorStyle"] = json(s.mouse);
    j["ElementStyles"] = Json::array();
    for (auto& [id, k] : s.keys) {
        Json v;
        v["__type"] = "KeyStyle";
        v["Loose"] = k.loose ? json(*k.loose) : Json(nullptr);
        v["Pressed"] = k.pressed ? json(*k.pressed) : Json(nullptr);
        append(v, k.extra);
        j["ElementStyles"].push_back({{"Key", id}, {"Value", v}});
    }
    for (auto& [id, m] : s.mice) {
        Json v;
        v["__type"] = "MouseSpeedIndicatorStyle";
        append(v, json(m));
        j["ElementStyles"].push_back({{"Key", id}, {"Value", v}});
    }
    append(j, s.extra);
    return text(j);
}

// ---- files ----

std::string readFile(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("Can't open " + utf8(p));
    std::ostringstream s;
    s << f.rdbuf();
    return std::move(s).str();
}

void writeFile(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(data.data(), std::streamsize(data.size()));
        f.flush();
        if (!f) throw std::runtime_error("Can't write " + utf8(p));
    }
    std::error_code ec, ignored;
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(tmp, ignored);
        throw std::runtime_error("Can't write " + utf8(p));
    }
}

std::string utf8(const fs::path& p) {
    auto s = p.u8string();
    return {s.begin(), s.end()};
}
fs::path fromUtf8(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

} // namespace kk
