#pragma once

#include "player_state_model_clocks.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace player11 {
// Diagnostic values owned by one player session. A tracked row is evidence
// of the handler's current history, never an instruction to dispatch an event.
struct TrackedMarker {
    uint32_t path = 0, id = 0;
    int16_t number = -1, loop = -1;
    float frame = -1;
    int64_t start = -1, triggered = -1;

    bool sameOccurrence(const TrackedMarker& other) const {
        return path == other.path && id == other.id && number == other.number &&
            frame == other.frame && loop == other.loop;
    }
};

struct MarkerTrack {
    std::string error = "missing";
    std::vector<HandClip> clips;
    std::vector<TrackedMarker> rows;
    int queued = 0, scoped = 0, critical = 0;

    const HandClip* clip(uint32_t path) const {
        for (const auto& c : clips) if (c.path == path) return &c;
        return nullptr;
    }

    std::string describe() const {
        if (!error.empty()) return error;
        std::ostringstream out;
        out.precision(std::numeric_limits<float>::max_digits10);
        out << rows.size() << "(" << queued << "/" << scoped << "/" << critical << ")";
        for (size_t i = 0; i < (std::min)(rows.size(), size_t{8}); ++i) {
            const auto& row = rows[i];
            const auto* leaf = clip(row.path);
            if (!leaf) return "invalid.path";
            out << "[" << row.path << "/" << int(leaf->counter) << "/" << row.loop
                << "/" << row.number << "/" << row.id << "@" << row.frame
                << "/" << row.start << "/" << row.triggered << "]";
        }
        if (rows.size() > 8) out << "...";
        return out.str();
    }

    std::string compare(const MarkerTrack& source) const {
        if (!source.error.empty()) return "missing.source";
        if (!error.empty()) return "missing.live";
        if (queued != source.queued || scoped != source.scoped || critical != source.critical)
            return "diff.queue";
        if (rows.size() != source.rows.size()) return "diff.count";
        // An identical logical occurrence may belong to a fresh native
        // initialization. Record that distinction even when clocks line up.
        bool restarted = false, drift = false;
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& a = source.rows[i];
            const auto& b = rows[i];
            const auto* old = source.clip(a.path);
            const auto* live = clip(b.path);
            if (!old || !live || !idle_detail::sameClip(*old, *live) || old->wrap != live->wrap)
                return "diff.branch";
            if (a.loop != b.loop) return "diff.loop";
            if (!a.sameOccurrence(b)) return "diff.marker";
            restarted |= old->counter != live->counter;
            drift |= a.start - old->start != b.start - live->start ||
                a.triggered - old->start != b.triggered - live->start;
        }
        if (drift) return restarted ? "diff.init+clock" : "diff.clock";
        if (restarted) return "diff.init";
        return rows.empty() ? "empty" : "match";
    }
};

struct MarkerHistory {
    uint32_t held = 0;
    int16_t node = -1;
    MarkerTrack handsTrack, itemTrack;

    static MarkerHistory unavailable(const char* reason) {
        MarkerHistory result;
        result.handsTrack.error = result.itemTrack.error = reason;
        return result;
    }

    std::string describe() const {
        return "markerOwner=" + std::to_string(held) + " markerNode=" + std::to_string(node) +
            " handsTracked=" + handsTrack.describe() + " itemTracked=" + itemTrack.describe();
    }

    std::string compare(const MarkerHistory& source) const {
        if (!source.held) return "tracked=missing.source";
        if (!held) return "tracked=missing.live";
        if (held != source.held) return "tracked=incompatible.owner";
        if (node != source.node) return "tracked=incompatible.node";
        return "handsHistory=" + handsTrack.compare(source.handsTrack) +
            " itemHistory=" + itemTrack.compare(source.itemTrack);
    }
};

