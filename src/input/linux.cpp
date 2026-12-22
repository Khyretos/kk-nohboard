// Linux. Reads /dev/input directly, which works the same on Wayland and X11 and needs the "input"
// group. Without that access it falls back to XInput2, which needs no rights but, on Wayland,
// only sees keys that go to X11 programs.
#include "input.h"
#include "../core/keys.h"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <bitset>
#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <thread>

namespace kk {
namespace {

using KeyBits = std::bitset<KEY_CNT>;

template <size_t N> std::bitset<N> bits(int fd, unsigned long request) {
    unsigned char raw[(N + 7) / 8] = {};
    std::bitset<N> out;
    if (ioctl(fd, request, raw) < 0) return out;
    for (size_t i = 0; i < N; ++i) out[i] = raw[i / 8] >> (i % 8) & 1;
    return out;
}

int buttonOf(int code) {
    switch (code) {
    case BTN_LEFT: return 0;
    case BTN_RIGHT: return 1;
    case BTN_MIDDLE: return 2;
    case BTN_SIDE:
    case BTN_BACK: return 3;
    case BTN_EXTRA:
    case BTN_FORWARD: return 4;
    }
    return -1;
}

struct Device {
    int fd = -1;
    KeyBits down;
    bool fineWheel = false, fineHWheel = false, leds = false;
    bool pad = false, touching = false; // touchpad
    bool absolute = false;              // tablet or virtual machine
    int absX = 0, absY = 0, rangeX = 1, rangeY = 1;
    bool hasX = false, hasY = false;
};

class LinuxReader : public Input::Reader {
public:
    explicit LinuxReader(Input& in) : in_(in), stop_(eventfd(0, EFD_CLOEXEC)), thread_([this] { run(); }) {}
    ~LinuxReader() override {
        uint64_t one = 1;
        [[maybe_unused]] auto n = write(stop_, &one, sizeof one);
        thread_.join();
        close(stop_);
    }

private:
    Input& in_;
    int stop_;
    std::map<std::string, Device> devices_;
    std::map<int, int> held_; // on how many devices a key is down
    int denied_ = 0;
    std::string dir_ = std::getenv("KK_INPUT_DIR") ? std::getenv("KK_INPUT_DIR") : "/dev/input"; // for tests
    std::thread thread_;

    void run() {
        scan();
        if (devices_.empty() && runX11()) return;
        report();
        runEvdev();
    }

    void report() {
        if (!devices_.empty()) in_.setStatus(InputStatus::Working, "");
        else if (denied_)
            in_.setStatus(InputStatus::Blocked,
                          "This account may not read the keyboard yet. Run the command below once, then log out and in again.");
        else in_.setStatus(InputStatus::NoDevices, "No keyboard or mouse found. Plug one in and it starts by itself.");
    }

    // ---- /dev/input ----

    void scan() {
        denied_ = 0;
        std::error_code ec;
        for (auto& f : std::filesystem::directory_iterator(dir_, ec)) {
            std::string path = f.path();
            if (f.path().filename().string().rfind("event", 0) == 0 && !devices_.contains(path)) open(path);
        }
    }

    void open(const std::string& path) {
        int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) {
            denied_ += errno == EACCES || errno == EPERM;
            return;
        }
        auto keys = bits<KEY_CNT>(fd, EVIOCGBIT(EV_KEY, (KEY_CNT + 7) / 8));
        auto rel = bits<REL_CNT>(fd, EVIOCGBIT(EV_REL, (REL_CNT + 7) / 8));
        auto abs = bits<ABS_CNT>(fd, EVIOCGBIT(EV_ABS, (ABS_CNT + 7) / 8));
        // Everything below BTN_MISC and from KEY_OK up is a key; in between are buttons of mice and game pads.
        bool hasKey = false;
        for (int k = 1; k < KEY_CNT; ++k) hasKey |= keys[size_t(k)] && (k < BTN_MISC || k >= KEY_OK);
        bool mouse = keys[BTN_LEFT];
        if (!hasKey && !mouse && !rel[REL_WHEEL]) {
            close(fd);
            return;
        }
        Device d;
        d.fd = fd;
        d.fineWheel = rel[REL_WHEEL_HI_RES], d.fineHWheel = rel[REL_HWHEEL_HI_RES];
        d.leds = bits<LED_CNT>(fd, EVIOCGBIT(EV_LED, (LED_CNT + 7) / 8))[LED_CAPSL];
        if (mouse && abs[ABS_X] && abs[ABS_Y]) {
            d.pad = keys[BTN_TOOL_FINGER];
            d.absolute = !d.pad && !keys[BTN_TOUCH];
            input_absinfo x{}, y{};
            ioctl(fd, EVIOCGABS(ABS_X), &x), ioctl(fd, EVIOCGABS(ABS_Y), &y);
            d.rangeX = std::max(1, x.maximum - x.minimum), d.rangeY = std::max(1, y.maximum - y.minimum);
        }
        if (d.leds) readLeds(fd);
        resync(devices_[path] = d);
    }

