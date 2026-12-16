#pragma once

#include "player_state_graph_tail.h"
#include "player_state_traversal_pose.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace player11::traversal::blend {
// Both halves stay in the model cache during a two-way transition.
// The outgoing tree may already have dropped its parent link.
inline bool ownedOutgoing(uintptr_t root, uintptr_t parent) {
    return root && (!parent || parent == root);
}

inline bool layout(const GraphLookup& lookup) {
    constexpr auto branch = "idMD6Branch";
    return tail_detail::layout(lookup) &&
        hudField(lookup, "idAnimEventHandler::trackedEvent_t", "triggeredTime", timeType, 8, 8) &&
        hudField(lookup, "idAnimator_AnimWeb::idModelAnimState", "branches", "idMD6Branch*[2]", 8, 16) &&
        hudField(lookup, branch, "currentAlpha", "float", 0x3c, 4) &&
        hudField(lookup, branch, "targetAlpha", "float", 0x40, 4) &&
        hudField(lookup, branch, "alphaRate", "float", 0x44, 4) &&
        hudField(lookup, branch, "blendType", "idMD6Branch::blendType_t", 0x48, 4);
}

struct Binding {
    uintptr_t web = 0, root = 0, stack = 0, decl = 0;
    HandBlend mix;
    int delivered = 0;
    int64_t sample = 0;
    std::vector<HandClip> clips;
    std::vector<model_clock_detail::Leaf> leaves;
};

inline bool candidate(const HandPhase& h, int64_t tick) {
    const auto& events = h.handsEvents;
    return h.valid(tick) && h.sampled == tick && h.updated == tick && h.held &&
        h.previous >= 0 && h.previous != h.node && h.route && !h.queued && !h.switching &&
        h.clips && h.clips->blending && !h.clips->interrupted &&
        !events.local && !events.ignoreEventTime && events.cursor >= 0 &&
        events.processed == tick && events.built == tick;
}

template<class Reader>
bool cached(Reader& reader, Binding& out, uintptr_t model, uintptr_t child, int16_t node, uint32_t path) {
    auto& r = reader.r;
    auto& m = reader.memory;
    uintptr_t list = 0, tree = 0;
    int count = 0;
    if (!r.link(model + 0x18, list) || !m.get(model + 0x20, count) || count < 2 || count > 8)
        return false;
    for (int i = 0; i < count; ++i) {
        uintptr_t entry = 0;
        int16_t index = -1;
        if (!r.link(list + 8 * i, entry) || !m.get(entry + 8, index)) return false;
        if (index != node) continue;
        if (tree || !r.same(entry, child) || !r.same(entry + 10, int16_t{}) ||
            !r.same(entry + 16, out.web)) return false;
        tree = entry;
    }
    const auto first = out.leaves.size();
    uintptr_t pointers = 0;
    if (!tree || !reader.walk(child, path, out.clips, out.leaves) || !reader.seekable ||
        !reader.list(tree + 0x30, pointers, count, 256) || count <= 0 ||
        out.leaves.size() - first != size_t(count)) return false;
    for (int i = 0; i < count; ++i) {
        if (!r.same(pointers + i * 8, out.leaves[first + i].node)) return false;
    }
    return true;
}

