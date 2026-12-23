// macOS. An event tap that only listens. The system asks for Input Monitoring once.
#include "input.h"
#include "../core/keys.h"

#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/hidsystem/IOLLEvent.h>

#include <chrono>
#include <cmath>
#include <condition_variable>
#include <thread>

namespace kk {
namespace {

class MacReader : public Input::Reader {
public:
    explicit MacReader(Input& in) : in_(in), thread_([this] {
        run();
        std::lock_guard l(mutex_);
        loop_ = nullptr, ended_ = true;
        wait_.notify_all();
    }) {}
    ~MacReader() override {
        {
            std::unique_lock l(mutex_);
            stop_ = true;
            wait_.notify_all();
            // Asked until it has stopped: macOS forgets it when the loop is about to run but doesn't yet.
            do {
                if (loop_) CFRunLoopStop(loop_);
            } while (!wait_.wait_for(l, std::chrono::milliseconds(20), [this] { return ended_; }));
        }
        thread_.join();
    }

private:
    Input& in_;
    std::mutex mutex_;
    std::condition_variable wait_;
    bool stop_ = false, ended_ = false;
    CFRunLoopRef loop_ = nullptr;
    CFMachPortRef tap_ = nullptr;
    std::thread thread_;

    void run() {
        CGEventMask mask = 0;
        for (auto t : {kCGEventKeyDown, kCGEventKeyUp, kCGEventFlagsChanged, kCGEventLeftMouseDown, kCGEventLeftMouseUp,
                       kCGEventRightMouseDown, kCGEventRightMouseUp, kCGEventOtherMouseDown, kCGEventOtherMouseUp,
                       kCGEventMouseMoved, kCGEventLeftMouseDragged, kCGEventRightMouseDragged, kCGEventOtherMouseDragged,
                       kCGEventScrollWheel})
            mask |= CGEventMaskBit(t);
        if (!CGPreflightListenEventAccess()) CGRequestListenEventAccess();
        // Keep trying, so it starts working as soon as the switch is turned on.
        for (;;) {
            tap_ = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap, kCGEventTapOptionListenOnly, mask, event, this);
            if (tap_) break;
            in_.setStatus(InputStatus::Blocked, "macOS doesn't let this program read the keyboard yet. Open System Settings > "
                                                "Privacy & Security > Input Monitoring and turn on KK NohBoard.");
            std::unique_lock l(mutex_);
            if (wait_.wait_for(l, std::chrono::seconds(2), [this] { return stop_; })) return;
        }
        auto source = CFMachPortCreateRunLoopSource(nullptr, tap_, 0);
        {
            std::lock_guard l(mutex_);
            loop_ = CFRunLoopGetCurrent();
        }
        CFRunLoopAddSource(loop_, source, kCFRunLoopCommonModes);
        in_.setStatus(InputStatus::Working, "");
        locks(CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState));
        for (;;) {
            {
                std::lock_guard l(mutex_);
                if (stop_) break;
            }
            CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1e9, false);
        }
        CFRelease(source);
        CFRelease(tap_);
    }

    void locks(CGEventFlags f) { in_.setLocks(f & kCGEventFlagMaskAlphaShift, false, false); }

    static CGEventRef event(CGEventTapProxy, CGEventType type, CGEventRef e, void* me) {
        auto& self = *static_cast<MacReader*>(me);
        auto& in = self.in_;
        auto field = [&](CGEventField f) { return CGEventGetIntegerValueField(e, f); };
        switch (type) {
        case kCGEventKeyDown:
        case kCGEventKeyUp:
            if (!field(kCGKeyboardEventAutorepeat))
                in.push({.type = InputEvent::Key, .code = fromMac(int(field(kCGKeyboardEventKeycode))), .down = type == kCGEventKeyDown});
            break;
        case kCGEventFlagsChanged: {
            // Modifiers don't send key events, only a change in these flags.
            static const struct {
                int key;
                CGEventFlags flag;
            } mods[] = {{56, NX_DEVICELSHIFTKEYMASK}, {60, NX_DEVICERSHIFTKEYMASK}, {59, NX_DEVICELCTLKEYMASK},
                        {62, NX_DEVICERCTLKEYMASK},   {58, NX_DEVICELALTKEYMASK},   {61, NX_DEVICERALTKEYMASK},
                        {55, NX_DEVICELCMDKEYMASK},   {54, NX_DEVICERCMDKEYMASK}};
            int key = int(field(kCGKeyboardEventKeycode));
            CGEventFlags f = CGEventGetFlags(e);
            for (auto& m : mods)
                if (m.key == key) in.push({.type = InputEvent::Key, .code = fromMac(key), .down = (f & m.flag) != 0});
            if (key == 57) { // Caps Lock only says that it changed: show a short press
                in.push({.type = InputEvent::Key, .code = 0x14, .down = true});
                in.push({.type = InputEvent::Key, .code = 0x14, .down = false});
            }
            self.locks(f);
            break;
        }
        case kCGEventLeftMouseDown:
        case kCGEventLeftMouseUp:
            in.push({.type = InputEvent::Button, .code = 0, .down = type == kCGEventLeftMouseDown});
            break;
        case kCGEventRightMouseDown:
        case kCGEventRightMouseUp:
            in.push({.type = InputEvent::Button, .code = 1, .down = type == kCGEventRightMouseDown});
            break;
        case kCGEventOtherMouseDown:
        case kCGEventOtherMouseUp:
            in.push({.type = InputEvent::Button, .code = int(field(kCGMouseEventButtonNumber)), .down = type == kCGEventOtherMouseDown});
            break;
        case kCGEventMouseMoved:
        case kCGEventLeftMouseDragged:
        case kCGEventRightMouseDragged:
        case kCGEventOtherMouseDragged:
            in.motion(CGEventGetDoubleValueField(e, kCGMouseEventDeltaX), CGEventGetDoubleValueField(e, kCGMouseEventDeltaY));
            break;
        case kCGEventScrollWheel: {
            // Touchpads and the Magic Mouse report points; about 40 of them feel like one click of a wheel.
            bool smooth = field(kCGScrollWheelEventIsContinuous);
            auto amount = [&](CGEventField lines, CGEventField points) {
                return smooth ? int(field(points)) * 3 : int(field(lines)) * 120;
            };
            int y = amount(kCGScrollWheelEventDeltaAxis1, kCGScrollWheelEventPointDeltaAxis1);
            int x = amount(kCGScrollWheelEventDeltaAxis2, kCGScrollWheelEventPointDeltaAxis2);
            if (y) in.wheel(y > 0 ? 0 : 1, std::abs(y));
            if (x) in.wheel(x > 0 ? 3 : 2, std::abs(x));
            break;
        }
        case kCGEventTapDisabledByTimeout:
        case kCGEventTapDisabledByUserInput: CGEventTapEnable(self.tap_, true); break;
        default: break;
        }
        return e;
    }
};

} // namespace

std::unique_ptr<Input::Reader> createReader(Input& input) { return std::make_unique<MacReader>(input); }

} // namespace kk
