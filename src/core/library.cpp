#include "library.h"

#include <stb_image.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <set>

namespace kk {

// Colours in the settings: "#RRGGBB".
void to_json(Json& j, const Color& c) {
    char s[8];
    std::snprintf(s, sizeof s, "#%02X%02X%02X", c.r, c.g, c.b);
    j = s;
}
void from_json(const Json& j, Color& c) {
    unsigned v = 0;
    if (std::sscanf(j.get<std::string>().c_str(), "#%6x", &v) == 1) c = {uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v)};
}

namespace {
bool byName(const std::string& a, const std::string& b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](unsigned char x, unsigned char y) {
        return std::tolower(x) < std::tolower(y);
    });
}
std::vector<std::string> stylesIn(const fs::path& dir) {
    std::vector<std::string> out;
    std::error_code ec;
    for (auto& f : fs::directory_iterator(dir, ec))
        if (f.path().extension() == ".style") out.push_back(utf8(f.path().stem()));
    std::sort(out.begin(), out.end(), byName);
    return out;
}
// The folders with styles for every keyboard and with pictures.
bool reserved(std::string category, std::string keyboard) {
    for (auto* s : {&category, &keyboard})
        for (auto& c : *s) c = char(std::tolower((unsigned char)c));
    return category == "global" || keyboard == "images";
}
} // namespace

void Library::scan() {
    entries_.clear();
    std::error_code ec, ec2;
    for (auto& cat : fs::directory_iterator(root_, ec)) {
        if (!cat.is_directory(ec2) || cat.path().filename() == "global") continue;
        for (auto& kb : fs::directory_iterator(cat.path(), ec2)) {
            if (!fs::exists(kb.path() / "keyboard.json", ec2)) continue;
            entries_.push_back({utf8(cat.path().filename()), utf8(kb.path().filename()), stylesIn(kb.path())});
        }
    }
    std::sort(entries_.begin(), entries_.end(), [](auto& a, auto& b) {
        if (a.category == b.category) return byName(a.name, b.name);
        // "Test" and "test" are two folders on Linux; each keeps its keyboards together.
        return byName(a.category, b.category) || (!byName(b.category, a.category) && a.category < b.category);
    });
    global_ = stylesIn(root_ / "global");
}

std::vector<std::string> Library::categories() const {
    std::vector<std::string> out;
    for (auto& e : entries_)
        if (out.empty() || out.back() != e.category) out.push_back(e.category);
    return out;
}

const Entry* Library::find(const std::string& c, const std::string& n) const {
    for (auto& e : entries_)
        if (e.category == c && e.name == n) return &e;
    return nullptr;
}

fs::path Library::layoutFile(const std::string& c, const std::string& n) const {
    return root_ / fromUtf8(c) / fromUtf8(n) / "keyboard.json";
}
fs::path Library::styleFile(const std::string& c, const std::string& n, const std::string& s, bool global) const {
    fs::path dir = global ? root_ / "global" : root_ / fromUtf8(c) / fromUtf8(n);
    return dir / fromUtf8(s + ".style");
}

bool Library::taken(const std::string& c, const std::string& n) const {
    std::error_code ec, ec2;
    fs::path dir = layoutFile(c, n).parent_path();
    return reserved(c, n) || (fs::exists(dir, ec) && !(fs::is_directory(dir, ec) && fs::is_empty(dir, ec2)));
}
bool Library::styleTaken(const std::string& c, const std::string& n, const std::string& s, bool global) const {
    std::error_code ec;
    return fs::exists(styleFile(c, n, s, global), ec);
}
std::string Library::freeStyle(const std::string& c, const std::string& n, const std::string& wanted) const {
    std::string s = wanted;
    for (int i = 2; styleTaken(c, n, s, false); ++i) s = wanted + " " + std::to_string(i);
    return s;
}

namespace {
bool sameFile(const fs::path& a, const fs::path& b) {
    try {
        return readFile(a) == readFile(b);
    } catch (const std::exception&) {
        return false;
    }
}
// "name", or "name 2" and so on: the first that isn't there yet or that is the same already.
template <class F> std::string freeName(const std::string& name, F&& fits) {
    std::string s = name;
    for (int i = 2; !fits(s); ++i) s = name + " " + std::to_string(i);
    return s;
}
bool copyNew(const fs::path& from, const fs::path& to) {
    std::error_code ec, ec2;
    if (fs::is_directory(from, ec2)) {
        bool all = true;
        for (auto& f : fs::directory_iterator(from, ec)) all &= copyNew(f.path(), to / f.path().filename());
        return all && !ec;
    }
    if (fs::exists(to, ec2)) return true;
    fs::create_directories(to.parent_path(), ec);
    if (!ec) fs::copy_file(from, to, ec);
    if (ec && fs::is_regular_file(to, ec2)) fs::remove(to, ec2); // half a file is no use
    return !ec;
}
// Styles that have the name of another one get a new name; of other files the ones here stay.
bool addFolder(const fs::path& from, const fs::path& to) {
    std::error_code ec, ec2;
    bool all = true;
    for (auto& f : fs::directory_iterator(from, ec)) {
        fs::path name = f.path().filename();
        if (name.extension() == ".style")
            name = fromUtf8(freeName(utf8(name.stem()), [&](auto& n) {
                fs::path p = to / fromUtf8(n + ".style");
                return !fs::exists(p, ec2) || sameFile(f.path(), p);
            }) + ".style");
        all &= copyNew(f.path(), to / name);
    }
    return all && !ec;
}
bool samePictures(const fs::path& from, const fs::path& to) {
    std::error_code ec, ec2;
    for (auto& f : fs::recursive_directory_iterator(from, ec)) {
        fs::path p = to / f.path().lexically_relative(from);
        if (f.is_regular_file(ec2) && fs::exists(p, ec2) && !sameFile(f.path(), p)) return false;
    }
    return true;
}
} // namespace