    void readLeds(int fd) {
        auto led = bits<LED_CNT>(fd, EVIOCGLED((LED_CNT + 7) / 8));
        in_.setLocks(led[LED_CAPSL], led[LED_NUML], led[LED_SCROLLL]);
    }

    void change(Device& d, int code, bool down) {
        if (code < 0 || code >= KEY_CNT || d.down[size_t(code)] == down) return;
        int button = buttonOf(code);
        if (button < 0 && code >= BTN_MISC && code < KEY_OK) return;
        d.down[size_t(code)] = down;
        int& n = held_[code];
        n += down ? 1 : -1;
        if (n != (down ? 1 : 0)) return; // also down on another device
        if (button >= 0) in_.push({.type = InputEvent::Button, .code = button, .down = down});
        else in_.push({.type = InputEvent::Key, .code = fromEvdev(code), .down = down});
    }

    void resync(Device& d) {
        auto now = bits<KEY_CNT>(d.fd, EVIOCGKEY((KEY_CNT + 7) / 8));
        for (int k = 0; k < KEY_CNT; ++k) change(d, k, now[size_t(k)]);
    }

    void event(Device& d, const input_event& e) {
        switch (e.type) {
        case EV_KEY:
            if (e.code == BTN_TOUCH) d.touching = e.value, d.hasX = d.hasY = false;
            if ((e.code == BTN_TOOL_DOUBLETAP || e.code == BTN_TOOL_FINGER)) d.hasX = d.hasY = false;
            if (e.value != 2) change(d, e.code, e.value != 0);
            break;
        case EV_REL:
            switch (e.code) {
            case REL_X: in_.motion(e.value, 0); break;
            case REL_Y: in_.motion(0, e.value); break;
            case REL_WHEEL_HI_RES: in_.wheel(e.value > 0 ? 0 : 1, std::abs(e.value)); break;
            case REL_HWHEEL_HI_RES: in_.wheel(e.value > 0 ? 2 : 3, std::abs(e.value)); break;
            case REL_WHEEL:
                if (!d.fineWheel) in_.wheel(e.value > 0 ? 0 : 1, 120 * std::abs(e.value));
                break;
            case REL_HWHEEL:
                if (!d.fineHWheel) in_.wheel(e.value > 0 ? 2 : 3, 120 * std::abs(e.value));
                break;
            }
            break;
        case EV_ABS:
            if ((e.code != ABS_X && e.code != ABS_Y) || !(d.absolute || (d.pad && d.touching))) break;
            {
                bool x = e.code == ABS_X;
                int& last = x ? d.absX : d.absY;
                bool& has = x ? d.hasX : d.hasY;
                // The width of a tablet or touchpad counts as the width of a common screen.
                double step = double(e.value - last) * (x ? 1920.0 / d.rangeX : 1080.0 / d.rangeY);
                if (has) in_.motion(x ? step : 0, x ? 0 : step);
                last = e.value, has = true;
            }
            break;
        case EV_LED: readLeds(d.fd); break;
        case EV_SYN:
            if (e.code == SYN_DROPPED) resync(d);
            break;
        }
    }

    void remove(std::map<std::string, Device>::iterator it) {
        for (int k = 0; k < KEY_CNT; ++k) change(it->second, k, false);
        close(it->second.fd);
        devices_.erase(it);
    }

    void runEvdev() {
        int watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        // IN_ATTRIB: udev sets the rights a moment after the device appears.
        inotify_add_watch(watch, dir_.c_str(), IN_CREATE | IN_ATTRIB);
        for (;;) {
            std::vector<pollfd> fds{{stop_, POLLIN, 0}, {watch, POLLIN, 0}};
            std::vector<std::string> paths;
            for (auto& [path, d] : devices_) fds.push_back({d.fd, POLLIN, 0}), paths.push_back(path);
            if (poll(fds.data(), nfds_t(fds.size()), -1) < 0 && errno != EINTR) break;
            if (fds[0].revents) break;
            for (size_t i = 2; i < fds.size(); ++i) {
                if (!fds[i].revents) continue;
                auto it = devices_.find(paths[i - 2]);
                input_event buf[64];
                ssize_t n;
                while ((n = read(fds[i].fd, buf, sizeof buf)) > 0)
                    for (size_t k = 0; k < size_t(n) / sizeof *buf; ++k) event(it->second, buf[k]);
                if (n == 0 || (errno != EAGAIN && errno != EINTR)) {
                    remove(it);
                    report();
                }
            }
            if (fds[1].revents) {
                alignas(inotify_event) char buf[4096];
                while (read(watch, buf, sizeof buf) > 0) {}
                scan();
                report();
            }
        }
        close(watch);
        while (!devices_.empty()) remove(devices_.begin());
    }

