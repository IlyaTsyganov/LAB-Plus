#pragma once

#include "player_state_action_reader.h"
#include "player_state_observation.h"
#include <algorithm>
#include <array>
#include <vector>

namespace player11 {
// Preserve the v13 key. Absent overrides and the order of the two modes
// matter, including when a single perk replaces both declarations.
constexpr uint64_t actionSeed = UINT64_C(14695981039346656037);

inline bool appendResource(uint64_t& hash, const std::string& name) {
    if (name.empty() || name.size() >= 511) return false;
    for (unsigned char c : name) hash = (hash ^ c) * UINT64_C(1099511628211);
    hash = (hash ^ 0xffu) * UINT64_C(1099511628211);
    return true;
}

template<class Resolve>
uint64_t modifierKey(uintptr_t primary, uintptr_t secondary, Resolve resolve) {
    uint64_t hash = actionSeed;
    for (auto ptr : {primary, secondary}) {
        if (ptr && !appendResource(hash, resolve(ptr))) return 0;
        hash = (hash ^ uint64_t(ptr != 0)) * UINT64_C(1099511628211);
    }
    return hash;
}

inline bool perkLayoutMatches(const GraphLookup& lookup) {
    constexpr auto groups = "idList < const idDeclPerkGroup * , TAG_IDLIST , false >";
    constexpr auto families = "idList < idPerkFamily , TAG_IDLIST , false >";
    constexpr auto perks = "idList < const idDeclPerk * , TAG_IDLIST , false >";
    constexpr auto active = "idList < idPerkComponent::activePerkInfo_t , TAG_IDLIST , false >";
    constexpr auto upgrades = "idList < const idDeclUpgrade * , TAG_IDLIST , false >";
    constexpr auto modifiers = "idList < idUpgradeMod_Weapon , TAG_IDLIST , false >";
    auto list = [&](const char* type, const char* pointer) {
        return hudField(lookup, type, "list", pointer, 0, 8) &&
            hudField(lookup, type, "num", "int", 8, 4) && hudField(lookup, type, "size", "int", 12, 4);
    };
    return actionLayoutMatches(lookup) &&
        hudField(lookup, "idPlayer", "triggerModSwap", "bool", 0x5f74, 1) &&
        hudField(lookup, "idPlayer", "switchPerkTime", timeType, 0x5f50, 8) &&
        hudField(lookup, "idPlayer", "showHandsTime", timeType, 0x5f58, 8) &&
        hudField(lookup, "idPlayer", "nextSwitchPerkTime", timeType, 0x5f60, 8) &&
        hudField(lookup, "idPlayer", "perkFamilyIndex", "int", 0x5f68, 4) &&
        hudField(lookup, "idPlayer", "playerUseState", "idPlayer::playerUseState_t", 0x7078, 4) &&
        hudField(lookup, "idActor", "perkComponent", "idPerkComponent", 0x3b40, 128) &&
        hudField(lookup, "idPerkComponent", "owner", "idManagedClassPtr < idActor >", 0x30, 32) &&
        hudField(lookup, "idManagedClassPtr < idActor >", "ptr", "idActor*", 8, 8) &&
        hudField(lookup, "idPerkComponent", "availablePerks", perks, 0x50, 24) &&
        hudField(lookup, "idPerkComponent", "activePerks", active, 0x68, 24) &&
        lookup("idPerkComponent::activePerkInfo_t").size == 16 &&
        hudField(lookup, "idPerkComponent::activePerkInfo_t", "activePerk", "idDeclPerk*", 0, 8) &&
        hudField(lookup, "idDeclInventory", "perkGroups", groups, 0x318, 24) &&
        hudField(lookup, "idDeclWeapon", "noPerkSwitcher", "bool", 0xaf0, 1) &&
        hudField(lookup, "idDeclPerkGroup", "perkFamilies", families, 0xa0, 24) &&
        lookup("idPerkFamily").size == 0x130 &&
        hudField(lookup, "idPerkFamily", "base", "idDeclPerk*", 0, 8) &&
        hudField(lookup, "idPerkFamily", "upgrades", perks, 0x10, 24) &&
        hudField(lookup, "idPerkFamily", "mastery", "idDeclPerk*", 0x28, 8) &&
        hudField(lookup, "idDeclPerk", "item", "idDeclInventory*", 0x108, 8) &&
        hudField(lookup, "idDeclPerk", "reUsable", "bool", 0x17c, 1) &&
        hudField(lookup, "idDeclPerk", "isComboPiece", "bool", 0x18c, 1) &&
        hudField(lookup, "idDeclPerk", "disablePerkWhenActivated", "idDeclPerk*", 0x190, 8) &&
        hudField(lookup, "idDeclPerk", "upgrades", upgrades, 0x118, 24) &&
        hudField(lookup, "idDeclUpgrade", "modifiersWeapon", modifiers, 0xd0, 24) &&
        lookup("idUpgradeMod_Weapon").size == 0x98 &&
        hudField(lookup, "idUpgradeMod_Weapon", "type", "idUpgradeMod_Weapon::weaponModType_t", 8, 4) &&
        hudField(lookup, "idUpgradeMod_Weapon", "data", "upgradeDataValue_t", 16, 120) &&
        hudField(lookup, "upgradeDataValue_t", "valueDecl", "idGameDeclTypeInfo*", 32, 8) &&
        list(groups, "idDeclPerkGroup**") && list(families, "idPerkFamily*") &&
        list(perks, "idDeclPerk**") && list(active, "idPerkComponent::activePerkInfo_t*") &&
        list(upgrades, "idDeclUpgrade**") && list(modifiers, "idUpgradeMod_Weapon*");
}

enum class PerkStep { Wait, Request, Confirm, Cancel };

// The two clocks belong to the initial selection and the hands transition.
// The trigger can be consumed before either clock is set. Its falling edge
// alone can never authorize a second request or a saved weapon command.
struct PerkProgress {
    int family = -1;
    int64_t change = 0, show = 0, next = 0;
    uint8_t trigger = 0;
    bool transition = false;

