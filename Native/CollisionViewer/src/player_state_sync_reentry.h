#pragma once

#include "player_state_sync_cancel.h"
#include <algorithm>
#include <memory>
#include <utility>

namespace player11 {
// On the next interaction the engine owns a new controller and its models.
// Only temporary roles may be rebound. All persistent objects, including
// the original victim, must still be the same living incarnations.
inline bool repeatedCast(const SyncScene& saved, const SyncScene& live) {
    const auto* a = sync_cancel::target(saved);
    const auto* b = sync_cancel::target(live);
    if (!a || !b || !a->same(*b) || !saved.player.same(live.player) ||
        saved.controller.entity.pool != live.controller.entity.pool ||
        saved.controller.entity.id == live.controller.entity.id ||
        live.controller.spawned <= saved.tick || saved.participants.size() != live.participants.size())
        return false;
    for (size_t i = 0; i < saved.participants.size(); ++i) {
        const auto& left = saved.participants[i];
        const auto& right = live.participants[i];
        if (left.type != right.type || left.index != right.index || bool(left.instance) != bool(right.instance) ||
            bool(left.target) != bool(right.target) || (left.target && !left.target->same(*right.target)))
            return false;
        if (i < 2 || !left.instance) continue;
        const auto& old = left.instance->entity;
        const auto& fresh = right.instance->entity;
        if (old.type != fresh.type || old.pool != fresh.pool || old.id == fresh.id) return false;
    }
    return true;
}

inline bool sameTrackRoles(const SyncFrame& saved, const SyncFrame& live) {
    if (saved.tracks.empty() || saved.tracks.size() != live.tracks.size() ||
        saved.scene.participants.size() != live.scene.participants.size()) return false;
    for (const auto& track : saved.tracks) {
        const auto* next = live.track(track.leaf);
        if (!next || next->local != track.local) return false;
        uint32_t expected = 0;
        if (track.owner == saved.scene.controller.entity.id) expected = live.scene.controller.entity.id;
        for (size_t i = 0; i < saved.scene.participants.size(); ++i) {
            const auto& role = saved.scene.participants[i].instance;
            if (!role || role->entity.id != track.owner) continue;
            const auto& current = live.scene.participants[i].instance;
            if (!current || expected) return false;
            expected = current->entity.id;
        }
        if (!expected || expected != next->owner) return false;
    }
    return true;
}

// The previous controller proves which events the slot passed. The new
// controller supplies its own observed bindings. Do not copy occurrences
// between them, including when seeking ahead of the live cursor.
class RepeatedPhase {
    SyncFrame clocks;
    std::vector<SyncTrack> history;

    explicit RepeatedPhase(const SyncFrame& live) : clocks(live), history(std::move(clocks.tracks)) {
        clocks.tracks.clear();
    }

    friend std::shared_ptr<const RepeatedPhase> repeatedPhase(const SyncFrame&, const SyncFrame&);

public:
    SyncSeekTarget target() const { return {clocks, history}; }
};

inline std::shared_ptr<const RepeatedPhase> repeatedPhase(const SyncFrame& saved, const SyncFrame& live) {
    const auto& a = saved.scene;
    const auto& b = live.scene;
    if (!saved.valid() || !live.valid() || !repeatedCast(a, b) ||
        saved.bindings != live.bindings || !(saved.bindings & 2) || saved.health != live.health ||
        a.node != b.node || a.camera != b.camera || a.animation != b.animation ||
        a.events.ignoreEventTime != b.events.ignoreEventTime || (a.start < 0) != (b.start < 0) ||
        saved.window.silent.size() != live.window.silent.size() || !sameTrackRoles(saved, live)) return {};
    auto timeline = saved.window;
    for (size_t i = 0; i < timeline.silent.size(); ++i) {
        auto& before = timeline.silent[i].clip;
        const auto& now = live.window.silent[i].clip;
        if (before.start == a.controller.spawned && now.start == b.controller.spawned)
            before.start = now.start;
    }
    if (!timeline.sameTimeline(live.window)) return {};

    auto result = std::shared_ptr<RepeatedPhase>(new RepeatedPhase(live));
    auto& phase = result->clocks;
    const auto delta = b.tick - a.tick;
    if (a.start >= 0) phase.scene.start = a.start + delta;
    size_t root = 0;
    for (size_t i = 0; i < timeline.leaves.size(); ++i) {
        const auto& wanted = timeline.leaves[i].clip;
        auto& to = phase.window.leaves[i];
        to.clip.start = wanted.start + delta;
        to.clip.lastEventFrame = wanted.lastEventFrame;
        if (!to.model) phase.scene.clips->leaves[root++] = to.clip;
    }
    if (!phase.valid()) return {};
    for (const auto& track : result->history) {
        // A local clock must keep its observable birth anchor on rewind.
        if (track.local && std::none_of(track.rows.begin(), track.rows.end(), [&](const auto& row) {
            return row.start == b.controller.spawned && timeline.passed(row.marker);
        })) return {};
    }
    return result;
}
}
