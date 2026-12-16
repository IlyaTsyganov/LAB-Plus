#pragma once

#include "player_state.h"
#include "player_state_charge_seek.h"
#include "player_state_model_clocks.h"
#include "player_state_traversal_reader.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace player11::traversal {
// Transient, like WindupPlan. Use with the motion edits in the same callback.
// A missing/inactive body web must never discard a verified hands plan.
struct PosePlan : WindupPlan {
    const char* handsStatus = "missing.hands";
    const char* bodyStatus = "missing.body";
    bool handsReady = false, bodyReady = false;
};

// Only the same uninterrupted mix can continue in place. Do not edit
// either side of a blend whose outgoing subtree is still owned by the
// previous node. This does not certify the weights or the hands clocks.
inline bool sameHandBlend(const PlayerState& saved, const PlayerState& live) {
    auto active = [](const PlayerState& s) {
        if (!s.handPhase) return false;
        const auto& h = *s.handPhase;
        return h.valid(s.tick) && h.sampled == s.tick && h.updated == s.tick && h.held &&
            !h.switching && !h.queued && h.route && h.clips && h.clips->blending &&
            !h.clips->interrupted && h.clips->leaves.size() >= 2 && !h.handsEvents.local &&
            !h.handsEvents.ignoreEventTime && h.handsEvents.processed == s.tick &&
            h.handsEvents.built == s.tick;
    };
    if (!active(saved) || !active(live) || live.tick < saved.tick) return false;
    const auto& a = *saved.handPhase;
    const auto& b = *live.handPhase;
    if (a.held != b.held || a.node != b.node || a.previous != b.previous || a.start != b.start ||
        !(*a.route == *b.route) || a.clips->leaves.size() != b.clips->leaves.size()) return false;
    for (size_t i = 0; i < a.clips->leaves.size(); ++i) {
        auto expected = a.clips->leaves[i];
        const auto& current = b.clips->leaves[i];
        expected.weight = current.weight;
        if (expected.counter != current.counter || expected.start != current.start ||
            !model_clock_detail::compatible(expected, current)) return false;
    }
    return true;
}

// A traversal can hide a weapon before its item web is ready. Read the
// complete hands tree independently and corroborate its visible subset.
template<class Memory, class Resolve>
std::vector<HandClip> sampleHandTree(const Memory& memory, const GraphLookup& lookup,
    const PlayerState& state, Resolve resolve) {
    const auto player = state.life.player;
    if (!state.handPhase || !state.traversal || !state.traversal->aligned ||
        !idle_detail::pointer(player) || player > UINTPTR_MAX - hands - 0x9200 ||
        !modelClockLayoutMatches(lookup)) return {};
    const auto& h = *state.handPhase;
    if (!h.clips || !h.held || !h.valid(state.tick) || h.updated != state.tick) return {};
    const auto hand = player + hands, web = hand + 0xfa8;
    StateObservation<Memory> observed{memory, {}};
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    auto& r = reader.r;
    uintptr_t models = 0, root = 0, tree = 0;
    int count = 0;
    std::vector<HandClip> clips;
    std::vector<model_clock_detail::Leaf> leaves;
    if (!r.same(hand + 0x338, player) || !r.same(web + 0x888, hand) ||
        !r.same(player + rightItem, h.held) || !r.same(web + 0x4cc, h.node) ||
        !r.same(web + 0x600, h.start) || !r.same(web + 0x7a0, h.updated) ||
        !r.same(web + 0x380, 0) || !r.link(web + 0x3a0, models) ||
        !observed.get(web + 0x3a8, count) || count < 1 || count > 64 ||
        !r.link(models, root) || !r.link(hand + 0x358 + 0x688, tree) || !r.belongs(root, tree) ||
        !reader.walk(root, 1, clips, leaves) || !reader.seekable ||
        !HandClips::validTree(clips, state.tick, true) ||
        !model_clock_detail::matchesPose(clips, *h.clips) || !observed.unchanged()) return {};
    if (clips.size() == h.clips->leaves.size()) return {};
    return clips;
}

