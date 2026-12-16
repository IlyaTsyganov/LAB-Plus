#pragma once

#include "player_state_idle_check.h"
#include "player_state_observation.h"
#include "player_state_actor_animation.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace player11 {
// A plan borrows addresses only within the current callback. Only the check
// may cross the frame boundary. No saved address is ever used for a seek.
struct IdleClock {
    uintptr_t address = 0;
    int64_t before = 0, after = 0;
};

struct IdlePlan {
    std::vector<IdleClock> clocks;
    IdleCheck check;
    // The node is followed by the primary model and, on hands, the item.
    size_t itemBegin = 0;
};

inline bool idleLayoutMatches(const GraphLookup& lookup) {
    constexpr auto graph = "idAnimator_AnimWeb";
    constexpr auto entity = "idAnimatedEntity";
    constexpr auto master = "idManagedClassPtr < idAnimatedEntity >";
    constexpr auto detail = "idAnimatedEntity::idAnimateEntityVolatile_t";
    constexpr auto tracked = "idList < idAnimEventHandler::trackedEvent_t , TAG_MD6_ANIMEVENTS , false >";
    constexpr auto triggered = "idList < idAnimEventHandler::triggeredEvent_t , TAG_MD6_ANIMEVENTS , false >";
    constexpr auto critical = "idStaticList < idAnimEventHandler::triggeredEvent_t * , 16 , false , TAG_IDLIST >";
    constexpr auto entries = "idList < idAnimEvents::animEventInfo_t , TAG_MD6_ANIMEVENTS , false >";
    constexpr auto events = "idList < idMD6AnimEvent , TAG_MD6_ANIMEVENTS , false >";
    constexpr auto models = "idList < idDeclAnimWeb::idModelAnimInfo , TAG_DECL_ANIMWEB , false >";
    auto count = [&](const char* type) { return hudField(lookup, type, "num", "int", 8, 4); };
    return actorAnimationLayoutMatches(lookup) &&
        hudField(lookup, graph, "nodeStartFrame", "int", 0x610, 4) &&
        hudField(lookup, graph, "destStateIndex", "idIndex < short , idAnimWeb::invalidStateIndex_t , - 1 >",
            0x502, 2) &&
        hudField(lookup, graph, "decl", "idDeclAnimWeb*", 0x358, 8) &&
        hudField(lookup, "idMD6Node", "parent", "idMD6Node*", 0, 8) &&
        hudField(lookup, "idAnimStack", "tree", "idMD6Node*", 0x688, 8) &&
        hudField(lookup, "idAnimStack", "pauseTime", timeType, 0x690, 8) &&
        hudField(lookup, "idAnimEventHandler", "trackedEvents", tracked, 0, 24) && count(tracked) &&
        hudField(lookup, "idAnimEventHandler", "triggeredEvents", triggered, 0x18, 24) && count(triggered) &&
        hudField(lookup, "idAnimEventHandler", "scopedEventList", triggered, 0x30, 24) &&
        hudField(lookup, "idAnimEventHandler", "criticalEventList", critical, 0x420, 152) &&
        lookup(critical).parent == "idList < idAnimEventHandler::triggeredEvent_t * , TAG_IDLIST , false >" &&
        count(lookup(critical).parent.c_str()) &&
        hudField(lookup, entity, "animationMaster", master, 0x18c0, 32) &&
        hudField(lookup, master, "spawnId", "idSpawnId", 0, 4) &&
        hudField(lookup, master, "serializedSpawnId", "idSpawnId", 4, 4) &&
        hudField(lookup, master, "ptr", "idAnimatedEntity*", 8, 8) &&
        hudField(lookup, entity, "animRateScale_Inv", "float", 0x19b4, 4) &&
        hudField(lookup, entity, "treeIsDirty", "bool", 0x19bb, 1) &&
        hudField(lookup, entity, "animatedEntityVolatile", detail, 0x1a10, 112) &&
        hudField(lookup, detail, "jointAnimator", "idJointAnimator*", 0x10, 8) &&
        hudField(lookup, "idHands", "renderModel", "idRenderModelSkinned*", 0x350, 8) &&
        hudField(lookup, "idRenderModelSkinned", "jointAnimator", "idJointAnimator*", 0x4c0, 8) &&
        hudField(lookup, "idJointAnimator", "decl", "idDeclMD6*", 0, 8) &&
        hudField(lookup, "idHandsItem", "itemDecl", "idDeclInventory*", 8, 8) &&
        hudField(lookup, "idInventoryItem", "decl", "idDeclInventory*", 0x38, 8) &&
        hudField(lookup, "idInventoryItem", "owner", "idManagedClassPtr < idEntity >", 0xa8, 32) &&
        hudField(lookup, "idManagedClassPtr < idEntity >", "ptr", "idEntity*", 8, 8) &&
        hudField(lookup, "idMD6Branch", "leftTimeOverride", timeType, 0x28, 8) &&
        hudField(lookup, "idMD6Branch", "rightTimeOverride", timeType, 0x30, 8) &&
        hudField(lookup, "idDeclInventory", "handsModelMD6", "idDeclMD6*", 0xa0, 8) &&
        hudField(lookup, "idDeclInventory", "MD6AnimOverride", "idDeclMD6*", 0xb0, 8) &&
        hudField(lookup, "idDeclAnimWeb", "models", models, 0xf0, 24) && count(models) &&
        hudField(lookup, models, "list", "idDeclAnimWeb::idModelAnimInfo*", 0, 8) &&
        lookup("idDeclAnimWeb::idModelAnimInfo").size == 16 &&
        hudField(lookup, "idDeclAnimWeb::idModelAnimInfo", "model", "idDeclMD6*", 8, 8) &&
        lookup("idMD6Anim").parent == "idResource" &&
        hudField(lookup, "idResource", "name", "idAtomicString", 8, 8) &&
        hudField(lookup, "idDeclMD6", "parentDecl", "idDeclMD6*", 0xb8, 8) &&
        hudField(lookup, "idDeclMD6", "animEvents", "idAnimEvents", 0x290, 80) &&
        hudField(lookup, "idAnimEvents", "list", entries, 8, 24) && count(entries) &&
        hudField(lookup, entries, "list", "idAnimEvents::animEventInfo_t*", 0, 8) &&
        lookup("idAnimEvents::animEventInfo_t").size == 32 &&
        hudField(lookup, "idAnimEvents::animEventInfo_t", "animRef",
            "idAtomicStringT < md6AnimAtomicString_t >", 0, 8) &&
        hudField(lookup, "idAnimEvents::animEventInfo_t", "events", events, 8, 24) && count(events);
}

