#pragma once

#include "player_state_hud.h"
#include "player_state_input_apply.h"
#include "player_state_preview.h"
#include "player_state_services.h"
#include "player_state_clips.h"
#include "player_state_selection.h"
#include "player_state_world_reader.h"
#include "player_state_actors_live.h"
#include "player_state_actor_animation.h"
#include "player_state_blade.h"
#include "player_state_idle_apply.h"
#include "player_state_charge_seek.h"
#if defined(LABPLUS_STATE_MODULE)
#include "player_state_event_reader.h"
#include "player_state_report.h"
#include "player_state_serializer.h"
#include "player_state_blend_observer.h"
#include "player_state_marker_history.h"
#include "player_state_sync.h"
#include "player_state_sync_seek.h"
#include "player_state_sync_history.h"
#include "player_state_sync_reentry.h"
#include "player_state_sync_start.h"
#include "player_state_sync_traversal.h"
#include "player_state_population_live.h"
#include "player_state_traversal_entry.h"
#include "player_state_traversal_motion.h"
#include "player_state_traversal_blend.h"
#include "player_state_sync_drops.h"
#include "player_state_graph_tail.h"
#include "player_state_loop.h"
#include "player_state_action_apply.h"
#include "player_state_module_action.h"
#include "player_state_perks.h"
#endif

// This integration uses the same guarded game-thread readers as the checkpoint
// and timer features. No Steam calls, save files, or UI state enter the slots.
namespace player11 {
static bool placementCodeMatches(const WallMemory& memory, uintptr_t base) {
    // Retail 1.1 setviewpos: x y z yaw pitch. The handler subtracts
    // pm_normalViewHeight minus a small ground clearance from its Z input.
    std::array<unsigned char, 777> code{};
    if (!memory.read(base + 0x12927f0, code.data(), code.size())) return false;
    uint64_t hash = 1469598103934665603ull;
    for (auto byte : code) hash = (hash ^ byte) * 1099511628211ull;
    return hash == 0xfec590dbe0986d48ull;
}

static bool placementHeight(const WallMemory& memory, uintptr_t base, float& height, float& clearance) {
    uintptr_t variable = 0, name = 0;
    return memory.get(base + 0x616b710, variable) && variable && memory.get(variable + 40, name) &&
        readEntityText(memory, name, 64) == "pm_normalViewHeight" && memory.get(variable + 12, height) &&
        height > .1f && height < 5 && memory.get(base + 0x269d64c, clearance) && clearance == .0047625f;
}

static bool samePlayer(const WallMemory& memory, uintptr_t base, const PlayerLifetime& life) {
    uintptr_t player = 0, vtable = 0, body = 0, map = 0;
    int64_t spawned = 0;
    int respawns = 0, type = 0;
    unsigned char removed = 1;
    return readLevelIdentity(memory, base, kProfile11) == life.level &&
        memory.get(life.level.map + kProfile11.mapPlayerOffset, player) && player == life.player &&
        memory.get(player, vtable) && vtable == base + kProfile11.playerVtableRva &&
        memory.get(player + 0xa4, removed) && !removed &&
        memory.get(player + 0x1d0, body) && body == player + physics &&
        memory.get(body + 0x14, type) && type == 5 && memory.get(body + 0x70, map) && map == life.level.map &&
        memory.get(player + 0x4bb0, spawned) && spawned == life.spawned &&
        memory.get(player + 0x15998, respawns) && respawns == life.respawns;
}

static bool findPlayer(const WallMemory& memory, PlayerLifetime& life) {
    struct Entry { uint32_t id, generation; uintptr_t address, previous, next; };
    const auto at = life.level.map + kProfile11.mapEntitiesOffset;
    uintptr_t list = 0, check = 0;
    uint32_t count = 0;
    if (!memory.get(at, list) || !list || !memory.get(at + 8, count) || !count || count > 32768 ||
        !memory.get(life.level.map + kProfile11.mapPlayerOffset, life.player) || !life.player ||
        !memory.get(life.player + 0x4bb0, life.spawned) || !memory.get(life.player + 0x15998, life.respawns)) return false;
    std::vector<Entry> entries(count);
    if (!memory.read(list, entries.data(), entries.size() * sizeof(Entry))) return false;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& entry = entries[i];
        if (entry.address != life.player) continue;
        life.id = entry.id;
        life.generation = entry.generation;
        Entry confirm{};
        return memory.get(at, check) && check == list && memory.get(list + i * sizeof(Entry), confirm) &&
            confirm.id == life.id && confirm.generation == life.generation && confirm.address == life.player;
    }
    return false;
}

enum class PlayerMotion { Unavailable, Normal, Dashing };

static PlayerMotion playerMotion(const WallMemory& memory, uintptr_t player, int expectedMode = 0) {
    auto clear = [&](uint32_t offset) {
        uint8_t flag = 1;
        return memory.get(player + offset, flag) && !flag;
    };
    uintptr_t owner = 0, sync = 0, queued = 0;
    int mode = -1, hpType = -1, armorType = -1;
    uint8_t activeDash = 0;
    const bool ready = memory.get(player + health + 0xe0, owner) && owner == player &&
        memory.get(player + health + 16, hpType) && hpType == 0 &&
        memory.get(player + health + 104, armorType) && armorType == 1 &&
        clear(health + 0xe8) && clear(health + 0xeb) && clear(health + 0xec) &&
        clear(0x7796) && memory.get(player + physics + 0x480e, activeDash) && activeDash <= 1 &&
        memory.get(player + motion + 0x90, mode) && mode == expectedMode &&
        memory.get(player + 0x70c8, sync) && !sync && memory.get(player + equipment + 8, queued) && !queued;
    if (!ready) return PlayerMotion::Unavailable;
    return activeDash ? PlayerMotion::Dashing : PlayerMotion::Normal;
}

static bool ordinaryGameplay(const WallMemory& memory, uintptr_t player) {
    return playerMotion(memory, player) == PlayerMotion::Normal;
}

// Resolved anew from the local inventory on each capture, never stored in a slot.
struct LiveResources {
    uintptr_t player = 0;
    std::vector<TimerInventoryItem> pools;
    TimerInventoryItem dash, punch, crucible;
    bool dashActive = false;

    uintptr_t address(DashField field) const { return dash.address ? dash.address + field.offset : 0; }

    bool abilitiesBound(const WallMemory& memory, const PlayerAbilities& abilities,
        bool expectActiveDash = false) const {
        if (expectActiveDash && !abilities.dash) return false;
        auto same = [&](uintptr_t address, auto expected) {
            decltype(expected) actual{};
            return memory.get(address, actual) && actual == expected;
        };
        auto owned = [&](const TimerInventoryItem& item, uint32_t token) {
            return item.slot && item.address && item.decl && item.count > 0 && item.mapAllowed && item.owner == player &&
                item.token == token && same(item.slot, token) && same(item.slot + 8, item.address) &&
                same(item.address + 0x38, item.decl) && same(item.address + 0xb0, player) &&
                same(item.address + 0x40, item.count) && same(item.address + 0x47, uint8_t{1});
        };
        if (!same(player + dashboard + 16, player)) return false;
        if (abilities.dash) {
            const auto& d = *abilities.dash;
            if (!owned(dash, d.token) || !same(player + dashDecl, dash.decl) ||
                !same(dash.address + 0x1f8, dash.decl) || !same(dash.address + 0x118, uint8_t(expectActiveDash)) ||
                !same(dash.address + 0x1ad, uint8_t{}) || !same(dash.address + 0x1c1, uint8_t{}) ||
                !same(player + dashMeter + 0x88, player) || !same(player + dashMeter + 0x78, uint8_t{1}) ||
                !same(player + dashMeter + 16, d.maximum) || !same(player + dashMeter + 0x24, d.pips)) return false;
        }
        if (abilities.crucible) {
            const auto& c = *abilities.crucible;
            if (!owned(crucible, c.token) || !same(player + 0x3b2c0, crucible.decl) ||
                !same(player + judgement + 0x88, player) || !same(player + judgement + 0x78, uint8_t{1}) ||
                !same(player + judgement + 0x15c, uint8_t(c.active)) || !same(player + judgement + 16, c.maximum) ||
                !same(player + judgement + 0x24, c.pips)) return false;
        }
        if (abilities.punch) {
            uintptr_t baseMod = 0, maxMod = 0;
            if (!owned(punch, abilities.punch->token) || !memory.get(player + gkUpgrades + 0xf8, baseMod) ||
                !baseMod || !memory.get(player + gkUpgrades + 0x100, maxMod) || bool(maxMod) != abilities.punch->upgraded ||
                !same(player + gkUpgrades + 0x161, uint8_t{})) return false;
        }
        return true;
    }


    uintptr_t address(uint32_t offset) const { return player + offset; }
    uintptr_t address(AmmoCount field) const {
        return field.index < pools.size() ? pools[field.index].address + 0x40 : 0;
    }

    bool bound(const WallMemory& memory, const PlayerState& current) const {
        if (current.abilities && !abilitiesBound(memory, *current.abilities)) return false;
        if (pools.size() != current.ammo.size() || current.life.player != player) return false;
        for (size_t i = 0; i < pools.size(); ++i) {
            const auto& item = pools[i];
            uintptr_t ref = 0, owner = 0, decl = 0;
            uint32_t token = 0;
            uint8_t allowed = 0;
            int extra = 0, temporary = 0, limit = 0;
            if (!memory.get(item.slot, token) || token != current.ammo[i].token ||
                !memory.get(item.slot + 8, ref) || ref != item.address ||
                !memory.get(ref + 0x38, decl) || decl != item.decl ||
                !memory.get(ref + 0xb0, owner) || owner != player ||
                !memory.get(ref + 0x47, allowed) || allowed != 1 ||
                !memory.get(ref + 0x110, extra) || extra != current.ammo[i].extra ||
                !memory.get(ref + 0x114, temporary) || temporary != 0 ||
                !memory.get(decl + 0x1bc, limit) || limit != current.ammo[i].capacity) return false;
        }
        return true;
    }
};

static bool readAmmo(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const TimerInventorySnapshot& inventory, PlayerState& state, LiveResources& live) {
    constexpr char prefix[] = "ammo/sharedammopool/";
    live = {};
    live.player = state.life.player;
    state.ammo.clear();
    for (const auto& item : inventory.items) {
        if (!item.mapAllowed || item.owner != live.player) continue;
        uintptr_t vtable = 0;
        if (!memory.get(item.address, vtable)) return false;
        if (readEntityClass(memory, vtable, base, kProfile11) != "idAmmoItem") continue;
        const auto resource = techResourceName(memory, item.decl, lookup);
        if (resource.empty()) return false;
        if (resource.rfind(prefix, 0) != 0 || resource == "ammo/sharedammopool/fist") continue;
        AmmoState pool;
        pool.pool = resource.substr(sizeof(prefix) - 1);
        pool.token = item.token;
        pool.count = item.count;
        uint8_t shared = 0;
        int temporary = 0;
        if (!memory.get(item.decl + 0x3e0, shared) || shared != 1 ||
            !memory.get(item.decl + 0x1bc, pool.capacity) ||
            !memory.get(item.address + 0x110, pool.extra) ||
            !memory.get(item.address + 0x114, temporary) || temporary || !pool.valid()) return false;
        state.ammo.push_back(pool);
        live.pools.push_back(item);
    }
    return live.bound(memory, state);
}

// Bind the actual grants in this inventory. Even a locked dash meter
// starts at 100 on Hell on Earth, so its value is not an ownership signal.
static bool readAbilities(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const TimerInventorySnapshot& inventory, PlayerState& state, LiveResources& live, bool allowDash = false) {
    auto& abilities = state.abilities.emplace();
    uintptr_t declaration = 0, sword = 0;
    if (!inventory.known || !memory.get(live.player + dashDecl, declaration) ||
        !memory.get(live.player + 0x3b2c0, sword)) return false;
    for (const auto& item : inventory.items) {
        if (item.owner != live.player || !item.mapAllowed || item.count <= 0) continue;
        uintptr_t vt = 0;
        if (!memory.get(item.address, vt)) return false;
        const auto type = readEntityClass(memory, vt, base, kProfile11);
        if (declaration && item.decl == declaration) {
            if (abilities.dash || type != "idAbility_Dash") return false;
            live.dash = item;
            uint8_t active = 0;
            if (!memory.get(item.address + 0x118, active) || active > 1 || (active && !allowDash)) return false;
            live.dashActive = active != 0;
            auto& dash = abilities.dash.emplace();
            dash.token = item.token;
            if (!memory.get(live.player + dashMeter + 16, dash.maximum) ||
                !memory.get(live.player + dashMeter + 0x24, dash.pips)) return false;
        } else if (sword && item.decl == sword) {
            if (abilities.crucible || type != "idWeapon") return false;
            live.crucible = item;
            auto& crucible = abilities.crucible.emplace();
            crucible.token = item.token;
#if defined(LABPLUS_STATE_MODULE)
            uint8_t active = 0;
            if (!memory.get(live.player + judgement + 0x15c, active) || active > 1) return false;
            crucible.active = active != 0;
#endif
            if (!memory.get(live.player + judgement + 16, crucible.maximum) ||
                !memory.get(live.player + judgement + 0x24, crucible.pips)) return false;
        } else if (type == "idInventoryItem" &&
            techResourceName(memory, item.decl, lookup) == "abilities/blood_punch") {
            uintptr_t maxMod = 0;
            if (abilities.punch || !memory.get(live.player + gkUpgrades + 0x100, maxMod)) return false;
            live.punch = item;
            auto& punch = abilities.punch.emplace();
            punch.token = item.token;
            punch.upgraded = maxMod != 0;
        }
    }
    return live.abilitiesBound(memory, abilities, live.dashActive) &&
        visitAbilities(abilities, [&](auto field, auto& value) { return memory.get(live.address(field), value); });
}

static constexpr char dashMachine[] =
    "idInternalFsm < idAbility_Dash , idAbility_Dash::state_t , idAbility_Dash::transition_t >";
static constexpr char dashStates[] =
    "idInternalFsm < idAbility_Dash , idAbility_Dash::state_t , idAbility_Dash::transition_t >::StateRegistration_t";
static constexpr char transitionList[] = "idList < idFSMTransitionComposite , TAG_IDLIST , false >";
static constexpr uint32_t dashService = 0x135b980, dashEndBranch = 0x135bee4, dashExit = 0x1359fb0;

static bool dashExitLayoutMatches(const GraphLookup& lookup) {
    auto field = [&](const char* type, const char* name, const std::string& expected, int offset, int size) {
        return hudField(lookup, type, name, expected.c_str(), offset, size);
    };
    constexpr auto state = "idAbility_Dash::state_t";
    return field("idAbility_Dash", "fsm", std::string(dashMachine) + "*", 0x110, 8) &&
        lookup(dashMachine).size == 96 && lookup(dashStates).size == 24 &&
        field(dashMachine, "flushingStates", "bool", 0, 1) &&
        field(dashMachine, "nextStateId", state, 8, 4) &&
        field(dashMachine, "activeStateId", state, 12, 4) &&
        field(dashMachine, "activeTransitionId", "idAbility_Dash::transition_t", 20, 4) &&
        field(dashMachine, "statesList", std::string(dashStates) + "*[idAbility_Dash::MAX_STATES]", 24, 40) &&
        field(dashMachine, "transitionsList", transitionList, 64, 24) &&
        field(dashMachine, "ownerObject", "idAbility_Dash*", 88, 8) &&
        field(transitionList, "list", "idFSMTransitionComposite*", 0, 8) &&
        field(transitionList, "num", "int", 8, 4) && field(transitionList, "size", "int", 12, 4) &&
        lookup("idFSMTransitionComposite").size == 4 &&
        field("idFSMTransitionComposite", "transitionComponent", "int", 0, 4);
}

static bool dashExitCodeMatches(const WallMemory& memory, uintptr_t base) {
    return playerCodeMatches(memory, base + dashService, 54, 0xfb0117171c4d0780ull) &&
        playerCodeMatches(memory, base + dashEndBranch, 132, 0x460ae0f4e8cba8e0ull) &&
        playerCodeMatches(memory, base + dashExit, 464, 0xb43da003ff061f19ull);
}

static bool hudCodeMatches(const WallMemory& memory, uintptr_t base) {
    return playerCodeMatches(memory, base + ammoRedraw, 1218, 0xae09cf4baf52a6acull);
}

constexpr uint32_t barsRedraw = 0x12bca00, warningRedraw = 0x12c0750;

static bool vitalCodeMatches(const WallMemory& memory, uintptr_t base) {
    return playerCodeMatches(memory, base + barsRedraw, 147, 0x10b3ecf9d2990246ull) &&
        playerCodeMatches(memory, base + warningRedraw, 520, 0x3c6cc6073de395c8ull) &&
        playerCodeMatches(memory, base + 0x12bc8b0, 164, 0x4a45713c08a7e1f3ull);
}

// The per-frame update consumes four independent dirty bits. The event
// handlers verify which fields each bit covers on this exact retail build.
static bool meterCodeMatches(const WallMemory& memory, uintptr_t base) {
    auto matches = [&](uint32_t rva, size_t size, uint64_t expected) {
        return playerCodeMatches(memory, base + rva, size, expected);
    };
    return matches(0x12d8cd0, 99, 0x9809ba4dbb68902full) && matches(0x12d8d50, 106, 0xea1f3c507662e4f7ull) &&
        matches(0x12d8be0, 42, 0x88494f8e31e3f7a8ull) && matches(0x12d8c60, 33, 0xbd6017c9a121afaeull) &&
        matches(0x12da091, 197, 0x1f7ea34473569d2dull);
}

struct HudElements {
    uintptr_t display = 0, vitals = 0, dash = 0, punch = 0;
    std::array<uintptr_t, 7> warnings{};
    size_t count = 0;
};

static bool findHud(const WallMemory& memory, uintptr_t base, uintptr_t player, HudElements& elements) {
    const auto root = player + playerHud;
    uint16_t bus = 0;
    uintptr_t list = 0;
    int count = 0, capacity = 0;
    if (!memory.get(root + 12, bus) || !memory.get(root + 16, list) || !list ||
        !memory.get(root + 24, count) || !memory.get(root + 28, capacity) ||
        count < 1 || count > capacity || capacity > 512) return false;
    for (int i = 0; i < count; ++i) {
        uintptr_t object = 0, vt = 0;
        if (!memory.get(list + i * 8, object)) return false;
        if (!object) continue;
        if (!memory.get(object, vt)) return false;
        const auto type = readEntityClass(memory, vt, base, kProfile11);
        const bool main = type == "idHUD_WeaponInfo";
        const bool bars = type == "idHUD_HealthInfo";
        const bool dash = type == "idHUD_Dash", punch = type == "idHUD_BloodPunch";
        if (!main && !bars && !dash && !punch && type != "idHUD_LowWarning") continue;
        uint16_t id = 0;
        if (!memory.get(object + 0xd0, id) || id != bus) return false;
        if (main) {
            uintptr_t swf = 0, sprite = 0;
            if (elements.display || vt != base + 0x28f1e08 ||
                !memory.get(object + 16, swf) || !swf || !memory.get(swf + 0x4d0, sprite) || !sprite) return false;
            elements.display = object;
        } else if (bars) {
            if (elements.vitals) return false;
            elements.vitals = object;
        } else if (dash || punch) {
            auto& target = dash ? elements.dash : elements.punch;
            if (target) return false;
            target = object;
        } else {
            if (elements.count == elements.warnings.size()) return false;
            elements.warnings[elements.count++] = object;
        }
    }
    uintptr_t verify = 0;
    int length = 0;
    return elements.display && memory.get(root + 16, verify) && verify == list &&
        memory.get(root + 24, length) && length == count;
}

static bool inventoryWeaponClass(const std::string& type, const GraphLookup& lookup) {
    if (type == "idWeapon") return true;
#if defined(LABPLUS_STATE_MODULE)
    // The retail inventory also contains specialized classes. Accept one
    // only after checking its complete inheritance chain and object sizes.
    return comboChainWeaponClass(type, lookup);
#else
    (void)lookup;
    return false;
#endif
}

static bool collectHud(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, const LiveResources& live, const HudElements& elements, HudCounts& hud) {
    if (!hudCodeMatches(memory, base) || !live.bound(memory, saved)) return false;
    const auto player = live.player;
    uint32_t token = 0;
    uintptr_t weapon = 0, queued = 0, next = 0, weaponDecl = 0, owner = 0, vt = 0;
    if (!memory.get(player + rightItem, token) || !memory.get(player + rightItem + 8, weapon) || !weapon ||
        !memory.get(player + hands + 0x8850, next) || (next && next != weapon) ||
        !memory.get(player + hands + 0x8860, queued) || queued ||
        !memory.get(weapon, vt) || !inventoryWeaponClass(readEntityClass(memory, vt, base, kProfile11), lookup) ||
        !memory.get(weapon + 0xb0, owner) || owner != player || !memory.get(weapon + 0x38, weaponDecl) || !weaponDecl)
        return false;
    const auto inventory = readTimerInventory(memory, player, lookup);
    if (!inventory.known || std::none_of(inventory.items.begin(), inventory.items.end(), [&](const auto& item) {
        return item.token == token && item.address == weapon && item.owner == player && item.mapAllowed &&
            item.decl == weaponDecl;
    })) return false;

    // Never choose a pool by its capacity. Refuse ambiguous dual-pool modes.
    uintptr_t pool = 0;
    for (int i = 0; i < 2; ++i) {
        uintptr_t clip = 0, decl = 0, shared = 0;
        if (!memory.get(weapon + 0x1978 + i * 32, clip)) return false;
        if (!clip) continue;
        if (!memory.get(clip, vt) || readEntityClass(memory, vt, base, kProfile11) != "idAmmoItem" ||
            !memory.get(clip + 0xb0, owner) || owner != player || !memory.get(clip + 0x38, decl) || !decl ||
            !memory.get(decl + 0x3d8, shared) || !shared || (pool && pool != shared)) return false;
        pool = shared;
    }
    const auto found = std::find_if(live.pools.begin(), live.pools.end(),
        [&](const auto& item) { return item.decl == pool; });
    if (!pool || found == live.pools.end()) return false;
    const auto& ammo = saved.ammo[static_cast<size_t>(found - live.pools.begin())];
    if (!memory.get(found->address + 0x40, hud.amount) || hud.amount != ammo.count) return false;

    auto clear = [&](uintptr_t at) { uint8_t flag = 1; return memory.get(at, flag) && !flag; };
    for (size_t i = 0; i <= elements.count; ++i) {
        const bool main = i == elements.count;
        const auto object = main ? elements.display : elements.warnings[i];
        if (main) {
            uintptr_t decl = 0;
            if (!memory.get(object + 0x100, decl) || decl != weaponDecl ||
                !clear(object + 0x134) || !clear(object + 0x14c) || !clear(object + 0x14f)) return false;
        } else if (!clear(object + 0x121)) return false;
        int shown = 0, maximum = 0;
        const auto at = object + (main ? 0x128 : 0x110);
        if (!memory.get(at, shown) || !memory.get(at + 4, maximum) ||
            maximum != ammo.capacity + ammo.extra || !hud.add(object, main, shown, maximum)) return false;
    }
    uintptr_t verify = 0;
    return hud.display && memory.get(player + rightItem + 8, verify) && verify == weapon;
}

constexpr auto motionUnavailable = "Need a living player in normal movement outside dash and sync.";

static std::string capture(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    PlayerState& state, LiveResources& live, bool allowDash = false, bool readTraversalMotion = false) {
    if (!gameplayVisible(memory, base, kProfile11)) return "Resume gameplay first.";
    const auto runtime = readPracticeRuntime(memory, base, &kProfile11);
    if (!runtime) return runtime.error;
    if (runtime.level.rfind("game/sp/", 0) != 0) return "Only main campaign missions are supported.";
    auto& life = state.life;
    life.level = readLevelIdentity(memory, base, kProfile11);
    life.user = runtime.user;
    life.record = runtime.record;
    life.campaignSlot = runtime.slot;
    if (!life.level || life.level.map != runtime.map || life.level.name != runtime.level ||
        !findPlayer(memory, life) || !samePlayer(memory, base, life)) return "Player identity unavailable.";
    const auto player = life.player;
    auto movement = playerMotion(memory, player);
#if defined(LABPLUS_STATE_MODULE)
    // The last scene can still own pending effects when locomotion is
    // already normal. This also covers a new request during that gap.
    if (sync_detail::layout(lookup)) {
        uintptr_t recent = 0;
        uint8_t working = 0;
        if (!memory.get(player + 0x7738, recent) ||
            (recent && (!event_detail::readableRange(recent, 0x2ce0) ||
                !memory.get(recent + 0x27e8, working)))) return "Sync owner unavailable.";
        if (working) return motionUnavailable;
    }
    // PM_EXPLICIT is also used by scripted sequences. Only admit a
    // corroborated traversal for read-only capture, never for placement.
    if (readTraversalMotion && movement == PlayerMotion::Unavailable &&
        playerMotion(memory, player, 6) == PlayerMotion::Normal && sync_detail::layout(lookup)) {
        const auto now = readGameTimerClock(memory, base, kProfile11, life.level, flame);
        if (!now.valid) return motionUnavailable;
        auto move = traversal::sample(memory, player, now.ticks, lookup,
            [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); });
        if (!move.frame) return motionUnavailable;
        state.traversal = std::move(move.frame);
        movement = PlayerMotion::Normal;
    }
#else
    (void)readTraversalMotion;
#endif
    if (movement == PlayerMotion::Unavailable || (movement == PlayerMotion::Dashing && !allowDash))
        return motionUnavailable;
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!clock.valid) return clock.detail;
    state.tick = clock.ticks;
    const auto inventory = readTimerInventory(memory, player, lookup);
    if (!inventory.known) return "Inventory unavailable.";
    if (!readAmmo(memory, base, lookup, inventory, state, live)) return "Ammo identity or capacity unavailable.";
    if (!readAbilities(memory, base, lookup, inventory, state, live, allowDash) ||
        (movement == PlayerMotion::Dashing && !live.dashActive))
        return "Dash, Blood Punch or Crucible unavailable. Finish the ability action first.";
    const auto ownership = readEquipmentOwnership(memory, player, inventory, lookup);
    for (size_t i = 0; i < ownership.size(); ++i) {
        if (ownership[i].state != "not_acquired" && ownership[i].state != "owned")
            return "Cannot verify equipment ownership.";
        state.equipment[i].owned = ownership[i].state == "owned";
    }
    state.support.emplace();
    if (!memory.get(player + motion + 12, state.origin) || !memory.get(player + physics + 0x3f10, state.angles) ||
        !memory.get(player + physics + 0x3cc0, state.shape) || !memory.get(player + health + 20, state.maxHealth) ||
        !memory.get(player + health + 108, state.maxArmor) ||
        !visitScalars(state, [&](uint32_t offset, auto& value) { return memory.get(player + offset, value); }) ||
        !state.valid()) return "Invalid movement, health or equipment values.";
    // The engine adds transient roll to physics.viewAngles. Keep the
    // observed roll in DEV slots. setviewpos accepts only yaw and pitch.
#if !defined(LABPLUS_STATE_MODULE)
    if (std::abs(state.angles.z) > .25f) return "Invalid movement, health or equipment values.";
#endif
    const auto after = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!after.valid || after.ticks != state.tick || !samePlayer(memory, base, life))
        return "Simulation changed during capture.";
    return {};
}

static bool writableScalar(uintptr_t address, size_t size) {
    MEMORY_BASIC_INFORMATION region{};
    return VirtualQuery(reinterpret_cast<const void*>(address), &region, sizeof(region)) == sizeof(region) &&
        region.State == MEM_COMMIT && region.Type == MEM_PRIVATE && region.Protect == PAGE_READWRITE &&
        address + size <= reinterpret_cast<uintptr_t>(region.BaseAddress) + region.RegionSize;
}