namespace pose_detail {
inline bool nearPoint(Vec3 a, Vec3 b) {
    return std::abs(a.x - b.x) < .02f && std::abs(a.y - b.y) < .02f && std::abs(a.z - b.z) < .02f;
}

// Different mechanics dispatch to the very same hands web node, route
// and pair of clips. Require the actual controller and its attachment.
inline bool bound(const Frame& a, const Frame& b) {
    if (!a.mask() || a.mask() != b.mask() || a.shared != b.shared ||
        a.inhibit != b.inhibit || a.hideHands != b.hideHands) return false;
    for (unsigned i = 0; i < Count; ++i) {
        if (!a.phases[i]) continue;
        const auto& x = *a.phases[i];
        const auto& y = *b.phases[i];
        if (!x.valid(Kind(i)) || !y.valid(Kind(i)) || x.state != y.state ||
            x.transition != -1 || y.transition != -1 ||
            (x.next != -1 && x.next != x.state) || (y.next != -1 && y.next != y.state)) return false;
    }
    if (a.phases[Ledge] && (!nearPoint(a.ledge.destination, b.ledge.destination) ||
        !nearPoint(a.ledge.align, b.ledge.align))) return false;
    if (a.phases[WallGrab] && (!nearPoint(a.grab.normal, b.grab.normal) ||
        !nearPoint(a.grab.align, b.grab.align))) return false;
    if (a.phases[Climb] && (a.climb.mover || b.climb.mover || !nearPoint(a.climb.normal, b.climb.normal) ||
        !nearPoint(a.climb.anchor, b.climb.anchor))) return false;
    if (a.phases[Gravity] && (!nearPoint(a.gravity.normal, b.gravity.normal) ||
        !nearPoint(a.gravity.anchor, b.gravity.anchor))) return false;
    if (a.phases[Spring] && !nearPoint(a.spring.ground, b.spring.ground)) return false;
    if (a.phases[Bar]) {
        if (!a.bar.trigger || a.bar.trigger != b.bar.trigger || !nearPoint(a.bar.origin, b.bar.origin))
            return false;
        for (size_t i = 0; i < a.bar.axis.size(); ++i) {
            if (!nearPoint(a.bar.axis[i], b.bar.axis[i])) return false;
        }
    }
    return true;
}

template<class Memory>
bool current(const Memory& memory, const GraphLookup& lookup, uintptr_t player, const Frame& live) {
    uintptr_t back = 0;
    Frame f;
    if (!memory.get(player + manager + 0x30, back) || back != player ||
        !memory.get(player + manager + 0x10, f.shared) || !memory.get(player + 0x7ad4, f.inhibit) ||
        !memory.get(player + 0x5be8, f.hideHands)) return false;
    for (unsigned i = 0; i < Count; ++i) {
        if (!phase(memory, player, Kind(i), f.phases[i])) return false;
    }
    return details(memory, lookup, player, f) && bound(live, f) &&
        (!f.phases[Ledge] || f.ledge.serial == live.ledge.serial) &&
        (!f.phases[Bar] || f.bar.serial == live.bar.serial) &&
        (!f.phases[Climb] || f.climb.attached == live.climb.attached);
}

struct Track {
    uintptr_t web, stack, decl;
    int64_t anchor;
};

// Each web and each leaf has its own origin. Preserve those differences.
// lastTotalWeight is recomputed by the engine, it is not a blend control.
// Only align cursors that agree with the engine's unit-rate time mapping.
inline int cursor(const HandClip& c, int64_t tick) {
    if (c.fraction != -1 || c.rate != 1 || c.scales[0] != 1 || c.scales[1] != 1 || c.scales[2] != 1)
        return -1;
    return idle_detail::frame(tick - c.start, c.frames, c.fps, c.wrap != 0);
}

template<class Memory, class Resolve, class PhaseType>
const char* track(model_clock_detail::Reader<StateObservation<Memory>, Resolve>& reader,
    Track t, const PhaseType& a, const PhaseType& b, const std::vector<HandClip>& saved,
    PosePlan& plan, bool& ready) {
    if (!a.route || !b.route || a.node != b.node || !(*a.route == *b.route)) return "route";
    if (!a.clips || !b.clips) return "missing.clips";
    if (a.clips->blending || a.clips->interrupted || b.clips->blending || b.clips->interrupted)
        return "blend";
    if (!HandClips::validTree(saved, a.updated, true) ||
        !model_clock_detail::matchesPose(saved, *a.clips)) return "source.tree";
    auto& r = reader.r;
    auto& memory = reader.memory;
    uintptr_t models = 0, root = 0, tree = 0;
    int count = 0;
    if (!r.same(t.web + 0x380, 0) || !r.link(t.web + 0x3a0, models) ||
        !memory.get(t.web + 0x3a8, count) || count < 1 || count > 64 ||
        !r.link(models, root) || !r.same(models + 0x78, uint16_t{}) ||
        !r.link(t.stack + 0x688, tree) || !r.belongs(root, tree)) return "root";
    if (!(sampleRoute(memory, t.web, b.node, b.start, b.updated) == b.route)) return "stale.route";

    std::vector<HandClip> clips;
    std::vector<model_clock_detail::Leaf> leaves;
    if (!reader.walk(root, 1, clips, leaves)) return reader.stage;
    if (!reader.seekable || !HandClips::validTree(clips, b.updated, true) ||
        !model_clock_detail::matchesPose(clips, *b.clips)) return "stale.tree";
    if (clips.size() != saved.size()) return "partial.tree";

    auto target = saved;
    const auto delta = t.anchor - a.updated;
    bool differentWeights = false;
    bool finished = true;
    for (size_t i = 0; i < clips.size(); ++i) {
        const auto& live = clips[i];
        auto& to = target[i];
        differentWeights |= to.weight != live.weight;
        to.weight = live.weight;
        if (!model_clock_detail::compatible(to, live)) return "different.clip";
        finished &= !live.wrap && live.lastEventFrame == live.frames - 1 &&
            to.lastEventFrame == to.frames - 1;
    }
    // A non-looping clip held at its last sample can have a nonstandard
    // rate or marker type. There is no pose difference to repair by seeking.
    if (finished) return "observed.end";

    for (size_t i = 0; i < clips.size(); ++i) {
        const auto& live = clips[i];
        auto& to = target[i];
        const int from = cursor(live, b.updated), at = cursor(to, a.updated);
        if (from < 0 || at < 0 || live.lastEventFrame != from || to.lastEventFrame != at) return "cursor";
        to.start += delta;
        const auto frame = cursor(to, b.updated);
        if (frame < 0) return "projection";
        to.lastEventFrame = float(frame);
    }
    // Check both sides of any catch-up interval. A live handler already
    // beyond a marker may not authorize a rewind and replay of that marker.
    std::vector<typename model_clock_detail::Reader<StateObservation<Memory>, Resolve>::Marker> events;
    if (!reader.markers(t.decl, leaves, clips, target, 0, false, events)) return "markers";
    for (const auto& event : events) {
        const auto i = event.index;
        if (saved[i].weight <= .001f ||
            (saved[i].lastEventFrame >= event.frame) != (clips[i].lastEventFrame >= event.frame))
            return "source.markers";
    }
    if (!reader.handler(t.stack, leaves, clips, events)) return "handler";
    if (!memory.unchanged()) return "unstable";
    plan.add(t.web + 0x600, b.start, a.start + delta);
    for (size_t i = 0; i < clips.size(); ++i) {
        plan.add(leaves[i].node + 0x28, clips[i].start, target[i].start);
        plan.add(leaves[i].node + 0x48, clips[i].lastEventFrame, target[i].lastEventFrame);
    }
    ready = true;
    return differentWeights ? "ready.live-weights" : "ready";
}

template<class Memory, class Resolve>
const char* handTrack(const Memory& raw, uintptr_t player, const PlayerState& saved,
    const PlayerState& live, int64_t anchor, Resolve& resolve, PosePlan& plan) {
    if (!saved.handPhase || !live.handPhase) return "missing.hands";
    const auto& a = *saved.handPhase;
    const auto& b = *live.handPhase;
    auto stable = [](const HandPhase& h, int64_t tick) {
        return h.valid(tick) && h.sampled == tick && h.updated == tick && h.held &&
            !h.switching && !h.queued && h.clips && !h.handsEvents.local &&
            idle_detail::quiet(h.handsEvents, tick) && h.handsEvents.processed == tick;
    };
    if (!stable(a, saved.tick) || !stable(b, live.tick)) return "transition";
    // Previous is provenance, not the current route. Different predecessor
    // nodes are expected on a cross-slot switch. Revalidate the actual live
    // predecessor below and require the complete settled route and tree.
    if (a.held != b.held) return "binding";

    StateObservation<Memory> observed{raw, {}};
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    auto& r = reader.r;
    const auto hand = player + hands, web = hand + 0xfa8, stack = hand + 0x358;
    const auto handler = stack + 0x170;
    uintptr_t visible = 0, inventory = 0, render = 0, joint = 0, decl = 0;
    if (!r.same(hand + 0x338, player) || !r.same(web + 0x888, hand) ||
        !r.same(web + 0x4ce, b.previous) || !r.same(player + rightItem, b.held) ||
        !r.link(player + rightItem + 8, visible) || !r.same(visible + 0xb0, player) ||
        !r.link(visible + 0x38, inventory) || !r.same(hand + 0x2988 + 8, inventory) ||
        !r.same(hand + 0x8850, uintptr_t{}) || !r.same(hand + 0x8860, uintptr_t{}) ||
        !r.link(hand + 0x350, render) || !r.link(render + 0x4c0, joint) || !r.link(joint, decl))
        return "owner";
    if (!r.same(hand + 0xf98, live.tick) || !r.same(stack + 0x699, uint8_t{}) ||
        !r.same(handler + 0x4b8, 0) || !r.same(handler + 0x4c0, live.tick) ||
        !r.same(handler + 0x4c8, uint8_t{})) return "stale.handler";

    // Active-only slots are usable if the live tree itself has no silent
    // siblings. Never infer a missing origin from the visible neighbour.
    const auto& source = !saved.traversal->handTree.empty() ? saved.traversal->handTree :
        saved.moduleAction ? saved.moduleAction->clocks.hands : a.clips->leaves;
    return track(reader, {web, stack, decl, anchor}, a, b, source, plan, plan.handsReady);
}

template<class Memory, class Resolve>
const char* bodyTrack(const Memory& raw, const GraphLookup& lookup, uintptr_t player, const PlayerState& saved,
    const PlayerState& live, int64_t anchor, Resolve& resolve, PosePlan& plan) {
    if (!saved.traversal->body || !live.traversal->body) return "missing.body";
    const auto& a = *saved.traversal->body;
    const auto& b = *live.traversal->body;
    if (!a.valid(saved.tick) || !b.valid(live.tick) || !a.clips || !b.clips) return "missing.clips";
    if (a.updated != saved.tick || b.updated != live.tick ||
        !a.clips->valid(saved.tick) || !b.clips->valid(live.tick)) return "observed.dormant";

    StateObservation<Memory> observed{raw, {}};
    const auto fresh = sampleBody(observed, player, live.tick, lookup, resolve);
    if (!fresh || fresh->node != b.node || fresh->start != b.start || fresh->updated != b.updated)
        return "stale.body";
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    auto& r = reader.r;
    const auto web = player + graph;
    uintptr_t owner = 0, joint = 0, decl = 0, list = 0;
    int count = 0, matches = 0;
    if (!r.link(web + 0x980, owner) || !r.link(owner + 0x1a20, joint) || !r.link(joint, decl) ||
        !r.same(owner + 0x19bb, uint8_t{}) || !r.same(owner + 0x19b4, 1.f) ||
        !r.same(owner + 0x18c8, uintptr_t{})) return "owner";
    const auto stack = owner + 0xc20;
    if (!r.link(stack + 0x640, list) || !observed.get(stack + 0x648, count) ||
        count < 1 || count > 64) return "stack";
    for (int i = 0; i < count; ++i) {
        uintptr_t animator = 0;
        if (!observed.get(list + i * 8, animator)) return "stack";
        matches += animator == web;
    }
    if (matches != 1 || !r.quietStack(stack, live.tick, false) || !r.same(stack + 0x699, uint8_t{}))
        return "inactive.stack";
    return track(reader, {web, stack, decl, anchor}, a, b, a.clips->leaves, plan, plan.bodyReady);
}
}