namespace idle_detail {
// Compatibility depends on the clocks, active leaves and event declarations,
// not on a specific gun, enemy or resource name. Reader::model checks all
// live leaves (including silent ones) before a clock can be written.
inline bool loopClip(const HandClips& clips, int64_t tick) {
    if (!clips.valid(tick) || clips.interrupted || clips.blending || clips.leaves.size() != 1) return false;
    const auto& c = clips.leaves.front();
    const int expected = frame(tick - c.start, c.frames, c.fps);
    return c.wrap == 1 && c.weight >= .999f && c.rate == 1 && c.fraction == -1 &&
        c.scales[0] == 1 && c.scales[1] == 1 && c.scales[2] == 1 && expected >= 0 &&
        c.lastEventFrame == float(expected);
}

inline bool sameClip(const HandClip& a, const HandClip& b) {
    return a.name == b.name && a.path == b.path && a.fps == b.fps && a.frames == b.frames;
}

inline bool quiet(const AnimEventSample& events, int64_t tick, bool item = false) {
    return events.valid() && !events.cursor && events.ignoreEventTime == uint8_t(item) && events.built == tick;
}

inline bool eligible(const ActorAnimation& a, int64_t tick) {
    if (!a.valid(tick) || a.pending || a.updated != tick || !quiet(a.events, tick) ||
        (a.route && (!a.route->nodes.empty() || a.route->startFrame || a.route->destState != -1)) ||
        !loopClip(a.clips, tick) || a.clips.leaves.front().start != a.start) return false;
    const auto& sync = a.sync.front();
    return sync.data == -1 && !sync.group && !sync.flags;
}

inline bool eligible(const HandPhase& h) {
    return h.valid(h.sampled) && h.held && !h.switching && !h.queued && h.pathIndex == -1 && !h.pathSize &&
        h.updated == h.sampled && quiet(h.handsEvents, h.sampled) && quiet(h.itemEvents, h.sampled, true) &&
        h.handsEvents.processed == h.sampled && h.itemEvents.processed == h.sampled &&
        (!h.route || (!h.route->pending() && !h.route->startFrame && h.route->destState == -1)) &&
        h.clips && loopClip(*h.clips, h.sampled) &&
        (h.itemClips ? loopClip(*h.itemClips, h.sampled) : h.clips->leaves.front().start == h.start);
}

inline bool pointer(uintptr_t p) {
    return p && !(p & 7) && p <= UINTPTR_MAX - 0x10000;
}

template<class Memory, class Resolve>
struct Reader {
    const Memory& memory;
    Resolve& resolve;
    const char* stage = "graph";

