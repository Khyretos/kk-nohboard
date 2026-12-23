// A hidden keyboard must be easy to find again. While it is hidden the program leaves a door open, and
// a second start with the same files knocks on it instead of opening a second keyboard.
#pragma once

#include <filesystem>
#include <functional>
#include <memory>

namespace kk {

class Door {
public:
    // knocked is called from another thread.
    Door(const std::filesystem::path& data, std::function<void()> knocked);
    ~Door();
    // Returns true when a program with a hidden keyboard answered.
    static bool knock(const std::filesystem::path& data);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace kk
