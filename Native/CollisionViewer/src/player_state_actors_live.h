#pragma once

#include "player_state_actors.h"
#include "player_state_code.h"
#include "player_state_world_reader.h"

namespace player11 {
inline bool actorLayoutMatches(const GraphLookup& lookup) {
    constexpr auto healthType = "idHealthT < aiHealthComponent_t , AI_HEALTH_MAX , AI_HEALTH_HITPOINTS >";
    const auto layout = resolveEnemyTelemetryLayout(lookup);
    return layout.valid && layout.health == 0x63a0 && layout.components == 16 &&
        layout.componentCount == 2 && layout.componentSize == 88 && layout.type == 0 &&
        layout.maximum == 4 && layout.current == 12 && layout.dead == 0xe8 &&
        hudField(lookup, healthType, "killThreshold", "float", 0xc0, 4) &&
        hudField(lookup, healthType, "isDeadOnClient", "bool", 0xe9, 1) &&
        hudField(lookup, healthType, "isIncapacitated", "bool", 0xeb, 1) &&
        hudField(lookup, healthType, "isUsingExtraLife", "bool", 0xec, 1) &&
        worldLayoutMatches(lookup);
}


inline bool actorMotionLayoutMatches(const GraphLookup& lookup) {
    return actorLayoutMatches(lookup) &&
        hudField(lookup, "idAI2", "aiVolatile", "idAIVolatile*", 0x58a0, 8) &&
        hudField(lookup, "idAI2", "aiSerialize", "idAI2::idAISerialize", 0x58b0, 2776) &&
        hudField(lookup, "idAI2::idAISerialize", "dead", "bool", 0xa52, 1) &&
        hudField(lookup, "idBloatedEntity", "bindInfo", "idBloatedEntity::idBindInfo", 0x470, 320) &&
        hudField(lookup, "idBloatedEntity::idBindInfo", "bindMaster", "idManagedClassPtr < idBloatedEntity >", 0xb8, 32) &&
        hudField(lookup, "idBloatedEntity::idBindInfo", "teamMaster", "idManagedClassPtr < idBloatedEntity >", 0xd8, 32) &&
        hudField(lookup, "idHavokPhysics_Base", "havokPhysics", "idHavokPhysics*", 0x80, 8) &&
        hudField(lookup, "idHavokPhysics_Base", "bodyId", "idHavokBodyId", 0x88, 4) &&
        hudField(lookup, "idHavokPhysics_Base", "motionType", "motionType_t", 0x14c, 4) &&
        hudField(lookup, "idHavokPhysics_Base", "masterState", "masterState_t", 0x150, 108) &&
        hudField(lookup, "masterState_t", "hasMaster", "bool", 0, 1) &&
        hudField(lookup, "masterState_t", "isAttached", "bool", 5, 1) &&
        hudField(lookup, "idHavokPhysics", "game", "idMapInstance*", 0x21018, 8) &&
        hudField(lookup, "idHavokPhysics", "world", "hknpWorld*", 0x21020, 8) &&
        hudField(lookup, "idHavokPhysics", "taskHandle", "void*", 0x21070, 8) &&
        hudField(lookup, "idHavokPhysics", "physicsSimulationRunning", "bool", 0x21088, 1) &&
        hudField(lookup, "idHavokPhysics", "needsSync", "bool", 0x21089, 1) &&
        hudField(lookup, "idHavokPhysics", "physicsCommandQueuesTask", "idPhysicsCommandQueuesTask*", 0x21090, 8) &&
        hudField(lookup, "idHavokPhysics", "physicsCommandQueues", "idPhysicsCommandQueue*", 0x211e8, 8) &&
        hudField(lookup, "idHavokPhysics", "numPhysicsCommandQueues", "int", 0x211f0, 4) &&
        hudField(lookup, "idHavokPhysics", "queueJobHdl", "jobHandle_t", 0x211f8, 8) &&
        hudField(lookup, "idPhysicsCommandQueue", "data", "idList < unsigned char , TAG_GAME , false >", 0x800, 24);
}

constexpr uint32_t getWorker = 0x4da140;

inline int currentJobWorker(uintptr_t base, uintptr_t jobs) {
    using Worker = int (*)(void*);
    __try {
        return reinterpret_cast<Worker>(base + getWorker)(reinterpret_cast<void*>(jobs));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

// Call only after the method, vtable and queue-selector audit. Re-evaluate
// on every load: successive callbacks can run on different workers.
inline int actorQueueIndex(const WallMemory& memory, uintptr_t base) {
    uintptr_t scheduler = 0, owner = 0;
    if (!memory.get(base + 0x3be3d20, scheduler) || !scheduler ||
        !memory.get(scheduler + 0x238, owner) || !owner) return -1;
    if (owner == GetCurrentThreadId()) return 0;
    uintptr_t jobs = 0, table = 0;
    int active = 0;
    if (!memory.get(base + 0x40448e0, jobs) || !jobs || !memory.get(jobs, table) ||
        table != base + jobSystemTable || !memory.get(jobs + 0x324, active)) return -1;
    return workerQueueIndex(currentJobWorker(base, jobs), active);
}

inline bool actorMotionCodeMatches(const WallMemory& memory, uintptr_t base) {
    // SetOrigin and SetLinearVelocity dispatch through different slots. The
    // latter's getter returns controller velocity, not the rigid body scalar.
    struct Method { uint32_t table, offset, target, bytes; uint64_t hash; };
    static constexpr Method methods[] = {
        {jobSystemTable, 0x138, 0x4d5630, 354, 0xf8a2b2178d55a276ull},
        {jobSystemTable, 0x108, getWorker, 40, 0x7249eddd504f3955ull},
        {jobSystemTable, 0xf8, 0x4da170, 7, 0xce3dfa9751fb565bull},
        {aiEntityTable, 0x448, aiRefresh, 53, 0xceb4173809a53f34ull},
        {aiEntityTable, 0x5f0, 0x10232a0, 722, 0x73fcf976d2228b7dull},
        {aiEntityTable, 0xb88, 0x10314a0, 72, 0x09c5b288330de34cull},
        {aiEntityTable, 0xe28, 0xbb7310, 8, 0xd6562e1821335323ull},
        {aiPhysicsTable, 0x40, 0xd43410, 191, 0x66e18f03f50896d7ull},
        {aiPhysicsTable, 0x68, 0xa4d950, 8, 0x1974c6c478b4dc04ull},
        {aiPhysicsTable, 0x90, aiSetVelocity, 373, 0xaee0c64d7a2bc732ull},
        {aiPhysicsTable, 0xa0, 0xd41ee0, 25, 0xdc632cd17014f73eull},
        {aiPhysicsTable, 0x108, 0xa43aa0, 355, 0x8d4c5465ab037496ull},
        {aiPhysicsTable, 0x160, aiSetOrigin, 54, 0x9af5af64a6f60439ull},
        {aiPhysicsTable, 0x6f0, 0xa41960, 12, 0xfb969c0415e08ebaull},
        {aiPhysicsTable, 0x748, 0xa45790, 487, 0x9b55c9f58c9ddc1full},
        {aiPhysicsTable, 0x7a0, 0xa485b0, 830, 0x6237468dc8949d9cull},
    };
    for (const auto& m : methods) {
        uintptr_t implementation = 0;
        if (!memory.get(base + m.table + m.offset, implementation) || implementation != base + m.target ||
            !playerCodeMatches(memory, implementation, m.bytes, m.hash)) return false;
    }
    return playerCodeMatches(memory, base + 0x102af20, 162, 0x8ee71aee4be855d6ull) &&
        playerCodeMatches(memory, base + 0x102ae80, 83, 0xa7367ce737553f69ull) &&
        playerCodeMatches(memory, base + 0xbcc0e0, 162, 0xbeccd1f04217c832ull) &&
        playerCodeMatches(memory, base + 0xbc3f40, 12, 0xbea8010b5158b215ull) &&
        playerCodeMatches(memory, base + aiPlaceBody, 117, 0x26b42a491174fe92ull) &&
        playerCodeMatches(memory, base + 0x21aaab0, 381, 0x9c54b5e60d948a8aull) &&
        playerCodeMatches(memory, base + 0x7ffd70, 242, 0x94f777352a7dcdfeull) &&
        playerCodeMatches(memory, base + 0x4d52d0, 201, 0x697df083a04266a7ull) &&
        playerCodeMatches(memory, base + 0xa3a300, 224, 0x25e3423d2e5f69f9ull) &&
        playerCodeMatches(memory, base + 0xa363d0, 133, 0x332f5cac30f5abf5ull) &&
        playerCodeMatches(memory, base + 0xa37f80, 139, 0x4aaed473d2b3df33ull) &&
        playerCodeMatches(memory, base + 0xa3fa60, 230, 0x73c4de520bd81cffull) &&
        playerCodeMatches(memory, base + 0xa3afd0, 71, 0xaa8c2d7de5c87caaull) &&
        playerCodeMatches(memory, base + 0x327c90, 77, 0x8f1eff8ef4f03693ull) &&
        playerCodeMatches(memory, base + 0xa4b120, 576, 0x2fff34fa1a2b7f8cull) &&
        playerCodeMatches(memory, base + 0xa70780, 64, 0xc16bbd6357c64f7aull);
}

inline bool submitActorMove(uintptr_t base, const ActorBody& body, const ActorMove& move) {
    using SetVector = void (*)(void*, const Vec3*, int);
    using PlaceBody = void (*)(void*, const Vec3*);
    using Refresh = void (*)(void*);
    __try {
        auto physics = reinterpret_cast<void*>(body.physics);
        if (!sameVector(move.originBefore, move.origin)) {
            // Mirror the two positional stages of the AI teleport. SetOrigin
            // alone queues a request. The next AI step reads its starting
            // point from the body and can enqueue a competing movement.
            reinterpret_cast<SetVector>(base + aiSetOrigin)(physics, &move.origin, -1);
            reinterpret_cast<PlaceBody>(base + aiPlaceBody)(physics, &move.origin);
        }
        if (!sameVector(move.velocityBefore, move.velocity))
            reinterpret_cast<SetVector>(base + aiSetVelocity)(physics, &move.velocity, 0);
        reinterpret_cast<Refresh>(base + aiRefresh)(reinterpret_cast<void*>(body.entity));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct ActorHealthBindings {
    const WallMemory& memory;
    const LevelIdentity& level;
    uintptr_t base;

    uintptr_t address(const ActorChange& item, float expected, uintptr_t* owner = nullptr) const {
        const auto& id = item.identity;
        const auto listAt = level.map + kProfile11.mapEntitiesOffset;
        uintptr_t list = 0, entity = 0, vt = 0, component = 0;
        uint32_t count = 0;
        if (!level || !memory.get(listAt, list) || !list || !memory.get(listAt + 8, count) ||
            count > 32768 || id.index >= count) return 0;
        const auto at = list + id.index * 32;
        auto same = [&](uintptr_t p, auto wanted) {
            decltype(wanted) actual{};
            return memory.get(p, actual) && actual == wanted;
        };
        auto bound = [&] {
            return same(listAt, list) && same(listAt + 8, count) && same(at, id.id) &&
                same(at + 4, id.generation) && same(at + 8, entity) && same(entity, vt) &&
                same(entity + 0xa4, uint8_t{}) && same(entity + 0x298, item.spawned) &&
                same(entity + 0xac0, id.pool);
        };
        if ((id.pool != 0 && id.pool != 2) || !memory.get(at + 8, entity) || !entity ||
            !memory.get(entity, vt) || vt - base != id.type || !bound() ||
            readEntityClass(memory, vt, base, kProfile11) != "idAI2") return 0;
        const auto healthAt = entity + 0x63a0;
        float threshold = 0;
        if (!same(healthAt + 0xe8, uint8_t{}) || !same(healthAt + 0xe9, uint8_t{}) ||
            !same(healthAt + 0xeb, uint8_t{}) || !same(healthAt + 0xec, uint8_t{}) ||
            !memory.get(healthAt + 0xc0, threshold) || !(item.before > threshold && item.after > threshold)) return 0;
        for (auto offset : {16, 104}) {
            int type = -1;
            if (!memory.get(healthAt + offset, type)) return 0;
            if (type != 0) continue;
            if (component) return 0;
            component = healthAt + offset;
        }
        float maximum = 0;
        if (!component || !memory.get(component + 4, maximum) || !(maximum > 0 && maximum <= 1e9f) ||
            !(item.before > 0 && item.after > 0 && item.before <= maximum && item.after <= maximum) ||
            !same(component + 12, expected) || !bound()) return 0;
        if (owner) *owner = entity;
        return component + 12;
    }
};
}
