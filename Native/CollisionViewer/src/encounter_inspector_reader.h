#pragma once

#include "encounter_inspector_model.h"
#include "enemy_telemetry.h"
#include <functional>
#include <unordered_map>
#include <unordered_set>

// Copies only reflected, bounded data. It never invokes a game virtual method:
// even the engine's wait predicates can change counters and flags.
class EncounterInspectorReader {
    struct Entry { uint32_t id, generation; uintptr_t entity, previous, next; };
    const WallMemory& memory;
    uintptr_t base;
    const GameProfile& profile;
    const GraphLookup& lookup;
    LevelIdentity level;
    EncounterInspectorSnapshot result;
    EnemyTelemetryLayout health;
    std::vector<Entry> entries;
    std::unordered_map<uintptr_t, size_t> byAddress;
    std::unordered_map<uintptr_t, std::string> commandKeys;
    uintptr_t list = 0, manager = 0;
    uint32_t referenceVisits = 0;
    bool referenceLimited = false;
    bool timeLimited = false;
    std::function<bool()> cancelled;
    EntityReference managerRef;
    uint32_t stringData = ~0u;

    bool timeExpired() {
        if (cancelled && cancelled()) {
            if (!timeLimited) ++result.unavailable;
            timeLimited = true;
        }
        return timeLimited;
    }

    bool visitReference() {
        if (timeExpired()) return false;
        if (referenceVisits >= 8192) {
            if (!referenceLimited) ++result.unavailable;
            referenceLimited = true;
            return false;
        }
        ++referenceVisits;
        return true;
    }