    PerkStep step(int wanted, bool sent, bool original, bool matched, int64_t tick) const {
        if (wanted < 0 || wanted > 1 || trigger > 1 || tick < 0) return PerkStep::Cancel;
        if (change > 0 || show > 0 || trigger || transition) return PerkStep::Wait;
        if (matched && family == wanted) return PerkStep::Confirm;
        if (sent) return PerkStep::Wait;
        if (!original) return PerkStep::Cancel;
        if (next >= tick || family != 1 - wanted) return PerkStep::Wait;
        return PerkStep::Request;
    }
};

namespace perk_detail {
struct List {
    uintptr_t data = 0;
    int count = 0;
};

template<class Memory>
struct Perks {
    const Memory& memory;

    bool same(uintptr_t at, uintptr_t expected) const {
        uintptr_t value = 0;
        return memory.get(at, value) && value == expected;
    }
    bool pointer(uintptr_t p) const {
        return p && !(p & 7) && p <= UINTPTR_MAX - 0x100000;
    }
    bool link(uintptr_t at, uintptr_t& value) const {
        return memory.get(at, value) && pointer(value);
    }
    bool list(uintptr_t at, List& value, int limit) const {
        int capacity = 0;
        return memory.get(at, value.data) && memory.get(at + 8, value.count) &&
            memory.get(at + 12, capacity) && value.count >= 0 && value.count <= limit &&
            value.count <= capacity && capacity <= 8192 && (!capacity || pointer(value.data));
    }
    bool owned(const List& list, uintptr_t perk, int stride, bool expected) const {
        unsigned found = 0;
        for (int i = 0; i < list.count; ++i) {
            uintptr_t p = 0;
            if (!memory.get(list.data + i * stride, p)) return false;
            if (p == perk) ++found;
        }
        return found == unsigned(expected);
    }

    bool declarations(uintptr_t perk, std::vector<uintptr_t>& result) const {
        List upgrades;
        if (!pointer(perk) || !list(perk + 0x118, upgrades, 32)) return false;
        for (int i = 0; i < upgrades.count; ++i) {
            uintptr_t upgrade = 0;
            List mods;
            if (!link(upgrades.data + 8 * i, upgrade) || !list(upgrade + 0xd0, mods, 128)) return false;
            for (int j = 0; j < mods.count; ++j) {
                const auto row = mods.data + j * 0x98;
                int type = 0;
                if (!memory.get(row + 8, type)) return false;
                if (type != 40) continue; // WMT_WEAPON_DECL_WEAPON
                uintptr_t decl = 0;
                if (!link(row + 0x30, decl)) return false;
                if (std::find(result.begin(), result.end(), decl) == result.end()) result.push_back(decl);
                if (result.size() > 8) return false;
            }
        }
        return true;
    }

