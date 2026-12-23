// Reads keys and mouse of the whole system on a thread of its own, so the keyboard also lights up
// while another program has the focus. It only reports what is down; nothing is stored.
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace kk {

struct InputEvent {
    enum Type { Key, Button, Scroll, Locks, ReleaseAll } type;
    int code = 0;      // Key: Windows key code. Button: 0-4. Scroll: 0 up, 1 down, 2 right, 3 left
    bool down = false; // Key, Button
    int steps = 0;     // Scroll
    bool caps = false, num = false, scroll = false; // Locks
};

struct InputStatus {
    enum Level { Starting, Working, Limited, Blocked, NoDevices } level = Starting;
    std::string text; // what is wrong and what to do about it
};

class Input {
public:
    // wake is called from the reading thread when there is something new. It is called once until
    // take() has been called, however many events come in.
    explicit Input(std::function<void()> wake) : wake_(std::move(wake)) {}
    ~Input() { stop(); }

    void start();
    void stop();

    struct Batch {
        std::vector<InputEvent> events;
        double dx = 0, dy = 0;
    };
    Batch take();
    InputStatus status();

    // Mouse movement wakes the program only while something shows it.
    std::atomic<bool> wantMotion{false};

    // For the readers below.
    void push(const InputEvent& e);
    void motion(double dx, double dy);
    void setStatus(InputStatus::Level level, std::string text);
    void setLocks(bool caps, bool num, bool scroll);
    // Wheels with fine steps report parts of a click; this adds them up. value: 120 is one click.
    void wheel(int direction, int value);

    struct Reader {
        virtual ~Reader() = default; // stops the thread
    };

private:
    void wake();
    std::function<void()> wake_;
    std::mutex mutex_;
    Batch batch_;
    InputStatus status_;
    bool pending_ = false;
    int locks_ = -1;
    int wheel_[4] = {};
    std::unique_ptr<Reader> reader_;
};

// One of these is built in on each system.
std::unique_ptr<Input::Reader> createReader(Input& input);

} // namespace kk
