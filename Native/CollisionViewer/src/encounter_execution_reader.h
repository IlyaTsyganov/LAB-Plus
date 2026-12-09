#pragma once

#include "encounter_execution_model.h"
#include "encounter_managed_identity.h"
#include <cstring>
#include <unordered_set>

static bool encounterExecutionLayout(const GraphLookup& lookup) {
    auto exact = [&](const char* type, const char* name, uint32_t offset, uint32_t size, const char* expected) {
        const auto& schema = lookup(type);
        const auto* item = enemyTelemetryField(schema, name);
        return schema.complete && item && item->offset == offset && item->size == size && item->type == expected &&
            item->ops.empty() && uint64_t(offset) + size <= schema.size;
    };
    const auto& call = lookup("idEventCallInfo");
    const auto* args = enemyTelemetryField(call, "args");
    const auto& eventDef = lookup("idEventDef");
    auto characterPointer = [&](const char* name, uint32_t offset) {
        const auto* item = enemyTelemetryField(eventDef, name);
        return eventDef.complete && item && item->offset == offset && item->size == 8 && item->type == "char" && item->ops == "*";
    };
    return lookup("idComponentTimeLine::idTimeLineEntity").size == 0x70 &&
        lookup("idComponentTimeLine::idTimeLineEvent").size == 0xd8 && lookup("idEventArg").size == 24 &&
        call.complete && call.size == 200 && args && args->offset == 8 && args->size == 192 && args->type == "idEventArg" && args->ops == "[8]" &&
        characterPointer("name", 0) && characterPointer("formatspec", 8) && characterPointer("argTypes", 0x10) &&
        exact("idEventDef", "numargs", 0x2c, 4, "int") && exact("idEventDef", "eventnum", 0x34, 4, "int") &&
        exact("idEventArg", "type", 0, 1, "char") && exact("idEventArg", "value", 8, 16, "idEventArg::anon_2") &&
        exact("idEncounterEvent", "owner", 0x38, 32, "idManagedClassPtr < idEncounterManager >") &&
        exact("idManagedClass", "objectNumber", 0x10, 4, "int") &&
        exact("idEncounterManager", "encounterComponent", 0xd38, 128, "idComponentEncounterManager") &&
        exact("idComponentTimeLine", "entityEvents", 0x10, 24, "idList < idComponentTimeLine::idTimeLineEntity , TAG_IDLIST , false >") &&
        exact("idComponentTimeLine", "nextEventIndices", 0x30, 24, "idList < int , TAG_IDLIST , false >") &&
        exact("idComponentTimeLine::idTimeLineEntity", "entity", 0, 32, "idManagedClassPtr < idEntity >") &&
        exact("idComponentTimeLine::idTimeLineEntity", "events", 0x50, 24, "idList < idComponentTimeLine::idTimeLineEvent , TAG_IDLIST , false >") &&
        exact("idComponentTimeLine::idTimeLineEvent", "eventCall", 8, 200, "idEventCallInfo") &&
        exact("idComponentTimeLine::idTimeLineEvent", "eventEnabled", 0xd0, 1, "bool") &&
        exact("idComponentTimeLine::idTimeLineEvent", "clientDisabled", 0xd1, 1, "bool") &&
        exact("idEventCallInfo", "eventDef", 0, 2, "idHandle < short , invalidEvent_t , INVALID_EVENT_HANDLE >");
}

