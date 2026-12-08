#pragma once

#include "ai_freeze_session.h"
#include "entity_metadata.h"
#include "reflection_schema.h"
#include "game_camera.h"
#include <array>
#include <atomic>
#include <memory>
#include <unordered_map>
#include <chrono>

static constexpr uintptr_t aiFreezeGameRva = 0x6128718;
static constexpr uintptr_t aiFreezeBlackboardAtomRva = 0x616c620;
struct AiFreezeCodeGuard { uintptr_t rva; size_t length; uint64_t hash; };
// Retail 1.1 SHA256 0fa3177e7f74a5fe7571e1f2954db649dc99a1c8c6f6050a2a39ef799d37ea7f.
// Audited ai_forceFreeze callback, freeze/thaw paths, clock parms, controller
// getter, and reflected CheckFreezeState consumer. No guessed cross-patch port.
static constexpr AiFreezeCodeGuard aiFreezeCodeGuards[]{
    {0x12939f0, 211, 0x2fce9b6d9e74790ull},
    {0xc74140, 556, 0x79aa65c5006068e0ull},
    {0xebb930, 240, 0x208203c291de3356ull},
    {0xb728c0, 128, 0xa6413e14427ba266ull},
    {0xbc38d0, 15, 0xc71c7ebcb0a7fe89ull},
    {0xe9a7a0, 125, 0x7a48c099d3486605ull},
    {0x1b02b20, 5, 0x852e09d6baddd094ull},
    {0xbc51c0, 99, 0x18173b8686af21bdull},
    {0xbbaee0, 115, 0x74cf80d26829b57dull},
    {0xbc1b90, 512, 0x68318f791021aabfull},
    {0x129ef2d, 15, 0xd5d5e14061d3b456ull},
    {0xbc1d90, 395, 0xf37b8af9c4cace64ull},
};
static bool aiFreezeProfile(const GameProfile& profile) {
    return profile.timestamp == kProfile11.timestamp && profile.imageSize == kProfile11.imageSize &&
        profile.gameSystemRva == kProfile11.gameSystemRva;
}
static bool aiFreezeCodeMatches(const WallMemory& memory, uintptr_t base, const GameProfile& profile) {
    if (!aiFreezeProfile(profile)) return false;
    for (const auto& codeGuard : aiFreezeCodeGuards) {
        std::array<unsigned char, 556> bytes{};
        if (codeGuard.length > bytes.size() || !memory.read(base + codeGuard.rva, bytes.data(), codeGuard.length)) return false;
        uint64_t hash = 1469598103934665603ull;
        for (size_t i = 0; i < codeGuard.length; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
        if (hash != codeGuard.hash) return false;
    }
    return true;
}
static bool aiFreezeMetadataMatches(const GraphLookup& lookup) {
    auto field = [&](const char* type, const char* name, const char* expected, uint32_t offset, uint32_t size, const char* ops = "") {
        const auto& schema = lookup(type);
        const auto* value = enemyTelemetryField(schema, name);
        return schema.complete && value && value->type == expected && value->ops == ops &&
            value->offset == offset && value->size == size && uint64_t(offset) + size <= schema.size;
    };
    if (!field("idAI2", "aiVolatile", "idAIVolatile", 0x58a0, 8, "*") ||
        !field("idAI2", "aiHealth", "idAIHealth", 0x63a0, 280) ||
        !field("idAnimatedEntity", "targetingDecl", "idDeclTargeting", 0xbd0, 8, "*") ||
        !field("idDeclTargeting", "targetType", "aim_targetType_t", 0xc4, 4) ||
        !field("idAIFiniteStateMachine", "curState", "idAIState", 0x128, 8, "*") ||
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
    if (!memory.get(target.address, vtable) || readEntityClass(memory, vtable, base, profile) != "idAI2" ||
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
    result.scriptFrozen = scriptFrozen != 0;
    int states[4]{};
    if (!memory.read(volatileAddress + 0x12754, states, sizeof(states))) return {};
    for (int state : states) if (state < 0 || state > 3) return {};
    result.icy = states[0]; result.microwave = states[1]; result.sacrifice = states[2]; result.bfg = states[3];
    uintptr_t currentState = 0, currentVtable = 0;
    if (!memory.get(fsm + 0x128, currentState) || !currentState || !memory.get(currentState, currentVtable)) return {};
    auto stateClass = readEntityClass(memory, currentVtable, base, profile);
    if (stateClass.empty()) return {};
    result.frozen = currentVtable == base + 0x2c243c8 && stateClass == "idAlertCycle_ExecuteFreezeAction";
    uintptr_t after = 0;
    if (!memory.get(target.address + 0x58a0, after) || after != volatileAddress ||
        !enemyTelemetryIdentity(memory, base, profile, target)) return {};
    if (!memory.get(volatileAddress + 0x84b0, after) || after != controller ||
        !memory.get(controller + 0x58, after) || after != fsm ||
        !memory.get(fsm + 0x128, after) || after != currentState ||
        !memory.get(volatileAddress + 0xcc10, after) || after != result.blackboard) return {};
    return result;
}

class AiFreezeBridge {
    GlobalAiFreezeSession session;
    std::atomic<int> queuedRequest{-1};
    std::shared_ptr<const std::string> queryStatus = std::make_shared<const std::string>("Global AI freeze OFF; no request.");
    bool metadataValid = false;
    std::string published;
    ULONGLONG pollAt = 0;
    uintptr_t scanList = 0;
    size_t scanCursor = 0;

    AiFreezeOperations operations(uintptr_t base, const GameProfile& profile, const LevelIdentity& level) {
        return {
            [base, &profile, level](const EntityReference& target) -> std::optional<AiFreezeObservation> {
                if (readLevelIdentity(WallMemory{}, base, profile) != level) return {};
                return readAiFreezeObservation(WallMemory{}, base, profile, target);
            },
            [base, &profile, level](const EntityReference& target) {
                auto observed = readAiFreezeObservation(WallMemory{}, base, profile, target);
                if (readLevelIdentity(WallMemory{}, base, profile) != level ||
                    !aiFreezeCodeMatches(WallMemory{}, base, profile) || !observed || !observed->alive || !observed->clear()) return false;
                using Freeze = bool (*)(void*, bool);
                return reinterpret_cast<Freeze>(base + 0xc74140)(reinterpret_cast<void*>(target.address), true);
            },
            [base, &profile, level](const EntityReference& target, const AiFreezeObservation& previous) {
                const WallMemory memory;
                auto observed = readAiFreezeObservation(memory, base, profile, target);
                if (readLevelIdentity(memory, base, profile) != level ||
                    !aiFreezeCodeMatches(memory, base, profile) || !observed || observed->controller != previous.controller ||
                    observed->volatileAddress != previous.volatileAddress || observed->fsmAddress != previous.fsmAddress || observed->blackboard != previous.blackboard || !observed->alive || observed->otherFreeze()) return false;
                using SetFrozen = void (*)(void*, const void*, int);
                reinterpret_cast<SetFrozen>(base + 0xbbaee0)(reinterpret_cast<void*>(observed->blackboard),
                    reinterpret_cast<void*>(base + aiFreezeBlackboardAtomRva), 0);
                auto restored = readAiFrozenFlag(memory, base, observed->blackboard);
                if (!restored || *restored != 0) return false;
                if (!observed->frozen) return true; // Cancel our flag only; never reset an unrelated current state.
                uintptr_t game = 0, fsm = 0;
                // ai_forceFreeze uses idGameLocal (6128718), distinct from the
                // idGameSystemLocal global used by map identity discovery.
                if (!memory.get(base + aiFreezeGameRva, game) || !game ||
                    !memory.get(observed->controller + 0x58, fsm) || fsm != observed->fsmAddress) return false;
                // Exact ai_forceFreeze 0 path: initialize native clock parms,
                // obtain this actor's alert-cycle FSM, then reset that FSM.
                alignas(8) std::array<unsigned char, 32> parameters{};
                using Clock = void (*)(void*, void*);
                using Thaw = void (*)(void*, int, void*);
                reinterpret_cast<Clock>(base + 0xb728c0)(reinterpret_cast<void*>(game), parameters.data());
                auto final = readAiFreezeObservation(memory, base, profile, target);
                if (readLevelIdentity(memory, base, profile) != level || !final || final->fsmAddress != fsm || final->controller != observed->controller ||
                    !final->alive || final->blackboard != observed->blackboard || final->forced || final->otherFreeze() || !final->frozen) return false;
                reinterpret_cast<Thaw>(base + 0xebb930)(reinterpret_cast<void*>(fsm), 0, parameters.data());
                return true; // Request delivery only; success requires observed state 0.
            }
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
            if (admission == AiFreezeAdmission::Requested || admission == AiFreezeAdmission::Rejected) ++attempted;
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
    bool validateMetadata(const MeathookHudApi& api) {
        if (!api.findClass) return false;
        std::unordered_map<std::string, GraphType> schemas;
        GraphLookup lookup = [&](const std::string& type) -> const GraphType& {
            auto found = schemas.find(type);
            if (found == schemas.end()) found = schemas.emplace(type,
                readGraphType(WallMemory{}, reinterpret_cast<uintptr_t>(api.findClass(type.c_str())), type)).first;
            return found->second;
        };
        return aiFreezeMetadataMatches(lookup);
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
        if (!aiFreezeCodeMatches(WallMemory{}, base, profile)) {
            publish(api, "Unavailable: audited retail 1.1 freeze layout required; no engine calls performed.");
            return;
        }
        if (request >= 0 && validateMetadata(api)) metadataValid = true;
        if (!metadataValid) { publish(api, "Reflected freeze metadata unavailable; no engine calls performed."); return; }
        auto level = readLevelIdentity(WallMemory{}, base, profile);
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
        if (publishNow) publish(api, session.status());
    }
};
static AiFreezeBridge& aiFreezeBridge() { static auto* bridge = new AiFreezeBridge; return *bridge; }
static void runAiFreezeCommand(const MeathookHudApi& api, const std::vector<std::string>& args) { aiFreezeBridge().command(api, args); }
static void pollAiFreeze(const MeathookHudApi& api, const GameProfile& profile, bool available) { aiFreezeBridge().frame(api, profile, available); }