    template<class T>
    bool same(uintptr_t at, T expected) const {
        T value{};
        return memory.get(at, value) && value == expected;
    }

    bool link(uintptr_t at, uintptr_t& to) const {
        return memory.get(at, to) && pointer(to);
    }

    bool quietStack(uintptr_t stack, int64_t tick, bool item) const {
        const auto handler = stack + 0x170;
        int64_t pause = 0;
        return memory.get(stack + 0x690, pause) && pause < 0 &&
            same(handler + 8, 0) && same(handler + 0x20, 0) && same(handler + 0x38, 0) &&
            same(handler + 0x428, 0) && same(handler + 0x4b8, 0) && same(handler + 0x4c0, tick) &&
            same(handler + 0x4c8, uint8_t(item));
    }

    // The engine looks up the interned animation name on the model AND its
    // parents (0x579A10). An empty event queue alone says nothing about a
    // marker between the old and new frames.
    bool eventless(uintptr_t decl, const std::vector<uintptr_t>& names) const {
        for (int depth = 0; decl && depth < 16; ++depth) {
            uintptr_t list = 0, parent = 0;
            int count = 0;
            if (!pointer(decl) || !memory.get(decl + 0xb8, parent) ||
                !memory.get(decl + 0x2a0, count) || count < 0 || count > 2048 ||
                (count && !link(decl + 0x298, list))) return false;
            for (int i = 0; i < count; ++i) {
                const auto entry = list + 32 * i;
                uintptr_t key = 0;
                if (!memory.get(entry, key) || !key) return false;
                if (std::find(names.begin(), names.end(), key) != names.end() && !same(entry + 0x10, 0))
                    return false;
            }
            if (!same(decl + 0xb8, parent) || !same(decl + 0x2a0, count) ||
                (count && !same(decl + 0x298, list))) return false;
            decl = parent;
        }
        return !decl && !names.empty();
    }

    bool belongs(uintptr_t node, uintptr_t root) const {
        for (int i = 0; i < 32; ++i) {
            if (node == root) return true;
            uintptr_t parent = 0;
            uint8_t kind = 0;
            if (!link(node, parent) || !memory.get(parent + 0xc, kind) ||
                (kind != 0 && kind != 3 && kind != 4) ||
                (!same(parent + 0x10, node) && !same(parent + 0x18, node))) return false;
            node = parent;
        }
        return false;
    }