// Strings are copied, terminated and compared again; display sanitization is
// never used as matching evidence. This audited subset accepts ASCII names and
// literals. Other encodings remain unavailable instead of being recoded.
template<class Memory>
static std::optional<std::string> encounterExecutionString(const Memory& memory, uintptr_t address, size_t limit = 1024) {
    if (!address) return {};
    std::string text;
    for (size_t i = 0; i <= limit; ++i) {
        unsigned char c = 0;
        if (!memory.get(address + i, c)) return {};
        if (!c) return text;
        if (c < 32 || c >= 127) return {};
        text += char(c);
    }
    return {};
}
static std::vector<std::string> encounterExecutionSchemas(const std::string& text) {
    std::vector<std::string> result;
    size_t from = 0;
    for (;;) {
        const auto end = text.find(';', from);
        if (end == std::string::npos) break;
        result.push_back(text.substr(from, end - from));
        from = end + 1;
    }
    if (from != text.size()) return {};
    return result;
}
static bool encounterExecutionDerived(std::string actual, const std::string& expected, const GraphLookup& lookup) {
    std::unordered_set<std::string> seen;
    uint32_t available = 0x200000;
    for (unsigned depth = 0; depth < 24 && !actual.empty(); ++depth) {
        if (actual == expected) return true;
        if (!seen.insert(actual).second) return false;
        const auto& schema = lookup(actual);
        if (!schema.complete || !schema.size || schema.size > available) return false;
        available = schema.size;
        actual = schema.parent;
    }
    return false;
}

template<class Memory>
static std::optional<std::string> encounterExecutionEntity(const Memory& memory, uintptr_t base, const GameProfile& profile,
    const LevelIdentity& level, const GraphLookup& lookup, uint32_t token, const std::string& schema,
    uint32_t nameOffset, uint32_t stringOffset) {
    if (token == 0x1fffffe) return std::string{};
    if (token == 0x1fffffd || schema.size() < 2 || schema.back() != '*') return {};
    // Enumerate the audited current-token table, rather than inventing packed
    // token bits or invoking the engine's weak-reference resolver.
    std::vector<uint32_t> tokens(0x3ffe);
    if (!memory.read(level.map + 0x21ad0, tokens.data(), tokens.size() * sizeof(uint32_t))) return {};
    std::optional<std::string> resolved;
    for (size_t index = 0; index < tokens.size(); ++index) {
        if (tokens[index] != token) continue;
        uintptr_t object = 0, vtable = 0, namePointer = 0;
        if (!memory.get(level.map + 0x1ad0 + index * 8, object) || !object || !memory.get(object, vtable) ||
            !encounterExecutionDerived(readEntityClass(memory, vtable, base, profile), schema.substr(0, schema.size() - 1), lookup) ||
            !encounterManagedTokenIdentity(memory, base, profile, level, lookup, object, token) ||
            !memory.get(object + nameOffset + stringOffset, namePointer)) continue;
        const auto name = encounterExecutionString(memory, namePointer, 512);
        if (!name || name->empty() || !encounterManagedTokenIdentity(memory, base, profile, level, lookup, object, token)) return {};
        if (resolved) return {};
        resolved = name;
    }
    return resolved;
}

