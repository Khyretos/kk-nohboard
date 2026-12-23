// Reading keys on Linux and talking to Hyprland. The devices are pipes in a folder of the test; what
// the kernel would say about them comes from the ioctl() below.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include "app/platform/hyprland.h"
#include "watch.h"

#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <thread>

using namespace kk;
namespace fs = std::filesystem;

namespace {
struct Kernel { // what is behind one device file
    std::map<int, std::set<int>> has; // event type: codes
    std::set<int> down, leds;
    int max = 1000;
};
std::mutex kernelLock;
std::map<std::string, Kernel> kernel;
} // namespace

extern "C" int ioctl(int fd, unsigned long request, ...) noexcept {
    va_list l;
    va_start(l, request);
    void* out = va_arg(l, void*);
    va_end(l);
    char path[512] = {};
    if (readlink(("/proc/self/fd/" + std::to_string(fd)).c_str(), path, sizeof path - 1) > 0) {
        std::lock_guard g(kernelLock);
        if (auto it = kernel.find(path); it != kernel.end() && _IOC_TYPE(request) == 'E') {
            Kernel& k = it->second;
            unsigned nr = _IOC_NR(request), size = _IOC_SIZE(request);
            if (nr >= 0x40) return static_cast<input_absinfo*>(out)->maximum = k.max, 0; // EVIOCGABS
            std::set<int> codes = nr == 0x18 ? k.down : nr == 0x19 ? k.leds : k.has[int(nr) - 0x20];
            for (int c : codes)
                if (unsigned(c / 8) < size) static_cast<unsigned char*>(out)[c / 8] |= (unsigned char)(1 << c % 8);
            return int(size);
        }
    }
    static auto real = reinterpret_cast<int (*)(int, unsigned long, ...)>(dlsym(RTLD_NEXT, "ioctl"));
    return real(fd, request, out);
}

