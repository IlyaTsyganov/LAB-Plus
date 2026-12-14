#pragma once

#include "player_state_clips.h"

namespace player11 {
inline bool graphRouteLayoutMatches(const GraphLookup& lookup) {
    constexpr auto graph = "idAnimator_AnimWeb";
    constexpr auto event = "idAnimWebEvent";
    constexpr auto node = "idIndex < short , idAnimWeb::invalidNodeIndex_t , - 1 >";
    constexpr auto web = "idIndex < short , idAnimWeb::invalidSubWebIndex_t , - 1 >";
    constexpr auto state = "idIndex < short , idAnimWeb::invalidStateIndex_t , - 1 >";
    return clipLayoutMatches(lookup) &&
        hudField(lookup, graph, "destSubWebIndex", web, 0x500, 2) &&
        hudField(lookup, graph, "destStateIndex", state, 0x502, 2) &&
        hudField(lookup, graph, "viaSubWebIndex", web, 0x504, 2) &&
        hudField(lookup, graph, "viaStateIndex", state, 0x506, 2) &&
        hudField(lookup, graph, "curEdgeNodeIndex", node, 0x50a, 2) &&
        hudField(lookup, graph, "curEdgeIndex", "short", 0x50c, 2) &&
        hudField(lookup, graph, "interruptPath", "interruptPath_t", 0x5f4, 4) &&
        hudField(lookup, graph, "interruptBlend", "interruptBlend_t", 0x5f8, 4) &&
        hudField(lookup, graph, "nodeStartFrame", "int", 0x610, 4) &&
        hudField(lookup, graph, "blendEventMask", "int", 0x658, 4) &&
        hudField(lookup, "idAnimWebRoute", "path",
            "idIndex < short , idAnimWeb::invalidNodeIndex_t , - 1 >[32]", 0, 64) &&
        hudField(lookup, graph, "eventHandler", "idAnimWebEventHandler", 0x6bc, 176) &&
        hudField(lookup, "idAnimWebEventHandler", "events", "idAnimWebEvent[11]", 0, 176) &&
        lookup(event).size == 16 && hudField(lookup, event, "swi", web, 0, 2) &&
        hudField(lookup, event, "si", state, 2, 2) && hudField(lookup, event, "viaSwi", web, 4, 2) &&
        hudField(lookup, event, "viaSi", state, 6, 2) && hudField(lookup, event, "eventNum", "int", 8, 4) &&
        hudField(lookup, event, "priority", "idAnimWebEvent::priority_t", 12, 4);
}

inline bool handSubwebLayoutMatches(const GraphLookup& lookup) {
    constexpr auto list = "idList < idDeclAnimWebNode * , TAG_DECL_ANIMWEB , false >";
    constexpr auto node = "idDeclAnimWebNode";
    return hudField(lookup, "idAnimator_AnimWeb", "decl", "idDeclAnimWeb*", 0x358, 8) &&
        hudField(lookup, "idDeclAnimWeb", "nodes", list, 0x78, 24) &&
        hudField(lookup, list, "list", "idDeclAnimWebNode**", 0, 8) &&
        hudField(lookup, list, "num", "int", 8, 4) && hudField(lookup, list, "size", "int", 12, 4) &&
        hudField(lookup, node, "nodeIndex", "idIndex < short , idAnimWeb::invalidNodeIndex_t , - 1 >", 0x30, 2) &&
        hudField(lookup, node, "subWebIndex", "idIndex < short , idAnimWeb::invalidSubWebIndex_t , - 1 >", 0x32, 2) &&
        hudField(lookup, node, "stateIndex", "idIndex < short , idAnimWeb::invalidStateIndex_t , - 1 >", 0x34, 2);
}

template<class Memory>
bool sameHandSubweb(const Memory& memory, uintptr_t web, int16_t source, int16_t target) {
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) actual{};
        return memory.get(at, actual) && actual == expected;
    };
    uintptr_t decl = 0, nodes = 0;
    int count = 0, capacity = 0;
    if (source < 0 || target < 0 || !memory.get(web + 0x358, decl) || !decl ||
        !memory.get(decl + 0x78, nodes) || !nodes || !memory.get(decl + 0x80, count) ||
        !memory.get(decl + 0x84, capacity) || count > capacity || capacity > 32768 ||
        source >= count || target >= count) return false;
    auto read = [&](int16_t index, int16_t& subweb) {
        const auto row = nodes + uintptr_t(index) * 8;
        uintptr_t info = 0;
        int16_t state = -1;
        return memory.get(row, info) && info && same(info + 0x30, index) &&
            memory.get(info + 0x32, subweb) && subweb >= 0 &&
            memory.get(info + 0x34, state) && state >= 0 && same(row, info);
    };
    int16_t a = -1, b = -1;
    return read(source, a) && read(target, b) && a == b &&
        same(web + 0x358, decl) && same(decl + 0x78, nodes) && same(decl + 0x80, count) &&
        same(web + 0x4cc, source);
}

// Inspect the very first observed simulation step. A matching inventory
// entry is not evidence that the displayed action has resumed.
enum class PlaybackCheck { Missing, Item, Node, Route, Clock, Clips, Aligned };

inline const char* playbackName(PlaybackCheck result) {
    switch (result) {
    case PlaybackCheck::Item: return "different item";
    case PlaybackCheck::Node: return "different action";
    case PlaybackCheck::Route: return "different route or events";
    case PlaybackCheck::Clock: return "different phase";
    case PlaybackCheck::Clips: return "different clips";
    case PlaybackCheck::Aligned: return "observed clocks aligned";
    default: return "incomplete sample";
    }
}