// anchor is the live game tick corresponding to the snapshot. If delayed,
// project all clocks to live.tick, but never project across an event.
template<class Memory, class Resolve>
PosePlan planPose(const Memory& memory, const GraphLookup& lookup, uintptr_t player, const PlayerState& saved,
    const PlayerState& live, int64_t anchor, Resolve resolve) {
    auto skip = [](const char* status) {
        PosePlan result;
        result.handsStatus = result.bodyStatus = status;
        return result;
    };
    if (!idle_detail::pointer(player) || player > UINTPTR_MAX - 0x38000 ||
        !(saved.life == live.life) || live.life.player != player || saved.sync || live.sync ||
        saved.tick <= 0 || anchor < saved.tick || anchor > live.tick || live.tick >= INT64_C(32000000000000))
        return skip("lifetime");
    if (!saved.traversal || !live.traversal || !pose_detail::bound(*saved.traversal, *live.traversal))
        return skip("attachment");
    if (!layout(lookup) || !modelClockLayoutMatches(lookup)) return skip("layout");
    StateObservation<Memory> observed{memory, {}};
    if (!pose_detail::current(observed, lookup, player, *live.traversal)) return skip("stale.attachment");
    PosePlan plan;
    plan.handsStatus = pose_detail::handTrack(memory, player, saved, live, anchor, resolve, plan);
    plan.bodyStatus = pose_detail::bodyTrack(memory, lookup, player, saved, live, anchor, resolve, plan);
    if (!observed.unchanged()) return skip("unstable.attachment");
    return plan;
}
}
