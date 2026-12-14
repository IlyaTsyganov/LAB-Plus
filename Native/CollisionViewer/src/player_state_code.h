#pragma once

#include <array>
#include <cstdint>

namespace player11 {
inline bool playerCodeMatches(const WallMemory& memory, uintptr_t entry, size_t size, uint64_t expected) {
    std::array<unsigned char, 1218> code{};
    if (size > code.size() || !memory.read(entry, code.data(), size)) return false;
    uint64_t hash = 1469598103934665603ull;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ code[i]) * 1099511628211ull;
    return hash == expected;
}
}
