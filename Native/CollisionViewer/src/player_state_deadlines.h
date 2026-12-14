#pragma once

#include "game_timer_model.h"
#include <array>
#include <cstdint>

namespace player11 {
// Spawn token + resource identities within the saved player lifetime.
// Only these absolute game clocks travel with a slot. No borrowed pointers,
// animation decisions, event flags or input permissions are restored here.
struct ActionDeadlines {
    uint32_t token = 0;
    uint64_t definition = 0, modifier = 0;
    std::array<int64_t, 2> fireAt{};
    int64_t chargeAt = 0, cooldownStart = 0;

    bool valid(int64_t tick) const {
        constexpr int64_t hour = 3600LL * int64_t(gameTimerTicksPerSecond);
        if (!token || !definition || tick < 0 || tick > hour * 24 * 365) return false;
        for (auto t : {fireAt[0], fireAt[1], cooldownStart, chargeAt}) {
            if (t < -1 || t > tick + hour) return false;
        }
        return chargeAt <= tick || cooldownStart <= chargeAt;
    }

    bool sameItem(const ActionDeadlines& other) const {
        return token == other.token && definition == other.definition && modifier == other.modifier;
    }

    template<class Move>
    void rebase(Move move) {
        for (auto& t : fireAt) move(t);
        move(chargeAt);
        move(cooldownStart);
    }
};
}