std::string addPicture(const fs::path& picture, const fs::path& folder) {
    std::error_code ec;
    std::string end = utf8(picture.extension());
    std::string name = freeName(utf8(picture.stem()), [&](auto& n) {
        fs::path p = folder / fromUtf8(n + end);
        return !fs::exists(p, ec) || sameFile(picture, p);
    }) + end;
    copyNew(picture, folder / fromUtf8(name));
    return name;
}

int Library::import(const fs::path& from, bool* incomplete) {
    std::error_code ec;
    int n = 0;
    bool all = true;
    auto name = [](const fs::path& p) { return fileName(utf8(p.filename())); };
    fs::path src = fs::weakly_canonical(from, ec);
    if (fs::is_regular_file(src, ec)) src = src.parent_path();
    if (fs::is_directory(src / "keyboards", ec)) src /= "keyboards";

    // Pictures are shared by a whole folder, so other pictures with the same names need another folder.
    auto folder = [&](const fs::path& cat) {
        return freeName(name(cat), [&](auto& s) { return !reserved(s, "") && samePictures(cat / "images", root_ / fromUtf8(s) / "images"); });
    };
    auto keyboard = [&](const fs::path& kb, const std::string& cat) {
        if (!fs::exists(kb / "keyboard.json", ec)) return;
        try {
            parseLayout(readFile(kb / "keyboard.json"));
        } catch (const std::exception&) {
            return;
        }
        std::string to = freeName(name(kb), [&](auto& s) {
            fs::path there = layoutFile(cat, s);
            return !reserved(cat, s) && (!fs::exists(there, ec) || sameFile(kb / "keyboard.json", there));
        });
        all &= addFolder(kb, root_ / fromUtf8(cat) / fromUtf8(to));
        n += sameFile(kb / "keyboard.json", layoutFile(cat, to)); // it is there, and whole
    };
    auto category = [&](const fs::path& cat) {
        int before = n;
        std::string to = folder(cat);
        for (auto& kb : fs::directory_iterator(cat, ec)) keyboard(kb.path(), to);
        if (n > before && fs::is_directory(cat / "images", ec)) all &= copyNew(cat / "images", root_ / fromUtf8(to) / "images");
    };
    if (fs::exists(src / "keyboard.json", ec)) {
        std::string cat = folder(src.parent_path());
        keyboard(src, cat);
        if (n && fs::is_directory(src.parent_path() / "images", ec)) all &= copyNew(src.parent_path() / "images", root_ / fromUtf8(cat) / "images");
    } else {
        category(src);
        if (!n && all) {
            for (auto& cat : fs::directory_iterator(src, ec))
                if (cat.is_directory(ec) && name(cat.path()) != "global") category(cat.path());
            if (n && fs::is_directory(src / "global", ec)) all &= addFolder(src / "global", root_ / "global");
        }
    }
    scan();
    if (incomplete) *incomplete = !all;
    return n;
}

fs::path findImage(const fs::path& root, const std::string& category, const std::string& keyboard, const std::string& image) {
    if (image.empty()) return {};
    std::string file = image;
    std::replace(file.begin(), file.end(), '\\', '/');
    while (file.starts_with("./")) file.erase(0, 2);
    fs::path f = fromUtf8(file);
    std::error_code ec;
    fs::path cat = root / fromUtf8(category);
    for (auto& p : {cat / "images" / f, cat / fromUtf8(keyboard) / f, root / "global" / "images" / f, root / "global" / f})
        if (fs::is_regular_file(p, ec)) return p;
    return {};
}

