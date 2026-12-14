#pragma once

#include <cstdint>

struct PlayerStateServices {
    bool (*idle)();
    bool (*preview)(unsigned, float, uint64_t);
    void (*clear)();
    void (*log)(const char*);
};
