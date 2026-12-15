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
    size_t unchanged = 0, unmatched = 0, rebound = 0;
};

inline const WorldDetail* livingActor(const WorldFrame& world, uint32_t index) {
    auto it = std::lower_bound(world.details.begin(), world.details.end(), index,
        [](const WorldDetail& d, uint32_t key) { return d.index < key; });
    if (it == world.details.end() || it->index != index || it->kind != WorldKind::Actor ||
        it->state || !(it->health > 0) || (it->flags & ~aiController) != 4u) return nullptr;
    return &*it;
}

inline ActorPlan planActorHealth(const WorldFrame& saved, const WorldFrame& now) {
    ActorPlan result;
    const WorldRows source(saved), live(now);
    for (const auto& wanted : saved.details) {
        if (wanted.kind != WorldKind::Actor || wanted.flags == aiSuspended) continue;
        const auto* original = worldObject(saved, wanted.index);
        if (!original || original->pool == 1 || wanted.state || !(wanted.health > 0)) continue;
        const auto* item = live.find(*original);
        const auto* current = item ? livingActor(now, item->index) : nullptr;
        if (!current || (original->pool != 0 && original->pool != 2) ||
            source.find(*original) != original || wanted.time != current->time ||
            (wanted.flags & ~aiController) != 4u) {
            ++result.unmatched;
            continue;
        }
        if (wanted.index != item->index) ++result.rebound;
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