std::string fileName(const std::string& wanted) {
    std::string s;
    for (unsigned char c : wanted) s += c < 32 || std::strchr("<>:\"/\\|?*", c) ? '_' : char(c);
    while (!s.empty() && (s.back() == ' ' || s.back() == '.')) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(0, 1);
    std::string up = s.substr(0, s.find('.'));
    for (auto& c : up) c = char(std::toupper((unsigned char)c));
    static const std::set<std::string> reserved{"CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7", "COM8", "COM9",
                                             "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
    if (reserved.contains(up)) s += "_";
    return s;
}

int unpackMissing(const unsigned char* gz, size_t size, const fs::path& to) {
    // gzip header made by our own build: 10 bytes, then an optional file name.
    if (size < 18 || gz[0] != 0x1f || gz[1] != 0x8b) return 0;
    size_t at = 10;
    if (gz[3] & 8) {
        while (at < size && gz[at]) ++at;
        ++at;
    }
    int len = 0;
    char* tar = stbi_zlib_decode_noheader_malloc(reinterpret_cast<const char*>(gz + at), int(size - at - 8), &len);
    if (!tar) return 0;
    int written = 0;
    auto octal = [](const char* s, size_t n) { return size_t(std::strtoul(std::string(s, n).c_str(), nullptr, 8)); };
    for (size_t p = 0; p + 512 <= size_t(len) && tar[p];) {
        const char* h = tar + p;
        std::string name(h, strnlen(h, 100));
        if (h[345]) name = std::string(h + 345, strnlen(h + 345, 155)) + "/" + name;
        size_t n = octal(h + 124, 12);
        p += 512;
        if ((h[156] == '0' || h[156] == 0) && p + n <= size_t(len) && name.find("..") == std::string::npos) {
            fs::path rel;
            bool first = true;
            for (const auto& part : fromUtf8(name)) { // without the leading "keyboards"
                if (!first) rel /= part;
                first = false;
            }
            std::error_code ec;
            if (!rel.empty() && !fs::exists(to / rel, ec)) {
                writeFile(to / rel, std::string(tar + p, n));
                ++written;
            }
        }
        p += (n + 511) / 512 * 512;
    }
    stbi_image_free(tar);
    return written;
}

// ---- settings ----

namespace {
// One list for reading and writing, so the two can't drift apart.
template <class S, class F> void fields(S& s, F&& f) {
    f("MouseSensitivity", s.mouseSensitivity);
    f("ScrollHold", s.scrollHold);
    f("PressHold", s.pressHold);
    f("WindowTitle", s.windowTitle);
    f("Capitalization", s.capitalization);
    f("FollowShiftForCapsInsensitive", s.shiftForSymbols);
    f("FollowShiftForCapsSensitive", s.shiftForLetters);
    f("LoadedCategory", s.category);
    f("LoadedKeyboard", s.keyboard);
    f("LoadedStyle", s.style);
    f("LoadedGlobalStyle", s.globalStyle);
    f("X", s.x);
    f("Y", s.y);
    f("HasPosition", s.hasPosition);
    f("Background", s.background);
    f("OwnColor", s.ownColor);
    f("Scale", s.scale);
    f("Frame", s.frame);
    f("OnTop", s.onTop);
    f("ClickThrough", s.clickThrough);
    f("MousePointer", s.mousePointer);
    f("ScrollCount", s.scrollCount);
    f("Theme", s.theme);
    f("ThemeBackground", s.themeBackground);
    f("ThemeAccent", s.themeAccent);
    f("ThemeButton", s.themeButton);
    f("Animations", s.animations);
    f("FirstRun", s.firstRun);
    f("Tray", s.tray);
    f("PanelKeys", s.panelKeys);
    f("Prompts", s.prompts);
    f("PromptTyping", s.promptTyping);
    f("PromptSeconds", s.promptSeconds);
    f("PromptSize", s.promptSize);
    f("PromptLines", s.promptLines);
    f("PromptX", s.promptX);
    f("PromptY", s.promptY);
    f("PromptRow", s.promptRow);
    f("PromptPlace", s.promptPlace);
    f("PromptKey", s.promptKey);
    f("PromptText", s.promptText);
    f("PromptEdge", s.promptEdge);
    f("PromptPlate", s.promptPlate);
}
} // namespace

Settings Settings::parse(const std::string& text) {
    Settings s;
    Json j = Json::parse(text, nullptr, false);
    if (!j.is_object()) return s;
    fields(s, [&](const char* k, auto& v) {
        auto it = j.find(k);
        if (it == j.end()) return;
        try {
            v = it->template get<std::remove_reference_t<decltype(v)>>();
        } catch (const std::exception&) { // a value of another kind: keep the default
        }
        j.erase(k);
    });
    s.mouseSensitivity = std::clamp(s.mouseSensitivity, 1, 1000);
    s.scrollHold = std::clamp(s.scrollHold, 1, 10000);
    s.pressHold = std::clamp(s.pressHold, 0, 10000);
    s.capitalization = std::clamp(s.capitalization, 0, 2);
    s.background = std::clamp(s.background, 0, 2);
    s.scale = std::clamp(s.scale, 25, 400);
    s.promptSeconds = std::clamp(s.promptSeconds, 1, 30);
    s.promptSize = std::clamp(s.promptSize, 16, 160);
    s.promptLines = std::clamp(s.promptLines, 1, 12);
    s.promptPlace = std::clamp(s.promptPlace, 0, 9);
    s.promptPlate = std::clamp(s.promptPlate, 0, 100);
    s.extra = j;
    return s;
}

std::string Settings::dump() const {
    Json j;
    fields(*this, [&](const char* k, auto& v) { j[k] = v; });
    for (auto& [k, v] : extra.items()) j[k] = v;
    return j.dump(2, ' ', false, Json::error_handler_t::replace);
}

} // namespace kk
