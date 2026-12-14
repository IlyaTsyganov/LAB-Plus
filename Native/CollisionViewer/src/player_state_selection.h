#pragma once

#include "player_state_animation.h"

// Only the two spawn IDs enter PlayerState. The engine owns its managed
// references, quick slots, HUD notifications and pending equip operation.
namespace player11 {
inline bool selectionLayoutMatches(const GraphLookup& lookup) {
    auto field = [&](const char* type, const char* name, const char* expected, int offset, int size) {
        return hudField(lookup, type, name, expected, offset, size);
    };
    return handPhaseLayoutMatches(lookup) &&
        field("idPlayer", "pendingEquipWeapon", "idManagedClassPtr < idWeapon >", 0x6468, 32) &&
        field("idManagedClassPtr < idWeapon >", "ptr", "idWeapon*", 8, 8) &&
        field("idPlayer", "pendingQuickWeaponSlot", "int", 0x6488, 4) &&
        field("idPlayer", "changeWeaponInstantly", "int", 0x648c, 4) &&
        field("idPlayer", "nextWeaponChangeTime", timeType, 0x64d8, 8) &&
        field("idPlayer", "nextWeaponCanChangeTime", timeType, 0x64e0, 8) &&
        field("idInventoryItem", "quickSlot", "int", 0x48, 4) &&
        field("idWeapon", "fireMode", "weaponFireMode_t", 0x19d0, 4) &&
        field("idWeapon", "superchargeParms", "idWeapon::superchargeParms_t[2]", 0x120, 112) &&
        field("idWeapon::superchargeParms_t", "weaponDecl", "idDeclWeapon*", 0, 8) &&
        field("idWeapon", "weaponModOverrides", "idWeapon::weaponModOverrides_t[2]", 0x3310, 1968) &&
        field("idWeapon::weaponModOverrides_t", "weaponDecl", "idDeclWeapon*", 8, 8) &&
        field("idDeclWeapon", "canBeSlotted", "bool", 0xb41, 1) &&
        field("idDeclWeapon", "selectable", "bool", 0xb42, 1) &&
        field("idDeclWeapon", "quickSwapRemember", "bool", 0xb44, 1);
}

struct LocalWeapon {
    uint32_t token = 0;
    uintptr_t address = 0;
    int slot = -1;
    bool regular = false;
};

// A selection request is safe only for unambiguous owned items, in ordinary
// primary mode. Scripted actions, equipment, mods in use and queued transitions
// are left to the game. They must not prevent a movement restore.
struct WeaponRoster {
    std::vector<LocalWeapon> items;
    WeaponSelection selected;

    bool add(LocalWeapon weapon) {
        if (!weapon.token || !weapon.address || weapon.slot < -1 || weapon.slot > 1) return false;
        for (const auto& other : items) {
            if (other.token == weapon.token || other.address == weapon.address ||
                (weapon.slot >= 0 && weapon.slot == other.slot)) return false;
        }
        items.push_back(weapon);
        if (weapon.slot == 0) selected.primary = weapon.token;
        if (weapon.slot == 1) selected.previous = weapon.token;
        return true;
    }

    uintptr_t resolve(uint32_t token) const {
        for (const auto& item : items) {
            if (item.token == token && item.regular) return item.address;
        }
        return 0;
    }