namespace {
struct Devices {
    fs::path dir;
    std::map<std::string, int> pipes;
    Devices() {
        char name[] = "/tmp/kk-input-XXXXXX";
        dir = mkdtemp(name);
        setenv("KK_INPUT_DIR", dir.c_str(), 1);
    }
    ~Devices() {
        for (auto& [n, fd] : pipes) close(fd);
        std::lock_guard g(kernelLock);
        kernel.clear();
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
    void add(const std::string& name, Kernel k) {
        std::string path = dir / name;
        {
            std::lock_guard g(kernelLock);
            kernel[path] = std::move(k);
        }
        REQUIRE(mkfifo((path + ".new").c_str(), 0600) == 0);
        pipes[name] = open((path + ".new").c_str(), O_RDWR | O_CLOEXEC);
        fs::rename(path + ".new", path);
        chmod(path.c_str(), 0600); // udev does this a moment later; it is what the program waits for
    }
    void send(const std::string& name, int type, int code, int value) {
        input_event e{};
        e.type = __u16(type), e.code = __u16(code), e.value = value;
        REQUIRE(write(pipes.at(name), &e, sizeof e) == sizeof e);
    }
    void unplug(const std::string& name) {
        fs::remove(dir / name);
        close(pipes.at(name));
        pipes.erase(name);
    }
};
Kernel keyboard() { return {{{EV_KEY, {KEY_A, KEY_S, KEY_LEFTSHIFT, KEY_CAPSLOCK}}, {EV_LED, {LED_CAPSL, LED_NUML}}}, {}, {}}; }
Kernel mouse(bool fine) {
    Kernel k{{{EV_KEY, {BTN_LEFT, BTN_RIGHT}}, {EV_REL, {REL_X, REL_Y, REL_WHEEL, REL_HWHEEL}}}, {}, {}};
    if (fine) k.has[EV_REL].insert({REL_WHEEL_HI_RES, REL_HWHEEL_HI_RES});
    return k;
}
} // namespace

TEST_CASE("keys, repeats and the lights of the keyboard") {
    Devices d;
    Kernel k = keyboard();
    k.down = {KEY_LEFTSHIFT}, k.leds = {LED_NUML};
    d.add("event0", k);
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    CHECK(w.gets("+160")); // was already held
    CHECK(w.locks.num);
    d.send("event0", EV_KEY, KEY_A, 1), d.send("event0", EV_KEY, KEY_A, 2), d.send("event0", EV_KEY, KEY_A, 0);
    CHECK(w.gets("+65 -65"));
    {
        std::lock_guard g(kernelLock);
        kernel[d.dir / "event0"].leds = {LED_CAPSL};
    }
    d.send("event0", EV_LED, LED_CAPSL, 1);
    CHECK(w.until([&] { return w.locks.caps && !w.locks.num; }));
    // The kernel dropped events: ask it what is down now.
    {
        std::lock_guard g(kernelLock);
        kernel[d.dir / "event0"].down = {KEY_S};
    }
    d.send("event0", EV_SYN, SYN_DROPPED, 0);
    CHECK(w.gets("+83 -160"));
}

TEST_CASE("a key that is down on two keyboards is let go once") {
    Devices d;
    d.add("event0", keyboard()), d.add("event1", keyboard());
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    d.send("event0", EV_KEY, KEY_A, 1);
    CHECK(w.gets("+65"));
    d.send("event1", EV_KEY, KEY_A, 1);
    d.send("event1", EV_KEY, KEY_S, 1);
    CHECK(w.gets("+83"));
    d.send("event1", EV_KEY, KEY_A, 0), d.send("event1", EV_KEY, KEY_S, 0);
    CHECK(w.gets("-83"));
    d.send("event0", EV_KEY, KEY_A, 0);
    CHECK(w.gets("-65"));
}

TEST_CASE("mouse: buttons, movement, coarse and fine wheels") {
    Devices d;
    d.add("event0", mouse(false)), d.add("event1", mouse(true));
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    int codes[] = {BTN_LEFT, BTN_RIGHT, BTN_MIDDLE, BTN_SIDE, BTN_EXTRA};
    for (int c : codes) d.send("event0", EV_KEY, c, 1), d.send("event0", EV_KEY, c, 0);
    CHECK(w.gets("b0+ b0- b1+ b1- b2+ b2- b3+ b3- b4+ b4-"));
    d.send("event0", EV_KEY, BTN_TRIGGER, 1); // of a game pad
    d.send("event0", EV_REL, REL_X, 4), d.send("event0", EV_REL, REL_Y, -6);
    CHECK(w.until([&] { return w.dx == 4 && w.dy == -6; }));
    d.send("event0", EV_REL, REL_WHEEL, 1), d.send("event0", EV_REL, REL_WHEEL, -2), d.send("event0", EV_REL, REL_HWHEEL, 1), d.send("event0", EV_REL, REL_HWHEEL, -1);
    CHECK(w.gets("w0x1 w1x2 w2x1 w3x1"));
    // A fine wheel reports both ways; only one may count.
    d.send("event1", EV_REL, REL_WHEEL_HI_RES, 60), d.send("event1", EV_REL, REL_WHEEL_HI_RES, 60), d.send("event1", EV_REL, REL_WHEEL, 1);
    d.send("event1", EV_REL, REL_HWHEEL_HI_RES, -120), d.send("event1", EV_REL, REL_HWHEEL, -1);
    CHECK(w.gets("w0x1 w3x1"));
}

TEST_CASE("a touchpad only counts while it is touched, a tablet always") {
    Devices d;
    d.add("event0", {{{EV_KEY, {BTN_LEFT, BTN_TOUCH, BTN_TOOL_FINGER}}, {EV_ABS, {ABS_X, ABS_Y}}}, {}, {}});
    d.add("event1", {{{EV_KEY, {BTN_LEFT}}, {EV_ABS, {ABS_X, ABS_Y}}}, {}, {}});
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    d.send("event0", EV_ABS, ABS_X, 100), d.send("event0", EV_ABS, ABS_X, 600);
    d.send("event0", EV_KEY, BTN_TOUCH, 1), d.send("event0", EV_ABS, ABS_X, 100), d.send("event0", EV_ABS, ABS_X, 600);
    CHECK(w.until([&] { return w.dx == 960; })); // half of the pad is half of a common screen
    d.send("event0", EV_KEY, BTN_TOOL_DOUBLETAP, 1), d.send("event0", EV_ABS, ABS_X, 0); // a second finger is no jump
    d.send("event1", EV_ABS, ABS_Y, 0), d.send("event1", EV_ABS, ABS_Y, 500), d.send("event1", EV_ABS, ABS_PRESSURE, 9);
    CHECK(w.until([&] { return w.dy == 540; }));
    CHECK(w.dx == 960);
}

TEST_CASE("plugging in and out") {
    Devices d;
    d.add("event0", keyboard());
    d.add("event7", {{{EV_KEY, {BTN_TRIGGER}}}, {}, {}}); // a game pad: not a keyboard, not a mouse
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    d.add("event1", keyboard());
    d.send("event1", EV_KEY, KEY_S, 1);
    CHECK(w.gets("+83"));
    d.unplug("event1");
    CHECK(w.gets("-83")); // nothing stays lit
    d.unplug("event0");
    CHECK(w.level(InputStatus::NoDevices));
    d.add("event2", keyboard());
    CHECK(w.level(InputStatus::Working));
}

TEST_CASE("no devices and no X11: it says what to do") {
    std::string display = std::getenv("DISPLAY") ? std::getenv("DISPLAY") : "";
    unsetenv("DISPLAY");
    Devices d;
    {
        Watch w;
        w.input.start();
        CHECK(w.level(InputStatus::NoDevices));
    }
    if (getuid() != 0) { // root may read everything
        std::ofstream(d.dir / "event0");
        chmod((d.dir / "event0").c_str(), 0);
        Watch w;
        w.input.start();
        CHECK(w.level(InputStatus::Blocked));
    }
    if (!display.empty()) setenv("DISPLAY", display.c_str(), 1);
}

TEST_CASE("X11 when the devices can't be read" * doctest::skip(!std::getenv("DISPLAY"))) {
    Devices none;
    Display* x = XOpenDisplay(nullptr);
    REQUIRE(x);
    auto key = [&](int code, bool down) { XTestFakeKeyEvent(x, unsigned(code + 8), down, 0), XFlush(x); };
    auto button = [&](unsigned b) { XTestFakeButtonEvent(x, b, True, 0), XTestFakeButtonEvent(x, b, False, 0), XFlush(x); };
    Watch w;
    std::string wayland = std::getenv("WAYLAND_DISPLAY") ? std::getenv("WAYLAND_DISPLAY") : "";
    SUBCASE("on X11") {
        unsetenv("WAYLAND_DISPLAY");
        w.input.start();
        REQUIRE(w.level(InputStatus::Working));
        key(KEY_A, true), key(KEY_A, false);
        CHECK(w.gets("+65 -65")); // issue 2: this was L
        for (unsigned b = 1; b <= 9; ++b) button(b);
        CHECK(w.gets("b0+ b0- b2+ b2- b1+ b1- w0x1 w1x1 w3x1 w2x1 b3+ b3- b4+ b4-"));
        XTestFakeRelativeMotionEvent(x, 5, 3, 0), XFlush(x);
        CHECK(w.until([&] { return w.dx == 5 && w.dy == 3; }));
        key(KEY_CAPSLOCK, true), key(KEY_CAPSLOCK, false);
        CHECK(w.until([&] { return w.locks.caps; }));
        key(KEY_CAPSLOCK, true), key(KEY_CAPSLOCK, false);
        CHECK(w.until([&] { return !w.locks.caps; }));
    }
    SUBCASE("on Wayland it sees only a part, and says so") {
        setenv("WAYLAND_DISPLAY", "wayland-1", 1);
        w.input.start();
        CHECK(w.level(InputStatus::Limited));
        CHECK_FALSE(w.input.status().text.empty());
        unsetenv("WAYLAND_DISPLAY");
    }
    if (!wayland.empty()) setenv("WAYLAND_DISPLAY", wayland.c_str(), 1);
    XCloseDisplay(x);
}

// ---- Hyprland ----

namespace {
struct FakeHyprland {
    fs::path dir;
    int commands, events, client = -1;
    std::string answer = "ok";
    std::atomic<bool> on{true};
    std::mutex lock;
    std::vector<std::string> asked;
    std::thread thread;