    // Unlike the pose sample, the event builder visits zero-weight leaves.
    // A model can be bound on a later update than the web, or stay bound
    // across a node transition. Its evaluated leaves share its own start.
    bool model(IdlePlan& plan, uintptr_t model, uintptr_t stack, uintptr_t decl, bool item, int64_t start) {
        stage = item ? "item.tree" : "primary.tree";
        const auto& clip = item ? *plan.check.itemClip : plan.check.clip;
        uintptr_t root = 0, tree = 0;
        if (!link(model, root) || !memory.get(stack + 0x688, tree) ||
            (!tree ? !item : !belongs(root, tree)) || !same(model + 0x78, uint16_t{})) return false;
        bool active = false;
        std::vector<uintptr_t> names;
        std::vector<uintptr_t> visited;
        auto walk = [&](auto& visit, uintptr_t p, uint32_t path) -> bool {
            if (!pointer(p) || path > 65535 || visited.size() >= 128 ||
                std::find(visited.begin(), visited.end(), p) != visited.end()) return false;
            visited.push_back(p);
            uint8_t type = 0;
            if (!memory.get(p + 0xc, type)) return false;
            if (type == 0 || type == 3 || type == 4) {
                uintptr_t left = 0, right = 0;
                int64_t leftTime = 0, rightTime = 0;
                if (plan.check.held && (!memory.get(p + 0x28, leftTime) || leftTime >= 0 ||
                    !memory.get(p + 0x30, rightTime) || rightTime >= 0)) return false;
                return memory.get(p + 0x10, left) && memory.get(p + 0x18, right) && (left || right) &&
                    (!left || visit(visit, left, 2 * path)) && (!right || visit(visit, right, 2 * path + 1)) &&
                    same(p + 0x10, left) && same(p + 0x18, right);
            }
            uintptr_t anim = 0, key = 0, data = 0;
            uint8_t first = 0, wrap = 0;
            uint16_t frames = 0, fps = 0;
            float weight = 0;
            stage = item ? "item.leaf" : "primary.leaf";
            if (type != 2 || !link(p + 0x10, anim) || !memory.get(anim + 8, key) || !key ||
                !memory.get(key, first) || !first || !link(anim + 0x78, data) ||
                !memory.get(data + 0x10, frames) || !memory.get(data + 0x12, fps) ||
                !memory.get(p + 0x18, weight) || !(weight >= 0 && weight <= 1.001f) ||
                !memory.get(p + 0x1d, wrap) || wrap > 1 || (!wrap && weight != 0) ||
                !same(p + 0x44, -1) || !same(p + 0x58, uint16_t{})) return false;
            names.push_back(key);
            // A muted, unevaluated default has no frame to seek. Still check
            // the interned key against the model and all inherited markers.
            if (plan.check.held && weight == 0 && frames <= 1 && same(p + 0x48, -1.f)) {
                int64_t silent = 0;
                return memory.get(p + 0x28, silent) && silent >= 0 && silent <= plan.check.tick;
            }
            stage = item ? "item.clock" : "primary.clock";
            if (!same(p + 0x28, start) ||
                !same(p + 0x30, 1.f) || !same(p + 0x34, 1.f) || !same(p + 0x38, 1.f) ||
                !same(p + 0x3c, -1.f) || !same(p + 0x40, 1.f) ||
                !same(p + 0x50, int64_t(gameTimerTicksPerSecond))) return false;
            const auto expected = frame(plan.check.tick - start, frames, fps, wrap != 0);
            if (expected < 0 || !same(p + 0x48, float(expected))) return false;
            if (weight > .001f) {
                if (active || weight < .999f) return false;
                active = true;
                stage = item ? "item.identity" : "primary.identity";
                if (path != clip.path || resolve(anim) != clip.name || fps != clip.fps ||
                    frames != clip.frames || !same(p + 0x1e, clip.counter)) return false;
                if (!same(p + 0x10, anim) || !same(anim + 8, key) || !same(anim + 0x78, data) ||
                    !same(p + 0x18, weight)) return false;
            }
            for (const auto& clock : plan.clocks) if (clock.address == p + 0x28) return false;
            plan.clocks.push_back({p + 0x28, start, clip.start});
            return true;
        };
        if (!walk(walk, root, 1) || !active) return false;
        stage = item ? "item.events" : "primary.events";
        return eventless(decl, names) && same(model, root) &&
            same(stack + 0x688, tree) && same(model + 0x78, uint16_t{}) && quietStack(stack, plan.check.tick, item);
    }

