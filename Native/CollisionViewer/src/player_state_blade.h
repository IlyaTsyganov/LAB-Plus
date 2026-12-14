#pragma once

#include "player_state_clips.h"
#include "player_state_selection.h"

namespace player11 {
inline bool bladeLayoutMatches(const GraphLookup& lookup) {
    constexpr auto c = "idWeapon::chargeParms_t";
    constexpr auto mod = "idWeapon::weaponModOverrides_t";
    constexpr auto list = "idList < float , TAG_IDLIST , false >";
    return selectionLayoutMatches(lookup) && clipLayoutMatches(lookup) &&
        hudField(lookup, "idWeapon", "chargeParms", c, 0x3140, 352) &&
        hudField(lookup, mod, "chargeGameTime", timeType, 0xc0, 8) &&
        hudField(lookup, mod, "chargeGameTimeOnce", timeType, 0x178, 8) &&
        hudField(lookup, c, "chargeCount", "int", 0, 4) &&
        hudField(lookup, c, "chargeState", "idWeapon::chargeState_t", 4, 4) &&
        hudField(lookup, c, "prevChargeState", "idWeapon::chargeState_t", 8, 4) &&
        hudField(lookup, c, "chargePercent", "float", 0x10, 4) &&
        hudField(lookup, c, "dischargePercent", "float", 0x14, 4) &&
        hudField(lookup, c, "chargeStartTime", timeType, 0x48, 8) &&
        hudField(lookup, c, "chargeDuration", timeType, 0x70, 8) &&
        hudField(lookup, c, "lastChargeDuration", timeType, 0x78, 8) &&
        hudField(lookup, c, "lastChargePercent", "float", 0x80, 4) &&
        hudField(lookup, c, "chargePlayAnim", "bool", 0x88, 1) &&
        hudField(lookup, c, "playingChargeFX", "bool", 0x89, 1) &&
        hudField(lookup, c, "chargePercentForFireEvent", "float", 0xb0, 4) &&
        hudField(lookup, c, "chargeValuesForFireEvent", list, 0xb8, 24) &&
        hudField(lookup, list, "list", "float*", 0, 8) && hudField(lookup, list, "num", "int", 8, 4);
}

// Read the two clocks independently. The final frames of charge_into and
// the beginning of charge_idle can straddle the full-charge threshold.
template<class Memory, class Resolve, class Bound>
std::optional<BladeCharge> sampleBlade(const Memory& memory, uintptr_t player, uintptr_t weapon,
    const HandPhase& h, Resolve resolve, Bound equipped) {
    if (!player || player > UINTPTR_MAX - hands - 0x9000 || !weapon || weapon > UINTPTR_MAX - 0x4000 ||
        !h.held || h.queued || h.switching || h.updated != h.sampled || !h.valid(h.sampled)) return {};
    const auto hand = player + hands, web = hand + 0xfa8;
    const auto c = weapon + 0x3140, mod = weapon + 0x3310 + 984;
    auto same = [&](uintptr_t at, auto value) {
        decltype(value) actual{};
        return memory.get(at, actual) && actual == value;
    };
    uintptr_t definition = 0, module = 0, values = 0;
    int count = 0;
    auto bound = [&] {
        return equipped() && same(hand + 0x338, player) && same(web + 0x888, hand) &&
            same(player + rightItem, h.held) && same(player + rightItem + 8, weapon) &&
            same(web + 0x4cc, h.node) && same(web + 0x600, h.start) && same(web + 0x7a0, h.updated) &&
            same(weapon + 0x38, definition) && same(mod + 8, module);
    };
    if (!memory.get(weapon + 0x38, definition) || !definition || !memory.get(mod + 8, module) || !module ||
        !bound() || resolve(definition) != "weapon/player/gauss_rifle" ||
        resolve(module) != "weapon/player/gauss_rifle_destroyer" ||
        !memory.get(c + 0xb8, values) || !memory.get(c + 0xc0, count) ||
        count < 0 || count > int(BladeCharge::limit) ||
        (count && (!values || (values & 3) || values > UINTPTR_MAX - sizeof(float) * count))) return {};
    BladeCharge b;
    b.token = h.held;
    b.values.resize(count);
    auto sample = [&](bool verify) {
        auto field = [&](uintptr_t at, auto& v) { return verify ? same(at, v) : memory.get(at, v); };
        if (!bound() || !same(c + 0xb8, values) || !same(c + 0xc0, count)) return false;
        for (size_t i = 0; i < b.values.size(); ++i)
            if (!field(values + i * sizeof(float), b.values[i])) return false;
        return field(weapon + 0x19d0, b.mode) && field(c, b.count) && field(c + 4, b.state) &&
            field(c + 8, b.previous) && field(c + 0x10, b.percent) && field(c + 0x14, b.discharge) &&
            field(c + 0x48, b.start) && field(c + 0x70, b.duration) && field(c + 0x78, b.lastDuration) &&
            field(c + 0x80, b.last) && field(c + 0x88, b.playing) && field(c + 0x89, b.fx) &&
            field(c + 0xb0, b.trigger) && field(mod + 0xc0, b.nominal) && field(mod + 0x178, b.once);
    };
    if (!sample(false)) return {};
    b.model = sampleWebClips(memory, web, h.sampled, resolve, bound, nullptr, 3);
    if (!sample(true) || !b.valid(h.sampled)) return {};
    return b;
}
}
