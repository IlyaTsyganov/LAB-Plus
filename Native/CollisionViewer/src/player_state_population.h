#pragma once

#include "player_state_actor_motion.h"
#include <algorithm>
#include <string>
#include <vector>

namespace player11::population {
// The membership of a slot is independent of the current positions of rows.
// Time distinguishes a new incarnation from a row our snapshot did not cover.
struct Change {
    WorldObject entity;
    int64_t spawned = 0;
    bool enable = false;
};

struct Batch {
    std::vector<Change> submitted;
    int64_t tick = -1;
    bool ready = false;
};

enum class Phase { Ready, Waiting, Refused };

// All members must pass preflight before the first native call. Keep only
// value identities for the changes actually attempted until player commit.
template<class Access>
Phase prepare(Batch& batch, const std::vector<Change>& changes, int64_t tick, Access& access) {
    if (batch.ready) return Phase::Ready;
    if (batch.tick < 0) {
        for (const auto& change : changes) {
            const auto before = access.read(change);
            if (!before.actor || !before.physicsKnown || before.enabled == change.enable ||
                before.physical != before.enabled ||
                !access.ready(before)) return Phase::Refused;
        }
        batch.submitted.reserve(changes.size());
        batch.tick = tick;
        for (const auto& change : changes) {
            batch.submitted.push_back(change);
            if (!access.set(change, change.enable)) return Phase::Refused;
        }
        if (!changes.empty()) return Phase::Waiting;
    }
    if (tick < batch.tick) return Phase::Refused;
    for (const auto& change : batch.submitted) {
        const auto now = access.read(change);
        if (!now.actor || now.enabled != change.enable) return Phase::Refused;
        if (tick == batch.tick || !now.physicsKnown || now.physical != now.enabled) return Phase::Waiting;
    }
    batch.ready = true;
    return Phase::Ready;
}

template<class Access>
bool rollback(Batch& batch, Access& access) {
    bool restored = true;
    for (auto it = batch.submitted.rbegin(); it != batch.submitted.rend(); ++it) {
        if (!access.set(*it, !it->enable)) restored = false;
    }
    batch = {};
    return restored;
}

struct Plan {
    std::vector<Change> changes;
    size_t missing = 0, conflict = 0, unsupported = 0, moved = 0;

    std::string describe() const {
        const auto wake = std::count_if(changes.begin(), changes.end(), [](const Change& c) { return c.enable; });
        return "suspend=" + std::to_string(changes.size() - wake) + " resume=" + std::to_string(wake) +
            " missing=" + std::to_string(missing) + " conflict=" + std::to_string(conflict) +
            " unsupported=" + std::to_string(unsupported) + " rebound=" + std::to_string(moved);
    }
};

inline const WorldDetail* detail(const WorldFrame& frame, uint32_t index) {
    auto it = std::lower_bound(frame.details.begin(), frame.details.end(), index,
        [](const WorldDetail& row, uint32_t key) { return row.index < key; });
    return it != frame.details.end() && it->index == index ? &*it : nullptr;
}

inline bool supported(const WorldObject& row, const WorldDetail& info, int64_t tick) {
    return row.id && row.type == aiEntityTable && (row.pool == 0 || row.pool == 2) &&
        info.kind == WorldKind::Actor && !info.state && info.health > 0 && info.time >= 0 &&
        info.time <= tick && ((info.flags == aiMotionFlags && (row.think & 2)) ||
        (info.flags == aiSuspended && !row.think));
}

inline Plan compare(const WorldFrame& saved, const WorldFrame& now) {
    Plan result;
    const WorldRows source(saved), live(now);
    for (const auto& wanted : saved.details) {
        if (wanted.kind != WorldKind::Actor) continue;
        const auto* old = worldObject(saved, wanted.index);
        if (!old || old->pool == 1 || wanted.state || !(wanted.health > 0)) continue;
        const auto* row = live.find(*old);
        if (!old->id || source.find(*old) != old || (!row && live.contains(old->id))) {
            ++result.conflict;
            continue;
        }
        const auto* current = row ? detail(now, row->index) : nullptr;
        if (!current || current->kind != WorldKind::Actor || current->state || !(current->health > 0)) {
            if (wanted.flags != aiSuspended) ++result.missing;
            continue;
        }
        if (current->time != wanted.time || wanted.time > saved.tick) {
            ++result.conflict;
            continue;
        }
        if (row->index != old->index) ++result.moved;
        if ((wanted.flags == aiSuspended) == (current->flags == aiSuspended)) continue;
        if (!supported(*old, wanted, saved.tick) || !supported(*row, *current, now.tick)) {
            ++result.unsupported;
            continue;
        }
        result.changes.push_back({*row, current->time, wanted.flags != aiSuspended});
    }
    for (const auto& current : now.details) {
        if (current.kind != WorldKind::Actor || current.state || !(current.health > 0) ||
            current.flags == aiSuspended) continue;
        const auto* row = worldObject(now, current.index);
        if (!row || row->pool == 1 || source.contains(row->id)) continue;
        if (live.find(*row) != row || current.time <= saved.tick) {
            ++result.conflict;
            continue;
        }
        if (!supported(*row, current, now.tick)) {
            ++result.unsupported;
            continue;
        }
        result.changes.push_back({*row, current.time, false});
    }
    return result;
}

// A scene can capture an active actor with the temporary flags of a paired
// interaction. Only the exact living target may use the explicit wake path.
// Other actors follow ordinary membership rules, never scene-specific rules.
inline Plan scenePlan(const WorldFrame* saved, const WorldFrame& now,
    const WorldObject& wanted, int64_t spawned) {
    const auto* row = WorldRows(now).find(wanted);
    const auto* current = row ? detail(now, row->index) : nullptr;
    if (!current || current->time != spawned || !supported(*row, *current, now.tick)) return {};
    Plan plan;
    if (saved && saved->tick >= spawned && saved->tick <= now.tick) {
        const auto* original = WorldRows(*saved).find(wanted);
        const auto* actor = original ? detail(*saved, original->index) : nullptr;
        if (actor && actor->kind == WorldKind::Actor && !actor->state && actor->health > 0 &&
            actor->time == spawned && actor->flags != aiSuspended) {
            plan = compare(*saved, now);
            if (plan.conflict) plan.changes.clear();
        }
    }
    if (current->flags == aiSuspended &&
        std::none_of(plan.changes.begin(), plan.changes.end(),
            [&](const Change& change) { return change.entity.id == row->id; }))
        plan.changes.push_back({*row, spawned, true});
    return plan;
}
}
