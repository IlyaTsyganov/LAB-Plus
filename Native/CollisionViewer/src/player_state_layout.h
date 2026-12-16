#pragma once

#include "player_state.h"
#include "reflection_schema.h"
#include <cstring>
#include <type_traits>

// All offsets below are player-relative, or relative to a validated inline member.
// This adapter is gated to retail 1.1. No pointer from a saved state is followed.
namespace player11 {
constexpr uint32_t physics = 0x7d28, motion = physics + 0x3f28, health = 0x34ed0;
constexpr uint32_t groundPlane = motion + 0xa0, lastOnGround = physics + 0x4800;
constexpr uint32_t previousMotion = physics + 0x3fe0;
constexpr uint32_t equipment = 0x62a0, flame = 0x6628;
constexpr char timeType[] = "idTypesafeTime < long long , gameTimeUnique_t , 999960 >";
constexpr char healthType[] = "idHealthT < playerHealthComponent_t , PLAYER_HEALTH_MAX , PLAYER_HEALTH_COMPONENT_HEALTH >";
constexpr char componentType[] = "idHealthT < playerHealthComponent_t , PLAYER_HEALTH_MAX , PLAYER_HEALTH_COMPONENT_HEALTH >::component_t";
constexpr char gearType[] = "idPlayer::equipmentInfo_t";
constexpr char itemType[] = "idPlayer::equipmentInfo_t::itemData_t";

constexpr uint32_t dashboard = 0x163a8, dashMeter = dashboard + 0x190, gkUpgrades = dashboard + 0xeb58;
constexpr uint32_t dashDecl = 0x15810, judgement = dashboard + 0x510;
struct DashField { uint32_t offset; };

template<class State, class Visit>
bool visitAbilities(State& abilities, Visit visit) {
    if (abilities.dash) {
        auto& d = *abilities.dash;
        if (!visit(dashMeter + 8, d.current) || !visit(dashMeter + 12, d.previous) ||
            !visit(dashMeter + 0x38, d.lastRegen) || !visit(dashMeter + 0x40, d.delay) ||
            !visit(dashMeter + 0x70, d.lastUpdate) || !visit(dashMeter + 0x7a, d.refresh) ||
            !visit(dashMeter + 0x7b, d.gainDisabled) || !visit(dashMeter + 0x7c, d.paused) ||
            !visit(dashMeter + 0xe0, d.pause) ||
            !visit(dashMeter + 0xe8, d.remaining) || !visit(dashMeter + 0xf0, d.fromEmpty) ||
            !visit(DashField{0x120}, d.start) || !visit(DashField{0x130}, d.control) ||
            !visit(DashField{0x138}, d.regenStart) || !visit(DashField{0x140}, d.next) ||
            !visit(DashField{0x148}, d.lastDelay)) return false;
    }
    if (abilities.crucible) {
        auto& sword = *abilities.crucible;
        if (!visit(judgement + 8, sword.current) || !visit(judgement + 12, sword.previous)) return false;
    }
    if (abilities.punch) {
        auto& p = *abilities.punch;
        if (!visit(gkUpgrades + 0x128, p.charge) || !visit(gkUpgrades + 0x158, p.lastUsed)) return false;
    }
    return true;
}

inline bool layoutMatches(const GraphLookup& lookup) {
    auto field = [&](const char* owner, const char* key, const char* type, uint32_t offset, uint32_t size) {
        const auto& schema = lookup(owner);
        auto* member = enemyTelemetryField(schema, key);
        return schema.complete && member && member->offset == offset && member->size == size &&
            offset + size <= schema.size && member->type + member->ops == type;
    };
    constexpr auto body = "idHavokPhysics_Player";
    constexpr auto pose = "playerPState_t";
    constexpr auto playerRef = "idManagedClassPtr < idPlayer >";
    constexpr auto meter = "idPlayerMeter";
    constexpr auto regen = "idPlayerMeter::regeneration_t";
    constexpr auto dash = "idAbility_Dash";
    constexpr auto gk = "idGK_UpgradeHandler";
    return lookup("idAmmoItem").parent == "idInventoryItem" &&
        lookup("idDeclAmmo").parent == "idDeclInventory" &&
        field("idInventoryItem", "count", "int", 0x40, 4) &&
        field("idInventoryItem", "decl", "idDeclInventory*", 0x38, 8) &&
        field("idInventoryItem", "owner", "idManagedClassPtr < idEntity >", 0xa8, 32) &&
        field("idInventoryItem", "mapUseAllowed", "bool", 0x47, 1) &&
        field("idManagedClassPtr < idEntity >", "ptr", "idEntity*", 8, 8) &&
        field("idManagedClassPtr < idInventoryItem >", "ptr", "idInventoryItem*", 8, 8) &&
        field("idManagedClassPtr < idInventoryItem >", "spawnId", "idSpawnId", 0, 4) &&
        field("idAmmoItem", "extraCapacity", "int", 0x110, 4) &&
        field("idAmmoItem", "extraTempAmmo", "int", 0x114, 4) &&
        field("idDeclInventory", "maxCount", "int", 0x1bc, 4) &&
        field("idDeclAmmo", "isSharedAmmoPoolDecl", "bool", 0x3e0, 1) &&
        field("idPlayer", "dashboard", "idPlayerDashboard", dashboard, 62112) &&
        field("idPlayer", "dashItemDecl", "idDeclInventory*", dashDecl, 8) &&
        field("idPlayerDashboard", "owner", playerRef, 8, 32) &&
        field(playerRef, "ptr", "idPlayer*", 8, 8) &&
        field("idPlayerDashboard", "dashMeter", "idDashMeter", 0x190, 256) &&
        field("idPlayerDashboard", "GKUpgrades", gk, 0xeb58, 376) &&
        field("idPlayer", "weaponCrucible", "idDeclWeapon*", 0x3b2c0, 8) &&
        field("idPlayerDashboard", "judgementMeter", "idJudgementMeter", 0x510, 520) &&
        lookup("idJudgementMeter").parent == "idPowerStrikeMeter" &&
        lookup("idPowerStrikeMeter").parent == meter &&
        field("idPowerStrikeMeter", "active", "bool", 0x15c, 1) &&
        lookup("idDashMeter").parent == meter && lookup(dash).parent == "idInventoryItem" &&
        field(meter, "playerOwner", playerRef, 0x80, 32) &&
        field(meter, "enabled", "bool", 0x78, 1) &&
        field(meter, "currentValue", "float", 8, 4) &&
        field(meter, "previousValue", "float", 12, 4) &&
        field(meter, "maxValue", "float", 16, 4) &&
        field(meter, "pipMetering", "idPlayerMeter::pipMetering_t", 0x24, 4) &&
        field("idPlayerMeter::pipMetering_t", "maxNumPips", "int", 0, 4) &&
        field(meter, "regeneration", regen, 0x28, 40) &&
        field(regen, "lastRegenTime", timeType, 16, 8) &&
        field(regen, "delayRegenTime", timeType, 24, 8) &&
        field(meter, "lastUpdateTime", timeType, 0x70, 8) &&
        field(meter, "refreshRegenTime", "bool", 0x7a, 1) &&
        field(meter, "disableMeterGain", "bool", 0x7b, 1) &&
        field(meter, "regenPaused", "bool", 0x7c, 1) &&
        field("idDashMeter", "regenPauseTime", timeType, 0xe0, 8) &&
        field("idDashMeter", "remainingPauseTime", timeType, 0xe8, 8) &&
        field("idDashMeter", "wasEmptyWhenRechargeBegan", "bool", 0xf0, 1) &&
        field(dash, "active", "bool", 0x118, 1) &&
        field(dash, "startTime", timeType, 0x120, 8) &&
        field(dash, "regainControlTime", timeType, 0x130, 8) &&
        field(dash, "regenStartTime", timeType, 0x138, 8) &&
        field(dash, "minNextUseTime", timeType, 0x140, 8) &&
        field(dash, "lastRegenDelayTime", timeType, 0x148, 8) &&
        field(dash, "restartActiveDash", "bool", 0x1ad, 1) &&
        field(dash, "meleeQueued", "bool", 0x1c1, 1) &&
        field(dash, "dashDecl", "idDeclAbility_Dash*", 0x1f8, 8) &&
        field(gk, "blood_punch_base", "idUpgradeMod_GK*", 0xf8, 8) &&
        field(gk, "blood_punch_max_charges", "idUpgradeMod_GK*", 0x100, 8) &&
        field(gk, "bloodPunchChargePercent", "float", 0x128, 4) &&
        field(gk, "lastTimeBloodPunchUsed", timeType, 0x158, 8) &&
        field(gk, "fillBloodPunchOnNextEquip", "bool", 0x161, 1) &&
        field("idPlayer", "physicsObjHavok", body, physics, 18544) &&
        field("idPlayer", "respawnTime", timeType, 0x4bb0, 8) &&
        field("idPlayer", "respawnCount", "int", 0x15998, 4) &&
        field("idPlayer", "syncMaster", "idManagedClassPtr < idSyncEntity >", 0x70c0, 32) &&
        field("idManagedClassPtr < idSyncEntity >", "ptr", "idSyncEntity*", 8, 8) &&
        field("idPlayer", "hideHudForCinematic", "bool", 0x7796, 1) &&
        field("idPlayer", "playerHealth", "idPlayerHealth", health, 328) &&
        field("idPlayer", "equipmentInfo", gearType, equipment, 176) &&
        field("idPlayer", "flameBelchNextUseTime", timeType, flame, 8) &&
        field("idPlayer", "prevVelocity", "idVec3", 0x7ae4, 12) &&
        field(body, "current", pose, motion - physics, 184) &&
        field(body, "previous", pose, previousMotion - physics, 184) &&
        field(body, "currentShapeIndex", "int", 0x3cc0, 4) &&
        field(body, "viewAngles", "idAngles", 0x3f10, 12) &&
        field(body, "jumpCount", "int", 0x4180, 4) &&
        field(body, "hasJumpedCount", "int", 0x4184, 4) &&
        field(body, "hasDoubleJumpedCount", "int", 0x4188, 4) &&
        field(body, "extraJumpCount", "int", 0x4190, 4) &&
        field(body, "lastJumpTime", timeType, 0x4198, 8) &&
        field(body, "lastDoubleJumpTime", timeType, 0x41a0, 8) &&
        field(body, "lastGroundTime", timeType, 0x45e0, 8) &&
        field(body, "lastOnGroundPosition", "idVec3", lastOnGround - physics, 12) &&
        field(body, "doubleJumpNeedsRelease", "bool", 0x480c, 1) &&
        field(body, "dashActive", "bool", 0x480e, 1) &&
        field(pose, "worldOrigin", "idVec3", 12, 12) &&
        field(pose, "velocity", "idVec3", 24, 12) &&
        field(pose, "relativeGroundVelocity", "idVec3", 36, 12) &&
        field(pose, "acceleration", "idVec3", 60, 12) &&
        field(pose, "nonPushedVelocity", "idVec3", 48, 12) &&
        field(pose, "movementType", "pmtype_t", 0x90, 4) &&
        field(pose, "groundPlane", "bool", groundPlane - motion, 1) &&
        field(healthType, "components", "idHealthT < playerHealthComponent_t , PLAYER_HEALTH_MAX , PLAYER_HEALTH_COMPONENT_HEALTH >::component_t[2]", 16, 176) &&
        field(healthType, "ownerPlayer", "idPlayer*", 0xe0, 8) &&
        field(healthType, "isDead", "bool", 0xe8, 1) &&
        field(healthType, "isIncapacitated", "bool", 0xeb, 1) &&
        field(healthType, "isUsingExtraLife", "bool", 0xec, 1) &&
        lookup(componentType).size == 88 &&
        field(componentType, "type", "playerHealthComponent_t", 0, 4) &&
        field(componentType, "max", "float", 4, 4) &&
        field(componentType, "cur", "float", 12, 4) &&
        field(gearType, "queuedItem", "idDeclInventory*", 8, 8) &&
        field(gearType, "launcherRechargeTime", timeType, 24, 8) &&
        field(gearType, "equipmentItems", "idArray < idPlayer::equipmentInfo_t::itemData_t , 3 >", 40, 120) &&
        lookup(itemType).size == 40 &&
        field(itemType, "equipmentRechargeStartTime", timeType, 0, 8) &&
        field(itemType, "equipmentRechargeDuration", timeType, 8, 8) &&
        field(itemType, "equipmentRechargeTime", timeType, 16, 8) &&
        field(itemType, "equipmentReuseTime", timeType, 24, 8) &&
        field(itemType, "equipmentUsesAvailable", "int", 32, 4);
}

// Read and restore use the same whitelist. Engine placement handles transforms,
// body bounds and view deltas. Only acquired equipment has a recharge record.
template<class State, class Visit>
bool visitApproach(State& value, Visit visit) {
    return visit(motion + 24, value.velocity) && visit(motion + 48, value.nonPushed) &&
        visit(motion + 36, value.relativeVelocity) && visit(motion + 60, value.acceleration) &&
        visit(previousMotion + 24, value.previousVelocity) && visit(previousMotion + 36, value.previousRelative) &&
        visit(previousMotion + 48, value.previousNonPushed) && visit(0x7ae4, value.playerPrevious) &&
        visit(physics + 0x4180, value.jumps) && visit(physics + 0x4184, value.usedJump) &&
        visit(physics + 0x4188, value.usedDouble);
}

template<class State, class Visit>
bool visitScalars(State& value, Visit visit) {
    if (!visitApproach(value, visit) || !visit(physics + 0x4190, value.extra) ||
        !visit(physics + 0x4198, value.lastJump) || !visit(physics + 0x41a0, value.lastDouble) ||
        !visit(physics + 0x45e0, value.lastGround) || !visit(physics + 0x480c, value.needsRelease) ||
        !visit(health + 28, value.health) || !visit(health + 116, value.armor)) return false;
    if (value.support && (!visit(lastOnGround, value.support->lastOnGround) ||
        !visit(groundPlane, value.support->groundPlane))) return false;
    bool any = false;
    for (unsigned index = 0; index < value.equipment.size(); ++index) {
        auto& item = value.equipment[index];
        if (!item.owned) continue;
        any = true;
        const auto at = equipment + 40 + index * 40;
        if (!visit(at, item.start) || !visit(at + 8, item.duration) || !visit(at + 16, item.recharge) ||
            !visit(at + 24, item.reuse) || !visit(at + 32, item.charges)) return false;
    }
    return (!any || visit(equipment + 24, value.launcher)) && (!value.equipment[2].owned || visit(flame, value.flame));
}

// Observe one real simulation step after restore. A slot supplies only the
// ownership mask and bounds. Do not follow saved inventory or ability handles
// and do not report an old ammo count as a fresh reading.
template<class Read>
std::optional<std::string> nextStepSummary(const PlayerState& saved, int64_t tick, Read read) {
    if (tick <= saved.tick || tick > 365LL * 86400 * int64_t(gameTimerTicksPerSecond)) return {};
    auto current = saved.atTick(tick);
    current.ammo.clear();
    if (!visitScalars(current, read)) return {};
    if (current.abilities && !visitAbilities(*current.abilities, [&](auto field, auto& value) {
        if constexpr (std::is_same_v<decltype(field), DashField>) return true;
        else return read(field, value);
    })) return {};
    if (!current.valid()) return {};
    auto text = current.resourceSummary();
    if (current.abilities && current.abilities->dash) {
        text += current.abilities->dash->gainDisabled ? " gainLocked=1" : " gainLocked=0";
    }
    return text;
}

// Only the live capture can resolve an ammo index into a currently owned item.
struct AmmoCount { size_t index; };

template<class Visit>
bool visitRestorable(const PlayerState& state, Visit visit) {
    if (!visitScalars(state, visit) || (state.abilities && !visitAbilities(*state.abilities, visit))) return false;
    for (size_t i = 0; i < state.ammo.size(); ++i) {
        // The Crucible ammo entry is a 1/1 placeholder, not the charge meter.
        if (state.ammo[i].pool != "crucible" && !visit(AmmoCount{i}, state.ammo[i].count)) return false;
    }
    return true;
}

enum class WriteResult { Confirmed, Refused, RolledBack, Uncertain };

// setviewpos retains the source ground contact for one simulation step.
// When restoring an in-progress jump this would reset jumpCount immediately.
// Never synthesize a landing or reuse a ground entity from a slot.
template<class Matches, class Write>
WriteResult restoreScalars(const PlayerState& before, PlayerState target, Matches matches, Write write) {
    if (!before.valid() || !before.support || !target.valid() || !target.compatible(before) ||
        target.tick != before.tick || !target.atPose(before) || !visitRestorable(before, matches))
        return WriteResult::Refused;
    // The ground at the destination is resolved by physics. For an airborne
    // save, including a walk-off with no jump yet, discard stale contact.
    if (!target.support) target.support = before.support;
    if (!before.support->groundPlane || target.jumps > 0) target.support->groundPlane = 0;
    if (visitRestorable(target, write) && visitRestorable(target, matches)) return WriteResult::Confirmed;
    if (visitRestorable(before, write) && visitRestorable(before, matches)) return WriteResult::RolledBack;
    return WriteResult::Uncertain;
}
}