static bool writeScalar(uintptr_t address, const void* input, size_t size) {
    __try {
        std::memcpy(reinterpret_cast<void*>(address), input, size);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Retail 1.1 enqueues transition 2 (dash -> normal) at the natural
// time limit. Request the same transition once. The engine owns its exit
// callback, pending Havok queries, view effects and both active flags.
static bool requestDashExit(const WallMemory& memory, uintptr_t base, uintptr_t ability) {
    auto same = [&](uintptr_t address, auto expected) {
        decltype(expected) actual{};
        return memory.get(address, actual) && actual == expected;
    };
    uintptr_t machine = 0, states = 0, transitions = 0;
    int pending = -1;
    constexpr int exitRequest = 2;
    constexpr uint32_t dashToNormal = 0x02020001;
    if (!ability || !same(ability + 0x118, uint8_t{1}) || !memory.get(ability + 0x110, machine) ||
        !machine || machine % 8 || !same(machine + 88, ability) || !same(machine, uint8_t{0}) ||
        !same(machine + 8, 2) || !same(machine + 12, 2) ||
        !memory.get(machine + 24 + 2 * 8, states) || !states ||
        !same(states + 8, base + dashService) || !same(states + 16, base + dashExit) ||
        !memory.get(machine + 64, transitions) || !transitions ||
        !same(machine + 72, 10) || !same(machine + 76, 16) ||
        !same(transitions + 2 * 4, dashToNormal) || !same(ability + 0x110, machine) ||
        !memory.get(machine + 20, pending)) return false;
    if (pending == exitRequest) return true;
    if (pending != -1 || !writableScalar(machine + 20, sizeof(int))) return false;
    auto* request = reinterpret_cast<volatile LONG*>(machine + 20);
    const auto previous = InterlockedCompareExchange(request, exitRequest, -1);
    return (previous == -1 || previous == exitRequest) && same(machine + 20, exitRequest);
}

static bool hudExecutable(uintptr_t base, const void* entry) {
    MEMORY_BASIC_INFORMATION region{};
    return VirtualQuery(entry, &region, sizeof(region)) == sizeof(region) &&
        region.Type == MEM_IMAGE && region.State == MEM_COMMIT &&
        region.AllocationBase == reinterpret_cast<void*>(base) &&
        (region.Protect == PAGE_EXECUTE_READ || region.Protect == PAGE_EXECUTE_WRITECOPY);
}

constexpr uint32_t replacePrimary = 0x1738b90;
static bool selectionCodeMatches(const WallMemory& memory, uintptr_t base) {
    // ReplacePrimaryWeaponSlot, its (player, weapon) call site and the
    // declaration resolver. Never call this through a saved item pointer.
    return playerCodeMatches(memory, base + replacePrimary, 927, 0xdf29f0b5ddadf05bull) &&
        playerCodeMatches(memory, base + 0x1739fca, 11, 0xa820925bbe11b059ull) &&
        playerCodeMatches(memory, base + 0x19866a0, 82, 0xf9caa068c363bf3full) &&
        playerCodeMatches(memory, base + 0x173c440, 1072, 0xec461bc799ef636dull) &&
        playerCodeMatches(memory, base + 0x1656cc0, 421, 0x16c1250663df39c5ull);
}

static std::optional<WeaponRoster> readWeapons(const WallMemory& memory, uintptr_t base,
    uintptr_t player, const TimerInventorySnapshot& inventory, const GraphLookup& lookup) {
    if (!player || !inventory.known) return {};
    WeaponRoster roster;
    for (const auto& item : inventory.items) {
        if (!item.mapAllowed || item.count <= 0 || item.owner != player) continue;
        uintptr_t vtable = 0;
        if (!memory.get(item.address, vtable)) return {};
        if (!inventoryWeaponClass(readEntityClass(memory, vtable, base, kProfile11), lookup)) continue;
        LocalWeapon weapon{item.token, item.address};
        int mode = -1;
        uintptr_t charged = 0, mod = 0;
        if (!memory.get(item.address + 0x48, weapon.slot) || !memory.get(item.address + 0x19d0, mode) ||
            !memory.get(item.address + 0x120, charged) || !memory.get(item.address + 0x3318, mod)) return {};
        const auto decl = charged ? charged : (mod ? mod : item.decl);
        uint8_t slotted = 0, selectable = 0, remembered = 0;
        if (!decl || !memory.get(decl + 0xb41, slotted) || !memory.get(decl + 0xb42, selectable) ||
            !memory.get(decl + 0xb44, remembered)) return {};
        weapon.regular = mode == 0 && !charged && slotted == 1 && selectable == 1 && remembered == 1;
        if (!roster.add(weapon)) return {};
    }
    if (!roster.selected.valid()) return {};
    return roster;
}

static std::optional<bool> requestPrimary(uintptr_t base, uintptr_t player, uintptr_t target) {
    using Replace = bool (*)(void*, void*);
    if (!hudExecutable(base, reinterpret_cast<void*>(base + replacePrimary))) return false;
    __try {
        return reinterpret_cast<Replace>(base + replacePrimary)(
            reinterpret_cast<void*>(player), reinterpret_cast<void*>(target));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

static bool markInstantSelection(const WallMemory& memory, uintptr_t player) {
    // Atomically claim the one request just queued by ReplacePrimary. The
    // slot (low word) must be 0 and the instant flag (high word) must be 0.
    const auto at = player + 0x6488;
    if (!player || at % 8 || !writableScalar(at, 8)) return false;
    constexpr LONG64 instant = LONG64{1} << 32;
    auto* pair = reinterpret_cast<volatile LONG64*>(at);
    LONG64 readBack = 0;
    return InterlockedCompareExchange64(pair, instant, 0) == 0 &&
        memory.get(at, readBack) && readBack == instant;
}

constexpr uint32_t setQuickSlot = 0x195e9a0, resetHands = 0x1654af0, dispatchHandsReset = 0x1653720;
static bool resetCodeMatches(const WallMemory& memory, uintptr_t base) {
    // All of SetQuickSlot, the reset dispatcher (argument order) and Reset.
    return playerCodeMatches(memory, base + setQuickSlot, 114, 0xdc89d2e950810c81ull) &&
        playerCodeMatches(memory, base + dispatchHandsReset, 93, 0x2a92de7c023d053dull) &&
        playerCodeMatches(memory, base + resetHands, 1024, 0x64e0e92f24028505ull) &&
        playerCodeMatches(memory, base + resetHands + 1024, 1024, 0x308b2631eca3315dull) &&
        playerCodeMatches(memory, base + resetHands + 2048, 434, 0x071d890f4eebcfeaull);
}

static bool assignQuickSlot(uintptr_t base, uintptr_t item, int slot) {
    using Set = void (*)(void*, int);
    __try {
        reinterpret_cast<Set>(base + setQuickSlot)(reinterpret_cast<void*>(item), slot);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool resetHandsToPrimary(uintptr_t base, uintptr_t player, uintptr_t declaration = 0) {
    // The dispatcher forwards resetToIdle, forceResetAnimWeb, useLastWeapon,
    // useWeapon, useBringup, introBringup. A null declaration uses primary.
    using Reset = void (*)(void*, bool, bool, bool, void*, bool, bool);
    __try {
        reinterpret_cast<Reset>(base + resetHands)(reinterpret_cast<void*>(player + hands),
            true, true, false, reinterpret_cast<void*>(declaration), false, false);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static SelectionResult interruptSwitch(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const WeaponRoster& roster, const WeaponSelection& saved, std::optional<int16_t> idleNode) {
    const auto player = current.life.player;
    const auto changes = quickChanges(roster, saved);
    const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
    if (!changes || !clock.valid || clock.ticks != current.tick || !labAppAvailable() ||
        !samePlayer(memory, base, current.life) || !ordinaryGameplay(memory, player) ||
        !gameplayVisible(memory, base, kProfile11) || !resetLayoutMatches(lookup) ||
        !resetCodeMatches(memory, base) || !hudExecutable(base, reinterpret_cast<void*>(base + resetHands)) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + setQuickSlot))) return SelectionResult::Unavailable;
    for (const auto& change : *changes) {
        if (!writableScalar(change.item + 0x48, sizeof(int))) return SelectionResult::Unavailable;
    }
    const auto changed = applyQuickChanges(*changes, [&](uintptr_t address, int expected) {
        int value = -2;
        return memory.get(address + 0x48, value) && value == expected;
    }, [&](uintptr_t address, int slot) { return assignQuickSlot(base, address, slot); });
    if (changed == WriteResult::Uncertain) return SelectionResult::Uncertain;
    if (changed != WriteResult::Confirmed) return SelectionResult::Refused;
    if (!resetHandsToPrimary(base, player)) return SelectionResult::Uncertain;
    const auto after = sampleHandPhase(memory, player, current.tick);
    const auto weapons = readWeapons(memory, base, player, readTimerInventory(memory, player, lookup), lookup);
    if (!after || !weapons || weapons->selected.primary != saved.primary ||
        weapons->selected.previous != saved.previous || after->held != saved.primary ||
        after->queued || after->switching || after->pathSize || after->pathIndex != -1 ||
        (idleNode && after->node != *idleNode)) return SelectionResult::Uncertain;
    return SelectionResult::Reset;
}

static SelectionResult restoreSelection(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const WeaponSelection& saved, const std::optional<HandPhase>& source) {
    const auto player = current.life.player;
    if (!selectionLayoutMatches(lookup) || !selectionCodeMatches(memory, base)) return SelectionResult::Unavailable;
    auto phase = sampleHandPhase(memory, player, current.tick);
    const auto roster = readWeapons(memory, base, player, readTimerInventory(memory, player, lookup), lookup);
    if (!phase || !roster) return SelectionResult::Unavailable;
    if (resetLayoutMatches(lookup) && switchInProgress(memory, player, current.tick, *roster, *phase)) {
        const auto idleNode = savedIdle(saved, source) ? std::optional<int16_t>(source->node) : std::nullopt;
        return interruptSwitch(memory, base, lookup, current, *roster, saved, idleNode);
    }
    if (phase->pathIndex == 2 && clipLayoutMatches(lookup)) {
        phase->clips = sampleHandClips(memory, player, current.tick, [&](uintptr_t animation) {
            return timerResourceName(memory, animation, lookup);
        });
    }
    const auto ready = selectionReady(memory, player, current.tick, *roster, *phase, true) &&
        (player + 0x6488) % 8 == 0 && writableScalar(player + 0x6488, 8);
#if defined(LABPLUS_STATE_MODULE)
    // An asynchronous selection creates a second transition after the
    // action timers have been applied. Finish a stable switch in this
    // callback with the same verified engine reset used during a switch.
    const auto equipped = player + 0x3458 + 2 * 32;
    uintptr_t visible = 0;
    uint32_t held = 0;
    uint8_t busy = 1;
    if (ready && source && source->held == saved.primary && saved.primary != roster->selected.primary &&
        !source->queued && !source->switching && source->clips && !source->clips->interrupted &&
        !phase->switching && !phase->queued && phase->pathSize == 0 && phase->pathIndex == -1 &&
        resetLayoutMatches(lookup) && memory.get(equipped, held) && held == phase->held &&
        memory.get(equipped + 8, visible) && visible == roster->resolve(held) &&
        memory.get(player + hands + 0x8c85, busy) && !busy) {
        const auto result = interruptSwitch(memory, base, lookup, current, *roster, saved, {});
        if (result != SelectionResult::Unavailable) return result;
    }
#endif
    auto request = [&](uintptr_t target) -> std::optional<bool> {
        const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
        if (!labAppAvailable() || !clock.valid || clock.ticks != current.tick || !samePlayer(memory, base, current.life) ||
            !ordinaryGameplay(memory, player) || !gameplayVisible(memory, base, kProfile11)) return false;
        return requestPrimary(base, player, target);
    };
    auto confirm = [&](uintptr_t target) {
        int pending = -1;
        const auto after = readWeapons(memory, base, player, readTimerInventory(memory, player, lookup), lookup);
        return after && after->selected.primary == saved.primary && after->resolve(saved.primary) == target &&
            memory.get(player + 0x6488, pending) && pending == 0;
    };
    return choosePrimary(*roster, saved, ready, request, confirm, [&] {
        return markInstantSelection(memory, player);
    });
}

static const char* selectionMessage(SelectionResult result) {
    switch (result) {
    case SelectionResult::Reset: return " Interrupted switch, primary verified.";
    case SelectionResult::Current: return " Primary already selected.";
    case SelectionResult::Instant: return " Instant selection pending verification.";
    case SelectionResult::Refused: return " Primary switch refused.";
    case SelectionResult::Uncertain: return " Primary switch unconfirmed.";
    default: return " Primary switch skipped.";
    }
}

static bool redrawCounter(uintptr_t base, uint32_t redraw, uintptr_t display) {
    const auto entry = reinterpret_cast<const void*>(base + redraw);
    if (!hudExecutable(base, entry)) return false;
    using Draw = void (*)(void*);
    __try {
        reinterpret_cast<Draw>(base + redraw)(reinterpret_cast<void*>(display));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool collectVitals(const WallMemory& memory, uintptr_t base, const HudElements& elements,
    const PlayerState& target, HudVitals& vitals) {
    if (!elements.vitals || !elements.count) return false;
    auto clear = [&](uintptr_t at) {
        uint8_t flag = 1;
        return memory.get(at, flag) && !flag;
    };
    for (size_t i = 0; i <= elements.count; ++i) {
        const bool main = i == elements.count;
        const auto object = main ? elements.vitals : elements.warnings[i];
        uintptr_t vt = 0, swf = 0, sprite = 0;
        if (!memory.get(object, vt) || vt != base + (main ? 0x28ee5b0 : 0x28eeb18) ||
            !memory.get(object + 16, swf) || !swf || !memory.get(swf + 0x4d0, sprite) || !sprite) return false;
        if (main) {
            if (!clear(object + 0x110) || !clear(object + 0x190) || !clear(object + 0x29d)) return false;
        } else if (!clear(object + 0x148)) return false;
        float maxHealth = 0, maxArmor = 0;
        HudVitals::Reading reading{object, main};
        if (!memory.get(object + (main ? 0xf8 : 0xfc), maxHealth) ||
            !memory.get(object + (main ? 0x178 : 0x10c), maxArmor) ||
            !memory.get(reading.healthAt(), reading.health) || !memory.get(reading.armorAt(), reading.armor) ||
            !vitals.add(reading, maxHealth, maxArmor, target)) return false;
    }
    return true;
}

static bool redrawVitals(uintptr_t base, uintptr_t object, bool main, int healthValue, int armorValue) {
    const auto entry = reinterpret_cast<const void*>(base + (main ? barsRedraw : warningRedraw));
    if (!hudExecutable(base, entry)) return false;
    using Bars = void (*)(void*, int, int, bool);
    using Warning = void (*)(void*);
    __try {
        // Force both bars with matching endpoints to avoid a pickup animation.
        if (main) reinterpret_cast<Bars>(base + barsRedraw)(reinterpret_cast<void*>(object), healthValue, armorValue, true);
        else reinterpret_cast<Warning>(base + warningRedraw)(reinterpret_cast<void*>(object));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool syncVitals(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& target, const HudElements& elements, const PlayerStateServices& services) {
    HudVitals vitals;
    if (!vitalLayoutMatches(lookup) || !vitalCodeMatches(memory, base) ||
        !collectVitals(memory, base, elements, target, vitals) || !labAppAvailable() ||
        !samePlayer(memory, base, target.life) || !gameplayVisible(memory, base, kProfile11) ||
        !ordinaryGameplay(memory, target.life.player)) return false;
    const bool synced = vitals.sync([&](uintptr_t address, float expected) {
        float value = 0;
        return writableScalar(address, sizeof(value)) && memory.get(address, value) && value == expected;
    }, [&](uintptr_t address, float value) {
        return writeScalar(address, &value, sizeof(value));
    }, [&](uintptr_t object, bool main) {
        return redrawVitals(base, object, main, int(std::ceil(vitals.health)), int(std::ceil(vitals.armor)));
    });
    char line[160];
    sprintf_s(line, "Player state: health HUD %s, %zu elements, HP %.2f armor %.2f",
        synced ? "confirmed" : "unconfirmed", vitals.count, vitals.health, vitals.armor);
    services.log(line);
    return synced;
}

static int selectedGrenade(const WallMemory& memory, uintptr_t player, uintptr_t definition, uintptr_t display) {
    int index = -1, kind = -1, count = 0, capacity = 0;
    uintptr_t list = 0, selected = 0, shown = 0;
    if (!memory.get(player + equipment, index) || index < 0 ||
        !memory.get(definition + 0x838, list) || !list || !memory.get(definition + 0x840, count) ||
        !memory.get(definition + 0x844, capacity) || index >= count || count > capacity || capacity > 256 ||
        !memory.get(list + index * 16, selected) || !memory.get(list + index * 16 + 12, kind) ||
        !memory.get(display + 0x168, shown)) return -1;
    return grenadeKind(shown, selected, kind);
}

static bool collectMeters(const WallMemory& memory, const PlayerState& target, const LiveResources& live,
    const TimerInventorySnapshot& inventory, uintptr_t display, HudMeters& meters) {
    uintptr_t definition = 0;
    if (!memory.get(live.player + 0x2d308, definition) || !definition) return false;
    bool complete = true;
    auto cooldown = [&](int kind) {
        if (kind < 0 || !target.equipment[kind].owned) return false;
        const auto at = display + (kind == 2 ? 0x190 : 0x170);
        Meter previous;
        int maximum = 0, flameMs = 0;
        if (!memory.get(at, previous.start) || !memory.get(at + 8, previous.end) ||
            !memory.get(at + 16, previous.uses) || !memory.get(at + 20, maximum) ||
            (kind == 2 && !memory.get(definition + 0x82c, flameMs))) return false;
        const auto next = equipmentMeter(target, kind, maximum, flameMs);
        return next && meters.cooldown(kind, previous, *next);
    };
    if (target.equipment[0].owned || target.equipment[1].owned)
        complete = cooldown(selectedGrenade(memory, live.player, definition, display));
    if (target.equipment[2].owned && !cooldown(2)) complete = false;

    // The Crucible uses idJudgementMeter even if the named ammo slot is 1/1.
    if (target.abilities && target.abilities->crucible) {
        const auto& sword = *target.abilities->crucible;
        float actual = 0;
        int shown = 0, maximum = 0;
        if (!memory.get(live.player + judgement + 8, actual) || actual != sword.current ||
            !memory.get(display + 0x160, shown) || !memory.get(display + 0x164, maximum) ||
            !meters.sword(shown, maximum, sword)) complete = false;
    }
    for (size_t i = 0; i < live.pools.size(); ++i) {
        const auto& item = live.pools[i];
        if (target.ammo[i].pool != "fuel") continue;
        int type = -1, actual = 0, shown = 0, maximum = 0;
        uintptr_t weapon = 0;
        if (!memory.get(item.decl + 0x3e4, type) || type != 4 ||
            !memory.get(live.player + 0x3b2e8, weapon)) return false;
        const auto ownership = timerItemOwnership(inventory, weapon, live.player);
        if (ownership.state == "not_acquired") continue;
        if (ownership.state != "owned" || !memory.get(display + 0x150, shown) ||
            !memory.get(display + 0x154, maximum) || !memory.get(item.address + 0x40, actual) ||
            actual != target.ammo[i].count || !meters.fuel(shown, maximum, target.ammo[i])) complete = false;
    }
    return complete;
}

static bool syncMeters(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& target, const LiveResources& live, uintptr_t display, const PlayerStateServices& services) {
    if (!meterCodeMatches(memory, base) || !live.bound(memory, target)) return false;
    const auto inventory = readTimerInventory(memory, live.player, lookup);
    if (!inventory.known) return false;
    HudMeters meters;
    int flags = 0;
    const bool complete = collectMeters(memory, target, live, inventory, display, meters);
    if (!memory.get(display + 0xf8, flags) || !labAppAvailable() || !samePlayer(memory, base, target.life) ||
        !gameplayVisible(memory, base, kProfile11) || !ordinaryGameplay(memory, live.player)) return false;
    const bool synced = meters.sync(flags, [&](uint32_t offset, auto expected) {
        decltype(expected) actual{};
        return writableScalar(display + offset, sizeof(actual)) &&
            memory.get(display + offset, actual) && actual == expected;
    }, [&](uint32_t offset, auto value) {
        return writeScalar(display + offset, &value, sizeof(value));
    });
    char line[160];
    sprintf_s(line, "Player state: equipment HUD %s, grenade=%d flame=%d fuel=%d crucible=%d",
        synced && complete ? "confirmed" : "unconfirmed", meters.mask & 1, (meters.mask >> 1) & 1,
        (meters.mask >> 2) & 1, (meters.mask >> 3) & 1);
    services.log(line);
    return synced && complete;
}

constexpr uint32_t bloodPunchRedraw = 0x12ad9d0;

static bool abilityHudMatches(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup) {
    constexpr auto dash = "idHUD_Dash";
    constexpr auto punch = "idHUD_BloodPunch";
    return lookup(dash).parent == "idHUDElement" && lookup(punch).parent == "idHUDElement" &&
        hudField(lookup, dash, "numPips", "int", 0xf8, 4) &&
        hudField(lookup, dash, "dashCurrent", "float", 0x100, 4) &&
        hudField(lookup, dash, "rechargeCurrent", "float", 0x104, 4) &&
        hudField(lookup, punch, "currentCharge", "float", 0xf8, 4) &&
        hudField(lookup, punch, "maxCharge", "float", 0xfc, 4) &&
        playerCodeMatches(memory, base + 0x12b6330, 20, 0x4ed2a04125624d9aull) &&
        playerCodeMatches(memory, base + 0x12ad870, 27, 0x8c68937c52a21fc3ull) &&
        playerCodeMatches(memory, base + bloodPunchRedraw, 452, 0x394567656f127e4aull);
}

static bool syncAbilityHud(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& target, const HudElements& elements, const LiveResources& live) {
    if (!target.abilities || (!target.abilities->dash && !target.abilities->punch)) return true;
    const auto& a = *target.abilities;
    if (!abilityHudMatches(memory, base, lookup) || !live.abilitiesBound(memory, a) ||
        !labAppAvailable() || !samePlayer(memory, base, target.life) ||
        !gameplayVisible(memory, base, kProfile11) || !ordinaryGameplay(memory, live.player)) return false;
    auto ready = [&](uintptr_t element, uintptr_t expected) {
        uintptr_t vt = 0, swf = 0, sprite = 0;
        return element && memory.get(element, vt) && vt == base + expected &&
            memory.get(element + 16, swf) && swf && memory.get(swf + 0x4d0, sprite) && sprite;
    };
    auto set = [&](uintptr_t at, float before, float after) {
        float value = 0;
        if (!std::isfinite(before) || !writableScalar(at, sizeof(float)) ||
            !memory.get(at, value) || value != before) return false;
        return before == after || (writeScalar(at, &after, sizeof(after)) && memory.get(at, value) && value == after);
    };
    // Dash draws every frame from the two values supplied by the dashboard.
    auto syncDash = [&] {
        if (!a.dash) return true;
        const auto display = elements.dash;
        const auto& d = *a.dash;
        int pips = 0;
        float old = 0, oldBar = 0;
        if (!ready(display, 0x28ed280) || !memory.get(display + 0xf8, pips) || pips != d.pips ||
            !memory.get(display + 0x100, old) || !memory.get(display + 0x104, oldBar) ||
            !set(display + 0x100, old, d.current)) return false;
        if (set(display + 0x104, oldBar, d.barValue())) return true;
        set(display + 0x100, d.current, old);
        return false;
    };
    auto syncPunch = [&] {
        if (!a.punch) return true;
        const auto display = elements.punch;
        float max = 0, old = 0;
        if (!ready(display, 0x28ea6b0) || !memory.get(display + 0xfc, max) ||
            !(max >= 1 && max <= 2 && a.punch->charge <= max) ||
            !memory.get(display + 0xf8, old) || !set(display + 0xf8, old, a.punch->charge)) return false;
        return old == a.punch->charge || redrawCounter(base, bloodPunchRedraw, display);
    };
    const bool dashOk = syncDash();
    return syncPunch() && dashOk;
}

static bool syncAmmoHud(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, const LiveResources& live, const HudElements& elements,
    const PlayerStateServices& services) {
    HudCounts hud;
    if (!collectHud(memory, base, lookup, saved, live, elements, hud) ||
        !labAppAvailable() || !samePlayer(memory, base, saved.life) ||
        !gameplayVisible(memory, base, kProfile11) || !ordinaryGameplay(memory, live.player)) return false;
    const auto synced = hud.sync([&](uintptr_t address, int expected) {
        int value = 0;
        return writableScalar(address, sizeof(value)) && memory.get(address, value) && value == expected;
    }, [&](uintptr_t address, int value) {
        return writeScalar(address, &value, sizeof(value));
    }, [&](uintptr_t display) {
        return redrawCounter(base, ammoRedraw, display);
    });
    char line[160];
    sprintf_s(line, "Player state: ammo HUD %s, %zu counters, target %d",
        synced ? "confirmed" : "unconfirmed", hud.count, hud.amount);
    services.log(line);
    return synced;
}

// The first callback can still see the previous weapon's HUD declaration.
// Rebind only to the current local inventory after the engine has equipped
// the requested item. Never reapply saved ammo or undo a shot on this step.
static bool refreshEquippedHud(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, const PlayerStateServices& services) {
    if (!saved.selection || !selectionLayoutMatches(lookup) || !hudLayoutMatches(lookup) ||
        !samePlayer(memory, base, saved.life) || !services.idle()) return false;
    const auto player = saved.life.player;
    uint32_t token = 0;
    if (!memory.get(player + rightItem, token) || token != saved.selection->primary) return false;
    PlayerState now;
    now.life = saved.life;
    LiveResources live;
    HudElements elements;
    const auto inventory = readTimerInventory(memory, player, lookup);
    return inventory.known && readAmmo(memory, base, lookup, inventory, now, live) && !now.ammo.empty() &&
        findHud(memory, base, player, elements) && syncAmmoHud(memory, base, lookup, now, live, elements, services);
}

// Resolve the live body again after each engine call sequence. A failed
// readback stops the batch. Never retry a potentially submitted teleport.
static bool restoreActorMotion(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const ActorPlan& plan, const PlayerStateServices& services,
    PlayerStateSession& session, std::string& scope) {
    if (plan.moves.empty()) {
        if (plan.motionUnavailable) scope += "AI motion unavailable for " + std::to_string(plan.motionUnavailable) + ". ";
        return true;
    }
    const auto& level = current.life.level;
    const ActorHealthBindings actors{memory, level, base};
    bool motionReady = ordinaryGameplay(memory, current.life.player);
#if defined(LABPLUS_STATE_MODULE)
    if (!motionReady && current.traversal && current.traversal->releaseKind())
        motionReady = playerMotion(memory, current.life.player, 6) == PlayerMotion::Normal &&
            traversal::pose_detail::current(memory, lookup, current.life.player, *current.traversal);
#endif
    const bool ready = actorMotionLayoutMatches(lookup) &&
        actorMotionCodeMatches(memory, base) && samePlayer(memory, base, current.life) &&
        labAppAvailable() && motionReady && gameplayVisible(memory, base, kProfile11);
    const auto slot = ready ? actorQueueIndex(memory, base) : -1;
    if (slot < 0) {
        services.log(ready ? "Player motion: unknown worker." : "Player motion: AI physics context unavailable.");
        scope += "AI motion unavailable. ";
        return true;
    }
    size_t submitted = 0;
    for (const auto& move : plan.moves) {
        uintptr_t entity = 0;
        auto resolve = [&](ActorBody& body) {
            return actors.address(move.actor, move.actor.after, &entity) &&
                readActorBody(memory, base, level.map, entity, body);
        };
        ActorBody before, after;
        const auto clock = readGameTimerClock(memory, base, kProfile11, level, flame);
        if (!clock.valid || clock.ticks != current.tick || !resolve(before) ||
            !sameVector(before.origin, move.originBefore) || !sameVector(before.velocity, move.velocityBefore)) continue;
        PhysicsQueue queue;
        uintptr_t activeMap = 0, team = 0;
        uint64_t teamIds = 0;
        int think = 0;
        if (!memory.get(base + 0x6128718, activeMap) || activeMap != level.map ||
            !memory.get(entity + 0x548, teamIds) || !memory.get(entity + 0x550, team) ||
            teamIds != 0x01fffffe01fffffeull || team ||
            !memory.get(entity + 0x628, think) || !(think & 2) ||
            !actorCanTeleport(memory, before) ||
            !readPhysicsQueue(memory, base, before.physics, level.map, slot, queue) ||
            actorQueueIndex(memory, base) != slot) {
            services.log(("Player motion: skipped index=" + std::to_string(move.actor.identity.index) +
                " queue=" + std::to_string(slot) + " think=" + std::to_string(think)).c_str());
            continue;
        }
        if (!submitActorMove(base, before, move) || !resolve(after) || !before.sameBody(after) ||
            !sameVector(after.origin, move.origin) || !sameVector(after.velocity, move.velocity) ||
            (!sameVector(move.originBefore, move.origin) && !reachedActorOrigin(after.physicalOrigin, move.origin))) {
            services.log("Player motion: AI placement readback uncertain. Stopping batch.");
            return false;
        }
        ++submitted;
#if defined(LABPLUS_STATE_MODULE)
        session.actorTrace.actors.push_back({move.actor.identity.index, before.origin});
        int used = 0;
        const int appended = memory.get(queue.queue + 0x808, used) ? used - queue.used : -1;
        char info[320];
        sprintf_s(info, "Player motion: index=%u queue=%d bytes=%d from=(%.3f,%.3f,%.3f) to=(%.3f,%.3f,%.3f) v=(%.3f,%.3f,%.3f) physical=%s",
            move.actor.identity.index, slot, appended, before.origin.x, before.origin.y, before.origin.z, move.origin.x, move.origin.y,
            move.origin.z, move.velocity.x, move.velocity.y, move.velocity.z,
            sameVector(after.physicalOrigin, move.origin) ? "matched" : "pending");
        services.log(info);
#else
        (void)session;
#endif
    }
    scope += "AI motion submitted " + std::to_string(submitted) + ", skipped " +
        std::to_string(plan.motionUnavailable + plan.moves.size() - submitted) + ". ";
    return true;
}

#if defined(LABPLUS_STATE_MODULE)
static std::optional<BladeCharge> readBlade(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    uintptr_t player, const HandPhase& h) {
    if (!bladeLayoutMatches(lookup)) return {};
    const auto inventory = readTimerInventory(memory, player, lookup);
    if (!inventory.known) return {};
    for (const auto& item : inventory.items) {
        if (item.token != h.held || !item.address || !item.decl || !item.mapAllowed || item.count <= 0 ||
            item.owner != player || !item.slot) continue;
        uintptr_t vt = 0;
        if (!memory.get(item.address, vt) || readEntityClass(memory, vt, base, kProfile11) != "idWeapon") return {};
        return sampleBlade(memory, player, item.address, h, [&](uintptr_t resource) {
            return timerResourceName(memory, resource, lookup);
        }, [&] {
            uintptr_t value = 0;
            uint32_t token = 0;
            return memory.get(item.slot, token) && token == item.token &&
                memory.get(item.slot + 8, value) && value == item.address &&
                memory.get(item.address, value) && value == vt &&
                memory.get(item.address + 0x38, value) && value == item.decl &&
                memory.get(item.address + 0xb0, value) && value == player;
        });
    }
    return {};
}

static bool idleCodeMatches(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup) {
    return idleLayoutMatches(lookup) &&
        playerCodeMatches(memory, base + aiWebGetter, 27, 0x266d8b28039b7ad5ull) &&
        playerCodeMatches(memory, base + 0x5f5390, 288, 0xbe03d2fb2d207cf1ull) &&
        playerCodeMatches(memory, base + 0x5ee550, 304, 0x2cc3b920c0dee1f8ull) &&
        playerCodeMatches(memory, base + 0x5f7ba0, 118, 0x9c380b571f7bd797ull);
}

static bool exchangeGameClock(uintptr_t address, int64_t before, int64_t after) {
    __try {
        return InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(address), after, before) == before;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static uintptr_t idleActor(const ActorHealthBindings& actors, const PlayerState& saved, uint32_t index) {
    if (!saved.world) return 0;
    const auto& items = saved.world->details;
    auto d = std::lower_bound(items.begin(), items.end(), index,
        [](const WorldDetail& x, uint32_t i) { return x.index < i; });
    const auto* id = worldObject(*saved.world, index);
    uintptr_t entity = 0;
    if (!id || d == items.end() || d->index != index || d->kind != WorldKind::Actor ||
        d->state || d->flags != aiMotionFlags ||
        !actors.address({*id, d->time, d->health, d->health}, d->health, &entity)) return 0;
    return entity;
}

static WriteResult applyIdlePlan(const WallMemory& memory, uintptr_t base, const PlayerLifetime& life,
    const IdlePlan& plan, const PlayerStateServices& services) {
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!clock.valid || clock.ticks != plan.check.tick || !samePlayer(memory, base, life) ||
        !labAppAvailable() || !ordinaryGameplay(memory, life.player) || !gameplayVisible(memory, base, kProfile11))
        return WriteResult::Refused;
    const auto write = applyIdleClocks(plan, [&](uintptr_t at, int64_t expected) {
        int64_t value = 0;
        return writableScalar(at, sizeof(value)) && memory.get(at, value) && value == expected;
    }, exchangeGameClock);
    const auto& c = plan.check;
    services.log(("Player phase: index=" + std::to_string(c.actor.index) + " held=" + std::to_string(c.held) +
        " node=" + std::to_string(c.node) + " clocks=" + std::to_string(plan.clocks.size()) +
        " age=" + std::to_string(c.tick - c.start) + " result=" +
        (write == WriteResult::Confirmed ? "matched" : write == WriteResult::Refused ? "skipped" :
         write == WriteResult::RolledBack ? "rollback" : "uncertain")).c_str());
    return write;
}


static bool exchangeWindup(const WindupEdit& x, int64_t before, int64_t after) {
    if (x.width == 8) return exchangeGameClock(x.at, before, after);
    __try {
        return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(x.at), LONG(after), LONG(before)) ==
            LONG(before);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static bool windupServices(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup) {
    return windupLayoutMatches(lookup) && idleCodeMatches(memory, base, lookup) &&
        playerCodeMatches(memory, base + 0x5eed00, 256, 0x3a5099cf42ccc96full) &&
        playerCodeMatches(memory, base + 0x5ef840, 256, 0xa38ba4ddaefc6280ull) &&
        playerCodeMatches(memory, base + 0x199d7e0, 128, 0x2d87b41fbd2e0626ull);
}

// A resting snapshot is also a transition target when the selected item
// did not change. Resolve the equipped owner for both paths, including a
// live secondary mode which is deliberately not selectable via quick slots.
static SelectionResult resetEquipped(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const PlayerState& saved, const PlayerStateServices& services) {
    const auto& life = current.life;
    const auto p = life.player;
    const auto h = p + hands;
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) actual{};
        return memory.get(at, actual) && actual == expected;
    };
    const auto live = sampleHandPhase(memory, p, current.tick);
    if (!live || !saved.handPhase || !saved.selection || live->queued || live->switching ||
        live->held != saved.handPhase->held || live->held != saved.selection->primary ||
        live->updated != current.tick || !handSubwebLayoutMatches(lookup) ||
        !sameHandSubweb(memory, h + 0xfa8, live->node, saved.handPhase->node)) return SelectionResult::Current;
    uintptr_t weapon = 0;
    const auto equipped = p + 0x3458 + 2 * 32;
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!memory.get(p + rightItem + 8, weapon) || !weapon ||
        !same(weapon + 0xb0, p) || !same(weapon + 0x48, 0) || !same(weapon + 0x120, uintptr_t{}) ||
        !same(equipped, live->held) || !same(equipped + 8, weapon) || !same(h + 0x8850, uintptr_t{}) ||
        !same(h + 0x8860, uintptr_t{}) || !same(h + 0x8c85, uint8_t{}) || !same(p + 0x6470, uintptr_t{}) ||
        !same(p + 0x6488, -1) || !same(p + 0x648c, 0) || !same(p + 0x64d8, int64_t{-1}) ||
        !resetCodeMatches(memory, base) || !hudExecutable(base, reinterpret_cast<void*>(base + resetHands)) ||
        !clock.valid || clock.ticks != current.tick || !samePlayer(memory, base, life) ||
        !ordinaryGameplay(memory, p) || !gameplayVisible(memory, base, kProfile11) || !labAppAvailable()) {
        services.log("Player join: reset withheld.");
        return SelectionResult::Current;
    }
    if (!resetHandsToPrimary(base, p)) return SelectionResult::Uncertain;
    const auto after = sampleHandPhase(memory, p, current.tick);
    services.log(("Player join: reset node=" + std::to_string(live->node) +
        " to=" + std::to_string(after ? after->node : -1)).c_str());
    if (!after || after->held != saved.selection->primary || after->switching || after->queued ||
        !same(p + rightItem + 8, weapon) || !same(weapon + 0x48, 0) || !samePlayer(memory, base, life))
        return SelectionResult::Uncertain;
    return SelectionResult::Reset;
}

// Clear the previous branch only after the current and saved weapon have
// both been identified as the same equipped Destroyer Blade. No QuickSlot
// changes, event-list edits or repeated release/fire commands.
static SelectionResult interruptCharge(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const PlayerState& saved, const PlayerStateServices& services) {
    const auto p = current.life.player;
    const auto h = p + hands;
    const auto live = sampleHandPhase(memory, p, current.tick);
    if (!live || !saved.handPhase || !saved.selection || !saved.blade ||
        !handSubwebLayoutMatches(lookup) || live->held != saved.handPhase->held || live->queued || live->switching ||
        live->updated != current.tick || live->node == saved.handPhase->previous ||
        !sameHandSubweb(memory, h + 0xfa8, live->node, saved.handPhase->node)) return SelectionResult::Current;
    const auto blade = readBlade(memory, base, lookup, p, *live);
    // Keep an already running charge when the direct seek has its native
    // storage. A new warm-up before its first threshold needs a fresh entry.
    const bool early = live->node == saved.handPhase->node && blade && blade->state == 2 &&
        blade->values.empty() && blade->trigger == 0 && blade->duration < saved.blade->duration;
    if (!early && !staleChargeAction(*live, *saved.handPhase, current.tick)) return SelectionResult::Current;
    if (!blade || blade->token != live->held) return SelectionResult::Current;
    return resetEquipped(memory, base, lookup, current, saved, services);
}

static bool restoreWindup(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const PlayerState& saved, PlayerStateSession& session,
    const PlayerStateServices& services) {
    const auto player = current.life.player;
    if (!saved.blade || !saved.handPhase ||
        (saved.handPhase->node != 148 && !windupSample(*saved.handPhase, *saved.blade)) ||
        !windupServices(memory, base, lookup)) {
        services.log("Player windup: incompatible source or animation services.");
        return true;
    }
    auto live = sampleHandPhase(memory, player, current.tick);
    if (!live || live->node != 138 || live->held != saved.handPhase->held) {
        services.log("Player windup: different action.");
        return true;
    }
    auto resolve = [&](uintptr_t a) { return timerResourceName(memory, a, lookup); };
    live->clips = sampleHandClips(memory, player, current.tick, resolve);
    auto blade = readBlade(memory, base, lookup, player, *live);
    auto plan = blade ? planWindup(memory, player, *saved.handPhase, *saved.blade, *live, *blade, resolve)
        : std::nullopt;
    if (!plan) {
        services.log(("Player windup: incompatible live charge=" + std::to_string(blade ? blade->percent : -1.f) +
            " target=" + std::to_string(saved.blade->percent)).c_str());
        return true;
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
    if (!clock.valid || clock.ticks != current.tick || !samePlayer(memory, base, current.life) ||
        !labAppAvailable() || !ordinaryGameplay(memory, player) || !gameplayVisible(memory, base, kProfile11))
        return true;
    const auto write = applyWindup(*plan, [&](const WindupEdit& x, int64_t expected) {
        int64_t value = 0;
        return writableScalar(x.at, x.width) && memory.read(x.at, &value, x.width) && value == expected;
    }, exchangeWindup);
    if (write == WriteResult::Confirmed) {
        if (saved.handPhase->node == 148) session.bindIdle.start(session.actorTrace.slot, current.tick);
        else session.windup = {session.actorTrace.slot, current.tick, current.tick, plan->priorEvents};
    }
    services.log(("Player windup: before=" + std::to_string(blade->percent) +
        " target=" + std::to_string(saved.blade->percent) + " events=" + std::to_string(plan->priorEvents) +
        " result=" + (write == WriteResult::Confirmed ? "matched" : write == WriteResult::RolledBack ? "rollback" :
            write == WriteResult::Refused ? "skipped" : "uncertain")).c_str());
    return write != WriteResult::Uncertain;
}

static void observeWindup(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    int64_t tick, PlayerStateSession& session, const PlayerStateServices& services) {
    auto& t = session.windup;
    if (!t.slot || tick == t.last) return;
    const auto* saved = session.get(t.slot);
    if (!saved || !saved->blade || !saved->handPhase || tick < t.last ||
        tick - t.tick > int64_t(gameTimerTicksPerSecond) * 2) { t = {}; return; }
    const auto player = saved->life.player;
    const auto web = player + hands + 0xfa8;
    int16_t node = -1;
    int events = -1;
    if (!memory.get(web + 0x4cc, node) ||
        !memory.get(player + hands + 0x2a08 + 0x170 + 8, events) || events < 0 || events > 128) {
        t = {};
        return;
    }
    if (node != 138) {
        services.log(("Player windup: exited at=" + std::to_string(tick - t.tick) +
            " node=" + std::to_string(node)).c_str());
        t = {};
        return;
    }
    if (t.tick == t.last || t.events != events || (t.last - t.tick < 28000 && tick - t.tick >= 28000)) {
        auto phase = sampleHandPhase(memory, player, tick);
        const auto charge = phase ? readBlade(memory, base, lookup, player, *phase) : std::nullopt;
        if (charge && phase && charge->model && charge->model->leaves.size() == 1) {
            phase->clips = sampleHandClips(memory, player, tick,
                [&](uintptr_t a) { return timerResourceName(memory, a, lookup); });
            const auto dt = tick - t.tick;
            const auto expected = saved->blade->duration + dt;
            const auto& item = charge->model->leaves.front();
            const auto age = saved->handPhase->sampled - saved->handPhase->clips->leaves.front().start + dt;
            const bool ok = phase->clips && phase->clips->leaves.size() == 1 &&
                phase->clips->leaves.front().start == item.start && phase->elapsed() == saved->handPhase->elapsed() + dt &&
                std::abs(tick - item.start - age) <= 100 && charge->duration == expected &&
                std::abs(charge->percent - float(expected) / charge->nominal) < .00001f &&
                item.lastEventFrame == phase->clips->leaves.front().lastEventFrame &&
                std::abs(item.lastEventFrame - std::floor(double(age) * item.fps * item.rate /
                    gameTimerTicksPerSecond)) <= 1;
            services.log(("Player windup: step=" + std::to_string(dt) + " charge=" + std::to_string(charge->percent) +
                " frame=" + std::to_string(item.lastEventFrame) + " events=" + std::to_string(events) +
                " values=" + std::to_string(charge->values.size()) + (ok ? " verified" : " changed") +
                " chargeDelta=" + std::to_string(charge->duration - expected) +
                " handDelta=" + std::to_string(phase->elapsed() - saved->handPhase->elapsed() - dt) +
                " itemDelta=" + std::to_string(tick - item.start - age)).c_str());
        } else services.log("Player windup: observation unavailable.");
    }
    t.events = events;
    t.last = tick;
}

static bool restoreAnimations(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const PlayerState& saved, PlayerStateSession& session,
    const PlayerStateServices& services, bool actorsReady, SelectionResult result) {
    if (!idleCodeMatches(memory, base, lookup)) {
        services.log("Player phase: incompatible graph.");
        return true;
    }
    const auto& level = current.life.level;
    const auto player = current.life.player;
    const ActorHealthBindings actors{memory, level, base};
    auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
    auto applyPlan = [&](const IdlePlan& plan) {
        const auto write = applyIdlePlan(memory, base, current.life, plan, services);
        if (write == WriteResult::Confirmed) session.idleChecks.push_back(plan.check);
        return write != WriteResult::Uncertain;
    };
    if (actorsReady && saved.world) {
        for (const auto& a : saved.actorAnimations) {
            if (!idle_detail::eligible(a, saved.world->tick)) continue;
            const auto entity = idleActor(actors, saved, a.index);
            if (!entity) continue;
            const auto* id = worldObject(*saved.world, a.index);
            auto plan = planActorIdle(memory, base, entity, *id, saved.world->tick, a, current.tick, resolve);
            if (plan && idleActor(actors, saved, a.index) == entity && !applyPlan(*plan)) return false;
        }
    }
    if (!saved.handPhase || !saved.selection || saved.handPhase->held != saved.selection->primary) return true;
    const auto& h = *saved.handPhase;
    if ((result == SelectionResult::Instant || result == SelectionResult::Reset) &&
        savedIdle(*saved.selection, saved.handPhase) && idle_detail::eligible(h)) {
        session.bindIdle.start(session.actorTrace.slot, current.tick);
        return true;
    }
    if (h.node == 138 && result == SelectionResult::Current)
        return restoreWindup(memory, base, lookup, current, saved, session, services);
    if (h.node == 148) {
        const auto now = sampleHandPhase(memory, player, current.tick);
        if (now && now->node == 138 && result == SelectionResult::Current)
            return restoreWindup(memory, base, lookup, current, saved, session, services);
        const auto blade = now && now->node == h.node ? readBlade(memory, base, lookup, player, *now) : std::nullopt;
        if (!saved.blade || !blade || !matchingFullCharge(*saved.blade, *blade)) {
            services.log("Player phase: charged loop requires two matching full charges.");
            return true;
        }
    } else if (result != SelectionResult::Current || !idle_detail::eligible(h)) return true;
    const char* reason = nullptr;
    const auto plan = planHandIdle(memory, player, h, current.tick, resolve, -1, &reason);
    if (!plan) services.log((std::string("Player phase: ") + (reason ? reason : "unknown")).c_str());
    if (!plan && reason && savedIdle(*saved.selection, saved.handPhase) &&
        (!std::strcmp(reason, "primary.loop") || !std::strcmp(reason, "item.loop"))) {
        const auto phase = sampleHandPhase(memory, player, current.tick);
        if (phase && phase->node == h.node && phase->held == h.held && !phase->switching && !phase->queued)
            session.bindIdle.settle(session.actorTrace.slot, current.tick, phase->start);
    }
    return !plan || applyPlan(*plan);
}

// An ordinary instant switch gets one attempt. On a charge transition,
// readiness of the item can trail the graph by one update. A newer command
// always wins. A transient secondary idle track may also need to fade.
// In that case the same node generation must remain live without input.
// No delayed changes to equipment, input or ammo.
static bool bindSelectedIdle(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, int64_t tick, PlayerStateSession& session, const PlayerStateServices& services) {
    const auto request = std::exchange(session.bindIdle, IdleBinding{});
    if (session.hasRequest() || session.pending() || session.blocked() || !saved.handPhase || !saved.selection ||
        !idleCodeMatches(memory, base, lookup) ||
        !selectionLayoutMatches(lookup) || !selectionCodeMatches(memory, base)) return true;
    const auto player = saved.life.player;
    const auto phase = sampleHandPhase(memory, player, tick);
    const auto roster = readWeapons(memory, base, player, readTimerInventory(memory, player, lookup), lookup);
    if (!phase || !roster || roster->selected.primary != saved.selection->primary) return true;
    const bool charged = saved.handPhase->node == 148;
    if (charged) {
        if (phase->node != 148 || phase->held != saved.handPhase->held || phase->queued || phase->switching ||
            phase->previous != 138 || phase->start < request.anchor) return true;
        const auto live = readBlade(memory, base, lookup, player, *phase);
        if (!live || !saved.blade || !matchingFullCharge(*saved.blade, *live)) {
            services.log(("Player windup: terminal step=" + std::to_string(request.attempts) +
                " state=" + std::to_string(live ? live->state : -1) +
                " charge=" + std::to_string(live ? live->percent : -1.f) +
                " model=" + std::to_string(live && live->model ? live->model->leaves.size() : 0)).c_str());
            if (request.attempts < 3 && (!live || (live->mode == 1 && live->percent == 1)))
                session.bindIdle = request;
            return true;
        }
    } else if (!savedIdle(*saved.selection, saved.handPhase) ||
        !selectionReady(memory, player, tick, *roster, *phase)) return true;
    if (request.settling()) {
        InputFrame input;
        const auto held = input.read(memory, base, saved.life) ? input.capture() : std::nullopt;
        if (!held || held->buttons || !inputForeground() || !ordinaryGameplay(memory, player) ||
            phase->node != saved.handPhase->node || phase->held != saved.handPhase->held ||
            phase->start != request.settlingSince || phase->queued || phase->switching) return true;
    }
    const char* reason = nullptr;
    const auto plan = planHandIdle(memory, player, *saved.handPhase, tick,
        [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); }, request.anchor, &reason);
    if (!plan || session.hasRequest()) {
        if (request.settling() && reason && !session.hasRequest() &&
            (!std::strcmp(reason, "primary.loop") || !std::strcmp(reason, "item.loop"))) {
            session.bindIdle = request;
            return true;
        }
        if (charged && request.attempts < 3 && !session.hasRequest()) session.bindIdle = request;
        services.log("Player phase: replacement hands not ready.");
        return true;
    }
    const auto result = applyIdlePlan(memory, base, saved.life, *plan, services);
    if (result == WriteResult::Confirmed) session.verifyBoundIdle = plan->check;
    return result != WriteResult::Uncertain;
}

static void observeIdle(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, int64_t tick, PlayerStateSession& session, const PlayerStateServices& services) {
    const ActorHealthBindings actors{memory, saved.life.level, base};
    auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
    for (const auto& c : session.idleChecks) {
        const auto entity = c.held ? 0 : idleActor(actors, saved, c.actor.index);
        bool advanced = c.held ? handIdleAdvanced(memory, saved.life.player, c, tick, resolve) :
            entity && actorIdleAdvanced(memory, base, entity, c.actor, c, tick, resolve);
        services.log(("Player phase: next index=" + std::to_string(c.actor.index) +
            " held=" + std::to_string(c.held) + " step=" + std::to_string(tick - c.tick) +
            " frame=" + std::to_string(idle_detail::frame(tick - c.clip.start, c.clip.frames, c.clip.fps)) +
            (advanced ? " verified" : " changed or unavailable")).c_str());
    }
    session.idleChecks.clear();
}

#endif

#if defined(LABPLUS_STATE_MODULE)
static bool quickLayout(const GraphLookup& lookup) {
    return resetLayoutMatches(lookup) &&
        hudField(lookup, "idPlayer", "weaponChainsaw", "idDeclWeapon*", 0x3b2e8, 8) &&
        hudField(lookup, "idHands", "quickChainsawActiveWeapon", "idInventoryItem*", 0x8808, 8) &&
        hudField(lookup, "idChainsaw", "syncMeleeWithChainsawStarted", "bool", 0x3c34, 1) &&
        hudField(lookup, "idPlayer", "nextQuickChainsawTime", timeType, 0x377d8, 8) &&
        hudField(lookup, "idPlayer", "chainsawSwipeMissedTime", timeType, 0x37800, 8) &&
        hudField(lookup, "idPlayer", "quickChainsawSwipeSwitchBackTime", timeType, 0x3b3b0, 8) &&
        hudField(lookup, "idPlayer", "playerWantsChainsaw", "bool", 0x377e0, 1);
}

static std::optional<QuickAction> readQuick(const WallMemory& memory, uintptr_t base, uintptr_t player,
    const GraphLookup& lookup, const TimerInventorySnapshot& inventory, const WeaponRoster& roster,
    const HandPhase& phase) {
    if (!quickLayout(lookup) || phase.queued || phase.switching) return {};
    StateObservation<WallMemory> sample{memory, {}};
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) value{};
        return sample.get(at, value) && value == expected;
    };
    uintptr_t declaration = 0, prior = 0;
    const auto primary = roster.selected.primary;
    const auto equipped = roster.resolve(primary);
    const auto hand = player + hands;
    if (!equipped || !same(hand + 0x338, player) || !sample.get(hand + 0x8808, prior) ||
        (prior && prior != equipped) || !same(player + 0x3498, primary) ||
        !same(player + 0x34a0, equipped) || !sample.get(player + 0x3b2e8, declaration) || !declaration)
        return {};
    const TimerInventoryItem* saw = nullptr;
    for (const auto& item : inventory.items) {
        if (item.decl != declaration || item.owner != player || !item.count || !item.mapAllowed) continue;
        if (saw) return {};
        saw = &item;
    }
    uintptr_t vt = 0;
    if (!saw || saw->count <= 0 || !saw->address || !saw->slot || !same(saw->slot, saw->token) ||
        !same(saw->slot + 8, saw->address) || !sample.get(saw->address, vt) ||
        readEntityClass(memory, vt, base, kProfile11) != "idChainsaw" ||
        !same(saw->address + 0x38, declaration) || !same(saw->address + 0xb0, player) ||
        !same(saw->address + 0x3c34, uint8_t{}) || phase.held != (prior ? saw->token : primary) ||
        !same(player + rightItem, phase.held) || !same(player + rightItem + 8, prior ? saw->address : equipped))
        return {};
    QuickAction out{saw->token, primary};
    uint8_t wants = 0;
    if (!sample.get(player + 0x377d8, out.next) || !sample.get(player + 0x37800, out.missed) ||
        !sample.get(player + 0x3b3b0, out.switchBack) || !sample.get(player + 0x377e0, wants) ||
        wants > 1 || !out.valid(phase.sampled) || !sample.unchanged()) return {};
    out.wants = wants != 0;
    return out;
}
#endif

static void captureHands(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    PlayerState& current) {
    // All observations borrow the live owner only for this callback.
    auto& phase = current.handPhase;
    if (handPhaseLayoutMatches(lookup)) {
        phase = sampleHandPhase(memory, current.life.player, current.tick);
        if (phase && clipLayoutMatches(lookup)) {
            phase->clips = sampleHandClips(memory, current.life.player, current.tick, [&](uintptr_t animation) {
                return timerResourceName(memory, animation, lookup);
            });
            const auto check = sampleHandPhase(memory, current.life.player, current.tick);
            if (!check || check->node != phase->node || check->start != phase->start ||
                check->updated != phase->updated || check->held != phase->held) phase.reset();
        }
        if (phase && selectionLayoutMatches(lookup)) {
            const auto inventory = readTimerInventory(memory, current.life.player, lookup);
            const auto roster = readWeapons(memory, base, current.life.player, inventory, lookup);
            if (roster && roster->matches(*phase)) current.selection = roster->selected;
#if defined(LABPLUS_STATE_MODULE)
            if (roster) {
                current.quickAction = readQuick(memory, base, current.life.player, lookup, inventory, *roster, *phase);
                if (current.quickAction) current.selection = roster->selected;
            }
#endif
        }
#if defined(LABPLUS_STATE_MODULE)
        if (phase) {
            if (graphRouteLayoutMatches(lookup)) {
                phase->route = sampleRoute(memory, current.life.player + hands + 0xfa8,
                    phase->node, phase->start, phase->updated);
            }
            if (idleLayoutMatches(lookup)) {
                phase->itemClips = idle_detail::sampleItemClips(memory, current.life.player, *phase,
                    [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); });
            }
            current.blade = readBlade(memory, base, lookup, current.life.player, *phase);
        }
#endif
        const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
        if (!clock.valid || clock.ticks != current.tick || !samePlayer(memory, base, current.life)) {
            current.blade.reset();
            phase.reset();
            current.selection.reset();
            current.quickAction.reset();
        }
    }
}

#if defined(LABPLUS_STATE_MODULE)
static std::optional<size_t> sampleActorGraphs(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    PlayerState& current) {
    if (!current.world || !actorLayoutMatches(lookup) || !actorAnimationLayoutMatches(lookup) ||
        !playerCodeMatches(memory, base + aiWebGetter, 27, 0x266d8b28039b7ad5ull)) {
        return {};
    }
    const auto& level = current.life.level;
    const ActorHealthBindings actors{memory, level, base};
    size_t candidates = 0;
    const bool withRoute = graphRouteLayoutMatches(lookup);
    for (const auto& d : current.world->details) {
        if (d.kind != WorldKind::Actor || d.state || d.health <= 0 || d.flags != aiMotionFlags) continue;
        ++candidates;
        if (candidates > ActorAnimation::limit) continue;
        const auto* id = worldObject(*current.world, d.index);
        if (!id) continue;
        const ActorChange identity{*id, d.time, d.health, d.health};
        uintptr_t entity = 0, after = 0;
        if (!actors.address(identity, d.health, &entity)) continue;
        auto sample = sampleActorAnimation(memory, base, entity, *id, current.tick, [&](uintptr_t animation) {
            return timerResourceName(memory, animation, lookup);
        }, withRoute);
        if (sample && actors.address(identity, d.health, &after) && after == entity)
            current.actorAnimations.push_back(std::move(*sample));
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, level, flame);
    if (!clock.valid || clock.ticks != current.tick || !samePlayer(memory, base, current.life))
        current.actorAnimations.clear();
    return candidates;
}

static void captureActorAnimations(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    PlayerState& current, const PlayerStateServices& services, const std::string& label) {
    const auto candidates = sampleActorGraphs(memory, base, lookup, current);
    if (!candidates) {
        services.log("Player AI clip: graph unavailable.");
        return;
    }
    services.log(("Player AI clip: " + label + " captured=" + std::to_string(current.actorAnimations.size()) +
        "/" + std::to_string(*candidates)).c_str());
    for (const auto& a : current.actorAnimations) {
        std::ostringstream line;
        line << "Player AI clip: " << label << " index=" << a.index << " node=" << a.node
            << " age=" << current.tick - a.start << " lag=" << current.tick - a.updated
            << " pending=" << a.pending << " route=" << (a.route ? int(a.route->nodes.size()) : -1)
            << " cursor=" << a.events.cursor
            << " blend=" << int(a.clips.blending);
        for (size_t i = 0; i < a.clips.leaves.size(); ++i) {
            const auto& clip = a.clips.leaves[i];
            const auto slash = clip.name.find_last_of('/');
            line << " [" << clip.name.substr(slash == std::string::npos ? 0 : slash + 1)
                << " age=" << current.tick - clip.start << " weight=" << clip.weight
                << " event=" << clip.lastEventFrame << "/" << clip.frames << " sync=" << a.sync[i].data << "]";
        }
        services.log(line.str().c_str());
    }
}

static uint64_t nextOperationId() {
    LARGE_INTEGER stamp{};
    QueryPerformanceCounter(&stamp);
    return uint64_t(stamp.QuadPart);
}

static std::string serializerStatus(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerLifetime& life, int64_t tick) {
    return sampleSerializer(memory, base + kProfile11.gameSystemRva, lookup, life.level.map, [&] {
        const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
        return clock.valid && clock.ticks == tick && samePlayer(memory, base, life);
    }).describe();
}

// Addresses are local to one callback. Slots only retain resource hashes,
// spawn token and clocks, so every restore must bind the item again.
struct LiveAction {
    uintptr_t player = 0, address = 0, slot = 0, table = 0, decl = 0, primary = 0, secondary = 0;
    uint32_t token = 0;
    ActionSample sample;
    std::string type;

    bool owned(const WallMemory& memory) const {
        auto same = [&](uintptr_t at, auto expected) {
            decltype(expected) value{};
            return memory.get(at, value) && value == expected;
        };
        return same(slot, token) && same(slot + 8, address) && same(address, table) &&
            same(address + 0xb0, player) && same(address + 0x38, decl) &&
            same(address + primaryOverride, primary) && same(address + secondaryOverride, secondary);
    }

    bool bound(const WallMemory& memory) const {
        uintptr_t owner = 0, visible = 0;
        uint32_t held = 0;
        return owned(memory) && memory.get(player + hands + 0x338, owner) && owner == player &&
            memory.get(player + rightItem, held) && held == token &&
            memory.get(player + rightItem + 8, visible) && visible == address;
    }

    std::optional<ActionDeadlines> identity(const WallMemory& memory, const GraphLookup& lookup) const {
        auto resolve = [&](uintptr_t ptr) { return timerResourceName(memory, ptr, lookup); };
        ActionDeadlines result{token, actionSeed, modifierKey(primary, secondary, resolve),
            sample.fireAt, sample.chargeAt, sample.cooldownStart};
        if (!result.modifier || !appendResource(result.definition, resolve(decl)) || !owned(memory)) return {};
        return result;
    }

    std::optional<ActionDeadlines> deadlines(const WallMemory& memory, const GraphLookup& lookup,
        int64_t tick) const {
        auto result = identity(memory, lookup);
        if (!result || !result->valid(tick) || !bound(memory)) return {};
        return result;
    }
};

static const char* readInventoryAction(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    uintptr_t player, uint32_t held, LiveAction& out) {
    if (!held) return "missing.hands";
    if (!actionLayoutMatches(lookup)) return "incompatible.layout";
    const auto inventory = readTimerInventory(memory, player, lookup);
    if (!inventory.known) return "missing.inventory";
    const TimerInventoryItem* found = nullptr;
    for (const auto& item : inventory.items) {
        if (item.token != held) continue;
        if (found) return "incompatible.ambiguous";
        found = &item;
    }
    if (!found || !found->slot || !found->mapAllowed || found->count <= 0 || !found->address ||
        !found->decl || found->owner != player || found->address > UINTPTR_MAX - 0x4000) return "missing.owner";
    out.player = player;
    out.slot = found->slot;
    out.address = found->address;
    out.decl = found->decl;
    out.token = held;
    if (!memory.get(out.address, out.table)) return "missing.class";
    out.type = readEntityClass(memory, out.table, base, kProfile11);
    if (!inventoryWeaponClass(out.type, lookup)) return "incompatible.class";
    if (!memory.get(out.address + primaryOverride, out.primary) ||
        !memory.get(out.address + secondaryOverride, out.secondary)) return "missing.override";
    return out.owned(memory) ? nullptr : "missing.binding";
}

static const char* readAction(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    uintptr_t player, uint32_t held, LiveAction& out) {
    if (const auto* error = readInventoryAction(memory, base, lookup, player, held, out)) return error;
    const auto sample = sampleAction(memory, player, out.address, held, [&] { return out.bound(memory); });
    if (!sample) return "missing.unstable";
    out.sample = *sample;
    return nullptr;
}

enum class ModuleSelection { Ready, Waiting, Unavailable, Cancelled, Uncertain };

constexpr uintptr_t activatePerk = 0x137e590;
static bool activateOwnedPerk(uintptr_t base, uintptr_t player, uintptr_t perk) {
    // Retail 1.1 uses this call for an already selected family at 0x170D592.
    // The engine checks availability and deactivates the mutually exclusive
    // grant itself. No manual swap input, grant operation or timer changes.
    using Activate = void (*)(void*, void*, bool, bool, bool, bool, bool);
    __try {
        reinterpret_cast<Activate>(base + activatePerk)(reinterpret_cast<void*>(player + 0x3b40),
            reinterpret_cast<void*>(perk), true, false, false, false, true);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static std::optional<int> temporaryVariant(const WallMemory& memory, const GraphLookup& lookup,
    uintptr_t player, const HandPhase& h) {
    constexpr auto subweb = "idIndex < short , idAnimWeb::invalidSubWebIndex_t , - 1 >";
    constexpr auto state = "idIndex < short , idAnimWeb::invalidStateIndex_t , - 1 >";
    if (!h.route || !graphRouteLayoutMatches(lookup) ||
        !hudField(lookup, "idHands", "chainsawQuickWebIndex", subweb, 0x87d0, 2) ||
        !hudField(lookup, "idHands", "chainsawQuickStateIndex", state, 0x87d2, 2) ||
        !hudField(lookup, "idAnimWebHands", "chainsawFailedAnimSelect", "float", 0x940, 4))
        return {};
    const auto hand = player + hands;
    int16_t web = -1, action = -1;
    float variant = -1;
    if (!memory.get(hand + 0x87d0, web) || web < 0 || !memory.get(hand + 0x87d2, action) || action < 0 ||
        !memory.get(hand + 0xfa8 + 0x940, variant) || !(variant >= 0 && variant <= 3) ||
        variant != float(int(variant))) return {};
    for (const auto& event : h.route->events)
        if (event.subWeb == web && event.state == action) return int(variant);
    return {};
}

static void captureTemporaryPose(const WallMemory& memory, const GraphLookup& lookup, PlayerState& current) {
    if (!current.quickAction || current.quickAction->wants || !current.handPhase ||
        current.handPhase->held != current.quickAction->token || !modelClockLayoutMatches(lookup)) return;
    const auto player = current.life.player;
    const auto& h = *current.handPhase;
    const auto variant = temporaryVariant(memory, lookup, player, h);
    if (!variant) return;
    auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
    const auto clocks = sampleModelClocks(memory, player, h, resolve);
    if (clocks && variant == temporaryVariant(memory, lookup, player, h))
        current.temporaryPose = TemporaryPose{*variant, *clocks};
}

// This is the hands-only request issued AFTER the game has resolved a miss.
// It cannot choose a target. Use the return item from this tick's inventory.
// A refused request releases that borrowed reference just like the caller.
static std::optional<bool> requestTemporaryPose(uintptr_t base, uintptr_t player, uintptr_t primary, int variant) {
    using Queue = bool (*)(void*, const char*, int, int);
    const auto hand = player + hands;
    auto* const prior = reinterpret_cast<void* volatile*>(hand + 0x8808);
    auto* const item = reinterpret_cast<void*>(primary);
    __try {
        if (InterlockedCompareExchangePointer(prior, item, nullptr) != nullptr) return false;
        if (reinterpret_cast<Queue>(base + 0x1657d30)(reinterpret_cast<void*>(hand),
            reinterpret_cast<const char*>(base + 0x298ec78), 0x53c, variant)) return true;
        if (InterlockedCompareExchangePointer(prior, nullptr, item) != item) return {};
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

static WriteResult applyModelTimes(const WallMemory& memory, const ModelClockPlan& clocks) {
    WindupPlan plan;
    for (const auto& field : clocks.clocks) plan.add(field.address, field.before, field.after);
    if (plan.edits.empty()) return WriteResult::Confirmed;
    return applyWindup(plan, [&](const WindupEdit& edit, int64_t expected) {
        int64_t value = 0;
        return writableScalar(edit.at, 8) && memory.get(edit.at, value) && value == expected;
    }, exchangeWindup);
}

static ModuleSelection prepareQuick(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const PlayerState& saved, PlayerStateSession& session,
    const PlayerStateServices& services) {
    if (!saved.temporaryPose || !saved.quickAction || !saved.handPhase || !saved.selection)
        return ModuleSelection::Ready;
    const auto& pose = *saved.temporaryPose;
    const auto& q = *saved.quickAction;
    const auto player = current.life.player;
    if (q.wants || !pose.valid(*saved.handPhase, q) || !quickLayout(lookup) ||
        !modelClockLayoutMatches(lookup) || !ordinaryGameplay(memory, player) ||
        !samePlayer(memory, base, current.life) || !gameplayVisible(memory, base, kProfile11) ||
        !labAppAvailable() || !services.idle()) return ModuleSelection::Cancelled;
    PlayerState now;
    now.life = current.life;
    now.tick = current.tick;
    captureHands(memory, base, lookup, now);
    if (!now.handPhase || !now.quickAction || now.quickAction->wants || now.quickAction->token != q.token)
        return session.quickSent ? ModuleSelection::Waiting : ModuleSelection::Cancelled;
    const auto& phase = *now.handPhase;
    if (phase.held == q.token) {
        if (now.quickAction->primary == q.primary && saved.handPhase->node == phase.node &&
            temporaryVariant(memory, lookup, player, phase) == pose.variant) {
            // The first sample can still contain the outgoing blend. Wait
            // for the engine to finish binding both model trees.
            if (session.quickSent) {
                if (!model_clock_detail::ready(phase)) return ModuleSelection::Waiting;
                auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
                const auto clocks = planModelClocks(memory, player, *saved.handPhase, pose.clocks,
                    phase, current.tick, resolve, true);
                if (clocks && clocks->partial) {
                    const auto time = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
                    if (!time.valid || time.ticks != current.tick || !idleCodeMatches(memory, base, lookup) ||
                        !samePlayer(memory, base, current.life)) return ModuleSelection::Cancelled;
                    const auto result = applyModelTimes(memory, *clocks);
                    if (result == WriteResult::Uncertain) return ModuleSelection::Uncertain;
                    if (result != WriteResult::Confirmed) return ModuleSelection::Cancelled;
                    return ModuleSelection::Waiting;
                }
                if (!clocks && phase.elapsed() <= saved.handPhase->elapsed()) return ModuleSelection::Waiting;
            }
            return ModuleSelection::Ready;
        }
        return session.quickSent ? ModuleSelection::Waiting : ModuleSelection::Cancelled;
    }
    if (session.quickSent) return ModuleSelection::Waiting;
    if (!saved.handPhase->route || !pose.clocks.seekable) return ModuleSelection::Unavailable;
    if (session.placed() ||
        !playerCodeMatches(memory, base + 0x1719529, 31, 0x1b782a671c5a38b7ull) ||
        !playerCodeMatches(memory, base + 0x1719665, 48, 0x94753c853d5ffc64ull) ||
        !playerCodeMatches(memory, base + 0x1657d30, 752, 0x7653e89340edc80aull) ||
        !playerCodeMatches(memory, base + 0x165c6dc, 220, 0x70f55a02e31d36edull) ||
        !playerCodeMatches(memory, base + 0x1648bf9, 86, 0x54034c93f8745d60ull) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + 0x1657d30)))
        return ModuleSelection::Cancelled;
    const auto roster = readWeapons(memory, base, player, readTimerInventory(memory, player, lookup), lookup);
    if (!roster || !roster->resolve(q.primary) || !selectionCodeMatches(memory, base))
        return ModuleSelection::Cancelled;
    if (phase.held != q.primary) {
        const auto result = interruptSwitch(memory, base, lookup, current, *roster, *saved.selection, {});
        if (result == SelectionResult::Uncertain) return ModuleSelection::Uncertain;
        return result == SelectionResult::Reset ? ModuleSelection::Waiting : ModuleSelection::Cancelled;
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
    const auto at = player + hands + 0x8808;
    if (!clock.valid || clock.ticks != current.tick || (at & 7) || !writableScalar(at, 8))
        return ModuleSelection::Cancelled;
    // A temporary hand owner doesn't switch quick slots. A previous status
    // can still impose its own nextWeaponCanChangeTime after it has left.
    uintptr_t next = 0, queued = 0, pending = 0;
    int slot = 0;
    if (phase.pathSize || phase.pathIndex != -1 || phase.updated != current.tick ||
        !memory.get(player + hands + 0x8850, next) || next || !memory.get(player + hands + 0x8860, queued) ||
        queued || !memory.get(player + 0x6470, pending) || pending ||
        !memory.get(player + 0x6488, slot) || slot != -1) return ModuleSelection::Waiting;
    const auto sent = requestTemporaryPose(base, player, roster->resolve(q.primary), pose.variant);
    if (!sent) return ModuleSelection::Uncertain;
    if (!*sent) return ModuleSelection::Cancelled;
    session.waitForQuick(GetTickCount64(), saved.handPhase->elapsed());
    services.log("Player quick: queued hand motion.");
    return ModuleSelection::Waiting;
}

static WriteResult restorePoseClocks(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, int64_t tick) {
    const auto player = saved.life.player;
    PlayerState now;
    now.life = saved.life;
    now.tick = tick;
    captureHands(memory, base, lookup, now);
    if (!saved.temporaryPose || !saved.handPhase || !now.handPhase || !now.quickAction ||
        !now.selection || !saved.selection || now.selection->primary != saved.selection->primary ||
        !modelClockLayoutMatches(lookup) || !idleCodeMatches(memory, base, lookup))
        return WriteResult::Refused;
    auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
    const auto clocks = planModelClocks(memory, player, *saved.handPhase,
        saved.temporaryPose->clocks, *now.handPhase, tick, resolve);
    if (!clocks) return WriteResult::Refused;
    const auto clock = readGameTimerClock(memory, base, kProfile11, saved.life.level, flame);
    if (!clock.valid || clock.ticks != tick || !labAppAvailable() || !samePlayer(memory, base, saved.life) ||
        !ordinaryGameplay(memory, player) || !gameplayVisible(memory, base, kProfile11)) return WriteResult::Refused;
    return applyModelTimes(memory, *clocks);
}

// Restore the primary through the engine's own temporary-item cleanup.
// The saved token is never converted to an address without a fresh roster.
static bool returnQuickItem(uintptr_t base, uintptr_t player) {
    using Return = void (*)(void*);
    __try {
        reinterpret_cast<Return>(base + 0x165b6c0)(reinterpret_cast<void*>(player + hands));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static ModuleSelection leaveQuick(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const PlayerState& saved) {
    const auto player = current.life.player;
    uintptr_t prior = 0;
    if (!quickLayout(lookup) || !memory.get(player + hands + 0x8808, prior) || !prior)
        return ModuleSelection::Ready;
    const auto phase = sampleHandPhase(memory, player, current.tick);
    const auto inventory = readTimerInventory(memory, player, lookup);
    const auto roster = readWeapons(memory, base, player, inventory, lookup);
    if (!phase || !roster) return ModuleSelection::Cancelled;
    const auto quick = readQuick(memory, base, player, lookup, inventory, *roster, *phase);
    if (!quick || quick->wants || phase->held != quick->token) return ModuleSelection::Cancelled;
    if (saved.quickAction && saved.handPhase && saved.handPhase->held == quick->token &&
        saved.quickAction->primary == quick->primary && (!saved.temporaryPose ||
        temporaryVariant(memory, lookup, player, *saved.handPhase) == saved.temporaryPose->variant))
        return ModuleSelection::Ready;
    const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
    if (!playerCodeMatches(memory, base + 0x165b6c0, 50, 0xb578a7a633c4afd7ull) ||
        !playerCodeMatches(memory, base + 0x16440a0, 358, 0xb9a9a54164596eb9ull) ||
        !playerCodeMatches(memory, base + 0x16c66f1, 20, 0x444dfd4f49152bd3ull) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + 0x165b6c0)) ||
        !resetCodeMatches(memory, base) || !hudExecutable(base, reinterpret_cast<void*>(base + resetHands)) ||
        !clock.valid || clock.ticks != current.tick || !labAppAvailable() || !samePlayer(memory, base, current.life) ||
        !ordinaryGameplay(memory, player) || !gameplayVisible(memory, base, kProfile11))
        return ModuleSelection::Cancelled;
    if (!returnQuickItem(base, player) || !memory.get(player + hands + 0x8808, prior) || prior ||
        !resetHandsToPrimary(base, player)) return ModuleSelection::Uncertain;
    const auto after = sampleHandPhase(memory, player, current.tick);
    if (!after || after->held != quick->primary || after->switching || after->queued)
        return ModuleSelection::Uncertain;
    return ModuleSelection::Ready;
}

static WriteResult restoreQuickTime(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& target) {
    if (!target.quickAction || !target.handPhase || !target.selection || target.quickAction->wants)
        return WriteResult::Refused;
    const auto player = target.life.player;
    const auto& wanted = *target.quickAction;
    const auto phase = sampleHandPhase(memory, player, target.tick);
    const auto inventory = readTimerInventory(memory, player, lookup);
    const auto roster = readWeapons(memory, base, player, inventory, lookup);
    if (!phase || !roster || phase->held != target.handPhase->held) return WriteResult::Refused;
    const auto now = readQuick(memory, base, player, lookup, inventory, *roster, *phase);
    if (!now || now->wants || now->token != wanted.token || now->primary != wanted.primary ||
        !samePlayer(memory, base, target.life) || !ordinaryGameplay(memory, player) ||
        !gameplayVisible(memory, base, kProfile11)) return WriteResult::Refused;
    WindupPlan plan;
    plan.add(player + 0x377d8, now->next, wanted.next);
    plan.add(player + 0x37800, now->missed, wanted.missed);
    plan.add(player + 0x3b3b0, now->switchBack, wanted.switchBack);
    if (plan.edits.empty()) return WriteResult::Confirmed;
    const auto clock = readGameTimerClock(memory, base, kProfile11, target.life.level, flame);
    if (!clock.valid || clock.ticks != target.tick || !labAppAvailable()) return WriteResult::Refused;
    return applyWindup(plan, [&](const WindupEdit& edit, int64_t expected) {
        int64_t value = 0;
        return writableScalar(edit.at, 8) && memory.get(edit.at, value) && value == expected;
    }, exchangeWindup);
}

// The status effect owns both the active bit and the return item. Never
// synthesize its meter flag, the input edge or a reference to the effect.
static std::optional<bool> requestStatus(uintptr_t base, uintptr_t player, bool enable) {
    using Call = bool (*)(void*);
    auto* owner = reinterpret_cast<void*>(player);
    __try {
        if (!reinterpret_cast<Call>(base + 0x1736dc0)(owner)) return false;
        return reinterpret_cast<Call>(base + (enable ? 0x17307a0 : 0x1731730))(owner);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return {};
    }
}

static ModuleSelection prepareStatus(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const PlayerState& saved, const LiveResources& live, PlayerStateSession& session,
    const PlayerStateServices& services) {
    const auto player = current.life.player;
    const bool active = current.abilities && current.abilities->crucible && current.abilities->crucible->active;
    const bool targetActive = saved.abilities && saved.abilities->crucible && saved.abilities->crucible->active;
    if (!active && !targetActive && !session.statusWait) return ModuleSelection::Ready;
    if (!current.abilities || !current.abilities->crucible || !saved.abilities || !saved.abilities->crucible ||
        !resetLayoutMatches(lookup) || !selectionCodeMatches(memory, base) ||
        !live.abilitiesBound(memory, *current.abilities) || !samePlayer(memory, base, current.life) ||
        !labAppAvailable() || !ordinaryGameplay(memory, player) || !gameplayVisible(memory, base, kProfile11))
        return ModuleSelection::Cancelled;
    const auto token = current.abilities->crucible->token;
    const auto phase = sampleHandPhase(memory, player, current.tick);
    const auto roster = readWeapons(memory, base, player, readTimerInventory(memory, player, lookup), lookup);
    if (!phase || !roster) return ModuleSelection::Cancelled;
    const auto& slot = roster->selected;
    const bool aligned = !phase->queued && !phase->switching && slot.primary == phase->held &&
        (phase->held == token) == active;
    if (active && targetActive && aligned && !session.statusWait && saved.selection &&
        saved.selection->primary == token && slot.previous != saved.selection->previous) {
        if (!roster->resolve(saved.selection->previous)) return ModuleSelection::Cancelled;
        session.changeReturn = true;
    }
    const bool wanted = targetActive && !session.changeReturn;
    uintptr_t nextHand = 0;
    const bool incoming = wanted && phase->switching && slot.primary != token &&
        saved.selection && slot.primary == saved.selection->previous &&
        memory.get(player + hands + 0x8850, nextHand) && nextHand == live.crucible.address;
    if (session.statusSent && active == wanted && !phase->queued &&
        (wanted ? slot.primary == token || incoming : slot.primary != token && roster->resolve(slot.primary)) &&
        (phase->switching || (wanted && phase->pathSize)) && resetCodeMatches(memory, base) &&
        hudExecutable(base, reinterpret_cast<void*>(base + resetHands))) {
        if (!resetHandsToPrimary(base, player, incoming ? live.crucible.decl : 0)) return ModuleSelection::Uncertain;
        session.statusSent = false;
        services.log("Player status: rebound primary.");
        return ModuleSelection::Waiting;
    }
    if (active == wanted && aligned) {
        if (session.statusWait) {
            const bool reenter = session.changeReturn;
            session.statusConfirmed(GetTickCount64());
            services.log("Player status: confirmed.");
            if (reenter) return ModuleSelection::Waiting;
        }
        return ModuleSelection::Ready;
    }
    if (session.placed()) return ModuleSelection::Cancelled;
    session.waitForStatus(GetTickCount64());
    if (!aligned || session.statusSent || current.tick < session.retryStatusAt) return ModuleSelection::Waiting;
    if (wanted && (!saved.selection || saved.selection->primary != token || !saved.selection->previous ||
        !roster->resolve(saved.selection->previous) || saved.abilities->crucible->current <= 0))
        return ModuleSelection::Cancelled;
    if (!playerCodeMatches(memory, base + 0x173ce03, 79, 0x12ecc2f7f28ea0e5ull) ||
        !playerCodeMatches(memory, base + 0x1736dc0, 107, 0xd2bdcc5bf058327eull) ||
        !playerCodeMatches(memory, base + 0x17307a0, 526, 0xedbeb7172737023eull) ||
        !playerCodeMatches(memory, base + 0x1731730, 144, 0x380753a9f0158df2ull) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + 0x1736dc0)) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + (wanted ? 0x17307a0 : 0x1731730))))
        return ModuleSelection::Cancelled;
    if (wanted && slot.primary != saved.selection->previous) {
        const auto result = interruptSwitch(memory, base, lookup, current, *roster,
            {saved.selection->previous, slot.primary}, {});
        if (result == SelectionResult::Uncertain) return ModuleSelection::Uncertain;
        if (result != SelectionResult::Reset) return ModuleSelection::Cancelled;
        return ModuleSelection::Waiting;
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
    if (!clock.valid || clock.ticks != current.tick || !services.idle()) return ModuleSelection::Cancelled;
    // Activation consults the current meter. Stage just this one scalar if
    // the last charge was spent. Revert it if the engine refuses entry.
    const auto at = player + judgement + 8;
    const auto before = current.abilities->crucible->current;
    const auto charge = saved.abilities->crucible->current;
    const bool refill = wanted && before == 0;
    auto exchange = [&](float from, float to) {
        WindupEdit edit{at, 0, 0, sizeof(float)};
        std::memcpy(&edit.before, &from, sizeof(from));
        std::memcpy(&edit.after, &to, sizeof(to));
        return !(at & 3) && writableScalar(at, 4) && exchangeWindup(edit, edit.before, edit.after);
    };
    if (refill && !exchange(before, charge)) return ModuleSelection::Cancelled;
    const auto requested = requestStatus(base, player, wanted);
    if (!requested || !*requested) {
        if (refill && !exchange(charge, before)) return ModuleSelection::Uncertain;
        if (!requested) return ModuleSelection::Uncertain;
        uint8_t observed = 0;
        if (!wanted || !memory.get(player + judgement + 0x15c, observed) || observed)
            return ModuleSelection::Cancelled;
        if (!session.retryStatusAt) services.log("Player status: waiting for native reactivation.");
        session.retryStatusAt = current.tick + 32000;
        return ModuleSelection::Waiting;
    }
    session.statusSent = true;
    services.log(wanted ? "Player status: requested entry." : "Player status: requested exit.");
    return ModuleSelection::Waiting;
}

// Read the family back independently on the next simulation update. Restore
// the pose and command only once both declarations match the slot.
static ModuleSelection prepareModule(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const PlayerState& saved, PlayerStateSession& session,
    const PlayerStateServices& services) {
    auto& pending = session.perkSwitch;
    const auto player = current.life.player;
    auto stop = [&] { return pending.active() ? ModuleSelection::Cancelled : ModuleSelection::Unavailable; };
    if (!saved.actionDeadlines || !saved.handPhase || !saved.selection ||
        saved.handPhase->held != saved.selection->primary) return stop();
    const auto& wanted = *saved.actionDeadlines;
    LiveAction item;
    if (readInventoryAction(memory, base, lookup, player, wanted.token, item)) return stop();
    const auto id = item.identity(memory, lookup);
    if (!id || id->definition != wanted.definition || !wanted.modifier) return stop();
    if (!pending.active() && id->sameItem(wanted)) return ModuleSelection::Ready;
    if (session.placed() || !perkLayoutMatches(lookup) || !perkCodeMatches(memory, base) ||
        !selectionCodeMatches(memory, base) || !resetLayoutMatches(lookup)) return stop();
    auto resolve = [&](uintptr_t ptr) { return timerResourceName(memory, ptr, lookup); };
    if (!pending.active()) {
        const auto next = alternateFamily(memory, player, item.decl, id->modifier, wanted.modifier, resolve);
        if (!next) {
            services.log("Player perk: saved family or ownership not verified.");
            return ModuleSelection::Unavailable;
        }
        if (!item.bound(memory)) {
            const auto select = restoreSelection(memory, base, lookup, current, *saved.selection, saved.handPhase);
            if (select != SelectionResult::Reset && select != SelectionResult::Instant)
                return select == SelectionResult::Uncertain ? ModuleSelection::Cancelled : ModuleSelection::Unavailable;
            session.waitForPerk(*next, id->modifier, current.tick, GetTickCount64());
            return ModuleSelection::Waiting;
        }
        session.waitForPerk(*next, id->modifier, current.tick, GetTickCount64());
    }
    if (current.tick < pending.tick || !item.bound(memory)) return ModuleSelection::Cancelled;
    PerkProgress progress;
    int use = 0;
    if (!memory.get(player + 0x5f50, progress.change) || !memory.get(player + 0x5f58, progress.show) ||
        !memory.get(player + 0x5f60, progress.next) || !memory.get(player + 0x5f68, progress.family) ||
        !memory.get(player + 0x5f74, progress.trigger) || !memory.get(player + 0x7078, use) || use)
        return ModuleSelection::Cancelled;
    const auto phase = sampleHandPhase(memory, player, current.tick);
    if (!phase || phase->held != wanted.token || phase->switching || phase->queued)
        return ModuleSelection::Cancelled;
    progress.transition = phase->pathSize || phase->pathIndex != -1;
    const auto step = progress.step(pending.wanted, pending.sent, id->modifier == pending.previous,
        id->sameItem(wanted), current.tick);
    if (step == PerkStep::Wait) return ModuleSelection::Waiting;
    if (step == PerkStep::Cancel) return ModuleSelection::Cancelled;
    if (step == PerkStep::Confirm) {
        const auto previous = alternateFamily(memory, player, item.decl, id->modifier, pending.previous, resolve);
        if (!previous || *previous == progress.family || !item.bound(memory)) return ModuleSelection::Cancelled;
        services.log(("Player perk: confirmed family=" + std::to_string(progress.family) +
            " ticks=" + std::to_string(current.tick - pending.tick)).c_str());
        session.perkConfirmed(GetTickCount64());
        return ModuleSelection::Ready;
    }
    const auto roster = readWeapons(memory, base, player, readTimerInventory(memory, player, lookup), lookup);
    if (!roster || !selectionReady(memory, player, current.tick, *roster, *phase)) return ModuleSelection::Waiting;
    PerkPair pair;
    const auto target = alternateFamily(memory, player, item.decl, id->modifier, wanted.modifier, resolve, &pair);
    const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
    if (!target || *target != pending.wanted || !clock.valid || clock.ticks != current.tick ||
        !samePlayer(memory, base, current.life) || !ordinaryGameplay(memory, player) || !services.idle() ||
        !labAppAvailable() || !gameplayVisible(memory, base, kProfile11) || !item.bound(memory) ||
        !resetCodeMatches(memory, base) || !hudExecutable(base, reinterpret_cast<void*>(base + activatePerk)) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + resetHands))) return ModuleSelection::Cancelled;

    if (!activateOwnedPerk(base, player, pair.target)) return ModuleSelection::Uncertain;
    LiveAction after;
    if (!samePlayer(memory, base, current.life) ||
        readInventoryAction(memory, base, lookup, player, wanted.token, after) ||
        after.address != item.address || after.decl != item.decl || !after.bound(memory))
        return ModuleSelection::Uncertain;
    const auto changed = after.identity(memory, lookup);
    if (!changed) return ModuleSelection::Uncertain;
    if (changed->sameItem(*id)) {
        const auto stillAvailable = alternateFamily(memory, player, after.decl, id->modifier, wanted.modifier, resolve);
        return stillAvailable == target ? ModuleSelection::Cancelled : ModuleSelection::Uncertain;
    }
    PerkPair reverse;
    const auto from = alternateFamily(memory, player, after.decl, changed->modifier, id->modifier, resolve, &reverse);
    if (!from || *from == *target || reverse.active != pair.target || reverse.target != pair.active)
        return ModuleSelection::Uncertain;
    if (!changed->sameItem(wanted)) {
        // A different mastery variant cannot receive these saved clocks.
        // Restore the original, still-owned family through the same call.
        if (!after.bound(memory) || !activateOwnedPerk(base, player, reverse.target) ||
            !item.bound(memory) || !resetHandsToPrimary(base, player)) return ModuleSelection::Uncertain;
        return ModuleSelection::Cancelled;
    }
    if (!after.bound(memory) || !resetHandsToPrimary(base, player) || !after.bound(memory))
        return ModuleSelection::Uncertain;
    pending.sent = true;
    services.log(("Player perk: activated family=" + std::to_string(pending.wanted)).c_str());
    return ModuleSelection::Waiting;
}

static std::string actionStatus(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    PlayerState& live) {
    LiveAction item;
    if (const auto* error = readAction(memory, base, lookup, live.life.player,
        live.handPhase ? live.handPhase->held : 0, item))
        return std::string(error) + " class=" + (item.type.empty() ? "unknown" : item.type);
    live.actionDeadlines = item.deadlines(memory, lookup, live.tick);
    auto label = [&](uintptr_t resource) {
        if (!resource) return std::string("-");
        auto name = timerResourceName(memory, resource, lookup);
        if (name.empty() || name.size() > 160 || name.find_first_of(" \r\n\t") != std::string::npos)
            return std::string("unknown");
        return name;
    };
    return item.sample.describe(live.tick) + " class=" + item.type + " itemDecl=" + label(item.decl) +
        " primaryMod=" + label(item.primary) + " secondaryMod=" + label(item.secondary);
}

static std::optional<WriteResult> restoreActionDeadlines(const WallMemory& memory, uintptr_t base,
    const GraphLookup& lookup, const PlayerState& target, SelectionResult selection, int64_t tick) {
    if (tick < target.tick || !target.actionDeadlines || !target.handPhase || !target.selection ||
        target.selection->primary != target.actionDeadlines->token || target.handPhase->queued ||
        target.handPhase->switching ||
        (selection != SelectionResult::Current && selection != SelectionResult::Reset)) return {};
    const auto& wanted = *target.actionDeadlines;
    const auto player = target.life.player;
    const auto phase = sampleHandPhase(memory, player, tick);
    if (!phase || phase->held != wanted.token || phase->queued || phase->switching) return {};
    LiveAction item;
    if (readAction(memory, base, lookup, player, wanted.token, item)) return WriteResult::Refused;
    if (tick > target.tick && !canRebindDeadlines(item.sample, target.tick)) return WriteResult::Refused;
    const auto now = item.deadlines(memory, lookup, tick);
    if (!now) return WriteResult::Refused;
    auto bound = [&] {
        const auto clock = readGameTimerClock(memory, base, kProfile11, target.life.level, flame);
        return clock.valid && clock.ticks == tick && samePlayer(memory, base, target.life) &&
            labAppAvailable() && ordinaryGameplay(memory, player) && gameplayVisible(memory, base, kProfile11) &&
            item.bound(memory);
    };
    return applyActionDeadlines(*now, wanted, tick, item.address, bound,
        [&](uintptr_t at, int64_t expected) {
            int64_t value = 0;
            return writableScalar(at, sizeof(value)) && memory.get(at, value) && value == expected;
        }, exchangeGameClock);
}

static bool tailCodeMatches(const WallMemory& memory, uintptr_t base) {
    return playerCodeMatches(memory, base + 0x9c28b0, 356, 0x65eeb505ecab780bull) &&
        playerCodeMatches(memory, base + 0x9c27a0, 257, 0x22b190c7cfe66d2full) &&
        playerCodeMatches(memory, base + 0x9c2a20, 224, 0x12f27f45d8a5a301ull) &&
        playerCodeMatches(memory, base + 0x9ca4f0, 206, 0x68f4c776f112acb1ull) &&
        playerCodeMatches(memory, base + 0x5f72e0, 127, 0x8e45764df63a9756ull) &&
        playerCodeMatches(memory, base + 0x9de8a0, 319, 0x628b9616bc33df5full) &&
        playerCodeMatches(memory, base + 0x9de140, 156, 0x5b3f338d7427d497ull);
}

// The cache and both model definitions must have been validated together.
// Let the engine update recentNodes and leaf ownership. The ordinary next
// animation tick connects these roots to the two stacks.
static bool bindTailModels(uintptr_t base, uintptr_t hand, int16_t node, int64_t start) {
    using Bind = void (*)(uintptr_t, uintptr_t, int16_t, int64_t);
    using Refresh = void (*)(uintptr_t);
    __try {
        reinterpret_cast<Bind>(base + 0x9c28b0)(hand + 0xfa8, hand + 0x358, node, start);
        reinterpret_cast<Refresh>(base + 0x9c2a20)(hand + 0xfa8);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static void captureTail(const WallMemory& memory, const GraphLookup& lookup, PlayerState& state,
    const PlayerStateServices& services) {
    if (!state.handPhase || !state.selection || !state.actionDeadlines || !state.held ||
        state.continuingAttack || (state.held->buttons & HeldActions::weapon) ||
        state.selection->primary != state.handPhase->held || !tail_detail::candidate(*state.handPhase)) return;
    const char* reason = "layout";
    if (tail_detail::layout(lookup)) {
        const auto plan = tail_detail::inspect(memory, state.life.player, *state.handPhase, *state.handPhase,
            nullptr, [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); }, reason);
        if (plan) state.graphTail = plan->source;
    }
    services.log((std::string("Player route: capture ") + reason).c_str());
}

static WriteResult resumeTail(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, const PlayerState& now, const PlayerStateServices& services) {
    const auto player = now.life.player;
    if (!saved.graphTail || !saved.handPhase || !saved.held || (saved.held->buttons & HeldActions::weapon) ||
        !tail_detail::layout(lookup) || !tailCodeMatches(memory, base)) return WriteResult::Refused;
    PlayerState observed;
    observed.life = now.life;
    observed.tick = now.tick;
    captureHands(memory, base, lookup, observed);
    if (!observed.handPhase || !observed.selection || observed.selection->primary != saved.handPhase->held)
        return WriteResult::Refused;
    const char* reason = "unknown";
    const auto plan = tail_detail::inspect(memory, player, *saved.handPhase, *observed.handPhase,
        &*saved.graphTail, [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); }, reason);
    if (!plan) {
        services.log((std::string("Player route: skipped ") + reason).c_str());
        return WriteResult::Refused;
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, now.life.level, flame);
    InputFrame frame;
    if (!clock.valid || clock.ticks != now.tick || !services.idle() || !samePlayer(memory, base, now.life) ||
        !ordinaryGameplay(memory, player) || !gameplayVisible(memory, base, kProfile11) ||
        !inputLayoutMatches(lookup) || !frame.read(memory, base, now.life) || !frame.capture() ||
        ((frame.raw.buttons | frame.processed.buttons | frame.generated.buttons) & HeldActions::weapon))
        return WriteResult::Refused;
    const auto result = applyWindup(plan->route, [&](const WindupEdit& edit, int64_t expected) {
        int64_t value = 0;
        return writableScalar(edit.at, edit.width) && memory.read(edit.at, &value, edit.width) &&
            value == expected;
    }, exchangeWindup);
    if (result != WriteResult::Confirmed) return result;
    const auto& h = *saved.handPhase;
    const auto start = now.tick - (h.sampled - h.start);
    auto matches = [&](const tail_detail::Binding& binding) {
        uintptr_t root = 0;
        return memory.get(binding.model, root) && root == binding.root;
    };
    if (!bindTailModels(base, player + hands, h.node, start) ||
        !matches(plan->handsModel) || !matches(plan->itemModel)) return WriteResult::Uncertain;
    return WriteResult::Confirmed;
}

static const char* captureModule(const WallMemory& memory, const GraphLookup& lookup,
    const LiveAction& item, PlayerState& current) {
    if (!current.actionDeadlines || !current.handPhase || !modelClockLayoutMatches(lookup))
        return "missing.binding";
    const auto& phase = *current.handPhase;
    if (!phase.clips || !phase.itemClips) return "missing.pose";
    auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
    const char* diagnostic = "missing.trees";
    auto clocks = sampleModelClocks(memory, current.life.player, phase, resolve, &diagnostic);
    if (!clocks) {
        // A transition can expose an incomplete blend input. The verified
        // visible poses still describe the frame, never a seekable tree.
        clocks = ModelClocks{phase.clips->leaves, phase.itemClips->leaves, false};
    }
    auto params = actionParameters(memory, item.address, item.sample, [&] { return item.bound(memory); });
    if (!params || !item.bound(memory)) return "missing.parameters";
    auto module = describeModule(item.sample, std::move(*params), std::move(*clocks));
    if (!module.valid(current.tick)) return "invalid.sample";
    current.moduleAction = std::move(module);
    return diagnostic;
}

// A single read on entry to a DEV revision. This lets a transferred
// slot be checked against the resident inventory before asking for a load.
// No commands, selection, input, timers or slot contents change here.
static void auditInventory(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerStateSession& session, const PlayerStateServices& services) {
    const auto& life = *session.lifetime();
    const auto player = life.player;
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    const auto inventory = readTimerInventory(memory, player, lookup);
    const bool layout = perkLayoutMatches(lookup);
    const bool code = perkCodeMatches(memory, base);
    const auto roster = readWeapons(memory, base, player, inventory, lookup);
    auto resolve = [&](uintptr_t ptr) { return timerResourceName(memory, ptr, lookup); };
    auto label = [&](uintptr_t ptr) { return ptr ? resolve(ptr) : std::string("-"); };
    std::ostringstream report;
    report << "Player inventory: layout=" << layout << " code=" << code << " clock=" << clock.valid
        << " roster=" << bool(roster) << " known=" << inventory.known;
    if (clock.valid) {
        PlayerState snapshot;
        snapshot.life = life;
        snapshot.tick = clock.ticks;
        captureHands(memory, base, lookup, snapshot);
        LiveAction held;
        if (snapshot.handPhase && !readAction(memory, base, lookup, player, snapshot.handPhase->held, held)) {
            snapshot.actionDeadlines = held.deadlines(memory, lookup, clock.ticks);
            report << " current=" << held.token << " node=" << snapshot.handPhase->node
                << " module=" << captureModule(memory, lookup, held, snapshot)
                << " ready=" << (roster && selectionReady(memory, player, clock.ticks, *roster, *snapshot.handPhase))
                << " " << held.sample.describe(clock.ticks) << " " << snapshot.handPhase->describe();
        }
    }
    services.log(report.str().c_str());
    if (!inventory.known || !layout) return;
    for (const auto& entry : inventory.items) {
        if (!entry.mapAllowed || entry.owner != player || entry.count <= 0) continue;
        uintptr_t table = 0;
        if (!memory.get(entry.address, table) ||
            !inventoryWeaponClass(readEntityClass(memory, table, base, kProfile11), lookup)) continue;
        LiveAction item;
        if (readInventoryAction(memory, base, lookup, player, entry.token, item)) continue;
        const auto id = item.identity(memory, lookup);
        std::ostringstream line;
        line << "Player inventory: token=" << item.token << " class=" << item.type
            << " item=" << label(item.decl) << " primary=" << label(item.primary)
            << " secondary=" << label(item.secondary) << " selectable=" << bool(roster && roster->resolve(item.token));
        if (id && (item.primary || item.secondary)) {
            const auto families = ownedFamilies(memory, player, item.decl, id->modifier, resolve);
            line << " pair=" << (families ? "verified" : "unavailable");
            if (families) line << " selected=" << families->selected;
        }
        if (id) for (unsigned index = 1; index <= 10; ++index) {
            const auto* saved = session.get(index);
            if (!saved || !saved->actionDeadlines || saved->actionDeadlines->token != item.token) continue;
            const auto& wanted = *saved->actionDeadlines;
            line << " slot" << index << "=";
            if (id->sameItem(wanted)) line << "match";
            else if (wanted.definition != id->definition) line << "changed";
            else {
                const auto next = alternateFamily(memory, player, item.decl, id->modifier, wanted.modifier, resolve);
                line << (next ? "family-" + std::to_string(*next) : "unverified");
            }
        }
        services.log(line.str().c_str());
    }
}

// A load may precede the engine's first update with the held command. Bind
// only the same item and both of its overrides, with the original load time.
// An unheld command permits an immediate match, never a delayed replay.
static void captureLoop(const WallMemory& memory, const GraphLookup& lookup, PlayerState& state,
    const PlayerStateServices& services) {
    if (!state.continuingAttack || !state.moduleAction || !state.handPhase || !state.held ||
        (state.held->buttons & HeldActions::weapon) != HeldActions::attack ||
        state.moduleAction->chargeState || !state.moduleAction->values.empty()) return;
    const auto& saved = state.moduleAction->clocks;
    const char* why = "missing";
    const auto snapshot = loop_detail::inspect(memory, state.life.player, lookup, *state.handPhase,
        saved, 0, [&](uintptr_t a) { return timerResourceName(memory, a, lookup); }, why, true);
    if (snapshot) state.loopPrefix = snapshot->rhythm.prefix(saved.item.front(),
        snapshot->history.itemTrack, state.tick);
    services.log((std::string("Player loop: capture ") + why +
        " prefix=" + std::to_string(state.loopPrefix ? state.loopPrefix->count : 0)).c_str());
}

static bool bindModuleEntry(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    int64_t tick, PlayerStateSession& session, const PlayerStateServices& services, bool immediate = false) {
    auto entry = std::exchange(session.moduleEntry, PlayerStateSession::ModuleEntry{});
    const auto* saved = session.get(entry.slot);
    if (!saved || !saved->moduleAction || !saved->actionDeadlines || !saved->handPhase || !saved->selection ||
        session.blocked() || (!immediate && (session.pending() || session.hasRequest())) ||
        tick < entry.anchor || tick < entry.last || tick - entry.anchor > 250000 || entry.attempts >= 32 ||
        !services.idle() || !labAppAvailable()) return true;
    if (tick == entry.last) {
        session.moduleEntry = entry;
        return true;
    }
    const auto& life = saved->life;
    const auto player = life.player;
    const auto& h = *saved->handPhase;
    const auto& wanted = *saved->moduleAction;
    auto log = [&](const char* reason) {
        services.log(("Player module: slot=" + std::to_string(entry.slot) + " attempt=" +
            std::to_string(entry.attempts) + " delay=" + std::to_string(tick - entry.anchor) +
            " result=" + reason).c_str());
    };
    if (!immediate) {
        if (!entry.buttons || !session.input.enabled() ||
            (session.input.active.buttons & entry.buttons) != entry.buttons) return true;
        InputFrame frame;
        if (!frame.read(memory, base, life) || !localInputFrame(memory, base, life.level.map, player, frame.controller))
            return true;
        const auto cmd = frame.capture();
        if (!cmd || (cmd->buttons & entry.buttons) != entry.buttons) return true;
    }
    ++entry.attempts;
    entry.last = tick;
    auto wait = [&](const char* reason) {
        if (entry.buttons && entry.attempts < 32) session.moduleEntry = entry;
        if (!entry.buttons || entry.attempts == 1 || entry.attempts == 8 || entry.attempts == 32) log(reason);
        return true;
    };
    if (!samePlayer(memory, base, life) || !ordinaryGameplay(memory, player) ||
        !gameplayVisible(memory, base, kProfile11) || !windupServices(memory, base, lookup) ||
        !modelClockLayoutMatches(lookup)) return true;
    PlayerState now;
    now.life = life;
    now.tick = tick;
    captureHands(memory, base, lookup, now);
    if (!now.handPhase || !now.selection || now.selection->primary != h.held ||
        now.handPhase->held != h.held || now.handPhase->switching || now.handPhase->queued) {
        if (immediate) return wait("equip");
        log("changed-owner");
        return true;
    }
    LiveAction item;
    if (readAction(memory, base, lookup, player, h.held, item)) return wait("missing-owner");
    const auto identity = item.deadlines(memory, lookup, tick);
    if (!identity || !identity->sameItem(*saved->actionDeadlines)) {
        log("changed-module");
        return true;
    }
    if (now.handPhase->node != h.node || item.sample.mode != wanted.mode) return wait("native-entry");
    const auto params = actionParameters(memory, item.address, item.sample, [&] { return item.bound(memory); });
    if (!params) return wait("parameters");
    std::optional<WindupPlan> plan;
    int64_t stagedShift = -1;
    if (saved->loopPrefix && entry.buttons == HeldActions::attack) {
        if (immediate || !item.sample.attackInput) return wait("loop-entry");
        if (item.sample.charge || item.sample.inhibited[0] || item.sample.release[0] ||
            !item.sample.allowed || !item.sample.canShoot || !params->values.empty() ||
            !now.handPhase->route || !h.route || !(*now.handPhase->route == *h.route)) return wait("loop-route");
        const auto delta = entry.anchor - h.sampled;
        const char* why = "missing";
        const auto live = loop_detail::inspect(memory, player, lookup, *now.handPhase, wanted.clocks,
            delta, [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); }, why);
        if (!live) return wait(why);
        const auto& track = live->history.itemTrack;
        const auto& clip = wanted.clocks.item.front();
        const auto early = live->rhythm.beforeFirst(*saved->loopPrefix, clip, live->item, track,
            h.sampled, entry.anchor, tick, saved->actionDeadlines->fireAt[0], identity->fireAt[0]);
        if (!early && !live->rhythm.canJoin(*saved->loopPrefix, clip, live->item, track,
                h.sampled, entry.anchor, tick)) return wait("loop-window");
        const auto shift = early.value_or(delta);
        plan.emplace();
        if (entry.loopShift >= 0) {
            // The first event must have been issued by the game. A due
            // time is only moved along with this exact live occurrence.
            if (early || track.rows.size() != 1 || live->item.start != clip.start + entry.loopShift ||
                now.handPhase->start != h.start + entry.loopShift) return wait("loop-first");
            const auto deadline = live->rhythm.nextDeadline(*saved->loopPrefix, live->item,
                track.rows.front(), identity->fireAt[0], saved->actionDeadlines->fireAt[0] + delta, tick);
            if (!deadline) return wait("loop-deadline");
            plan->add(item.address + fireDeadlineOffset, identity->fireAt[0], *deadline);
        } else if (early) stagedShift = shift;
        for (const auto& c : live->edits.clocks) plan->add(c.address, c.before, c.after - delta + shift);
        plan->add(player + hands + 0xfa8 + 0x600, now.handPhase->start, h.start + shift);
    } else if (entry.timerOnly) {
        if (immediate) return wait("native-entry");
        if (tick - entry.anchor > 150000 || item.sample.charge == 3) {
            log(item.sample.charge == 3 ? "native-completion" : "timer-timeout");
            return true;
        }
        plan = planFreshCharge(memory, item.address, wanted, h.sampled, entry.anchor, tick,
            item.sample, *params);
    } else {
        if (item.sample.charge != wanted.chargeState) return wait("native-entry");
        auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
        const auto clocks = planModelClocks(memory, player, h, wanted.clocks, *now.handPhase, entry.anchor, resolve);
        if (!clocks) return wait("trees-or-events");
        plan = planModuleAction(memory, item.address, wanted, h.sampled, entry.anchor, tick,
            item.sample, *params, *clocks);
    }
    if (!plan) return wait("action");
    if (plan->edits.empty()) {
        log("aligned");
        return true;
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!clock.valid || clock.ticks != tick || !samePlayer(memory, base, life) || !labAppAvailable() ||
        !services.idle() || (!immediate && session.hasRequest())) return true;
    auto bound = [&] {
        int mode = -1, charge = -1;
        return item.bound(memory) && memory.get(item.address + 0x19d0, mode) && mode == wanted.mode &&
            memory.get(item.address + 0x3144, charge) && charge == item.sample.charge;
    };
    const auto write = applyWindup(*plan, [&](const WindupEdit& x, int64_t expected) {
        int64_t value = 0;
        return bound() && writableScalar(x.at, x.width) && memory.read(x.at, &value, x.width) && value == expected;
    }, [&](const WindupEdit& x, int64_t before, int64_t after) {
        return bound() && exchangeWindup(x, before, after);
    });
    if (stagedShift >= 0 && write == WriteResult::Confirmed) {
        entry.loopShift = stagedShift;
        session.moduleEntry = entry;
        log("loop-staged");
        return true;
    }
    const char* success = entry.timerOnly ? "timer-applied" : "applied";
    log(write == WriteResult::Confirmed ? success : write == WriteResult::Uncertain ? "uncertain" :
        write == WriteResult::RolledBack ? "rollback" : "refused");
    return write != WriteResult::Uncertain;
}

static bool bindChargeEntry(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    int64_t tick, PlayerStateSession& session, const PlayerStateServices& services) {
    auto entry = std::exchange(session.chargeEntry, PlayerStateSession::ChargeEntry{});
    const auto* saved = session.get(entry.slot);
    if (!saved || !saved->blade || !saved->handPhase || !session.input.enabled() ||
        session.blocked() || session.pending() || session.hasRequest() || tick < entry.last ||
        tick - entry.anchor > 150000 || entry.attempts >= 24) return true;
    if (tick == entry.last) {
        session.chargeEntry = entry;
        return true;
    }
    const auto& life = saved->life;
    const auto player = life.player;
    InputFrame frame;
    if (!frame.read(memory, base, life) || !frame.capture() || !(frame.capture()->buttons & HeldActions::mod) ||
        !localInputFrame(memory, base, life.level.map, player, frame.controller) || !ordinaryGameplay(memory, player))
        return true;
    entry.last = tick;
    ++entry.attempts;
    auto live = sampleHandPhase(memory, player, tick);
    if (!live || live->held != saved->handPhase->held || live->node != 138) {
        session.chargeEntry = entry;
        if (entry.attempts == 1 || entry.attempts == 10)
            services.log(("Player join: waiting for native charge node=" + std::to_string(live ? live->node : -1)).c_str());
        return true;
    }
    auto resolve = [&](uintptr_t a) { return timerResourceName(memory, a, lookup); };
    live->clips = sampleHandClips(memory, player, tick, resolve);
    auto blade = readBlade(memory, base, lookup, player, *live);
    const auto* previous = entry.priorEvent ? &*entry.priorEvent : nullptr;
    auto plan = blade ? planWindup(memory, player, *saved->handPhase, *saved->blade, *live, *blade,
        resolve, entry.anchor, previous) : std::nullopt;
    if (!plan) {
        session.chargeEntry = entry;
        if (entry.attempts <= 4 || entry.attempts == 12 || entry.attempts == 24)
            services.log(("Player join: candidate=" + std::to_string(blade && windupSample(*live, *blade, true)) +
                " entry=" + std::to_string(blade && joiningWindup(*saved->handPhase, *saved->blade, *live,
                    *blade, entry.anchor, previous)) + " priorParams=" +
                std::to_string(previous ? previous->values.size() : 0) + " age=" + std::to_string(tick - entry.anchor) + " " +
                live->describe()).c_str());
        return true;
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!clock.valid || clock.ticks != tick || !samePlayer(memory, base, life) || !labAppAvailable() ||
        session.hasRequest() || !ordinaryGameplay(memory, player) || !gameplayVisible(memory, base, kProfile11))
        return true;
    LiveAction owner;
    if (plan->eventOwner) {
        if (!previous || !saved->actionDeadlines ||
            readAction(memory, base, lookup, player, live->held, owner) ||
            owner.address != plan->eventOwner || owner.sample.started != blade->start) return true;
        const auto rebound = owner.deadlines(memory, lookup, tick);
        if (!rebound || !rebound->sameItem(*saved->actionDeadlines)) return true;
    }
    auto bound = [&] {
        if (!plan->eventOwner) return true;
        uintptr_t list = 0;
        int count = 0, capacity = 0;
        return owner.bound(memory) && memory.get(owner.address + 0x31f8, list) && list == plan->eventList &&
            memory.get(owner.address + 0x3200, count) && count == int(previous->values.size()) &&
            memory.get(owner.address + 0x3204, capacity) && capacity == plan->eventCapacity;
    };
    const auto write = applyWindup(*plan, [&](const WindupEdit& x, int64_t expected) {
        int64_t value = 0;
        return bound() && writableScalar(x.at, x.width) &&
            memory.read(x.at, &value, x.width) && value == expected;
    }, [&](const WindupEdit& x, int64_t before, int64_t after) {
        return bound() && exchangeWindup(x, before, after);
    });
    if (write == WriteResult::Confirmed)
        session.windup = {entry.slot, entry.anchor, entry.anchor, plan->priorEvents};
    services.log(("Player join: before=" + std::to_string(blade->percent) +
        " saved=" + std::to_string(saved->blade->percent) + " latency=" + std::to_string(tick - entry.anchor) +
        " edits=" + std::to_string(plan->edits.size()) + " eventParams=" +
        std::to_string(plan->eventOwner ? previous->values.size() : 0) + " result=" +
        (write == WriteResult::Confirmed ? "applied" : write == WriteResult::Uncertain ? "uncertain" : "skipped")).c_str());
    return write != WriteResult::Uncertain;
}

// Only retain recent airborne values. A snapshot can bind one of them
// to the same avatar's engine timestamp, even on the first save.
static void rememberApproach(PlayerStateSession& session) {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const WallMemory memory;
    PlayerLifetime life;
    uintptr_t map = 0, player = 0, type = 0;
    uint8_t ground = 1;
    if (!memory.get(base + 0x6128718, map) || !map ||
        !memory.get(map + kProfile11.mapPlayerOffset, player) || !player ||
        !memory.get(player, type) || type != base + kProfile11.playerVtableRva ||
        !memory.get(player + groundPlane, ground) ||
        playerMotion(memory, player) != PlayerMotion::Normal) return;
    std::optional<traversal::Phase> climb;
    const bool contact = traversal::phase(memory, player, traversal::Climb, climb) && climb &&
        climb->state == 2 && climb->previous == 1;
    if (ground && !contact) return;
    life.level = readLevelIdentity(memory, base, kProfile11);
    life.player = player;
    if (!life.level || life.level.map != map || life.level.name.rfind("game/sp/", 0) != 0 ||
        !memory.get(player + 0x4bb0, life.spawned) || !memory.get(player + 0x15998, life.respawns)) return;
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!clock.valid) return;
    if (contact) {
        auto& history = session.approaches;
        if (history.map != map || history.player != player || history.birth != life.spawned) {
            history = {};
            history.map = map;
            history.player = player;
            history.birth = life.spawned;
        }
        traversal::Contact c;
        c.found = clock.ticks;
        const auto wall = player + traversal::owners[traversal::Climb].offset;
        if (memory.get(wall + 0x1470, c.origin) && memory.get(wall + 0x139c, c.angles) &&
            c.valid(clock.ticks) && samePlayer(memory, base, life)) history.wall = c;
        return;
    }
    traversal::Approach a;
    a.tick = clock.ticks;
    if (!memory.get(player + motion + 12, a.origin) || !memory.get(player + physics + 0x480c, a.needsRelease) ||
        !visitApproach(a, [&](uint32_t offset, auto& v) { return memory.get(player + offset, v); }) || !a.valid()) return;
    InputFrame frame;
    if (frame.read(memory, base, life)) {
        const auto cmd = frame.capture();
        a.forward = cmd && (cmd->buttons & HeldActions::forward);
    }
    const auto end = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (end.valid && end.ticks == a.tick && samePlayer(memory, base, life))
        session.approaches.observe(map, player, life.spawned, a);
}

static traversal::Sample readTraversal(const WallMemory& memory, const GraphLookup& lookup,
    uintptr_t player, int64_t tick) {
    return traversal::sample(memory, player, tick, lookup,
        [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); });
}

