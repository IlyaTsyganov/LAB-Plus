#pragma once

#include "player_state.h"
#include "player_state_sync_start.h"

namespace player11::sync_traversal {
// A scene slot has no ordinary player snapshot. Check the original
// lifetime and the current movement owner without relaxing compatible().
// The live inspection is read-only. Its result expires at release.
template<class Inspect>
bool canRelease(const PlayerState& saved, const PlayerState& current, Inspect inspect) {
    if (!saved.sync || !saved.sync->entry || !current.traversal || current.sync ||
        !(saved.life == current.life) || saved.tick >= current.tick ||
        !saved.valid() || !current.valid() || !current.traversal->releaseKind() ||
        current.health != saved.sync->health.front()) return false;
    const auto& scene = saved.sync->scene;
    const auto* target = sync_cancel::target(scene);
    if (!target || !target->entity.id || (target->entity.pool != 0 && target->entity.pool != 2) ||
        target->spawned < 0 || target->spawned > scene.controller.spawned) return false;
    return inspect(*saved.sync, current);
}
}