template<class Reader>
const char* read(Reader& reader, uintptr_t player, const HandPhase& h, Binding& out) {
    auto& r = reader.r;
    auto& m = reader.memory;
    if (!idle_detail::pointer(player) || player > UINTPTR_MAX - hands - 0x9200 ||
        !candidate(h, h.sampled)) return "mix.phase";
    const auto hand = player + hands;
    const auto web = out.web = hand + 0xfa8;
    const auto stack = out.stack = hand + 0x358;
    const auto handler = stack + 0x170;
    uintptr_t models = 0, tree = 0, render = 0, joint = 0, decl = 0;
    int count = 0;
    if (!r.same(hand + 0x338, player) || !r.same(web + 0x888, hand) ||
        !r.same(player + rightItem, h.held) || !r.same(web + 0x380, 0) ||
        !r.same(web + 0x4cc, h.node) || !r.same(web + 0x4ce, h.previous) ||
        !r.same(web + 0x600, h.start) || !r.same(web + 0x7a0, h.updated) ||
        !m.get(web + 0x608, out.mix.previousStart) || out.mix.previousStart > h.start ||
        !r.link(web + 0x358, decl) || !m.get(web + 0x660, out.mix.declaration) ||
        !r.same(decl + 0x194, out.mix.declaration) ||
        !reader.list(web + 0x3a0, models, count, 64) || !count ||
        !(sampleRoute(m, web, h.node, h.start, h.updated) == h.route)) return "mix.owner";
    if (!r.link(hand + 0x350, render) || !r.link(render + 0x4c0, joint) || !r.same(stack + 16, joint) ||
        !r.link(joint, out.decl) || !r.same(hand + 0xf98, h.sampled) || !r.same(stack + 0x699, uint8_t{}) ||
        !r.same(handler + 0x4b8, h.handsEvents.cursor) || !r.same(handler + 0x4c0, h.sampled) ||
        !r.same(handler + 0x4c8, uint8_t{})) return "mix.stack";
    out.delivered = h.handsEvents.cursor;
    out.sample = h.sampled;
    auto& root = out.root;
    uintptr_t left = 0, right = 0, parent = 0;
    if (!r.link(models, root) || !r.same(models + 8, root) || !r.same(models + 0x78, uint16_t{1}) ||
        !r.link(stack + 0x688, tree) || !r.belongs(root, tree) || !r.same(root + 12, uint8_t{}) ||
        !r.link(root + 16, left) || !r.link(root + 24, right) || !m.get(left, parent) ||
        !ownedOutgoing(root, parent) ||
        !r.same(right, root) || !r.same(root + 0x28, int64_t{-1}) || !r.same(root + 0x30, int64_t{-1}) ||
        !r.same(root + 0x48, 0) || !r.same(root + 0x40, 1.f) ||
        !m.get(root + 0x3c, out.mix.alpha) || !m.get(root + 0x44, out.mix.rate) ||
        !out.mix.valid(h.sampled)) return "mix.root";
    reader.visited.push_back(root);
    if (!cached(reader, out, models, left, h.previous, 2)) return "mix.outgoing";
    if (!cached(reader, out, models, right, h.node, 3)) return "mix.incoming";
    if (!HandClips::validTree(out.clips, h.sampled, true) ||
        !model_clock_detail::matchesPose(out.clips, *h.clips)) return "mix.pose";
    return nullptr;
}

inline float project(const HandBlend& value, int64_t elapsed) {
    return (std::min)(1.f, value.alpha + float(double(elapsed) * value.rate / gameTimerTicksPerSecond));
}

// An observation may be at an event boundary. Never dispatch events or
// alter event records, and never jump across an undelivered marker.
template<class Reader>
bool receipts(Reader& reader, const Binding& live, const std::vector<HandClip>& target) {
    std::vector<typename Reader::Marker> events;
    return reader.markers(live.decl, live.leaves, live.clips, target, 0, false, events, true) &&
        reader.handler(live.stack, live.leaves, live.clips, events, true, live.delivered, live.sample);
}

template<class Memory, class Resolve>
const char* capture(const Memory& raw, const GraphLookup& lookup, PlayerState& state, Resolve resolve) {
    if (!state.traversal || !state.traversal->aligned || !state.handPhase ||
        !candidate(*state.handPhase, state.tick)) return "mix.inactive";
    if (!layout(lookup)) return "mix.layout";
    StateObservation<Memory> observed{raw, {}};
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    Binding b;
    if (auto reason = read(reader, state.life.player, *state.handPhase, b)) return reason;
    if (!receipts(reader, b, b.clips) || !observed.unchanged()) return "mix.history";
    state.traversal->handTree = std::move(b.clips);
    state.traversal->handBlend = b.mix;
    return "mix.captured";
}

inline bool incoming(uint32_t path) {
    while (path > 3) path >>= 1;
    return path == 3;
}

// The ordinary equipment reset can supply a looping predecessor. It
// cannot reconstruct the middle of a different non-looping action.
inline bool loopingOrigin(const Frame& f) {
    if (!f.handBlend || f.handTree.size() < 2) return false;
    bool loop = false;
    for (const auto& clip : f.handTree) {
        if (incoming(clip.path) || clip.weight <= .001f) continue;
        if (!clip.wrap) return false;
        loop = true;
    }
    return loop;
}