// Ask a bound mechanic to leave using its own abort/deactivate path.
// Even after a successful call, wait for both the FSM and PM_EXPLICIT
// to go away. In particular a bar release can take several game ticks.
static bool callTraversal(uintptr_t entry, uintptr_t owner, int duration = 0) {
    __try {
        if (duration) reinterpret_cast<void(*)(uintptr_t, int)>(entry)(owner, duration);
        else reinterpret_cast<void(*)(uintptr_t)>(entry)(owner);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

template<class InspectSync>
static WriteResult releaseTraversal(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, int64_t tick, const PlayerStateServices& services, InspectSync inspectSync) {
    using namespace traversal;
    PlayerState current;
    LiveResources live;
    if (!capture(memory, base, lookup, current, live, false, true).empty() ||
        !current.traversal || current.tick != tick || live.dashActive ||
        (!saved.sync && !saved.compatible(current)))
        return WriteResult::Refused;
    const auto& f = *current.traversal;
    const auto player = current.life.player;
    auto same = [&](uintptr_t at, auto value) {
        decltype(value) actual{};
        return memory.get(at, actual) && actual == value;
    };
    uintptr_t third = 0;
    if (!memory.get(player + 0x70a8, third) || !third || third > UINTPTR_MAX - 0x3100 ||
        !same(third + 0x2b28, player) || !same(third + 0x30b8, uint8_t{})) return WriteResult::Refused;
    auto code = [&](uintptr_t rva, size_t length, uint64_t hash) {
        return playerCodeMatches(memory, base + rva, length, hash);
    };
    auto kind = f.releaseKind();
    if (!kind) return WriteResult::Refused;
    auto owner = player + owners[*kind].offset;
    uintptr_t entry = 0;
    if (*kind == Ledge && same(owner, base + 0x297c408) &&
        code(0x16892d0, 0xce, 0xe27d1db826fe7db5ull) && code(0x168fca0, 0x270, 0x996a617dde6ac62aull))
        entry = base + 0x16892d0;
    if (*kind == Climb && same(owner, base + 0x297e7a8) && same(owner + 0x15f0, third) &&
        same(owner + 0x1330, uint8_t{}) && code(0x169d5e0, 128, 0x34a155ca77861326ull) &&
        code(0x169d660, 0x322, 0x5314e21c68048814ull)) entry = base + 0x169d5e0;
    if (*kind == Bar && same(owner, base + 0x297b630) &&
        code(0x1685a70, 0x63, 0x3227380fccda1d95ull)) entry = base + 0x1685a70;
    if (!entry || (saved.sync && !sync_traversal::canRelease(saved, current, inspectSync)))
        return WriteResult::Refused;
    const auto now = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
    if (!now.valid || now.ticks != tick || !services.idle() || !inputForeground() ||
        playerMotion(memory, player, 6) != PlayerMotion::Normal || !samePlayer(memory, base, current.life))
        return WriteResult::Refused;
    return callTraversal(entry, owner) ? WriteResult::Confirmed : WriteResult::Uncertain;
}

static bool autoAttachWall(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerLifetime& life, int64_t tick, const traversal::ReleaseWait& release = {}) {
    using namespace traversal;
    const auto wall = life.player + owners[Climb].offset;
    uintptr_t table = 0, fsm = 0;
    int64_t deadline = 0;
    int state = -1;
    std::optional<Phase> active;
    if (!layout(lookup) || !phase(memory, life.player, Climb, active) || active ||
        !memory.get(wall, table) || table != base + 0x297e7a8 ||
        !memory.get(wall + 0x138, fsm) || !fsm || !memory.get(fsm + 12, state) || state != 1 ||
        !hudField(lookup, owners[Climb].type, "autoAttachTime", timeType, 0x1310, 8) ||
        !memory.get(wall + 0x1310, deadline) || deadline > tick ||
        !playerCodeMatches(memory, base + 0x16a6880, 0x4d, 0xb303a141573335bdull) ||
        !playerCodeMatches(memory, base + 0x16a665a, 0x97, 0x2423b264da25d480ull) ||
        !playerCodeMatches(memory, base + 0x16a6970, 0x240, 0x8903a2eca563eb8dull) ||
        !samePlayer(memory, base, life)) return false;
    const auto type = owners[Climb].type;
    int64_t disconnected = 0;
    float delay = 0;
    std::optional<int64_t> expired;
    if (release.wallExit &&
        hudField(lookup, type, "disconnectFromWallTime", timeType, 0x12e0, 8) &&
        hudField(lookup, type, "reconnectToWallDelaySec", "float", 0x16a0, 4) &&
        memory.get(wall + 0x12e0, disconnected) && memory.get(wall + 0x16a0, delay)) {
        expired = release.reconnect(tick, disconnected, delay);
        if (expired && (!writableScalar(wall + 0x12e0, 8) ||
            !exchangeGameClock(wall + 0x12e0, disconnected, *expired))) return false;
    }
    if (callTraversal(base + 0x16a6880, wall, 80)) return true;
    if (expired) exchangeGameClock(wall + 0x12e0, *expired, disconnected);
    return false;
}

// After placement the next physics step must be able to acquire the
// saved contact. A cooldown left behind by a later exit belongs to the
// discarded timeline. Match the dormant owner and attachment first.
static void allowContact(const WallMemory& memory, const GraphLookup& lookup, uintptr_t player,
    const traversal::Frame& f, int64_t tick) {
    using namespace traversal;
    const auto kind = f.releaseKind();
    std::optional<Phase> active;
    if (!kind || (*kind != Bar && *kind != Ledge) || !layout(lookup) ||
        !phase(memory, player, *kind, active) || active) return;
    const auto& spec = owners[*kind];
    const auto owner = player + spec.offset;
    int64_t until = 0, since = 0;
    uintptr_t deadline = 0;
    if (*kind == Bar) {
        uintptr_t machine = 0;
        uint32_t trigger = 0;
        int state = -1;
        if (!hudField(lookup, spec.type, "lastUsedMonkeyBarWaitTime", timeType, 0xe0, 8) ||
            !hudField(lookup, spec.type, "uniqueTimeStamp", timeType, 0x128, 8) ||
            !hudField(lookup, spec.type, "lastUsedMonkeyBar",
                "idManagedClassPtr < idTrigger_GorillaBar >", 0xe8, 32) ||
            !memory.get(owner + spec.state, machine) || !machine || !memory.get(machine + 12, state) || state != 1 ||
            !memory.get(owner + 0xe8, trigger) || !trigger || trigger != f.bar.trigger ||
            !memory.get(owner + 0x128, since)) return;
        deadline = owner + 0xe0;
    } else {
        Vec3 destination{}, align{};
        if (!hudField(lookup, spec.type, "canGrabTime", timeType, 0x4ea0, 8) ||
            !hudField(lookup, spec.type, "grabEndTime", timeType, 0x4eb8, 8) ||
            !hudField(lookup, spec.type, "worldOriginDestination", "idVec3", 0x4f0c, 12) ||
            !hudField(lookup, spec.type, "bodyAlignPos", "idVec3", 0x4ef4, 12) ||
            !point(memory, owner + 0x4f0c, destination) || !point(memory, owner + 0x4ef4, align) ||
            !matchingLedge(f, destination, align) || !memory.get(owner + 0x4eb8, since)) return;
        deadline = owner + 0x4ea0;
    }
    if (memory.get(deadline, until) && pendingContact(since, until, tick) &&
        writableScalar(deadline, 8)) exchangeGameClock(deadline, until, tick - 1);
}

static void advanceContact(PlayerStateSession& session) {
    using namespace traversal;
    auto& q = session.resumeTraversal;
    const auto* snapshot = session.get(q.slot);
    if (!q.slot || q.anchor || !snapshot || !snapshot->traversal || session.blocked() || session.pending() ||
        session.hasRequest() || session.input.active.buttons || !inputForeground()) return;
    const auto& f = *snapshot->traversal;
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const WallMemory memory;
    const auto& life = snapshot->life;
    const auto kind = f.releaseKind();
    std::optional<Phase> active;
    if (!kind || *kind == Bar || !samePlayer(memory, base, life) ||
        !phase(memory, life.player, *kind, active)) return;
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!clock.valid || (q.last && clock.ticks != q.last) || (!q.last && clock.ticks != q.placed)) return;
    const auto direction = activationAxis(f, active, q.impulses, clock.ticks - q.placed);
    if (!direction || !inputCodeMatches(memory, base)) return;
    if (*kind == Ledge && !ordinaryGameplay(memory, life.player)) return;
    if (*kind == Climb) {
        const auto owner = life.player + owners[Climb].offset;
        Vec3 normal{}, anchor{};
        if (!point(memory, owner + 0x1404, normal) || !point(memory, owner + 0x1434, anchor) ||
            !pose_detail::nearPoint(f.climb.normal, normal) || !pose_detail::nearPoint(f.climb.anchor, anchor))
            return;
    }
    q.pulse = frameInput.arm(memory, base, life, HeldActions{direction}, false);
    if (q.pulse) ++q.impulses;
}

static bool readTraversalItem(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, PlayerState& live, LiveAction& item) {
    if (saved.actionDeadlines) {
        if (readAction(memory, base, lookup, live.life.player, saved.actionDeadlines->token, item))
            return false;
        live.actionDeadlines = item.deadlines(memory, lookup, live.tick);
    }
    return traversal::sameEquipment(saved, live);
}

// Independent readback. The placement step may precede the seek by several
// ticks, so the four deadlines must match the latter anchor.
static const char* observedActionClocks(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, int64_t anchor, int64_t tick) {
    if (!saved.actionDeadlines) return "absent";
    auto expected = *saved.actionDeadlines;
    if (anchor < saved.tick || tick < anchor || !expected.valid(saved.tick)) return "invalid";
    expected.rebase([&](int64_t& value) { if (value > 0) value += anchor - saved.tick; });
    LiveAction item;
    if (readAction(memory, base, lookup, saved.life.player, expected.token, item)) return "missing";
    const auto now = item.deadlines(memory, lookup, tick);
    if (!now || !now->sameItem(expected) || !item.bound(memory)) return "changed";
    const bool match = traversal::actionClocksMatch(memory, item.address, expected, tick);
    if (!item.bound(memory)) return "changed";
    return match ? "match" : "drift";
}

static WriteResult commitTraversal(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& live, const WindupPlan& plan, const PlayerStateServices& services,
    const LiveAction* item = nullptr) {
    const auto now = readGameTimerClock(memory, base, kProfile11, live.life.level, flame);
    const auto player = live.life.player;
    if (!now.valid || now.ticks != live.tick || !samePlayer(memory, base, live.life) || !services.idle() ||
        !inputForeground() || playerMotion(memory, player, 6) != PlayerMotion::Normal || !live.traversal ||
        !traversal::pose_detail::current(memory, lookup, player, *live.traversal)) return WriteResult::Refused;
    const auto bound = [&] { return !live.actionDeadlines || (item && item->bound(memory)); };
    if (live.actionDeadlines && (!bound() || !traversal::actionClocksMatch(memory, item->address,
        *live.actionDeadlines, live.tick) || !bound())) return WriteResult::Refused;
    // A validated load of the already current tick needs no exchanges.
    if (plan.edits.empty()) return WriteResult::Confirmed;
    return applyWindup<128>(plan, [&](const WindupEdit& edit, int64_t expected) {
        int64_t value = 0;
        return bound() && writableScalar(edit.at, edit.width) &&
            memory.read(edit.at, &value, edit.width) && value == expected;
    }, [&](const WindupEdit& edit, int64_t before, int64_t after) {
        return bound() && exchangeWindup(edit, before, after);
    });
}

// Retain the current owner only if no placement, ability change, equipment
// change, AI membership transition or health change is necessary. A failed
// preflight falls back to the ordinary release and re-entry path.
static WriteResult seekBoundTraversal(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, unsigned slot, int64_t tick, PlayerStateSession& session,
    const traversal::History::Activation& previousActivation, const PlayerStateServices& services,
    std::string& scope) {
    using namespace traversal;
    PlayerState live;
    LiveResources resources;
    if (!saved.traversal || !saved.world || saved.temporaryPose ||
        !capture(memory, base, lookup, live, resources, false, true).empty() ||
        !live.traversal || !sameActivation(*saved.traversal, *live.traversal, previousActivation) ||
        live.tick != tick || !saved.compatible(live) || !saved.atPose(live) ||
        !resources.bound(memory, live)) return WriteResult::Refused;
    const auto player = live.life.player;
    auto resolve = [&](uintptr_t a) { return timerResourceName(memory, a, lookup); };
    auto& b = *live.traversal;
    b.aligned = sampleAligned(memory, lookup, player, b, tick, resolve);
    b.contact = contact(memory, lookup, player, b, tick);
    auto plan = planAligned(memory, lookup, player, saved, live, tick, resolve);
    if (!plan.ready || !appendController(plan, *saved.traversal, b, player, saved.tick, tick))
        return WriteResult::Refused;
    captureHands(memory, base, lookup, live);
    LiveAction item;
    if (!readTraversalItem(memory, base, lookup, saved, live, item)) return WriteResult::Refused;
    const auto pose = planPose(memory, lookup, player, saved, live, tick, resolve);
    const bool blending = !std::strcmp(pose.handsStatus, "blend") ||
        !std::strcmp(pose.handsStatus, "transition");
    auto counters = previousActivation.matches(*saved.traversal, b.activationTick()) ?
        previousActivation.rebound : std::vector<uint8_t>{};
    const auto mixStatus = blending ? blend::seek(memory, lookup, saved, live, tick, resolve, &plan,
        counters.empty() ? nullptr : &counters) : "inactive";
    const bool sought = !mixStatus;
    // If a committed event separates the two samples, the old handler
    // must keep its receipts. Re-enter with a new handler when possible.
    const auto& frame = *saved.traversal;
    const bool reenter = blending && mixStatus && !std::strcmp(mixStatus, "mix.events") &&
        enterable(frame) && blend::loopingOrigin(frame);
    const bool liveBlend = blending && !sought && !reenter && !frame.handBlend && sameHandBlend(saved, live);
    if (blending) services.log(("Player traversal: " + std::string(sought ? "mix.ready" : mixStatus)).c_str());
    if (!sought && !liveBlend && !pose.handsReady && std::strcmp(pose.handsStatus, "observed.end"))
        return WriteResult::Refused;
    if (!liveBlend) plan.edits.insert(plan.edits.end(), pose.edits.begin(), pose.edits.end());
    const auto target = saved.atTick(tick);
    if (!target.valid() || !appendActionClocks(plan, target, live, item.address)) return WriteResult::Refused;
    if (!visitRestorable(target, [&](auto field, const auto& value) {
        const auto at = resources.address(field);
        using T = std::decay_t<decltype(value)>;
        T before{};
        if (!at || !memory.get(at, before)) return false;
        if (!std::memcmp(&before, &value, sizeof(value))) return true;
        if constexpr (std::is_same_v<T, int64_t>) {
            plan.add(at, before, value);
            return true;
        } else if constexpr (std::is_same_v<T, Vec3>) {
            plan.add(at, before.x, value.x);
            plan.add(at + 4, before.y, value.y);
            plan.add(at + 8, before.z, value.z);
            return true;
        } else {
            return false;
        }
    })) return WriteResult::Refused;
    const auto world = sampleWorld(memory, base, lookup, live.life.level, tick);
    if (!world) return WriteResult::Refused;
    const auto members = population::compare(*saved.world, *world);
    if (!members.changes.empty()) return WriteResult::Refused;
    const auto actors = planActorHealth(*saved.world, *world);
    if (!actors.changes.empty() || !resources.bound(memory, live) || !labAppAvailable())
        return WriteResult::Refused;
    const auto outcome = commitTraversal(memory, base, lookup, live, plan, services, &item);
    if (outcome != WriteResult::Confirmed) return outcome;
    session.recordApplied(slot, tick);
    session.resumeTraversal = {slot, tick, tick, session.captureIds[slot - 1]};
    session.resumeTraversal.boundBody = !liveBlend && pose.bodyReady;
    session.traversalPose = {{slot, 0, tick, tick, session.loadId}, saved.tick, session.captureIds[slot - 1]};
    session.resumeTraversal.liveHandBlend = liveBlend;
    session.resumeTraversal.soughtBlend = sought;
    if (sought) session.resumeTraversal.rebound = std::move(counters);
    if (members.missing || members.conflict || members.unsupported || actors.unmatched)
        services.log(("Player traversal: " + members.describe() + " unmatched=" +
            std::to_string(actors.unmatched)).c_str());
    const auto& life = live.life;
    session.approaches.restored(*saved.traversal, tick - saved.tick, life.level.map, player, life.spawned,
        previousActivation, b.activationTick());
    live.traversal = readTraversal(memory, lookup, player, tick).frame;
    if (!restoreActorMotion(memory, base, lookup, live, actors, services, session, scope))
        return WriteResult::Uncertain;
    return WriteResult::Confirmed;
}

// A second setviewpos during a ledge grab detaches the player. A write to
// current.worldOrigin alone is discarded by Havok on the next step.
static bool placeGripBody(uintptr_t base, uintptr_t body, const Vec3& origin) {
    __try {
        auto* p = reinterpret_cast<void*>(body);
        reinterpret_cast<void(*)(void*, const Vec3*, int)>(base + traversal::setPlayerOrigin)(p, &origin, -1);
        // Same hknpWorld position update and body-id getter as the AI
        // placement adapter. The queued transform alone lags one step.
        reinterpret_cast<void(*)(void*, const Vec3*)>(base + aiPlaceBody)(p, &origin);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static WriteResult alignGrip(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, int64_t tick, Vec3 origin, const PlayerStateServices& services) {
    using namespace traversal;
    const auto& life = saved.life;
    const auto player = life.player;
    const auto& source = *saved.traversal;
    if (sameVector(saved.origin, origin)) return WriteResult::Refused;
    if (!actorMotionLayoutMatches(lookup) || !actorMotionCodeMatches(memory, base) ||
        !playerCodeMatches(memory, base + setPlayerOrigin, 642, 0x0bec5dd8ac102140ull) ||
        !playerCodeMatches(memory, base + 0xa47730, 588, 0x4f49ada3a3dfe6caull) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + setPlayerOrigin)) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + aiPlaceBody))) return WriteResult::Refused;
    const auto live = readTraversal(memory, lookup, player, tick);
    ActorBody before;
    PhysicsQueue queue;
    const auto worker = actorQueueIndex(memory, base);
    if (!live.frame || !stationaryGrip(source, *live.frame, saved.origin, origin) ||
        source.activationTick() + (tick - saved.tick) != live.frame->activationTick() ||
        !readGripBody(memory, base, life.level.map, player, before) || !sameVector(before.origin, origin) ||
        !sameVector(before.velocity, {}) || !sameVector(saved.velocity, {}) ||
        !readPhysicsQueue(memory, base, before.physics, life.level.map, worker, queue) ||
        !gripQueueRoom(queue)) return WriteResult::Refused;
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!clock.valid || clock.ticks != tick || !samePlayer(memory, base, life) || !services.idle() ||
        !labAppAvailable() || !inputForeground() || playerMotion(memory, player, 6) != PlayerMotion::Normal ||
        actorQueueIndex(memory, base) != worker) return WriteResult::Refused;
    ActorBody after;
    if (!placeGripBody(base, before.physics, saved.origin) ||
        !readGripBody(memory, base, life.level.map, player, after) || !after.sameBody(before) ||
        !sameVector(after.origin, saved.origin) || !reachedActorOrigin(after.physicalOrigin, saved.origin))
        return WriteResult::Uncertain;
    return WriteResult::Confirmed;
}