    bool graph(IdlePlan& plan, uintptr_t web, uintptr_t stack, uintptr_t joint, uintptr_t item,
        int64_t start, int64_t itemStart = 0) {
        uintptr_t decl = 0, models = 0;
        int count = 0;
        if (!link(joint, decl) || !link(web + 0x3a0, models) ||
            !memory.get(web + 0x3a8, count) || count < 1 || count > 64 ||
            !same(web + 0x610, 0) || !same(web + 0x5a8, int16_t{-1}) || !same(web + 0x5ec, 0) ||
            !model(plan, models, stack, decl, false, start)) return false;
        if (item) {
            stage = "item.model";
            plan.itemBegin = plan.clocks.size();
            if (!plan.check.itemClip || !visitItemModel(web, count, item, [&](int i, uintptr_t itemDecl) {
                return model(plan, models + 128 * i, item + 0x80, itemDecl, true, itemStart);
            })) return false;
        }
        stage = "graph.changed";
        for (int i = 0; i < 11; ++i) if (!same(web + 0x6c4 + 16 * i, -1)) return false;
        for (const auto& c : plan.clocks) if (!same(c.address, c.before)) return false;
        return same(web + 0x4cc, plan.check.node) && same(web + 0x7a0, plan.check.tick) &&
            same(web + 0x3a0, models) && same(web + 0x3a8, count) && same(joint, decl);
    }