    const GraphField* field(const char* type, const char* name, const char* expected = nullptr, uint32_t size = 0) const {
        const auto& schema = lookup(type);
        const auto* item = enemyTelemetryField(schema, name);
        if (!schema.complete || !item || !item->ops.empty() || (expected && item->type != expected) ||
            (size && item->size != size) || uint64_t(item->offset) + item->size > schema.size) return nullptr;
        return item;
    }
    template<class T> std::optional<T> value(uintptr_t object, const char* type, const char* name,
        const char* expected) const {
        const auto* item = field(type, name, expected, sizeof(T));
        T sampled{};
        return item && memory.get(object + item->offset, sampled) ? std::optional<T>(sampled) : std::nullopt;
    }
    std::optional<int64_t> integer(uintptr_t object, const char* type, const char* name) const {
        const auto number = value<int32_t>(object, type, name, "int");
        return number ? std::optional<int64_t>(*number) : std::nullopt;
    }
    int boolean(uintptr_t object, const char* type, const char* name) const {
        const auto number = value<uint8_t>(object, type, name, "bool");
        return number && *number <= 1 ? int(*number) : -1;
    }
    std::string text(uintptr_t object, const char* type, const char* name) const {
        const auto* item = field(type, name);
        uintptr_t pointer = 0;
        if (!item || item->type.rfind("idStr", 0) != 0 || stringData == ~0u || stringData + 8 > item->size ||
            !memory.get(object + item->offset + stringData, pointer)) return {};
        return readEntityText(memory, pointer, 1024);
    }
    bool ancestry(std::string type, const char* parent) const {
        std::unordered_set<std::string> seen;
        uint32_t available = 0x200000;
        for (unsigned depth = 0; depth < 24 && !type.empty(); ++depth) {
            if (!seen.insert(type).second) return false;
            const auto& schema = lookup(type);
            if (!schema.complete || !schema.size || schema.size > available) return false;
            if (type == parent) return true;
            available = schema.size;
            type = schema.parent;
        }
        return false;
    }
    std::string commandType(uintptr_t object, uintptr_t& vtable) const {
        if (!memory.get(object, vtable) || vtable < base + 8 || vtable >= base + profile.imageSize) return {};
        // The retail WaitForMaintainComplete GetTypeInfo is a thunk, so the
        // existing LEA-only entity getter reader is intentionally not relaxed.
        // Read the independently verified x64 RTTI COL/type descriptor instead.
        uintptr_t locator = 0;
        uint32_t signature = 0, typeRva = 0, selfRva = 0;
        if (!memory.get(vtable - 8, locator) || locator < base || locator > base + profile.imageSize - 24 ||
            !memory.get(locator, signature) || signature != 1 || !memory.get(locator + 12, typeRva) ||
            typeRva > profile.imageSize - 216 || !memory.get(locator + 20, selfRva) || locator != base + selfRva) return {};
        auto name = readEntityText(memory, base + typeRva + 16, 200);
        if (name.rfind(".?AVidEncounterEvent", 0) != 0 || name.size() < 7 || name.substr(name.size() - 2) != "@@") return {};
        name = name.substr(4, name.size() - 6);
        return ancestry(name, "idEncounterEvent") ? name : std::string{};
    }
    bool validManager() const {
        uintptr_t vtable = 0;
        return enemyTelemetryIdentity(memory, base, profile, managerRef) && memory.get(manager, vtable) &&
            readEntityClass(memory, vtable, base, profile) == "idEncounterManager";
    }
    bool managedTokenIdentity(uintptr_t object, uint32_t expectedToken) const {
        // Audited retail 1.1 B9EC30 derives the exact current spawn token from
        // idManagedClass.objectNumber and the map's token table. B9E9E0/B9EB3D
        // resolve that token to the corresponding pointer table entry. These
        // are independent checks, not guessed packed generation/index bits.
        if (expectedToken == 0x1fffffe || expectedToken == 0x1fffffd) return false;
        const auto index = value<int32_t>(object, "idManagedClass", "objectNumber", "int");
        if (!index || *index < 0 || *index >= 0x3ffe) return false;
        uintptr_t system = 0, currentMap = 0, mapped = 0, finalMapped = 0, finalMap = 0;
        uint32_t token = 0, finalToken = 0;
        const auto tokenAddress = level.map + 0x21ad0 + uint64_t(*index) * 4;
        const auto pointerAddress = level.map + 0x1ad0 + uint64_t(*index) * 8;
        if (!memory.get(base + profile.gameSystemRva, system) || !memory.get(system + 0x50, currentMap) || currentMap != level.map ||
            !memory.get(tokenAddress, token) || token != expectedToken || !memory.get(pointerAddress, mapped) || mapped != object) return false;
        const auto finalIndex = value<int32_t>(object, "idManagedClass", "objectNumber", "int");
        return finalIndex && *finalIndex == *index && memory.get(tokenAddress, finalToken) && finalToken == expectedToken &&
            memory.get(pointerAddress, finalMapped) && finalMapped == object && memory.get(system + 0x50, finalMap) && finalMap == level.map;
    }
    struct ListCopy {
        uintptr_t address = 0, data = 0;
        int32_t count = 0;
        bool valid = false;
    };
    ListCopy readList(uintptr_t object, const char* type, const char* name, const char* expected, int32_t maximum) const {
        ListCopy copy;
        const auto* item = field(type, name, expected, 24);
        if (!item) return copy;
        copy.address = object + item->offset;
        copy.valid = memory.get(copy.address, copy.data) && memory.get(copy.address + 8, copy.count) &&
            copy.count >= 0 && copy.count <= maximum && (!copy.count ||
                (copy.data >= 0x10000 && copy.data <= 0x7fffffffffffULL - uint64_t(copy.count) * 512));
        return copy;
    }
    bool sameList(const ListCopy& copy) const {
        uintptr_t data = 0;
        int32_t count = -1;
        return copy.valid && memory.get(copy.address, data) && data == copy.data &&
            memory.get(copy.address + 8, count) && count == copy.count;
    }
    bool samePointers(const ListCopy& copy, const std::vector<uintptr_t>& before) const {
        if (!sameList(copy) || size_t(copy.count) != before.size()) return false;
        std::vector<uintptr_t> after(before.size());
        return (after.empty() || memory.read(copy.data, after.data(), after.size() * sizeof(uintptr_t))) && after == before;
    }
    void actors(uintptr_t object, const char* type, const char* name, const std::string& command,
        const std::string& membership, bool adopted = false) {
        const char* listType = adopted ? "idList < idManagedClassPtr < idAI2 > , TAG_IDLIST , false >" :
            "idList < idEncounterSpawn_t , TAG_IDLIST , false >";
        const auto copy = readList(object, type, name, listType, 4096);
        if (!copy.valid) {
            ++result.unavailable;
            return;
        }
        const auto& element = lookup(adopted ? "idManagedClassPtr < idAI2 >" : "idEncounterSpawn_t");
        const auto& pointer = lookup(adopted ? "idManagedClassPtr < idAI2 >" : "idManagedClassPtr < idEntity >");
        const auto* ptr = enemyTelemetryField(pointer, "ptr");
        const auto* token = field(adopted ? "idManagedClassPtr < idAI2 >" : "idManagedClassPtr < idEntity >", "spawnId", "idSpawnId", 4);
        const auto* serialized = field(adopted ? "idManagedClassPtr < idAI2 >" : "idManagedClassPtr < idEntity >", "serializedSpawnId", "idSpawnId", 4);
        const auto* actor = adopted ? nullptr : field("idEncounterSpawn_t", "actor", "idManagedClassPtr < idEntity >", pointer.size);
        if (!element.complete || !element.size || element.size > 512 || !pointer.complete || !ptr || ptr->size != 8 || ptr->ops != "*" ||
            ptr->type != (adopted ? "idAI2" : "idEntity") || !token || !serialized || (!adopted && !actor)) {
            ++result.unavailable;
            return;
        }
        const size_t start = result.actors.size();
        std::unordered_set<uint64_t> seen;
        for (int32_t i = 0; i < copy.count; ++i) {
            if (!visitReference()) break;
            if (result.actors.size() >= 2048) {
                ++result.unavailable;
                break;
            }
            const uintptr_t link = copy.data + size_t(i) * element.size + (actor ? actor->offset : 0);
            uintptr_t address = 0;
            uint32_t beforeToken = 0, serializedToken = 0;
            if (!memory.get(link + ptr->offset, address) || !memory.get(link + token->offset, beforeToken)) {
                ++result.unavailable;
                continue;
            }
            if (!address) continue;
            // Native cached managed-pointer consumers re-resolve on differing
            // live/serialized tokens. A read-only observer must skip, not repair.
            if (!memory.get(link + serialized->offset, serializedToken) || serializedToken != beforeToken || beforeToken == 0x1fffffe) {
                ++result.unavailable;
                continue;
            }
            const auto found = byAddress.find(address);
            if (found == byAddress.end()) {
                ++result.unavailable;
                continue;
            }
            const auto& entry = entries[found->second];
            const uint64_t identity = (uint64_t(entry.id) << 32) | entry.generation;
            if (!seen.insert(identity).second) continue;
            uintptr_t vtable = 0;
            if (!memory.get(address, vtable)) {
                ++result.unavailable;
                continue;
            }
            const auto className = readEntityClass(memory, vtable, base, profile);
            const EntityReference reference{address, level.map, list + found->second * sizeof(Entry), entry.id, entry.generation, className};
            if (!ancestry(className, "idAI2") || !enemyTelemetryIdentity(memory, base, profile, reference) || !managedTokenIdentity(address, beforeToken)) {
                ++result.unavailable;
                continue;
            }
            EncounterInspectorActor row;
            row.command = command;
            row.id = entry.id;
            row.generation = entry.generation;
            row.className = className;
            row.name = text(address, "idEntity", "name");
            row.membership = membership;
            unsigned char dead = 2, finalDead = 2;
            float hp = 0, maximum = 0;
            if (health.health != ~0u && health.dead != ~0u && memory.get(address + health.health + health.dead, dead) && dead <= 1) {
                row.state = dead ? "dead" : "alive";
                if (readEnemyTelemetryHealthComponent(memory, address, health, 0, hp, maximum)) {
                    if (std::isfinite(hp) && hp >= 0 && hp <= 1e9) row.health = hp;
                    if (std::isfinite(maximum) && maximum > 0 && maximum <= 1e9) row.maximum = maximum;
                }
                // Zero HP is not sufficient to declare death: bosses can retain
                // a live phase with zero component health. The explicit flag wins.
                if (!dead && row.health && *row.health == 0) row.detail = "Zero component HP; engine death flag is false.";
            } else {
                row.detail = "Death/health observation unavailable; disappearance is never a death.";
                ++result.unavailable;
            }
            uintptr_t after = 0, finalVtable = 0;
            uint32_t finalToken = 0, finalSerialized = 0;
            if (!memory.get(link + ptr->offset, after) || after != address || !memory.get(link + token->offset, finalToken) || finalToken != beforeToken ||
                !memory.get(link + serialized->offset, finalSerialized) || finalSerialized != beforeToken ||
                !managedTokenIdentity(address, beforeToken) ||
                !enemyTelemetryIdentity(memory, base, profile, reference) || !memory.get(address, finalVtable) || finalVtable != vtable ||
                (dead <= 1 && (!memory.get(address + health.health + health.dead, finalDead) || finalDead != dead))) {
                ++result.unavailable;
                continue;
            }
            result.actors.push_back(std::move(row));
        }
        if (!sameList(copy)) {
            result.actors.resize(start);
            ++result.unavailable;
        }
    }
    bool commandIdentity(uintptr_t object, uintptr_t vtable, int32_t number, uintptr_t owner, uint32_t ownerToken) const {
        uintptr_t finalVtable = 0, finalOwner = 0;
        const auto finalNumber = value<int32_t>(object, "idManagedClass", "objectNumber", "int");
        const auto* ownerField = field("idEncounterEvent", "owner", "idManagedClassPtr < idEncounterManager >", 32);
        const auto& managed = lookup("idManagedClassPtr < idEncounterManager >");
        const auto* pointer = enemyTelemetryField(managed, "ptr");
        const auto* token = field("idManagedClassPtr < idEncounterManager >", "spawnId", "idSpawnId", 4);
        const auto* serialized = field("idManagedClassPtr < idEncounterManager >", "serializedSpawnId", "idSpawnId", 4);
        uint32_t finalToken = 0, finalSerialized = 0;
        return ownerField && managed.complete && pointer && pointer->type == "idEncounterManager" && pointer->ops == "*" && pointer->size == 8 &&
            token && serialized && finalNumber && *finalNumber == number && memory.get(object, finalVtable) && finalVtable == vtable &&
            memory.get(object + ownerField->offset + pointer->offset, finalOwner) && finalOwner == owner && owner == manager &&
            memory.get(object + ownerField->offset + token->offset, finalToken) && finalToken == ownerToken &&
            memory.get(object + ownerField->offset + serialized->offset, finalSerialized) && finalSerialized == ownerToken &&
            managedTokenIdentity(owner, ownerToken) && validManager();
    }
    void command(uintptr_t object, const std::string& parent, unsigned depth) {
        if (!object || depth > 8 || result.commands.size() >= 128 || commandKeys.count(object)) {
            ++result.unavailable;
            return;
        }
        uintptr_t vtable = 0, owner = 0;
        uint32_t ownerToken = 0, serializedToken = 0;
        const auto type = commandType(object, vtable);
        const auto number = value<int32_t>(object, "idManagedClass", "objectNumber", "int");
        const auto* ownerField = field("idEncounterEvent", "owner", "idManagedClassPtr < idEncounterManager >", 32);
        const auto* pointer = enemyTelemetryField(lookup("idManagedClassPtr < idEncounterManager >"), "ptr");
        const auto* token = field("idManagedClassPtr < idEncounterManager >", "spawnId", "idSpawnId", 4);
        const auto* serialized = field("idManagedClassPtr < idEncounterManager >", "serializedSpawnId", "idSpawnId", 4);
        if (type.empty() || !number || !ownerField || !pointer || pointer->size != 8 || pointer->type != "idEncounterManager" || pointer->ops != "*" || !token ||
            !memory.get(object + ownerField->offset + pointer->offset, owner) || owner != manager ||
            !serialized || !memory.get(object + ownerField->offset + token->offset, ownerToken) || ownerToken == 0x1fffffe ||
            !memory.get(object + ownerField->offset + serialized->offset, serializedToken) || serializedToken != ownerToken ||
            !managedTokenIdentity(owner, ownerToken)) {
            ++result.unavailable;
            return;
        }
        const size_t firstCommand = result.commands.size(), firstActor = result.actors.size();
        EncounterInspectorCommand row;
        row.key = std::to_string(result.request.manager) + ":" + std::to_string(result.request.generation) + ":" +
            std::to_string(result.script) + ":" + std::to_string(*number) + ":" + std::to_string(firstCommand);
        row.parent = parent;
        row.type = type;
        row.label = text(object, "idEncounterEvent", "label");
        row.detail = "Observed runtime command; no source event index or completion flag is inferred.";
        commandKeys.emplace(object, row.key);
        ListCopy tracked, children;
        if (type == "idEncounterEvent_MaintainAICount") {
            row.kind = "maintain";
            row.target = integer(object, type.c_str(), "desiredAiCount");
            row.progress = integer(object, type.c_str(), "currentCount");
            row.budget = integer(object, type.c_str(), "maxAIToRespawn");
            row.disabled = boolean(object, type.c_str(), "disabled");
            row.initialized = boolean(object, type.c_str(), "initialized");
            row.waiting = boolean(object, type.c_str(), "waitingToRespawn");
            row.detail = "Target is desired tracked AI; progress is cumulative (re)spawns, not living AI. Budget -1 means unlimited; tracked includes observed references.";
            tracked = readList(object, type.c_str(), "trackedActors", "idList < idEncounterSpawn_t , TAG_IDLIST , false >", 4096);
        } else if (type == "idEncounterEvent_WaitAIRemaining") {
            row.kind = "wait_ai_remaining";
            row.target = integer(object, type.c_str(), "targetAICount");
            tracked = readList(object, type.c_str(), "trackedActors", "idList < idEncounterSpawn_t , TAG_IDLIST , false >", 4096);
            if (tracked.valid && row.target && tracked.count <= *row.target) row.threshold = "met";
            row.detail = "Tracked-reference threshold only; native hidden/fleeing/special-AI branches can also affect the wait. Unknown is not failure or encounter completion.";
        } else if (type == "idEncounterEvent_WaitKillCount") {
            row.kind = "wait_kill_count";
            row.target = integer(object, type.c_str(), "desiredkillCount");
            row.progress = integer(object, type.c_str(), "activeKillCount");
            if (row.target && row.progress) row.threshold = *row.progress >= *row.target ? "met" : "pending";
            row.detail = "Native kill-event counter and current target; the engine can adjust its target. This is not a count of corpses or a manager-completion flag.";
        } else if (type == "idEncounterEvent_WaitForMaintainComplete") {
            row.kind = "wait_maintain_complete";
            row.target = integer(object, type.c_str(), "remainingSpawnCount");
            row.detail = "Target is remaining spawn budget, not remaining living AI. Exact group-filtered progress is unavailable.";
        } else if (type == "idEncounterEvent_WaitMultipleConditions") {
            row.kind = "wait_multiple";
            row.target = integer(object, type.c_str(), "conditionCount");
            const auto operation = value<int32_t>(object, type.c_str(), "logicOperator", "encounterLogicOperator_t");
            row.detail = operation && *operation == 0 ? "Blocking waits combined with AND; no engine predicate is called." :
                operation && *operation == 1 ? "Blocking waits combined with OR; no engine predicate is called." : "Unknown wait operator; no completion is inferred.";
            children = readList(object, type.c_str(), "waitEvents", "idList < idEncounterEvent_Wait * , TAG_IDLIST , false >", 128);
        } else if (ancestry(type, "idEncounterEvent_Wait")) {
            row.kind = "unknown_wait";
            row.detail = "Observed blocking-wait type; this condition's runtime predicate is not supported.";
        }
        if (tracked.valid) row.tracked = tracked.count;
        else if (row.kind == "maintain" || row.kind == "wait_ai_remaining") ++result.unavailable;
        if (row.kind == "wait_multiple" && !children.valid) ++result.unavailable;
        if ((row.kind == "maintain" && (!row.target || !row.progress || !row.budget || row.disabled < 0 || row.initialized < 0 || row.waiting < 0)) ||
            (row.kind == "wait_kill_count" && (!row.target || !row.progress)) ||
            ((row.kind == "wait_ai_remaining" || row.kind == "wait_maintain_complete" || row.kind == "wait_multiple") && !row.target)) ++result.unavailable;
        result.commands.push_back(row);
        if (tracked.valid) actors(object, type.c_str(), "trackedActors", row.key, "command_tracked");
        std::vector<uintptr_t> childPointers;
        if (children.valid) {
            childPointers.resize(size_t(children.count));
            if (!childPointers.empty() && !memory.read(children.data, childPointers.data(), childPointers.size() * sizeof(uintptr_t))) {
                result.commands.resize(firstCommand);
                result.actors.resize(firstActor);
                ++result.unavailable;
                return;
            }
            for (int32_t i = 0; i < children.count; ++i) {
                if (!visitReference()) break;
                const uintptr_t child = childPointers[size_t(i)];
                const auto position = children.data + size_t(i) * 8;
                const auto beforeCommand = result.commands.size(), beforeActor = result.actors.size();
                command(child, row.key, depth + 1);
                uintptr_t finalChild = 0;
                if (!memory.get(position, finalChild) || finalChild != child) {
                    result.commands.resize(beforeCommand);
                    result.actors.resize(beforeActor);
                    ++result.unavailable;
                }
            }
        }
        if (!commandIdentity(object, vtable, *number, owner, ownerToken) || (tracked.valid && !sameList(tracked)) ||
            (children.valid && !samePointers(children, childPointers))) {
            result.commands.resize(firstCommand);
            result.actors.resize(firstActor);
            ++result.unavailable;
        }
    }
public:
    EncounterInspectorReader(const WallMemory& readMemory, uintptr_t imageBase, const GameProfile& selectedProfile, const GraphLookup& typeLookup,
        std::function<bool()> cancellation = {})
        : memory(readMemory), base(imageBase), profile(selectedProfile), lookup(typeLookup), cancelled(std::move(cancellation)) {}