static bool stepTraversal(const MeathookHudApi& api, const WallMemory& memory, uintptr_t base,
    const GraphLookup& lookup, int64_t tick,
    PlayerStateSession& session, const PlayerStateServices& services) {
    using namespace traversal;
    auto& q = session.resumeTraversal;
    const auto* saved = session.get(q.slot);
    auto report = [&](const char* status) {
        if (q.status && std::string(q.status) == status) return;
        q.status = status;
        services.log(("Player traversal: slot " + std::to_string(q.slot) + " dt=" +
            std::to_string(tick - q.placed) + " " + status).c_str());
    };
    auto stop = [&](const char* status) {
        report(status);
        q = {};
        return true;
    };
    // Only re-entry needs an earlier approach. A bound controller can
    // be checked even when the module first observed it after contact.
    if (!saved || !saved->traversal || (!q.anchor && !enterable(*saved->traversal)) ||
        q.revision != session.captureIds[q.slot - 1] || tick < q.placed || session.hasRequest() ||
        session.pending() || session.blocked()) return stop("superseded");
    if (!inputForeground() || !labAppAvailable() || !samePlayer(memory, base, saved->life)) return stop("interrupted");
    if (tick - q.placed > 1000000) return stop("unconfirmed");
    if (!services.idle() || !gameplayVisible(memory, base, kProfile11)) return true;
    if (q.last == tick || tick == q.placed) return true;
    q.last = tick;
    const auto player = saved->life.player;
    const auto& a = *saved->traversal;
    PlayerState live;
    live.life = saved->life;
    live.tick = tick;
    auto movement = readTraversal(memory, lookup, player, tick);
    live.traversal = std::move(movement.frame);
    if (!live.traversal) {
        if (q.anchor || tick - q.placed > (q.retried ? 235000 : 130000)) return stop("no contact");
        Vec3 origin{}, velocity{};
        int64_t autoAttach = 0;
        if (a.phases[Climb] && hudField(lookup, owners[Climb].type, "autoAttachTime", timeType, 0x1310, 8))
            memory.get(player + owners[Climb].offset + 0x1310, autoAttach);
        if (!q.retried && !q.hadContact && tick - q.placed >= contactRetryDelay &&
            !std::strcmp(movement.status, "inactive") && memory.get(player + motion + 12, origin) &&
            memory.get(player + motion + 24, velocity) && retryContact(a, q, tick, origin, velocity, autoAttach)) {
            InputFrame frame;
            const auto held = frame.read(memory, base, live.life) ? frame.capture() : std::nullopt;
            float height = 0, clearance = 0;
            if (!held || held->buttons || !ordinaryGameplay(memory, player) || !api.executeCommand ||
                !placementCodeMatches(memory, base) || !placementHeight(memory, base, height, clearance))
                return stop("contact.interrupted");
            auto target = *saved;
            placeContact(a, target);
            if (!target.valid()) return stop("invalid.approach");
            q.retried = true;
            report("contact.retry");
            api.executeCommand(target.viewCommand(height, clearance).c_str());
        }
        return true;
    }
    q.hadContact = true;
    auto& b = *live.traversal;
    if (a.mask() != b.mask()) return stop("other controller");
    auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
    if (q.anchor) {
        auto check = verifyAligned(memory, lookup, player, *saved, live, q.anchor, resolve);
        if (!std::strcmp(check, "verified")) {
            b.aligned = sampleAligned(memory, lookup, player, b, tick, resolve);
            b.contact = contact(memory, lookup, player, b, tick);
            if (!clocksMatch(a, b, q.anchor - saved->tick)) check = "drift.controller";
            else if (q.liveHandBlend) {
                captureHands(memory, base, lookup, live);
                return stop(sameHandBlend(*saved, live) ? "controller.confirmed.hands.live" :
                    "controller.confirmed.hands.changed");
            } else {
                captureHands(memory, base, lookup, live);
                const auto pose = planPose(memory, lookup, player, *saved, live, q.anchor, resolve);
                if (q.soughtBlend) {
                    const auto reason = blend::seek(memory, lookup, *saved, live, q.anchor, resolve, nullptr,
                        q.rebound.empty() ? nullptr : &q.rebound);
                    if (reason) return stop(reason);
                    check = "mix.verified";
                } else if (!pose.handsReady && std::strcmp(pose.handsStatus, "observed.end")) {
                    check = pose.handsStatus;
                }
                if (q.boundBody && !pose.bodyReady && std::strcmp(pose.bodyStatus, "observed.end"))
                    check = "unconfirmed.body";
                else if (!pose.edits.empty()) check = "drift.pose";
                else if (!std::strcmp(pose.handsStatus, "ready.live-weights") ||
                    (q.boundBody && !std::strcmp(pose.bodyStatus, "ready.live-weights")))
                    check = "partial.weights";
            }
        }
        auto verified = [&] { return !std::strcmp(check, "verified") || !std::strcmp(check, "mix.verified"); };
        if (verified() && saved->actionDeadlines &&
            std::strcmp(observedActionClocks(memory, base, lookup, *saved, q.anchor, tick), "match"))
            check = "unconfirmed.item-clocks";
        const bool expired = tick - q.anchor > 50000;
        if (verified() || expired) {
            Vec3 origin{};
            const auto d = saved->origin;
            if (memory.get(player + motion + 12, origin)) {
                const bool moving = a.phases[Climb] && a.phases[Climb]->state != 3;
                if (verified() && !(moving ? nearPlacement(d, origin) : reachedActorOrigin(origin, d)))
                    check = "drift.position";
                services.log(("Player traversal: slot " + std::to_string(q.slot) + " next delta=" +
                    std::to_string(origin.x - d.x) + "," + std::to_string(origin.y - d.y) + "," +
                    std::to_string(origin.z - d.z)).c_str());
            } else if (verified()) check = "missing.origin";
        }
        report(check);
        if (verified() || expired) q = {};
        return true;
    }
    if (playerMotion(memory, player, 6) != PlayerMotion::Normal) return true;
    const char* status = nullptr;
    b.aligned = sampleAligned(memory, lookup, player, b, tick, resolve, &status);
    if (!b.aligned) { report(status); return true; }
    b.contact = contact(memory, lookup, player, b, tick);
    if (!b.contact) { report("missing.controller"); return true; }

    auto commit = [&](const WindupPlan& plan) {
        return commitTraversal(memory, base, lookup, live, plan, services);
    };
    auto intermediate = [&](const WindupPlan& plan, const char* stage) {
        const auto result = commit(plan);
        if (result == WriteResult::Uncertain) {
            stop("uncertain");
            return false;
        }
        report(result == WriteResult::Confirmed ? stage : "entry.unchanged");
        return true;
    };
    if (sameWall(a, b) && b.climb.attached >= q.placed) {
        if (const auto step = mountStep(a, b, saved->tick, tick)) {
            const auto plan = approachEvent(memory, lookup, player, live, step, resolve);
            if (plan.ready) return intermediate(plan, "mount.advance");
        }
        const auto& spec = owners[Climb];
        float delay = 0;
        if (hudField(lookup, spec.type, "initialMovementDelaySec", "float", 0x16cc, 4) &&
            memory.get(player + spec.offset + 0x16cc, delay) &&
            restoreAttachment(a, b, saved->tick, tick, q.placed, delay)) {
            WindupPlan age;
            age.add(player + spec.offset + 0x12c0, b.climb.attached, a.climb.attached + (tick - saved->tick));
            return intermediate(age, "contact.age");
        }
    }
    if (!pose_detail::bound(a, b)) {
        report("attachment");
        return true;
    }
    auto plan = planAligned(memory, lookup, player, *saved, live, tick, resolve);
    if (!plan.ready) {
        if (plan.beforeEvent && a.phases[Ledge]) {
            const auto partial = approachEvent(memory, lookup, player, live, plan.beforeEvent, resolve);
            if (partial.ready) return intermediate(partial, "event.approach");
        }
        report(plan.status);
        return true;
    }
    captureHands(memory, base, lookup, live);
    const auto pose = planPose(memory, lookup, player, *saved, live, tick, resolve);
    const bool seekMix = a.handBlend && !pose.handsReady;
    if (seekMix) {
        q.rebound.clear();
        if (const auto why = blend::seek(memory, lookup, *saved, live, tick, resolve, &plan, &q.rebound)) {
            report(why);
            return true;
        }
    } else if (!pose.handsReady && std::strcmp(pose.handsStatus, "observed.end")) {
        report(pose.handsStatus);
        return true;
    }
    Vec3 origin{};
    if (!memory.get(player + motion + 12, origin)) return stop("missing.origin");
    const auto d = saved->origin;
    if (a.phases[Climb] && a.phases[Climb]->state != 3) {
        const auto dir = a.climb.direction;
        const float gap = (d.x - origin.x) * dir.x + (d.y - origin.y) * dir.y + (d.z - origin.z) * dir.z;
        if (gap > .015f) {
            if (!activationAxis(a, b.phases[Climb], q.impulses, tick - q.placed)) return stop("short.movement");
            report("movement");
            return true;
        }
    }
    if (!nearPlacement(d, origin)) return stop("drift.placement");
    if (!appendController(plan, a, b, player, saved->tick, tick)) { report("controller"); return true; }
    // Re-entry can span multiple steps. Bind to the actual seek tick,
    // discarding elapsed approach time only for the same held item.
    LiveAction item;
    if (!readTraversalItem(memory, base, lookup, saved->atTick(q.placed), live, item)) {
        report("changed.item");
        return true;
    }
    const auto target = saved->atTick(tick);
    if (!target.valid() || !appendActionClocks(plan, target, live, item.address)) return stop("changed.clocks");
    plan.edits.insert(plan.edits.end(), pose.edits.begin(), pose.edits.end());
    const auto outcome = commitTraversal(memory, base, lookup, live, plan, services, &item);
    if (outcome == WriteResult::Uncertain) { stop("uncertain"); return false; }
    if (outcome != WriteResult::Confirmed) return stop("unapplied");
    if (a.phases[Climb] && a.phases[Climb]->state != 3) report("position.moving");
    else if (sameVector(saved->origin, origin)) report("position.exact");
    else {
        const auto alignment = alignGrip(memory, base, lookup, *saved, tick, origin, services);
        if (alignment == WriteResult::Uncertain) {
            stop("uncertain.position");
            return false;
        }
        report(alignment == WriteResult::Confirmed ? "position.submitted" : "position.skipped");
    }
    q.anchor = tick;
    session.traversalPose = {{q.slot, 0, tick, tick, session.loadId}, saved->tick, q.revision};
    q.boundBody = pose.bodyReady;
    q.soughtBlend = seekMix;
    session.approaches.restored(a, tick - saved->tick, saved->life.level.map, player, saved->life.spawned);
    session.approaches.activation.rebound = q.rebound;
    services.log(("Player traversal: slot " + std::to_string(q.slot) + " hands=" +
        (seekMix ? "mix.rebound" : pose.handsStatus) + " body=" + pose.bodyStatus).c_str());
    services.log(("Player traversal: slot " + std::to_string(q.slot) + " approach delta=" +
        std::to_string(origin.x - d.x) + "," + std::to_string(origin.y - d.y) + "," +
        std::to_string(origin.z - d.z)).c_str());
    report("applied");
    return true;
}

