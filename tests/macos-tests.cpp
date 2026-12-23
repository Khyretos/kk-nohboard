// Reading keys on macOS, with a stand-in for macOS itself (tests/standin/macos).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest.h>

#include <ApplicationServices/ApplicationServices.h>
#include <IOKit/hidsystem/IOLLEvent.h>

#include "watch.h"

using namespace kk;

namespace {
void send(CGEventType t, std::map<CGEventField, double> fields = {}, CGEventFlags flags = 0) {
    REQUIRE(standin::tap);
    if (t < 64) REQUIRE((standin::tap->mask & CGEventMaskBit(t)) != 0); // the program asked for these
    FakeEvent e{std::move(fields), flags};
    CHECK(standin::tap->call(nullptr, t, &e, standin::tap->me) == &e); // it only listens
}
void key(CGEventType t, int code, bool repeat = false) {
    send(t, {{kCGKeyboardEventKeycode, double(code)}, {kCGKeyboardEventAutorepeat, double(repeat)}});
}
} // namespace

TEST_CASE("keys and modifiers") {
    Watch w;
    standin::flags = kCGEventFlagMaskAlphaShift;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    CHECK(w.until([&] { return w.locks.caps; }));
    key(kCGEventKeyDown, 0), key(kCGEventKeyDown, 0, true), key(kCGEventKeyUp, 0);
    CHECK(w.gets("+65 -65"));
    // Left and right are told apart by their own flag.
    send(kCGEventFlagsChanged, {{kCGKeyboardEventKeycode, 56}}, NX_DEVICELSHIFTKEYMASK);
    send(kCGEventFlagsChanged, {{kCGKeyboardEventKeycode, 60}}, NX_DEVICELSHIFTKEYMASK | NX_DEVICERSHIFTKEYMASK);
    send(kCGEventFlagsChanged, {{kCGKeyboardEventKeycode, 56}}, NX_DEVICERSHIFTKEYMASK);
    send(kCGEventFlagsChanged, {{kCGKeyboardEventKeycode, 60}}, 0);
    CHECK(w.gets("+160 +161 -160 -161"));
    CHECK_FALSE(w.locks.caps);
    send(kCGEventFlagsChanged, {{kCGKeyboardEventKeycode, 57}}, kCGEventFlagMaskAlphaShift);
    CHECK(w.gets("+20 -20"));
    CHECK(w.locks.caps);
    standin::flags = 0;
}

TEST_CASE("mouse") {
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    send(kCGEventLeftMouseDown), send(kCGEventLeftMouseUp), send(kCGEventRightMouseDown), send(kCGEventRightMouseUp);
    send(kCGEventOtherMouseDown, {{kCGMouseEventButtonNumber, 2}}), send(kCGEventOtherMouseUp, {{kCGMouseEventButtonNumber, 2}});
    CHECK(w.gets("b0+ b0- b1+ b1- b2+ b2-"));
    for (auto t : {kCGEventMouseMoved, kCGEventLeftMouseDragged, kCGEventRightMouseDragged, kCGEventOtherMouseDragged})
        send(t, {{kCGMouseEventDeltaX, 2}, {kCGMouseEventDeltaY, -1}});
    CHECK(w.until([&] { return w.dx == 8 && w.dy == -4; }));
    send(kCGEventScrollWheel, {{kCGScrollWheelEventDeltaAxis1, 1}}), send(kCGEventScrollWheel, {{kCGScrollWheelEventDeltaAxis1, -2}});
    send(kCGEventScrollWheel, {{kCGScrollWheelEventDeltaAxis2, -1}}), send(kCGEventScrollWheel, {{kCGScrollWheelEventDeltaAxis2, 1}});
    CHECK(w.gets("w0x1 w1x2 w2x1 w3x1"));
    // A touchpad moves in points: forty of them are one click of a wheel.
    for (int i = 0; i < 4; ++i) send(kCGEventScrollWheel, {{kCGScrollWheelEventIsContinuous, 1}, {kCGScrollWheelEventPointDeltaAxis1, 10}});
    CHECK(w.gets("w0x1"));
}

TEST_CASE("macOS switches a slow tap off: it is switched on again") {
    Watch w;
    w.input.start();
    REQUIRE(w.level(InputStatus::Working));
    send(kCGEventTapDisabledByTimeout), send(kCGEventTapDisabledByUserInput);
    CHECK(standin::tap->enabled == 2);
}

TEST_CASE("without permission it says so and starts by itself later") {
    standin::allowed = false;
    Watch w;
    w.input.start();
    CHECK(w.level(InputStatus::Blocked));
    CHECK(w.input.status().text.find("Input Monitoring") != std::string::npos);
    {
        std::lock_guard l(standin::mutex);
        CHECK(standin::asked);
        standin::allowed = true;
    }
    CHECK(w.level(InputStatus::Working));
}

TEST_CASE("it can stop in the moment that it starts") {
    for (int i = 0; i < 200; ++i) {
        {
            std::lock_guard l(standin::mutex);
            standin::forget = 1;
        }
        Watch w;
        w.input.start();
        if (i % 2) REQUIRE(w.level(InputStatus::Working));
        w.input.stop();
    }
    std::lock_guard l(standin::mutex);
    standin::forget = 0, standin::stopped = false;
}

TEST_CASE("it can stop while it waits for permission") {
    standin::allowed = false;
    Watch w;
    w.input.start();
    CHECK(w.level(InputStatus::Blocked));
    w.input.stop();
    CHECK(w.gets("")); // everything is let go of
    standin::allowed = true;
}
