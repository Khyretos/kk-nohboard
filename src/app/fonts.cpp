#include "fonts.h"
#include "assets.h"
#include "platform/platform.h"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <imstb_truetype.h>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cstring>
#include <fstream>
#include <set>

namespace kk {
namespace {

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}

using Buf = std::vector<unsigned char>;
int u16(const Buf& b, size_t p) { return p + 2 <= b.size() ? b[p] << 8 | b[p + 1] : 0; }
size_t u32(const Buf& b, size_t p) { return size_t(u16(b, p)) << 16 | size_t(u16(b, p + 2)); }

// Only the parts that are needed are read: a system can have a gigabyte of fonts.
struct Reader {
    std::ifstream f;
    explicit Reader(const fs::path& p) : f(p, std::ios::binary) {}
    Buf at(size_t pos, size_t n) {
        Buf b(n);
        f.clear();
        f.seekg(std::streamoff(pos));
        f.read(reinterpret_cast<char*>(b.data()), std::streamsize(n));
        b.resize(size_t(std::max<std::streamsize>(0, f.gcount())));
        return b;
    }
};

std::string text(const Buf& b, size_t p, size_t n, bool utf16) {
    std::string s;
    if (!utf16) return std::string(b.begin() + long(std::min(p, b.size())), b.begin() + long(std::min(p + n, b.size())));
    for (size_t i = 0; i + 1 < n; i += 2) {
        int c = u16(b, p + i);
        if (c < 0x80) s += char(c);
        else if (c < 0x800) s += char(0xC0 | c >> 6), s += char(0x80 | (c & 63));
        else s += char(0xE0 | c >> 12), s += char(0x80 | (c >> 6 & 63)), s += char(0x80 | (c & 63));
    }
    return s;
}

void readFace(Reader& r, const fs::path& path, size_t base, int index, std::vector<FontFile>& out) {
    Buf head = r.at(base, 12);
    int tables = u16(head, 4);
    if (head.size() < 12 || tables > 200) return;
    Buf dir = r.at(base + 12, size_t(tables) * 16);
    size_t name = 0, nameLen = 0, os2 = 0;
    for (int i = 0; i < tables; ++i) {
        size_t e = size_t(i) * 16;
        if (e + 16 > dir.size()) return;
        if (!std::memcmp(&dir[e], "name", 4)) name = u32(dir, e + 8), nameLen = u32(dir, e + 12);
        if (!std::memcmp(&dir[e], "OS/2", 4)) os2 = u32(dir, e + 8);
        // Colour pictures instead of outlines: nothing to draw letters with.
        if (!std::memcmp(&dir[e], "CBDT", 4) || !std::memcmp(&dir[e], "sbix", 4)) return;
    }
    if (!name || nameLen > 1 << 20) return;
    Buf n = r.at(name, nameLen);
    int count = u16(n, 2);
    size_t strings = size_t(u16(n, 4));
    std::string family, typographic, sub;
    for (int i = 0; i < count; ++i) {
        size_t e = 6 + size_t(i) * 12;
        int platform = u16(n, e), lang = u16(n, e + 4), id = u16(n, e + 6);
        if (id != 1 && id != 2 && id != 16) continue;
        bool english = platform == 3 ? (lang & 0x3FF) == 9 : lang == 0;
        if (platform != 3 && platform != 0 && platform != 1) continue;
        std::string s = text(n, strings + size_t(u16(n, e + 10)), size_t(u16(n, e + 8)), platform != 1);
        std::string& to = id == 1 ? family : id == 2 ? sub : typographic;
        if (to.empty() || (english && platform == 3)) to = s;
    }
    if (!typographic.empty()) family = typographic;
    if (family.empty() || family[0] == '.') return; // hidden system fonts on macOS
    FontFile f;
    f.path = path, f.index = index, f.family = family;
    if (os2) {
        Buf o = r.at(os2, 64);
        f.weight = u16(o, 4);
        int sel = u16(o, 62);
        f.bold = sel & 32 || f.weight >= 700;
        f.italic = sel & 1 || sel & 512;
    } else {
        sub = lower(sub);
        f.bold = sub.find("bold") != std::string::npos;
        f.italic = sub.find("italic") != std::string::npos || sub.find("oblique") != std::string::npos;
        f.weight = f.bold ? 700 : 400;
    }
    out.push_back(std::move(f));
}

std::vector<FontFile> scan() {
    std::vector<FontFile> out;
    std::set<fs::path> seen;
    for (auto& dir : fontDirs()) {
        std::error_code ec;
        for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied | fs::directory_options::follow_directory_symlink, ec), end;
             it != end && !ec; it.increment(ec)) {
            if (it.depth() > 8) it.disable_recursion_pending();
            std::string ext = lower(utf8(it->path().extension()));
            if (ext != ".ttf" && ext != ".otf" && ext != ".ttc" && ext != ".otc") continue;
            if (!seen.insert(it->path()).second) continue;
            Reader r(it->path());
            Buf h = r.at(0, 12);
            if (h.size() < 12) continue;
            if (!std::memcmp(h.data(), "ttcf", 4)) {
                size_t faces = std::min<size_t>(u32(h, 8), 64);
                Buf at = r.at(12, faces * 4);
                for (size_t i = 0; i < faces; ++i) readFace(r, it->path(), u32(at, i * 4), int(i), out);
            } else {
                readFace(r, it->path(), 0, 0, out);
            }
        }
    }
    return out;
}