static void observeTraversalPose(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    PlayerStateSession& session, int64_t tick, bool available, const PlayerStateServices& services) {
    auto& window = session.traversalPose;
    if (!window.active()) return;
    const auto& frames = window.frames;
    const auto* saved = session.get(frames.slot);
    const char* cancelled = nullptr;
    if (!available || session.blocked()) cancelled = "unavailable";
    else if (session.hasRequest() || session.pending()) cancelled = "superseded";
    else if (!saved || !saved->traversal || saved->tick != window.source ||
        session.captureIds[frames.slot - 1] != window.revision) cancelled = "slot";
    window.observe(tick, cancelled, [&](unsigned step, const char* missing) {
        const loss::Operation op{frames.operation, frames.slot, window.revision, window.source, frames.anchor};
        const auto prefix = op.prefix("traversal-pose") + "step=" + std::to_string(step) +
            " tick=" + std::to_string(tick) + " ";
        if (missing) return services.log((prefix + "missing." + missing).c_str());
        if (!services.idle()) return services.log((prefix + "missing.busy").c_str());
        if (!layoutMatches(lookup) || !samePlayer(memory, base, saved->life))
            return services.log((prefix + "missing.owner-or-layout").c_str());

        PlayerState live;
        live.life = saved->life;
        live.tick = tick;
        const auto player = live.life.player;
        auto movement = readTraversal(memory, lookup, player, tick);
        live.traversal = std::move(movement.frame);
        auto resolve = [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); };
        const auto aligned = traversal::verifyAligned(memory, lookup, player, *saved, live, frames.anchor, resolve);
        captureHands(memory, base, lookup, live);
        const auto itemClock = observedActionClocks(memory, base, lookup, *saved, frames.anchor, tick);
        const char* handMix = "absent";
        if (saved->traversal->handBlend && live.traversal) {
            auto& counters = session.approaches.activation.rebound;
            const auto reason = traversal::blend::seek(memory, lookup, *saved, live, frames.anchor, resolve,
                nullptr, counters.empty() ? nullptr : &counters);
            handMix = reason ? reason : "match";
        } else if (saved->traversal->handBlend) handMix = "detached";
        const auto handsClock = saved->handPhase && live.handPhase ?
            comparePlayback(*saved->handPhase, *live.handPhase, frames.anchor) : PlaybackCheck::Missing;
        const auto blend = describeBlend(memory, player, lookup, tick);
        Vec3 origin{};
        const bool position = memory.get(player + motion + 12, origin) &&
            std::isfinite(origin.x) && std::isfinite(origin.y) && std::isfinite(origin.z);
        const auto end = readGameTimerClock(memory, base, kProfile11, live.life.level, flame);
        if (!end.valid || end.ticks != tick || !samePlayer(memory, base, live.life))
            return services.log((prefix + "missing.owner-or-tick").c_str());

        // A moving character advances between samples. Report the signed
        // displacement from the slot without grading it as static drift.
        std::ostringstream line;
        line.imbue(std::locale::classic());
        line << prefix << "elapsed=" << tick - frames.anchor << " deltaM=";
        if (position) {
            line << origin.x - saved->origin.x << ',' << origin.y - saved->origin.y << ','
                << origin.z - saved->origin.z;
        } else line << "missing";
        line << " sample=" << movement.status << ' ' << loss::traversalDifference(*saved, live, frames.anchor)
            << " aligned=" << aligned << " itemClocks=" << itemClock << " handMix=" << handMix
            << " handsItemClock=(" << playbackName(handsClock) << ") " << blend;
        services.log(line.str().c_str());
    });
}

