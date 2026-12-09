#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct EncounterExecutionEnumValue {
    std::string type;
    std::string symbol;
    uint64_t value = 0;
    std::string quality = "exact";
};

struct EncounterExecutionEnumSymbol {
    const char* name;
    uint64_t value;
};

// Retail 1.1 reflected enum records, independently checked by
// Tools/PatchAudit/verify_encounter_execution_enums.py. These values are not
// accepted on their own: the current image's record, relocated table and every
// symbol/value must still match. No external API or engine predicate is called.
static constexpr EncounterExecutionEnumSymbol encounterSpawnSymbols[]{
    {"ENCOUNTER_SPAWN_INVALID", 0},
    {"ENCOUNTER_SPAWN_ZOMBIE_TIER_1", 1},
    {"ENCOUNTER_SPAWN_ZOMBIE_TIER_3", 2},
    {"ENCOUNTER_SPAWN_ZOMBIE_MAYKR", 4},
    {"ENCOUNTER_SPAWN_IMP", 8},
    {"ENCOUNTER_SPAWN_GARGOYLE", 16},
    {"ENCOUNTER_SPAWN_PROWLER", 32},
    {"ENCOUNTER_SPAWN_HELL_SOLDIER", 64},
    {"ENCOUNTER_SPAWN_SHOTGUN_SOLDIER", 128},
    {"ENCOUNTER_SPAWN_CARCASS", 256},
    {"ENCOUNTER_SPAWN_LOST_SOUL", 512},
    {"ENCOUNTER_DO_NOT_USE_MAX_COMMON", 512},
    {"ENCOUNTER_SPAWN_HELL_KNIGHT", 1024},
    {"ENCOUNTER_SPAWN_DREAD_KNIGHT", 2048},
    {"ENCOUNTER_SPAWN_PINKY", 4096},
    {"ENCOUNTER_SPAWN_SPECTRE", 8192},
    {"ENCOUNTER_SPAWN_CACODEMON", 16384},
    {"ENCOUNTER_SPAWN_PAIN_ELEMENTAL", 32768},
    {"ENCOUNTER_SPAWN_MANCUBUS", 65536},
    {"ENCOUNTER_SPAWN_CYBER_MANCUBUS", 131072},
    {"ENCOUNTER_SPAWN_ARACHNOTRON", 262144},
    {"ENCOUNTER_SPAWN_REVENANT", 524288},
    {"ENCOUNTER_SPAWN_WHIPLASH", 1048576},
    {"ENCOUNTER_DO_NOT_USE_MAX_HEAVY", 1048576},
    {"ENCOUNTER_SPAWN_DOOM_HUNTER", 2097152},
    {"ENCOUNTER_SPAWN_MARAUDER", 4194304},
    {"ENCOUNTER_SPAWN_BARON", 8388608},
    {"ENCOUNTER_SPAWN_ARCHVILE", 16777216},
    {"ENCOUNTER_SPAWN_TYRANT", 33554432},
    {"ENCOUNTER_DO_NOT_USE_MAX_SUPER", 33554432},
    {"ENCOUNTER_SPAWN_GLADIATOR", 67108864},
    {"ENCOUNTER_SPAWN_ICON_OF_SIN", 134217728},
    {"ENCOUNTER_SPAWN_MAYKR_ANGEL", 268435456},
    {"ENCOUNTER_DO_NOT_USE_AMBIENT", 33554432},
    {"ENCOUNTER_SPAWN_CUEBALL", 536870912},
    {"ENCOUNTER_SPAWN_BUFF_POD", 1073741824},
    {"ENCOUNTER_SPAWN_TENTACLE", 2147483648ULL},
    {"ENCOUNTER_SPAWN_ANY", 4294967296ULL},
    {"ENCOUNTER_SPAWN_UNUSED", 9223372036854775808ULL}
};

static constexpr EncounterExecutionEnumSymbol encounterLogicSymbols[]{
    {"ENCOUNTER_LOGICAL_OP_AND", 0},
    {"ENCOUNTER_LOGICAL_OP_OR", 1},
    {"ENCOUNTER_LOGICAL_OP_MAX", 2}
};