// Fonts with the same width of letters as common Windows and macOS fonts.
const std::vector<std::vector<std::string>>& alike() {
    static const std::vector<std::vector<std::string>> v{
        {"arial", "helvetica", "helvetica neue", "liberation sans", "arimo", "nimbus sans"},
        {"times new roman", "times", "liberation serif", "tinos", "nimbus roman"},
        {"courier new", "courier", "liberation mono", "cousine", "nimbus mono ps"},
        {"consolas", "menlo", "sf mono", "dejavu sans mono", "liberation mono", "courier new"},
        {"verdana", "dejavu sans"},
        {"calibri", "carlito"},
        {"cambria", "caladea"},
        {"segoe ui", "open sans", "noto sans", "arial", "liberation sans"},
        {"microsoft sans serif", "tahoma", "arial", "liberation sans", "dejavu sans"},
        {"lucida console", "dejavu sans mono", "liberation mono"},
    };
    return v;
}

const FontFile* pick(const std::string& family, bool bold, bool italic) {
    const FontFile* best = nullptr;
    int bestScore = 1 << 30;
    for (auto& f : systemFonts()) {
        if (lower(f.family) != family) continue;
        int score = (f.italic != italic) * 1000 + std::abs(f.weight - (bold ? 700 : 400));
        if (score < bestScore) best = &f, bestScore = score;
    }
    return best;
}

ImFont* add(const std::string& data, int index, ImFont* into) {
    void* copy = IM_ALLOC(data.size());
    std::memcpy(copy, data.data(), data.size());
    ImFontConfig c;
    c.FontNo = ImU32(index);
    c.Flags = ImFontFlags_NoLoadError;
    c.MergeMode = into != nullptr;
    c.DstFont = into;
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(copy, int(data.size()), 0, &c);
}
std::string str(Bytes b) { return {reinterpret_cast<const char*>(b.data), b.size}; }

unsigned next(const char*& s, const char* end) {
    unsigned char c = (unsigned char)*s++;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
    unsigned v = more == 3 ? c & 7 : more == 2 ? c & 15 : more == 1 ? c & 31 : c;
    while (more-- && s < end) v = v << 6 | ((unsigned char)*s++ & 63);
    return v;
}

} // namespace

const std::vector<FontFile>& systemFonts() {
    static const std::vector<FontFile> fonts = scan();
    return fonts;
}

const std::vector<std::string>& fontFamilies() {
    static const std::vector<std::string> names = [] {
        std::map<std::string, std::string> m;
        for (auto& f : systemFonts()) m.emplace(lower(f.family), f.family);
        std::vector<std::string> v;
        for (auto& [k, n] : m) v.push_back(n);
        return v;
    }();
    return names;
}

float emToSize(const std::string& d, int index) {
    auto* p = reinterpret_cast<const unsigned char*>(d.data());
    stbtt_fontinfo f;
    int at = stbtt_GetFontOffsetForIndex(p, index);
    if (at < 0 || !stbtt_InitFont(&f, p, at)) return 0;
    return stbtt_ScaleForMappingEmToPixels(&f, 1) / stbtt_ScaleForPixelHeight(&f, 1);
}

BoardFonts::Face BoardFonts::load(const std::string& family, bool bold, bool italic) {
    std::vector<std::string> names{lower(family)};
    for (auto& group : alike())
        if (group[0] == names[0]) names.insert(names.end(), group.begin() + 1, group.end());
    for (auto& name : names) {
        const FontFile* f = pick(name, bold, italic);
        if (!f) continue;
        try {
            std::string data = readFile(f->path);
            float k = emToSize(data, f->index);
            if (k <= 0) continue;
            if (ImFont* font = add(data, f->index, nullptr)) return {font, k};
        } catch (const std::exception&) {
        }
    }
    std::string own = str(asset(bold ? Asset::Bold : Asset::Regular));
    return {add(own, 0, nullptr), emToSize(own, 0)};
}

BoardFonts::Face BoardFonts::get(const Font& f) {
    bool bold = f.style & 1, italic = f.style & 2;
    std::string key = lower(f.family) + (bold ? "/b" : "/") + (italic ? "i" : "");
    auto it = faces_.find(key);
    if (it == faces_.end()) it = faces_.emplace(key, load(f.family, bold, italic)).first;
    return it->second;
}

void BoardFonts::need(Face& face, const std::string& t) {
    const char *s = t.data(), *end = s + t.size();
    while (s < end) {
        unsigned c = next(s, end);
        if (c < 0x20 || !asked_.emplace(std::pair{face.font, c}, true).second) continue;
        if (face.font->IsGlyphInFont(ImWchar(c))) continue;
        auto has = [&](const std::string& d, int index) {
            auto* p = reinterpret_cast<const unsigned char*>(d.data());
            stbtt_fontinfo f;
            int at = stbtt_GetFontOffsetForIndex(p, index);
            return at >= 0 && stbtt_InitFont(&f, p, at) && stbtt_FindGlyphIndex(&f, int(c));
        };
        std::string own = str(asset(Asset::Symbols));
        if (has(own, 0)) {
            add(own, 0, face.font);
            continue;
        }
        for (auto& f : systemFonts()) {
            if (f.italic || f.weight != 400) continue;
            try {
                std::string d = readFile(f.path);
                if (!has(d, f.index)) continue;
                add(d, f.index, face.font);
                break;
            } catch (const std::exception&) {
            }
        }
    }
}

} // namespace kk
