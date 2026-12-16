#pragma once

#include "player_state_graph.h"
#include "player_state_observation.h"
#include "player_state_idle.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

namespace player11 {
// Addresses are borrowed for one guarded callback. A slot only owns ModelClocks.
struct ModelClockPlan {
    std::vector<IdleClock> clocks;
    bool partial = false;
};

inline bool modelClockLayoutMatches(const GraphLookup& lookup) {
    constexpr auto list = "idList < idAnimEventHandler::trackedEvent_t , TAG_MD6_ANIMEVENTS , false >";
    constexpr auto tracked = "idAnimEventHandler::trackedEvent_t";
    constexpr auto infos = "idList < idAnimEvents::animEventInfo_t , TAG_MD6_ANIMEVENTS , false >";
    constexpr auto events = "idList < idMD6AnimEvent , TAG_MD6_ANIMEVENTS , false >";
    constexpr auto event = "idMD6AnimEvent";
    constexpr auto id = "idHandle < unsigned int , invalidAnimEventId_t , INVALID_ANIMEVENT_ID >";
    return idleLayoutMatches(lookup) && graphRouteLayoutMatches(lookup) &&
        hudField(lookup, "idInventoryItem", "decl", "idDeclInventory*", 0x38, 8) &&
        hudField(lookup, "idInventoryItem", "owner", "idManagedClassPtr < idEntity >", 0xa8, 32) &&
        hudField(lookup, "idManagedClassPtr < idEntity >", "ptr", "idEntity*", 8, 8) &&
        hudField(lookup, "idMD6Branch", "leftTimeOverride", timeType, 0x28, 8) &&
        hudField(lookup, "idMD6Branch", "rightTimeOverride", timeType, 0x30, 8) &&
        hudField(lookup, list, "list", "idAnimEventHandler::trackedEvent_t*", 0, 8) &&
        hudField(lookup, list, "size", "int", 12, 4) && lookup(tracked).size == 48 &&
        hudField(lookup, tracked, "eventNum", "short", 0x10, 2) &&
        hudField(lookup, tracked, "initCounter", "unsigned char", 0x12, 1) &&
        hudField(lookup, tracked, "eventId", id, 0x14, 4) &&
        hudField(lookup, tracked, "anim", "idMD6Anim*", 0x18, 8) &&
        hudField(lookup, tracked, "eventFrame", "float", 0x20, 4) &&
        hudField(lookup, tracked, "loopCount", "short", 0x24, 2) &&
        hudField(lookup, tracked, "leaf", "idMD6Leaf*", 0x28, 8) &&
        hudField(lookup, infos, "size", "int", 12, 4) &&
        hudField(lookup, events, "size", "int", 12, 4) &&
        hudField(lookup, events, "list", "idMD6AnimEvent*", 0, 8) && lookup(event).size == 88 &&
        hudField(lookup, event, "flags", "animEventFlags_t", 0x28, 4) &&
        hudField(lookup, event, "frameNum", "float", 0x34, 4) &&
        hudField(lookup, event, "eventNum", "short", 0x38, 2) &&
        hudField(lookup, event, "duration", "short", 0x3a, 2) &&
        hudField(lookup, event, "criticalFrameOffset", "short", 0x3c, 2) &&
        hudField(lookup, event, "eventId", id, 0x40, 4) &&
        hudField(lookup, event, "disabled", "bool", 0x53, 1);
}

namespace model_clock_detail {
inline bool ready(const HandPhase& h, bool processedItem = false) {
    return h.valid(h.sampled) && h.held && !h.switching && !h.queued && h.updated == h.sampled &&
        h.route && h.clips && h.itemClips && !h.clips->blending && !h.clips->interrupted &&
        !h.itemClips->blending && !h.itemClips->interrupted &&
        idle_detail::quiet(h.handsEvents, h.sampled) &&
        (idle_detail::quiet(h.itemEvents, h.sampled, true) ||
            (processedItem && h.itemEvents.cursor == 1 && h.itemEvents.built == h.sampled &&
                h.itemEvents.ignoreEventTime == 1)) &&
        h.handsEvents.processed == h.sampled && h.itemEvents.processed == h.sampled;
}

inline bool compatible(const HandClip& a, const HandClip& b) {
    return idle_detail::sameClip(a, b) && a.weight == b.weight && a.wrap == b.wrap &&
        a.fraction == b.fraction && a.rate == b.rate && a.ticksPerSecond == b.ticksPerSecond &&
        a.scales[0] == b.scales[0] && a.scales[1] == b.scales[1] && a.scales[2] == b.scales[2];
}

inline bool matchesPose(const std::vector<HandClip>& all, const HandClips& pose) {
    size_t i = 0;
    for (const auto& c : all) {
        if (c.weight <= .001f) continue;
        if (i == pose.leaves.size()) return false;
        const auto& active = pose.leaves[i++];
        if (!compatible(c, active) || c.start != active.start || c.counter != active.counter ||
            c.lastEventFrame != active.lastEventFrame) return false;
    }
    return i == pose.leaves.size();
}

// Only shorten an otherwise verified forward seek. Stop at the last
// simulation tick BEFORE the next marker so the normal update owns it.
// The engine rounds elapsed time to float before computing the frame.
inline std::optional<int64_t> beforeMarker(const HandClip& clip, int64_t tick,
    int64_t advance, float marker) {
    if (advance <= 0 || !clip.valid(tick) || clip.wrap || clip.rate != 1 || clip.fraction != -1 ||
        clip.scales[0] != 1 || clip.scales[1] != 1 || clip.scales[2] != 1 ||
        !(marker > clip.lastEventFrame && marker < clip.frames)) return {};
    auto frame = [&](int64_t elapsed) {
        return idle_detail::frame(elapsed, clip.frames, clip.fps, false);
    };
    const auto age = tick - clip.start;
    if (advance > INT64_C(1000000000000) - age || frame(age) != clip.lastEventFrame ||
        frame(age + advance) < marker) return {};
    int64_t lo = 0, hi = advance;
    while (hi - lo > 1) {
        const auto mid = lo + (hi - lo) / 2;
        if (frame(age + mid) < marker) lo = mid;
        else hi = mid;
    }
    return lo;
}

struct SeekWindow {
    int64_t tick = 0, desired = 0, limit = 0;
};

struct Leaf {
    uintptr_t node = 0, animation = 0, key = 0;
};

template<class Memory, class Resolve>
struct Reader {
    const Memory& memory;
    Resolve& resolve;
    idle_detail::Reader<Memory, Resolve> r{memory, resolve};
    std::vector<uintptr_t> visited;
    bool seekable = true;
    const char* stage = "begin";
    SeekWindow* window = nullptr;