// A control follows an uninterrupted save. A verification follows a load.
// Both sample the same sections and neither is allowed to call a restore.
static void auditFrame(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, const loss::Operation& op, const PlayerStateServices& services,
    const char* stage, unsigned step, int64_t tick, const PlayerState* before = nullptr) {
    const auto prefix = op.prefix(stage) + "step=" + std::to_string(step) + " ";
    PlayerState live;
    if (before) {
        live = *before;
    } else {
        LiveResources resources;
        if (!layoutMatches(lookup) || !capture(memory, base, lookup, live, resources, true, true).empty() ||
            live.tick != tick || !(saved.life == live.life)) {
            services.log((prefix + "tick=" + std::to_string(tick) + " missing.player-or-tick").c_str());
            return;
        }
        live.world = sampleWorld(memory, base, lookup, live.life.level, tick);
        if (live.world) live.events = sampleEvents(memory, base, lookup, live.life.level, *live.world);
    }
    InputFrame input;
    if (inputLayoutMatches(lookup) && inputCodeMatches(memory, base) && input.read(memory, base, live.life))
        live.held = input.capture();
    captureHands(memory, base, lookup, live);
    const auto movement = readTraversal(memory, lookup, live.life.player, tick);
    live.traversal = movement.frame;
    sampleActorGraphs(memory, base, lookup, live);
    const auto action = actionStatus(memory, base, lookup, live);
    const auto serializer = serializerStatus(memory, base, lookup, live.life, tick);
    const auto clock = readGameTimerClock(memory, base, kProfile11, live.life.level, flame);
    if (!clock.valid || clock.ticks != tick || !samePlayer(memory, base, live.life)) {
        services.log((prefix + "tick=" + std::to_string(tick) + " incompatible.owner-or-tick").c_str());
        return;
    }
    const auto anchor = before ? tick : op.applied < 0 ? saved.tick : op.applied;
    if (saved.traversal || live.traversal) {
        services.log((op.prefix("traversal-check") + "step=" + std::to_string(step) +
            " sample=" + movement.status + " " + loss::traversalDifference(saved, live, anchor)).c_str());
    }
    services.log((prefix + loss::compare(saved, live, anchor) + " actionSample=" + action +
        " serializer=" + serializer).c_str());
    if (!before && (step <= 1 || step == 10 || step == 60)) {
        if (live.world && saved.world && op.applied >= 0) {
            services.log((op.prefix("population-check") + "step=" + std::to_string(step) + " " +
                population::compare(*saved.world, *live.world).describe()).c_str());
        }
        const auto history = live.handPhase ? observeMarkerHistory(memory, live.life.player, lookup,
            *live.handPhase, [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); }) :
            MarkerHistory::unavailable("missing.phase");
        services.log((op.prefix("pose") + "step=" + std::to_string(step) + " " +
            describeBlend(memory, live.life.player, lookup, tick) + " " + history.describe()).c_str());
    }
    if (!step || op.applied < 0) return;

    // Retain the original clock-only summary for comparisons with older logs.
    const auto result = saved.handPhase && live.handPhase
        ? comparePlayback(*saved.handPhase, *live.handPhase, anchor) : PlaybackCheck::Missing;
    size_t aligned = 0, different = 0, unavailable = 0;
    for (const auto& a : saved.actorAnimations) {
        const auto* b = loss::byIndex(live.actorAnimations, a.index);
        const auto check = b && saved.world && live.world &&
            loss::actorOwner(*saved.world, *live.world, a.index).matched()
            ? comparePlayback(a, *b, saved.tick, anchor, tick) : PlaybackCheck::Missing;
        if (check == PlaybackCheck::Aligned) ++aligned;
        else if (check == PlaybackCheck::Missing) ++unavailable;
        else ++different;
    }
    services.log(("Player playback: slot " + std::to_string(op.slot) + " step=" + std::to_string(step) +
        " elapsed=" + std::to_string(tick - anchor) +
        " wanted=" + std::to_string(saved.handPhase ? saved.handPhase->node : -1) +
        " actual=" + std::to_string(live.handPhase ? live.handPhase->node : -1) + " " + playbackName(result) +
        " AI aligned=" + std::to_string(aligned) + " different=" + std::to_string(different) +
        " unavailable=" + std::to_string(unavailable) + " op=" + std::to_string(op.id)).c_str());
}

static void observePlayback(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, const PlaybackWindow& window, uint64_t revision, const PlayerStateServices& services) {
    const loss::Operation op{window.operation, window.slot, revision, saved.tick, window.control ? -1 : window.anchor};
    auditFrame(memory, base, lookup, saved, op, services, window.control ? "control" : "verify",
        window.step, window.last);
}

static const char* selectionOutcome(SelectionResult result) {
    switch (result) {
    case SelectionResult::Current: return "unchanged";
    case SelectionResult::Instant: return "requested";
    case SelectionResult::Reset: return "reset";
    case SelectionResult::Refused: return "refused";
    case SelectionResult::Uncertain: return "uncertain";
    default: return "skipped";
    }
}

static std::string appliedSections(const PlayerStateSession& session, SelectionResult selection,
    const char* actorHealth, const std::optional<ActorPlan>& actors) {
    size_t actorClocks = 0;
    bool handsApplied = false;
    for (const auto& check : session.idleChecks) {
        if (check.held) handsApplied = true;
        else ++actorClocks;
    }
    std::ostringstream out;
    out << "player=confirmed world=" << (actors ? "partial" : "skipped")
        << " events=skipped selection=" << selectionOutcome(selection)
        << " hands=" << (handsApplied || session.windup.slot ? "clocks" :
            session.bindIdle.slot || session.chargeEntry.slot ? "pending" : "skipped")
        << " actorHp=" << actorHealth << " hpChanges=" << (actors ? actors->changes.size() : 0)
        << " moved=" << session.actorTrace.actors.size() << " actorClocks=" << actorClocks;
    return out.str();
}

static void observeActorMotion(const WallMemory& memory, uintptr_t base, const PlayerState& saved,
    const ActorTrace& trace, const PlayerStateServices& services) {
    if (!saved.world || trace.actors.empty()) return;
    const auto& level = saved.life.level;
    const ActorHealthBindings actors{memory, level, base};
    for (const auto& d : saved.world->details) {
        if (d.kind != WorldKind::Actor) continue;
        const auto prior = std::find_if(trace.actors.begin(), trace.actors.end(),
            [&](const auto& a) { return d.index == a.index; });
        if (prior == trace.actors.end()) continue;
        const auto* id = worldObject(*saved.world, d.index);
        uintptr_t entity = 0;
        ActorBody body;
        if (!id || !actors.address({*id, d.time, d.health, d.health}, d.health, &entity) ||
            !readActorBody(memory, base, level.map, entity, body)) {
            services.log(("Player motion: observation unavailable for index=" + std::to_string(d.index)).c_str());
            continue;
        }
        const auto distance = [](Vec3 a, Vec3 b) {
            return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
        };
        char info[260];
        sprintf_s(info, "Player motion: slot=%u step=%u index=%u elapsed=%lld moved=%.4f target=%.4f prior=%.4f controller=%.4f v=(%.3f,%.3f,%.3f)",
            trace.slot, trace.step, d.index, trace.last - trace.start, distance(d.origin, prior->origin),
            distance(body.physicalOrigin, d.origin), distance(body.physicalOrigin, prior->origin),
            distance(body.origin, d.origin), body.velocity.x, body.velocity.y, body.velocity.z);
        services.log(info);
    }
}
#endif

static WriteResult restoreActors(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& current, const ActorPlan& plan) {
    const auto clock = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
    if (!clock.valid || clock.ticks != current.tick || !labAppAvailable() ||
        !samePlayer(memory, base, current.life) || !actorLayoutMatches(lookup) ||
        !ordinaryGameplay(memory, current.life.player) || !gameplayVisible(memory, base, kProfile11))
        return WriteResult::Refused;
    ActorHealthBindings actors{memory, current.life.level, base};
    auto writable = [&](const ActorChange& item, float expected) -> uintptr_t {
        const auto address = actors.address(item, expected);
        return address && address % 4 == 0 && writableScalar(address, sizeof(float)) ? address : 0;
    };
    return applyActorHealth(plan, writable, [&](const ActorChange& item, float before, float after) {
        const auto address = writable(item, before);
        if (!address) return false;
        LONG oldValue, newValue;
        static_assert(sizeof(oldValue) == sizeof(float));
        std::memcpy(&oldValue, &before, sizeof(before));
        std::memcpy(&newValue, &after, sizeof(after));
        return InterlockedCompareExchange(reinterpret_cast<volatile LONG*>(address), newValue, oldValue) == oldValue;
    });
}

static WriteResult apply(const WallMemory& memory, uintptr_t base, const PlayerState& current, const PlayerState& saved,
    const LiveResources& live) {
    if (!saved.compatible(current) || !labAppAvailable() || !samePlayer(memory, base, current.life) ||
        !ordinaryGameplay(memory, current.life.player) || !live.bound(memory, current) ||
        !visitRestorable(current, [&](auto field, const auto& value) {
            return writableScalar(live.address(field), sizeof(value));
        })) return WriteResult::Refused;

    return restoreScalars(current, saved, [&](auto field, const auto& value) {
        unsigned char bytes[sizeof(value)]{};
        return memory.read(live.address(field), bytes, sizeof(bytes)) && !std::memcmp(bytes, &value, sizeof(value));
    }, [&](auto field, const auto& value) {
        return writeScalar(live.address(field), &value, sizeof(value));
    });
}

#if defined(LABPLUS_STATE_MODULE)
// Read the HP of participants from the same generation that was validated
// by samplePlayerSync. Role props have no health component. A dead target
// must not be made alive by merely rewinding its model.
static bool syncVitals(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerLifetime& life, SyncFrame& frame) {
    const auto layout = resolveEnemyTelemetryLayout(lookup);
    uintptr_t slots = 0, owner = 0;
    uint32_t count = 0;
    const auto table = life.level.map + kProfile11.mapEntitiesOffset;
    const auto playerHP = life.player + health;
    uint8_t dead = 0;
    float hp = 0;
    if (!layout.valid || !memory.get(table, slots) || !memory.get(table + 8, count) ||
        !count || count > 32768 || !event_detail::readableRange(slots, count * sizeof(event_detail::Slot)) ||
        !memory.get(playerHP + 0xe0, owner) || owner != life.player ||
        !memory.get(playerHP + 0xe8, dead) || dead || !memory.get(playerHP + 28, hp) || !(hp > 0)) return false;
    frame.health.push_back(hp);
    std::unordered_map<uint32_t, float> values;
    for (const auto& role : frame.scene.participants) {
        for (const auto* ref : {&role.instance, &role.target}) {
            auto& current = frame.health.emplace_back(0.f);
            if (!*ref) continue;
            const auto& id = (**ref).entity;
            const auto [it, fresh] = values.try_emplace(id.index);
            if (fresh) {
                event_detail::Slot row{};
                uintptr_t vt = 0;
                if (id.index >= count || !memory.read(slots + id.index * sizeof(row), &row, sizeof(row)) ||
                    row.id != id.id || row.generation != id.generation || !row.entity ||
                    !memory.get(row.entity, vt) || vt != base + id.type) return false;
                const auto type = readEntityClass(memory, vt, base, kProfile11);
                if (type.empty()) return false;
                if (type == "idAI2") {
                    float maximum = 0;
                    if (!memory.get(row.entity + layout.health + layout.dead, dead) || dead ||
                        !readEnemyTelemetryHealthComponent(memory, row.entity, layout, 0, it->second, maximum) ||
                        !(it->second > 0)) return false;
                }
            }
            current = it->second;
        }
    }
    return true;
}

static bool syncDefinitionLayout(const GraphLookup& lookup) {
    constexpr auto def = "idEventDef";
    return lookup(def).size == 0x60 &&
        hudField(lookup, def, "name", "char*", 0, 8) &&
        hudField(lookup, def, "formatspec", "char*", 8, 8) &&
        hudField(lookup, def, "argTypes", "char*", 0x10, 8) &&
        hudField(lookup, def, "argNames", "char*", 0x18, 8) &&
        hudField(lookup, def, "numargs", "int", 0x2c, 4) &&
        hudField(lookup, def, "eventnum", "int", 0x34, 4) &&
        hudField(lookup, def, "flags", "int", 0x38, 4) &&
        hudField(lookup, def, "type", "eventType_t", 0x3c, 4);
}

static std::optional<SyncFrame> readSyncFrame(const WallMemory& memory, uintptr_t base,
    const GraphLookup& lookup, const PlayerLifetime& life, const SyncScene& scene,
    SyncBinding& binding, const char*& reason, bool* blending = nullptr) {
    reason = "unbound controller";
    if (!syncEventLayoutMatches(lookup) || !bindSync(memory, life.player, scene, binding)) return {};
    auto events = sampleSyncEvents(memory, binding.controller, scene.tick,
        [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); }, &reason, &binding.nodes);
    if (!events) return {};
    SyncFrame result{scene, std::move(*events), binding.mask, {}, {}};
    reason = "participant unavailable";
    if (!syncVitals(memory, base, lookup, life, result)) return {};
    reason = "unstable animation graph";
    if (!result.valid()) {
        if (blending) *blending = result.blendingIn();
        return {};
    }
    if (syncHistoryLayoutMatches(lookup))
        result.tracks = sampleSyncHistory(memory, binding.controller, result, binding.nodes);
    reason = "scene changed";
    const auto after = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!after.valid || after.ticks != scene.tick || !samePlayer(memory, base, life)) return {};
    return result;
}

// The retail abort dispatcher uses the complete cleanup branch only
// when abortPlayerOnly is clear. Never write the shared interaction decl.
enum class CancelResult { Deferred, Entering, Submitted, Uncertain };

static CancelResult invokeCancel(const WallMemory& memory, uintptr_t base, const sync_cancel::Binding& b) {
    using SetInteraction = void (*)(uintptr_t, uintptr_t);
    using Abort = void (*)(uintptr_t, bool);
    __try {
        const auto set = reinterpret_cast<SetInteraction>(base + sync_cancel::setInteraction);
        set(b.actor, 0);
        uintptr_t remaining = 0;
        if (!memory.get(b.storage + sync_cancel::aiInteraction, remaining) || remaining) {
            if (remaining == b.interaction) return CancelResult::Deferred;
            return CancelResult::Uncertain;
        }
        // The controller can retire itself and its models here. Resolve
        // everything again through the player on the next game callback.
        reinterpret_cast<Abort>(base + sync_cancel::abortController)(b.controller, false);
        return CancelResult::Submitted;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return CancelResult::Uncertain;
    }
}

static bool inspectSceneReplacement(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerLifetime& life, const SyncFrame& saved, const SyncFrame& active, const sync_cancel::Binding& outgoing);

static CancelResult cancelActiveScene(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerState& saved, const SyncScene& scene, const PlayerStateServices& services) {
    using namespace sync_cancel;
    if (saved.world && FirstSyncTick::unbuilt(scene)) return CancelResult::Entering;
    const auto* actor = target(scene);
    if (!actor || saved.tick > scene.controller.spawned) return CancelResult::Deferred;
    if (saved.sync) {
        if (!sync_start::differentInteraction(*saved.sync, scene)) return CancelResult::Deferred;
    } else if (!saved.world || saved.world->tick != saved.tick ||
        !canReleaseTo(*saved.world, *actor, scene.controller.spawned)) {
        return CancelResult::Deferred;
    }
    const auto& life = saved.life;
    SyncBinding binding;
    if (!builtForExit(scene) || !syncEventLayoutMatches(lookup) ||
        !bindSync(memory, life.player, scene, binding)) {
        return FirstSyncTick::entering(scene) ? CancelResult::Entering : CancelResult::Deferred;
    }
    if (!(binding.mask & 2) || !sync_cancel::layout(lookup) || !syncDefinitionLayout(lookup))
        return CancelResult::Deferred;
    SyncFrame cast;
    cast.scene = scene;
    if (!syncVitals(memory, base, lookup, life, cast)) return CancelResult::Deferred;

    const auto table = syncEventTable(memory, base, kProfile11);
    const auto def = base + abortDefinition;
    uintptr_t name = 0;
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) value{};
        return memory.get(at, value) && value == expected;
    };
    if (!table || !same(table + 8 * abortNumber, def) || !same(def + 0x34, abortNumber) ||
        !same(def + 0x2c, 0) || !same(def + 0x38, 0) || !same(def + 0x3c, 0) ||
        !memory.get(def, name) || readEntityText(memory, name, 32) != "abortSync" ||
        !same(base + controllerTable + 0x30, base + dispatch) ||
        !same(base + controllerTable + 0x100, base + hideModel) ||
        !same(base + aiEntityTable + 0x1340, base + setInteraction) ||
        !same(base + aiEntityTable + 0x13c0, base + aiEnd) ||
        !same(base + aiEntityTable + 0xc70, base + showActor) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + showActor)) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + hideModel)) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + abortController)) ||
        !hudExecutable(base, reinterpret_cast<void*>(base + setInteraction)) ||
        !codeMatches([&](uint32_t at, uint32_t size, uint64_t hash) {
            return playerCodeMatches(memory, base + at, size, hash);
        })) return CancelResult::Deferred;

    for (const auto& role : scene.participants) {
        if (role.type != 2 || !role.instance) continue;
        const auto& id = role.instance->entity;
        if (id.type == aiEntityTable || (id.pool != 0 && id.pool != 2) ||
            id.type >= kProfile11.imageSize - 0x108 ||
            !same(base + id.type + 0x100, base + hideModel)) return CancelResult::Deferred;
    }
    const auto live = resolve(memory, base, life.player, binding.controller, scene);
    if (!live) return CancelResult::Deferred;
    if (saved.sync) {
        if (!inspectSceneReplacement(memory, base, lookup, life, *saved.sync, cast, *live))
            return CancelResult::Deferred;
        const auto bound = resolve(memory, base, life.player, binding.controller, scene);
        if (!bound || bound->actor != live->actor || bound->storage != live->storage ||
            bound->interaction != live->interaction) return CancelResult::Deferred;
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!clock.valid || clock.ticks != scene.tick || !samePlayer(memory, base, life) ||
        !inputForeground() || !gameplayVisible(memory, base, kProfile11) ||
        !labAppAvailable() || !services.idle()) return CancelResult::Deferred;
    return invokeCancel(memory, base, *live);
}