namespace marker_detail {
template<class Memory, class Resolve>
MarkerTrack track(model_clock_detail::Reader<Memory, Resolve>& reader, uintptr_t stack,
    uintptr_t model, int64_t tick, const AnimEventSample& events, uintptr_t processed) {
    auto failure = [](const char* reason) {
        MarkerTrack out;
        out.error = reason;
        return out;
    };
    MarkerTrack result;
    const auto& m = reader.memory;
    const auto& r = reader.r;
    const auto handler = stack + 0x170;
    uintptr_t list = 0;
    int count = 0;
    if (!r.same(processed, events.processed) || !r.same(stack + 0x699, events.local) ||
        !r.same(handler + 0x4b8, events.cursor) || !r.same(handler + 0x4c0, events.built) ||
        !r.same(handler + 0x4c8, events.ignoreEventTime)) return failure("changed.handler");
    if (!reader.list(handler, list, count, 256) ||
        !m.get(handler + 0x20, result.queued) || result.queued < 0 || result.queued > 256 ||
        !m.get(handler + 0x38, result.scoped) || result.scoped < 0 || result.scoped > 256 ||
        !m.get(handler + 0x428, result.critical) || result.critical < 0 || result.critical > 16)
        return failure("invalid.list");
    result.error.clear();
    if (!count) return result;

    // Walk outward from a verified live owner. The handler can still
    // retain pointers to an interrupted or retired branch. Never follow
    // pointers supplied by a tracked record.
    uintptr_t tree = 0, root = 0;
    std::vector<model_clock_detail::Leaf> leaves;
    if (!r.link(model, root) || !m.get(stack + 0x688, tree) ||
        (tree && !r.belongs(root, tree)) || !reader.walk(root, 1, result.clips, leaves) ||
        leaves.size() != result.clips.size()) return failure("missing.tree");
    result.rows.reserve(count);
    for (int i = 0; i < count; ++i) {
        const auto p = list + 48 * i;
        TrackedMarker row;
        uint8_t counter = 0;
        uintptr_t leaf = 0, animation = 0;
        if (!m.get(p, row.start) || !m.get(p + 8, row.triggered) ||
            !m.get(p + 0x10, row.number) || !m.get(p + 0x12, counter) ||
            !m.get(p + 0x14, row.id) || !m.get(p + 0x18, animation) || !m.get(p + 0x20, row.frame) ||
            !m.get(p + 0x24, row.loop) || !m.get(p + 0x28, leaf)) return failure("missing.row");
        const auto at = std::find_if(leaves.begin(), leaves.end(), [&](const auto& item) {
            return item.node == leaf && item.animation == animation;
        });
        if (at == leaves.end()) return failure("unbound.leaf");
        const auto& clip = result.clips[at - leaves.begin()];
        if (counter != clip.counter) return failure("unbound.init");
        if (!clip.valid(tick, true) || row.number < 0 || row.id == UINT32_MAX ||
            row.loop < 0 || (!clip.wrap && row.loop) || !(row.frame >= 0 && row.frame < clip.frames) ||
            row.start < 0 || row.triggered < 0) return failure("invalid.row");
        row.path = clip.path;
        if (std::any_of(result.rows.begin(), result.rows.end(),
            [&](const auto& old) { return old.sameOccurrence(row); })) return failure("ambiguous.row");
        result.rows.push_back(row);
    }
    return result;
}

template<class Memory, class Resolve>
MarkerHistory observe(const Memory& memory, uintptr_t player, const HandPhase& phase, Resolve resolve) {
    if (!idle_detail::pointer(player) || player > UINTPTR_MAX - hands - 0x9200 ||
        !phase.held || !phase.valid(phase.sampled)) return MarkerHistory::unavailable("missing.phase");
    StateObservation<Memory> observed{memory, {}};
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    auto& r = reader.r;
    const auto hand = player + hands, web = hand + 0xfa8, item = hand + 0x2988;
    uintptr_t object = 0, inventory = 0, models = 0;
    int count = 0;
    if (!r.same(hand + 0x338, player) || !r.same(web + 0x888, hand) ||
        !r.same(player + rightItem, phase.held) || !r.link(player + rightItem + 8, object) ||
        !r.same(object + 0xb0, player) || !r.link(object + 0x38, inventory) ||
        !r.same(item + 8, inventory)) return MarkerHistory::unavailable("missing.owner");
    if (!r.same(web + 0x4cc, phase.node) || !r.same(web + 0x600, phase.start) ||
        !r.same(web + 0x7a0, phase.updated) || !r.same(web + 0x380, 0) ||
        !r.link(web + 0x3a0, models) || !observed.get(web + 0x3a8, count) ||
        count < 1 || count > 64) return MarkerHistory::unavailable("missing.web");
    MarkerHistory result;
    result.held = phase.held;
    result.node = phase.node;
    result.handsTrack = track(reader, hand + 0x358, models, phase.sampled, phase.handsEvents, hand + 0xf98);
    // An empty item pose during a transition must not erase the hands history.
    if (!r.visitItemModel(web, count, item, [&](int index, uintptr_t) {
        result.itemTrack = track(reader, item + 0x80, models + 128 * index, phase.sampled,
            phase.itemEvents, item + 0xcc0);
        return true;
    })) result.itemTrack.error = "missing.model";
    if (!observed.unchanged()) return MarkerHistory::unavailable("changed");
    return result;
}
}

template<class Memory, class Resolve>
MarkerHistory observeMarkerHistory(const Memory& memory, uintptr_t player, const GraphLookup& lookup,
    const HandPhase& phase, Resolve resolve) {
    constexpr auto row = "idAnimEventHandler::trackedEvent_t";
    if (!lookup || !modelClockLayoutMatches(lookup) ||
        !hudField(lookup, row, "startTime", timeType, 0, 8) ||
        !hudField(lookup, row, "triggeredTime", timeType, 8, 8)) return MarkerHistory::unavailable("layout");
    return marker_detail::observe(memory, player, phase, resolve);
}
}
