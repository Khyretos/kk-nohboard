#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include "app/assets.h"
#include "core/keys.h"
#include "core/library.h"
#include "core/prompts.h"
#include "core/state.h"
#include "input/input.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace kk;

namespace {
// The folder with the source; KK_SOURCE is for tests that run on another computer than where they were built.
const fs::path source = std::getenv("KK_SOURCE") ? std::getenv("KK_SOURCE") : KK_SOURCE, bundled = source / "keyboards";

struct TempDir {
    fs::path path = fs::temp_directory_path() / ("kk-test-" + std::to_string(std::rand()) + std::to_string(size_t(this)));
    TempDir() { fs::create_directories(path); }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

Element key(int id, std::vector<int> codes, std::string text = "", std::string shift = "", bool caps = false) {
    Element e;
    e.id = id, e.codes = std::move(codes), e.text = std::move(text), e.shiftText = std::move(shift), e.changeOnCaps = caps;
    e.outline = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    return e;
}

bool holds(const Json& a, const Json& b, std::string at, std::string& missing);
bool pairs(const Json& a, const Json& b, const std::string& at, std::string& missing) {
    for (size_t i = 0; i < b.size(); ++i)
        if (!holds(a[i], b[i], at + "/" + std::to_string(i), missing)) return false;
    return true;
}
// The same data, whatever the order; numbers compare by value.
bool holds(const Json& a, const Json& b, std::string at, std::string& missing) {
    if (a.empty() && b.empty()) return true;
    if (b.is_object()) {
        if (!a.is_object()) return missing = at, false;
        for (auto& [k, v] : b.items())
            if (k == "DefaultMouseIndicatorStyle") continue; // an older name, saved under the current one
            else if (!a.contains(k)) {
                if (!v.empty()) return missing = at + "/" + k, false;
            } else if (!holds(a[k], v, at + "/" + k, missing)) return false;
        return true;
    }
    if (b.is_array()) {
        if (!a.is_array() || a.size() != b.size()) return missing = at, false;
        auto byKey = [](Json l) {
            std::sort(l.begin(), l.end(), [](auto& x, auto& y) { return x.value("Key", 0) < y.value("Key", 0); });
            return l;
        };
        if (!b.empty() && b[0].is_object() && b[0].contains("Key")) return pairs(byKey(a), byKey(b), at, missing);
        return pairs(a, b, at, missing);
    }
    if (a.is_null() && b == "") return true;
    if (a.is_number() && b.is_number() && std::abs(a.get<double>() - b.get<double>()) < 1e-3) return true;
    if (a != b) return missing = at + " is " + a.dump() + ", was " + b.dump(), false;
    return true;
}
} // namespace

TEST_CASE("every bundled layout and style survives loading and saving") {
    int layouts = 0, styles = 0;
    for (auto& f : fs::recursive_directory_iterator(bundled)) {
        std::string name = utf8(f.path()), missing;
        CAPTURE(name);
        if (f.path().filename() == "keyboard.json") {
            std::string text = readFile(f.path());
            Layout l;
            REQUIRE_NOTHROW(l = parseLayout(text));
            CHECK(l.elements.size() > 0);
            CHECK(l.width > 0);
            std::string again = dump(l);
            CHECK(dump(parseLayout(again)) == again);
            CHECK_MESSAGE(holds(Json::parse(again), Json::parse(text.substr(text.find('{'))), "", missing), missing);
            ++layouts;
        } else if (f.path().extension() == ".style") {
            std::string text = readFile(f.path());
            Style s;
            REQUIRE_NOTHROW(s = parseStyle(text));
            std::string again = dump(s);
            CHECK(dump(parseStyle(again)) == again);
            CHECK_MESSAGE(holds(Json::parse(again), Json::parse(text.substr(text.find('{'))), "", missing), missing);
            ++styles;
        }
    }
    CHECK(layouts == 63);
    CHECK(styles == 28);
}

TEST_CASE("broken files give a readable error") {
    CHECK_THROWS_AS(parseLayout("{"), std::runtime_error);
    CHECK_THROWS_AS(parseLayout("[]"), std::runtime_error);
    CHECK_THROWS_AS(parseStyle("nothing"), std::runtime_error);
}

TEST_CASE("Linux and X11 key codes") {
    CHECK(fromEvdev(30) == 'A');
    CHECK(fromEvdev(16) == 'Q');
    CHECK(fromEvdev(28) == 0x0D);
    CHECK(fromEvdev(96) == CodeNumEnter);
    CHECK(fromEvdev(99) == 0x2C); // Print Screen
    CHECK(fromEvdev(81) == 0x63); // Num 3
    CHECK(fromEvdev(42) == 0xA0);
    CHECK(fromEvdev(54) == 0xA1);
    CHECK(fromEvdev(100) == 0xA5);
    // Issue 2: X11 counts 8 higher, so without the difference A lit up as L.
    for (int code = 1; code < 248; ++code) CHECK(fromX11(code + 8) == fromEvdev(code));
    CHECK(fromX11(38) == 'A');
}

TEST_CASE("macOS and Windows key codes") {
    CHECK(fromMac(0) == 'A');
    CHECK(fromMac(12) == 'Q');
    CHECK(fromMac(49) == 0x20);
    CHECK(fromMac(56) == 0xA0);
    CHECK(fromMac(60) == 0xA1);
    CHECK(fromMac(76) == CodeNumEnter);
    CHECK(fromWindows(0x10, 0x2A, false) == 0xA0);
    CHECK(fromWindows(0x10, 0x36, false) == 0xA1);
    CHECK(fromWindows(0x11, 0x1D, false) == 0xA2);
    CHECK(fromWindows(0x11, 0x1D, true) == 0xA3);
    CHECK(fromWindows(0x12, 0x38, true) == 0xA5);
    CHECK(fromWindows(0x0D, 0x1C, false) == 0x0D);
    CHECK(fromWindows(0x0D, 0x1C, true) == CodeNumEnter);
    CHECK(fromWindows('A', 0x1E, false) == 'A');
}

TEST_CASE("national keyboards move the keys, a Russian one does not") {
    CHECK(forKeyboard('Q', Keyboard::US) == 'Q');
    CHECK(forKeyboard('Q', Keyboard::French) == 'A');
    CHECK(forKeyboard('A', Keyboard::French) == 'Q');
    CHECK(forKeyboard('Y', Keyboard::German) == 'Z');
    CHECK(forKeyboard('Z', Keyboard::German) == 'Y');
}

TEST_CASE("the numpad of Windows stays the numpad when Num Lock is off") {
    int off[][2] = {{0x2D, 0x60}, {0x23, 0x61}, {0x28, 0x62}, {0x22, 0x63}, {0x25, 0x64}, {0x0C, 0x65},
                    {0x27, 0x66}, {0x24, 0x67}, {0x26, 0x68}, {0x21, 0x69}, {0x2E, 0x6E}};
    for (auto [sent, key] : off) CHECK(fromWindows(sent, 0x50, false) == key);
    CHECK(fromWindows(0x25, 0x4B, true) == 0x25); // the arrow itself
}

TEST_CASE("text follows Shift and Caps Lock") {
    State s;
    Element a = key(1, {'A'}, "a", "A", true), one = key(2, {'1'}, "1", "!");
    CHECK(s.textOf(a) == "a");
    s.key(0xA0, true, 0);
    CHECK(s.textOf(a) == "A");
    CHECK(s.textOf(one) == "!");
    s.locks(true, false, false);
    CHECK(s.textOf(a) == "a");
    CHECK(s.textOf(one) == "!");
    s.key(0xA0, false, 0);
    CHECK(s.textOf(a) == "A");
    CHECK(s.textOf(one) == "1");
    s.options.caps = Caps::Lower;
    CHECK(s.textOf(a) == "a");
    s.options.caps = Caps::Upper;
    CHECK(s.textOf(a) == "A");
}

TEST_CASE("combinations take over from single keys") {
    Layout l;
    l.elements = {key(1, {0xA2}), key(2, {'C'}), key(3, {0xA2, 'C'})};
    State s;
    s.key(0xA2, true, 0);
    CHECK(s.pressed(l.elements[0], l));
    CHECK_FALSE(s.pressed(l.elements[2], l));
    s.key('C', true, 0);
    CHECK_FALSE(s.pressed(l.elements[0], l));
    CHECK_FALSE(s.pressed(l.elements[1], l));
    CHECK(s.pressed(l.elements[2], l));
}

TEST_CASE("holds") {
    State s;
    s.options.pressHold = 100, s.options.scrollHold = 50;
    CHECK(s.key('A', true, 1000));
    CHECK_FALSE(s.key('A', false, 1010));
    CHECK(s.nextTick(1010) == 90);
    CHECK_FALSE(s.tick(1099));
    CHECK(s.keyDown('A'));
    CHECK(s.tick(1100));
    CHECK_FALSE(s.keyDown('A'));
    CHECK(s.nextTick(1100) == -1);
    s.scroll(0, 1, 2000), s.scroll(0, 2, 2020);
    CHECK(s.scrollCount(0) == 3);
    CHECK(s.nextTick(2020) == 50);
    CHECK(s.tick(2070));
    CHECK(s.scrollCount(0) == 0);
}

TEST_CASE("mouse speed comes to rest, so nothing keeps drawing") {
    State s;
    s.motion(160, 0);
    uint64_t now = 1000;
    s.tick(now);
    CHECK(s.speedX() > 0);
    for (int i = 0; i < 20; ++i) s.tick(now += 16);
    CHECK(s.speedX() == 0);
    CHECK(s.nextTick(now) == -1);
}

TEST_CASE("prompts show shortcuts, not what is typed") {
    State s;
    Prompts p;
    auto press = [&](int code, bool down) { s.key(code, down, 0), p.key(code, down, s, 0); };
    for (int c : {'P', 'A', 'S', 'S', '1'}) press(c, true), press(c, false);
    press(0xA0, true), press('W', true), press('W', false), press(0xA0, false);
    CHECK(p.list().empty());
    press(0xA2, true), press(0xA0, true), press('S', true), press('S', false), press(0xA0, false), press(0xA2, false);
    REQUIRE(p.list().size() == 1);
    CHECK(p.list()[0].keys == std::vector<std::string>{"Ctrl", "Shift", "S"});
    CHECK(p.tick(p.showMs + Prompts::FadeMs + 1));
    CHECK(p.list().empty());
}

TEST_CASE("a key that stays lit is not a key that is held") {
    State s;
    s.options.pressHold = 500;
    Prompts p;
    p.typing = true;
    auto press = [&](int code, bool down, uint64_t now) { s.key(code, down, now), p.key(code, down, s, now); };
    press(0xA2, true, 0), press('S', true, 10), press('S', false, 20), press(0xA2, false, 30);
    CHECK(s.keyDown(0xA2));
    CHECK_FALSE(s.held(0xA2));
    press('A', true, 100);
    REQUIRE(p.list().size() == 2);
    CHECK(p.list()[1].keys == std::vector<std::string>{"A"}); // not Ctrl + A
}

TEST_CASE("the keyboards in the program are unpacked, own files stay") {
    TempDir dir;
    fs::path own = dir.path / "Normal" / "us_qwerty" / "keyboard.json";
    writeFile(own, "mine");
    Bytes b = asset(Asset::Keyboards);
    CHECK(unpackMissing(b.data, b.size, dir.path) > 200);
    CHECK(readFile(own) == "mine");
    CHECK(unpackMissing(b.data, b.size, dir.path) == 0);
    fs::remove(own);
    CHECK(unpackMissing(b.data, b.size, dir.path) == 1);
    int n = 0;
    for (auto& f : fs::recursive_directory_iterator(bundled))
        if (f.is_regular_file()) {
            ++n;
            fs::path there = dir.path / fs::relative(f.path(), bundled);
            CHECK_MESSAGE(readFile(there) == readFile(f.path()), utf8(there));
        }
    CHECK(n > 200);
    Library lib(dir.path);
    CHECK(lib.entries().size() == 63);
    CHECK(lib.find("khyretos", "sofle-left"));
}

TEST_CASE("the bundled keyboards have mouse keys for buttons of the mouse only") {
    for (auto& f : fs::recursive_directory_iterator(bundled)) {
        if (f.path().filename() != "keyboard.json") continue;
        CAPTURE(utf8(f.path()));
        for (auto& e : parseLayout(readFile(f.path())).elements)
            if (e.kind == Kind::MouseButton)
                for (int c : e.codes) CHECK(c < 5);
    }
}

TEST_CASE("folders that differ in capitals only stay apart") {
    TempDir d;
    for (auto f : {"Test/b", "test/a", "Test/c", "test/d", "TEST/a", "other/x"}) writeFile(d.path / f / "keyboard.json", "{}");
    Library lib(d.path);
    size_t folders = 0; // one, on systems where these names are the same
    for (auto& f : fs::directory_iterator(d.path)) folders += f.is_directory();
    CHECK(lib.categories().size() == folders);
}

TEST_CASE("import finds keyboards at every depth") {
    TempDir a, b, c, d;
    CHECK(Library(a.path).import(source) == 63);
    CHECK(Library(b.path).import(bundled) == 63);
    Library one(c.path);
    CHECK(one.import(bundled / "khyretos" / "sofle-left") == 1);
    CHECK(one.find("khyretos", "sofle-left"));
    CHECK(Library(d.path).import(bundled / "khyretos") >= 1);
}

TEST_CASE("import never replaces or hides what has the same name") {
    TempDir from, to;
    std::string one = readFile(bundled / "Normal/us_qwerty/keyboard.json"), other = readFile(bundled / "khyretos/sofle-left/keyboard.json");
    fs::path pack = from.path / "keyboards";
    writeFile(pack / "Desk/k/keyboard.json", one), writeFile(pack / "Desk/k/s.style", dump(Style::standard()));
    writeFile(pack / "global/g.style", "a"), writeFile(pack / "Desk/images/p.png", "a");
    Library lib(to.path);
    auto count = [&] {
        int n = 0;
        for (auto& f : fs::recursive_directory_iterator(to.path)) n += f.is_regular_file();
        return n;
    };
    CHECK(lib.import(from.path) == 1);
    CHECK(count() == 4);
    CHECK(lib.import(from.path) == 1); // the same again adds nothing
    CHECK(count() == 4);

    writeFile(pack / "Desk/k/s.style", "b"), writeFile(pack / "global/g.style", "b");
    CHECK(lib.import(from.path) == 1);
    CHECK(lib.find("Desk", "k")->styles == std::vector<std::string>{"s", "s 2"});
    CHECK(readFile(lib.styleFile("Desk", "k", "s", false)) == dump(Style::standard()));
    CHECK(lib.globalStyles() == std::vector<std::string>{"g", "g 2"});

    writeFile(pack / "Desk/k/keyboard.json", other);
    CHECK(lib.import(from.path) == 1);
    CHECK(readFile(lib.layoutFile("Desk", "k")) == one);
    CHECK(readFile(lib.layoutFile("Desk", "k 2")) == other);

    // Another picture with the same name: the keyboard keeps its own.
    writeFile(pack / "Desk/images/p.png", "b");
    CHECK(lib.import(from.path) == 1);
    CHECK(readFile(findImage(to.path, "Desk", "k", "p.png")) == "a");
    CHECK(readFile(findImage(to.path, "Desk 2", "k", "p.png")) == "b");

    // Names that the library itself uses.
    CHECK(lib.taken("Global", "x"));
    CHECK(lib.taken("Desk", "images"));
    CHECK_FALSE(lib.taken("Desk", "new"));
    writeFile(from.path / "global/k/keyboard.json", one);
    CHECK(lib.import(from.path / "global" / "k") == 1);
    CHECK(lib.find("global 2", "k"));
}

TEST_CASE("import says so when it can't copy") {
    TempDir from, to;
    std::string one = readFile(bundled / "Normal/us_qwerty/keyboard.json");
    writeFile(from.path / "keyboards/Desk/k/keyboard.json", one), writeFile(from.path / "keyboards/Good/k/keyboard.json", one);
    writeFile(to.path / "Desk", "a file where the folder should come");
    Library lib(to.path);
    bool incomplete = false;
    CHECK(lib.import(from.path, &incomplete) == 1);
    CHECK(incomplete);
    CHECK_FALSE(lib.find("Desk", "k"));
    CHECK(lib.find("Good", "k"));
    writeFile(from.path / "keyboards/Good/images/deep/p.png", "a");
    for (int i = 0; i < 2; ++i) { // what is there already is no mistake
        CHECK(lib.import(from.path / "keyboards/Good", &incomplete) == 1);
        CHECK_FALSE(incomplete);
        CHECK(readFile(to.path / "Good/images/deep/p.png") == "a");
    }
}

TEST_CASE("keys with the same number, or without one, all stay") {
    Layout l = parseLayout(R"({"Elements":[{"Id":3,"KeyCodes":[65]},{"Id":3,"KeyCodes":[66]},{"KeyCodes":[67]},{"KeyCodes":[1e300]}]})");
    REQUIRE(l.elements.size() == 4);
    CHECK(l.elements[0].id == 3);
    CHECK(l.elements[1].id == 4);
    CHECK(l.elements[2].id == 5);
    CHECK(l.elements[3].id == 6);
    CHECK(parseLayout(dump(l)).elements.size() == 4);
}

TEST_CASE("a name that isn't text doesn't stop the saving") {
    Style s;
    s.backgroundImage = "\xff.png", s.background = {1, 2, 3};
    CHECK(parseStyle(dump(s)).background == Color{1, 2, 3});
}

TEST_CASE("settings of the old program load and new ones survive") {
    Settings s = Settings::parse(R"({"MouseSensitivity":80,"ScrollHold":70,"LoadedCategory":"khyretos",
        "LoadedKeyboard":"sofle-left","LoadedStyle":"kees","Y":2155,"X":"wrong","Unknown":[1]})");
    CHECK(s.mouseSensitivity == 80);
    CHECK(s.keyboard == "sofle-left");
    CHECK(s.y == 2155);
    CHECK(s.x == -1);
    s.background = Settings::Transparent;
    s.panelKeys = {0x70};
    s.promptKey = {1, 2, 255};
    Settings t = Settings::parse(s.dump());
    CHECK(t.background == Settings::Transparent);
    CHECK(t.panelKeys == std::vector<int>{0x70});
    CHECK(t.promptKey == Color{1, 2, 255});
    CHECK(t.dump() == s.dump());
    CHECK(Json::parse(t.dump())["Unknown"][0] == 1);
    CHECK(Settings::parse("broken").scale == 100);
}

TEST_CASE("file names") {
    CHECK(fileName("a/b:c") == "a_b_c");
    CHECK(fileName("con") == "con_");
    CHECK(fileName("com7.x") == "com7.x_");
    CHECK(fileName("../x") == ".._x");
    CHECK(fileName("name. ") == "name");
}

TEST_CASE("input: fine wheels add up and one wake is enough") {
    int wakes = 0;
    Input in([&] { ++wakes; });
    in.wheel(0, 60), in.wheel(0, 60), in.wheel(0, 30);
    in.push({.type = InputEvent::Key, .code = 'A', .down = true});
    CHECK(wakes == 1);
    auto b = in.take();
    REQUIRE(b.events.size() == 2);
    CHECK(b.events[0].steps == 1);
    in.motion(5, 5);
    CHECK(wakes == 1); // nobody shows the mouse
    in.wantMotion = true;
    in.motion(5, 5);
    CHECK(wakes == 2);
    CHECK(in.take().dx == 5);
}