    static int listenAt(const fs::path& p) {
        sockaddr_un a{};
        a.sun_family = AF_UNIX;
        std::strcpy(a.sun_path, p.c_str());
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        REQUIRE(bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0);
        listen(fd, 4);
        return fd;
    }
    FakeHyprland() {
        char name[] = "/tmp/kk-hypr-XXXXXX";
        dir = mkdtemp(name);
        fs::create_directories(dir / "hypr/fake");
        commands = listenAt(dir / "hypr/fake/.socket.sock"), events = listenAt(dir / "hypr/fake/.socket2.sock");
        setenv("XDG_RUNTIME_DIR", dir.c_str(), 1), setenv("HYPRLAND_INSTANCE_SIGNATURE", "fake", 1);
        thread = std::thread([this] {
            for (int c; (c = accept(commands, nullptr, nullptr)) >= 0; close(c)) {
                char buf[8192];
                ssize_t n = recv(c, buf, sizeof buf, 0);
                std::lock_guard g(lock);
                asked.emplace_back(buf, size_t(std::max<ssize_t>(n, 0)));
                send(c, answer.data(), answer.size(), MSG_NOSIGNAL);
            }
        });
    }
    ~FakeHyprland() {
        shutdown(commands, SHUT_RDWR), thread.join();
        close(commands), close(events);
        if (client >= 0) close(client);
        unsetenv("HYPRLAND_INSTANCE_SIGNATURE");
        fs::remove_all(dir);
    }
    std::string last() {
        std::lock_guard g(lock);
        return asked.empty() ? "" : asked.back();
    }
};
bool has(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }
} // namespace

TEST_CASE("Hyprland gets rules for the keyboard, its menu and the key prompts only") {
    CHECK_FALSE(hyprland::running());
    CHECK_FALSE(hyprland::apply({}));
    FakeHyprland h;
    CHECK(hyprland::running());
    CHECK(hyprland::apply({true, false, true, false}));
    std::string s = h.last();
    CHECK(s.rfind("/eval ", 0) == 0);
    CHECK(has(s, R"(name = "kk-nohboard-keys-top", enabled = true, match = { class = "^kk-nohboard-keys$" }, pin = true)"));
    CHECK(has(s, R"(name = "kk-nohboard-keys-through", enabled = false)"));
    CHECK(has(s, R"(name = "kk-nohboard-prompts-through", enabled = true)"));
    CHECK(has(s, R"(name = "kk-nohboard-menu-top", enabled = true, match = { class = "^kk-nohboard-menu$" }, pin = true)"));
    CHECK(has(s, R"(name = "kk-nohboard-menu", enabled = true, match = { class = "^kk-nohboard-menu$" }, float = true, allows_input = true)"));
    CHECK(has(s, R"(name = "kk-nohboard-panel", enabled = true, match = { class = "^kk-nohboard$" }, float = true)"));
    CHECK(has(s, R"(name = "kk-nohboard-panel-top", enabled = true, match = { class = "^kk-nohboard$" }, pin = true)"));
    CHECK(has(s, R"(name = "kk-nohboard-files", enabled = false)"));
    CHECK(hyprland::apply({false, true, false, true}));
    s = h.last();
    CHECK(has(s, R"(name = "kk-nohboard-keys-top", enabled = false)"));
    CHECK(has(s, R"(name = "kk-nohboard-menu-top", enabled = false)"));
    CHECK(has(s, R"(name = "kk-nohboard-panel-top", enabled = false)"));
    CHECK(has(s, R"(name = "kk-nohboard-prompts-placing", enabled = true)"));
    hyprland::pin(hyprland::kKeys, false);
    CHECK(has(h.last(), R"(window = "class:^kk-nohboard-keys$", action = "off")"));
    hyprland::raise(hyprland::kPanel);
    CHECK(has(h.last(), R"(alter_zorder({ mode = "top", window = "class:^kk-nohboard$" }))"));
    CHECK(hyprland::apply({.onTop = false, .files = true}));
    CHECK(has(h.last(), R"(name = "kk-nohboard-files", enabled = true)"));
    h.answer = "unknown request"; // before 0.55
    CHECK_FALSE(hyprland::apply({}));
}

TEST_CASE("Hyprland read its settings again") {
    FakeHyprland h;
    static std::atomic<int> times;
    times = 0;
    hyprland::onReload([](void* n) { ++*static_cast<std::atomic<int>*>(n); }, &times);
    h.client = accept(h.events, nullptr, nullptr);
    std::string s = "workspace>>2\nconfigrel";
    send(h.client, s.data(), s.size(), 0);
    usleep(50'000);
    CHECK(times == 0);
    s = "oaded>>\nactivewindow>>x\n";
    send(h.client, s.data(), s.size(), 0);
    for (int i = 0; i < 100 && !times; ++i) usleep(10'000);
    CHECK(times == 1);
    hyprland::stop();
    hyprland::stop(); // twice does no harm
}

TEST_CASE("a Hyprland that is gone is no problem") {
    setenv("HYPRLAND_INSTANCE_SIGNATURE", "gone", 1);
    CHECK_FALSE(hyprland::apply({}));
    hyprland::onReload([](void*) {}, nullptr);
    setenv("HYPRLAND_INSTANCE_SIGNATURE", std::string(200, 'x').c_str(), 1); // too long for a socket
    CHECK_FALSE(hyprland::apply({}));
    unsetenv("HYPRLAND_INSTANCE_SIGNATURE");
}
