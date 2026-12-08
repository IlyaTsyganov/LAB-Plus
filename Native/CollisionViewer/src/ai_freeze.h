#pragma once

#include "ai_freeze_session.h"
#include "entity_metadata.h"
#include "reflection_schema.h"
#include "game_camera.h"
#include "game_timers.h"
#include "game_ui.h"
#include <array>
#include <atomic>
#include <memory>
#include <unordered_map>
#include <chrono>
#include <sstream>

static constexpr uintptr_t aiFreezeBlackboardAtomRva = 0x616c620;
struct AiFreezeCodeGuard { uintptr_t rva; size_t length; uint64_t hash; };
// Retail 1.1 SHA256 0fa3177e7f74a5fe7571e1f2954db649dc99a1c8c6f6050a2a39ef799d37ea7f.
// Audited native script-freeze/resume pair, animation pause pair, Havok
// mode switch, constructor/scale consumers and foreign freeze observation.
// ai_forceFreeze requires authored states absent from the live retail actors.
static constexpr AiFreezeCodeGuard aiFreezeCodeGuards[]{
    {0xbc2df0, 153, 0x2bcb3cfa0d81de2dull},
    {0xbccd80, 157, 0x42c50d37523213e8ull},
    {0xfc0880, 72, 0xf80fb3b8ae4481dull},
    {0xfc3400, 72, 0x4dee235495ce8f7aull},
    {0x9b44a0, 123, 0x703c70dd87d8407bull},
    {0x9b5a70, 462, 0x71618414a53ae64bull},
    {0xa43aa0, 355, 0x8d4c5465ab037496ull},
    {0xa49040, 10, 0xacc99280fc805b4full},
    {0xa44ad0, 370, 0x47ab95c0370e948bull},
    {0x21a1990, 688, 0xe16bb29a820886bcull},
    {0xc2c9a8, 70, 0x132ef5f9b3df5ed1ull},
    {0xbeeedb, 40, 0xb1d777c75876bc1bull},
    {0xbc51c0, 99, 0x18173b8686af21bdull},
    {0xbc1b90, 512, 0x68318f791021aabfull},
    {0x129ef2d, 15, 0xd5d5e14061d3b456ull},
    {0x1b02b20, 5, 0x852e09d6baddd094ull},
    {0x103a450, 99, 0xdb527550c40090ccull},
    {0x103a9c0, 95, 0x63a8118facce2a9cull},
    {0xbcac00, 109, 0xc36a888349b8c453ull},
    {0xbcbe20, 247, 0x41d76f6850cf587aull},
};
static bool aiFreezeProfile(const GameProfile& profile) {
    return profile.timestamp == kProfile11.timestamp && profile.imageSize == kProfile11.imageSize &&
        profile.gameSystemRva == kProfile11.gameSystemRva;
}
static bool aiFreezeCodeMatches(const WallMemory& memory, uintptr_t base, const GameProfile& profile, std::string* failure = nullptr) {
    if (failure) failure->clear();
    if (!aiFreezeProfile(profile)) {
        if (failure) *failure = std::string("Unsupported game version: ") + profile.name + "; AI freeze is audited only for retail 1.1.";
        return false;
    }
    auto unavailable = [&](const char* reason, uintptr_t rva) {
        if (failure) {
            std::ostringstream text;
            text << reason << " at RVA 0x" << std::hex << rva << "; no engine calls performed.";
            *failure = text.str();
        }
        return false;
    };
    for (const auto& codeGuard : aiFreezeCodeGuards) {
        std::array<unsigned char, 768> bytes{};
        if (codeGuard.length > bytes.size() || !memory.read(base + codeGuard.rva, bytes.data(), codeGuard.length))
            return unavailable("Freeze code unreadable", codeGuard.rva);
        uint64_t hash = 1469598103934665603ull;
        for (size_t i = 0; i < codeGuard.length; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
        if (hash != codeGuard.hash) return unavailable("Freeze code differs from audited retail 1.1", codeGuard.rva);
    }
    return true;
}
static bool aiFreezeMetadataMatches(const GraphLookup& lookup, std::string* failure = nullptr) {
    if (failure) failure->clear();
    auto field = [&](const char* type, const char* name, const char* expected, uint32_t offset, uint32_t size, const char* ops = "") {
        const auto& schema = lookup(type);
        const auto* value = enemyTelemetryField(schema, name);
        bool valid = schema.complete && value && value->type == expected && value->ops == ops &&
            value->offset == offset && value->size == size && uint64_t(offset) + size <= schema.size;
        if (!valid && failure && failure->empty())
            *failure = std::string(schema.complete ? "Unexpected reflected field: " : "Reflected type unavailable: ") + type + "." + name;
        return valid;
    };
    if (!field("idAI2", "aiVolatile", "idAIVolatile", 0x58a0, 8, "*") ||
        !field("idAI2", "aiHealth", "idAIHealth", 0x63a0, 280) ||
        !field("idAnimatedEntity", "targetingDecl", "idDeclTargeting", 0xbd0, 8, "*") ||
        !field("idDeclTargeting", "targetType", "aim_targetType_t", 0xc4, 4) ||
        !field("idAIFiniteStateMachine", "curState", "idAIState", 0x128, 8, "*") ||
        !field("idPlayer", "flameBelchNextUseTime", "idTypesafeTime < long long , gameTimeUnique_t , 999960 >", 0x6628, 8) ||
        !field("idAnimatedEntity", "animStack", "idAnimStack", 0xc20, 3136) ||
        !field("idAnimStack", "pauseTime", "idTypesafeTime < long long , gameTimeUnique_t , 999960 >", 0x690, 8) ||
        !field("idHealthT < aiHealthComponent_t , AI_HEALTH_MAX , AI_HEALTH_HITPOINTS >", "isDead", "bool", 0xe8, 1)) return false;
    const char* names[]{"icyFrozenState_min", "icyFrozenState_max", "microwaveFrozenState_min", "microwaveFrozenState_max",
        "sacrificeFrozenState_min", "sacrificeFrozenState_max", "bfgArcFrozenState_min", "bfgArcFrozenState_max"};
    for (unsigned i = 0; i < 8; ++i)
        if (!field("AlertCycle_CheckFreezeState", names[i], "aiFreezeState_t", 0xf8 + i * 4, 4)) return false;
    return true;
}
static bool aiFreezeIdentityRetired(const WallMemory& memory, uintptr_t base, const GameProfile& profile, const EntityReference& target) {
    struct Entry { uint32_t id, generation; uintptr_t address, previous, next; } first{}, second{};
    uintptr_t system = 0, map = 0, list = 0;
    uint32_t count = 0;
    if (!memory.get(base + profile.gameSystemRva, system) || !memory.get(system + 0x50, map) || map != target.map ||
        !memory.get(map + profile.mapEntitiesOffset, list) || !memory.get(map + profile.mapEntitiesOffset + 8, count) || count > 32768) return false;
    bool outside = target.slot < list || (target.slot - list) % sizeof(Entry) || (target.slot - list) / sizeof(Entry) >= count;
    if (outside) return false; // A relocated list is unavailable until a scan refreshes the same actor identity.
    bool retired = false;
    if (!outside) {
        if (!memory.get(target.slot, first) || !memory.get(target.slot, second) ||
            first.id != second.id || first.generation != second.generation || first.address != second.address) return false;
        retired = first.id != target.id || first.generation != target.generation || first.address != target.address;
        if (!retired) {
            unsigned char removed = 0, afterRemoved = 0;
            retired = memory.get(target.address + 0xa4, removed) && removed &&
                memory.get(target.address + 0xa4, afterRemoved) && afterRemoved == removed;
        }
    }
    uintptr_t afterMap = 0, afterList = 0;
    uint32_t afterCount = 0;
    return retired && memory.get(system + 0x50, afterMap) && afterMap == map &&
        memory.get(map + profile.mapEntitiesOffset, afterList) && afterList == list &&
        memory.get(map + profile.mapEntitiesOffset + 8, afterCount) && afterCount == count;
}
static std::optional<int> readAiFrozenFlag(const WallMemory& memory, uintptr_t base, uintptr_t blackboard) {
    uintptr_t expected = 0;
    if (!blackboard || !memory.get(base + aiFreezeBlackboardAtomRva, expected) ||
        readEntityText(memory, expected, 32) != "frozen") return {};
    for (unsigned index = 0; index < 256; ++index) {
        uintptr_t key = 0;
        if (!memory.get(blackboard + 0x400 + index * 8, key)) return {};
        if (key != expected) continue;
        uintptr_t next = 0;
        if (index + 1 < 256 && (!memory.get(blackboard + 0x400 + (index + 1) * 8, next) || next == expected))
            return {}; // Native BC1B90(...,1,1) rejects a wider/malformed cell.
        int value = -1;
        uintptr_t after = 0;
        if (!memory.get(blackboard + index * 4, value) || (value != 0 && value != 1) ||
            !memory.get(blackboard + 0x400 + index * 8, after) || after != expected) return {};
        return value;
    }
    return 0; // BC51C0 explicitly treats a missing key as false.
}
static std::optional<AiFreezeObservation> readAiFreezeObservation(const WallMemory& memory, uintptr_t base,
    const GameProfile& profile, const EntityReference& target) {
    if (!aiFreezeProfile(profile)) return {};
    if (!enemyTelemetryIdentity(memory, base, profile, target)) {
        if (aiFreezeIdentityRetired(memory, base, profile, target)) return AiFreezeObservation{};
        return {}; // Unavailable is distinct from proven retirement.
    }
    uintptr_t vtable = 0, volatileAddress = 0, controller = 0, controllerVtable = 0, getter = 0, fsm = 0, fsmVtable = 0;
    unsigned char dead = 1;
    if (!memory.get(target.address, vtable) || vtable != base + 0x26e3348 || readEntityClass(memory, vtable, base, profile) != "idAI2" ||
        !memory.get(target.address + 0x63a0 + 0xe8, dead)) return {};
    if (dead) {
        unsigned char afterDead = 0;
        if (memory.get(target.address + 0x63a0 + 0xe8, afterDead) && afterDead &&
            enemyTelemetryIdentity(memory, base, profile, target)) return AiFreezeObservation{};
        return {};
    }
    if (!memory.get(target.address + 0x58a0, volatileAddress) ||
        !memory.get(volatileAddress + 0x84b0, controller) || !memory.get(controller, controllerVtable) ||
        controllerVtable != base + 0x271ade8 || !memory.get(controllerVtable + 0x20, getter) || getter != base + 0x1b02b20 ||
        !memory.get(controller + 0x58, fsm) || !memory.get(fsm, fsmVtable) || fsmVtable != base + 0x2717c08) return {};
    std::array<unsigned char, 64> scriptBefore{}, scriptAfter{};
    if (!memory.read(volatileAddress + 0x12750, scriptBefore.data(), scriptBefore.size())) return {};
    AiFreezeObservation result;
    result.volatileAddress = volatileAddress;
    result.controller = controller;
    result.controllerVtable = controllerVtable;
    result.fsmAddress = fsm;
    result.alive = dead == 0;
    if (!memory.get(volatileAddress + 0xcc10, result.blackboard) || !result.blackboard) return {};
    auto forced = readAiFrozenFlag(memory, base, result.blackboard);
    unsigned char scriptFrozen = 0;
    if (!forced || !memory.get(volatileAddress + 0x12750, scriptFrozen)) return {};
    result.forced = *forced == 1;
    if (scriptFrozen > 1) return {};
    result.frozen = scriptFrozen != 0;
    int states[4]{};
    if (!memory.read(volatileAddress + 0x12754, states, sizeof(states))) return {};
    for (int state : states) if (state < 0 || state > 3) return {};
    result.icy = states[0]; result.microwave = states[1]; result.sacrifice = states[2]; result.bfg = states[3];
    uintptr_t currentState = 0, currentVtable = 0;
    if (!memory.get(fsm + 0x128, currentState) || !currentState || !memory.get(currentState, currentVtable)) return {};
    auto stateClass = readEntityClass(memory, currentVtable, base, profile);
    if (stateClass.empty()) return {};
    result.genericFrozen = currentVtable == base + 0x2c243c8 && stateClass == "idAlertCycle_ExecuteFreezeAction";
    if (!memory.get(target.address + 0x12b0, result.animationPauseTime) ||
        !memory.get(volatileAddress + 0x12768, result.duration) ||
        !memory.get(volatileAddress + 0x12770, result.boundFrozen) ||
        !memory.get(volatileAddress + 0x12778, result.boundOverride) ||
        !memory.get(volatileAddress + 0x12788, result.damageScale) ||
        !memory.get(volatileAddress + 0x1278c, result.freezeFx)) return {};
    // These are the exact native A43AA0/A44AD0 -> 21A1990 consumers.
    // Validate the native physics identity; do not infer freeze from unnamed
    // Havok property modes. Native activation helpers can be no-ops on AI bodies.
    uintptr_t havok = 0, bodies = 0, nativeFunction = 0;
    uint32_t bodyCount = 0, bodyId = 0, motionId = 0;
    unsigned char bodyFlags = 0;
    if (!memory.get(volatileAddress + 0x18, result.physicsVtable) || result.physicsVtable != base + 0x26fb210 ||
        !memory.get(result.physicsVtable + 0x108, nativeFunction) || nativeFunction != base + 0xa43aa0 ||
        !memory.get(result.physicsVtable + 0x110, nativeFunction) || nativeFunction != base + 0xa49040 ||
        !memory.get(result.physicsVtable + 0x5e8, nativeFunction) || nativeFunction != base + 0xa44ad0 ||
        !memory.get(vtable + 0x490, nativeFunction) || nativeFunction != base + 0x103a450 ||
        !memory.get(vtable + 0x4a0, nativeFunction) || nativeFunction != base + 0x103a9c0 ||
        !memory.get(volatileAddress + 0x18 + 0x80, havok) || !havok ||
        !memory.get(havok + 0x21020, result.physicsWorld) || !result.physicsWorld ||
        !memory.get(volatileAddress + 0x18 + 0x88, result.physicsBodyId) ||
        !memory.get(result.physicsWorld + 0x30, bodyCount) || bodyCount > 1048576 ||
        (result.physicsBodyId & 0xffffff) >= bodyCount ||
        !memory.get(result.physicsWorld + 0x28, bodies) || !bodies) return {};
    const auto body = bodies + uintptr_t(result.physicsBodyId & 0xffffff) * 0xb0;
    if (!memory.get(body + 0x70, bodyId) || bodyId != result.physicsBodyId ||
        !memory.get(body + 0x44, bodyFlags) || !(bodyFlags & 3) ||
        !memory.get(body + 0x78, motionId) || motionId == 0xffffffff) return {};
    uintptr_t after = 0;
    if (!memory.get(target.address + 0x58a0, after) || after != volatileAddress ||
        !enemyTelemetryIdentity(memory, base, profile, target)) return {};
    if (!memory.get(volatileAddress + 0x84b0, after) || after != controller ||
        !memory.get(controller + 0x58, after) || after != fsm ||
        !memory.get(fsm + 0x128, after) || after != currentState ||
        !memory.get(volatileAddress + 0xcc10, after) || after != result.blackboard) return {};
    unsigned char afterScript = 0;
    int64_t afterAnimation = 0;
    int64_t afterDuration = 0;
    uint32_t afterBody = 0;
    if (!memory.get(volatileAddress + 0x12750, afterScript) || afterScript != scriptFrozen ||
        !memory.get(volatileAddress + 0x12768, afterDuration) || afterDuration != result.duration ||
        !memory.get(volatileAddress + 0x18 + 0x88, afterBody) || afterBody != result.physicsBodyId ||
        !memory.get(havok + 0x21020, after) || after != result.physicsWorld ||
        !memory.get(body + 0x70, afterBody) || afterBody != result.physicsBodyId) return {};
    if (!memory.read(volatileAddress + 0x12750, scriptAfter.data(), scriptAfter.size()) || scriptBefore != scriptAfter ||
        !memory.get(target.address + 0x12b0, afterAnimation) || afterAnimation != result.animationPauseTime ||
        !memory.get(target.address, after) || after != vtable ||
        readAiFrozenFlag(memory, base, result.blackboard) != forced) return {};
    return result;
}

class AiFreezeBridge {
    GlobalAiFreezeSession session;
    std::atomic<int> queuedRequest{-1};
    std::shared_ptr<const std::string> queryStatus = std::make_shared<const std::string>("Global AI freeze OFF; no request.");
    bool metadataValid = false;
    std::string published;
    ULONGLONG pollAt = 0;
    bool clockAdvancing = false;
    AiFreezeGameClockGate clockGate;
    uintptr_t scanList = 0;
    size_t scanCursor = 0;

    AiFreezeOperations operations(uintptr_t base, const GameProfile& profile, const LevelIdentity& level) {
        return {
            [base, &profile, level](const EntityReference& target) -> std::optional<AiFreezeObservation> {
                if (readLevelIdentity(WallMemory{}, base, profile) != level) return {};
                return readAiFreezeObservation(WallMemory{}, base, profile, target);
            },
            [this, base, &profile, level](const EntityReference& target) {
                const WallMemory memory;
                if (!clockAdvancing || !gameplayVisible(memory, base, profile) || readLevelIdentity(memory, base, profile) != level ||
                    !aiFreezeCodeMatches(memory, base, profile)) return false;
                auto observed = readAiFreezeObservation(memory, base, profile, target);
                if (!observed || !observed->alive || !observed->ready() ||
                    readLevelIdentity(memory, base, profile) != level || !gameplayVisible(memory, base, profile)) return false;
                // Native callers use FX_AI_FREEZE (221). Zero duration is endless;
                // scale 1 preserves ordinary damage, unlike an invulnerability flag.
                using Freeze = void (*)(void*, int64_t, float, int);
                reinterpret_cast<Freeze>(base + 0xbc2df0)(reinterpret_cast<void*>(target.address), 0, 1.0f, 221);
                return true; // Delivery only; script flag and animation pause must be observed.
            },
            [this, base, &profile, level](const EntityReference& target, const AiFreezeObservation& previous) {
                const WallMemory memory;
                if (!clockAdvancing || !gameplayVisible(memory, base, profile) || readLevelIdentity(memory, base, profile) != level ||
                    !aiFreezeCodeMatches(memory, base, profile)) return false;
                auto observed = readAiFreezeObservation(memory, base, profile, target);
                if (!observed || !observed->alive || !observed->sameIdentity(previous) || !observed->frozen ||
                    observed->otherFreeze() || !observed->ownParameters() ||
                    readLevelIdentity(memory, base, profile) != level || !gameplayVisible(memory, base, profile)) return false;
                using Thaw = void (*)(void*, int);
                reinterpret_cast<Thaw>(base + 0xbccd80)(reinterpret_cast<void*>(target.address), 222); // FX_AI_UNFREEZE
                return true;
            },
            [this, base, &profile] { return clockAdvancing && gameplayVisible(WallMemory{}, base, profile); }

        };
    }
    void scan(uintptr_t base, const GameProfile& profile, const LevelIdentity& level, const AiFreezeOperations& backend) {
        const WallMemory memory;
        uintptr_t list = 0;
        uint32_t count = 0;
        if (!memory.get(level.map + profile.mapEntitiesOffset, list) ||
            !memory.get(level.map + profile.mapEntitiesOffset + 8, count) || count > 32768 || !list) return;
        if (scanList != list) { scanList = list; scanCursor = 0; }
        if (!count) return;
        if (scanCursor >= count) scanCursor = 0;
        struct Entry { uint32_t id, generation; uintptr_t address, previous, next; };
        const auto began = std::chrono::steady_clock::now();
        unsigned attempted = 0;
        for (unsigned scanned = 0; scanned < 256 && scanCursor < count; ++scanned, ++scanCursor) {
            if (std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count() >= 2000) break;
            Entry entry{};
            uintptr_t slot = list + scanCursor * sizeof(Entry), vtable = 0, targeting = 0;
            uint32_t targetType = 0;
            if (!memory.get(slot, entry) || !entry.address || !memory.get(entry.address, vtable) ||
                readEntityClass(memory, vtable, base, profile) != "idAI2") continue;
            bool eligible = memory.get(entry.address + 0xbd0, targeting) && targeting &&
                memory.get(targeting + 0xc4, targetType) && (targetType & 1) && !(targetType & 2);
            EntityReference target{entry.address, level.map, slot, entry.id, entry.generation, "idAI2"};
            auto admission = session.consider(target, GetTickCount64(), backend, eligible);
            if (admission == AiFreezeAdmission::Requested || admission == AiFreezeAdmission::Deferred) ++attempted;
            if (attempted >= 4 || admission == AiFreezeAdmission::Limited) { ++scanCursor; break; }
        }
    }
    void publish(const MeathookHudApi& api, std::string status) {
        std::atomic_store(&queryStatus, std::make_shared<const std::string>(status));
        if (status == published) return;
        published = std::move(status);
        api.consolePrint("labplus_ai_freeze: %s\n", published.c_str());
        note(("labplus_ai_freeze: " + published).c_str());
    }
    bool validateMetadata(const MeathookHudApi& api, std::string* failure = nullptr) {
        if (!api.findClass) {
            if (failure) *failure = "Meathook reflection callback unavailable.";
            return false;
        }
        std::unordered_map<std::string, GraphType> schemas;
        GraphLookup lookup = [&](const std::string& type) -> const GraphType& {
            auto found = schemas.find(type);
            if (found == schemas.end()) found = schemas.emplace(type,
                readGraphType(WallMemory{}, reinterpret_cast<uintptr_t>(api.findClass(type.c_str())), type)).first;
            return found->second;
        };
        return aiFreezeMetadataMatches(lookup, failure);
    }
public:
    // Console callbacks only queue the latest requested switch or read an
    // immutable reply. Session, reflection and engine mutation belong to frame().
    void command(const MeathookHudApi& api, const std::vector<std::string>& args) {
        if (args.size() == 1) {
            auto status = std::atomic_load(&queryStatus);
            api.consolePrint("labplus_ai_freeze: %s\n", status->c_str());
        } else {
            queuedRequest.store(args[1] == "1" ? 1 : 0);
            api.consolePrint("%s", "labplus_ai_freeze: latest global switch queued for the game callback; query for observed result.\n");
        }
    }
    void frame(const MeathookHudApi& api, const GameProfile& profile, bool available) {
        const int request = queuedRequest.exchange(-1);
        if (request < 0 && !session.active() && !session.tracking()) return;
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (request == 0) session.request(false, {}); // Disabling admission needs no game-memory access.
        std::string failure;
        if (!aiFreezeCodeMatches(WallMemory{}, base, profile, &failure)) {
            publish(api, failure);
            return;
        }
        if (request >= 0 && validateMetadata(api, &failure)) metadataValid = true;
        if (!metadataValid) { publish(api, failure + "; no engine calls performed."); return; }
        auto level = readLevelIdentity(WallMemory{}, base, profile);
        const auto gameClock = level ? readGameTimerClock(WallMemory{}, base, profile, level, 0x6628) : GameTimerClock{};
        clockAdvancing = clockGate.observe(level, gameClock.valid ? std::optional<int64_t>(gameClock.ticks) : std::nullopt) &&
            gameplayVisible(WallMemory{}, base, profile);
        auto backend = operations(base, profile, level);
        // Reconcile world identity on every callback before admitting actors;
        // owned observation work alone is throttled to the publication cadence.
        session.poll(level, GetTickCount64(), available, backend, 0);
        if (request >= 0) session.request(request == 1 && available, level);
        bool publishNow = GetTickCount64() >= pollAt || request >= 0;
        if (publishNow) {
            pollAt = GetTickCount64() + 50;
            session.poll(level, GetTickCount64(), available, backend);
        }
        if (session.active() || session.tracking()) scan(base, profile, level, backend);
        if (publishNow) publish(api, session.status() + (clockAdvancing ? " Gameplay clock advancing." : " Waiting for advancing gameplay clock; engine writes deferred."));
    }
};
static AiFreezeBridge& aiFreezeBridge() { static auto* bridge = new AiFreezeBridge; return *bridge; }
static void runAiFreezeCommand(const MeathookHudApi& api, const std::vector<std::string>& args) { aiFreezeBridge().command(api, args); }
static void pollAiFreeze(const MeathookHudApi& api, const GameProfile& profile, bool available) { aiFreezeBridge().frame(api, profile, available); }