static bool invokeVisibility(uintptr_t base, sync_cancel::Visual visual) {
    using Show = void (*)(uintptr_t);
    using Hide = void (*)(uintptr_t, bool, bool);
    __try {
        if (visual.state == sync_cancel::Visibility::Show) {
            reinterpret_cast<Show>(base + sync_cancel::showActor)(visual.instance);
        } else if (visual.state == sync_cancel::Visibility::Hide) {
            reinterpret_cast<Hide>(base + sync_cancel::hideModel)(visual.instance, true, true);
        } else {
            return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Submit once on the main game callback. The engine creates the controller
// for the existing participants and processes its own interaction request.
static bool executeSyncEntry(uintptr_t base, uintptr_t player, uintptr_t actor, const sync_start::Request& offer) {
    using Execute = void (*)(uintptr_t, uintptr_t, uintptr_t, const sync_start::Request*, bool);
    __try {
        reinterpret_cast<Execute>(base + sync_start::execute)(
            player + sync_start::melee, player, actor, &offer, false);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Single-player event consumer used for an already allocated, unbound
// controller. Variant zero is the sole entry checked by singleVariant().
static bool bindSyncEntry(uintptr_t base, uintptr_t player, uintptr_t actor,
    const sync_start::Request& offer, int request) {
    using Bind = void (*)(uintptr_t, int, uintptr_t, uintptr_t, uintptr_t, int,
        const float*, const float*, float);
    const auto* pos = offer.transform.data();
    __try {
        reinterpret_cast<Bind>(base + sync_start::bindLocal)(
            player + sync_start::melee, request, player, actor, offer.declaration, 0, pos, pos + 3, 0.f);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

static std::optional<ActorChange> findSyncTarget(const WallMemory& memory, uintptr_t base, const LevelIdentity& level,
    const GraphLookup& lookup, const SyncMember& wanted, float hp) {
    const auto at = level.map + kProfile11.mapEntitiesOffset;
    uintptr_t slots = 0;
    uint32_t count = 0;
    if (!memory.get(at, slots) || !memory.get(at + 8, count) || !count || count > 32768 ||
        !event_detail::readableRange(slots, count * sizeof(event_detail::Slot))) return {};
    std::vector<event_detail::Slot> rows(count);
    if (!memory.read(slots, rows.data(), count * sizeof(rows[0]))) return {};
    std::optional<ActorChange> actor;
    for (uint32_t i = 0; i < count; ++i) {
        if (rows[i].id != wanted.entity.id) continue;
        uintptr_t vt = 0;
        const auto entity = rows[i].entity;
        if (actor || rows[i].generation != wanted.entity.generation ||
            !event_detail::readableRange(entity, 0x64b8) || !memory.get(entity, vt) || vt != base + aiEntityTable)
            return {};
        const auto layout = resolveEnemyTelemetryLayout(lookup);
        float before = 0, maximum = 0;
        if (!layout.valid || !readEnemyTelemetryHealthComponent(memory, rows[i].entity, layout, 0,
            before, maximum) || !(before > 0)) return {};
        actor = ActorChange{wanted.entity, wanted.spawned, before, hp};
        actor->identity.index = i;
    }
    return actor;
}

static bool eligibleSyncEntry(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const SyncFrame& frame, int* blockedMarker = nullptr) {
    if (!sync_start::layout(lookup) || !syncDefinitionLayout(lookup)) return false;
    const auto table = syncEventTable(memory, base, kProfile11);
    return table && sync_start::canStart(frame, [&](int number) {
        return presentationCue(memory, base, kProfile11.imageSize, table, number,
            [&](uintptr_t address) { return readEntityText(memory, address, 128); }, true);
    }, blockedMarker);
}

static bool syncExecutorAvailable(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerLifetime& life, const SyncFrame& saved) {
    return eligibleSyncEntry(memory, base, lookup, saved) &&
        actorLayoutMatches(lookup) && syncEventLayoutMatches(lookup) &&
        life.level.name.rfind("game/sp/", 0) == 0 &&
        hudExecutable(base, reinterpret_cast<void*>(base + sync_start::execute)) &&
        hudExecutable(base, reinterpret_cast<void*>(base + sync_start::bindLocal)) &&
        sync_start::codeMatches([&](uint32_t offset, uint32_t size, uint64_t expected) {
            return playerCodeMatches(memory, base + offset, size, expected);
        });
}

// The outgoing actor is still attached and cannot pass an idle-actor
// probe. Accept that exception only for the exact resolved participant.
// No request, entity address or declaration survives the abort.
static bool inspectSceneReplacement(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const PlayerLifetime& life, const SyncFrame& saved, const SyncFrame& active, const sync_cancel::Binding& outgoing) {
    const auto* target = sync_cancel::target(saved.scene);
    const auto* current = sync_cancel::target(active.scene);
    if (!target || !current || active.health.size() < 4 || !(active.health[3] > 0) ||
        active.health[2] != active.health[3] || !syncExecutorAvailable(memory, base, lookup, life, saved) ||
        active.health.front() != saved.health.front() || !population::verified(memory, base, lookup)) return false;
    const auto wanted = findSyncTarget(memory, base, life.level, lookup, *target, saved.health[3]);
    const ActorHealthBindings actors{memory, life.level, base};
    uintptr_t actor = 0;
    const auto hp = wanted ? actors.address(*wanted, wanted->before, &actor) : 0;
    if (!hp || (wanted->before != wanted->after && (hp % 4 || !writableScalar(hp, sizeof(float))))) return false;
    if (target->same(*current)) {
        if (actor != outgoing.actor || wanted->before != active.health[3]) return false;
    } else {
        const auto bound = population::bind(memory, base, life.level, {target->entity, target->spawned, true});
        if (actor == outgoing.actor || bound.actor != actor || !bound.enabled || !bound.physical) return false;
    }
    StateObservation<WallMemory> observed{memory, {}};
    int id = 0;
    uintptr_t again = 0;
    return observed.get(life.player + sync_start::melee + 0x4b8, id) && id >= 0 && id < INT_MAX &&
        sync_start::declaration(observed, actor, *saved.entry,
            [&](uintptr_t at) { return readEntityText(memory, at, 256); }) &&
        actors.address(*wanted, wanted->before, &again) == hp && again == actor && observed.unchanged();
}

enum class SyncStartMode { Ordinary, InspectTraversal, AfterRelease };
enum class SyncStartResult { Unsupported, TargetChanged, Busy, Ready, Submitted, Uncertain };

static SyncStartResult startSyncEntry(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup,
    const SyncFrame& saved, const PlayerState& current, const PlayerStateServices& services,
    SyncStartMode mode, PlayerStateSession::StartingSync& receipt) {
    const auto& life = current.life;
    const auto player = life.player;
    const auto attack = player + sync_start::melee;
    const auto* target = sync_cancel::target(saved.scene);
    if (!target || saved.scene.tick >= current.tick || !syncExecutorAvailable(memory, base, lookup, life, saved))
        return SyncStartResult::Unsupported;
    const bool inspectTraversal = mode == SyncStartMode::InspectTraversal;
    if (current.health != saved.health.front() ||
        playerMotion(memory, player, inspectTraversal ? 6 : 0) != PlayerMotion::Normal ||
        samplePlayerSync(memory, base, life, current.tick, lookup, kProfile11,
            [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); }).blocksPlacement())
        return SyncStartResult::Busy;

    const auto wanted = findSyncTarget(memory, base, life.level, lookup, *target, saved.health[3]);
    const ActorHealthBindings actors{memory, life.level, base};
    uintptr_t actor = 0;
    const auto hp = wanted ? actors.address(*wanted, wanted->before, &actor) : 0;
    if (!hp) return SyncStartResult::TargetChanged;
    if (mode != SyncStartMode::Ordinary) {
        // Never wake or replace a target as a side effect of releasing the old owner.
        if (!population::verified(memory, base, lookup)) return SyncStartResult::Unsupported;
        const auto bound = population::bind(memory, base, life.level, {target->entity, target->spawned, true});
        if (bound.actor != actor || !bound.enabled || !bound.physical ||
            (wanted->before != wanted->after && (hp % 4 || !writableScalar(hp, sizeof(float)))))
            return SyncStartResult::TargetChanged;
    }
    const auto offer = sync_start::prepare(memory, player, actor, *saved.entry,
        [&](uintptr_t at) { return readEntityText(memory, at, 256); });
    int id = 0;
    uintptr_t again = 0;
    const auto tick = readGameTimerClock(memory, base, kProfile11, life.level, flame);
    if (!offer || !memory.get(attack + 0x4b8, id) || id < 0 || id >= INT_MAX ||
        !tick.valid || tick.ticks != current.tick || !samePlayer(memory, base, life) ||
        !actors.address(*wanted, wanted->before, &again) || again != actor ||
        !inputForeground() || !gameplayVisible(memory, base, kProfile11) ||
        !labAppAvailable() || !services.idle()) return SyncStartResult::Busy;

    // Discard all addresses and the offer. Submission after exit repeats
    // the whole inspection with normal player motion and a fresh request.
    if (inspectTraversal) return SyncStartResult::Ready;

    // A finisher may have changed the victim's HP on entry. Only the
    // original live actor is eligible for the existing verified HP write.
    if (wanted->before != wanted->after) {
        ActorPlan targetHealth;
        targetHealth.changes.push_back(*wanted);
        const auto changed = restoreActors(memory, base, lookup, current, targetHealth);
        if (changed == WriteResult::Uncertain) return SyncStartResult::Uncertain;
        if (changed != WriteResult::Confirmed) return SyncStartResult::TargetChanged;
    }
    if (!executeSyncEntry(base, player, actor, *offer)) return SyncStartResult::Uncertain;
    const int accepted = id + 1;
    auto inspect = [&](uint32_t& owner) {
        return sync_start::admission(memory, base, player, actor, offer->declaration,
            saved.scene, accepted, current.tick, owner);
    };
    uint32_t token = 0;
    const auto state = inspect(token);
    if (state == sync_start::Admission::Empty) {
        // A new melee request can miss the original eligibility window.
        // Consume its prepared local state once, on the same tick, without
        // sending another input or creating another controller.
        uint32_t verified = 0;
        const auto now = readGameTimerClock(memory, base, kProfile11, life.level, flame);
        if (!now.valid || now.ticks != current.tick || !samePlayer(memory, base, life) ||
            !actors.address(*wanted, wanted->after, &again) || again != actor ||
            !bindSyncEntry(base, player, actor, *offer, accepted) ||
            inspect(verified) != sync_start::Admission::Running || verified != token)
            return SyncStartResult::Uncertain;
    } else if (state != sync_start::Admission::Running) return SyncStartResult::Uncertain;
    receipt = {token, current.tick, accepted};
    return SyncStartResult::Submitted;
}

#endif

static void run(const MeathookHudApi& api, PlayerStateSession& session, const GameProfile* profile,
    const PlayerStateServices& services) {
    const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const WallMemory memory;
#if defined(LABPLUS_STATE_MODULE)
    loss::Operation audit{};
    bool reported = false;
#endif
    auto reply = [&](const std::string& message, bool block = false) {
#if defined(LABPLUS_STATE_MODULE)
        if (!session.population.submitted.empty() && session.lifetime()) {
            const auto& life = *session.lifetime();
            const population::Access access{memory, base, life.level};
            const bool restored = samePlayer(memory, base, life) && population::rollback(session.population, access);
            services.log((audit.prefix("population-rollback") + "restored=" + std::to_string(restored)).c_str());
            if (!restored) block = true;
        }
        if (audit.id && !reported)
            services.log((audit.prefix("stop") + "placedRequest=" + std::to_string(session.placed()) +
                " blocked=" + std::to_string(block) + " " + message).c_str());
#endif
        const auto result = session.finish(message, block);
        services.log(("Player state: " + result).c_str());
        api.consolePrint("Player state: %s\n", result.c_str());
    };
    if (const auto* life = session.lifetime(); life && !samePlayer(memory, base, *life)) {
        frameInput.retire();
        session.reset();
        services.clear();
        api.consolePrint("%s", "Player state slots cleared after player or world change.\n");
        return;
    }
    std::unordered_map<std::string, GraphType> schemas;
    GraphLookup lookup = [&](const std::string& type) -> const GraphType& {
        auto [it, inserted] = schemas.try_emplace(type);
        if (inserted) it->second = readGraphType(memory, reinterpret_cast<uintptr_t>(api.findClass(type.c_str())), type);
        return it->second;
    };
#if defined(LABPLUS_STATE_MODULE)
    if (session.checkSync.slot && session.lifetime() && profile == &kProfile11 && api.findClass) {
        const auto check = session.checkSync;
        const auto* snapshot = session.get(check.slot);
        const auto& life = *session.lifetime();
        const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
        if (!clock.valid || clock.ticks != check.tick) {
            session.checkSync = {};
            if (snapshot && snapshot->sync) {
                const loss::Operation seek{check.operation, check.slot, session.captureIds[check.slot - 1],
                    snapshot->tick, check.tick};
                const char* outcome = "unavailable";
                const char* cues = check.crossed.empty() ? "none" : "unavailable";
                std::string blend;
                if (clock.valid && clock.ticks > check.tick) {
                    const auto scene = samplePlayerSync(memory, base, life, clock.ticks, lookup, kProfile11,
                        [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); });
                    SyncBinding binding;
                    const char* why = "";
                    if (scene.scene) {
                        auto live = readSyncFrame(memory, base, lookup, life, *scene.scene, binding, why);
                        if (live) {
                            const auto expected = check.repeated ? check.repeated->target() :
                                SyncSeekTarget(*snapshot->sync);
                            outcome = syncProgressed(expected.phase, *live, check.tick) ?
                                "confirmed" : "different";
                            if (!check.crossed.empty())
                                cues = syncCuesObserved(expected, *live, check.tick, check.crossed) ?
                                    "confirmed" : "different";
                            if (blend_detail::layout(lookup)) blend = describeSyncBlend(memory, binding, *live);
                        }
                    }
                }
                if (clock.valid && clock.ticks > check.tick && snapshot->world) {
                    const auto now = sampleWorld(memory, base, lookup, life.level, clock.ticks);
                    std::string report = now ? compareWorld(*snapshot->world, *now).describe() : "unavailable";
                    if (now && snapshot->events) {
                        const auto events = sampleEvents(memory, base, lookup, life.level, *now);
                        report += " events=" + (events ? compareEvents(*snapshot->events, *events,
                            snapshot->world.get(), now.get(), check.tick) : std::string("unavailable"));
                    }
                    const auto end = readGameTimerClock(memory, base, kProfile11, life.level, flame);
                    if (!end.valid || end.ticks != clock.ticks || !samePlayer(memory, base, life))
                        report = "expired";
                    services.log((seek.prefix("sync-world-next") + report).c_str());
                }
                services.log((seek.prefix("sync-next") + "clocks=" + outcome +
                    " cues=" + cues + " tick=" + std::to_string(clock.ticks) + " " + blend).c_str());
            }
        }
    }
    if (!session.inspectedInventory && session.lifetime() && !session.hasRequest() && !session.pending() &&
        !session.input.active.buttons && !session.blocked() && profile == &kProfile11 && api.findClass &&
        services.idle() && labAppAvailable()) {
        session.inspectedInventory = true;
        auditInventory(memory, base, lookup, session, services);
    }
#endif
#if defined(LABPLUS_STATE_MODULE)
    if (std::exchange(session.resumeTraversal.pulse, false)) frameInput.retire();
#endif
    if (session.input.active.buttons && session.lifetime()) {
        auto& input = session.input;
        const auto previous = input.active.buttons;
        const auto feedback = frameInput.retire();
        const auto& life = *session.lifetime();
        InputFrame frame;
        if (feedback.reason) input.clear(feedback.reason);
        else if (!input.enabled() || !feedback.remaining.buttons || !frame.read(memory, base, life) ||
            !frame.capture() || (frame.capture()->buttons & feedback.remaining.buttons) != feedback.remaining.buttons)
            input.clear("command not confirmed");
        else {
            input.active = feedback.remaining;
            if (input.first || previous != input.active.buttons) {
                input.first = false;
                input.outcome = "confirmed";
                services.log(("Player input: " + input.status()).c_str());
            }
        }
#if defined(LABPLUS_STATE_MODULE)
        if (session.traversalInputs && (--session.traversalInputs == 0 || !input.active.buttons ||
            !ordinaryGameplay(memory, life.player))) {
            session.traversalInputs = 0;
            if (input.active.buttons) input.clear("approach ended");
        }
#endif
        if (!input.active.buttons) services.log(("Player input: " + input.status()).c_str());
    }
    if (session.observing() && session.lifetime()) {
        const auto& life = *session.lifetime();
        const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
        const bool refreshAmmo = session.ammoRefreshPending();
        const auto observed = session.takeObservation(clock.valid ? clock.ticks : -1);
#if defined(LABPLUS_STATE_MODULE)
        if (session.resumeTraversal.slot && !stepTraversal(api, memory, base, lookup, clock.valid ? clock.ticks : -1,
            session, services)) return reply("Traversal write uncertain. Reload the level before retrying.", true);
        observeTraversalPose(memory, base, lookup, session, clock.valid ? clock.ticks : -1,
            profile == &kProfile11 && api.findClass, services);
        auto& pendingHold = session.resumeAttack;
        if (pendingHold.slot && (!clock.valid || clock.ticks != pendingHold.last ||
            session.hasRequest() || !session.input.enabled())) {
            const auto* snapshot = session.get(pendingHold.slot);
            LiveAction item;
            InputFrame frame;
            bool permitted = false;
            if (clock.valid && profile == &kProfile11 && api.findClass && services.idle() &&
                !session.hasRequest() && !session.pending() && !session.blocked() && session.input.enabled() &&
                session.playback.slot == pendingHold.slot && snapshot && snapshot->continuingAttack &&
                snapshot->actionDeadlines && ordinaryGameplay(memory, life.player) &&
                gameplayVisible(memory, base, kProfile11) && frame.read(memory, base, life) && frame.capture() &&
                !((frame.raw.buttons | frame.processed.buttons | frame.generated.buttons) & HeldActions::attack) &&
                !readAction(memory, base, lookup, life.player, snapshot->actionDeadlines->token, item)) {
                const auto identity = item.identity(memory, lookup);
                permitted = identity && identity->sameItem(*snapshot->actionDeadlines) && item.sample.allowed &&
                    item.sample.canShoot && !item.sample.inhibited[0] && !item.sample.release[0] &&
                    !item.sample.attackInput;
            }
            if (pendingHold.take(clock.ticks, item.sample.mode, permitted)) {
                session.input.active.buttons |= HeldActions::attack;
                session.input.first = true;
                session.input.outcome = "pending";
                if (snapshot && snapshot->loopPrefix)
                    session.moduleEntry = {session.playback.slot, session.playback.anchor, clock.ticks, 0,
                        HeldActions::attack, false};
                services.log("Player input: resumed saved hold after native release.");
            }
        }
        if (observed && clock.valid && refreshAmmo && session.playback.slot == observed &&
            session.playback.anchor < clock.ticks && clock.ticks - session.playback.anchor <= 150000 &&
            !session.hasRequest() && !session.pending() && !session.blocked() && profile == &kProfile11 &&
            api.findClass && services.idle()) {
            const auto* snapshot = session.get(observed);
            if (snapshot && snapshot->actionDeadlines && snapshot->selection && snapshot->handPhase &&
                session.pendingItem == observed && selectionLayoutMatches(lookup) && selectionCodeMatches(memory, base)) {
                const auto roster = readWeapons(memory, base, life.player, readTimerInventory(memory, life.player, lookup), lookup);
                if (roster && roster->selected.primary == snapshot->selection->primary) {
                    const auto action = restoreActionDeadlines(memory, base, lookup,
                        snapshot->atTick(session.playback.anchor), SelectionResult::Current, clock.ticks);
                    if (action == WriteResult::Uncertain)
                        return reply("Selected action timer rollback uncertain. Reload the level before retrying.", true);
                    services.log(action == WriteResult::Confirmed ? "Player equip: timers rebound." :
                        "Player equip: timers not bound.");
                }
            }
        }
        if (observed) session.pendingItem = 0;
        if (session.windup.slot && api.findClass)
            observeWindup(memory, base, lookup, clock.valid ? clock.ticks : -1, session, services);
        if (session.chargeEntry.slot && api.findClass &&
            !bindChargeEntry(memory, base, lookup, clock.valid ? clock.ticks : -1, session, services))
            return reply("Charge clocks uncertain. Reload the level before retrying.", true);
        if (session.moduleEntry.slot) {
            if (profile != &kProfile11 || !api.findClass) session.moduleEntry = {};
            else if (!bindModuleEntry(memory, base, lookup, clock.valid ? clock.ticks : -1, session, services))
                return reply("Module rollback uncertain. Reload the level before retrying.", true);
        }
        if (session.verifyBoundIdle && (!clock.valid || clock.ticks != session.verifyBoundIdle->tick)) {
            const bool verified = clock.valid && api.findClass && handIdleAdvanced(memory, life.player,
                *session.verifyBoundIdle, clock.ticks,
                [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); });
            services.log(verified ? "Player phase: selected hands verified." :
                "Player phase: selected hands changed or unavailable.");
            session.verifyBoundIdle.reset();
        }
        if (session.bindIdle.take(clock.valid ? clock.ticks : -1, session.hasRequest() || session.pending() ||
            session.blocked() || profile != &kProfile11 || !api.findClass)) {
            if (const auto* selected = session.get(session.bindIdle.slot)) {
                if (!bindSelectedIdle(memory, base, lookup, *selected, clock.ticks, session, services))
                    return reply("Selected animation rollback uncertain. Reload the level before retrying.", true);
            } else session.bindIdle.reset();
        }
        if (session.playback.sample(clock.valid ? clock.ticks : -1, session.pending() ||
            session.blocked() || profile != &kProfile11 || !api.findClass)) {
            if (const auto* saved = session.get(session.playback.slot))
                observePlayback(memory, base, lookup, *saved, session.playback,
                    session.captureIds[session.playback.slot - 1], services);
        }
        if (session.actorTrace.sample(clock.valid ? clock.ticks : -1)) {
            if (const auto* saved = session.get(session.actorTrace.slot)) {
                observeActorMotion(memory, base, *saved, session.actorTrace, services);
            }
        }
#endif
        Vec3 velocity{};
        int jumps = 0;
        uint8_t ground = 0;
        if (observed && memory.get(life.player + motion + 24, velocity) &&
            memory.get(life.player + physics + 0x4180, jumps) && memory.get(life.player + groundPlane, ground)) {
            char info[160];
            sprintf_s(info, "Player state: slot %u next step velocity (%.3f,%.3f,%.3f) jumps=%d ground=%u",
                observed, velocity.x, velocity.y, velocity.z, jumps, unsigned(ground));
            services.log(info);
        }
        if (const auto* saved = session.get(observed)) {
            if (refreshAmmo && profile == &kProfile11 && api.findClass && !session.blocked()) {
                const auto synced = refreshEquippedHud(memory, base, lookup, *saved, services);
                services.log(synced ? "Player equip: HUD confirmed on next step." :
                    "Player equip: HUD unavailable on next step.");
            }
#if defined(LABPLUS_STATE_MODULE)
            observeIdle(memory, base, lookup, *saved, clock.ticks, session, services);
            if (saved->selection) {
                const auto phase = sampleHandPhase(memory, life.player, clock.ticks);
                int pending = -2, instant = -1;
                if (phase && memory.get(life.player + 0x6488, pending) && memory.get(life.player + 0x648c, instant)) {
                    services.log(("Player equip: slot " + std::to_string(observed) +
                        " wanted=" + std::to_string(saved->selection->primary) + " pending=" + std::to_string(pending) +
                        " instant=" + std::to_string(instant) + " " + phase->describe()).c_str());
                }
            }
#endif
            const auto summary = nextStepSummary(*saved, clock.ticks, [&](uint32_t offset, auto& value) {
                return memory.get(life.player + offset, value);
            });
            services.log(("Player state: slot " + std::to_string(observed) + " next step resources " +
                summary.value_or("unavailable")).c_str());
        }
    }
    auto action = session.take();
#if defined(LABPLUS_STATE_MODULE)
    const auto& first = session.firstSync;
    if (first.slot) action = PlayerRequest{PlayerAction::Save, first.slot};
#endif
    if (!action && !session.pending()) return;
    if (action && action->action == PlayerAction::Status) {
        api.consolePrint("%s\n", session.status().c_str());
        return;
    }
    const auto slot = action ? action->slot : session.pending();
    const auto label = "Slot " + std::to_string(slot);
    const bool saving = action && action->action == PlayerAction::Save;
    auto* saved = session.get(slot);
#if defined(LABPLUS_STATE_MODULE)
    if (saving) {
        audit = {first.slot ? first.operation : nextOperationId(), slot, 0, -1};
    } else {
        if (action && (!session.waitingForDash() || session.loadSlot != slot)) {
            session.loadId = nextOperationId();
            session.loadSlot = slot;
        }
        audit = {session.loadId, slot, session.captureIds[slot - 1], saved ? saved->tick : -1};
    }
#endif
    if (profile != &kProfile11 || !api.findClass || !api.executeCommand || !placementCodeMatches(memory, base))
        return reply("Requires the verified retail 1.1 build and Meathook.");
    if (session.blocked()) return reply("Previous restore uncertain. Reload the level first.");
    if (session.expired(GetTickCount64())) {
#if defined(LABPLUS_STATE_MODULE)
        if (session.traversalWait.active) return reply("Traversal release timed out. No position change requested.");
        if (session.startingSync.controller) return reply("Scene started but saved phase timed out.");
        if (session.syncWait.active()) return reply("Sync release timed out. No position change requested.");
        if (session.quickSent) return reply("Temporary hand pose timed out.");
        if (session.statusWait) return reply("Temporary item transition timed out.");
        if (session.perkSwitch.active())
            return reply("Module change unconfirmed. Position and held actions not applied.");
#endif
        return reply(session.placed() ? "Placement unconfirmed. Position may have changed." :
            "Checkpoint still busy. No position change requested.");
    }
    if (!saving) session.input.clear("idle");
    if (!saving && !saved) return reply(label + " is empty.");
    const auto requestedAt = GetTickCount64();

#if defined(LABPLUS_STATE_MODULE)
    auto restoreCast = [&](SyncWait& wait) {
        const auto table = saved->life.level.map + kProfile11.mapEntitiesOffset;
        const auto report = sync_cancel::restoreVisibility(memory, base, table, wait.cancelledTarget,
            wait.pendingVisibility, [&](uintptr_t actor) {
                const auto layout = resolveEnemyTelemetryLayout(lookup);
                float hp = 0, maximum = 0;
                return layout.valid && sync_start::actorAvailable(memory, actor) &&
                    readEnemyTelemetryHealthComponent(memory, actor, layout, 0, hp, maximum) && hp > 0;
            }, [&](sync_cancel::Visual visual) { return invokeVisibility(base, visual); });
        services.log((audit.prefix("sync-visibility") + "target=" + std::to_string(wait.cancelledTarget) +
            " shown=" + std::to_string(report.shown) + " hidden=" + std::to_string(report.hidden) +
            " retired=" + std::to_string(report.retired) + " confirmed=" + std::to_string(report.confirmed)).c_str());
        wait.pendingVisibility.clear();
        if (!report.confirmed) reply("Scene visibility unconfirmed. Load cancelled.");
        return report.confirmed;
    };
    auto tryCancel = [&](const SyncScene& scene) {
        const auto result = cancelActiveScene(memory, base, lookup, *saved, scene, services);
        auto& wait = session.syncWait;
        wait.entering = result == CancelResult::Entering;
        if (result == CancelResult::Uncertain) {
            reply("Scene cancellation uncertain. Reload the level before retrying.", true);
        } else if (result == CancelResult::Submitted) {
            const auto& actor = *sync_cancel::target(scene);
            wait.cancelledTarget = actor.entity.id;
            wait.pendingVisibility.push_back(actor);
            // The controller can carry its own animated model. Detachment
            // does not imply that this model was hidden on release.
            wait.pendingVisibility.push_back(scene.controller);
            for (const auto& role : scene.participants) {
                if (role.type == 2 && role.instance) wait.pendingVisibility.push_back(*role.instance);
            }
            services.log((audit.prefix("sync-cancel") + "target=" +
                std::to_string(wait.cancelledTarget) + " release=pending targetOrigin=" +
                (saved->sync ? "scene" : actor.spawned > saved->tick ? "after-save" : "in-slot")).c_str());
            // Complete a synchronous release before focus or the module can change.
            // If the controller still owns the cast, the release poll will finish it.
            int64_t updated = 0;
            if (pollSyncRelease(memory, saved->life.player, wait.controller, wait.spawned, updated) ==
                ReleasePoll::Released && samePlayer(memory, base, saved->life)) {
                restoreCast(wait);
            }
        }
        return result != CancelResult::Deferred;
    };
    if (session.syncWait.active()) {
        auto& wait = session.syncWait;
        const auto& life = saved->life;
        if (requestedAt < wait.polled || requestedAt - wait.polled > 250 ||
            !inputForeground() || !labAppAvailable() || !samePlayer(memory, base, life) ||
            !gameplayVisible(memory, base, kProfile11)) return reply("Sync wait interrupted. Load cancelled.");
        const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
        int64_t animationTick = 0;
        const auto state = pollSyncRelease(memory, life.player, wait.controller, wait.spawned, animationTick);
        if (!clock.valid || clock.ticks < wait.tick || state == ReleasePoll::Changed ||
            (wait.released >= 0 && state == ReleasePoll::Busy)) return reply("Sync ownership changed. Load cancelled.");
        const bool retry = wait.retryEntry(clock.ticks, requestedAt, FirstSyncTick::limit);
        wait.polled = requestedAt;
        wait.tick = clock.ticks;
        if (state == ReleasePoll::Busy) {
            session.syncProgress(animationTick, requestedAt);
            if (saved->sync && !wait.cancelledTarget &&
                (clock.ticks - wait.spawned > FirstSyncTick::limit ||
                    requestedAt - wait.started > uint64_t(FirstSyncTick::limit / 1000)))
                return reply("Current scene cannot be released. No replacement requested.");
            if (retry && services.idle()) {
                const auto scene = samplePlayerSync(memory, base, life, clock.ticks, lookup, kProfile11,
                    [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); });
                if (scene.scene && scene.scene->controller.entity.id == wait.controller &&
                    scene.scene->controller.spawned == wait.spawned) {
                    const bool handled = tryCancel(*scene.scene);
                    if (!handled && saved->sync)
                        return reply("Scene replacement unavailable. No cancellation requested.");
                }
            }
            return;
        }
        if (saved->sync && !wait.cancelledTarget)
            return reply("Scene ended before cancellation. No replacement requested.");
        if (!wait.pendingVisibility.empty() && !restoreCast(wait)) return;
        // The references clear before the next game update queues
        // the return path. Never sample a pre-transition hand owner.
        if (wait.released < 0) wait.released = clock.ticks;
        if (wait.released == clock.ticks || requestedAt < wait.nextDropPoll ||
            !ordinaryGameplay(memory, life.player)) return;
    }
#endif
    if (!layoutMatches(lookup)) return reply("Unsupported player layout.");
    if (session.dashWaitExpired(requestedAt))
        return reply("Dash exit unconfirmed. No position change requested.");
#if defined(LABPLUS_STATE_MODULE)
    // An input may arrive after this callback sampled the previous pose.
    // Close its remaining observations before beginLoad clears the window.
    if (!saving && action && session.traversalPose.active())
        observeTraversalPose(memory, base, lookup, session, session.traversalPose.frames.last, true, services);
#endif
    if (!saving && action) session.beginLoad(slot, requestedAt);
    PlayerState current;
    LiveResources live;
#if defined(LABPLUS_STATE_MODULE)
    // Graph slots never fall back to the ordinary placement path.
    auto processSync = [&](const std::optional<SyncScene>& scene, const PlayerLifetime& life, int64_t tick) {
        if (!scene || !inputForeground() || !gameplayVisible(memory, base, kProfile11) ||
            (!saving && !(saved->life == life))) {
            reply(saving ? "Sync not ready. Previous slot kept." :
                "Saved sync no longer active. No change.");
            return;
        }
        auto deferEntry = [&] {
            if (!first.slot)
                session.firstSync = {slot, audit.id, requestedAt, scene->controller, scene->player};
        };
        if (saving && FirstSyncTick::unbuilt(*scene)) return deferEntry();
        const bool starting = session.startingSync.controller != 0;
        if (starting && FirstSyncTick::unbuilt(*scene)) return;
        if (!saving && !starting && sync_start::differentInteraction(*saved->sync, *scene)) {
            if (!session.waitForSync(scene->controller.entity.id, scene->controller.spawned, tick, requestedAt) ||
                !tryCancel(*scene)) {
                reply("Scene replacement unavailable. No cancellation requested.");
            }
            return;
        }
        SyncBinding binding;
        const char* reason = "";
        bool blending = false;
        auto frame = readSyncFrame(memory, base, lookup, life, *scene, binding, reason, &blending);
        if (!frame) {
            // Replaying the clip clock alone cannot reproduce a changing
            // mix. Keep a request at entry on the first fully weighted pose.
            if (saving && blending && FirstSyncTick::entering(*scene)) return deferEntry();
            if (starting && FirstSyncTick::entering(*scene)) return;
            reply(label + " sync unavailable (" + reason + "). " +
                (saving ? "Previous slot kept." : starting ? "Scene started without phase restore." : "No change."));
            return;
        }
        if (saving) {
            PlayerState snapshot;
            snapshot.life = life;
            snapshot.tick = tick;
            if (!frame->tracks.empty() && sync_start::layout(lookup)) {
                const auto cast = sync_cancel::resolve(memory, base, life.player, binding.controller, *scene);
                if (cast) {
                    frame->entry = sync_start::capture(memory, life.player, *cast, *scene,
                        [&](uintptr_t at) { return readEntityText(memory, at, 256); });
                    int blocked = -1;
                    if (frame->entry && !eligibleSyncEntry(memory, base, lookup, *frame, &blocked)) {
                        if (blocked >= 0 && size_t(blocked) < frame->window.markers.size()) {
                            const auto& marker = frame->window.markers[blocked];
                            services.log((audit.prefix("sync-entry-limited") +
                                "event=" + std::to_string(marker.number) + " frame=" +
                                std::to_string(marker.frame) + " track=" +
                                std::to_string(bool(frame->track(marker.leaf)))).c_str());
                        }
                        frame->entry.reset();
                    }
                }
            }
            snapshot.sync = std::move(*frame);
            // Capture the world at the very same boundary as both participants.
            // Timeline data is observational until lifecycle restore is supported.
            snapshot.world = sampleWorld(memory, base, lookup, life.level, tick);
            if (snapshot.world) {
                sampleActorGraphs(memory, base, lookup, snapshot);
                snapshot.events = sampleEvents(memory, base, lookup, life.level, *snapshot.world);
            }
            const auto end = readGameTimerClock(memory, base, kProfile11, life.level, flame);
            if (!end.valid || end.ticks != tick || !services.idle() || !samePlayer(memory, base, life) ||
                !session.store(slot, snapshot)) {
                reply("Sync capture rejected. Previous slot kept.");
                return;
            }
            session.captureIds[slot - 1] = audit.id;
            audit.source = tick;
            audit.revision = audit.id;
            services.preview(slot, snapshot.sync->health.front(), GetTickCount64());
            reported = true;
            services.log((audit.prefix("sync-world") + "entities=" +
                std::to_string(snapshot.world ? snapshot.world->entities.size() : 0) + " graphs=" +
                std::to_string(snapshot.actorAnimations.size()) + " events=" +
                (snapshot.events ? std::to_string(snapshot.events->entries.size()) : "unavailable")).c_str());
            services.log((audit.prefix("sync-save") + "tracks=" +
                std::to_string(snapshot.sync->window.leaves.size()) + " markers=" +
                std::to_string(snapshot.sync->window.markers.size()) + " histories=" +
                std::to_string(snapshot.sync->tracks.size()) + " entry=" +
                std::to_string(bool(snapshot.sync->entry)) + " entryDelayMs=" +
                std::to_string(first.slot ? requestedAt - first.requested : 0)).c_str());
            reply(label + (first.slot ? " saved at first stable pose" : " saved") +
                (snapshot.sync->entry ? " (sync, same live target)." : " (active sync only)."));
            return;
        }
        const auto table = syncDefinitionLayout(lookup) ? syncEventTable(memory, base, kProfile11) : 0;
        std::shared_ptr<const RepeatedPhase> repeated;
        if (!saved->sync->scene.sameCast(*scene) && sync_cancel::layout(lookup) &&
            sync_cancel::resolve(memory, base, life.player, binding.controller, *scene)) {
            repeated = repeatedPhase(*saved->sync, *frame);
        }
        const auto desired = repeated ? repeated->target() : SyncSeekTarget(*saved->sync);
        if (starting && (!repeated || !sync_start::forwardOnly(desired.phase, *frame))) {
            if (!repeated && FirstSyncTick::entering(*scene)) return;
            reply("Scene started but its graph crossed the saved interval.");
            return;
        }
        auto plan = planSyncSeek(memory, desired, *frame, binding, [&](int number) {
            return presentationCue(memory, base, kProfile11.imageSize, table, number,
                [&](uintptr_t address) { return readEntityText(memory, address, 128); }, starting);
        });
        if (!plan) {
            reply(starting ? "Scene started but the event interval changed." :
                label + " sync participants, graph or event interval changed. No change.");
            return;
        }
        if (plan->edits.empty()) {
            reply(label + " already at saved sync frame.");
            return;
        }
        SyncBinding fresh;
        if (!bindSync(memory, life.player, *scene, fresh) || fresh.controller != binding.controller ||
            fresh.mask != binding.mask || !inputForeground() || !services.idle()) {
            reply(starting ? "Scene started but its owner changed before phase restore." :
                "Sync owner is no longer available. No change.");
            return;
        }
        const auto result = applyWindup<2 * SyncFrame::maxLeaves + 1>(*plan, [&](const WindupEdit& edit, int64_t expected) {
            int64_t value = 0;
            return writableScalar(edit.at, edit.width) &&
                memory.read(edit.at, &value, edit.width) && value == expected;
        }, exchangeWindup);
        if (result != WriteResult::Confirmed) {
            const bool uncertain = result == WriteResult::Uncertain;
            reply(uncertain ? "Sync rollback uncertain. Reload the level before retrying." :
                starting ? "Scene started but the phase restore failed." :
                "Sync changed during seek. No changes retained.", uncertain);
            return;
        }
        reported = true;
        session.checkSync = {slot, audit.id, tick, std::move(plan->crossing.markers), std::move(repeated)};
        audit.applied = tick;
        services.log((audit.prefix("sync-seek") + "tracks=" +
            std::to_string(binding.nodes.size()) + " cues=" + std::to_string(session.checkSync.crossed.size()) +
            " repeated=" + std::to_string(bool(session.checkSync.repeated)) +
            " starting=" + std::to_string(starting) +
            " edits=" + std::to_string(plan->edits.size()) +
            " from=" + std::to_string(tick - frame->window.leaves.front().clip.start) +
            " to=" + std::to_string(saved->tick - saved->sync->window.leaves.front().clip.start)).c_str());
        reply(label + " sync clocks restored.");
    };
    if (session.startingSync.controller) {
        const auto& life = saved->life;
        const auto tick = readGameTimerClock(memory, base, kProfile11, life.level, flame);
        int request = 0;
        if (!saved->sync || !tick.valid || !samePlayer(memory, base, life) ||
            !inputForeground() || !gameplayVisible(memory, base, kProfile11) || !labAppAvailable() ||
            !memory.get(life.player + sync_start::melee + 0x260, request))
            return reply("Scene started. Player unavailable for phase restore.");
        if (tick.ticks == session.startingSync.spawned || !services.idle()) return;
        const auto liveScene = samplePlayerSync(memory, base, life, tick.ticks, lookup, kProfile11,
            [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); });
        if (!liveScene.scene || !session.startingSync.matches(*liveScene.scene, request))
            return reply("Scene started. Controller changed before phase restore.");
        processSync(liveScene.scene, life, tick.ticks);
        return;
    }
#endif
#if defined(LABPLUS_STATE_MODULE)
    std::optional<traversal::History::Activation> firstLoad;
#endif
    auto readCurrent = [&] {
        // The render thread briefly owns the checkpoint lock even while
        // polling an empty queue. Defer a load, never a time-sensitive save.
        if (!labAppAvailable()) {
            reply("LAB Plus unavailable.");
            return false;
        }
        if (!services.idle()) {
            if (!gameplayVisible(memory, base, kProfile11)) reply("Resume gameplay first.");
            else if (saving) reply("Checkpoint busy. Previous slot kept.");
            return false;
        }
#if defined(LABPLUS_STATE_MODULE)
        if (!saving) firstLoad = session.traversalWait.takeFirst();
#endif
        const auto error = capture(memory, base, lookup, current, live, !saving && !session.placed(), saving);
        if (!error.empty()) {
#if defined(LABPLUS_STATE_MODULE)
            if (current.life.player && error == motionUnavailable) {
                const auto& life = current.life;
                const auto now = readGameTimerClock(memory, base, kProfile11, life.level, flame);
                if (now.valid && samePlayer(memory, base, life)) {
                    if ((firstLoad || session.traversalWait.active) && !saving &&
                        (!saved->sync || saved->sync->entry) && saved->life == life &&
                        inputForeground() && playerMotion(memory, life.player, 6) == PlayerMotion::Normal) {
                        const auto move = readTraversal(memory, lookup, life.player, now.ticks);
                        if (firstLoad && move.frame && saved->traversal &&
                            traversal::sameActivation(*saved->traversal, *move.frame, *firstLoad)) {
                            std::string scope;
                            const auto result = seekBoundTraversal(memory, base, lookup, *saved, slot, now.ticks,
                                session, *firstLoad, services, scope);
                            if (result == WriteResult::RolledBack) {
                                reply("Traversal write rolled back. Contact retained.");
                                return false;
                            }
                            if (result == WriteResult::Uncertain) {
                                reply("Traversal write uncertain. Reload the level before retrying.", true);
                                return false;
                            }
                            if (result == WriteResult::Confirmed) {
                                reported = true;
                                audit.applied = now.ticks;
                                session.playback.operation = audit.id;
                                const bool liveBlend = session.resumeTraversal.liveHandBlend;
                                services.log((audit.prefix(liveBlend ? "traversal-controller" : "traversal-direct") +
                                    "tick=" + std::to_string(now.ticks)).c_str());
                                if (liveBlend) {
                                    reply(label + " traversal controller applied. Hands blend continues (partial world). " + scope);
                                } else {
                                    reply(label + " traversal clocks applied in place (partial world). " + scope);
                                }
                                return false;
                            }
                        }
                        if (saved->sync && move.frame && !session.traversalWait.active && !move.frame->releaseKind()) {
                            reply("Traversal cannot be released for this scene. No change.");
                            return false;
                        }
                        if (move.frame && session.waitForTraversal(requestedAt)) {
                            if (firstLoad) services.log((audit.prefix("traversal-wait") + move.frame->describe()).c_str());
                            if (!session.traversalWait.attempted && move.frame->releaseKind()) {
                                session.traversalWait.attempted = true;
                                auto inspect = [&](const SyncFrame& frame, const PlayerState& source) {
                                    PlayerStateSession::StartingSync unused{};
                                    return startSyncEntry(memory, base, lookup, frame, source, services,
                                        SyncStartMode::InspectTraversal, unused) == SyncStartResult::Ready;
                                };
                                const auto exit = releaseTraversal(memory, base, lookup, *saved, now.ticks, services, inspect);
                                services.log((audit.prefix("traversal-exit") + "tick=" + std::to_string(now.ticks) +
                                    (exit == WriteResult::Confirmed ? " requested" : " unavailable")).c_str());
                                if (exit == WriteResult::Confirmed && move.frame->releaseKind() == traversal::Climb)
                                    session.traversalWait.wallExit = now.ticks;
                                if (exit == WriteResult::Uncertain)
                                    reply("Traversal release fault. Reload the level before retrying.", true);
                                else if (exit == WriteResult::Refused && saved->sync)
                                    reply("Scene entry unavailable. Traversal release not requested.");
                            }
                            return false;
                        }
                        if (session.traversalWait.active && std::string(move.status) == "inactive") return false;
                    }
                    if (!saving && saved->sync && session.traversalWait.active) {
                        reply("Traversal owner changed. Scene entry cancelled.");
                        return false;
                    }
                    const auto scene = samplePlayerSync(memory, base, life, now.ticks, lookup, kProfile11,
                        [&](uintptr_t anim) { return timerResourceName(memory, anim, lookup); });
                    const auto end = readGameTimerClock(memory, base, kProfile11, life.level, flame);
                    if (end.valid && end.ticks == now.ticks && samePlayer(memory, base, life)) {
                        if (!first.slot) services.log((audit.prefix("sync") + scene.describe()).c_str());
                        if (first.slot && (!scene.scene || !first.matches(*scene.scene, requestedAt))) {
                            reply("First sync tick changed. Previous slot kept.");
                            return false;
                        }
                        if ((saving && scene.blocksPlacement()) || (!saving && saved->sync)) {
                            processSync(scene.scene, life, now.ticks);
                            return false;
                        }
                        if (!saving && firstLoad && saved->life == life && inputForeground() &&
                            scene.scene && scene.state == PlayerSyncSample::State::Active &&
                            session.waitForSync(
                                scene.scene->controller.entity.id, scene.scene->controller.spawned,
                                now.ticks, GetTickCount64())) {
                            if (tryCancel(*scene.scene)) return false;
                            services.log(("Player state: " + label + " waiting for sync release.").c_str());
                            api.consolePrint("Player state: %s will load after the current sync.\n", label.c_str());
                            return false;
                        }
                    }
                }
            }
            if (live.player && error.rfind("Dash, Blood", 0) == 0) {
                auto flag = [&](uintptr_t at) {
                    uint8_t v = 0;
                    return memory.get(at, v) ? std::to_string(v) : std::string("?");
                };
                const auto phase = sampleHandPhase(memory, live.player, current.tick);
                LiveAction equipped;
                if (phase) readAction(memory, base, lookup, live.player, phase->held, equipped);
                services.log(("Player abilities: class=" + equipped.type +
                    " node=" + std::to_string(phase ? phase->node : -1) +
                    " dash=" + (live.dash.address ? flag(live.dash.address + 0x118) + "/" +
                        flag(live.dash.address + 0x1ad) + "/" + flag(live.dash.address + 0x1c1) : "-") +
                    " punch=" + flag(live.player + gkUpgrades + 0x161) +
                    " crucible=" + flag(live.player + judgement + 0x15c)).c_str());
            }
#endif
            reply(error + (session.placed() ? " Position may have changed." : ""));
            return false;
        }
        return true;
    };
    if (!readCurrent()) return;
#if defined(LABPLUS_STATE_MODULE)
    // The control state can be active a few ticks before PM_EXPLICIT
    // and after it. Do not place into either side of that transition.
    const bool fromTraversal = !saving && saved->sync && session.traversalWait.active;
    if (session.traversalWait.active || (firstLoad && !saving && (!saved->sync || saved->sync->entry) &&
        !live.dashActive && saved->life == current.life && inputForeground())) {
        if (saving || !inputForeground() || !(saved->life == current.life))
            return reply("Traversal interrupted. No position change requested.");
        const auto move = readTraversal(memory, lookup, current.life.player, current.tick);
        if (move.frame) {
            if (saved->sync && !fromTraversal) return reply("Traversal is changing. No scene entry requested.");
            if (!session.waitForTraversal(requestedAt)) return reply("Traversal release unconfirmed.");
            if (firstLoad) services.log((audit.prefix("traversal-wait") + move.frame->describe()).c_str());
            return;
        }
        if (session.traversalWait.active) {
            if (std::string(move.status) != "inactive") return reply("Traversal release unconfirmed.");
            session.traversalReleased(requestedAt);
            services.log((audit.prefix("traversal-released") + "tick=" + std::to_string(current.tick)).c_str());
        }
    }
    if (first.slot) return reply("Sync ended before graph was built. Previous slot kept.");
    auto preparePopulation = [&](const SyncMember* target) {
        auto& batch = session.population;
        const auto& life = current.life;
        if (batch.ready || (!target && !saved->world)) return true;
        population::Plan plan;
        if (batch.tick < 0) {
            const auto now = sampleWorld(memory, base, lookup, life.level, current.tick);
            if (!now) {
                services.log((audit.prefix("population") + "unavailable").c_str());
                batch.ready = true;
                return true;
            }
            if (target) {
                plan = population::scenePlan(saved->world.get(), *now, target->entity, target->spawned);
            } else {
                plan = population::compare(*saved->world, *now);
            }
            services.log((audit.prefix("population") + plan.describe()).c_str());
            if (plan.changes.empty()) {
                batch.ready = true;
                return true;
            }
        }
        const population::Access access{memory, base, life.level};
        const auto clock = readGameTimerClock(memory, base, kProfile11, life.level, flame);
        if (!clock.valid || clock.ticks != current.tick || !samePlayer(memory, base, life) ||
            !ordinaryGameplay(memory, life.player) || !gameplayVisible(memory, base, kProfile11) ||
            !labAppAvailable() || !inputForeground() || !services.idle() || life.level.name.rfind("game/sp/", 0) != 0 ||
            !hudExecutable(base, reinterpret_cast<void*>(base + population::suspendActor)) ||
            !hudExecutable(base, reinterpret_cast<void*>(base + population::resumeActor)) ||
            !population::verified(memory, base, lookup)) {
            reply("Enemy population preflight failed. Load cancelled.");
            return false;
        }
        const auto result = population::prepare(batch, plan.changes, current.tick, access);
        if (result == population::Phase::Waiting) return false;
        if (result == population::Phase::Refused) {
            reply("Enemy identity or activity changed. Load cancelled.");
            return false;
        }
        services.log((audit.prefix("population-ready") + "confirmed=" + std::to_string(batch.submitted.size()) +
            " ticks=" + std::to_string(current.tick - batch.tick)).c_str());
        return true;
    };
    if (!saving && saved->sync && saved->sync->entry && saved->life == current.life) {
        const auto* target = sync_cancel::target(saved->sync->scene);
        const bool fromScene = session.syncWait.active();
        if (fromScene && !session.syncWait.readyForReplacement(current.tick))
            return reply("Scene released. Replacement window expired.");
        if (!fromTraversal && !fromScene && target && eligibleSyncEntry(memory, base, lookup, *saved->sync) &&
            current.health == saved->sync->health.front() && !preparePopulation(target)) return;
        PlayerStateSession::StartingSync receipt{};
        const auto result = startSyncEntry(memory, base, lookup, *saved->sync, current, services,
            fromTraversal || fromScene ? SyncStartMode::AfterRelease : SyncStartMode::Ordinary, receipt);
        if (result == SyncStartResult::Submitted || result == SyncStartResult::Uncertain)
            session.population = {};
        if (result == SyncStartResult::Submitted) {
            if (fromScene) {
                services.log((audit.prefix("sync-replace") + "released=" + std::to_string(session.syncWait.controller) +
                    " target=" + std::to_string(session.syncWait.cancelledTarget) +
                    " nextTarget=" + std::to_string(target->entity.id) +
                    " elapsedMs=" + std::to_string(requestedAt - session.syncWait.started)).c_str());
                session.syncStopped(requestedAt);
            }
            session.startingSync = receipt;
            services.log((audit.prefix("sync-start") + "controller=" +
                std::to_string(session.startingSync.controller) + " tick=" +
                std::to_string(session.startingSync.spawned)).c_str());
            return;
        }
        if (result == SyncStartResult::Uncertain)
            return reply("Scene start unconfirmed. Target HP or scene may have changed. Reload the level before retrying.", true);
        if (fromScene && result == SyncStartResult::Busy && current.health == saved->sync->health.front()) return;
        if (fromScene) return reply("Scene released. Saved interaction or target no longer available.");
        if (fromTraversal) return reply("Traversal released. Scene entry no longer available.");
        if (result == SyncStartResult::TargetChanged)
            return reply("Saved target absent or health unavailable. No change.");
        return reply(result == SyncStartResult::Busy ? "Player or sync interaction unavailable. No change." :
            "Unsupported sync entry. No change.");
    }
#endif
    if (!saving && saved->sync) return reply(label + " sync ended. No change.");
#if defined(LABPLUS_STATE_MODULE)
    if (session.syncWait.active()) {
        // After the scene the engine can queue a return to the last
        // regular item. Temporary owners use their own verified exit
        // paths below and need not be selectable as a primary.
        const auto player = current.life.player;
        uintptr_t temporary = 0;
        if (!memory.get(player + hands + 0x8808, temporary)) return reply("Hand binding unavailable.");
        const bool active = current.abilities && current.abilities->crucible && current.abilities->crucible->active;
        if (saved->selection && !active && !temporary) {
            const auto pose = sampleHandPhase(memory, player, current.tick);
            if (!pose || pose->queued || pose->switching) return;
            const auto roster = readWeapons(memory, base, player, readTimerInventory(memory, player, lookup), lookup);
            if (!roster) return;
            auto& wait = session.syncWait;
            // A cancelled scene queues a return path before accepting
            // input. Keep the current selection and let the existing
            // guarded reset rebuild that owner's hands once.
            if (wait.cancelledTarget && !wait.resetReturn && pose->pathSize > 0 &&
                pose->held == roster->selected.primary && pose->updated == current.tick &&
                selectionLayoutMatches(lookup) && selectionCodeMatches(memory, base)) {
                wait.resetReturn = true;
                const auto result = interruptSwitch(memory, base, lookup, current, *roster,
                    roster->selected, std::nullopt);
                if (result == SelectionResult::Uncertain)
                    return reply("Hands unconfirmed after scene cancellation. Load stopped.", true);
                return;
            }
            if (!selectionReady(memory, player, current.tick, *roster, *pose)) return;
        }
        // Poll briefly and only on a deferred load that can re-enable pickup.
        auto& wait = session.syncWait;
        if (wait.nextDropPoll || freesInventory(*saved, current)) {
            if (!worldLayoutMatches(lookup) || !drop_detail::layout(lookup))
                return reply("Sync pickup layout unavailable. Load cancelled.");
            const auto drops = drop_detail::pending(memory, saved->life.level.map + kProfile11.mapEntitiesOffset,
                wait, saved->origin,
                [&](uintptr_t type) { return readEntityClass(memory, type, base, kProfile11); },
                [&](uintptr_t entity, Vec3& position) {
                    WorldDetail detail{0, WorldKind::Pickup};
                    if (!worldDetail(memory, {}, saved->life.level.map, entity, detail) || !detail.valid()) return false;
                    position = detail.origin;
                    return true;
                });
            const auto clock = readGameTimerClock(memory, base, kProfile11, saved->life.level, flame);
            if (!clock.valid || clock.ticks != wait.tick || !samePlayer(memory, base, saved->life))
                return reply("Sync pickup owner changed. Load cancelled.");
            if (!drops || *drops) {
                if (!wait.nextDropPoll) services.log(drops ? "Player state: waiting for scene pickups." :
                    "Player state: retrying scene pickup observation.");
                wait.nextDropPoll = requestedAt + 40;
                return;
            }
        }
        if (wait.cancelledTarget) {
            services.log((audit.prefix("sync-release") + "target=" + std::to_string(wait.cancelledTarget) +
                " elapsedMs=" + std::to_string(requestedAt - wait.started) +
                " reset=" + std::to_string(wait.resetReturn)).c_str());
        }
        session.syncStopped(requestedAt);
        services.log(("Player state: " + label + " sync released.").c_str());
    }
#endif
    if (saving) {
        InputFrame frame;
        if (inputLayoutMatches(lookup) && inputCodeMatches(memory, base) && frame.read(memory, base, current.life))
            current.held = frame.capture();
        captureHands(memory, base, lookup, current);
        current.world = sampleWorld(memory, base, lookup, current.life.level, current.tick);
#if defined(LABPLUS_STATE_MODULE)
        auto move = readTraversal(memory, lookup, current.life.player, current.tick);
        if (current.traversal && !move.frame)
            return reply("Traversal changed during capture. Previous slot kept.");
        current.traversal = std::move(move.frame);
        if (current.traversal) {
            const char* status = nullptr;
            current.traversal->aligned = traversal::sampleAligned(memory, lookup, current.life.player,
                *current.traversal, current.tick, [&](uintptr_t a) { return timerResourceName(memory, a, lookup); }, &status);
            auto& history = session.approaches;
            const auto* search = history.map == current.life.level.map && history.player == current.life.player &&
                history.birth == current.life.spawned ? &history.wall : nullptr;
            current.traversal->contact = traversal::contact(memory, lookup, current.life.player,
                *current.traversal, current.tick, search);
            current.traversal->handTree = traversal::sampleHandTree(memory, lookup, current,
                [&](uintptr_t a) { return timerResourceName(memory, a, lookup); });
            const auto mixStatus = traversal::blend::capture(memory, lookup, current,
                [&](uintptr_t a) { return timerResourceName(memory, a, lookup); });
            const auto& c = current.traversal->contact;
            services.log((audit.prefix("aligned") + status + " contact=" + std::to_string(bool(c)) +
                " search=" + std::to_string(c ? c->found : 0) +
                " handTree=" + std::to_string(current.traversal->handTree.size()) + " " + mixStatus).c_str());
        }
        if (current.traversal && current.traversal->entryTick() > 0) {
            const auto& life = current.life;
            current.traversal->approach = session.approaches.find(*current.traversal, current.tick, current.origin,
                life.level.map, life.player, life.spawned);
        }
        captureTemporaryPose(memory, lookup, current);
        const auto& phase = current.handPhase;
        const char* moduleStatus = "missing.selection";
        if (phase && current.selection && current.selection->primary == phase->held &&
            !phase->switching && !phase->queued) {
            LiveAction item;
            if (const auto* error = readAction(memory, base, lookup, live.player, phase->held, item)) {
                moduleStatus = error;
            } else {
                current.actionDeadlines = item.deadlines(memory, lookup, current.tick);
                current.continuingAttack = current.actionDeadlines && current.held &&
                    (current.held->buttons & HeldActions::attack) && item.sample.attackInput &&
                    item.sample.canShoot && item.sample.allowed && !item.sample.release[0] &&
                    !item.sample.inhibited[0];
                moduleStatus = captureModule(memory, lookup, item, current);
                captureLoop(memory, lookup, current, services);
                if (!item.sample.attackInput && !item.sample.triggered && !item.sample.charge)
                    captureTail(memory, lookup, current, services);
            }
        }
        captureActorAnimations(memory, base, lookup, current, services, label);
        if (current.world)
            current.events = sampleEvents(memory, base, lookup, current.life.level, *current.world);
#endif
        const auto end = readGameTimerClock(memory, base, kProfile11, current.life.level, flame);
        if (!end.valid || end.ticks != current.tick || !services.idle())
            return reply("Simulation advanced during capture. Previous slot kept.");
        if (!samePlayer(memory, base, current.life) || !session.store(slot, current))
            return reply("Session mismatch. Previous slot kept.");
        const bool requested = services.preview(slot, current.health, GetTickCount64());
        services.log(("Player input: " + label + " saved=" +
            (current.held ? current.held->describe() : "unavailable") + " " + frame.timing(current.tick)).c_str());
#if defined(LABPLUS_STATE_MODULE)
        audit.source = current.tick;
        audit.revision = audit.id;
        session.captureIds[slot - 1] = audit.id;
        session.playback = {slot, 0, current.tick, current.tick, audit.id, true};
        services.log((audit.prefix("traversal") + move.status +
            (current.traversal ? " " + current.traversal->describe() : "")).c_str());
        services.log((audit.prefix("capture") + loss::coverage(current) + " moduleCapture=" +
            moduleStatus + " serializer=" +
            serializerStatus(memory, base, lookup, current.life, current.tick)).c_str());
        reported = true;
        auditFrame(memory, base, lookup, current, audit, services, "control", 0, current.tick);
        services.log(("Player world: " + label + " " +
            (current.world ? current.world->describe() : "unavailable")).c_str());
        if (current.world) {
            const auto count = std::count_if(current.world->details.begin(), current.world->details.end(),
                [](const auto& d) { return d.kind == WorldKind::Actor && d.flags == aiMotionFlags; });
            services.log(("Player motion: " + label + " captured=" + std::to_string(count) +
                " queue=" + std::to_string(actorMotionCodeMatches(memory, base) ? actorQueueIndex(memory, base) : -1) +
                " code=" + std::to_string(actorMotionCodeMatches(memory, base)) +
                " layout=" + std::to_string(actorMotionLayoutMatches(lookup))).c_str());
        }
        services.log(("Player snapshot: " + label + " routes=" +
            std::to_string(std::count_if(current.actorAnimations.begin(), current.actorAnimations.end(),
                [](const auto& a) { return a.route.has_value(); })) + "/" +
            std::to_string(current.actorAnimations.size()) + " hands=" +
            std::to_string(phase && phase->route ? int(phase->route->nodes.size()) : -1) +
            " item=" + std::to_string(phase && phase->itemClips ? int(phase->itemClips->leaves.size()) : -1) +
            " events=" + (current.events ? current.events->describe() : "unavailable")).c_str());
        if (!current.blade && phase && phase->node == 148)
            services.log("Player blade: charge sample unavailable.");
        if (current.blade) {
            const auto& b = *current.blade;
            services.log(("Player blade: " + label + " state=" + std::to_string(b.state) +
                " charge=" + std::to_string(b.percent) + " ticks=" + std::to_string(b.duration) +
                "/" + std::to_string(b.nominal) + " values=" + std::to_string(b.values.size()) +
                " model=" + std::to_string(b.model ? b.model->leaves.size() : 0)).c_str());
        }
        services.log(("Player animation: " + label + " " +
            (phase ? phase->describe() : "unavailable") +
            (current.selection ? " primary=" + std::to_string(current.selection->primary) +
                " previous=" + std::to_string(current.selection->previous) : " primary=unknown")).c_str());
#endif
        return reply(label + (current.world ? " saved (player, partial world). " : " saved (player only). ") +
            (current.traversal ? "Traversal saved. Partial restore only. " : "") +
            current.resourceSummary() + (requested ? "" : " Preview unavailable."));
    }
    const bool compatible = saved->compatible(current);
#if defined(LABPLUS_STATE_MODULE)
    if (!compatible || (!session.placed() && !session.waitingForDash() && !session.perkSwitch.active() && !session.statusWait && !session.quickSent)) {
        services.log((audit.prefix("check") + "tick=" + std::to_string(current.tick) +
            (compatible ? " player=compatible " : " player=incompatible ") +
            "coverage=" + loss::coverage(*saved)).c_str());
    }
#endif
    if (!compatible) return reply("Player, level, slot, ammo, abilities or upgrades changed. Restore refused.");
    if (live.dashActive) {
        if (!session.waitingForDash()) {
            if (!saved->abilities || !saved->abilities->dash || !current.abilities ||
                !dashExitLayoutMatches(lookup) || !dashExitCodeMatches(memory, base) ||
                !labAppAvailable() || !samePlayer(memory, base, current.life) ||
                !gameplayVisible(memory, base, kProfile11) ||
                playerMotion(memory, live.player) == PlayerMotion::Unavailable ||
                !live.abilitiesBound(memory, *current.abilities, true) ||
                !requestDashExit(memory, base, live.dash.address))
                return reply("Cannot verify dash exit. No position change requested.");
            services.log(("Player state: " + label + " requested dash exit.").c_str());
        }
        if (!session.deferForDash(GetTickCount64())) return reply("Dash exit unconfirmed.");
        return;
    }
    if (session.waitingForDash()) {
        session.dashStopped();
        services.log(("Player state: " + label + " dash exit confirmed.").c_str());
    }
#if defined(LABPLUS_STATE_MODULE)
    const auto quick = session.quickSent ? ModuleSelection::Ready : leaveQuick(memory, base, lookup, current, *saved);
    if (quick == ModuleSelection::Uncertain)
        return reply("Temporary item return uncertain. Reload the level before retrying.", true);
    if (quick == ModuleSelection::Cancelled) return reply("Temporary item owner unavailable. Load cancelled.");
    const auto status = prepareStatus(memory, base, lookup, current, *saved, live, session, services);
    if (status == ModuleSelection::Waiting) return;
    if (status == ModuleSelection::Uncertain)
        return reply("Status change uncertain. Reload the level before retrying.", true);
    if (status == ModuleSelection::Cancelled) return reply("Cannot verify temporary item. Load cancelled.");
    const auto transient = prepareQuick(memory, base, lookup, current, *saved, session, services);
    if (transient == ModuleSelection::Uncertain)
        return reply("Hand binding uncertain. Reload the level before retrying.", true);
    if (transient == ModuleSelection::Waiting) return;
    if (transient == ModuleSelection::Cancelled) return reply("Cannot verify temporary pose. Load cancelled.");
    const auto module = prepareModule(memory, base, lookup, current, *saved, session, services);
    if (module == ModuleSelection::Uncertain)
        return reply("Module change uncertain. Reload the level before retrying.", true);
    if (module == ModuleSelection::Waiting) return;
    if (module == ModuleSelection::Cancelled) return reply("Module change interrupted. Load cancelled.");
    if (!preparePopulation(nullptr)) return;
    // Keep the slot immutable. Re-enter through normal physics only when
    // motion intent is live or can legally be replayed. Never inject jump.
    std::optional<PlayerState> approach;
    if (!session.placed() && saved->traversal && saved->traversal->useApproach() && inputForeground()) {
        const auto& entry = *saved->traversal->approach;
        InputFrame frame;
        const auto held = frame.read(memory, base, current.life) ? frame.capture() : std::nullopt;
        const bool forward = held && (held->buttons & HeldActions::forward);
        const bool replay = session.input.enabled() && entry.forward && held &&
            !(held->buttons & HeldActions::back) && inputLayoutMatches(lookup) && inputCodeMatches(memory, base);
        session.enteringTraversal = forward || replay;
        if (session.enteringTraversal) services.log((audit.prefix("traversal-entry") +
            "tick=" + std::to_string(entry.tick) + " forward=" + (forward ? "live" : "saved")).c_str());
    }
    // A buffered placement must always target the same pose, even if a
    // direction key was released between the request and its readback.
    if (!session.placed() && saved->traversal && traversal::enterable(*saved->traversal) && inputForeground())
        session.enteringTraversal = true;
    if (session.enteringTraversal) {
        approach = *saved;
        if (traversal::enterable(*saved->traversal)) traversal::placeContact(*saved->traversal, *approach);
        else saved->traversal->approach->place(*approach);
        if (!approach->valid()) return reply("Invalid traversal approach.");
        saved = &*approach;
    }
#endif
    if (!saved->atPose(current)) {
        const bool retry = session.placed();
        if (!session.tryPlacement(GetTickCount64(), current.tick)) return;
        float height = 0, clearance = 0;
        if (!placementHeight(memory, base, height, clearance) || !labAppAvailable()) return reply("Cannot verify view height.");
        const auto command = saved->viewCommand(height, clearance);
        services.log(("Player state: " + label + (retry ? " retrying placement from " : " placing from ") +
            current.resourceSummary() + " to " + saved->resourceSummary()).c_str());
        api.executeCommand(command.c_str());
        current = {};
        if (!readCurrent()) return;
        if (!saved->compatible(current)) return reply("Identity changed after placement. Position may have changed.");
        if (!saved->atPose(current)) {
            char info[256];
            sprintf_s(info, "Player state: awaiting placement. Origin delta %.4f,%.4f,%.4f pitch/yaw delta %.4f,%.4f",
                current.origin.x - saved->origin.x, current.origin.y - saved->origin.y,
                current.origin.z - saved->origin.z, current.angles.x - saved->angles.x, current.angles.y - saved->angles.y);
            services.log(info);
        }
    }
    if (!saved->atPose(current)) return; // A buffered setviewpos may run next frame.
    std::optional<ActorPlan> actors;
    if (saved->world) {
        const auto now = sampleWorld(memory, base, lookup, current.life.level, current.tick);
        if (now) actors = planActorHealth(*saved->world, *now);
#if defined(LABPLUS_STATE_MODULE)
        current.world = now;
        if (now && saved->events) {
            current.events = sampleEvents(memory, base, lookup, current.life.level, *now);
            services.log(("Player events: " + label + " before restore " +
                (current.events ? compareEvents(*saved->events, *current.events) : "unavailable")).c_str());
        }
#endif
        services.log(("Player world: " + label + " before player restore " +
            (now ? compareWorld(*saved->world, *now).describe() : "unavailable")).c_str());
    }
#if defined(LABPLUS_STATE_MODULE)
    auditFrame(memory, base, lookup, *saved, audit, services, "before-scalars", 0, current.tick, &current);
    // Diagnostic reads cannot supply values or addresses to restore.
    current.events.reset();
    current.world.reset();
#endif
    const auto target = saved->atTick(current.tick);
    switch (apply(memory, base, current, target, live)) {
    case WriteResult::Confirmed: {
        session.recordApplied(slot, current.tick);
        std::string scope = " (player only, world unchanged). ";
#if defined(LABPLUS_STATE_MODULE)
        session.population = {};
        audit.applied = current.tick;
        session.playback.operation = audit.id;
        const char* healthResult = "skipped";
        bool actorsReady = false;
#endif
        if (actors) {
            const auto outcome = restoreActors(memory, base, lookup, current, *actors);
#if defined(LABPLUS_STATE_MODULE)
            actorsReady = outcome == WriteResult::Confirmed;
#endif
            const auto count = std::to_string(actors->changes.size());
            const auto skipped = std::to_string(actors->unmatched);
            const auto detail = outcome == WriteResult::Confirmed ? "confirmed" :
                outcome == WriteResult::Refused ? "refused" :
                outcome == WriteResult::RolledBack ? "rolled back" : "uncertain";
#if defined(LABPLUS_STATE_MODULE)
            healthResult = detail;
#endif
            services.log(("Player actors: " + label + " " + detail + " changes=" + count +
                " rebound=" + std::to_string(actors->rebound) +
                " unchanged=" + std::to_string(actors->unchanged) + " unmatched=" + skipped).c_str());
            if (outcome == WriteResult::Uncertain)
                return reply("Player applied. Enemy HP rollback uncertain. Reload the level before retrying.", true);
            scope = " (player, partial world). Enemy HP " + std::string(detail) +
                " for " + count + " changes, unmatched " + skipped + ". ";
            if (outcome == WriteResult::Confirmed &&
                !restoreActorMotion(memory, base, lookup, current, *actors, services, session, scope))
                return reply("Player applied. AI movement uncertain. Reload the level before retrying.", true);
        }
#if defined(LABPLUS_STATE_MODULE)
        if (actors) for (const auto& change : actors->changes) {
            services.log(("Player actor: " + label + " index=" + std::to_string(change.identity.index) +
                " current=" + std::to_string(change.before) + " saved=" + std::to_string(change.after)).c_str());
        }
        if (saved->selection) {
            const auto prior = sampleHandPhase(memory, live.player, current.tick);
            if (prior) services.log(("Player switch: " + label + " " + prior->describe()).c_str());
        }
#endif
        auto selection = saved->selection
            ? restoreSelection(memory, base, lookup, current, *saved->selection, saved->handPhase)
            : SelectionResult::Unavailable;
#if defined(LABPLUS_STATE_MODULE)
        LiveAction equipped;
        const auto id = saved->actionDeadlines && !readAction(memory, base, lookup, live.player,
            saved->actionDeadlines->token, equipped) ? equipped.identity(memory, lookup) : std::nullopt;
        const bool sameAction = saved->actionDeadlines
            ? id && id->sameItem(*saved->actionDeadlines)
            : saved->handPhase && saved->selection && saved->handPhase->held == saved->selection->primary &&
                (selection == SelectionResult::Current || selection == SelectionResult::Reset) &&
                (!saved->blade || readBlade(memory, base, lookup, live.player,
                    sampleHandPhase(memory, live.player, current.tick).value_or(HandPhase{})).has_value());
        const bool resumeCharge = sameAction && session.input.enabled() && saved->held &&
            (saved->held->buttons & HeldActions::mod) && saved->blade && saved->handPhase && saved->selection &&
            saved->selection->primary == saved->handPhase->held && windupSample(*saved->handPhase, *saved->blade) &&
            windupServices(memory, base, lookup) && inputLayoutMatches(lookup) && inputCodeMatches(memory, base);
        if (resumeCharge && selection == SelectionResult::Current)
            selection = interruptCharge(memory, base, lookup, current, *saved, services);
        if (selection == SelectionResult::Current && sameAction && !resumeCharge && saved->selection &&
            savedIdle(*saved->selection, saved->handPhase) && saved->actionDeadlines && equipped.bound(memory) &&
            (!saved->held || !(saved->held->buttons & HeldActions::weapon))) {
            const auto prior = sampleHandPhase(memory, live.player, current.tick);
            if (prior && prior->node != saved->handPhase->node)
                selection = resetEquipped(memory, base, lookup, current, *saved, services);
        }
        if (approach && saved->handPhase && saved->selection && saved->actionDeadlines &&
            traversal::enterable(*saved->traversal) && traversal::blend::loopingOrigin(*saved->traversal) &&
            selection == SelectionResult::Current && sameAction && equipped.bound(memory) &&
            !equipped.sample.attackInput && !equipped.sample.triggered) {
            const auto prior = sampleHandPhase(memory, live.player, current.tick);
            if (prior && prior->node != saved->handPhase->previous) {
                selection = resetEquipped(memory, base, lookup, current, *saved, services);
                const auto after = sampleHandPhase(memory, live.player, current.tick);
                services.log(after && after->node == saved->handPhase->previous ?
                    "Player traversal: predecessor.ready" : "Player traversal: predecessor.unconfirmed");
            }
        }
        if (selection == SelectionResult::Instant && saved->actionDeadlines) session.pendingItem = slot;
        const bool temporary = target.quickAction && target.handPhase &&
            target.handPhase->held == target.quickAction->token;
        bool poseConfirmed = false, quickConfirmed = false;
        if (target.quickAction && selection != SelectionResult::Uncertain) {
            const auto pose = saved->temporaryPose
                ? restorePoseClocks(memory, base, lookup, *saved, current.tick) : WriteResult::Confirmed;
            if (saved->temporaryPose) {
                if (pose == WriteResult::Uncertain)
                    return reply("Pose clock rollback uncertain. Reload the level before retrying.", true);
                poseConfirmed = pose == WriteResult::Confirmed;
                services.log(poseConfirmed ? "Player quick: pose aligned." :
                    "Player quick: pose clocks skipped.");
            }
            const auto time = pose == WriteResult::Confirmed
                ? restoreQuickTime(memory, base, lookup, target) : WriteResult::Refused;
            if (time == WriteResult::Uncertain)
                return reply("Quick action timer rollback uncertain. Reload the level before retrying.", true);
            quickConfirmed = time == WriteResult::Confirmed;
            services.log(quickConfirmed ? "Player quick: clocks confirmed." :
                "Player quick: clocks skipped.");
        }
        const auto deadlines = restoreActionDeadlines(memory, base, lookup, target, selection, current.tick);
        if (deadlines == WriteResult::Uncertain)
            return reply("Player applied. Action timer rollback uncertain. Reload the level before retrying.", true);
        if (saved->graphTail && sameAction && deadlines == WriteResult::Confirmed &&
            (selection == SelectionResult::Current || selection == SelectionResult::Reset) &&
            equipped.bound(memory) && !equipped.sample.attackInput && !equipped.sample.triggered) {
            const auto outcome = resumeTail(memory, base, lookup, *saved, current, services);
            if (outcome == WriteResult::Uncertain)
                return reply("Graph binding uncertain. Reload the level before retrying.", true);
            services.log(outcome == WriteResult::Confirmed ? "Player route: bound." : "Player route: unavailable.");
        }
        const auto handsSelection = saved->actionDeadlines && !sameAction ? SelectionResult::Unavailable : selection;
        if (!restoreAnimations(memory, base, lookup, current, *saved, session, services, actorsReady, handsSelection))
            return reply("Player applied. Animation rollback uncertain. Reload the level before retrying.", true);
#endif
        HudElements elements;
        const bool found = hudLayoutMatches(lookup) && findHud(memory, base, live.player, elements);
        const bool vitals = found && syncVitals(memory, base, lookup, target, elements, services);
        const bool meters = found && syncMeters(memory, base, lookup, target, live, elements.display, services);
        const bool abilityHud = found && syncAbilityHud(memory, base, lookup, target, elements, live);
        const bool synced = target.ammo.empty() ||
            (found && syncAmmoHud(memory, base, lookup, target, live, elements, services));
        if (selection == SelectionResult::Instant || (selection == SelectionResult::Reset && !synced))
            session.requestAmmoRefresh();
#if defined(LABPLUS_STATE_MODULE)
        if (approach && selection != SelectionResult::Uncertain && traversal::enterable(*saved->traversal) &&
            inputForeground() && services.idle() && inputLayoutMatches(lookup) &&
            samePlayer(memory, base, current.life)) {
            const auto& f = *saved->traversal;
            allowContact(memory, lookup, live.player, f, current.tick);
            if (!f.phases[traversal::Climb] || autoAttachWall(memory, base, lookup, current.life, current.tick, session.traversalWait)) {
                session.resumeTraversal = {slot, current.tick, 0, session.captureIds[slot - 1]};
                services.log((audit.prefix("traversal-contact") + "tick=" + std::to_string(current.tick)).c_str());
            }
        }
#endif
        if (selection != SelectionResult::Uncertain && session.input.enabled()) {
            auto held = saved->held;
#if defined(LABPLUS_STATE_MODULE)
            if (saved->traversal) {
                held = HeldActions{approach && !session.resumeTraversal.slot &&
                    approach->traversal->useApproach() && approach->traversal->approach->forward ? HeldActions::forward : 0};
                session.traversalInputs = held->buttons ? 3 : 0;
            }
            if (held) held = held->forEquippedItem(sameAction);
            if (held && (held->buttons & HeldActions::attack) && equipped.sample.release[0]) {
                // A reset may need one natural button-up step before the
                // engine accepts the saved hold. Never clear the live latch.
                held->buttons &= ~HeldActions::attack;
                if (saved->continuingAttack && deadlines == WriteResult::Confirmed && target.actionDeadlines) {
                    const auto mode = equipped.sample.mode;
                    session.resumeAttack = {slot, current.tick, target.actionDeadlines->fireAt[mode], mode};
                }
            }
#endif
            if (inputLayoutMatches(lookup) && inputCodeMatches(memory, base)) session.input.begin(held);
            else {
                session.input.clear("unsupported layout");
#if defined(LABPLUS_STATE_MODULE)
                session.resumeAttack = {};
#endif
            }
#if defined(LABPLUS_STATE_MODULE)
            if (resumeCharge && (session.input.active.buttons & HeldActions::mod) && !session.windup.slot &&
                (selection == SelectionResult::Current || selection == SelectionResult::Instant ||
                    selection == SelectionResult::Reset)) {
                auto& entry = session.chargeEntry;
                entry = {slot, current.tick, current.tick, 0, {}};
                LiveAction item;
                if (deadlines == WriteResult::Confirmed && target.actionDeadlines &&
                    !readAction(memory, base, lookup, live.player, target.actionDeadlines->token, item)) {
                    const auto identity = item.deadlines(memory, lookup, current.tick);
                    if (identity && identity->sameItem(*target.actionDeadlines))
                        entry.priorEvent = priorActionEvent(memory, item.address, item.sample,
                            [&] { return item.bound(memory); });
                }
            }
#endif
            services.log(("Player input: " + label + " " + session.input.status()).c_str());
        }
#if defined(LABPLUS_STATE_MODULE)
        const auto buttons = saved->held ? saved->held->buttons & HeldActions::weapon : uint64_t{};
        const auto held = session.input.enabled() ? buttons & session.input.active.buttons : uint64_t{};
        const bool seekModels = saved->moduleAction && saved->moduleAction->clocks.seekable &&
            saved->selection && !session.bindIdle.slot && !savedIdle(*saved->selection, saved->handPhase);
        const bool timerOnly = !seekModels && saved->moduleAction && timedHold(*saved->moduleAction, held);
        if (sameAction && saved->moduleAction && saved->selection && saved->handPhase &&
            saved->selection->primary == saved->handPhase->held && !session.chargeEntry.slot && !session.windup.slot &&
            (timerOnly || seekModels || (saved->loopPrefix && held == HeldActions::attack)) &&
            (selection == SelectionResult::Current || selection == SelectionResult::Instant ||
                selection == SelectionResult::Reset)) {
            session.moduleEntry = {slot, current.tick, -1, 0, held, timerOnly};
            if (!bindModuleEntry(memory, base, lookup, current.tick, session, services, true))
                return reply("Module rollback uncertain. Reload the level before retrying.", true);
        }
        const auto clockResult = !deadlines ? "skipped" : *deadlines == WriteResult::Confirmed ? "confirmed" :
            *deadlines == WriteResult::RolledBack ? "rollback" : "refused";
        services.log((audit.prefix("apply") + appliedSections(session, selection, healthResult, actors) +
            " actionClocks=" + clockResult + " actionOwner=" + (sameAction ? "confirmed" : "unavailable") +
            " continuingAttack=" + (saved->continuingAttack ? "1" : "0") +
            " temporaryPose=" + (temporary ? (poseConfirmed ? "aligned" : "skipped") : "none") +
            " quickClocks=" + (quickConfirmed ? "confirmed" : target.quickAction ? "skipped" : "none")).c_str());
        reported = true;
        auditFrame(memory, base, lookup, *saved, audit, services, "verify", 0, current.tick);
        if (saved->traversal) scope += session.resumeTraversal.slot ? "Traversal pending. " :
            approach ? "Traversal entry attempted. Phase not restored. " :
            "Traversal not restored. ";
#endif
        return reply(label + " applied and read back" + scope + saved->resourceSummary() +
            (saved->selection ? selectionMessage(selection) : "") +
#if defined(LABPLUS_STATE_MODULE)
            (temporary && !poseConfirmed ? " Temporary pose unconfirmed." : "") +
            (saved->actionDeadlines && !sameAction ? " Module mismatch. Weapon input skipped." : "") +
#endif
            (saved->support ? "" : " Legacy slot, no saved ledge position.") +
            (saved->abilities ? "" : " Legacy slot, abilities unchanged.") +
            (session.ammoRefreshPending() ? " Ammo HUD check pending." : synced ? "" : " Ammo HUD refresh unconfirmed.") +
            (meters ? "" : " Equipment HUD refresh unconfirmed.") +
            (vitals ? "" : " HP/armor HUD refresh unconfirmed.") +
            (abilityHud ? "" : " Dash/Blood Punch HUD refresh unconfirmed."), selection == SelectionResult::Uncertain);
    }
    case WriteResult::Refused:
        return reply("Values changed after placement. Only position may have changed.");
    case WriteResult::RolledBack:
        return reply("Restore failed. Scalar values rolled back. Position may have changed.");
    case WriteResult::Uncertain:
        return reply("Restore uncertain. Reload the level before retrying.", true);
    }
}
}

static void stepPlayerStates(const MeathookHudApi& api, PlayerStateSession& session,
    const GameProfile* profile, bool available, const PlayerStateServices& services) {
    using namespace player11;
    try {
        const bool local = profile == &kProfile11 && available;
        const auto before = session.input.requested;
        session.input.set(holdSwitch.poll(api, local));
        if (before != session.input.requested) {
            frameInput.retire();
            services.log(("Player input: " + session.input.status()).c_str());
        }
#if defined(LABPLUS_STATE_MODULE)
        if (local && !session.pending() && !session.blocked()) rememberApproach(session);
#endif
        if (!session.active()) return;
        if (!available || (session.lifetime() && !local)) {
            frameInput.retire();
            session.reset();
            services.clear();
            return;
        }
        player11::run(api, session, profile, services);
#if defined(LABPLUS_STATE_MODULE)
        if (local && session.resumeTraversal.slot && services.idle() && labAppAvailable())
            player11::advanceContact(session);
#endif
        auto& input = session.input;
        if (!input.active.buttons) return;
        const auto* life = session.lifetime();
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const WallMemory memory;
        if (!local || !input.enabled() || !life || session.blocked() || session.pending() ||
            !labAppAvailable() || !samePlayer(memory, base, *life) ||
            playerMotion(memory, life->player) == player11::PlayerMotion::Unavailable ||
            !frameInput.arm(memory, base, *life, input.active, input.first)) {
            input.clear("unavailable");
            services.log(("Player input: " + input.status()).c_str());
        }
    } catch (const std::exception& error) {
        frameInput.retire();
        session.finish("State operation interrupted.", true);
        api.consolePrint("Player state stopped: %s\n", error.what());
    }
}

#if !defined(LABPLUS_STATE_MODULE)
static const PlayerStateServices playerStateServices{
    [] { return practiceLiveBridge.idleForPlayerState(); },
    [](unsigned slot, float health, uint64_t now) {
#if defined(LABPLUS_STATE_NO_GRAPHICS)
        return statePreview::publisher().request(slot, health, now, false);
#else
        return statePreview::publisher().request(slot, health, now);
#endif
    },
    [] { statePreview::publisher().reset(); },
    note
};
#endif

#if !defined(LABPLUS_STATE_HOST)
static void pollPlayerStates(const MeathookHudApi& api, PlayerStateSession& session,
    const GameProfile* profile, bool available) {
#if defined(LABPLUS_STATE_MODULE)
    // The development module never registers engine callbacks of its own.
    (void)api;
    (void)session;
    (void)profile;
    (void)available;
#else
    stepPlayerStates(api, session, profile, available, playerStateServices);
#endif
}
#endif
