// The layout and style of a keyboard, in the file format of the original NohBoard.
// Fields this program does not know are kept, so a file survives being saved here.
#pragma once
#include <json.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace kk {

using Json = nlohmann::ordered_json;
namespace fs = std::filesystem;

struct Point {
    int x = 0, y = 0;
    bool operator==(const Point&) const = default;
};

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(Point p) const { return p.x >= x && p.y >= y && p.x <= x + w && p.y <= y + h; }
};

enum class Kind { Key, MouseButton, Scroll, MouseSpeed };
const char* kindName(Kind k);

struct Element {
    int id = 0;
    Kind kind = Kind::Key;
    std::vector<Point> outline; // not for MouseSpeed
    Point textPos;
    std::vector<int> codes; // Windows key codes, mouse button 0-4 or scroll direction 0-3
    std::string text, shiftText;
    bool changeOnCaps = false;
    Point center; // MouseSpeed
    int radius = 25;
    Json extra = Json::object();

    Rect bounds() const;
    bool hit(Point p) const;
    void move(int dx, int dy);
    void resizeTo(Rect r);
    void centerText();
};

struct Layout {
    int version = 2, width = 800, height = 300;
    std::vector<Element> elements;
    Json extra = Json::object();

    Element* find(int id);
    const Element* find(int id) const;
    int nextId() const;
    bool uses(Kind k) const;
};

struct Color {
    uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Color&) const = default;
};

struct Font {
    std::string family = "Arial";
    float size = 10; // points
    int style = 0;   // 1 bold, 2 italic, 4 underline, 8 strikeout
    Json extra = Json::object();
};

struct Look {
    Color background{100, 100, 100}, text{255, 255, 255}, outline{0, 0, 0};
    bool showOutline = true;
    int outlineWidth = 1;
    Font font;
    std::string image;
    Json extra = Json::object();
};

struct KeyStyle {
    std::optional<Look> loose, pressed; // empty: use the default of the style
    Json extra = Json::object();
};

struct MouseStyle {
    Color inner{0, 255, 0}, outer{255, 0, 0};
    int outlineWidth = 3;
    Json extra = Json::object();
};

struct Style {
    Color background;
    std::string backgroundImage;
    Look loose, pressed;
    MouseStyle mouse;
    std::map<int, KeyStyle> keys;
    std::map<int, MouseStyle> mice;
    Json extra = Json::object();

    static Style standard();
    const Look& look(int id, bool pressed) const;
    const MouseStyle& mouseLook(int id) const;
};

// Loading throws std::runtime_error with a sentence a person can read.
Layout parseLayout(const std::string& text);
Style parseStyle(const std::string& text);
std::string dump(const Layout& l);
std::string dump(const Style& s);

std::string readFile(const fs::path& p);
void writeFile(const fs::path& p, const std::string& data); // via a temporary file, so it's never half written
std::string utf8(const fs::path& p);
fs::path fromUtf8(const std::string& s);

} // namespace kk