    EncounterInspectorSnapshot capture(const EncounterInspectorRequest& request, uint64_t now, const LevelIdentity& current) {
        result = {};
        referenceVisits = 0;
        referenceLimited = false;
        timeLimited = false;
        result.request = request;
        result.captured = now;
        level = current;
        result.map = current.name;
        result.world = std::to_string(current.map) + ":" + std::to_string(current.world);
        if (profile.timestamp != kProfile11.timestamp || profile.imageSize != kProfile11.imageSize || profile.gameSystemRva != kProfile11.gameSystemRva) {
            result.phase = "unsupported_profile";
            result.detail = "Encounter command inspection is audited only for retail 1.1.";
            return result;
        }
        if (!current) {
            result.phase = "loading";
            return result;
        }
        const auto* name = enemyTelemetryField(lookup("idEntity"), "name");
        const auto* data = enemyTelemetryField(lookup("idStr"), "data");
        const auto* commands = field("idEncounterManager", "activeScriptCommands", "idList < idEncounterEvent * , TAG_IDLIST , false >", 24);
        const auto* script = field("idEncounterManager", "activeScriptIndex", "int", 4);
        if (!lookup("idEntity").complete || !lookup("idStr").complete || !name || name->type.rfind("idStr", 0) != 0 || !data || data->type != "char" || data->ops != "*" || data->size != 8 ||
            data->offset + 8 > name->size || !commands || !script) {
            result.phase = "metadata_unavailable";
            result.detail = "Required manager/name metadata unavailable.";
            return result;
        }
        stringData = data->offset;
        uintptr_t system = 0, map = 0;
        uint32_t count = 0;
        if (!memory.get(base + profile.gameSystemRva, system) || !memory.get(system + 0x50, map) || map != current.map ||
            !memory.get(map + profile.mapEntitiesOffset, list) || !memory.get(map + profile.mapEntitiesOffset + 8, count) || count > 32768 || (!list && count)) {
            result.phase = "read_error";
            return result;
        }
        entries.resize(count);
        if (count && !memory.read(list, entries.data(), entries.size() * sizeof(Entry))) {
            result.phase = "read_error";
            return result;
        }
        byAddress.clear();
        commandKeys.clear();
        manager = 0;
        for (size_t i = 0; i < entries.size(); ++i) {
            if (i % 256 == 0 && timeExpired()) {
                result.phase = "read_error";
                result.detail = "Capture time budget reached before map identity lookup completed; no absence or death is inferred.";
                return result;
            }
            const auto& entry = entries[i];
            if (entry.entity) byAddress.emplace(entry.entity, i);
            if (entry.id == request.manager && entry.generation == request.generation && entry.entity) {
                manager = entry.entity;
                managerRef = {manager, map, list + i * sizeof(Entry), entry.id, entry.generation, "idEncounterManager"};
            }
        }
        if (!manager || !validManager()) {
            result.phase = "manager_unavailable";
            return result;
        }
        result.managerName = text(manager, "idEntity", "name");
        if (!memory.get(manager + script->offset, result.script)) {
            result.phase = "read_error";
            return result;
        }
        health = resolveEnemyTelemetryLayout(lookup);
        const auto copied = readList(manager, "idEncounterManager", "activeScriptCommands", "idList < idEncounterEvent * , TAG_IDLIST , false >", 128);
        if (!copied.valid) {
            result.phase = "read_error";
            result.detail = "Command list unavailable or exceeds the 128-command observation bound.";
            return result;
        }
        std::vector<uintptr_t> commandPointers(size_t(copied.count));
        if (!commandPointers.empty() && !memory.read(copied.data, commandPointers.data(), commandPointers.size() * sizeof(uintptr_t))) {
            result.phase = "read_error";
            result.detail = "Command pointer snapshot unavailable.";
            return result;
        }
        for (int32_t i = 0; i < copied.count; ++i) {
            if (!visitReference()) break;
            const uintptr_t object = commandPointers[size_t(i)];
            const auto position = copied.data + size_t(i) * 8;
            const auto beforeCommand = result.commands.size(), beforeActor = result.actors.size();
            command(object, "", 0);
            uintptr_t finalObject = 0;
            if (!memory.get(position, finalObject) || finalObject != object) {
                result.commands.resize(beforeCommand);
                result.actors.resize(beforeActor);
                ++result.unavailable;
            }
        }
        actors(manager, "idEncounterManager", "managedEncounterSpawns", "", "manager_spawn");
        for (const char* optional : {"managedSpiritRespawns", "managedNewSpiritSpawns"}) {
            if (field("idEncounterManager", optional)) actors(manager, "idEncounterManager", optional, "", optional);
        }
        const auto* adopted = field("idEncounterManager", "adoptedStandAloneAI");
        if (adopted) actors(manager, "idEncounterManager", "adoptedStandAloneAI", "", "manager_adopted", true);
        int32_t finalScript = -1;
        uintptr_t finalList = 0;
        uint32_t finalCount = 0;
        if (!samePointers(copied, commandPointers) || !validManager() || !memory.get(manager + script->offset, finalScript) || finalScript != result.script ||
            !memory.get(map + profile.mapEntitiesOffset, finalList) || finalList != list ||
            !memory.get(map + profile.mapEntitiesOffset + 8, finalCount) || finalCount != count ||
            readLevelIdentity(memory, base, profile) != level) {
            result.commands.clear();
            result.actors.clear();
            result.phase = "read_error";
            result.detail = "Manager, script, command list or world changed during capture; rows discarded.";
            return result;
        }
        result.phase = "live";
        result.detail = "Read-only runtime observations; manager updating is not proof of combat. Missing actors are not declared dead; source-command identity and literal end-condition flags are unavailable.";
        if (referenceLimited) result.detail += " Reference visit budget reached; this is a partial observation, not an empty or completed encounter.";
        if (timeLimited) result.detail += " Capture time budget reached; rows are partial, never inferred deaths or completed commands.";
        return result;
    }
};
