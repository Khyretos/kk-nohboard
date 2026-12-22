// Files packed into the program by cmake/embed.cmake.
#pragma once
#include <cstddef>

namespace kk {

struct Bytes {
    const unsigned char* data = nullptr;
    size_t size = 0;
};
enum class Asset { Regular, SemiBold, Bold, Symbols, Icon, Keyboards };
Bytes asset(Asset a);

} // namespace kk
