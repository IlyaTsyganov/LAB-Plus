#pragma once

#include "player_state_world.h"
#include "player_state_phase.h"
#include <cstdint>
#include <optional>

namespace player11 {
// An engine route can publish the new node one step before its charge
// reaches the terminal state. Retry only on distinct simulation steps.
struct IdleBinding {
    unsigned slot = 0, attempts = 0;
    int64_t anchor = 0, last = 0;
    int64_t settlingSince = -1;

    bool settling() const { return settlingSince >= 0; }
    void settle(unsigned source, int64_t tick, int64_t nodeStart) {
        *this = {source, 0, tick, tick, nodeStart};
    }

    void start(unsigned source, int64_t tick) { *this = {source, 0, tick, tick}; }
    void reset() { *this = {}; }
    bool take(int64_t tick, bool interrupted) {
        if (!slot) return false;
        if (interrupted || tick < last || tick - anchor > (settling() ? 599976 : 249990) ||
            attempts >= (settling() ? 40u : 3u)) {
            reset();
            return false;
        }
        if (tick == last || (settling() && tick - last < 14000)) return false;
        last = tick;
        ++attempts;
        return true;
    }
};

// A one-step verification target, independent of the lifetime of the graph.
struct IdleCheck {
    WorldObject actor{};
    uint32_t held = 0;
    int16_t node = -1;
    int64_t tick = 0, start = 0;
    HandClip clip;
    uint8_t local = 0, itemLocal = 0;
    std::optional<HandClip> itemClip{};
};
}
