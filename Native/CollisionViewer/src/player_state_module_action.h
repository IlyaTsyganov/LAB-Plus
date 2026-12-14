#pragma once

#include "player_state_action_reader.h"
#include "player_state_input.h"
#include "player_state_model_clocks.h"
#include "player_state_charge_seek.h"

namespace player11 {
inline ModuleAction describeModule(const ActionSample& a, PriorActionEvent params, ModelClocks clocks) {
    ModuleAction result;
    result.mode = a.mode;
    result.chargeState = a.charge;
    result.start = a.started;
    result.duration = a.duration;
    result.progress = a.progress;
    result.threshold = params.threshold;
    result.values = std::move(params.values);
    result.clocks = std::move(clocks);
    return result;
}

// This is the first simulation update after a deferred equip. An action
// already consumed by the new owner must keep its freshly assigned clocks.
inline bool canRebindDeadlines(const ActionSample& a, int64_t anchor) {
    return !a.attackInput && !a.triggered && a.started < anchor && a.cooldownStart < anchor &&
        a.fireAt[0] <= anchor && a.fireAt[1] <= anchor && a.chargeAt <= anchor;
}

template<class Memory>
std::optional<int64_t> manualChargeTime(const Memory& memory, uintptr_t item, int mode) {
    if (!item || (item & 7) || item > UINTPTR_MAX - 0x4000 || mode < 0 || mode > 1) return {};
    const auto mod = item + 0x3310 + 984 * mode;
    uintptr_t declaration = 0;
    uint8_t automatic = 1;
    int64_t nominal = 0, once = 0;
    if (!memory.get(mod + 8, declaration) || !declaration || declaration > UINTPTR_MAX - 0x600 ||
        !memory.get(declaration + 0x5d0, automatic) || automatic ||
        !memory.get(mod + 0xc0, nominal) || nominal <= 0 || nominal > INT64_C(3600000000) ||
        !memory.get(mod + 0x178, once) || once != -1) return {};
    return nominal;
}

// A held action can use the same looping pose as resting hands. Its
// gameplay clock is independent of whether the two model trees are
// seekable. Only join an engine-created, still empty charge in this mode.
inline bool timedHold(const ModuleAction& saved, uint64_t buttons) {
    return (buttons & HeldActions::mod) && !(buttons & (HeldActions::attack | HeldActions::attack2)) &&
        (saved.chargeState == 2 || saved.chargeState == 3) && saved.duration > 0 && saved.start >= 0;
}

template<class Memory>
std::optional<WindupPlan> planFreshCharge(const Memory& memory, uintptr_t item,
    const ModuleAction& saved, int64_t sampled, int64_t anchor, int64_t tick,
    const ActionSample& live, const PriorActionEvent& params) {
    if (!item || (item & 7) || item > UINTPTR_MAX - 0x4000 || sampled < 0 ||
        sampled > anchor || anchor >= tick || tick - anchor > 150000 || !saved.valid(sampled) ||
        saved.start < 0 || saved.duration <= 0 || saved.duration > sampled - saved.start ||
        !live.token || live.token != params.token || live.mode != saved.mode ||
        live.charge != 2 || live.started < anchor || live.started > tick || live.suspended != -1 ||
        live.duration != tick - live.started || live.duration < 0 || live.attackInput || live.triggered ||
        live.eventValues || live.eventPercent != 0 || !params.values.empty() || params.threshold != 0) return {};
    const auto nominal = manualChargeTime(memory, item, live.mode).value_or(0);
    if (!nominal || live.duration >= nominal ||
        !(std::abs(live.progress - float(live.duration) / nominal) < .00001f)) return {};

    const bool running = saved.chargeState == 2 && sampled - saved.start == saved.duration &&
        saved.duration < nominal && saved.threshold == 0 && saved.values.empty() &&
        std::abs(saved.progress - float(saved.duration) / nominal) < .00001f;
    const bool full = saved.chargeState == 3 && saved.duration == nominal && saved.progress == 1 &&
        saved.threshold == 1 && !saved.values.empty();
    if (!running && !full) return {};
    // The next native update computes the percentage and event parameters.
    // Carry only elapsed time, excluding time spent holding at the cap.
    WindupPlan plan;
    plan.add(item + 0x3188, live.started, anchor - saved.duration);
    return plan;
}

// The engine owns transitions, input and events. Move the clocks of a
// matching live action only. Do not copy a threshold or allocate parameters.
template<class Memory>
std::optional<WindupPlan> planModuleAction(const Memory& memory, uintptr_t item,
    const ModuleAction& saved, int64_t sampled, int64_t anchor, int64_t tick,
    const ActionSample& live, const PriorActionEvent& params, const ModelClockPlan& models) {
    if (!item || (item & 7) || item > UINTPTR_MAX - 0x4000 || !saved.clocks.seekable ||
        !saved.valid(sampled) || sampled > anchor || anchor > tick || tick - anchor > 250000 ||
        !live.token || live.token != params.token || live.mode != saved.mode ||
        live.charge != saved.chargeState || live.eventPercent != params.threshold ||
        live.eventValues != int(params.values.size()) || models.clocks.size() !=
            1 + saved.clocks.hands.size() + saved.clocks.item.size()) return {};
    WindupPlan plan;
    for (const auto& c : models.clocks) plan.add(c.address, c.before, c.after);

    // Non-charge actions use the model clocks alone. A running timer of
    // unknown semantics (cooling, discharge or suspended) is not seekable.
    if (saved.start == -1 && live.started == -1) {
        if (saved.chargeState == 2 || live.progress != saved.progress ||
            saved.threshold != params.threshold || saved.values != params.values) return {};
        return plan;
    }
    if (saved.start < 0 || live.started < 0 || live.started > tick || live.suspended != -1) return {};
    if (saved.chargeState == 3 && saved.progress == 1 && live.progress == 1 &&
        saved.duration == live.duration && saved.values == params.values && saved.threshold == params.threshold)
        return plan;
    if (saved.chargeState != 2 || saved.duration <= 0 || live.duration <= 0 ||
        sampled - saved.start != saved.duration || tick - live.started != live.duration) return {};

    // Only a linear running charge with the same measured duration can be
    // resumed. The next native update computes progress and thresholds.
    const auto nominal = manualChargeTime(memory, item, live.mode).value_or(0);
    if (!nominal || saved.duration + (tick - anchor) >= nominal ||
        live.duration >= nominal || !(std::abs(saved.progress - float(saved.duration) / nominal) < .00001f) ||
        !(std::abs(live.progress - float(live.duration) / nominal) < .00001f)) return {};
    const bool fresh = params.values.empty() && params.threshold == 0 && live.started >= anchor;
    if (!fresh && (params.threshold != saved.threshold || params.values != saved.values)) return {};
    plan.add(item + 0x3188, live.started, saved.start + (anchor - sampled));
    return plan;
}
}