    // ---- XInput2, loaded only when it is needed ----

    bool runX11() {
        void* x11 = dlopen("libX11.so.6", RTLD_LAZY);
        void* xi = dlopen("libXi.so.6", RTLD_LAZY);
        if (!x11 || !xi) return false;
#define KK_LOAD(lib, name) auto name##_ = reinterpret_cast<decltype(&name)>(dlsym(lib, #name))
        KK_LOAD(x11, XOpenDisplay);
        KK_LOAD(x11, XCloseDisplay);
        KK_LOAD(x11, XDefaultRootWindow);
        KK_LOAD(x11, XQueryExtension);
        KK_LOAD(x11, XConnectionNumber);
        KK_LOAD(x11, XPending);
        KK_LOAD(x11, XNextEvent);
        KK_LOAD(x11, XGetEventData);
        KK_LOAD(x11, XFreeEventData);
        KK_LOAD(x11, XFlush);
        KK_LOAD(x11, XkbGetIndicatorState);
        KK_LOAD(xi, XISelectEvents);
        KK_LOAD(xi, XIQueryVersion);
#undef KK_LOAD
        Display* dpy = XOpenDisplay_ && XISelectEvents_ ? XOpenDisplay_(nullptr) : nullptr;
        if (!dpy) return false;
        int opcode = 0, a = 0, b = 0, major = 2, minor = 1;
        if (!XQueryExtension_(dpy, "XInputExtension", &opcode, &a, &b) || XIQueryVersion_(dpy, &major, &minor) != Success) {
            XCloseDisplay_(dpy);
            return false;
        }
        unsigned char mask[XIMaskLen(XI_LASTEVENT)] = {};
        for (int e : {XI_RawKeyPress, XI_RawKeyRelease, XI_RawButtonPress, XI_RawButtonRelease, XI_RawMotion}) XISetMask(mask, e);
        XIEventMask m{XIAllMasterDevices, sizeof mask, mask};
        XISelectEvents_(dpy, XDefaultRootWindow_(dpy), &m, 1);
        XFlush_(dpy);

        auto locks = [&] {
            unsigned s = 0;
            XkbGetIndicatorState_(dpy, XkbUseCoreKbd, &s);
            in_.setLocks(s & 1, s & 2, s & 4);
        };
        locks();
        bool wayland = std::getenv("WAYLAND_DISPLAY") != nullptr;
        in_.setStatus(wayland ? InputStatus::Limited : InputStatus::Working,
                      wayland ? "Only keys typed in older (X11) programs are seen. For all programs, run the command below "
                                "once, then log out and in again."
                              : "");
        for (bool on = true; on;) {
            while (XPending_(dpy)) {
                XEvent ev;
                XNextEvent_(dpy, &ev);
                auto* c = &ev.xcookie;
                if (c->type != GenericEvent || c->extension != opcode || !XGetEventData_(dpy, c)) continue;
                auto* raw = static_cast<XIRawEvent*>(c->data);
                bool down = c->evtype == XI_RawKeyPress || c->evtype == XI_RawButtonPress;
                switch (c->evtype) {
                case XI_RawKeyPress:
                case XI_RawKeyRelease:
                    if (!(raw->flags & XIKeyRepeat)) {
                        in_.push({.type = InputEvent::Key, .code = fromX11(raw->detail), .down = down});
                        locks();
                    }
                    break;
                case XI_RawButtonPress:
                case XI_RawButtonRelease:
                    if (raw->detail >= 4 && raw->detail <= 7) { // the wheel is four buttons in X11
                        static const int dir[] = {0, 1, 3, 2};
                        if (down) in_.wheel(dir[raw->detail - 4], 120);
                    } else {
                        static const int button[] = {-1, 0, 2, 1, -1, -1, -1, -1, 3, 4};
                        if (raw->detail < 10 && button[raw->detail] >= 0)
                            in_.push({.type = InputEvent::Button, .code = button[raw->detail], .down = down});
                    }
                    break;
                case XI_RawMotion: {
                    double d[2] = {};
                    const double* v = raw->valuators.values;
                    for (int i = 0; i < std::min(2, raw->valuators.mask_len * 8); ++i)
                        if (XIMaskIsSet(raw->valuators.mask, i)) d[i] = *v++;
                    in_.motion(d[0], d[1]);
                    break;
                }
                }
                XFreeEventData_(dpy, c);
            }
            pollfd p[] = {{stop_, POLLIN, 0}, {XConnectionNumber_(dpy), POLLIN, 0}};
            poll(p, 2, -1);
            if (p[0].revents || p[1].revents & (POLLERR | POLLHUP)) on = false;
        }
        XCloseDisplay_(dpy);
        return true;
    }
};

} // namespace

std::unique_ptr<Input::Reader> createReader(Input& input) { return std::make_unique<LinuxReader>(input); }

} // namespace kk
