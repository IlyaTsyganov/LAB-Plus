#pragma once

#include "player_state_charge_seek.h"
#include "player_state_model_clocks.h"
#include <cstring>

namespace player11::tail_detail {
inline bool layout(const GraphLookup& lookup) {
    constexpr auto graph = "idAnimator_AnimWeb";
    constexpr auto model = "idAnimator_AnimWeb::idModelAnimState";
    constexpr auto blend = "idAnimWebBlendTree";
    constexpr auto node = "idDeclAnimWebNode";
    constexpr auto nodeIndex = "idIndex < short , idAnimWeb::invalidNodeIndex_t , - 1 >";
    return handSubwebLayoutMatches(lookup) && modelClockLayoutMatches(lookup) &&
        lookup(model).size == 128 && lookup("idAnimWebModelInfo").size == 64 &&
        lookup("idMD6AnimProps").size == 24 && lookup("idDeclAnimWeb::idEdgeCache").size == 4 &&
        hudField(lookup, graph, "prevNodeStartTime", timeType, 0x608, 8) &&
        hudField(lookup, graph, "declChangeId", "int", 0x660, 4) &&
        hudField(lookup, graph, "forcedEdge", "idAnimator_AnimWeb::forcedEdge_t", 0x770, 48) &&
        hudField(lookup, "idDeclAnimWeb", "changeId", "int", 0x194, 4) &&
        hudField(lookup, "idDeclAnimWeb", "edgeCache",
            "idList < idDeclAnimWeb::idEdgeCache , TAG_DECL_ANIMWEB , false >", 0x120, 24) &&
        hudField(lookup, "idDeclAnimWeb::idEdgeCache", "destNodeIndex", nodeIndex, 0, 2) &&
        hudField(lookup, node, "modelInfo", "idList < idAnimWebModelInfo , TAG_DECL_ANIMWEB , false >", 0x70, 24) &&
        hudField(lookup, node, "edges",
            "idList < idIndex < idAnimWeb::EdgeIndexType , idAnimWeb::invalidEdgeIndex_t > , TAG_DECL_ANIMWEB , false >",
            0x58, 24) &&
        hudField(lookup, model, "tree", "idMD6Node*", 0, 8) &&
        hudField(lookup, model, "recentNodeStart", "short", 0x76, 2) &&
        hudField(lookup, model, "blendTreeCache",
            "idStaticList < idAnimWebBlendTree * , 8 , false , TAG_IDLIST >", 0x18, 88) &&
        hudField(lookup, blend, "nodeIndex", nodeIndex, 8, 2) &&
        hudField(lookup, blend, "modelIndex", "short", 0xa, 2) &&
        hudField(lookup, blend, "web", "idAnimator_AnimWeb*", 0x10, 8) &&
        hudField(lookup, blend, "runtimeLeaves", "idList < idMD6Leaf * , TAG_ANIMWEB , false >", 0x30, 24) &&
        hudField(lookup, "idAnimWebRoute", "cost", "int", 0x44, 4);
}

inline bool quiet(const HandPhase& h) {
    return h.valid(h.sampled) && h.held && !h.queued && !h.switching && h.updated == h.sampled &&
        h.route && idle_detail::quiet(h.handsEvents, h.sampled) && idle_detail::quiet(h.itemEvents, h.sampled, true) &&
        h.handsEvents.processed == h.sampled && h.itemEvents.processed == h.sampled;
}

// Only the final automatic transition through a via state. The saved
// path and the live declaration must independently identify its exit.
inline bool candidate(const HandPhase& h) {
    if (!quiet(h) || !h.clips || h.clips->blending || h.clips->interrupted ||
        (h.itemClips && (h.itemClips->blending || h.itemClips->interrupted))) return false;
    const auto& r = *h.route;
    return h.previous >= 0 && h.previous != h.node && r.index > 0 &&
        size_t(r.index + 2) == r.nodes.size() && r.nodes[r.index] == h.node &&
        r.nodes[r.index - 1] == h.previous && r.nodes.back() != h.node && r.nodes.size() <= 8 &&
        r.edgeNode == h.node && r.edge >= 0 && r.edge != INT16_MAX &&
        r.viaWeb >= 0 && r.viaState >= 0 && r.destWeb == -1 && r.destState == -1 &&
        !r.startFrame && !r.blendEvents && h.start < h.sampled;
}

inline bool compatible(const HandPhase& saved, const HandPhase& live) {
    if (!candidate(saved) || !quiet(live) || live.sampled < saved.sampled ||
        saved.held != live.held || live.node != saved.route->nodes.back()) return false;
    const auto& to = *saved.route;
    const auto& from = *live.route;
    if (!from.nodes.empty() || from.index != -1 || from.edge != -1 || from.edgeNode != -1 ||
        from.destWeb != -1 || from.destState != -1 || from.startFrame || from.blendEvents ||
        from.interruptPath != to.interruptPath || from.interruptBlend != to.interruptBlend) return false;
    // Keep the live queue intact. Never dispatch or synthesize missing
    // notifications, including notifications of arrival at the destination.
    for (const auto& event : from.events) {
        if (std::find(to.events.begin(), to.events.end(), event) == to.events.end()) return false;
    }
    return true;
}

struct Binding {
    uintptr_t model = 0, root = 0;
};

struct Plan {
    GraphTail source;
    Binding handsModel, itemModel;
    WindupPlan route;
};

inline uint32_t pair(int16_t lo, int16_t hi) {
    return uint16_t(lo) | (uint32_t(uint16_t(hi)) << 16);
}

// Change related 16-bit fields as one aligned word. Preserve unused
// halves, e.g. padding after pathIndex, exactly as observed.
template<class Memory>
bool routeEdits(const Memory& memory, uintptr_t web, const HandPhase& saved, const GraphTail& source,
    const HandPhase& live, WindupPlan& plan) {
    if (!compatible(saved, live) || source.previousStart < 0 || source.previousStart > saved.start) return false;
    auto set = [&](uintptr_t offset, auto value) {
        decltype(value) prior{};
        if (!memory.get(web + offset, prior)) return false;
        plan.add(web + offset, prior, value);
        return true;
    };
    auto half = [&](uintptr_t offset, int16_t value) {
        uint32_t prior = 0;
        const auto address = web + (offset & ~uintptr_t{3});
        if (!memory.get(address, prior)) return false;
        const unsigned shift = unsigned(offset & 2) * 8;
        plan.add(address, prior, (prior & ~(0xffffu << shift)) | (uint32_t(uint16_t(value)) << shift));
        return true;
    };
    const auto& r = *saved.route;
    const auto delta = live.sampled - saved.sampled;
    if (!set(0x504, pair(r.viaWeb, r.viaState)) || !half(0x50a, r.edgeNode) ||
        !half(0x50c, r.edge) || !half(0x5a8, r.index)) return false;
    for (size_t j = 0; j < r.nodes.size(); j += 2) {
        const auto offset = 0x5ac + 2 * j;
        if (j + 1 == r.nodes.size()) {
            if (!half(offset, r.nodes[j])) return false;
        } else if (!set(offset, pair(r.nodes[j], r.nodes[j + 1]))) return false;
    }
    return set(0x5ec, int(r.nodes.size())) && set(0x5f0, source.cost) &&
        set(0x608, source.previousStart + delta) && set(0x600, saved.start + delta) &&
        set(0x4cc, pair(saved.node, saved.previous));
}

// Inspect the existing, owned cache before invoking the engine's model
// binding. A zero-frame placeholder is allowed only on the secondary
// model. It must still be a resolved leaf with no animation events.
template<class Memory, class Resolve>
std::optional<Plan> inspect(const Memory& raw, uintptr_t player, const HandPhase& saved,
    const HandPhase& live, const GraphTail* source, Resolve resolve, const char*& why) {
    why = "route";
    if (!candidate(saved) || (source && !compatible(saved, live))) return {};
    StateObservation<Memory> memory{raw, {}};
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{memory, resolve};
    auto& r = reader.r;
    const auto hand = player + hands, web = hand + 0xfa8, item = hand + 0x2988;
    Plan plan;
    auto& value = plan.source;
    const auto& route = *saved.route;
    uintptr_t decl = 0, nodes = 0, models = 0, node = 0, render = 0, joint = 0, handDecl = 0;
    int count = 0, size = 0;
    why = "owner";
    if (!r.same(player + rightItem, saved.held) || !r.same(hand + 0x338, player) || !r.same(web + 0x888, hand) ||
        !r.same(web + 0x380, 0) || !r.same(web + 0x770, UINT32_MAX) || !r.same(web + 0x868, 0) ||
        !r.link(web + 0x358, decl) || !memory.get(decl + 0x194, value.changeId) || value.changeId < 0 ||
        !r.same(web + 0x660, value.changeId) || !r.link(hand + 0x350, render) ||
        !r.link(render + 0x4c0, joint) || !r.link(joint, handDecl) ||
        !reader.list(web + 0x3a0, models, count, 64) || count < 2 ||
        !reader.list(decl + 0x78, nodes, size, 32768) || saved.node >= size || !r.link(nodes + saved.node * 8, node))
        return {};
    why = "web";
    if (!r.same(web + 0x4ce, live.previous) || !r.same(web + 0x4d0, int16_t{-1}) ||
        !r.same(web + 0x4cc, live.node) || !r.same(web + 0x600, live.start) ||
        !r.same(web + 0x7a0, live.sampled) || !(sampleRoute(memory, web, live.node, live.start, live.updated) == live.route) ||
        !r.same(node + 0x30, saved.node) || !r.same(node + 0x32, route.viaWeb) ||
        !r.same(node + 0x34, route.viaState)) return {};
    for (auto index : route.nodes) {
        if (index >= size || !sameHandSubweb(memory, web, live.node, index)) return {};
    }
    why = "edge";
    uintptr_t edges = 0, edgeCache = 0;
    int edgeCount = 0, cached = 0;
    int16_t edge = -1;
    if (!reader.list(node + 0x58, edges, edgeCount, 32768) || route.edge >= edgeCount ||
        !memory.get(edges + 2 * route.edge, edge) || edge < 0 ||
        !reader.list(decl + 0x120, edgeCache, cached, 32768) || edge >= cached ||
        !r.same(edgeCache + 4 * edge, route.nodes.back())) return {};
    why = "handlers";
    if (!r.quietStack(hand + 0x358, live.sampled, false) || !r.quietStack(item + 0x80, live.sampled, true))
        return {};
    uintptr_t info = 0;
    int infoCount = 0;
    why = "models";
    if (!reader.list(node + 0x70, info, infoCount, 64) || infoCount != 2) return {};
    value.models = 1469598103934665603ull;
    auto feed = [&](uint64_t word) { value.models = (value.models ^ word) * 1099511628211ull; };
    auto model = [&](int index, uintptr_t md6, Binding& binding) {
        const auto row = models + index * 128;
        uintptr_t def = 0;
        for (int j = 0; j < infoCount; ++j) {
            const auto part = info + 64 * j;
            int16_t modelIndex = -1;
            if (!memory.get(part, modelIndex)) return false;
            if (modelIndex != index) continue;
            if (def) return false;
            def = part;
        }
        why = "cache";
        uintptr_t list = 0, tree = 0, root = 0, active = 0;
        int n = 0;
        int16_t recent = -1;
        if (!def || !r.link(row, active) || !r.same(row + 0x78, uint16_t{}) ||
            !memory.get(row + 0x76, recent) || recent < 0 || recent >= 3 ||
            !r.link(row + 0x18, list) || !memory.get(row + 0x20, n) || n < 1 || n > 8) return false;
        for (int j = 0; j < n; ++j) {
            uintptr_t entry = 0;
            int16_t id = -1;
            if (!r.link(list + 8 * j, entry) || !memory.get(entry + 8, id)) return false;
            if (id != saved.node) continue;
            if (tree || !r.same(entry + 10, int16_t(index)) || !r.same(entry + 16, web)) return false;
            tree = entry;
        }
        if (!tree || !r.link(tree, root) || (source ? active == root : active != root)) return false;
        why = "tree";
        std::vector<HandClip> clips;
        std::vector<model_clock_detail::Leaf> leaves;
        if (!reader.walk(root, 1, clips, leaves) || !reader.seekable || leaves.empty()) return false;
        why = "properties";
        uintptr_t props = 0, pointers = 0;
        int properties = 0, runtime = 0;
        if (!reader.list(def + 0x18, props, properties, 256) || properties != int(leaves.size()) ||
            !reader.list(tree + 0x30, pointers, runtime, 256) || runtime != properties) return false;
        feed(index);
        feed(properties);
        std::vector<uintptr_t> names;
        for (int j = 0; j < properties; ++j) {
            const auto& clip = clips[j];
            const auto& leaf = leaves[j];
            const auto prop = props + 24 * j;
            if (!r.same(pointers + 8 * j, leaf.node) || !r.same(prop + 10, uint16_t{}) ||
                !r.same(prop + 12, int(clip.wrap)) || clip.wrap > 1 || clip.frames == 1 || clip.rate != 1 || clip.fraction != -1 ||
                clip.ticksPerSecond != int64_t(gameTimerTicksPerSecond) || !clip.fps || clip.fps > 1000 ||
                (!source && clip.start != saved.start) || (!index && (clip.wrap || clip.frames < 2))) return false;
            names.push_back(leaf.key);
            feed(clip.path);
            feed(clip.frames);
            feed(clip.fps);
            feed(clip.wrap);
            feed(clip.name.size());
            for (unsigned char c : clip.name) feed(c);
        }
        why = index ? "item.events" : "hands.events";
        if (!r.eventless(md6, names)) return false;
        binding = {row, root};
        return true;
    };
    if (!model(0, handDecl, plan.handsModel) ||
        !r.visitItemModel(web, count, item, [&](int i, uintptr_t md6) { return model(i, md6, plan.itemModel); }))
        return {};
    why = "clock";
    if (!source) {
        if (!memory.get(web + 0x608, value.previousStart) || value.previousStart < 0 ||
            value.previousStart > saved.start || !memory.get(web + 0x5f0, value.cost)) return {};
    } else {
        why = "signature";
        if (value.models != source->models || value.changeId != source->changeId ||
            !routeEdits(memory, web, saved, *source, live, plan.route)) return {};
    }
    why = "changed";
    if (!memory.unchanged()) return {};
    why = "ready";
    return plan;
}
}
