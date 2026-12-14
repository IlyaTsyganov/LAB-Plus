#pragma once

#include "player_state_event_capture.h"
#include "player_state_hud.h"
#include "player_state_observation.h"
#include "player_state_sync_wait.h"
#include <cmath>
#include <optional>
#include <unordered_map>

namespace player11 {
// An idle pickup can acquire a target only AFTER the load makes room for it.
// Wait for the engine to collect or remove nearby drops from this scene.
// Never hold inventory constant across subsequent player input.
inline bool freesInventory(const PlayerState& saved, const PlayerState& live) {
    if (saved.health < live.health || saved.armor < live.armor) return true;
    for (const auto& pool : saved.ammo) {
        for (const auto& now : live.ammo) {
            if (pool.samePool(now) && pool.count < now.count) return true;
        }
    }
    return false;
}

namespace drop_detail {
inline bool layout(const GraphLookup& lookup) {
    constexpr auto movement = "idDeclProp_MovementComponent";
    constexpr auto attraction = "idDeclProp_MovementComponent::attractMovement_t";
    return hudField(lookup, "idEntity", "markedForDelete", "bool", 0xa4, 1) &&
        hudField(lookup, "idBloatedEntity", "spawnTime", timeType, 0x298, 8) &&
        hudField(lookup, "idBloatedEntity", "poolState", "entityPoolState_t", 0xac0, 4) &&
        hudField(lookup, "idProp2", "droppedFromAI", "bool", 7588, 1) &&
        hudField(lookup, "idProp2", "thinkComponent", "idThinkComponent*", 7120, 8) &&
        hudField(lookup, "idMovementThinkComponent", "componentData", "idDeclProp_MovementComponent*", 112, 8) &&
        hudField(lookup, movement, "attactMovement", attraction, 252, 20) &&
        hudField(lookup, attraction, "attractRadius", "float", 4, 4);
}

inline bool reaches(Vec3 origin, Vec3 destination, float attractionRadius) {
    const auto x = origin.x - destination.x;
    const auto y = origin.y - destination.y;
    const auto z = origin.z - destination.z;
    return x * x + y * y + z * z <= attractionRadius * attractionRadius;
}

// All borrowed references are confined to one callback. The caller verifies
// the game clock and the player again before proceeding with placement.
template<class Memory, class ClassName, class Origin>
std::optional<bool> pending(const Memory& raw, uintptr_t table, const SyncWait& wait,
    Vec3 destination, ClassName className, Origin origin) {
    using event_detail::readableRange;
    StateObservation<Memory> observed{raw, {}};
    uintptr_t slots = 0;
    uint32_t count = 0;
    if (!observed.get(table, slots) || !observed.get(table + 8, count) || !count || count > 32768 ||
        !readableRange(slots, count * sizeof(event_detail::Slot))) return {};
    std::vector<event_detail::Slot> rows(count);
    if (!raw.read(slots, rows.data(), count * sizeof(rows[0]))) return {};
    std::unordered_map<uintptr_t, bool> props;
    bool found = false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto entity = rows[i].entity;
        if (!entity) continue;
        uintptr_t type = 0;
        if (!readableRange(entity, 8) || !raw.get(entity, type)) return {};
        auto [it, fresh] = props.try_emplace(type);
        if (fresh) it->second = className(type) == "idProp2";
        if (!it->second) continue;
        int64_t birth = 0;
        if (!readableRange(entity, 7589) || !raw.get(entity + 0x298, birth)) return {};
        if (birth < wait.spawned || birth > wait.released) continue;
        const auto at = slots + i * sizeof(rows[0]);
        uint32_t id = 0, generation = 0;
        uintptr_t check = 0;
        int64_t confirmed = 0;
        uint8_t removed = 0, drop = 0;
        int pool = 0;
        if (!observed.get(at, id) || id != rows[i].id ||
            !observed.get(at + 4, generation) || generation != rows[i].generation ||
            !observed.get(at + 8, check) || check != entity ||
            !observed.get(entity, check) || check != type ||
            !observed.get(entity + 0x298, confirmed) || confirmed != birth ||
            !observed.get(entity + 0xa4, removed) || removed > 1 ||
            !observed.get(entity + 0xac0, pool) ||
            !observed.get(entity + 7588, drop) || drop > 1) return {};
        if (removed || pool == 1 || !drop) continue;
        uintptr_t component = 0, definition = 0;
        if (!observed.get(entity + 7120, component)) return {};
        if (!component) continue;
        if (!readableRange(component, 120) || !observed.get(component, type)) return {};
        if (className(type) != "idMovementThinkComponent") continue;
        float attractionRadius = 0;
        Vec3 position{};
        if (!observed.get(component + 112, definition) || !readableRange(definition, 260) ||
            !observed.get(definition + 256, attractionRadius) || !std::isfinite(attractionRadius) || attractionRadius < 0 ||
            !origin(entity, position)) return {};
        if (reaches(position, destination, attractionRadius)) {
            found = true;
            break;
        }
    }
    if (!observed.unchanged()) return {};
    return found;
}
}
}