static constexpr EncounterExecutionEnumSymbol encounterEventFlagSymbols[]{
    {"ENCOUNTER_EVENT_FLAG_PRE_COMBAT", 0},
    {"ENCOUNTER_EVENT_FLAG_COMMIT", 1},
    {"ENCOUNTER_EVENT_FLAG_EXIT", 2},
    {"ENCOUNTER_EVENT_FLAG_AI_AWARE_OF_PLAYER", 3},
    {"ENCOUNTER_EVENT_FLAG_USER_EVENT", 4},
    {"ENCOUNTER_EVENT_FLAG_COUNT", 5}
};

static constexpr EncounterExecutionEnumSymbol encounterEmotionSymbols[]{
    {"EMOTION_MIN", 0},
    {"EMOTION_TERRIFIED", 1},
    {"EMOTION_FEAR", 2},
    {"EMOTION_WARY", 3},
    {"EMOTION_DESTROY_AT_ALL_COSTS", 4},
    {"EMOTION_DESTROY_PRIORITY", 5},
    {"EMOTION_DESTROY", 6},
    {"EMOTION_HATE", 7},
    {"EMOTION_ANGER", 8},
    {"EMOTION_DISLIKE", 9},
    {"EMOTION_ANNOYED", 10},
    {"EMOTION_NEUTRAL", 11},
    {"EMOTION_FRIENDLY", 12},
    {"EMOTION_SQUADMATE", 13},
    {"EMOTION_PARTNER", 14},
    {"EMOTION_MAX", 15}
};

template<class Memory>
static bool encounterExecutionEnumText(const Memory& memory, uintptr_t address, const char* expected) {
    if (!address) return false;
    for (size_t index = 0; index < 96; ++index) {
        char actual = 0;
        if (!memory.get(address + index, actual) || actual != expected[index]) return false;
        if (!actual) return true;
    }
    return false;
}

template<class Memory, size_t Count>
static void appendEncounterExecutionEnum(const Memory& memory, uintptr_t base, uintptr_t recordRva,
    uintptr_t tableRva, const char* name, uint64_t recordFlags, uint32_t typeTag,
    const EncounterExecutionEnumSymbol (&symbols)[Count], std::vector<EncounterExecutionEnumValue>& output) {
    uintptr_t actualName = 0, table = 0;
    uint64_t flags = 0;
    uint32_t actualTag = 0, count = 0;
    const auto record = base + recordRva;
    if (!memory.get(record, actualName) || !encounterExecutionEnumText(memory, actualName, name) ||
        !memory.get(record + 8, flags) || flags != recordFlags ||
        !memory.get(record + 16, actualTag) || actualTag != typeTag ||
        !memory.get(record + 20, count) || count != Count ||
        !memory.get(record + 24, table) || table != base + tableRva) return;
    // Publish a type only as one fully validated set. Partial enum maps could
    // incorrectly turn an unknown authored flag expression into an exact match.
    std::vector<EncounterExecutionEnumValue> values;
    values.reserve(Count);
    for (size_t index = 0; index < Count; ++index) {
        uintptr_t symbol = 0;
        uint64_t value = 0;
        if (!memory.get(table + index * 16, symbol) ||
            !encounterExecutionEnumText(memory, symbol, symbols[index].name) ||
            !memory.get(table + index * 16 + 8, value) || value != symbols[index].value) return;
        values.push_back({name, symbols[index].name, value, "exact"});
    }
    output.insert(output.end(), values.begin(), values.end());
}

template<class Memory>
static std::vector<EncounterExecutionEnumValue> encounterExecutionEnums(const Memory& memory, uintptr_t base) {
    std::vector<EncounterExecutionEnumValue> values;
    appendEncounterExecutionEnum(memory, base, 0x3A29228, 0x3A3B780,
        "eEncounterSpawnType_t", 0x80000, 7, encounterSpawnSymbols, values);
    appendEncounterExecutionEnum(memory, base, 0x3A2CAB8, 0x3A33940,
        "encounterLogicOperator_t", 0x70000, 4, encounterLogicSymbols, values);
    appendEncounterExecutionEnum(memory, base, 0x3A29250, 0x3A3CC20,
        "eEncounterEventFlags_t", 0x70000, 4, encounterEventFlagSymbols, values);
    appendEncounterExecutionEnum(memory, base, 0x3A25060, 0x3A4ABF0,
        "socialEmotion_t", 0x0, 4, encounterEmotionSymbols, values);
    return values;
}
