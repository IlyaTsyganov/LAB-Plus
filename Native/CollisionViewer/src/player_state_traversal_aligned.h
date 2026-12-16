#pragma once

#include "player_state_traversal_pose.h"
#include <cstdint>
#include <optional>
#include <vector>

namespace player11::traversal {
struct AlignedPlan : WindupPlan {
    bool ready = false;
    int64_t beforeEvent = 0;
    const char* status = "missing.aligned";
};

namespace aligned_detail {
// The visible body uses two different channel owners. The dormant player
// web and the aligned entity's weapon stack are not part of this tree.
inline const char* schema(const GraphLookup& lookup) {
    constexpr auto entity = "idAlignedEntity";
    constexpr auto ref = "idManagedClassPtr < idAlignedEntity >";
    constexpr auto animInfo = "idAlignedEntity::animInfo_t";
    constexpr auto alias = "idHandle < unsigned short , invalidAliasHandle_t , INVALID_ALIAS_HANDLE >";
    if (!modelClockLayoutMatches(lookup)) return "layout.clocks";
    if (!hudField(lookup, "idPlayer", "thirdPersonBody", ref, 0x70a0, 32) ||
        !hudField(lookup, ref, "spawnId", "idSpawnId", 0, 4) ||
        !hudField(lookup, ref, "ptr", "idAlignedEntity*", 8, 8) ||
        !hudField(lookup, entity, "playerOwner", "idPlayer*", 0x2b28, 8) ||
        !hudField(lookup, entity, "thirdPersonFlags", "int", 0x30bc, 4) ||
        !hudField(lookup, entity, "enabled", "bool", 0x30c0, 1) ||
        !hudField(lookup, entity, "activeSync", "bool", 0x30b8, 1) ||
        !hudField(lookup, entity, "animWebAnimatorIsAnimating", "bool", 0x2980, 1))
        return "layout.owner";
    if (!hudField(lookup, entity, "baseAnimator", "idAnimator_Channel", 0x1b18, 272) ||
        !hudField(lookup, entity, "additiveSyncedAnimator", "idAnimator_Synced", 0x1ee8, 432) ||
        !hudField(lookup, "idAnimator_Base", "mergeBranch", "idMD6Branch*", 0x10, 8) ||
        !hudField(lookup, "idMD6Branch", "currentAlpha", "float", 0x3c, 4) ||
        !hudField(lookup, "idMD6Branch", "targetAlpha", "float", 0x40, 4))
        return "layout.channel";
    if (!hudField(lookup, entity, "baseAnimInfo", animInfo, 0x2990, 56) ||
        !hudField(lookup, animInfo, "curAliasHandle", alias, 0, 2) ||
        !hudField(lookup, animInfo, "startTime", timeType, 0x30, 8) ||
        !hudField(lookup, animInfo, "startBlendOut", "bool", 0x28, 1))
        return "layout.info";
    return nullptr;
}

// The addresses below are borrowed only during collection and validation.
// A snapshot owns names, paths and times, never any of these addresses.
struct Channel {
    uintptr_t entity = 0, animator = 0, merge = 0, root = 0;
    std::vector<model_clock_detail::Leaf> leaves;
};

template<class Reader>
const char* read(Reader& reader, uintptr_t player, const Frame& frame,
    int64_t tick, Channel& channel, Aligned& out) {
    auto& r = reader.r;
    auto& memory = reader.memory;
    auto& entity = channel.entity;
    if (!frame.mask() || !idle_detail::pointer(player) || player > UINTPTR_MAX - 0x38000 ||
        !memory.get(player + 0x70a0, out.spawn) || !out.spawn ||
        !r.link(player + 0x70a8, entity) || !r.same(entity + 0x2b28, player)) return "owner";
    if (!r.same(entity + 0x30c0, uint8_t{1}) || !r.same(entity + 0x30bc, 2) ||
        !r.same(entity + 0x2980, uint8_t{})) return "inactive";
    if (!memory.get(entity + 0x2990, out.alias)) return "alias";

    // The synced animator is driven by the mechanic itself. It has no
    // base alias or base start time. All its leaves, including zero-weight
    // inputs, have individual clocks and can become visible on the next tick.
    out.synced = out.alias == UINT16_MAX;
    if (out.synced && !frame.phases[Climb]) return "inactive.channel";
    channel.animator = entity + (out.synced ? 0x1ee8 : 0x1b18);
    if (!r.link(channel.animator + 0x10, channel.merge) ||
        !r.link(channel.merge + 0x18, channel.root)) return "missing.channel";
    if (!reader.walk(channel.root, 1, out.leaves, channel.leaves)) return reader.stage;
    if (out.leaves.empty()) return "empty";
    if (out.synced) out.start = out.leaves.front().start;
    else if (!memory.get(entity + 0x29c0, out.start)) return "missing.start";
    if (!out.valid(tick)) return "invalid";
    return nullptr;
}
}

template<class Memory, class Resolve>
std::optional<Aligned> sampleAligned(const Memory& memory, const GraphLookup& lookup,
    uintptr_t player, const Frame& frame, int64_t tick, Resolve resolve, const char** diagnostic = nullptr) {
    StateObservation<Memory> observed{memory, {}};
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    Aligned result;
    aligned_detail::Channel channel;
    const char* reason = aligned_detail::schema(lookup);
    if (!reason) reason = aligned_detail::read(reader, player, frame, tick, channel, result);
    if (!reason && !observed.unchanged()) reason = "unstable";
    if (diagnostic) *diagnostic = reason ? reason : "read";
    if (reason) return {};
    return result;
}

namespace aligned_detail {
inline bool sameSample(const Aligned& a, const Aligned& b) {
    if (a.spawn != b.spawn || a.synced != b.synced || a.alias != b.alias ||
        a.start != b.start || a.leaves.size() != b.leaves.size()) return false;
    for (size_t i = 0; i < a.leaves.size(); ++i) {
        const auto& x = a.leaves[i];
        const auto& y = b.leaves[i];
        if (!model_clock_detail::compatible(x, y) || x.start != y.start || x.counter != y.counter ||
            x.lastEventFrame != y.lastEventFrame) return false;
    }
    return true;
}

inline int cursor(const HandClip& c, int64_t tick) {
    const auto age = tick - c.start;
    if (age < 0 || age > INT64_C(1000000000000) || c.fraction != -1 ||
        c.scales[0] != 1 || c.scales[1] != 1 || c.scales[2] != 1) return -1;
    return idle_detail::frame(int64_t(double(age) * c.rate), c.frames, c.fps, c.wrap != 0);
}

// Single-channel entry may approach the next point event. The regular
// game update owns the event, including camera changes. Do not edit the
// handler, suppress delivery or pretend this is the destination pose.
inline int64_t beforeEvent(const HandClip& live, int64_t tick, int64_t advance, float marker) {
    if (tick <= 0 || tick > INT64_MAX - 1000000 || advance <= 0 || advance > 1000000 ||
        !live.valid(tick) || live.wrap ||
        !(marker > live.lastEventFrame && marker < live.frames) ||
        cursor(live, tick) != live.lastEventFrame || cursor(live, tick + advance) < marker) return 0;
    int64_t low = 0, high = advance;
    while (high - low > 1) {
        const auto mid = low + (high - low) / 2;
        if (cursor(live, tick + mid) < marker) low = mid;
        else high = mid;
    }
    return low;
}

// A null destination is a read-back on a later live tick. It never
// generates repairs. Markers consumed naturally since the anchor are
// allowed only when the current handler confirms each of them.
template<class Reader>
const char* evaluate(Reader& reader, const Channel& channel, const Aligned& a, const Aligned& b,
    int64_t source, int64_t tick, int64_t anchor, AlignedPlan* plan) {
    const bool verify = !plan;
    if (verify && tick <= anchor) return "not.advanced";
    if (a.spawn != b.spawn || a.synced != b.synced || a.alias != b.alias) return "different.channel";
    if (!reader.seekable || a.leaves.size() != b.leaves.size()) return "different.tree";
    auto& r = reader.r;
    const auto entity = channel.entity, stack = entity + 0xc20;
    const auto handler = stack + 0x170;
    if (!r.same(channel.merge + 0x3c, 1.f) || !r.same(channel.merge + 0x40, 1.f) ||
        !r.same(channel.merge + 0x30, int64_t{-1}) || !r.same(entity + 0x30b8, uint8_t{}) ||
        (!a.synced && !r.same(entity + 0x29b8, uint8_t{}))) return "transition";
    // A zero contribution this tick is not proof of silence if an
    // internal branch has already scheduled a fade to a different input.
    if (b.synced) {
        for (auto node : reader.visited) {
            uint8_t type = 0;
            if (!reader.memory.get(node + 12, type)) return "stale.branch";
            if (type == 2) continue;
            float alpha = 0;
            if (!reader.memory.get(node + 0x3c, alpha) || !(alpha >= 0 && alpha <= 1) ||
                !r.same(node + 0x40, alpha)) return "branch.blend";
        }
    }
    if (!r.same(stack + 0x168, b.spawn)) return "stack.owner";
    uintptr_t tree = 0, joint = 0, decl = 0;
    if (!r.link(stack + 0x688, tree) || !r.belongs(channel.root, tree)) return "stack.tree";
    if (!r.link(entity + 0x1a20, joint) || !r.link(joint, decl)) return "stack.decl";
    if (!r.same(handler + 0x4b8, 0) || !r.same(handler + 0x4c0, tick) ||
        !r.same(handler + 0x4c8, uint8_t{})) return "stack.events";

    // Match the complete ordered topology and preserve the live generation.
    // The branch weights select motion direction on a synced animator.
    // A different selection needs a new controller input, not a time seek.
    auto target = a.leaves;
    const auto delta = anchor - source;
    if (verify && b.start != a.start + delta) return "drift.start";
    for (size_t i = 0; i < b.leaves.size(); ++i) {
        const auto& live = b.leaves[i];
        auto& to = target[i];
        if (!model_clock_detail::compatible(live, to)) return "different.clip";
        const int saved = cursor(to, source);
        if (saved < 0 || to.lastEventFrame != saved) return "source.cursor";
        to.start += delta;
        const int frame = cursor(to, tick);
        if (frame < 0) return "projection";
        to.lastEventFrame = float(frame);
        if (verify) {
            if (live.start != to.start) return "drift.clock";
            if (live.lastEventFrame != to.lastEventFrame) return "drift.cursor";
        } else {
            const int from = cursor(live, tick);
            if (from < 0 || live.lastEventFrame != from) return "cursor";
        }
    }
    std::vector<typename Reader::Marker> events;
    const bool single = !verify && anchor == tick && b.leaves.size() == 1 &&
        b.start == b.leaves.front().start && target.front().start < b.start &&
        a.start == a.leaves.front().start && !target.front().wrap;
    if (!reader.markers(decl, channel.leaves, b.leaves, single ? b.leaves : target,
        0, false, events, a.synced != 0)) return "markers";
    int64_t step = 0;
    for (const auto& event : events) {
        const auto i = event.index;
        if (verify || (a.leaves[i].lastEventFrame >= event.frame) ==
            (b.leaves[i].lastEventFrame >= event.frame)) continue;
        if (!single) return "source.markers";
        const auto limit = beforeEvent(b.leaves[i], tick, b.start - target[i].start, event.frame);
        if (!limit) return "markers";
        step = step ? (std::min)(step, limit) : limit;
    }
    if (!reader.handler(stack, channel.leaves, b.leaves, events, a.synced != 0)) return "handler";
    if (!reader.memory.unchanged()) return "unstable";
    if (verify) return "verified";
    if (step) {
        plan->beforeEvent = step;
        return "markers";
    }
    if (!a.synced) plan->add(entity + 0x29c0, b.start, a.start + delta);
    for (size_t i = 0; i < b.leaves.size(); ++i) {
        const auto node = channel.leaves[i].node;
        plan->add(node + 0x28, b.leaves[i].start, target[i].start);
        plan->add(node + 0x48, b.leaves[i].lastEventFrame, target[i].lastEventFrame);
    }
    plan->ready = true;
    return "ready";
}

template<class Memory, class Resolve>
const char* prepare(const Memory& memory, const GraphLookup& lookup, uintptr_t player, const PlayerState& saved,
    const PlayerState& live, int64_t anchor, Resolve& resolve, AlignedPlan* plan) {
    if (!idle_detail::pointer(player) || player > UINTPTR_MAX - 0x38000 ||
        !(saved.life == live.life) || live.life.player != player || saved.sync || live.sync ||
        saved.tick <= 0 || anchor < saved.tick || anchor > live.tick || live.tick >= INT64_C(32000000000000))
        return "lifetime";
    if (!saved.traversal || !live.traversal || !saved.traversal->aligned) return "missing.aligned";
    const auto& a = *saved.traversal->aligned;
    if (!a.valid(saved.tick) || a.synced != (a.alias == UINT16_MAX) ||
        (a.synced && a.start != a.leaves.front().start)) return "invalid.source";
    if (!pose_detail::bound(*saved.traversal, *live.traversal)) return "attachment";
    if (auto reason = schema(lookup)) return reason;
    StateObservation<Memory> observed{memory, {}};
    if (!layout(lookup) || !pose_detail::current(observed, lookup, player, *live.traversal))
        return "stale.attachment";
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    Aligned b;
    Channel channel;
    if (auto reason = read(reader, player, *live.traversal, live.tick, channel, b)) return reason;
    if (live.traversal->aligned && !sameSample(*live.traversal->aligned, b)) return "stale.channel";
    if (b.synced) {
        const auto wall = player + owners[Climb].offset;
        if (!hudField(lookup, owners[Climb].type, "thirdPersonBody", "idAlignedEntity*", 0x15f0, 8) ||
            !hudField(lookup, owners[Climb].type, "animatorSynced", "idAnimator_Synced*", 0x15f8, 8) ||
            !reader.r.same(wall + 0x15f0, channel.entity) ||
            !reader.r.same(wall + 0x15f8, channel.animator)) return "stale.channel.owner";
    }
    return evaluate(reader, channel, a, b, saved.tick, live.tick, anchor, plan);
}
}

template<class Memory, class Resolve>
AlignedPlan planAligned(const Memory& memory, const GraphLookup& lookup, uintptr_t player,
    const PlayerState& saved, const PlayerState& live, int64_t anchor, Resolve resolve) {
    AlignedPlan plan;
    plan.status = aligned_detail::prepare(memory, lookup, player, saved, live, anchor, resolve, &plan);
    return plan;
}

template<class Memory, class Resolve>
const char* verifyAligned(const Memory& memory, const GraphLookup& lookup, uintptr_t player,
    const PlayerState& saved, const PlayerState& live, int64_t anchor, Resolve resolve) {
    return aligned_detail::prepare(memory, lookup, player, saved, live, anchor, resolve, nullptr);
}
}
