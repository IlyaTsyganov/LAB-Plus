#pragma once

#include "player_state_layout.h"

// Rebuild the local HUD from confirmed player values after restoration.
// None of the live element addresses survive the current game callback.
namespace player11 {
constexpr uint32_t ammoRedraw = 0x12d9180;
constexpr uint32_t playerHud = 0x36020;
constexpr uint32_t hands = 0xc5a0, rightItem = hands + 0x2988 + 0x30;

inline bool hudField(const GraphLookup& lookup, const char* owner, const char* key,
    const char* type, uint32_t offset, uint32_t size) {
    const auto& schema = lookup(owner);
    const auto* member = enemyTelemetryField(schema, key);
    return schema.complete && member && member->offset == offset && member->size == size &&
        offset + size <= schema.size && member->type + member->ops == type;
}

inline bool vitalLayoutMatches(const GraphLookup& lookup) {
    constexpr auto main = "idHUD_HealthInfo";
    constexpr auto low = "idHUD_LowWarning";
    constexpr auto meter = "idHUD_HealthInfo::ComponentDescriptor";
    return lookup(main).parent == "idHUDElement" && lookup(meter).size == 128 &&
        hudField(lookup, main, "healthDesc", meter, 0xf8, 128) &&
        hudField(lookup, main, "armorDesc", meter, 0x178, 128) &&
        hudField(lookup, main, "sentinelArmorActive", "bool", 0x29d, 1) &&
        hudField(lookup, meter, "maxValue", "float", 0, 4) &&
        hudField(lookup, meter, "currentValue", "float", 8, 4) &&
        hudField(lookup, meter, "manualFillControl", "bool", 24, 1) &&
        hudField(lookup, low, "healthCurrent", "float", 0xf8, 4) &&
        hudField(lookup, low, "healthMax", "float", 0xfc, 4) &&
        hudField(lookup, low, "armorCurrent", "float", 0x108, 4) &&
        hudField(lookup, low, "armorMax", "float", 0x10c, 4) &&
        hudField(lookup, low, "isDemonPlayer", "bool", 0x148, 1);
}

inline bool hudLayoutMatches(const GraphLookup& lookup) {
    auto field = [&](const char* owner, const char* key, const char* type, uint32_t offset, uint32_t size) {
        return hudField(lookup, owner, key, type, offset, size);
    };
    constexpr auto info = "idHUD_WeaponInfo";
    constexpr auto low = "idHUD_LowWarning";
    constexpr auto elements = "idList < idHUDElement * , TAG_IDLIST , false >";
    constexpr auto local = "idStaticList < idHUDElement * , 20 , true , TAG_IDLIST >";
    constexpr auto grow = "idGrowableList < idHUDElement * , 20 , TAG_IDLIST >";
    constexpr auto gearList = "idList < idDeclPlayerProps::validEquipmentEntry_t , TAG_IDLIST , false >";
    constexpr auto entry = "idDeclPlayerProps::validEquipmentEntry_t";
    return field("idPlayer", "playerHud", "idHUD", playerHud, 944) &&
        field("idHUD", "broadcastSystemId", "uint16", 12, 2) &&
        field("idHUD", "elements", grow, 16, 184) &&
        lookup(grow).parent == local && lookup(local).parent == elements &&
        field(elements, "list", "idHUDElement**", 0, 8) &&
        field(elements, "num", "int", 8, 4) && field(elements, "size", "int", 12, 4) &&
        lookup(info).parent == "idHUDElement" && lookup(low).parent == "idHUDElement" &&
        field("idHUDElement", "hudSysId", "uint16", 0xd0, 2) &&
        lookup("idHUDElement").parent == "idUIElement" &&
        field("idUIElement", "swfObject", "idSWF_GameObject", 16, 120) &&
        field("idSWF_GameObject", "swf", "idSWF*", 0, 8) &&
        field("idSWF", "mainspriteInstance", "idSWFSpriteInstance*", 0x4d0, 8) &&
        field(info, "updateFlags", "int", 0xf8, 4) &&
        field(info, "equipmentItem", "idDeclInventory*", 0x168, 8) &&
        field(info, "equipmentCooldownStartTime", timeType, 0x170, 8) &&
        field(info, "equipmentCooldownEndTime", timeType, 0x178, 8) &&
        field(info, "equipmentNumUses", "int", 0x180, 4) &&
        field(info, "equipmentMaxUses", "int", 0x184, 4) &&
        field(info, "flameBelchCooldownStartTime", timeType, 0x190, 8) &&
        field(info, "flameBelchCooldownEndTime", timeType, 0x198, 8) &&
        field(info, "flameBelchNumUses", "int", 0x1a0, 4) &&
        field(info, "flameBelchMaxUses", "int", 0x1a4, 4) &&
        field(info, "chainsawAmmo", "int", 0x150, 4) &&
        field(info, "chainsawMaxAmmo", "int", 0x154, 4) &&
        field(info, "crucibleCharge", "int", 0x160, 4) &&
        field(info, "crucibleMaxCharges", "int", 0x164, 4) &&
        field("idDeclAmmo", "ammoType", "idDeclAmmo::ammoType_t", 0x3e4, 4) &&
        field("idPlayer", "weaponCrucible", "idDeclWeapon*", 0x3b2c0, 8) &&
        field("idPlayer", "weaponChainsaw", "idDeclWeapon*", 0x3b2e8, 8) &&
        field(gearType, "currentIndex", "int", 0, 4) &&
        field("idPlayer", "playerProps", "idDeclPlayerProps*", 0x2d308, 8) &&
        field("idDeclPlayerProps", "validEquipmentList", gearList, 0x838, 24) &&
        field("idDeclPlayerProps", "flameBelchCooldownTimeMS",
            "idTypesafeTime < int , millisecondUnique_t , 1000 >", 0x82c, 4) &&
        field(gearList, "list", "idDeclPlayerProps::validEquipmentEntry_t*", 0, 8) &&
        field(gearList, "num", "int", 8, 4) && field(gearList, "size", "int", 12, 4) &&
        lookup(entry).size == 16 && field(entry, "item", "idDeclInventory*", 0, 8) &&
        field(entry, "type", "equipmentType_t", 12, 4) &&
        field(info, "currentWeapon", "idDeclWeapon*", 0x100, 8) &&
        field(info, "currentAmmoCount", "int", 0x128, 4) &&
        field(info, "maxAmmoCount", "int", 0x12c, 4) &&
        field(info, "infinite", "bool", 0x134, 1) &&
        field(info, "usesHealthAsAmmo", "bool", 0x14c, 1) &&
        field(info, "chainsawEquipped", "bool", 0x14f, 1) &&
        field(low, "currentAmmoCount", "int", 0x110, 4) &&
        field(low, "maxAmmoCount", "int", 0x114, 4) &&
        field(low, "infinite", "bool", 0x121, 1) &&
        field("idPlayer", "hands", "idHands", hands, 37216) &&
        field("idHands", "rightItem", "idHandsItem", 0x2988, 3448) &&
        field("idHands", "nextWeaponRight", "idWeapon*", 0x8850, 8) &&
        field("idHands", "queuedNextWeaponRight", "idWeapon*", 0x8860, 8) &&
        field("idHandsItem", "item", "idManagedClassPtr < idInventoryItem >", 0x30, 32) &&
        lookup("idWeapon").parent == "idInventoryItem" &&
        field("idWeapon", "ammoClips", "idArray < idManagedClassPtr < idAmmoItem > , 2 >", 0x1970, 64) &&
        field("idManagedClassPtr < idAmmoItem >", "ptr", "idAmmoItem*", 8, 8) &&
        field("idDeclAmmo", "sharedAmmoPoolDecl", "idDeclAmmo*", 0x3d8, 8);
}

// The HUD has one shared grenade widget and a separate Flame Belch widget.
// Only the live equipment selection determines which grenade the HUD represents.
inline int grenadeKind(uintptr_t shown, uintptr_t selected, int kind) {
    return shown && shown == selected && (kind == 0 || kind == 1) ? kind : -1;
}

struct Meter {
    int64_t start = 0, end = 0;
    int uses = 0;
};

inline std::optional<Meter> equipmentMeter(const PlayerState& state, int kind, int maximum, int flameMs = 0) {
    if (kind < 0 || kind > 2 || maximum < 1 || maximum > 16) return {};
    const auto& item = state.equipment[kind];
    if (!item.owned || item.charges < 0 || item.charges > maximum) return {};
    // Short launcher/reuse locks must not start a second grenade recharge.
    // Flame Belch can have only a reuse deadline, even with one nominal use.
    const bool reuseOnly = kind == 2 && item.recharge <= state.tick && item.reuse > state.tick;
    const auto end = reuseOnly ? item.reuse : item.recharge;
    if (end <= state.tick) {
        if (!item.charges) return {};
        return Meter{0, 0, item.charges};
    }
    int64_t start = item.start;
    if (reuseOnly || start <= 0 || start > state.tick) {
        int64_t duration = item.duration;
        if (kind == 2 && duration == 0 && flameMs > 0 && flameMs <= 3600000)
            duration = int64_t(flameMs) * int64_t(gameTimerTicksPerSecond) / 1000;
        start = end - duration;
    }
    if (start == 0 || start > state.tick || start >= end) return {};
    return Meter{start, end, reuseOnly ? 0 : item.charges};
}

// Only change the cached scalar values, then request the native redraw last.
// Never restore widget pointers, visibility, maximums or flags from a slot.
struct HudMeters {
    struct Change {
        uint32_t offset;
        int64_t from, to;
        bool wide;
    };
    std::array<Change, 8> changes{};
    size_t count = 0;
    int mask = 0;