inline const char* projectClips(const Frame& source, const Binding& live,
    int64_t sourceTick, int64_t tick, int64_t anchor, std::vector<HandClip>& projected,
    const std::vector<uint8_t>* rebound = nullptr) {
    if (!source.handBlend || !source.handBlend->valid(sourceTick) ||
        !live.mix.valid(tick) || source.handBlend->declaration != live.mix.declaration ||
        source.handBlend->rate != live.mix.rate || source.handTree.size() != live.clips.size() ||
        !HandClips::validTree(source.handTree, sourceTick, true) ||
        !HandClips::validTree(live.clips, tick, true) || anchor < sourceTick || anchor > tick ||
        sourceTick <= 0 || tick >= INT64_C(32000000000000)) return "mix.shape";
    if (rebound && rebound->size() != live.clips.size()) return "mix.generation";
    const auto alpha = project(*source.handBlend, tick - anchor);
    projected = source.handTree;
    for (size_t i = 0; i < projected.size(); ++i) {
        auto& c = projected[i];
        const auto& now = live.clips[i];
        const bool right = incoming(c.path);
        const float side = right ? source.handBlend->alpha : 1 - source.handBlend->alpha;
        const float contribution = c.weight / side;
        const float expected = contribution * (right ? live.mix.alpha : 1 - live.mix.alpha);
        if (rebound) c.counter = (*rebound)[i];
        if (c.counter != now.counter) return "mix.generation";
        if (c.path < 2 || !std::isfinite(expected) ||
            std::abs(now.weight - expected) > .00001f) return "mix.weight";
        c.weight = now.weight;
        if (!model_clock_detail::compatible(c, now) || c.lastEventFrame < 0 ||
            pose_detail::cursor(c, sourceTick) != c.lastEventFrame ||
            pose_detail::cursor(now, tick) != now.lastEventFrame) return "mix.cursor";
        c.start += anchor - sourceTick;
        c.lastEventFrame = float(pose_detail::cursor(c, tick));
        c.weight = contribution * (right ? alpha : 1 - alpha);
        if (!c.valid(tick, true)) return "mix.projection";
    }
    return nullptr;
}

template<class Memory, class Resolve>
const char* seek(const Memory& raw, const GraphLookup& lookup, const PlayerState& saved,
    const PlayerState& live, int64_t anchor, Resolve resolve, WindupPlan* edits,
    std::vector<uint8_t>* rebound = nullptr) {
    if (!saved.traversal || !saved.traversal->handBlend || !saved.handPhase || !live.handPhase ||
        !live.traversal || !(saved.life == live.life) || !pose_detail::bound(*saved.traversal, *live.traversal) ||
        !candidate(*saved.handPhase, saved.tick) || !candidate(*live.handPhase, live.tick) ||
        !layout(lookup)) return "mix.phase";
    const auto& a = *saved.handPhase;
    const auto& b = *live.handPhase;
    const auto& source = *saved.traversal;
    if (a.held != b.held || a.node != b.node || a.previous != b.previous || !(*a.route == *b.route) ||
        !model_clock_detail::matchesPose(source.handTree, *a.clips)) return "mix.route";
    StateObservation<Memory> observed{raw, {}};
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    Binding current;
    if (auto reason = read(reader, live.life.player, b, current)) return reason;
    std::vector<HandClip> projected;
    // A new contact owns new leaves. Keep their counters for readback
    // only, never transplant an init counter from another activation.
    std::vector<uint8_t> generation;
    const bool fresh = rebound && edits && rebound->empty();
    if (fresh) {
        for (const auto& clip : current.clips) generation.push_back(clip.counter);
    }
    const auto counters = fresh ? &generation : rebound;
    if (auto reason = projectClips(source, current, saved.tick, live.tick, anchor, projected, counters))
        return reason;
    if (edits && !fresh) {
        const auto shift = b.start - a.start;
        if (current.mix.previousStart - source.handBlend->previousStart != shift) return "mix.lineage";
        for (size_t i = 0; i < projected.size(); ++i) {
            if (current.clips[i].start - source.handTree[i].start != shift) return "mix.lineage";
        }
    }
    const auto delta = anchor - saved.tick;
    const auto alpha = project(*source.handBlend, live.tick - anchor);
    const auto prev = source.handBlend->previousStart;
    if (prev > a.start) return "mix.lineage";
    const bool history = receipts(reader, current, projected);
    if (!observed.unchanged()) return "mix.unstable";
    if (!history) return "mix.events";
    if (edits) {
        if (anchor != live.tick || b.handsEvents.cursor) return "mix.busy";
        if (fresh) *rebound = std::move(generation);
        edits->add(current.web + 0x600, b.start, a.start + delta);
        edits->add(current.web + 0x608, current.mix.previousStart, prev + delta);
        edits->add(current.root + 0x3c, current.mix.alpha, alpha);
        for (size_t i = 0; i < projected.size(); ++i) {
            const auto leaf = current.leaves[i].node;
            edits->add(leaf + 0x28, current.clips[i].start, projected[i].start);
            edits->add(leaf + 0x48, current.clips[i].lastEventFrame, projected[i].lastEventFrame);
        }
        return nullptr;
    }
    if (b.start != a.start + delta || current.mix.previousStart != prev + delta ||
        std::abs(current.mix.alpha - alpha) > .00001f) return "mix.drift";
    for (size_t i = 0; i < projected.size(); ++i) {
        const auto& x = current.clips[i];
        const auto& y = projected[i];
        if (x.start != y.start || x.lastEventFrame != y.lastEventFrame ||
            std::abs(x.weight - y.weight) > .00001f) return "mix.drift.leaf";
    }
    return nullptr;
}
}
