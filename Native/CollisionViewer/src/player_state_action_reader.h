#pragma once

#include "player_state_selection.h"
#include "player_state_action_event.h"
#include <array>
#include <optional>
#include <sstream>

namespace player11 {
// Read-only, shared by all equipped items of the verified class. Neither
// the item clocks nor the input flags authorize a transition or a write.
inline bool actionLayoutMatches(const GraphLookup& lookup) {
    constexpr auto pair = "idArray < idTypesafeTime < long long , gameTimeUnique_t , 999960 > , 2 >";
    constexpr auto flags = "idHands::weaponFireFlags_t";
    constexpr auto states = "idArray < idWeapon::fireState_t , 2 >";
    return selectionLayoutMatches(lookup) &&
        hudField(lookup, "idInventoryItem", "decl", "idDeclInventory*", 0x38, 8) &&
        hudField(lookup, "idPlayer", "canShoot", "bool", 0x4bc0, 1) &&
        hudField(lookup, "idHands", "fireNeedsRelease", "bool[2]", 0x8890, 2) &&
        hudField(lookup, "idHands", "fireModeInhibited", "int[2]", 0x8894, 8) &&
        hudField(lookup, "idHands", "fireFlags", flags, 0x88b0, 12) &&
        hudField(lookup, flags, "allowedToFire", "bool", 1, 1) &&
        hudField(lookup, flags, "hasAttackInput", "bool", 2, 1) &&
        hudField(lookup, flags, "secondaryReady", "bool", 6, 1) &&
        hudField(lookup, flags, "secondaryTriggered", "bool", 7, 1) &&
        hudField(lookup, "idInventoryItem", "owner", "idManagedClassPtr < idEntity >", 0xa8, 32) &&
        hudField(lookup, "idManagedClassPtr < idEntity >", "ptr", "idEntity*", 8, 8) &&
        hudField(lookup, "idWeapon", "fireMode", "weaponFireMode_t", 0x19d0, 4) &&
        hudField(lookup, "idWeapon", "fireState", states, 0x1a08, 8) &&
        hudField(lookup, states, "ptr", "idWeapon::fireState_t[2]", 0, 8) &&
        hudField(lookup, pair, "ptr", "idTypesafeTime < long long , gameTimeUnique_t , 999960 >[2]", 0, 16) &&
        hudField(lookup, "idWeapon", "nextFireTime", pair, 0x1a30, 16) &&
        hudField(lookup, "idWeapon", "reloadEndTime", pair, 0x1a50, 16) &&
        hudField(lookup, "idWeapon", "canAttackTime", pair, 0x1a60, 16) &&
        hudField(lookup, "idWeapon", "chargeParms", "idWeapon::chargeParms_t", 0x3140, 352) &&
        hudField(lookup, "idWeapon::chargeParms_t", "dischargeTimeoutStartTime", timeType, 0x20, 8) &&
        hudField(lookup, "idWeapon::chargeParms_t", "canChargeTime", timeType, 0x28, 8) &&
        hudField(lookup, "idWeapon::chargeParms_t", "chargePercent", "float", 0x10, 4) &&
        hudField(lookup, "idWeapon::chargeParms_t", "chargeDuration", timeType, 0x70, 8) &&
        hudField(lookup, "idWeapon::chargeParms_t", "chargeSuspendTime", timeType, 0x58, 8) &&
        hudField(lookup, "idWeapon::chargeParms_t", "chargeStartTime", timeType, 0x48, 8) &&
        hudField(lookup, "idWeapon::chargeParms_t", "chargePercentForFireEvent", "float", 0xb0, 4) &&
        hudField(lookup, "idWeapon::chargeParms_t", "chargeValuesForFireEvent",
            "idList < float , TAG_IDLIST , false >", 0xb8, 24) &&
        hudField(lookup, "idList < float , TAG_IDLIST , false >", "list", "float*", 0, 8) &&
        hudField(lookup, "idList < float , TAG_IDLIST , false >", "num", "int", 8, 4) &&
        hudField(lookup, "idList < float , TAG_IDLIST , false >", "size", "int", 12, 4) &&
        hudField(lookup, "idWeapon::chargeParms_t", "chargeState", "idWeapon::chargeState_t", 4, 4);
}

constexpr uintptr_t fireDeadlineOffset = 0x1a30;
constexpr uintptr_t chargeDeadlineOffset = 0x3168;
constexpr uintptr_t cooldownStartOffset = 0x3160;
constexpr uintptr_t primaryOverride = 0x3310 + 8;
constexpr uintptr_t secondaryOverride = primaryOverride + 984;

struct ActionSample {
    uint32_t token = 0;
    uint8_t canShoot = 0, allowed = 0, attackInput = 0, secondaryReady = 0, triggered = 0;
    std::array<uint8_t, 2> release{};
    int mode = 0, charge = 0;
    int64_t started = -1, duration = 0, suspended = -1;
    float progress = 0;
    int eventValues = 0;
    float eventPercent = 0;
    std::array<int, 2> inhibited{}, state{};
    std::array<int64_t, 2> fireAt{}, attackAt{}, reloadEnd{};
    int64_t chargeAt = 0, cooldownStart = 0;