    bool cooldown(int kind, const Meter& previous, const Meter& target) {
        const int bit = kind == 2 ? 2 : 1;
        if (kind < 0 || kind > 2 || (mask & bit) || previous.uses < 0 || previous.uses > 16) return false;
        const uint32_t at = kind == 2 ? 0x190 : 0x170;
        changes[count++] = {at, previous.start, target.start, true};
        changes[count++] = {at + 8, previous.end, target.end, true};
        changes[count++] = {at + 16, previous.uses, target.uses, false};
        mask |= bit;
        return true;
    }

    bool fuel(int shown, int maximum, const AmmoState& pool) {
        if ((mask & 4) || pool.pool != "fuel" || !pool.valid() ||
            maximum != pool.capacity + pool.extra || shown < 0 || shown > maximum) return false;
        changes[count++] = {0x150, shown, pool.count, false};
        mask |= 4;
        return true;
    }

    bool sword(int shown, int maximum, const CrucibleSnapshot& meter) {
        if ((mask & 8) || !meter.valid() || maximum != meter.pips || shown < 0 || shown > maximum) return false;
        changes[count++] = {0x160, shown, int(meter.current), false};
        mask |= 8;
        return true;
    }

    template<class Check, class Write>
    bool sync(int flags, Check check, Write write) const {
        if (!mask) return true;
        auto visit = [](const Change& change, int64_t value, auto& operation) {
            return change.wide ? operation(change.offset, value) : operation(change.offset, int(value));
        };
        if (!check(0xf8, flags)) return false;
        for (size_t i = 0; i < count; ++i) {
            if (!visit(changes[i], changes[i].from, check)) return false;
        }
        auto undo = [&](size_t n) {
            while (n) {
                const auto& c = changes[--n];
                if (c.from != c.to && visit(c, c.to, check)) visit(c, c.from, write);
            }
            return false;
        };
        for (size_t i = 0; i < count; ++i) {
            const auto& c = changes[i];
            if (c.from != c.to && (!visit(c, c.to, write) || !visit(c, c.to, check))) return undo(i + 1);
        }
        if (!check(0xf8, flags)) return undo(count);
        if ((flags | mask) == flags) return true;
        if (!write(0xf8, flags | mask) || !check(0xf8, flags | mask)) return undo(count);
        return true;
    }
};

// The visible bars and both warning elements accumulate deltas. Keep
// fractional armor in all three, rounding only for the native display call.
struct HudVitals {
    struct Reading {
        uintptr_t object;
        bool main;
        float health, armor;

