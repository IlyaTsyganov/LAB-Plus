#pragma once

#include "player_state_actor_motion.h"
#include "player_state_hud.h"
#include "enemy_telemetry.h"

// The map table owns entity identity. Only compare scalar observations from a
// single simulation tick. The game must retain ownership of all entity memory.
namespace player11 {
inline bool worldLayoutMatches(const GraphLookup& lookup) {
    auto field = [&](const char* type, const char* name, const char* expected, int offset, int size) {
        return hudField(lookup, type, name, expected, offset, size);
    };
    return field("idEntity", "markedForDelete", "bool", 0xa4, 1) &&
        field("idEntity", "physics", "idPhysics*", 0x1d0, 8) &&
        field("idBloatedEntity", "thinkFlags", "int", 0x628, 4) &&
        field("idBloatedEntity", "spawnTime", timeType, 0x298, 8) &&
        field("idBloatedEntity", "poolState", "entityPoolState_t", 0xac0, 4) &&
        field("idPhysics", "type", "physicsType_t", 0x14, 4) &&
        field("idPhysics", "mapInstance", "idMapInstance*", 0x70, 8) &&
        field("idHavokPhysics_Dummy", "worldOrigin", "idVec3", 0xb0, 12) &&
        field("idHavokPhysics_Base", "bodyOrigin", "idVec3", 0xb0, 12) &&
        field("idHavokPhysics_Base", "bodyLinearVelocity", "idVec3", 0xf8, 12) &&
        field("idEncounterManager", "isEnabled", "bool", 0xb58, 1) &&
        field("idEncounterManager", "isPaused", "bool", 0xb59, 1) &&
        field("idEncounterManager", "isPausedForAvailableSpawn", "bool", 0xb5a, 1) &&
        field("idEncounterManager", "activeScriptIndex", "int", 0xd00, 4) &&
        field("idEncounterManager", "waitingForExitTrigger", "bool", 0xd09, 1) &&
        field("idProp2", "currentRespawnTime", timeType, 0x1cc8, 8) &&
        field("idMover", "move", "idMover::moveState_t", 0x2860, 72) &&
        field("idMover::moveState_t", "stage", "idMover::moveStage_t", 0, 4) &&
        field("idMover::moveState_t", "movetime", timeType, 0x10, 8) &&
        field("idProjectile", "state", "projectileState_t", 0x2918, 4) &&
        field("idProjectile", "launchTime", timeType, 0x28f0, 8);
}

inline bool worldDetail(const WallMemory& memory, const EnemyTelemetryLayout& ai, uintptr_t map,
    uintptr_t entity, WorldDetail& d) {
    if (d.kind == WorldKind::Encounter) {
        for (auto offset : {0xd09, 0xb5a, 0xb59, 0xb58}) {
            uint8_t flag = 0;
            if (!memory.get(entity + offset, flag) || flag > 1) return false;
            d.flags = (d.flags << 1) | flag;
        }
        return memory.get(entity + 0xd00, d.state);
    }
    uintptr_t body = 0, owner = 0, check = 0;
    int type = -1;
    if (!memory.get(entity + 0x1d0, body) || !body || !memory.get(body + 0x70, owner) || owner != map ||
        !memory.get(body + 0x14, type)) return false;
    switch (d.kind) {
    case WorldKind::Actor: {
        float maximum = 0;
        uint8_t dead = 0;
        if (type != 4 || !ai.valid || !memory.get(entity + 0x298, d.time) ||
            !memory.get(entity + ai.health + ai.dead, dead) || dead > 1 ||
            !readEnemyTelemetryHealthComponent(memory, entity, ai, 0, d.health, maximum)) return false;
        d.state = dead;
        break;
    }
    case WorldKind::Mover:
        if (type != 7 || !memory.get(entity + 0x2860, d.state) || !memory.get(entity + 0x2870, d.time)) return false;
        break;
    case WorldKind::Pickup:
        if ((type != 2 && type != 8 && type != 13) || !memory.get(entity + 0x1cc8, d.time)) return false;
        break;
    case WorldKind::Projectile:
        if (type != 10 || !memory.get(entity + 0x2918, d.state) || !memory.get(entity + 0x28f0, d.time)) return false;
        break;
    default: return false;
    }
    // A dummy has worldOrigin at the same offset but no body velocity.
    d.flags = uint32_t(type);
    return memory.get(body + 0xb0, d.origin) && (type == 13 || memory.get(body + 0xf8, d.velocity)) &&
        memory.get(entity + 0x1d0, check) && check == body;
}

struct WorldClass {
    bool entity = false;
    WorldKind detail{};
};

inline WorldClass resolveWorldClass(std::string type, const GraphLookup& lookup) {
    WorldClass result;
    for (unsigned depth = 0; !type.empty() && depth < 24; ++depth) {
        if (type == "idBloatedEntity") {
            result.entity = true;
            return result;
        }
        if (type == "idAI2") result.detail = WorldKind::Actor;
        if (type == "idProjectile") result.detail = WorldKind::Projectile;
        if (type == "idMover") result.detail = WorldKind::Mover;
        if (type == "idProp2") result.detail = WorldKind::Pickup;
        if (type == "idEncounterManager") result.detail = WorldKind::Encounter;
        type = lookup(type).parent;
    }
    return {};
}

static std::shared_ptr<const WorldFrame> sampleWorld(const WallMemory& memory, uintptr_t base,
    const GraphLookup& lookup, const LevelIdentity& level, int64_t tick) {
    struct Entry { uint32_t id, generation; uintptr_t entity, previous, next; };
    static_assert(sizeof(Entry) == 32);
    if (!level || !worldLayoutMatches(lookup)) return {};
    const auto ai = resolveEnemyTelemetryLayout(lookup);
    const bool modelFlags = hudField(lookup, "idBloatedEntity", "flags", "idBloatedEntity::entityFlags_t", 0x2a2, 4);
    const auto at = level.map + kProfile11.mapEntitiesOffset;
    uintptr_t list = 0, check = 0;
    uint32_t count = 0, length = 0;
    if (!memory.get(at, list) || !list || !memory.get(at + 8, count) || !count || count > 32768) return {};
    auto result = std::make_shared<WorldFrame>();
    result->tick = tick;
    result->capacity = count;
    result->entities.reserve(count);
    std::vector<Entry> rows(count);
    if (!memory.read(list, rows.data(), rows.size() * sizeof(Entry))) return {};
    std::unordered_map<uintptr_t, WorldClass> classes;
    for (uint32_t i = 0; i < count; ++i) {
        const auto& row = rows[i];
        if (!row.entity) continue;
        uintptr_t vtable = 0;
        uint8_t removed = 0;
        if (!memory.get(row.entity + 0xa4, removed) || removed > 1) return {};
        if (removed) continue;
        if (!memory.get(row.entity, vtable)) return {};
        auto [it, fresh] = classes.try_emplace(vtable);
        if (fresh) it->second = resolveWorldClass(readEntityClass(memory, vtable, base, kProfile11), lookup);
        if (!it->second.entity) return {};
        WorldObject object{i, row.id, row.generation, uint32_t(vtable - base)};
        if (!memory.get(row.entity + 0x628, object.think) || !memory.get(row.entity + 0xac0, object.pool)) return {};
        result->entities.push_back(object);
        const auto kind = it->second.detail;
        // Keep dormant pool entries in the identity list, without treating
        // their stale coordinates as moving projectiles.
        if (kind == WorldKind{} || (kind == WorldKind::Projectile && object.pool == 1 && !object.think)) continue;
        WorldDetail detail{i, kind};
        if (!worldDetail(memory, ai, level.map, row.entity, detail)) return {};
        if (kind == WorldKind::Actor && !detail.state && detail.health > 0 && object.pool != 1) {
            ActorBody body;
            uint8_t flags = 0;
            if (modelFlags && !object.think && object.type == aiEntityTable &&
                memory.get(row.entity + 0x2a2, flags) && (flags & 13) == 9) {
                detail.flags = aiSuspended;
            } else if (readActorBody(memory, base, level.map, row.entity, body) &&
                sameVector(body.origin, detail.origin)) {
                detail.velocity = body.velocity;
                detail.flags = aiMotionFlags;
            }
        }
        result->details.push_back(detail);
    }
    if (!memory.get(at, check) || check != list || !memory.get(at + 8, length) || length != count ||
        !result->valid()) return {};
    std::vector<Entry> after(count);
    if (!memory.read(list, after.data(), after.size() * sizeof(Entry))) return {};
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].id != after[i].id || rows[i].generation != after[i].generation ||
            rows[i].entity != after[i].entity) return {};
    }
    const auto clock = readGameTimerClock(memory, base, kProfile11, level, flame);
    if (!clock.valid || clock.ticks != tick || readLevelIdentity(memory, base, kProfile11) != level) return {};
    return result;
}
}
