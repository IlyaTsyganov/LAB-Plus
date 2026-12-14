#pragma once

#include "player_state_phase.h"
#include "player_state_hud.h"
#include <cstdint>
#include <optional>

// Read-only observations at the slot boundary. These are comparison points,
// not a serialized animation graph. Never feed an event cursor back to the game.
namespace player11 {
inline bool handPhaseLayoutMatches(const GraphLookup& lookup) {
    auto field = [&](const char* type, const char* name, const char* expected, int offset, int size) {
        return hudField(lookup, type, name, expected, offset, size);
    };
    constexpr auto graph = "idAnimator_AnimWeb";
    constexpr auto index = "idIndex < short , idAnimWeb::invalidNodeIndex_t , - 1 >";
    constexpr auto managed = "idManagedClassPtr < idInventoryItem >";
    return field("idPlayer", "hands", "idHands", hands, 37216) &&
        field("idHands", "owner", "idPlayer*", 0x338, 8) &&
        field("idHands", "rightItem", "idHandsItem", 0x2988, 3448) &&
        field("idHandsItem", "item", managed, 0x30, 32) &&
        field(managed, "spawnId", "idSpawnId", 0, 4) &&
        field(managed, "ptr", "idInventoryItem*", 8, 8) &&
        field("idHands", "nextWeaponRight", "idWeapon*", 0x8850, 8) &&
        field("idHands", "queuedNextWeaponRight", "idWeapon*", 0x8860, 8) &&
        field("idHands", "webAnimator", "idAnimWebHands", 0xfa8, 2464) &&
        field("idAnimWebHands", "hands", "idHands*", 0x888, 8) &&
        lookup("idAnimWebHands").parent == "idAnimator_GameAnimWeb" &&
        lookup("idAnimator_GameAnimWeb").parent == graph &&
        field(graph, "curNodeIndex", index, 0x4cc, 2) &&
        field(graph, "prevNodeIndex", index, 0x4ce, 2) &&
        field(graph, "pathIndex", "short", 0x5a8, 2) &&
        field(graph, "curPath", "idAnimWebRoute", 0x5ac, 72) &&
        field("idAnimWebRoute", "num", "int", 0x40, 4) &&
        field(graph, "nodeStartTime", timeType, 0x600, 8) &&
        field(graph, "lastUpdateTime", timeType, 0x7a0, 8) &&
        field("idHands", "animStack", "idAnimStack", 0x358, 3136) &&
        field("idHandsItem", "animStack", "idAnimStack", 0x80, 3136) &&
        field("idHands", "lastProcessAnimEventTime", timeType, 0xf98, 8) &&
        field("idHandsItem", "lastProcessAnimEventTime", timeType, 0xcc0, 8) &&
        field("idAnimStack", "useClientLocalTime", "bool", 0x699, 1) &&
        field("idAnimStack", "animEventHandler", "idAnimEventHandler", 0x170, 1232) &&
        field("idAnimEventHandler", "nextEventToFetch", "int", 0x4b8, 4) &&
        field("idAnimEventHandler", "lastBuildTime", timeType, 0x4c0, 8) &&
        field("idAnimEventHandler", "dontUseActualLastEventTime", "bool", 0x4c8, 1);
}

template<class Memory>
std::optional<HandPhase> sampleHandPhase(const Memory& memory, uintptr_t player, int64_t tick) {
    const auto hand = player + hands;
    const auto item = hand + 0x2988;
    const auto web = hand + 0xfa8;
    auto same = [&](uintptr_t address, auto expected) {
        decltype(expected) actual{};
        return memory.get(address, actual) && actual == expected;
    };
    auto events = [&](uintptr_t stack, uintptr_t processed, AnimEventSample& sample) {
        const auto handler = stack + 0x170;
        return memory.get(stack + 0x699, sample.local) && sample.local <= 1 &&
            memory.get(processed, sample.processed) && memory.get(handler + 0x4b8, sample.cursor) &&
            memory.get(handler + 0x4c0, sample.built) && memory.get(handler + 0x4c8, sample.ignoreEventTime) &&
            sample.ignoreEventTime <= 1;
    };
    auto unchanged = [&](uintptr_t stack, uintptr_t processed, const AnimEventSample& sample) {
        const auto handler = stack + 0x170;
        return same(handler + 0x4b8, sample.cursor) && same(handler + 0x4c0, sample.built) &&
            same(processed, sample.processed);
    };
    HandPhase s;
    s.sampled = tick;
    uintptr_t visible = 0, next = 0, queued = 0;
    if (!player || !same(hand + 0x338, player) || !same(web + 0x888, hand) ||
        !memory.get(web + 0x7a0, s.updated) || !memory.get(web + 0x4cc, s.node) ||
        !memory.get(web + 0x4ce, s.previous) || !memory.get(web + 0x600, s.start) ||
        !memory.get(web + 0x5a8, s.pathIndex) || !memory.get(web + 0x5ec, s.pathSize) ||
        !memory.get(player + rightItem, s.held) || !memory.get(player + rightItem + 8, visible) || !visible ||
        !memory.get(hand + 0x8850, next) || !memory.get(hand + 0x8860, queued) ||
        !events(hand + 0x358, hand + 0xf98, s.handsEvents) || !events(item + 0x80, item + 0xcc0, s.itemEvents) ||
        !s.valid(tick) || !unchanged(hand + 0x358, hand + 0xf98, s.handsEvents) ||
        !unchanged(item + 0x80, item + 0xcc0, s.itemEvents) ||
        !same(web + 0x5a8, s.pathIndex) || !same(web + 0x5ec, s.pathSize) ||
        !same(player + rightItem, s.held) || !same(player + rightItem + 8, visible) ||
        !same(hand + 0x8850, next) || !same(hand + 0x8860, queued) || !same(web + 0x4cc, s.node) ||
        !same(web + 0x600, s.start) || !same(web + 0x7a0, s.updated)) return {};
    s.switching = next && next != visible;
    s.queued = queued != 0;
    return s;
}
}