    bool walk(uintptr_t p, uint32_t path, std::vector<HandClip>& clips, std::vector<Leaf>& leaves) {
        uint8_t type = 0;
        if (!idle_detail::pointer(p) || path > 65535 || visited.size() >= 256 ||
            std::find(visited.begin(), visited.end(), p) != visited.end() || !memory.get(p + 12, type)) return false;
        visited.push_back(p);
        if (type == 0 || type == 3 || type == 4) {
            uintptr_t a = 0, b = 0;
            int64_t ta = 0, tb = 0;
            if (!memory.get(p + 0x28, ta) || ta >= 0 || !memory.get(p + 0x30, tb) || tb >= 0) seekable = false;
            if (!memory.get(p + 0x10, a) || !memory.get(p + 0x18, b) || !(a || b)) return false;
            if ((a && !r.same(a, p)) || (b && !r.same(b, p))) {
                stage = "missing.parent";
                return false;
            }
            return (!a || walk(a, path * 2, clips, leaves)) &&
                (!b || walk(b, path * 2 + 1, clips, leaves));
        }

        stage = "missing.leaf";
        if (type != 2 || clips.size() >= HandClips::limit) return false;
        float weight = 0;
        uintptr_t animation = 0;
        if (!memory.get(p + 0x18, weight) || !memory.get(p + 0x10, animation)) return false;
        if (weight == 0 && !animation) {
            // An empty blend input is not a playable clip. Preserve the
            // other leaves for inspection, but do not use a partial tree.
            seekable = false;
            return true;
        }
        stage = "missing.animation";
        auto& leaf = leaves.emplace_back();
        leaf.node = p;
        auto& c = clips.emplace_back();
        c.path = path;
        uintptr_t data = 0;
        uint8_t first = 0;
        if (!r.link(p + 0x10, leaf.animation) || !memory.get(leaf.animation + 8, leaf.key) || !leaf.key ||
            !memory.get(leaf.key, first) || !first || !r.link(leaf.animation + 0x78, data) ||
            !memory.get(data + 0x10, c.frames) || !memory.get(data + 0x12, c.fps) ||
            !memory.get(p + 0x18, c.weight) || !memory.get(p + 0x1d, c.wrap) || !memory.get(p + 0x1e, c.counter) ||
            !memory.get(p + 0x28, c.start) || !memory.get(p + 0x30, c.scales[0]) ||
            !memory.get(p + 0x34, c.scales[1]) || !memory.get(p + 0x38, c.scales[2]) ||
            !memory.get(p + 0x3c, c.fraction) || !memory.get(p + 0x40, c.rate) ||
            !memory.get(p + 0x48, c.lastEventFrame) || !memory.get(p + 0x50, c.ticksPerSecond)) return false;
        if (!r.same(p + 0x44, -1) || !r.same(p + 0x58, uint16_t{})) seekable = false;
        stage = "missing.clip-name";
        c.name = resolve(leaf.animation);
        return !c.name.empty();
    }

