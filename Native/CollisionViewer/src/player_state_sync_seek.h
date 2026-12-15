#pragma once

#include "player_state_charge_seek.h"
#include "player_state_sync_events.h"
#include "player_state_sync_cues.h"
#include "player_state_blend_observer.h"

namespace player11 {
// Addresses exist only for the current game-thread callback. The slot holds
// value data. Reject transitions, replacements and partial graph rebuilds.
struct SyncBinding {
    uintptr_t controller = 0;
    uint8_t mask = 0;
    std::vector<uintptr_t> nodes;
};

template<class Memory>
bool bindSync(const Memory& memory, uintptr_t player, const SyncScene& scene, SyncBinding& out) {
    SyncBinding next;
    uint8_t bit = 1;
    for (auto off : {0x70c0, 0x7460, 0x7710}) {
        uintptr_t ptr = 0;
        uint32_t id = 0;
        if (!memory.get(player + off + 8, ptr) || !memory.get(player + off, id)) return false;
        if (ptr) {
            if (id != scene.controller.entity.id || (next.controller && ptr != next.controller)) return false;
            next.controller = ptr;
            next.mask |= bit;
        }
        bit <<= 1;
    }
    const auto ctl = next.controller;
    int64_t birth = 0, updated = 0, start = 0;
    uintptr_t owner = 0, webOwner = 0;
    uint8_t working = 0;
    float rate = 0;
    uintptr_t scaleTable = 0;
    int64_t lerpEnd = 0;
    int cuts = 0;
    if (!ctl || !event_detail::readableRange(ctl, 0x2ce0) ||
        !memory.get(ctl + 0x298, birth) || birth != scene.controller.spawned ||
        !memory.get(ctl + 0x1b08, owner) || owner != player ||
        !memory.get(ctl + 0x27e8, working) || working != 1 ||
        !memory.get(ctl + 0x27f8, rate) || rate != 1 ||
        !memory.get(ctl + 0x2820, scaleTable) || scaleTable ||
        !memory.get(ctl + 0x1b50, lerpEnd) || lerpEnd > scene.tick ||
        !memory.get(ctl + 0x2cc8, cuts) || cuts ||
        !memory.get(ctl + 0x1da8 + 0x870, webOwner) || webOwner != ctl ||
        !memory.get(ctl + 0x1da8 + 0x878, rate) || rate != 1 ||
        !memory.get(ctl + 0x1da8 + 0x600, start) || start != scene.start ||
        !memory.get(ctl + 0x1da8 + 0x7a0, updated) || updated != scene.tick) return false;
    out = std::move(next);
    return true;
}

inline bool sameSyncScene(const SyncFrame& saved, const SyncFrame& live) {
    const auto& a = saved.scene;
    const auto& b = live.scene;
    return saved.valid() && live.valid() && a.tick <= b.tick && a.sameCast(b) &&
        saved.bindings == live.bindings && saved.health == live.health &&
        a.node == b.node && a.camera == b.camera && a.animation == b.animation &&
        (a.start < 0) == (b.start < 0) && a.events.ignoreEventTime == b.events.ignoreEventTime &&
        saved.scene.events.local == live.scene.events.local;
}

inline bool sameSyncInterval(const SyncFrame& saved, const SyncFrame& live) {
    return sameSyncScene(saved, live) && saved.window.sameInterval(live.window);
}

// Compare every active clock on the first advancing engine tick. This
// is a readback, not a second application. A subsequent marker is allowed.
inline bool syncProgressed(const SyncFrame& saved, const SyncFrame& next, int64_t applied) {
    if (!saved.valid() || !next.valid() || applied < saved.scene.tick || next.scene.tick <= applied ||
        !saved.scene.sameCast(next.scene) || saved.bindings != next.bindings ||
        saved.scene.node != next.scene.node || saved.scene.camera != next.scene.camera ||
        saved.window.models != next.window.models || saved.window.leaves.size() != next.window.leaves.size())
        return false;
    const auto offset = applied - saved.scene.tick;
    if (next.scene.start != (saved.scene.start < 0 ? -1 : saved.scene.start + offset)) return false;
    for (size_t i = 0; i < saved.window.leaves.size(); ++i) {
        const auto& a = saved.window.leaves[i];
        const auto& b = next.window.leaves[i];
        if (a.model != b.model || a.clip.path != b.clip.path || a.clip.counter != b.clip.counter ||
            a.clip.name != b.clip.name || a.clip.frames != b.clip.frames || a.clip.fps != b.clip.fps ||
            b.clip.start != a.clip.start + offset) return false;
    }
    return true;
}

// A participant's ordinary AI stack may still play idle while a temporary
// model owns the actual performance. Report only stacks rooted at one of
// the sampled play nodes. Never read or modify an unfinished blend output.
template<class Memory>
std::string describeSyncBlend(const Memory& raw, const SyncBinding& binding, const SyncFrame& frame) {
    StateObservation<Memory> observed{raw, {}};
    const auto ctl = binding.controller;
    uintptr_t list = 0;
    int count = 0;
    if (binding.nodes.size() != frame.window.leaves.size() ||
        !observed.get(ctl + 0x1d90, list) || !observed.get(ctl + 0x1d98, count) ||
        count < 1 || count > 32 || size_t(count) != frame.scene.participants.size() ||
        !event_detail::readableRange(list, 224 * count)) return "blend=unavailable";
    std::ostringstream text;
    std::vector<uintptr_t> seen;
    auto read = [&](uintptr_t entity, uint32_t id) {
        if (std::find(seen.begin(), seen.end(), entity) != seen.end()) return;
        seen.push_back(entity);
        const auto stack = entity + 0xc20;
        uintptr_t root = 0, joint = 0;
        if (!event_detail::readableRange(entity, 0x1b00) || !observed.get(stack + 0x688, root)) return;
        const auto pos = std::find(binding.nodes.begin(), binding.nodes.end(), root);
        if (pos == binding.nodes.end() || !observed.get(stack + 0x10, joint)) return;
        const auto index = size_t(pos - binding.nodes.begin());
        text << " model=" << frame.window.leaves[index].model << " id=" << id << " ("
             << blend_detail::jointCommands(observed, stack, joint, frame.scene.tick) << ")";
    };
    read(ctl, frame.scene.controller.entity.id);
    for (int i = 0; i < count; ++i) {
        const auto& actor = frame.scene.participants[i].instance;
        if (!actor) continue;
        uintptr_t entity = 0;
        uint32_t id = 0;
        if (!observed.get(list + 224 * i, id) || id != actor->entity.id ||
            !observed.get(list + 224 * i + 8, entity)) return "blend=changed";
        read(entity, id);
    }
    return observed.unchanged() ? "blend:" + text.str() : "blend=changed";
}

// Preserve relative phase, even on a second seek. The identity / spawn time
// of the controller and the world's simulation clock must never be edited.
struct SyncSeekPlan : WindupPlan {
    SyncCrossing crossing;
};

struct NoSyncCues {
    bool operator()(int) const { return false; }
};

template<class Memory, class IsCue = NoSyncCues>
std::optional<SyncSeekPlan> planSyncSeek(const Memory& memory, const SyncSeekTarget& goal,
    const SyncFrame& live, const SyncBinding& binding, IsCue isCue = {}) {
    const auto& saved = goal.phase;
    if (!sameSyncScene(saved, live) || binding.mask != live.bindings ||
        !event_detail::readableRange(binding.controller, 0x2ce0) ||
        binding.nodes.size() != live.window.leaves.size()) return {};
    SyncSeekPlan plan;
    if (!syncCrossings(goal, live, isCue, plan.crossing)) return {};
    const auto& a = saved.scene;
    const auto& b = live.scene;
    const auto web = binding.controller + 0x1da8;
    const auto delta = b.tick - a.tick;
    if (a.start >= 0) plan.add(web + 0x600, b.start, a.start + delta);
    for (size_t i = 0; i < binding.nodes.size(); ++i) {
        const auto node = binding.nodes[i];
        const auto& from = live.window.leaves[i].clip;
        const auto& to = saved.window.leaves[i].clip;
        uint8_t type = 0, counter = 0;
        if (!event_detail::readableRange(node, 0x60) ||
            !memory.get(node + 12, type) || type != 2 ||
            !memory.get(node + 0x1e, counter) || counter != from.counter) return {};
        plan.add(node + 0x28, from.start, to.start + delta);
        // On rewind the builder retires future occurrences at its next
        // update. On forward seeks it needs the old event cursor to emit
        // the crossed cues. Never edit its lists or call handlers manually.
        if (!plan.crossing.advance[i])
            plan.add(node + 0x48, from.lastEventFrame, to.lastEventFrame);
    }
    return plan;
}
}
