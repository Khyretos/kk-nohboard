// Windows. Raw Input instead of a keyboard hook: a hook sits in the path of every key press on the
// computer and slows it down, Raw Input only listens.
#include "input.h"
#include "../core/keys.h"

#include <windows.h>

#include <future>
#include <thread>

namespace kk {
namespace {

class WindowsReader : public Input::Reader {
public:
    explicit WindowsReader(Input& in) : in_(in) {
        std::promise<HWND> ready;
        auto window = ready.get_future();
        thread_ = std::thread([this, &ready] { run(ready); });
        window_ = window.get();
    }
    ~WindowsReader() override {
        if (window_) PostMessageW(window_, WM_CLOSE, 0, 0);
        thread_.join();
    }

private:
    Input& in_;
    HWND window_ = nullptr;
    std::thread thread_;
    bool caps_ = false, num_ = false, scroll_ = false;
    bool down_[256 + 2048] = {};
    POINT last_{};
    bool hasLast_ = false;

    void run(std::promise<HWND>& ready) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"KKNohBoardInput";
        RegisterClassW(&wc);
        HWND w = CreateWindowExW(0, wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        RAWINPUTDEVICE d[] = {{1, 6, RIDEV_INPUTSINK, w}, {1, 2, RIDEV_INPUTSINK, w}};
        bool ok = w && RegisterRawInputDevices(d, 2, sizeof *d);
        caps_ = GetKeyState(VK_CAPITAL) & 1, num_ = GetKeyState(VK_NUMLOCK) & 1, scroll_ = GetKeyState(VK_SCROLL) & 1;
        in_.setLocks(caps_, num_, scroll_);
        in_.setStatus(ok ? InputStatus::Working : InputStatus::Blocked, ok ? "" : "Windows didn't allow reading the keyboard.");
        ready.set_value(w);
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);
    }

    static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
        auto* self = reinterpret_cast<WindowsReader*>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (msg == WM_INPUT && self) self->raw(reinterpret_cast<HRAWINPUT>(lp));
        if (msg == WM_CLOSE) return DestroyWindow(w), 0;
        if (msg == WM_DESTROY) return PostQuitMessage(0), 0;
        return DefWindowProcW(w, msg, wp, lp);
    }

    void raw(HRAWINPUT h) {
        RAWINPUT r;
        UINT size = sizeof r;
        if (GetRawInputData(h, RID_INPUT, &r, &size, sizeof(RAWINPUTHEADER)) == UINT(-1)) return;
        if (r.header.dwType == RIM_TYPEKEYBOARD) key(r.data.keyboard);
        else if (r.header.dwType == RIM_TYPEMOUSE) mouse(r.data.mouse);
    }

    void key(const RAWKEYBOARD& k) {
        if (k.VKey == 0xFF) return; // part of a longer sequence
        // Windows wraps extended keys in a Shift that nobody pressed.
        if (k.MakeCode == 0x2A && (k.Flags & RI_KEY_E0)) return;
        bool down = !(k.Flags & RI_KEY_BREAK);
        int code = fromWindows(k.VKey, k.MakeCode, k.Flags & RI_KEY_E0);
        if (down && !down_[code]) {
            caps_ ^= k.VKey == VK_CAPITAL, num_ ^= k.VKey == VK_NUMLOCK, scroll_ ^= k.VKey == VK_SCROLL;
            in_.setLocks(caps_, num_, scroll_);
        }
        if (down_[code] == down) return; // the key repeating
        down_[code] = down;
        in_.push({.type = InputEvent::Key, .code = code, .down = down});
    }

    void mouse(const RAWMOUSE& m) {
        if (m.usFlags & MOUSE_MOVE_ABSOLUTE) { // remote desktop, tablets
            bool all = m.usFlags & MOUSE_VIRTUAL_DESKTOP;
            POINT p{MulDiv(m.lLastX, GetSystemMetrics(all ? SM_CXVIRTUALSCREEN : SM_CXSCREEN), 65535),
                    MulDiv(m.lLastY, GetSystemMetrics(all ? SM_CYVIRTUALSCREEN : SM_CYSCREEN), 65535)};
            if (hasLast_) in_.motion(p.x - last_.x, p.y - last_.y);
            last_ = p, hasLast_ = true;
        } else if (m.lLastX || m.lLastY) {
            in_.motion(m.lLastX, m.lLastY);
        }
        static const struct {
            USHORT down, up;
        } buttons[] = {{RI_MOUSE_LEFT_BUTTON_DOWN, RI_MOUSE_LEFT_BUTTON_UP},
                       {RI_MOUSE_RIGHT_BUTTON_DOWN, RI_MOUSE_RIGHT_BUTTON_UP},
                       {RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP},
                       {RI_MOUSE_BUTTON_4_DOWN, RI_MOUSE_BUTTON_4_UP},
                       {RI_MOUSE_BUTTON_5_DOWN, RI_MOUSE_BUTTON_5_UP}};
        for (int i = 0; i < 5; ++i) {
            if (m.usButtonFlags & buttons[i].down) in_.push({.type = InputEvent::Button, .code = i, .down = true});
            if (m.usButtonFlags & buttons[i].up) in_.push({.type = InputEvent::Button, .code = i, .down = false});
        }
        int v = SHORT(m.usButtonData);
        if (m.usButtonFlags & RI_MOUSE_WHEEL && v) in_.wheel(v > 0 ? 0 : 1, std::abs(v));
        if (m.usButtonFlags & RI_MOUSE_HWHEEL && v) in_.wheel(v > 0 ? 2 : 3, std::abs(v));
    }
};

} // namespace

std::unique_ptr<Input::Reader> createReader(Input& input) { return std::make_unique<WindowsReader>(input); }

} // namespace kk