    bool list(uintptr_t at, uintptr_t& data, int& count, int limit) const {
        int capacity = 0;
        return memory.get(at, data) && memory.get(at + 8, count) && memory.get(at + 12, capacity) &&
            count >= 0 && count <= capacity && capacity <= limit && (!capacity || idle_detail::pointer(data));
    }

    struct Marker {
        size_t index = 0;
        float frame = 0;
        int16_t number = -1;
        uint32_t id = 0;
        bool seen = false;
    };

    // The builder also visits silent leaves and inherited declarations.
    // The item handler computes its own interval. Only its known point
    // sounds can be crossed. Never skip or undo an interrupt notification.
    bool markers(uintptr_t decl, const std::vector<Leaf>& leaves, const std::vector<HandClip>& clips,
        const std::vector<HandClip>& target, int64_t delay, bool item, std::vector<Marker>& out,
        bool allowMatchingSilent = false) const {
        for (int depth = 0; decl && depth < 16; ++depth) {
            uintptr_t entries = 0;
            int count = 0;
            if (!idle_detail::pointer(decl) || !list(decl + 0x298, entries, count, 2048)) return false;
            for (int i = 0; i < count; ++i) {
                const auto entry = entries + 32 * i;
                uintptr_t name = 0;
                if (!memory.get(entry, name) || !name) return false;
                for (size_t j = 0; j < leaves.size(); ++j) {
                    if (leaves[j].key != name) continue;
                    uintptr_t rows = 0;
                    int n = 0;
                    if (!list(entry + 8, rows, n, 512)) return false;
                    for (int k = 0; k < n; ++k) {
                        const auto row = rows + k * 88;
                        uint8_t disabled = 0;
                        if (!memory.get(row + 0x53, disabled) || disabled > 1) return false;
                        if (disabled) continue;
                        const auto& c = clips[j];
                        const auto& to = target[j];
                        Marker marker{j};
                        // An aligned synced channel evaluates all inputs, even
                        // those with exactly zero contribution. Never treat a
                        // fading leaf as silent or relax marker/record checks.
                        const bool silentPair = allowMatchingSilent && !item && !delay && !window &&
                            c.weight == 0 && to.weight == 0 && compatible(c, to);
                        if (out.size() >= 256 || c.wrap || (c.weight <= .001f && !silentPair) ||
                            !r.same(row + 0x28, 0) || !r.same(row + 0x3a, int16_t{}) ||
                            !r.same(row + 0x3c, int16_t{}) ||
                            !memory.get(row + 0x34, marker.frame) ||
                            !(marker.frame >= 0 && marker.frame < c.frames) ||
                            !memory.get(row + 0x38, marker.number) || marker.number < 0 ||
                            !memory.get(row + 0x40, marker.id) || marker.id == UINT32_MAX) return false;
                        const bool passed = c.lastEventFrame >= marker.frame;
                        if (!item || marker.number != 179) {
                            if (!passed && delay) return false;
                            if (passed != (to.lastEventFrame >= marker.frame)) {
                                if (passed || !window) return false;
                                const auto limit = beforeMarker(c, window->tick, window->desired, marker.frame);
                                if (!limit) return false;
                                window->limit = (std::min)(window->limit, *limit);
                            }
                        }
                        out.push_back(marker);
                    }
                }
            }
            if (!memory.get(decl + 0xb8, decl)) return false;
        }
        return !decl;
    }