        uintptr_t healthAt() const { return object + (main ? 0x100 : 0xf8); }
        uintptr_t armorAt() const { return object + (main ? 0x180 : 0x108); }
    };

    std::array<Reading, 8> elements{};
    size_t count = 0;
    uintptr_t display = 0;
    float health = 0, armor = 0;

    bool add(Reading element, float maxHealth, float maxArmor, const PlayerState& target) {
        if (!element.object || count >= elements.size() || (element.main && display) ||
            target.maxHealth != maxHealth || target.maxArmor != maxArmor ||
            !(element.health >= 0 && element.health <= 10000 && element.armor >= 0 && element.armor <= 10000))
            return false;
        for (size_t i = 0; i < count; ++i) if (elements[i].object == element.object) return false;
        if (element.main) display = element.object;
        elements[count++] = element;
        health = target.health;
        armor = target.armor;
        return true;
    }

    template<class Check, class Write, class Draw>
    bool sync(Check check, Write write, Draw draw) const {
        if (!display) return false;
        for (size_t i = 0; i < count; ++i) {
            const auto& r = elements[i];
            if (!check(r.healthAt(), r.health) || !check(r.armorAt(), r.armor)) return false;
        }
        auto set = [&](uintptr_t at, float before, float after) {
            return before == after || (write(at, after) && check(at, after));
        };
        for (size_t i = 0; i < count; ++i) {
            const auto& r = elements[i];
            if (set(r.healthAt(), r.health, health) && set(r.armorAt(), r.armor, armor)) continue;
            for (size_t j = 0; j <= i; ++j) {
                const auto& old = elements[j];
                if (old.health != health && check(old.healthAt(), health)) write(old.healthAt(), old.health);
                if (old.armor != armor && check(old.armorAt(), armor)) write(old.armorAt(), old.armor);
            }
            return false;
        }
        bool ok = true;
        for (size_t i = 0; i < count; ++i) {
            const auto& r = elements[i];
            if ((r.health != health || r.armor != armor) && !draw(r.object, r.main)) ok = false;
        }
        return ok;
    }
};

struct HudCounts {
    struct Field {
        uintptr_t address = 0;
        int previous = 0;
    };
    std::array<Field, 8> fields{};
    size_t count = 0;
    uintptr_t display = 0;
    int amount = 0;

    bool add(uintptr_t object, bool main, int shown, int maximum) {
        if (!object || count >= fields.size() || (main && display) || maximum < 1 || maximum > 20000 ||
            amount < 0 || amount > maximum || shown < 0 || shown > 20000) return false;
        const auto at = object + (main ? 0x128 : 0x110);
        for (size_t i = 0; i < count; ++i) if (fields[i].address == at) return false;
        fields[count++] = {at, shown};
        if (main) display = object;
        return true;
    }

    template<class Check, class Write, class Redraw>
    bool sync(Check check, Write write, Redraw redraw) const {
        if (!display || !count) return false;
        for (size_t i = 0; i < count; ++i) {
            if (!check(fields[i].address, fields[i].previous)) return false;
        }
        bool refresh = false;
        for (size_t i = 0; i < count; ++i) {
            const auto& field = fields[i];
            if (field.previous == amount) continue;
            if (!write(field.address, amount) || !check(field.address, amount)) {
                for (size_t j = 0; j <= i; ++j) {
                    const auto& old = fields[j];
                    if (old.previous != amount && check(old.address, amount)) write(old.address, old.previous);
                }
                return false;
            }
            if (field.address == display + 0x128) refresh = true;
        }
        return !refresh || redraw(display);
    }
};
}