    std::string describe(int64_t tick) const {
        auto remaining = [tick](int64_t deadline) { return deadline > tick ? deadline - tick : 0; };
        std::ostringstream out;
        out << "owner=" << token << " mode=" << mode << " canShoot=" << int(canShoot)
            << " allowed=" << int(allowed) << " attackInput=" << int(attackInput)
            << " secondary=" << int(secondaryReady) << '/' << int(triggered)
            << " release=" << int(release[0]) << '/' << int(release[1])
            << " inhibited=" << inhibited[0] << '/' << inhibited[1]
            << " fireState=" << state[0] << '/' << state[1] << " chargeState=" << charge
            << " nextFire=" << remaining(fireAt[0]) << '/' << remaining(fireAt[1])
            << " canAttack=" << remaining(attackAt[0]) << '/' << remaining(attackAt[1])
            << " reloadEnd=" << remaining(reloadEnd[0]) << '/' << remaining(reloadEnd[1])
            << " canCharge=" << remaining(chargeAt)
            << " deadlines=" << fireAt[0] << '/' << fireAt[1] << '/' << chargeAt
            << " cooldownStart=" << cooldownStart << " chargeStart=" << started
            << " moduleProgress=" << progress << " moduleDuration=" << duration
            << " suspended=" << suspended
            << " eventPercent=" << eventPercent << " eventValues=" << eventValues;
        return out.str();
    }
};

// Retain values only. A later callback must reacquire the live allocation.
template<class Memory, class Bound>
std::optional<PriorActionEvent> actionParameters(const Memory& memory, uintptr_t item,
    const ActionSample& sample, Bound bound) {
    if (!item || item > UINTPTR_MAX - 0x4000 || !sample.token ||
        !(sample.eventPercent >= 0 && sample.eventPercent <= 1) ||
        sample.eventValues < 0 || sample.eventValues > int(ModuleAction::limit) || !bound()) return {};
    if (!sample.eventValues) return PriorActionEvent{sample.token, sample.eventPercent, {}};
    uintptr_t list = 0;
    int capacity = 0;
    if (!memory.get(item + 0x31f8, list) || !list || (list & 3) ||
        list > UINTPTR_MAX - sizeof(float) * sample.eventValues ||
        !memory.get(item + 0x3204, capacity) || capacity < sample.eventValues || capacity > 4096) return {};
    PriorActionEvent result{sample.token, sample.eventPercent, {}};
    result.values.resize(sample.eventValues);
    auto stable = [&] {
        auto same = [&](uintptr_t at, auto expected) {
            decltype(expected) value{};
            return memory.get(at, value) && value == expected;
        };
        return bound() && same(item + 0x3188, sample.started) && same(item + 0x31f0, sample.eventPercent) &&
            same(item + 0x31f8, list) && same(item + 0x3200, sample.eventValues) && same(item + 0x3204, capacity);
    };
    for (bool verify : {false, true}) {
        if (!stable()) return {};
        for (size_t i = 0; i < result.values.size(); ++i) {
            float value = 0;
            if (!memory.get(list + i * sizeof(float), value) || !std::isfinite(value) ||
                (verify && result.values[i] != value)) return {};
            result.values[i] = value;
        }
    }
    if (!stable()) return {};
    return result;
}

template<class Memory, class Bound>
std::optional<PriorActionEvent> priorActionEvent(const Memory& memory, uintptr_t item,
    const ActionSample& sample, Bound bound) {
    if (sample.started != -1 || !(sample.eventPercent > 0) || sample.eventValues <= 0) return {};
    return actionParameters(memory, item, sample, bound);
}

template<class Memory, class Bound>
std::optional<ActionSample> sampleAction(const Memory& memory, uintptr_t player, uintptr_t item,
    uint32_t held, Bound bound) {
    if (!player || player > UINTPTR_MAX - hands - 0x9000 || !item || item > UINTPTR_MAX - 0x4000 ||
        !held || !bound()) return {};
    ActionSample sample;
    sample.token = held;
    auto read = [&](bool verify) {
        auto field = [&](uintptr_t at, auto& x) {
            auto value = x;
            if (!memory.get(at, value) || (verify && value != x)) return false;
            x = value;
            return true;
        };
        auto flag = [&](uintptr_t at, uint8_t& value) { return field(at, value) && value <= 1; };
        const auto h = player + hands;
        uintptr_t owner = 0, visible = 0;
        uint32_t token = 0;
        return memory.get(h + 0x338, owner) && owner == player &&
            memory.get(player + rightItem, token) && token == held &&
            memory.get(player + rightItem + 8, visible) && visible == item &&
            memory.get(item + 0xb0, owner) && owner == player &&
            flag(player + 0x4bc0, sample.canShoot) &&
            field(h + 0x8890, sample.release) && sample.release[0] <= 1 && sample.release[1] <= 1 &&
            field(h + 0x8894, sample.inhibited) && flag(h + 0x88b1, sample.allowed) &&
            flag(h + 0x88b2, sample.attackInput) && flag(h + 0x88b6, sample.secondaryReady) &&
            flag(h + 0x88b7, sample.triggered) && field(item + 0x19d0, sample.mode) &&
            sample.mode >= 0 && sample.mode < 2 && field(item + 0x1a08, sample.state) &&
            field(item + fireDeadlineOffset, sample.fireAt) && field(item + 0x1a50, sample.reloadEnd) &&
            field(item + 0x1a60, sample.attackAt) && field(item + 0x3144, sample.charge) &&
            field(item + 0x3150, sample.progress) && field(item + 0x31b0, sample.duration) &&
            field(item + 0x3198, sample.suspended) && field(item + 0x3188, sample.started) && field(item + 0x31f0, sample.eventPercent) &&
            field(item + 0x3200, sample.eventValues) &&
            field(item + cooldownStartOffset, sample.cooldownStart) &&
            field(item + chargeDeadlineOffset, sample.chargeAt);
    };
    if (!read(false) || !read(true) || !bound()) return {};
    return sample;
}
}
