// The small part of macOS that src/input/macos.cpp uses, played by the test, because there is no Mac
// among the computers that check a pull request.
#pragma once
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>

using CGEventMask = uint64_t;
using CGEventFlags = uint64_t;
using CFRunLoopRef = void*;
using CFRunLoopSourceRef = void*;
using CGEventTapProxy = void*;
enum CGEventType : uint32_t {
    kCGEventLeftMouseDown = 1, kCGEventLeftMouseUp, kCGEventRightMouseDown, kCGEventRightMouseUp, kCGEventMouseMoved,
    kCGEventLeftMouseDragged, kCGEventRightMouseDragged, kCGEventKeyDown = 10, kCGEventKeyUp, kCGEventFlagsChanged,
    kCGEventScrollWheel = 22, kCGEventOtherMouseDown = 25, kCGEventOtherMouseUp, kCGEventOtherMouseDragged,
    kCGEventTapDisabledByTimeout = 0xFFFFFFFE, kCGEventTapDisabledByUserInput = 0xFFFFFFFF
};
enum CGEventField {
    kCGMouseEventButtonNumber = 3, kCGMouseEventDeltaX, kCGMouseEventDeltaY, kCGKeyboardEventAutorepeat = 8, kCGKeyboardEventKeycode,
    kCGScrollWheelEventDeltaAxis1 = 11, kCGScrollWheelEventDeltaAxis2, kCGScrollWheelEventIsContinuous = 88,
    kCGScrollWheelEventPointDeltaAxis1 = 96, kCGScrollWheelEventPointDeltaAxis2
};
struct FakeEvent {
    std::map<CGEventField, double> fields;
    CGEventFlags flags = 0;
};
using CGEventRef = FakeEvent*;
using CGEventTapCallBack = CGEventRef (*)(CGEventTapProxy, CGEventType, CGEventRef, void*);
struct FakeTap {
    CGEventMask mask;
    CGEventTapCallBack call;
    void* me;
    int enabled = 0;
};
using CFMachPortRef = FakeTap*;
enum { kCGSessionEventTap = 1, kCGHeadInsertEventTap = 0, kCGEventTapOptionListenOnly = 1, kCGEventSourceStateCombinedSessionState = 0 };
enum { kCFRunLoopCommonModes, kCFRunLoopDefaultMode };
constexpr CGEventFlags kCGEventFlagMaskAlphaShift = 0x10000;
#define CGEventMaskBit(t) (CGEventMask(1) << (t))

// What the test decides and sees.
namespace standin {
inline std::mutex mutex;
inline int forget = 0; // a stop just before the loop runs is lost, as on a real Mac
inline std::condition_variable change;
inline bool allowed = true, asked = false, stopped = false;
inline CGEventFlags flags = 0;
inline FakeTap* tap = nullptr;
} // namespace standin

inline bool CGPreflightListenEventAccess() { std::lock_guard l(standin::mutex); return standin::allowed; }
inline bool CGRequestListenEventAccess() { std::lock_guard l(standin::mutex); return standin::asked = true, false; }
inline CFMachPortRef CGEventTapCreate(int, int, int options, CGEventMask mask, CGEventTapCallBack call, void* me) {
    std::lock_guard l(standin::mutex);
    if (!standin::allowed || options != kCGEventTapOptionListenOnly) return nullptr;
    return standin::tap = new FakeTap{mask, call, me};
}
inline void CGEventTapEnable(CFMachPortRef t, bool on) { t->enabled += on; }
inline CFRunLoopSourceRef CFMachPortCreateRunLoopSource(void*, CFMachPortRef, int) { return nullptr; }
inline CFRunLoopRef CFRunLoopGetCurrent() { return &standin::stopped; }
inline void CFRunLoopAddSource(CFRunLoopRef, CFRunLoopSourceRef, int) {}
inline void CFRunLoopRunInMode(int, double, bool) {
    std::unique_lock l(standin::mutex);
    if (standin::forget > 0) --standin::forget, standin::stopped = false;
    standin::change.wait(l, [] { return standin::stopped; });
    standin::stopped = false;
}
inline void CFRunLoopStop(CFRunLoopRef) {
    { std::lock_guard l(standin::mutex); standin::stopped = true; }
    standin::change.notify_all();
}
inline void CFRelease(CFRunLoopSourceRef) {}
inline void CFRelease(CFMachPortRef t) { delete t; }
inline CGEventFlags CGEventSourceFlagsState(int) { return standin::flags; }
inline CGEventFlags CGEventGetFlags(CGEventRef e) { return e->flags; }
inline int64_t CGEventGetIntegerValueField(CGEventRef e, CGEventField f) { return int64_t(e->fields[f]); }
inline double CGEventGetDoubleValueField(CGEventRef e, CGEventField f) { return e->fields[f]; }
