#pragma once
#include "encounter_highlight_model.h"
#include "encounter_managed_identity.h"
#include "entity_metadata.h"
#include <cstring>
#include <unordered_set>
#include <unordered_map>

static bool encounterHighlightIdentity(const WallMemory& memory, uintptr_t base, const GameProfile& profile, const EntityReference& ref) {
    uintptr_t vtable = 0;
    return enemyTelemetryIdentity(memory, base, profile, ref) && memory.get(ref.address, vtable) &&
        readEntityClass(memory, vtable, base, profile) == ref.className;
}

class EncounterHighlightReader {
    const WallMemory& memory;
    uintptr_t base;
    const GameProfile& profile;
    const GraphLookup& lookup;
    struct Entry { uint32_t id, generation; uintptr_t entity, previous, next; };
    const GraphField* field(const char* type, const char* name, const std::string& expected, const std::string& ops, uint32_t size) const {
        const auto& schema = lookup(type);
        const auto* f = enemyTelemetryField(schema, name);
        return schema.complete && f && f->type == expected && f->ops == ops && f->size == size && uint64_t(f->offset) + size <= schema.size ? f : nullptr;
    }
    std::string name(uintptr_t object) const {
        const auto& entity = lookup("idEntity");
        const auto* n = enemyTelemetryField(entity, "name");
        const auto* data = field("idStr", "data", "char", "*", 8);
        uintptr_t text = 0;
        return entity.complete && n && n->type.rfind("idStr", 0) == 0 && n->ops.empty() && data && data->offset + 8 <= n->size &&
            memory.get(object + n->offset + data->offset, text) ? readEntityText(memory, text, 512) : std::string{};
    }
    bool derived(std::string type, const std::string& baseType) const {
        std::unordered_set<std::string> seen;
        uint32_t available = 0x200000;
        for (unsigned depth = 0; depth < 24 && !type.empty(); ++depth) {
            if (!seen.insert(type).second) return false;
            const auto& schema = lookup(type);
            if (!schema.complete || !schema.size || schema.size > available) return false;
            if (type == baseType) return true;
            available = schema.size;
            type = schema.parent;
        }
        return false;
    }
    std::string physicsClass(uintptr_t vtable) const {
        auto type = readEntityClass(memory, vtable, base, profile);
        if (!type.empty()) return type;
        uintptr_t locator = 0;
        uint32_t signature = 0, typeRva = 0, selfRva = 0;
        if (vtable < base + 8 || vtable >= base + profile.imageSize || !memory.get(vtable - 8, locator) ||
            locator < base || locator > base + profile.imageSize - 24 || !memory.get(locator, signature) || signature != 1 ||
            !memory.get(locator + 12, typeRva) || typeRva > profile.imageSize - 216 ||
            !memory.get(locator + 20, selfRva) || locator != base + selfRva) return {};
        auto decorated = readEntityText(memory, base + typeRva + 16, 200);
        if (decorated.rfind(".?AV", 0) != 0 || decorated.size() < 7 || decorated.substr(decorated.size() - 2) != "@@") return {};
        return decorated.substr(4, decorated.size() - 6);
    }
    bool bounds(const EntityReference& ref, float* output) const {
        const auto* p = field("idEntity", "physics", "idPhysics", "*", 8);
        const auto* m = field("idPhysics", "mapInstance", "idMapInstance", "*", 8);
        const auto* b = field("idHavokPhysics_Base", "bodyBoundsWorld", "idBounds", "", 24);
        uintptr_t physics = 0, finalPhysics = 0, map = 0, finalMap = 0, vtable = 0, finalVtable = 0;
        float after[6]{};
        return p && m && b && memory.get(ref.address + p->offset, physics) && physics && memory.get(physics, vtable) &&
            derived(physicsClass(vtable), "idHavokPhysics_Base") && memory.get(physics + m->offset, map) && map == ref.map &&
            memory.read(physics + b->offset, output, 24) && encounterHighlightBounds(output) &&
            memory.get(ref.address + p->offset, finalPhysics) && finalPhysics == physics && memory.get(physics + m->offset, finalMap) && finalMap == ref.map &&
            memory.get(physics, finalVtable) && finalVtable == vtable && memory.read(physics + b->offset, after, 24) && memcmp(output, after, 24) == 0;
    }
public:
    EncounterHighlightReader(const WallMemory& source, uintptr_t image, const GameProfile& selected, const GraphLookup& types)
        : memory(source), base(image), profile(selected), lookup(types) { }
    EncounterHighlightFrame capture(const EncounterHighlightRequest& request, uint64_t now, const LevelIdentity& level, bool supported) const {
        EncounterHighlightFrame result;
        result.request = request; result.captured = now; result.level = level;
        result.detail = "Current trigger association or geometry is unavailable; nothing is activated.";
        if (!supported) { result.status = "unsupported"; return result; }
        if (!level || level.name != request.map || request.world != std::to_string(level.map) + ":" + std::to_string(level.world)) {
            result.status = "loading"; return result;
        }
        uintptr_t list = 0;
        uint32_t count = 0;
        if (!memory.get(level.map + profile.mapEntitiesOffset, list) || !memory.get(level.map + profile.mapEntitiesOffset + 8, count) || count > 32768 || !list) return result;
        std::vector<Entry> entries(count);
        if (count && !memory.read(list, entries.data(), entries.size() * sizeof(Entry))) return result;
        std::unordered_map<uintptr_t, size_t> byAddress;
        std::unordered_set<uintptr_t> ambiguous;
        for (size_t i = 0; i < entries.size(); ++i) if (entries[i].entity && !byAddress.emplace(entries[i].entity, i).second) ambiguous.insert(entries[i].entity);
        auto reference = [&](uint32_t id, uint32_t generation) {
            EntityReference found;
            for (size_t i = 0; i < entries.size(); ++i) if (entries[i].id == id && entries[i].generation == generation && entries[i].entity) {
                if (found) return EntityReference{};
                uintptr_t vt = 0;
                if (!memory.get(entries[i].entity, vt)) return EntityReference{};
                found = {entries[i].entity, level.map, list + i * sizeof(Entry), id, generation, readEntityClass(memory, vt, base, profile)};
            }
            return found;
        };
        result.manager = reference(request.manager, request.managerGeneration);
        if (!result.manager || result.manager.className != "idEncounterManager" || !encounterHighlightIdentity(memory, base, profile, result.manager)) return result;
        const auto managerToken = encounterCurrentManagedToken(memory, base, profile, level, lookup, result.manager.address);
        if (!managerToken) return result;
        struct Role { const char* field; const char* type; const char* label; };
        const Role roles[]{ {"preCombatTriggers", "idEncounterTrigger_PreCombat", "Pre-combat"}, {"commitTriggers", "idEncounterTrigger_Commit", "Commit"},
            {"exitTriggers", "idEncounterTrigger_Exit", "Exit"}, {"userFlagTriggers", "idEncounterTrigger_RaiseUserFlag", "User flag"},
            {"combatGroupingTriggers", "idEncounterTrigger_OverrideCombatGrouping", "Combat grouping"}, {"ambientAudioTriggers", "idEncounterTrigger_AmbientAIAudio", "Ambient AI audio"} };
        uint32_t visits = 0;
        bool selected = false;
        uintptr_t selectedLink = 0, selectedField = 0, selectedArray = 0;
        int32_t selectedLength = 0;
        uint32_t selectedToken = 0;
        const GraphField *selectedPointer = nullptr, *selectedLiveToken = nullptr, *selectedStoredToken = nullptr;
        for (const auto& role : roles) {
            const std::string managed = std::string("idManagedClassPtr < ") + role.type + " >";
            const auto* f = field("idEncounterManager", role.field, "idList < " + managed + " , TAG_IDLIST , false >", "", 24);
            const auto& element = lookup(managed);
            const auto* p = field(managed.c_str(), "ptr", role.type, "*", 8);
            const auto* token = field(managed.c_str(), "spawnId", "idSpawnId", "", 4);
            const auto* serialized = field(managed.c_str(), "serializedSpawnId", "idSpawnId", "", 4);
            uintptr_t array = 0;
            int32_t length = 0;
            if (!f || !p || !token || !serialized || !element.size || element.size > 128 ||
                !memory.get(result.manager.address + f->offset, array) || !memory.get(result.manager.address + f->offset + 8, length) ||
                length < 0 || length > 256 || (length && !array)) { ++result.unavailable; continue; }
            std::vector<unsigned char> original(size_t(length) * element.size);
            if (length && !memory.read(array, original.data(), original.size())) { ++result.unavailable; continue; }
            std::unordered_set<uint64_t> seen;
            for (int32_t i = 0; i < length && visits++ < 1024 && result.triggers.size() < 256; ++i) {
                const auto link = array + size_t(i) * element.size;
                uintptr_t object = 0, afterObject = 0;
                uint32_t before = 0, stored = 0, after = 0, finalStored = 0;
                if (!memory.get(link + p->offset, object) || !object || !memory.get(link + token->offset, before) ||
                    !memory.get(link + serialized->offset, stored) || before != stored ||
                    !encounterManagedTokenIdentity(memory, base, profile, level, lookup, object, before)) { ++result.unavailable; continue; }
                EntityReference ref;
                const auto found = byAddress.find(object);
                if (found != byAddress.end() && !ambiguous.count(object)) {
                    const auto& entry = entries[found->second];
                    uintptr_t vt = 0;
                    if (memory.get(object, vt)) ref = {object, level.map, list + found->second * sizeof(Entry), entry.id, entry.generation, readEntityClass(memory, vt, base, profile)};
                }
                if (!ref || !derived(ref.className, role.type) || !encounterHighlightIdentity(memory, base, profile, ref)) { ++result.unavailable; continue; }
                if (!seen.insert((uint64_t(ref.id) << 32) | ref.generation).second) continue;
                float box[6]{};
                const bool available = bounds(ref, box);
                const auto label = name(object);
                if (!memory.get(link + p->offset, afterObject) || afterObject != object || !memory.get(link + token->offset, after) || after != before ||
                    !memory.get(link + serialized->offset, finalStored) || finalStored != before ||
                    !encounterManagedTokenIdentity(memory, base, profile, level, lookup, object, before) || !encounterHighlightIdentity(memory, base, profile, ref)) { ++result.unavailable; continue; }
                result.triggers.push_back({role.label, role.field, label, ref.className, available ? "bounds" : "none", available ? "available" : "unavailable", ref.id, ref.generation});
                if (request.mode == "pin" && ref.id == request.target && ref.generation == request.targetGeneration && ref.className == request.targetClass && available) {
                    result.target = ref; memcpy(result.bounds, box, 24); selected = true;
                    selectedLink = link; selectedField = result.manager.address + f->offset; selectedArray = array; selectedLength = length;
                    selectedToken = before; selectedPointer = p; selectedLiveToken = token; selectedStoredToken = serialized;
                }
            }
            uintptr_t finalArray = 0;
            int32_t finalLength = -1;
            std::vector<unsigned char> finalValues(original.size());
            if (!memory.get(result.manager.address + f->offset, finalArray) || finalArray != array ||
                !memory.get(result.manager.address + f->offset + 8, finalLength) || finalLength != length ||
                (length && !memory.read(array, finalValues.data(), finalValues.size())) || finalValues != original) {
                result.triggers.clear(); result.target = {}; ++result.unavailable; return result;
            }
        }
        if (visits >= 1024 || result.triggers.size() >= 256) ++result.unavailable;
        if (!encounterHighlightIdentity(memory, base, profile, result.manager) ||
            !encounterManagedTokenIdentity(memory, base, profile, level, lookup, result.manager.address, *managerToken) ||
            readLevelIdentity(memory, base, profile) != level) {
            result.triggers.clear(); result.target = {}; result.status = "loading"; return result;
        }
        if (selected) {
            uintptr_t array = 0, object = 0;
            int32_t length = -1;
            uint32_t liveToken = 0, storedToken = 0;
            float box[6]{};
            if (!memory.get(selectedField, array) || array != selectedArray || !memory.get(selectedField + 8, length) || length != selectedLength ||
                !memory.get(selectedLink + selectedPointer->offset, object) || object != result.target.address ||
                !memory.get(selectedLink + selectedLiveToken->offset, liveToken) || liveToken != selectedToken ||
                !memory.get(selectedLink + selectedStoredToken->offset, storedToken) || storedToken != selectedToken ||
                !encounterManagedTokenIdentity(memory, base, profile, level, lookup, object, selectedToken) ||
                !encounterHighlightIdentity(memory, base, profile, result.target) || !bounds(result.target, box) || memcmp(box, result.bounds, 24) != 0) {
                result.triggers.clear(); result.target = {}; ++result.unavailable; return result;
            }
        }
        result.status = request.mode == "inspect" ? "inspected" : selected ? "ready" : "unavailable";
        result.geometry = selected ? "bounds" : "none";
        result.detail = selected ? "Bounds only: validated current world AABB, not the exact trigger surface. Trigger is not fired or enabled."
            : request.mode == "inspect" ? "Read-only live manager-list associations; source declarations are a separate binding." : result.detail;
        return result;
    }
};