    bool matches(const HandPhase& phase) const {
        return selected.valid() && !phase.queued &&
            (phase.held == selected.primary || (phase.switching && phase.held && phase.held == selected.previous));
    }
};

inline bool raisingPrimary(const HandPhase& phase) {
    if (phase.pathSize != 4 || phase.pathIndex != 2 || phase.switching || phase.queued || !phase.clips ||
        phase.clips->interrupted || phase.clips->blending || phase.clips->leaves.size() != 1) return false;
    const auto& clip = phase.clips->leaves.front();
    constexpr char suffix[] = "/bringup.md6anim";
    constexpr size_t length = sizeof(suffix) - 1;
    return !clip.wrap && clip.weight >= .999f && clip.name.size() > length &&
        clip.name.compare(clip.name.size() - length, length, suffix) == 0;
}

template<class Memory>
bool selectionReady(const Memory& memory, uintptr_t player, int64_t tick,
    const WeaponRoster& roster, const HandPhase& phase, bool toIdle = false) {
    auto same = [&](uintptr_t address, auto expected) {
        decltype(expected) actual{};
        return memory.get(address, actual) && actual == expected;
    };
    int64_t ready = 0;
    const auto visible = roster.resolve(roster.selected.primary);
    return player && visible && roster.matches(phase) && phase.held == roster.selected.primary &&
        !phase.switching && ((phase.pathSize == 0 && phase.pathIndex == -1) ||
            (toIdle && raisingPrimary(phase))) && phase.sampled == tick &&
        phase.updated == tick && same(player + rightItem, phase.held) &&
        same(player + rightItem + 8, visible) && same(player + hands + 0x8850, uintptr_t{}) &&
        same(player + hands + 0x8860, uintptr_t{}) && same(player + 0x6470, uintptr_t{}) &&
        same(player + 0x6488, -1) && same(player + 0x648c, 0) && same(player + 0x64d8, int64_t{-1}) &&
        memory.get(player + 0x64e0, ready) && ready >= -1 && ready <= tick;
}

// Pose eligibility and equipment identity are independent. This predicate
// only determines whether an idle clip can be rebound after selection.
inline bool savedIdle(const WeaponSelection& selection, const std::optional<HandPhase>& phase) {
    if (!phase || !selection.valid() || phase->held != selection.primary || phase->switching || phase->queued ||
        phase->pathIndex != -1 || phase->pathSize || !phase->clips || phase->clips->blending ||
        phase->clips->interrupted || phase->clips->leaves.size() != 1) return false;
    const auto& clip = phase->clips->leaves.front();
    constexpr char suffix[] = "/idle.md6anim";
    constexpr size_t length = sizeof(suffix) - 1;
    return clip.wrap == 1 && clip.weight >= .999f && clip.name.size() > length &&
        clip.name.compare(clip.name.size() - length, length, suffix) == 0;
}

// In 1.1 the right-hand item remains equipped until the lowering event.
// Requests made at either end of the switch have different primary/held IDs.
// Reconstruct the two quick slots from the saved inventory before requesting
// the game's own reset to its idle state. Do not copy managed references.
struct QuickChange {
    uintptr_t item = 0;
    int before = -1, after = -1;
};
using QuickChanges = std::vector<QuickChange>;

inline std::optional<QuickChanges> quickChanges(const WeaponRoster& roster, const WeaponSelection& saved) {
    if (!saved.valid() || !roster.selected.valid() || !roster.resolve(saved.primary) ||
        (saved.previous && !roster.resolve(saved.previous))) return {};
    QuickChanges result;
    for (const auto& item : roster.items) {
        const auto desired = item.token == saved.primary ? 0 : item.token == saved.previous ? 1 : -1;
        if (desired == item.slot) continue;
        if (!item.regular) return {};
        result.push_back({item.address, item.slot, desired});
    }
    return result;
}

template<class Matches, class Assign>
WriteResult applyQuickChanges(const QuickChanges& changes, Matches matches, Assign assign) {
    auto verify = [&](bool restore) {
        for (const auto& change : changes) {
            if (!matches(change.item, restore ? change.before : change.after)) return false;
        }
        return true;
    };
    auto update = [&](bool restore) {
        // Vacate both slots before assigning either one. No duplicate bindings
        // are visible to the engine during a swap.
        for (const auto& change : changes) if (!assign(change.item, -1)) return false;
        for (const auto& change : changes) {
            const int slot = restore ? change.before : change.after;
            if (slot != -1 && !assign(change.item, slot)) return false;
        }
        return verify(restore);
    };
    if (!verify(true)) return WriteResult::Refused;
    if (update(false)) return WriteResult::Confirmed;
    return update(true) ? WriteResult::RolledBack : WriteResult::Uncertain;
}

inline bool resetLayoutMatches(const GraphLookup& lookup) {
    constexpr auto parms = "idHands::handsResetParms_t";
    constexpr auto route = "idIndex < short , idAnimWeb::invalidNodeIndex_t , - 1 >[32]";
    return selectionLayoutMatches(lookup) &&
        hudField(lookup, "idActor", "equipped", "idManagedClassPtr < idInventoryItem >[11]", 0x3458, 352) &&
        hudField(lookup, "idAnimWebRoute", "path", route, 0, 64) &&
        hudField(lookup, "idHands", "queuedResetParms", parms, 0x8c78, 16) &&
        hudField(lookup, parms, "useWeapon", "idDeclWeapon*", 0, 8) &&
        hudField(lookup, parms, "resetToIdle", "bool", 8, 1) &&
        hudField(lookup, parms, "forceResetAnimWeb", "bool", 9, 1) &&
        hudField(lookup, parms, "useLastWeapon", "bool", 10, 1) &&
        hudField(lookup, parms, "useBringup", "bool", 11, 1) &&
        hudField(lookup, parms, "introBringup", "bool", 12, 1) &&
        hudField(lookup, parms, "isPending", "bool", 13, 1);
}

template<class Memory>
bool switchInProgress(const Memory& memory, uintptr_t player, int64_t tick,
    const WeaponRoster& roster, const HandPhase& phase) {
    if (!player || !roster.matches(phase) || phase.updated != tick || phase.sampled != tick ||
        phase.pathSize != 4 || !(phase.pathIndex == 1 || phase.pathIndex == 2)) return false;
    auto same = [&](uintptr_t address, auto expected) {
        decltype(expected) actual{};
        return memory.get(address, actual) && actual == expected;
    };
    const auto hand = player + hands;
    const auto equipped = player + 0x3458 + 2 * 32;
    const auto visible = roster.resolve(phase.held);
    const auto primary = roster.resolve(roster.selected.primary);
    const bool lowering = phase.pathIndex == 1;
    return visible && primary && phase.switching == lowering &&
        phase.held == (lowering ? roster.selected.previous : roster.selected.primary) &&
        same(hand + 0xfa8 + 0x5ac + 2 * phase.pathIndex, phase.node) &&
        same(hand + 0xfa8 + 0x5ac + 2 * (phase.pathIndex - 1), phase.previous) &&
        same(equipped, phase.held) && same(equipped + 8, visible) &&
        same(player + rightItem, phase.held) && same(player + rightItem + 8, visible) &&
        same(hand + 0x8850, lowering ? primary : uintptr_t{}) && same(hand + 0x8860, uintptr_t{}) &&
        same(hand + 0x8c85, uint8_t{}) && same(player + 0x6470, uintptr_t{}) &&
        same(player + 0x6488, -1) && same(player + 0x648c, 0) && same(player + 0x64d8, int64_t{-1});
}

enum class SelectionResult { Unavailable, Current, Instant, Reset, Refused, Uncertain };

// A restore must never request the regular lower/raise animation as a
// substitute for a saved pose. The simulated action is handled separately.
template<class Request, class Confirm, class Instant>
SelectionResult choosePrimary(const WeaponRoster& roster, const WeaponSelection& saved,
    bool ready, Request request, Confirm confirm, Instant instant) {
    if (!saved.valid() || !roster.selected.valid()) return SelectionResult::Unavailable;
    if (saved.primary == roster.selected.primary) return SelectionResult::Current;
    const auto target = roster.resolve(saved.primary);
    if (!target || !ready || !roster.resolve(roster.selected.primary) ||
        (roster.selected.previous && !roster.resolve(roster.selected.previous))) return SelectionResult::Unavailable;
    const auto accepted = request(target);
    if (!accepted) return SelectionResult::Uncertain;
    if (!*accepted) return SelectionResult::Refused;
    if (!confirm(target) || !instant()) return SelectionResult::Uncertain;
    return SelectionResult::Instant;
}
}
