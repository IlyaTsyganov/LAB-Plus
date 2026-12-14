#pragma once

#include "player_state_phase.h"
#include <cstdint>

namespace player11 {
// The temporary item replaces the visible hand, not quick slot zero.
// Persist inventory tokens and simulation clocks, never item addresses.
struct QuickAction {
    uint32_t token = 0, primary = 0;
    int64_t next = -1, missed = -1, switchBack = -1;
    bool wants = false;

    bool valid(int64_t tick) const {
        auto time = [tick](int64_t value) {
            return value >= -1 && (value <= tick || value - tick <= 3600000000LL);
        };
        return tick >= 0 && token && primary && token != primary &&
            time(next) && time(missed) && time(switchBack);
    }

    template<class Move>
    void rebase(Move move) {
        move(next);
        move(missed);
        move(switchBack);
    }
};

struct TemporaryPose {
    int variant = -1;
    ModelClocks clocks;

    bool valid(const HandPhase& phase, const QuickAction& quick) const {
        return phase.held == quick.token && variant >= 0 && variant <= 3 && clocks.valid(phase.sampled);
    }
};
}
