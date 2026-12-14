#pragma once

#include "player_state_idle.h"

namespace player11 {
// Compare each clock before changing it. Never overwrite an update by the
// engine during rollback. CAS failures leave their own clock untouched.
template<class Read, class Exchange>
WriteResult applyIdleClocks(const IdlePlan& plan, Read matches, Exchange exchange) {
    if (plan.clocks.size() < 2) return WriteResult::Refused;
    for (const auto& c : plan.clocks) {
        if (!c.address || (c.address & 7) || c.before < 0 || c.before > plan.check.tick ||
            c.before != plan.clocks.front().before || c.after != plan.check.start ||
            c.after < 0 || c.after > plan.check.tick || !matches(c.address, c.before))
            return WriteResult::Refused;
    }
    size_t written = 0;
    for (const auto& c : plan.clocks) {
        if (!exchange(c.address, c.before, c.after)) break;
        ++written;
    }
    if (written == plan.clocks.size() &&
        std::all_of(plan.clocks.begin(), plan.clocks.end(), [&](const auto& c) {
            return matches(c.address, c.after);
        })) return WriteResult::Confirmed;
    if (!written) return WriteResult::Refused;
    bool ok = true;
    while (written) {
        const auto& c = plan.clocks[--written];
        if (!exchange(c.address, c.after, c.before) || !matches(c.address, c.before)) ok = false;
    }
    return ok ? WriteResult::RolledBack : WriteResult::Uncertain;
}

inline bool matchingFullCharge(const BladeCharge& saved, const BladeCharge& now) {
    auto full = [](const BladeCharge& b) {
        return b.mode == 1 && b.state == 3 && b.playing && b.fx && b.start >= 0 &&
            b.duration > 0 && b.percent == 1 && b.model && !b.model->blending &&
            !b.model->interrupted && b.model->leaves.size() == 1;
    };
    return full(saved) && full(now) && saved.token == now.token && saved.nominal == now.nominal &&
        saved.values.size() == now.values.size() &&
        idle_detail::sameClip(saved.model->leaves.front(), now.model->leaves.front());
}
}
