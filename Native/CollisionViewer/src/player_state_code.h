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

inline bool perkCodeMatches(const WallMemory& memory, uintptr_t base) {
    return playerCodeMatches(memory, base + 0x17364a0, 0x480, 0x10f8254ff78813a2ull) &&
        playerCodeMatches(memory, base + 0x1736920, 0x490, 0x8978e538b43257efull) &&
        playerCodeMatches(memory, base + 0x170d557, 0x40, 0x185760cbebd8c281ull) &&
        playerCodeMatches(memory, base + 0x137e590, 1024, 0x23217119b085ba51ull) &&
        playerCodeMatches(memory, base + 0x137e990, 1024, 0x17219516f7708297ull) &&
        playerCodeMatches(memory, base + 0x137ed90, 588, 0xe01a88ed5148fc7eull) &&
        playerCodeMatches(memory, base + 0x137f670, 1024, 0x6caea2dc15bdf7b6ull) &&
        playerCodeMatches(memory, base + 0x137fa70, 451, 0x2d700020c9f26860ull) &&
        playerCodeMatches(memory, base + 0x13803c0, 0x80, 0x3058d35e3d005bb3ull);
}
}
