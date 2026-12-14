#pragma once

#include "player_state_graph.h"
#include "player_state_actor_motion.h"

namespace player11 {
constexpr uint32_t aiWebTable = 0x26f8b60;
constexpr uint32_t aiWebGetter = 0xbc2fb0;

inline bool actorAnimationLayoutMatches(const GraphLookup& lookup) {
    constexpr auto list = "idList < idAnimator_Base * , TAG_MD6_BLENDSTACK , false >";
    return clipLayoutMatches(lookup) && lookup("idAI2").parent == "idActor" &&
        lookup("idActor").parent == "idAnimatedEntity" && lookup("idAnimWebAI").parent == "idAnimator_GameAnimWeb" &&
        hudField(lookup, "idAI2", "aiVolatile", "idAIVolatile*", 0x58a0, 8) &&
        hudField(lookup, "idAnimatedEntity", "animStack", "idAnimStack", 0xc20, 3136) &&
        hudField(lookup, "idAnimStack", "ownerSpawnId", "idSpawnId", 0x168, 4) &&
        hudField(lookup, "idAnimStack", "blendStack", list, 0x640, 24) &&
        hudField(lookup, list, "list", "idAnimator_Base**", 0, 8) &&
        hudField(lookup, list, "num", "int", 8, 4) &&
        hudField(lookup, "idAnimWebAI", "ai", "idAI2*", 0x888, 8) &&
        hudField(lookup, "idAnimator_AnimWeb", "eventHandler", "idAnimWebEventHandler", 0x6bc, 176) &&
        hudField(lookup, "idAnimWebEventHandler", "events", "idAnimWebEvent[11]", 0, 176) &&
        lookup("idAnimWebEvent").size == 16 &&
        hudField(lookup, "idAnimWebEvent", "eventNum", "int", 8, 4) &&
        hudField(lookup, "idMD6LeafPlay", "syncDataIndex", "int", 0x44, 4) &&
        hudField(lookup, "idMD6LeafPlay", "syncGroup", "unsigned char", 0x58, 1) &&
        hudField(lookup, "idMD6LeafPlay", "syncFlags", "unsigned char", 0x59, 1);
}

// The volatile AI graph must also be present exactly once in the actor's
// animation stack. Recheck both ownership paths after resource resolution.
template<class Memory, class Resolve>
std::optional<ActorAnimation> sampleActorAnimation(const Memory& memory, uintptr_t base, uintptr_t entity,
    const WorldObject& id, int64_t tick, Resolve resolve, bool withRoute = false) {
    if (!base || base > UINTPTR_MAX - aiWebTable || !entity || entity > UINTPTR_MAX - 0x6000 ||
        id.type != aiEntityTable || !id.id || tick < 0) return {};
    const auto stack = entity + 0xc20;
    const auto handler = stack + 0x170;
    uintptr_t owner = 0, list = 0;
    int count = 0;
    if (!memory.get(entity + 0x58a0, owner) || !owner || (owner & 7) || owner > UINTPTR_MAX - 0x12cf1 ||
        !memory.get(stack + 0x640, list) || !list || (list & 7) || list > UINTPTR_MAX - 512 ||
        !memory.get(stack + 0x648, count) || count < 1 || count > 64) return {};
    const auto web = owner + 0x9870;
    std::array<uintptr_t, 64> entries{};
    std::array<int, 11> pending{};
    ActorAnimation a;
    a.index = id.index;
    auto read = [&](bool verify) {
        auto check = [&](uintptr_t at, auto value) {
            decltype(value) actual{};
            return memory.get(at, actual) && actual == value;
        };
        auto field = [&](uintptr_t at, auto& value) {
            return verify ? check(at, value) : memory.get(at, value);
        };
        if (!check(entity, base + aiEntityTable) || !check(entity + 0x58a0, owner) ||
            !check(owner + 0x12cf1, uint8_t{}) || !check(web, base + aiWebTable) ||
            !check(web + 0x888, entity) || !check(stack + 0x168, id.id) ||
            !check(stack + 0x640, list) || !check(stack + 0x648, count)) return false;
        int matches = 0;
        for (int i = 0; i < count; ++i) {
            if (!field(list + 8 * i, entries[i])) return false;
            if (entries[i] == web) ++matches;
        }
        if (matches != 1) return false;
        for (size_t i = 0; i < pending.size(); ++i) {
            if (!field(web + 0x6bc + 8 + 16 * i, pending[i]) || pending[i] < -1) return false;
            if (pending[i] != -1) a.pending |= uint16_t(1u << i);
        }
        // Only hands expose a separate lastProcessAnimEventTime. The AI
        // sample carries the event handler's build clock and fetch cursor.
        return field(web + 0x4cc, a.node) && field(web + 0x4ce, a.previous) &&
            field(web + 0x600, a.start) && field(web + 0x7a0, a.updated) &&
            field(stack + 0x699, a.events.local) && field(handler + 0x4b8, a.events.cursor) &&
            field(handler + 0x4c0, a.events.built) && field(handler + 0x4c8, a.events.ignoreEventTime);
    };
    bool verify = false;
    auto clips = sampleWebClips(memory, web, tick, resolve, [&] {
        if (!read(verify)) return false;
        verify = true;
        return true;
    }, &a.sync);
    if (!clips) return {};
    a.clips = std::move(*clips);
    if (withRoute) {
        a.route = sampleRoute(memory, web, a.node, a.start, a.updated);
        if (!read(true)) return {};
    }
    if (!a.valid(tick)) return {};
    return a;
}
}