    // Like 0x55AF50, look up the item by MD6 declaration, never by the
    // transient model index. The event source is the original declaration.
    template<class Visit>
    bool visitItemModel(uintptr_t web, int count, uintptr_t item, Visit visit) const {
        uintptr_t webDecl = 0, info = 0, inventory = 0, decl = 0, overrideDecl = 0;
        if (!link(item + 8, inventory) || !link(inventory + 0xa0, decl) ||
            !memory.get(inventory + 0xb0, overrideDecl) || !link(web + 0x358, webDecl) ||
            !link(webDecl + 0xf0, info) || !same(webDecl + 0xf8, count)) return false;
        auto candidate = overrideDecl ? overrideDecl : decl;
        for (int depth = 0; depth < 16 && pointer(candidate); ++depth) {
            for (int i = 0; i < count; ++i) {
                uintptr_t match = 0;
                if (!memory.get(info + 16 * i + 8, match)) return false;
                if (candidate == match) {
                    return i && visit(i, decl) &&
                        same(item + 8, inventory) && same(inventory + 0xa0, decl) &&
                        same(inventory + 0xb0, overrideDecl) && same(web + 0x358, webDecl) &&
                        same(webDecl + 0xf0, info) && same(info + 16 * i + 8, candidate);
                }
            }
            if (!memory.get(candidate + 0xb8, candidate)) return false;
        }
        return false;
    }
};

template<class Memory, class Resolve>
std::optional<HandClips> sampleItemClips(const Memory& memory, uintptr_t player, const HandPhase& h, Resolve resolve) {
    if (!pointer(player) || player > UINTPTR_MAX - hands - 0x9200 || !h.held) return {};
    const auto hand = player + hands, web = hand + 0xfa8;
    Reader<Memory, Resolve> r{memory, resolve};
    int count = 0;
    if (!memory.get(web + 0x3a8, count) || count < 2 || count > 64) return {};
    auto current = [&] {
        return r.same(hand + 0x338, player) && r.same(web + 0x888, hand) && r.same(player + rightItem, h.held) &&
            r.same(web + 0x4cc, h.node) && r.same(web + 0x600, h.start) && r.same(web + 0x7a0, h.updated);
    };
    std::optional<HandClips> result;
    if (!r.visitItemModel(web, count, hand + 0x2988, [&](int i, uintptr_t) {
        result = sampleWebClips(memory, web, h.sampled, resolve, current, nullptr, unsigned(i));
        return result.has_value();
    })) return {};
    return result;
}

inline bool advanced(const IdleCheck& prior, const IdleCheck& now) {
    return now.tick > prior.tick && now.start == prior.start && now.node == prior.node &&
        now.held == prior.held && now.actor.sameIdentity(prior.actor) && now.local == prior.local &&
        now.itemLocal == prior.itemLocal && now.clip.counter == prior.clip.counter && sameClip(now.clip, prior.clip);
}

template<class Memory, class Resolve>
std::optional<IdlePlan> actor(const Memory& memory, uintptr_t base, uintptr_t entity,
    const WorldObject& id, int64_t start, int64_t tick, Resolve resolve) {
    if (start < 0 || start > tick) return {};
    const auto live = sampleActorAnimation(memory, base, entity, id, tick, resolve);
    if (!live || !eligible(*live, tick)) return {};
    Reader<Memory, Resolve> reader{memory, resolve};
    uintptr_t owner = 0, joint = 0;
    if (!reader.link(entity + 0x58a0, owner) || owner > UINTPTR_MAX - 0x12cf1 ||
        !reader.link(entity + 0x1a20, joint)) return {};
    const auto web = owner + 0x9870;
    auto bound = [&] {
        return reader.same(entity, base + aiEntityTable) && reader.same(entity + 0x58a0, owner) &&
            reader.same(owner + 0x12cf1, uint8_t{}) && reader.same(web, base + aiWebTable) &&
            reader.same(web + 0x888, entity) && reader.same(entity + 0xc20 + 0x168, id.id) &&
            reader.same(entity + 0x1a20, joint) && reader.same(entity + 0x19bb, uint8_t{}) &&
            reader.same(entity + 0x19b4, 1.f) && reader.same(entity + 0x18c0, UINT64_C(0x01fffffe01fffffe)) &&
            reader.same(entity + 0x18c8, uintptr_t{});
    };
    IdlePlan plan;
    plan.check = {id, 0, live->node, tick, start, live->clips.leaves.front(), live->events.local, 0};
    plan.check.clip.start = start;
    plan.clocks.push_back({web + 0x600, live->start, start});
    if (!bound() || !reader.graph(plan, web, entity + 0xc20, joint, 0, live->start) || !bound()) return {};
    return plan;
}

template<class Memory, class Resolve>
std::optional<IdlePlan> hand(const Memory& memory, uintptr_t player, const IdleCheck& wanted,
    int64_t tick, Resolve resolve, const char*& why) {
    why = "owner";
    if (!pointer(player) || player > UINTPTR_MAX - hands - 0x9200) return {};
    StateObservation<Memory> observed{memory, {}};
    Reader<StateObservation<Memory>, Resolve> reader{observed, resolve};
    const auto hand = player + hands, web = hand + 0xfa8, item = hand + 0x2988;
    uintptr_t render = 0, joint = 0, held = 0, inventory = 0;
    if (!reader.link(player + rightItem + 8, held) || !reader.same(held + 0xb0, player) ||
        !reader.link(held + 0x38, inventory) || !reader.same(item + 8, inventory) ||
        !reader.link(hand + 0x350, render) || !reader.link(render + 0x4c0, joint)) return {};
    why = "binding";
    auto live = sampleHandPhase(observed, player, tick);
    if (!live || live->held != wanted.held || live->node != wanted.node ||
        live->handsEvents.local != wanted.local || live->itemEvents.local != wanted.itemLocal ||
        !reader.same(web + 0x502, int16_t{-1}) ||
        !reader.same(hand + 0x8850, uintptr_t{}) || !reader.same(hand + 0x8860, uintptr_t{})) return {};
    why = "primary.loop";
    live->clips = sampleHandClips(observed, player, tick, resolve);
    if (!live->clips || !loopClip(*live->clips, tick)) return {};
    why = "item.loop";
    live->itemClips = sampleItemClips(observed, player, *live, resolve);
    if (!live->itemClips || !loopClip(*live->itemClips, tick)) return {};
    why = "handlers";
    if (!eligible(*live)) return {};
    const auto& primary = live->clips->leaves.front();
    const auto& secondary = live->itemClips->leaves.front();
    why = "identity";
    if (!sameClip(wanted.clip, primary)) return {};
    if (wanted.itemClip) {
        if (!sameClip(*wanted.itemClip, secondary)) return {};
    } else {
        // Older slots lack an item sample. Only the original common-clock
        // pairing can be inferred, and only for the corresponding resource.
        const auto slash = primary.name.rfind('/');
        if (slash == std::string::npos || primary.start != live->start || secondary.start != live->start ||
            wanted.clip.start != wanted.start) return {};
        const auto suffix = primary.name.substr(slash);
        if (secondary.name.size() <= suffix.size() ||
            secondary.name.compare(secondary.name.size() - suffix.size(), suffix.size(), suffix) != 0) return {};
    }
    IdlePlan plan;
    plan.check = wanted;
    plan.check.tick = tick;
    plan.check.clip.counter = primary.counter;
    if (!plan.check.itemClip) {
        plan.check.itemClip = secondary;
        plan.check.itemClip->start = wanted.start;
    }
    plan.check.itemClip->counter = secondary.counter;
    plan.clocks.push_back({web + 0x600, live->start, wanted.start});
    if (!reader.graph(plan, web, hand + 0x358, joint, item, primary.start, secondary.start)) {
        why = reader.stage;
        return {};
    }
    why = "changed";
    if (!observed.unchanged()) return {};
    why = "ready";
    return plan;
}
}