inline bool alignedClips(const HandClips& a, const HandClips& b, int64_t delta) {
    if (a.blending != b.blending || a.interrupted != b.interrupted || a.leaves.size() != b.leaves.size())
        return false;
    for (size_t i = 0; i < a.leaves.size(); ++i) {
        const auto& x = a.leaves[i];
        const auto& y = b.leaves[i];
        if (x.name != y.name || x.path != y.path || x.frames != y.frames || x.fps != y.fps ||
            x.rate != y.rate || x.wrap != y.wrap || x.fraction != y.fraction ||
            y.start - x.start != delta) return false;
        for (size_t j = 0; j < 3; ++j) if (x.scales[j] != y.scales[j]) return false;
    }
    return true;
}

inline PlaybackCheck comparePlayback(const ActorAnimation& saved, const ActorAnimation& live,
    int64_t sampled, int64_t applied, int64_t tick) {
    if (applied < sampled || tick <= applied || live.updated != tick ||
        !saved.valid(sampled) || !live.valid(tick)) return PlaybackCheck::Missing;
    if (saved.index != live.index) return PlaybackCheck::Item;
    if (saved.node != live.node) return PlaybackCheck::Node;
    if (saved.pending != live.pending || (saved.route && live.route && !(*saved.route == *live.route)))
        return PlaybackCheck::Route;
    if (live.start - saved.start != applied - sampled) return PlaybackCheck::Clock;
    if (!saved.route || !live.route) return PlaybackCheck::Missing;
    if (!alignedClips(saved.clips, live.clips, applied - sampled)) return PlaybackCheck::Clips;
    for (size_t i = 0; i < saved.sync.size(); ++i) {
        const auto& a = saved.sync[i];
        const auto& b = live.sync[i];
        if (a.data != b.data || a.group != b.group || a.flags != b.flags) return PlaybackCheck::Clips;
    }
    return PlaybackCheck::Aligned;
}

inline PlaybackCheck comparePlayback(const HandPhase& saved, const HandPhase& live, int64_t applied) {
    if (applied < saved.sampled || live.sampled <= applied || live.updated != live.sampled ||
        !saved.valid(saved.sampled) || !live.valid(live.sampled)) return PlaybackCheck::Missing;
    if (saved.held != live.held) return PlaybackCheck::Item;
    if (saved.node != live.node || saved.switching != live.switching || saved.queued != live.queued)
        return PlaybackCheck::Node;
    if (saved.pathIndex != live.pathIndex || saved.pathSize != live.pathSize ||
        (saved.route && live.route && !(*saved.route == *live.route))) return PlaybackCheck::Route;
    const auto delta = applied - saved.sampled;
    if (live.start - saved.start != delta) return PlaybackCheck::Clock;
    if (!saved.clips || !live.clips || !saved.itemClips || !live.itemClips || !saved.route || !live.route)
        return PlaybackCheck::Missing;
    if (!alignedClips(*saved.clips, *live.clips, delta) ||
        !alignedClips(*saved.itemClips, *live.itemClips, delta)) return PlaybackCheck::Clips;
    return PlaybackCheck::Aligned;
}

// Read the entire route independently of weapon type, actor class and clip
// names. Discard a torn observation, including changes to the destination
// or event payload that leave the current node and cursor unchanged.
template<class Memory>
std::optional<AnimationRoute> sampleRoute(const Memory& memory, uintptr_t web,
    int16_t node, int64_t start, int64_t updated) {
    if (!web || web > UINTPTR_MAX - 0x800 || node < 0) return {};
    auto current = [&] {
        int16_t live = -1;
        int64_t since = 0, time = 0;
        return memory.get(web + 0x4cc, live) && live == node &&
            memory.get(web + 0x600, since) && since == start && memory.get(web + 0x7a0, time) && time == updated;
    };
    auto read = [&](AnimationRoute& r) {
        int count = 0;
        if (!current() || !memory.get(web + 0x500, r.destWeb) || !memory.get(web + 0x502, r.destState) ||
            !memory.get(web + 0x504, r.viaWeb) || !memory.get(web + 0x506, r.viaState) ||
            !memory.get(web + 0x50a, r.edgeNode) || !memory.get(web + 0x50c, r.edge) ||
            !memory.get(web + 0x5a8, r.index) || !memory.get(web + 0x5ec, count) || count < 0 || count > 32 ||
            !memory.get(web + 0x5f4, r.interruptPath) || !memory.get(web + 0x5f8, r.interruptBlend) ||
            !memory.get(web + 0x610, r.startFrame) || !memory.get(web + 0x658, r.blendEvents)) return false;
        r.nodes.resize(count);
        for (int i = 0; i < count; ++i) {
            if (!memory.get(web + 0x5ac + 2 * i, r.nodes[i])) return false;
        }
        for (uint8_t slot = 0; slot < 11; ++slot) {
            GraphEvent e;
            e.slot = slot;
            const auto at = web + 0x6bc + 16 * slot;
            if (!memory.get(at + 8, e.number)) return false;
            if (e.number == -1) continue;
            if (!memory.get(at, e.subWeb) || !memory.get(at + 2, e.state) ||
                !memory.get(at + 4, e.viaWeb) || !memory.get(at + 6, e.viaState) ||
                !memory.get(at + 12, e.priority)) return false;
            r.events.push_back(e);
        }
        return r.valid(node) && current();
    };
    AnimationRoute r, check;
    if (!read(r) || !read(check) || !(r == check)) return {};
    return r;
}
}