    // A row belongs to this live init of this exact leaf. Only inspect the
    // engine's records. Even a matching record is never copied into a slot.
    bool handler(uintptr_t stack, const std::vector<Leaf>& leaves, const std::vector<HandClip>& clips,
        std::vector<Marker>& markers, bool silentInputs = false,
        int delivered = 0, int64_t sample = 0) const {
        const auto handler = stack + 0x170;
        uintptr_t tracked = 0;
        int count = 0;
        int64_t pause = 0;
        if (!memory.get(stack + 0x690, pause) || pause >= 0 || !list(handler, tracked, count, 256) ||
            delivered < 0 || delivered > count || (delivered && sample <= 0) ||
            !r.same(handler + 0x20, delivered) || !r.same(handler + 0x38, 0) ||
            !r.same(handler + 0x428, 0)) return false;
        int fired = 0;
        for (int i = 0; i < count; ++i) {
            const auto row = tracked + 48 * i;
            uintptr_t node = 0, anim = 0;
            uint32_t id = 0;
            float frame = 0;
            int16_t number = -1;
            uint8_t counter = 0;
            if (!memory.get(row + 0x28, node) || !memory.get(row + 0x18, anim) ||
                !memory.get(row + 0x14, id) || !memory.get(row + 0x20, frame) ||
                !memory.get(row + 0x10, number) || !memory.get(row + 0x12, counter) ||
                !r.same(row + 0x24, int16_t{})) return false;
            auto match = std::find_if(markers.begin(), markers.end(), [&](const Marker& m) {
                const auto& leaf = leaves[m.index];
                return leaf.node == node && leaf.animation == anim && m.id == id && m.number == number &&
                    m.frame == frame && clips[m.index].counter == counter;
            });
            if (match == markers.end() || match->seen) return false;
            if (sample) {
                int64_t triggered = 0;
                if (!memory.get(row + 8, triggered) || triggered < 0 || triggered > sample) return false;
                fired += triggered == sample;
            }
            match->seen = true;
        }
        if (fired != delivered) return false;
        for (const auto& m : markers) {
            // A synced channel advances cursors for all its leaves but only
            // dispatches events for weighted inputs. An existing row still
            // has to match this exact node, init counter and marker.
            if (silentInputs && !m.seen && clips[m.index].weight == 0) continue;
            if (m.seen != (clips[m.index].lastEventFrame >= m.frame)) return false;
        }
        return true;
    }

