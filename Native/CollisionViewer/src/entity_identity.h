#pragma once

#include <cstdint>
#include <string>

// Identity belongs to a map and a generation, never to a reusable pointer alone.
struct EntityReference {
    uintptr_t address = 0, map = 0, slot = 0;
    uint32_t id = 0, generation = 0;
    std::string className;
    explicit operator bool() const { return address != 0; }
};

enum class EntityStatus { Unavailable, Removed, Disabled, Enabled };
