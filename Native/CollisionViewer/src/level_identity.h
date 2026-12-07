#pragma once

#include <cstdint>
#include <string>

struct LevelIdentity {
    uintptr_t map = 0;
    uintptr_t world = 0;
    std::string name;

    bool operator==(const LevelIdentity& other) const {
        return map == other.map && world == other.world && name == other.name;
    }

    bool operator!=(const LevelIdentity& other) const {
        return !(*this == other);
    }

    explicit operator bool() const {
        return map && world && !name.empty();
    }
};