    bool model(uintptr_t model, uintptr_t stack, uintptr_t decl, bool item, const HandClips& pose,
        std::vector<HandClip>& clips, const std::vector<HandClip>* saved, int64_t delta, int64_t delay,
        ModelClockPlan& plan) {
        uintptr_t root = 0, tree = 0;
        std::vector<Leaf> leaves;
        stage = item ? "item.root" : "hands.root";
        if (!r.link(model, root) || !r.same(model + 0x78, pose.blending) ||
            !r.same(model + 0x79, pose.interrupted) || !memory.get(stack + 0x688, tree) ||
            (tree ? !r.belongs(root, tree) : !item)) return false;
        stage = item ? "item.walk" : "hands.walk";
        if (!walk(root, 1, clips, leaves)) return false;
        stage = item ? "item.pose" : "hands.pose";
        if (!matchesPose(clips, pose)) return false;
        const auto& target = saved ? *saved : clips;
        if (target.size() != clips.size()) return false;
        for (size_t i = 0; i < clips.size(); ++i) {
            if (!compatible(target[i], clips[i])) return false;
            if (saved) plan.clocks.push_back({leaves[i].node + 0x28, clips[i].start, target[i].start + delta});
        }
        std::vector<Marker> events;
        stage = item ? "item.clocks" : "hands.clocks";
        if (seekable) {
            stage = item ? "item.markers" : "hands.markers";
            seekable = markers(decl, leaves, clips, target, delay, item, events);
            if (seekable) {
                stage = item ? "item.handler" : "hands.handler";
                seekable = handler(stack, leaves, clips, events);
            }
        }
        return !saved || seekable;
    }
};

template<class Memory, class Resolve>
bool collect(const Memory& memory, uintptr_t player, const HandPhase& h, Resolve& resolve,
    ModelClocks& result, ModelClockPlan& plan, const ModelClocks* saved = nullptr,
    int64_t delta = 0, int64_t delay = 0, const char** diagnostic = nullptr, SeekWindow* window = nullptr) {
    auto explain = [&](const char* reason) {
        if (diagnostic) *diagnostic = reason;
    };
    explain("missing.pose");
    if (!idle_detail::pointer(player) || player > UINTPTR_MAX - hands - 0x9200 ||
        !h.valid(h.sampled) || !h.held || !h.clips || !h.itemClips) return false;
    const auto hand = player + hands, web = hand + 0xfa8, item = hand + 0x2988;
    StateObservation<Memory> observed{memory, {}};
    Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    reader.window = window;
    auto& r = reader.r;
    uintptr_t visible = 0, inventory = 0, render = 0, joint = 0, decl = 0, models = 0;
    int count = 0;
    explain("missing.owner");
    if (!r.same(hand + 0x338, player) || !r.same(web + 0x888, hand) ||
        !r.same(player + rightItem, h.held) || !r.link(player + rightItem + 8, visible) ||
        !r.same(visible + 0xb0, player) || !r.link(visible + 0x38, inventory)) return false;
    explain("missing.declaration");
    if (!r.same(item + 8, inventory)) return false;
    explain("missing.render");
    if (!r.same(web + 0x4ce, h.previous) || !r.same(web + 0x380, 0) ||
        !r.link(web + 0x3a0, models) || !observed.get(web + 0x3a8, count) || count < 2 || count > 64 ||
        !r.link(hand + 0x350, render) || !r.link(render + 0x4c0, joint) || !r.link(joint, decl)) return false;
    auto current = [&](uintptr_t stack, uintptr_t processed, const AnimEventSample& events) {
        const auto handler = stack + 0x170;
        return r.same(processed, events.processed) && r.same(stack + 0x699, events.local) &&
            r.same(handler + 0x4b8, events.cursor) && r.same(handler + 0x4c0, events.built) &&
            r.same(handler + 0x4c8, events.ignoreEventTime);
    };
    // Keep an otherwise consistent diagnostic sample even while the engine
    // owns a transition or event. Never use such a slot as a seek source.
    explain("missing.route");
    if (!r.same(web + 0x4cc, h.node) || !r.same(web + 0x600, h.start) || !r.same(web + 0x7a0, h.updated) ||
        !r.same(web + 0x5a8, h.pathIndex) || !r.same(web + 0x5ec, h.pathSize) ||
        (h.route && !(sampleRoute(observed, web, h.node, h.start, h.updated) == h.route))) return false;
    reader.seekable = ready(h) && r.same(hand + 0x8850, uintptr_t{}) && r.same(hand + 0x8860, uintptr_t{}) &&
        current(hand + 0x358, hand + 0xf98, h.handsEvents) && current(item + 0x80, item + 0xcc0, h.itemEvents);

    const char* reason = reader.seekable ? nullptr : "observe.transition";
    if (!reader.model(models, hand + 0x358, decl, false, *h.clips, result.hands,
            saved ? &saved->hands : nullptr, delta, delay, plan)) {
        explain(reader.stage);
        return false;
    }
    if (!reader.seekable && !reason) reason = reader.stage;
    reader.stage = "missing.item";
    if (!r.visitItemModel(web, count, item, [&](int i, uintptr_t itemDecl) {
        return reader.model(models + 128 * i, item + 0x80, itemDecl, true, *h.itemClips, result.item,
            saved ? &saved->item : nullptr, delta, delay, plan);
    })) {
        explain(reader.stage);
        return false;
    }
    explain("missing.fields");
    if (!result.valid(h.sampled)) return false;
    explain("missing.unstable");
    if (!observed.unchanged()) return false;
    result.seekable = reader.seekable;
    explain(result.seekable ? "ready" : reason ? reason : reader.stage);
    return !saved || result.seekable;
}
}

template<class Memory, class Resolve>
std::optional<ModelClocks> sampleModelClocks(const Memory& memory, uintptr_t player, const HandPhase& h,
    Resolve resolve, const char** diagnostic = nullptr) {
    ModelClockPlan plan;
    ModelClocks result;
    if (!model_clock_detail::collect(memory, player, h, resolve, result, plan, nullptr, 0, 0, diagnostic)) return {};
    return result;
}

template<class Memory, class Resolve>
std::optional<ModelClockPlan> planModelClocks(const Memory& memory, uintptr_t player, const HandPhase& saved,
    const ModelClocks& clocks, const HandPhase& live, int64_t anchor, Resolve resolve, bool approach = false) {
    using namespace model_clock_detail;
    if (!clocks.seekable || !ready(saved) || !ready(live) || saved.sampled > anchor || anchor > live.sampled ||
        saved.node != live.node || saved.held != live.held || !(*saved.route == *live.route) ||
        saved.handsEvents.local != live.handsEvents.local || saved.itemEvents.local != live.itemEvents.local ||
        !clocks.valid(saved.sampled) || !matchesPose(clocks.hands, *saved.clips) ||
        !matchesPose(clocks.item, *saved.itemClips)) return {};
    const auto delta = anchor - saved.sampled;
    ModelClockPlan plan;
    plan.clocks.push_back({player + hands + 0xfa8 + 0x600, live.start, saved.start + delta});
    ModelClocks current;
    const auto advance = live.start - (saved.start + delta);
    SeekWindow window{live.sampled, advance, advance};
    const bool forward = approach && advance > 0 && live.sampled == anchor;
    if (!collect(memory, player, live, resolve, current, plan, &clocks, delta, live.sampled - anchor,
        nullptr, forward ? &window : nullptr)) return {};
    if (window.limit < advance) {
        for (auto& clock : plan.clocks) {
            if (clock.before - clock.after != advance) return {};
            clock.after = clock.before - window.limit;
        }
        plan.partial = true;
    }
    return plan;
}
}
