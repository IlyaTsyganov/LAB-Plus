#pragma once

#include "player_state_sync_frame.h"
#include <algorithm>
#include <cstdint>
#include <vector>

namespace player11 {
// A moving scene may outlive the stall timeout. Only its own animation
// clock can extend the wait, and even a moving scene has a hard limit.
struct SyncWait {
    uint32_t controller = 0;
    int64_t spawned = 0, tick = 0;
    uint64_t polled = 0;
    int64_t updated = 0;
    uint64_t started = 0, progressed = 0;
    int64_t released = -1;
    uint64_t nextDropPoll = 0;
    uint32_t cancelledTarget = 0;
    // The controller may retire and compact the map during abort.
    std::vector<SyncMember> pendingVisibility;
    bool resetReturn = false, entering = false;

    SyncWait() = default;
    SyncWait(uint32_t token, int64_t birth, int64_t gameTick, uint64_t now)
        : controller(token), spawned(birth), tick(gameTick), polled(now), updated(gameTick),
          started(now), progressed(now) {}

    bool active() const { return controller != 0; }

    bool retryEntry(int64_t next, uint64_t now, int64_t limit) const {
        return entering && !cancelledTarget && released < 0 && next > tick &&
            next >= spawned && next - spawned <= limit &&
            now >= started && now - started <= uint64_t(limit / 1000);
    }

    // A natural completion or a still-hidden participant never admits a
    // second scene. Limit retries to the immediate post-release window.
    bool readyForReplacement(int64_t current) const {
        return active() && !entering && cancelledTarget && pendingVisibility.empty() &&
            spawned >= 0 && released >= spawned &&
            current == tick && current > released && current - released <= FirstSyncTick::limit;
    }

    uint64_t deadline() const {
        // Long, uninterrupted phase transitions can keep ownership for over 24 s.
        constexpr uint64_t maxOwnershipMs = 45000;
        constexpr uint64_t maxStallMs = 5000;
        return (std::min)(started + maxOwnershipMs, progressed + maxStallMs);
    }

    void observe(int64_t animationTick, uint64_t now) {
        if (released >= 0 || now >= deadline() || animationTick <= updated || animationTick > tick) return;
        updated = animationTick;
        progressed = now;
    }
};
}
