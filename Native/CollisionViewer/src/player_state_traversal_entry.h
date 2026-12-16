#pragma once

#include "player_state_traversal_seek.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace player11::traversal {
// A same-grab rewind has no placement step. Require the exact live
// activation, not just another use of the same trigger or wall.
inline bool sameActivation(const Frame& a, const Frame& b, const History::Activation& previous) {
    if (!a.contact || !a.aligned || !a.releaseKind() ||
        a.releaseKind() != b.releaseKind() || !pose_detail::bound(a, b)) return false;
    const auto source = a.activationTick();
    const auto live = b.activationTick();
    if (source <= 0 || live <= 0) return false;
    // A previous seek rebased the same controller. Accept that exact pair
    // of stamps until another grab, level or player replaces it.
    return source == live || (previous.kind == a.releaseKind() &&
        previous.source == source && previous.live == live);
}

inline bool nearPlacement(Vec3 target, Vec3 current) {
    // At 5 m/s one 8 ms step can move the player by 4 cm. A matching
    // clock alone cannot certify an unrelated position on the same rail.
    return std::abs(target.x - current.x) <= .04f && std::abs(target.y - current.y) <= .04f &&
        std::abs(target.z - current.z) <= .04f;
}

// A recorded quick-slot token does not imply the temporary item is
// active. Only keep an unchanged, idle slot with the primary still held.
inline bool sameEquipment(const PlayerState& saved, const PlayerState& live) {
    if (!saved.handPhase || !live.handPhase || saved.handPhase->held != live.handPhase->held ||
        bool(saved.quickAction) != bool(live.quickAction)) return false;
    if (!saved.quickAction) return true;
    const auto& a = *saved.quickAction;
    const auto& b = *live.quickAction;
    return a.primary == saved.handPhase->held && a.primary == b.primary && a.token == b.token &&
        !a.wants && !b.wants && a.next == b.next && a.missed == b.missed && a.switchBack == b.switchBack &&
        a.next <= saved.tick && a.missed <= saved.tick && a.switchBack <= saved.tick;
}

// Only advance the live, already attached controller. Its history and
// bindings must stay valid for the engine to process the next marker.
inline bool advanceEntry(Frame& f, int64_t step, int64_t tick) {
    if (!f.aligned || f.aligned->leaves.size() != 1 || step <= 0 || step > 1000000 ||
        !f.releaseKind() || f.aligned->start <= step) return false;
    auto& clip = f.aligned->leaves.front();
    if (clip.start != f.aligned->start || clip.wrap || !clip.valid(tick) ||
        aligned_detail::cursor(clip, tick) != clip.lastEventFrame) return false;
    if (f.phases[Ledge]) {
        if (f.ledge.serial != clip.start || f.ledgeStamp != clip.start) return false;
        f.ledge.serial -= step;
        f.ledgeStamp -= step;
    } else if (!f.phases[Climb] || !f.aligned->synced || f.phases[Climb]->state != 3) {
        // A swinging trigger integrates displacement before its camera
        // marker. Skipping that interval leaves the body behind.
        return false;
    }
    f.aligned->start -= step;
    clip.start -= step;
    clip.lastEventFrame = float(aligned_detail::cursor(clip, tick));
    return clip.lastEventFrame >= 0;
}

inline bool sameWall(const Frame& a, const Frame& b) {
    return a.releaseKind() == Climb && b.releaseKind() == Climb &&
        b.phases[Climb]->state == 3 && a.aligned && b.aligned &&
        a.aligned->synced && b.aligned->synced && a.aligned->spawn == b.aligned->spawn &&
        pose_detail::nearPoint(a.climb.normal, b.climb.normal) &&
        pose_detail::nearPoint(a.climb.anchor, b.climb.anchor);
}

// A new wall mount has its own one-shot channel. Let the engine switch
// it into the loop before restoring the age of an already accepted grab.
inline int64_t mountStep(const Frame& a, const Frame& b, int64_t source, int64_t tick) {
    if (!sameWall(a, b) || b.aligned->leaves.size() != 1 ||
        a.aligned->start <= a.climb.attached || a.aligned->start > source) return 0;
    const auto& c = b.aligned->leaves.front();
    if (c.start > b.climb.attached || b.climb.attached - c.start > 1000000 || c.wrap || c.rate != 1 || !c.valid(tick) ||
        c.lastEventFrame < 0 || c.weight != 1) return 0;
    const auto duration = int64_t(c.frames) * c.ticksPerSecond / c.fps;
    if (duration > 1000000 || source - a.climb.attached < duration) return 0;
    return (std::max)(int64_t{}, duration - 1 - (tick - c.start));
}

inline bool restoreAttachment(const Frame& a, const Frame& b, int64_t source,
    int64_t tick, int64_t placed, float delay) {
    if (!sameWall(a, b) || a.phases[Climb]->state == 3 || !(delay > 0 && delay < 1) ||
        a.climb.attached <= 0 || a.climb.attached > source || source > tick ||
        b.climb.attached < placed || b.climb.attached >= tick || b.aligned->leaves.size() != 1)
        return false;
    const auto& c = b.aligned->leaves.front();
    const auto gate = int64_t(delay * gameTimerTicksPerSecond);
    return c.wrap && c.start > b.climb.attached && c.start <= tick && c.lastEventFrame >= 0 &&
        source - a.climb.attached >= gate && tick - b.climb.attached < gate;
}

template<class Memory, class Resolve>
AlignedPlan approachEvent(const Memory& memory, const GraphLookup& lookup, uintptr_t player,
    const PlayerState& live, int64_t step, Resolve resolve) {
    PlayerState projected;
    projected.tick = live.tick;
    projected.life = live.life;
    projected.traversal = live.traversal;
    if (!projected.traversal || !advanceEntry(*projected.traversal, step, live.tick)) return {};
    auto plan = planAligned(memory, lookup, player, projected, live, live.tick, resolve);
    if (plan.beforeEvent && plan.beforeEvent < step) {
        projected.traversal = live.traversal;
        if (!advanceEntry(*projected.traversal, plan.beforeEvent, live.tick)) return {};
        plan = planAligned(memory, lookup, player, projected, live, live.tick, resolve);
    }
    if (plan.ready && !projected.traversal->phases[Climb] &&
        !appendController(plan, *projected.traversal, *live.traversal, player, live.tick, live.tick)) return {};
    return plan;
}
}