template<class Memory>
static std::optional<EncounterExecutionEvent> readEncounterExecutionDispatch(const Memory& memory, uintptr_t base,
    const GameProfile& profile, const LevelIdentity& level, const GraphLookup& lookup, const EntityReference& manager,
    uintptr_t component, uintptr_t target, uintptr_t definition, uintptr_t arguments) {
    uintptr_t componentVtable = 0, initializer = 0;
    if (!level || !manager || manager.map != level.map || target != manager.address || component != target + 0xd38 ||
        !memory.get(component, componentVtable) || componentVtable != base + 0x27774e8 ||
        !memory.get(componentVtable + 8, initializer) || initializer != base + 0xf2c1e0 ||
        !enemyTelemetryIdentity(memory, base, profile, manager)) return {};
    uintptr_t entities = 0, indices = 0;
    int32_t count = 0, indexCount = 0;
    if (!memory.get(component + 0x10, entities) || !memory.get(component + 0x18, count) || count < 0 || count > 128 ||
        !memory.get(component + 0x30, indices) || !memory.get(component + 0x38, indexCount) || indexCount != count ||
        (!entities && count) || (!indices && count)) return {};
    for (int32_t script = 0; script < count; ++script) {
        const uintptr_t row = entities + size_t(script) * 0x70;
        uintptr_t events = 0, owner = 0;
        int32_t eventCount = 0, cursor = -1;
        uint32_t token = 0, serialized = 0;
        if (!memory.get(row + 0x50, events) || !memory.get(row + 0x58, eventCount) || eventCount < 0 || eventCount > 4096 ||
            !memory.get(indices + size_t(script) * 4, cursor) || cursor < 0 || cursor >= eventCount) continue;
        const uintptr_t event = events + size_t(cursor) * 0xd8;
        if (!events || arguments != event + 0x10) continue;
        if (!memory.get(row + 8, owner) || owner != target || !memory.get(row, token) ||
            !memory.get(row + 4, serialized) || serialized != token ||
            !encounterManagedTokenIdentity(memory, base, profile, level, lookup, owner, token)) return {};
        int16_t handle = -1;
        int32_t eventNumber = -1, argumentCount = -1;
        uintptr_t namePointer = 0, formatPointer = 0, typesPointer = 0, targetNamePointer = 0;
        uint8_t eventEnabled = 2, client = 2;
        if (definition < base || definition > base + profile.imageSize - 96 ||
            !memory.get(event + 8, handle) || handle < 0 || !memory.get(definition + 0x34, eventNumber) || eventNumber != handle ||
            !memory.get(definition + 0x2c, argumentCount) || argumentCount < 0 || argumentCount > 8 ||
            !memory.get(definition, namePointer) || !memory.get(definition + 8, formatPointer) ||
            !memory.get(definition + 0x10, typesPointer) || !memory.get(event + 0xd0, eventEnabled) || eventEnabled > 1 ||
            !memory.get(event + 0xd1, client) || client > 1) return {};
        const auto name = encounterExecutionString(memory, namePointer, 128);
        const auto format = encounterExecutionString(memory, formatPointer, 8);
        const auto typeNames = encounterExecutionString(memory, typesPointer, 1024);
        const auto& entitySchema = lookup("idEntity");
        const auto* entityName = enemyTelemetryField(entitySchema, "name");
        const auto& stringSchema = lookup("idStr");
        const auto* stringData = enemyTelemetryField(stringSchema, "data");
        if (!name || name->empty() || !format || format->size() != size_t(argumentCount) || !typeNames ||
            !entitySchema.complete || !entityName || !entityName->ops.empty() || entityName->type.rfind("idStr", 0) != 0 ||
            !stringSchema.complete || !stringData || stringData->type != "char" || stringData->ops != "*" || stringData->size != 8 ||
            stringData->offset + 8 > entityName->size || !memory.get(target + entityName->offset + stringData->offset, targetNamePointer)) return {};
        const auto targetName = encounterExecutionString(memory, targetNamePointer, 512);
        const auto schemas = encounterExecutionSchemas(*typeNames);
        if (!targetName || targetName->empty() || schemas.size() != size_t(argumentCount)) return {};
        EncounterExecutionEvent result;
        result.script = script;
        result.event = cursor;
        result.name = *name;
        result.target = *targetName;
        result.enabled = eventEnabled;
        result.clientDisabled = client;
        result.quality = "exact";
        std::array<unsigned char, 192> before{}, after{};
        if (!memory.read(arguments, before.data(), before.size())) return {};
        for (int32_t i = 0; i < argumentCount; ++i) {
            EncounterExecutionArgument argument;
            const auto* raw = before.data() + size_t(i) * 24;
            const char actual = char(raw[0]), expected = (*format)[size_t(i)];
            argument.tag = std::string(1, expected);
            argument.schema = schemas[size_t(i)];
            uint64_t bits = 0;
            std::memcpy(&bits, raw + 8, sizeof(bits));
            if (expected == 'i' && (actual == 'i' || actual == 'd' || actual == 'e')) {
                argument.kind = "int";
                if (actual == 'e') bits = uint64_t(int64_t(int32_t(bits)));
                argument.hex = encounterExecutionHex(bits);
                argument.quality = "exact";
            } else if (expected == 'b' && (actual == 'i' || actual == 'd' || actual == 'e') &&
                (actual == 'e' ? uint64_t(int64_t(int32_t(bits))) : bits) <= 1) {
                argument.kind = "bool";
                argument.hex = encounterExecutionHex(actual == 'e' ? uint64_t(int64_t(int32_t(bits))) : bits);
                argument.quality = "exact";
            } else if (expected == 'f' && actual == 'f') {
                argument.kind = "float";
                argument.hex = encounterExecutionHex(uint32_t(bits), 8);
                argument.quality = "exact";
            } else if (expected == 's' && actual == 's') {
                const auto text = encounterExecutionString(memory, uintptr_t(bits));
                if (text) {
                    argument.kind = "string";
                    argument.text = *text;
                    argument.hex = encounterExecutionBytes(*text);
                    argument.quality = "exact";
                }
            } else if (expected == 'e' && actual == 'e') {
                const auto entityLiteral = encounterExecutionEntity(memory, base, profile, level, lookup, uint32_t(bits),
                    argument.schema, entityName->offset, stringData->offset);
                if (entityLiteral) {
                    argument.kind = "entity";
                    argument.text = *entityLiteral;
                    argument.hex = encounterExecutionBytes(*entityLiteral);
                    argument.quality = "exact";
                }
            }
            if (argument.quality != "exact") result.quality = "unknown";
            result.arguments.push_back(std::move(argument));
        }
        uintptr_t finalEntities = 0, finalIndices = 0, finalEvents = 0;
        uintptr_t finalOwner = 0;
        int32_t finalCursor = -1, finalCount = -1, finalScripts = -1, finalIndicesCount = -1;
        uint8_t finalEnabled = 2, finalClient = 2;
        if (!memory.read(arguments, after.data(), after.size()) || before != after ||
            !memory.get(component + 0x10, finalEntities) || finalEntities != entities ||
            !memory.get(component + 0x30, finalIndices) || finalIndices != indices ||
            !memory.get(component + 0x18, finalScripts) || finalScripts != count ||
            !memory.get(component + 0x38, finalIndicesCount) || finalIndicesCount != indexCount ||
            !memory.get(row + 0x50, finalEvents) || finalEvents != events ||
            !memory.get(row + 0x58, finalCount) || finalCount != eventCount ||
            !memory.get(row + 8, finalOwner) || finalOwner != owner ||
            !memory.get(event + 0xd0, finalEnabled) || finalEnabled != eventEnabled ||
            !memory.get(event + 0xd1, finalClient) || finalClient != client ||
            !memory.get(indices + size_t(script) * 4, finalCursor) || finalCursor != cursor ||
            encounterExecutionString(memory, namePointer, 128) != name ||
            encounterExecutionString(memory, formatPointer, 8) != format ||
            encounterExecutionString(memory, typesPointer, 1024) != typeNames ||
            encounterExecutionString(memory, targetNamePointer, 512) != targetName ||
            !enemyTelemetryIdentity(memory, base, profile, manager) ||
            !encounterManagedTokenIdentity(memory, base, profile, level, lookup, owner, token)) return {};
        for (size_t i = 0; i < result.arguments.size(); ++i) {
            const auto& argument = result.arguments[i];
            if (argument.kind != "string" && argument.kind != "entity") continue;
            uintptr_t pointer = 0;
            std::memcpy(&pointer, before.data() + i * 24 + 8, sizeof(pointer));
            const auto finalText = argument.kind == "string" ? encounterExecutionString(memory, pointer) :
                encounterExecutionEntity(memory, base, profile, level, lookup, uint32_t(pointer), argument.schema, entityName->offset, stringData->offset);
            if (!finalText || *finalText != argument.text) return {};
        }
        return result;
    }
    return {};
}