    bool family(uintptr_t row, uintptr_t base, const List& available, std::vector<uintptr_t>& result) const {
        List upgrades;
        uintptr_t mastery = 0;
        if (!declarations(base, result) || !list(row + 0x10, upgrades, 32) ||
            !memory.get(row + 0x28, mastery)) return false;
        for (int i = 0; i <= upgrades.count; ++i) {
            uintptr_t perk = mastery;
            if (i < upgrades.count && !link(upgrades.data + 8 * i, perk)) return false;
            if (!perk) continue;
            if (owned(available, perk, 8, false)) continue;
            if (!owned(available, perk, 8, true) || !declarations(perk, result)) return false;
        }
        return !result.empty();
    }
};
}

// Borrowed only for one callback. The session persists the index and
// resource hashes, never either of these pointers.
struct PerkPair {
    uintptr_t active = 0, target = 0;
};

// Keep the read-only inventory audit separate from authorization of a
// specific destination. Merely knowing an alternate cannot trigger a swap.
struct PerkOptions {
    std::array<uintptr_t, 2> bases{};
    std::array<std::vector<uint64_t>, 2> keys;
    int selected = -1;

    bool contains(int index, uint64_t key) const {
        const auto& values = keys[index];
        return std::find(values.begin(), values.end(), key) != values.end();
    }
};

template<class Memory, class Resolve>
std::optional<PerkOptions> ownedFamilies(const Memory& memory, uintptr_t player, uintptr_t decl,
    uint64_t current, Resolve resolve) {
    StateObservation<Memory> observed{memory, {}};
    perk_detail::Perks<StateObservation<Memory>> r{observed};
    if (!r.pointer(player) || !r.pointer(decl) || !current) return {};
    const auto component = player + 0x3b40;
    perk_detail::List available, active, groups, families;
    uintptr_t group = 0;
    uint8_t disabled = 0;
    if (!r.same(component + 0x38, player) || !observed.get(decl + 0xaf0, disabled) || disabled ||
        !r.list(component + 0x50, available, 2048) || !r.list(component + 0x68, active, 1024) ||
        !r.list(decl + 0x318, groups, 32) || !groups.count || !r.link(groups.data, group) ||
        !r.list(group + 0xa0, families, 2) || families.count != 2) return {};
    PerkOptions result;
    auto& selected = result.selected;
    auto& bases = result.bases;
    for (int i = 0; i < 2; ++i) {
        const auto row = families.data + i * 0x130;
        uintptr_t base = 0;
        uint8_t reusable = 0, combo = 0;
        if (!r.link(row, base) || !r.same(base + 0x108, decl) || !r.owned(available, base, 8, true) ||
            !observed.get(base + 0x17c, reusable) || reusable || !observed.get(base + 0x18c, combo) || combo)
            return {};
        bases[i] = base;
        const bool equipped = r.owned(active, base, 16, true);
        if (!equipped && !r.owned(active, base, 16, false)) return {};
        if (equipped) {
            if (selected != -1) return {};
            selected = i;
        }
        std::vector<uintptr_t> declarations;
        if (!r.family(row, base, available, declarations)) return {};
        declarations.push_back(0);
        for (auto a : declarations) {
            for (auto b : declarations) {
                if (!a && !b) continue;
                const auto key = modifierKey(a, b, resolve);
                if (!key) return {};
                result.keys[i].push_back(key);
            }
        }
        if (result.contains(i, current) != equipped) return {};
    }
    if (selected == -1 || !r.same(bases[0] + 0x190, bases[1]) || !r.same(bases[1] + 0x190, bases[0]) ||
        !observed.unchanged()) return {};
    return result;
}

// Direct activation is allowed only for two mutually exclusive grants.
// Resolve the saved key exclusively to the other family, then confirm
// both fire modes after the engine has applied the actual upgrades.
template<class Memory, class Resolve>
std::optional<int> alternateFamily(const Memory& memory, uintptr_t player, uintptr_t decl,
    uint64_t current, uint64_t target, Resolve resolve, PerkPair* identity = nullptr) {
    if (!target || current == target) return {};
    const auto families = ownedFamilies(memory, player, decl, current, resolve);
    if (!families) return {};
    const auto selected = families->selected;
    if (families->contains(selected, target) || !families->contains(1 - selected, target)) return {};
    if (identity) *identity = {families->bases[selected], families->bases[1 - selected]};
    return 1 - selected;
}
}
