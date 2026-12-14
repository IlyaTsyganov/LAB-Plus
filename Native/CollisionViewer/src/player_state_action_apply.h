#pragma once

#include "player_state_action_reader.h"

namespace player11 {
// The caller has already rebased the saved clocks to the current tick.
// A failed comparison must never undo a concurrent change by the engine.
template<class Bound, class Matches, class Exchange>
WriteResult applyActionDeadlines(const ActionDeadlines& live, const ActionDeadlines& target,
    int64_t tick, uintptr_t item, Bound bound, Matches matches, Exchange exchange) {
    if (!item || (item & 7) || item > UINTPTR_MAX - 0x4000 ||
        !live.valid(tick) || !target.valid(tick) || !live.sameItem(target)) return WriteResult::Refused;

    struct Clock {
        uintptr_t address;
        int64_t before, after;
    };
    const std::array<Clock, 4> clocks{{
        {item + fireDeadlineOffset, live.fireAt[0], target.fireAt[0]},
        {item + fireDeadlineOffset + 8, live.fireAt[1], target.fireAt[1]},
        {item + cooldownStartOffset, live.cooldownStart, target.cooldownStart},
        {item + chargeDeadlineOffset, live.chargeAt, target.chargeAt}
    }};
    auto verify = [&](bool applied) {
        return bound() && std::all_of(clocks.begin(), clocks.end(), [&](const auto& c) {
            return matches(c.address, applied ? c.after : c.before);
        }) && bound();
    };
    if (!verify(false)) return WriteResult::Refused;
    std::array<const Clock*, clocks.size()> written{};
    size_t count = 0;
    bool complete = true;
    for (const auto& c : clocks) {
        if (c.before == c.after) continue;
        if (!bound() || !exchange(c.address, c.before, c.after)) {
            complete = false;
            break;
        }
        written[count++] = &c;
    }
    if (complete && verify(true)) return WriteResult::Confirmed;
    if (!count) return WriteResult::Refused;
    bool ok = true;
    while (count) {
        const auto& c = *written[--count];
        if (!bound() || !exchange(c.address, c.after, c.before) || !matches(c.address, c.before)) ok = false;
    }
    return ok ? WriteResult::RolledBack : WriteResult::Uncertain;
}
}