template<class Memory, class Resolve>
std::optional<IdlePlan> planActorIdle(const Memory& memory, uintptr_t base, uintptr_t entity,
    const WorldObject& id, int64_t savedTick, const ActorAnimation& saved, int64_t tick, Resolve resolve) {
    if (tick < savedTick || saved.index != id.index || !idle_detail::eligible(saved, savedTick)) return {};
    auto plan = idle_detail::actor(memory, base, entity, id, tick - (savedTick - saved.start), tick, resolve);
    if (!plan || plan->check.node != saved.node || plan->check.local != saved.events.local ||
        !idle_detail::sameClip(plan->check.clip, saved.clips.leaves.front())) return {};
    return plan;
}

template<class Memory, class Resolve>
std::optional<IdlePlan> planHandIdle(const Memory& memory, uintptr_t player, const HandPhase& saved,
    int64_t tick, Resolve resolve, int64_t applied = -1, const char** diagnostic = nullptr) {
    // When the engine binds a newly selected model one step later, use the
    // load tick as the anchor. The elapsed step belongs to the new timeline.
    if (applied == -1) applied = tick;
    if (diagnostic) *diagnostic = "source";
    if (applied < saved.sampled || tick < applied || !idle_detail::eligible(saved)) return {};
    const auto delta = applied - saved.sampled;
    IdleCheck wanted{{}, saved.held, saved.node, tick, saved.start + delta, saved.clips->leaves.front(),
        saved.handsEvents.local, saved.itemEvents.local};
    wanted.clip.start += delta;
    if (saved.itemClips) {
        wanted.itemClip = saved.itemClips->leaves.front();
        wanted.itemClip->start += delta;
    }
    const char* why = nullptr;
    auto plan = idle_detail::hand(memory, player, wanted, tick, resolve, why);
    if (diagnostic) *diagnostic = why;
    return plan;
}

template<class Memory, class Resolve>
bool actorIdleAdvanced(const Memory& memory, uintptr_t base, uintptr_t entity,
    const WorldObject& id, const IdleCheck& check, int64_t tick, Resolve resolve) {
    if (tick <= check.tick || !id.sameIdentity(check.actor)) return false;
    const auto now = idle_detail::actor(memory, base, entity, id, check.start, tick, resolve);
    return now && now->clocks.front().before == check.start && idle_detail::advanced(check, now->check);
}

template<class Memory, class Resolve>
bool handIdleAdvanced(const Memory& memory, uintptr_t player, const IdleCheck& check,
    int64_t tick, Resolve resolve) {
    if (tick <= check.tick || !check.held || !check.itemClip) return false;
    const char* why = nullptr;
    const auto now = idle_detail::hand(memory, player, check, tick, resolve, why);
    return now && idle_detail::advanced(check, now->check) &&
        now->check.itemClip->counter == check.itemClip->counter &&
        std::all_of(now->clocks.begin(), now->clocks.end(), [](const auto& c) { return c.before == c.after; });
}
}
