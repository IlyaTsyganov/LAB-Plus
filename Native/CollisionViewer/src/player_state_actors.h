#pragma once

#include "player_state_actor_motion.h"
#include "player_state_layout.h"
#include <algorithm>
#include <optional>

// A matched actor is the same live incarnation in both branches. A pool
// position alone never identifies an actor, even if its class is unchanged.
namespace player11 {
struct ActorChange {
    WorldObject identity;
    int64_t spawned = 0;
    float before = 0, after = 0;
};

struct ActorMove {
    ActorChange actor;
    Vec3 originBefore, velocityBefore, origin, velocity;
};

struct ActorPlan {
    std::vector<ActorChange> changes;
    std::vector<ActorMove> moves;
    size_t motionUnavailable = 0;
    size_t unchanged = 0, unmatched = 0;
};

inline const WorldObject* worldObject(const WorldFrame& frame, uint32_t index) {
    auto it = std::lower_bound(frame.entities.begin(), frame.entities.end(), index,
        [](const WorldObject& item, uint32_t key) { return item.index < key; });
    return it != frame.entities.end() && it->index == index ? &*it : nullptr;
}

inline ActorPlan planActorHealth(const WorldFrame& saved, const WorldFrame& now) {
    ActorPlan result;
    for (const auto& wanted : saved.details) {
        if (wanted.kind != WorldKind::Actor) continue;
        const auto* original = worldObject(saved, wanted.index);
        if (!original || original->pool == 1 || wanted.state || !(wanted.health > 0)) continue;
        const auto* item = worldObject(now, wanted.index);
        auto current = std::lower_bound(now.details.begin(), now.details.end(), wanted.index,
            [](const WorldDetail& d, uint32_t key) { return d.index < key; });
        if (!item || !item->sameIdentity(*original) || item->pool != original->pool ||
            (item->pool != 0 && item->pool != 2) || current == now.details.end() ||
            current->index != wanted.index || current->kind != WorldKind::Actor || current->state ||
            !(current->health > 0) || wanted.time != current->time ||
            (current->flags & ~aiController) != 4u || (wanted.flags & ~aiController) != 4u) {
            ++result.unmatched;
            continue;
        }
        ActorChange actor{*item, wanted.time, current->health, wanted.health};
        if (actor.before != actor.after) result.changes.push_back(actor);
        else ++result.unchanged;
        if (wanted.flags != aiMotionFlags || current->flags != aiMotionFlags ||
            !plausibleActorMotion(wanted.origin, wanted.velocity) ||
            !plausibleActorMotion(current->origin, current->velocity)) {
            ++result.motionUnavailable;
        } else if (!sameVector(wanted.origin, current->origin) || !sameVector(wanted.velocity, current->velocity)) {
            result.moves.push_back({actor, current->origin, current->velocity, wanted.origin, wanted.velocity});
        }
    }
    return result;
}

// Resolve and check each address again at the point of use. Roll back only
// values we actually changed, and only while they are still ours.
template<class Read, class Write>
WriteResult applyActorHealth(const ActorPlan& plan, Read read, Write write) {
    for (const auto& item : plan.changes) {
        if (!read(item, item.before)) return WriteResult::Refused;
    }
    size_t changed = 0;
    for (const auto& item : plan.changes) {
        if (!write(item, item.before, item.after)) break;
        ++changed;
    }
    bool confirmed = changed == plan.changes.size();
    for (size_t i = 0; confirmed && i < changed; ++i) {
        confirmed = read(plan.changes[i], plan.changes[i].after);
    }
    if (confirmed) return WriteResult::Confirmed;
    bool restored = true;
    while (changed) {
        const auto& item = plan.changes[--changed];
        if (!write(item, item.after, item.before) || !read(item, item.before)) restored = false;
    }
    return restored ? WriteResult::RolledBack : WriteResult::Uncertain;
}
}
