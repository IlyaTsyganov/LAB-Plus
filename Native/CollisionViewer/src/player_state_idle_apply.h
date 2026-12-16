#pragma once

#include "player_state_idle.h"

namespace player11 {
// Compare each clock before changing it. Never overwrite an update by the
// engine during rollback. CAS failures leave their own clock untouched.
template<class Read, class Exchange>
WriteResult applyIdleClocks(const IdlePlan& plan, Read matches, Exchange exchange) {
    if (plan.clocks.size() < 2 || plan.clocks.front().after != plan.check.start) return WriteResult::Refused;
    if (plan.check.held) {
        if (!plan.check.itemClip || plan.itemBegin < 2 || plan.itemBegin >= plan.clocks.size() ||
            plan.clocks[1].after != plan.check.clip.start ||
            plan.clocks[plan.itemBegin].after != plan.check.itemClip->start) return WriteResult::Refused;
    } else if (plan.itemBegin || plan.check.itemClip) return WriteResult::Refused;
    for (size_t i = 0; i < plan.clocks.size(); ++i) {
        const auto& c = plan.clocks[i];
        const size_t group = !plan.itemBegin || !i ? 0 : (i < plan.itemBegin ? 1 : plan.itemBegin);
        if (!c.address || (c.address & 7) || c.before < 0 || c.before > plan.check.tick ||
            c.before != plan.clocks[group].before || c.after != plan.clocks[group].after ||
            c.after < 0 || c.after > plan.check.tick || !matches(c.address, c.before))
            return WriteResult::Refused;
        for (size_t j = 0; j < i; ++j) {
            if (plan.clocks[j].address == c.address) return WriteResult::Refused;
        }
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
