#pragma once

#include "player_state_traversal_aligned.h"

namespace player11::traversal {
template<class Memory>
std::optional<Contact> contact(const Memory& raw, const GraphLookup& lookup, uintptr_t player,
    const Frame& frame, int64_t tick, const Contact* search = nullptr) {
    auto kind = frame.releaseKind();
    if (!kind || !frame.aligned) return {};
    StateObservation<Memory> memory{raw, {}};
    Contact c;
    const auto& spec = owners[*kind];
    const auto owner = player + spec.offset;
    auto read = [&](const char* name, const char* type, uint32_t offset, auto& value) {
        if (!hudField(lookup, spec.type, name, type, offset, sizeof(value))) return false;
        if constexpr (std::is_same_v<std::decay_t<decltype(value)>, Vec3>)
            return point(memory, owner + offset, value);
        else return memory.get(owner + offset, value);
    };
    if (*kind == Ledge && (!read("handOffsetLeftIdx", "int", 0x5268, c.left) ||
        !read("handOffsetRightIdx", "int", 0x526c, c.right))) return {};
    if (*kind == Bar && (!read("lastUsedMonkeyBarWaitTime", timeType, 0xe0, c.wait) ||
        !read("thirdPersonGrabPos", "idVec3", 0x118, c.grab))) return {};
    if (*kind == Climb) {
        if (search && search->found > 0 && search->found <= frame.climb.attached &&
            frame.climb.attached - search->found < 1000000) c = *search;
        if (!read("forwardmove", "float", 0x13d4, c.forward) ||
            !read("rightmove", "float", 0x13d8, c.lateral)) return {};
    }
    if (!c.valid(tick) || !memory.unchanged()) return {};
    return c;
}

inline bool enterable(const Frame& f) {
    if (!f.aligned || !f.contact) return false;
    const auto kind = f.releaseKind();
    if (!kind) return false;
    if (*kind == Climb) {
        const auto& c = *f.contact;
        // A stale trace must never place the player on a different wall.
        const auto& a = f.climb.anchor;
        const float x = c.origin.x - a.x, y = c.origin.y - a.y, z = c.origin.z - a.z;
        return c.found > 0 && f.aligned->synced && x*x + y*y + z*z <= 64.f;
    }
    if (!f.approach || f.aligned->synced || f.aligned->start != f.entryTick()) return false;
    return *kind == Bar || (*kind == Ledge && f.approach->forward);
}

inline void placeContact(const Frame& f, PlayerState& target) {
    if (f.phases[Ledge]) {
        // Restore the contact pose, not the pre-contact displacement.
        // Re-applying the approach velocity during the trace adds an
        // extra physics step (up to 10 cm on a fast descending grab).
        target.jumps = f.approach->jumps;
        target.usedJump = f.approach->usedJump;
        target.usedDouble = f.approach->usedDouble;
        target.needsRelease = f.approach->needsRelease;
    } else {
        // The trigger owns the sweep. Do not replay a fall through the
        // trigger or feed a climb velocity into the initial wall trace.
        if (f.phases[Bar]) target.origin = f.approach->origin;
        else {
            target.origin = f.contact->origin;
            target.angles = f.contact->angles;
        }
        target.velocity = target.nonPushed = target.relativeVelocity = target.acceleration = {};
        target.previousVelocity = target.previousRelative = target.previousNonPushed = target.playerPrevious = {};
    }
}

// Only reconstitute the direction that initiated this contact. Never
// synthesize jump/use/attack, or keep an axis held after a successful bind.
inline uint64_t activationAxis(const Frame& f, const std::optional<Phase>& phase,
    unsigned commands, int64_t elapsed) {
    if (!enterable(f) || elapsed < 0) return 0;
    if (f.phases[Ledge]) return !phase && commands < 3 && elapsed <= 50000 ? HeldActions::forward : 0;
    if (!f.phases[Climb] || f.phases[Climb]->state < 6 || !phase ||
        (phase->state != 3 && phase->state != 6 && phase->state != 7) ||
        commands >= 128 || elapsed > 720000) return 0;
    const auto& c = *f.contact;
    auto axis = [](float direction, uint64_t positive, uint64_t negative) -> uint64_t {
        return direction > .5f ? positive : direction < -.5f ? negative : 0;
    };
    return axis(c.forward, HeldActions::forward, HeldActions::back) |
        axis(c.lateral, HeldActions::right, HeldActions::left);
}

inline bool clocksMatch(const Frame& a, const Frame& b, int64_t delta) {
    if (!pose_detail::bound(a, b) || !a.contact || !b.contact || !a.releaseKind() ||
        a.releaseKind() != b.releaseKind()) return false;
    const auto equal = [](Vec3 x, Vec3 y) { return x.x == y.x && x.y == y.y && x.z == y.z; };
    if (a.phases[Ledge]) {
        return equal(a.ledge.destination, b.ledge.destination) && equal(a.ledge.align, b.ledge.align) &&
            a.ledge.serial + delta == b.ledge.serial && a.ledgeStamp + delta == b.ledgeStamp &&
            a.ledge.seed == b.ledge.seed && a.contact->left == b.contact->left &&
            a.contact->right == b.contact->right;
    }
    if (a.phases[Bar]) {
        return a.bar.serial + delta == b.bar.serial && a.bar.next + delta == b.bar.next &&
            a.contact->wait + delta == b.contact->wait && pose_detail::nearPoint(a.bar.velocity, b.bar.velocity) &&
            pose_detail::nearPoint(a.contact->grab, b.contact->grab) && a.barPlaying == b.barPlaying &&
            (!a.barPlaying || a.barStamp + delta == b.barStamp);
    }
    return equal(a.climb.anchor, b.climb.anchor) && a.climb.attached + delta == b.climb.attached &&
        (a.climb.moving < a.climb.attached || a.climb.moving + delta == b.climb.moving) &&
        (a.climb.animation < a.climb.attached || a.climb.animation + delta == b.climb.animation);
}

inline bool appendController(WindupPlan& plan, const Frame& a, const Frame& b, uintptr_t player,
    int64_t source, int64_t tick) {
    if (!a.contact || !b.contact || !pose_detail::bound(a, b) ||
        !a.releaseKind() || a.releaseKind() != b.releaseKind() || !a.aligned || !b.aligned ||
        a.aligned->spawn != b.aligned->spawn || tick < source) return false;
    const auto delta = tick - source;
    const auto owner = player + owners[*a.releaseKind()].offset;
    auto vector = [&](uintptr_t at, const Vec3& before, const Vec3& after) {
        plan.add(at, before.x, after.x);
        plan.add(at + 4, before.y, after.y);
        plan.add(at + 8, before.z, after.z);
    };
    if (a.phases[Ledge]) {
        if (a.ledge.serial != a.aligned->start || b.ledge.serial != b.aligned->start ||
            a.ledgePlaying != b.ledgePlaying || a.ledgeStamp != a.ledge.serial ||
            b.ledgeStamp != b.ledge.serial) return false;
        // The second trace can land millimetres away on the same lip.
        // bound() validated both anchors. Keep the final destination and
        // the animation alignment in the same transaction as the clocks.
        vector(owner + 0x4f0c, b.ledge.destination, a.ledge.destination);
        vector(owner + 0x4ef4, b.ledge.align, a.ledge.align);
        plan.add(owner + 0x5280, b.ledge.serial, a.ledge.serial + delta);
        plan.add(player + info + 0x70, b.ledgeStamp, a.ledgeStamp + delta);
        plan.add(owner + 0x5268, b.contact->left, a.contact->left);
        plan.add(owner + 0x526c, b.contact->right, a.contact->right);
        plan.add(owner + 0x5270, b.ledge.seed, a.ledge.seed);
    } else if (a.phases[Bar]) {
        if (a.bar.serial != a.aligned->start || b.bar.serial != b.aligned->start ||
            a.bar.next <= source || b.bar.next <= tick || a.contact->wait < a.bar.serial ||
            b.contact->wait < b.bar.serial || a.barPlaying != b.barPlaying) return false;
        plan.add(owner + 0x128, b.bar.serial, a.bar.serial + delta);
        plan.add(owner + 0xb0, b.bar.next, a.bar.next + delta);
        plan.add(owner + 0xe0, b.contact->wait, a.contact->wait + delta);
        vector(owner + 0x58, b.bar.velocity, a.bar.velocity);
        vector(owner + 0x118, b.contact->grab, a.contact->grab);
        if (a.barPlaying) plan.add(player + info + 0x98, b.barStamp, a.barStamp + delta);
    } else {
        if (a.climb.anim != b.climb.anim || a.climb.attached <= 0 || b.climb.attached <= 0 ||
            a.climb.attached > source || b.climb.attached > tick ||
            !pose_detail::nearPoint(a.climb.direction, b.climb.direction)) return false;
        // The wall anchor is constant across the movement cycle. The view
        // advances during motion, so only align it for a stationary grip.
        vector(owner + 0x1434, b.climb.anchor, a.climb.anchor);
        if (a.phases[Climb]->state == 3 && pose_detail::nearPoint(a.climb.view, b.climb.view))
            vector(owner + 0x136c, b.climb.view, a.climb.view);
        plan.add(owner + 0x12c0, b.climb.attached, a.climb.attached + delta);
        if (a.climb.moving >= a.climb.attached && b.climb.moving >= b.climb.attached)
            plan.add(owner + 0x12d0, b.climb.moving, a.climb.moving + delta);
        if (a.climb.animation >= a.climb.attached && b.climb.animation >= b.climb.attached)
            plan.add(owner + 0x1308, b.climb.animation, a.climb.animation + delta);
    }
    return true;
}
}
