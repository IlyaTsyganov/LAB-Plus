#pragma once

#include "enemy_telemetry.h"
#include <optional>

// Retail 1.1 B9EC30 / B9E9E0: objectNumber indexes independent current-token
// and pointer tables. Callers must first validate those consumer fingerprints.
static bool encounterManagedTokenIdentity(const WallMemory& memory, uintptr_t base,
    const GameProfile& profile, const LevelIdentity& level, const GraphLookup& lookup,
    uintptr_t object, uint32_t expectedToken) {
    if (!level || expectedToken == 0x1fffffe || expectedToken == 0x1fffffd) return false;
    const auto& schema = lookup("idManagedClass");
    const auto* field = enemyTelemetryField(schema, "objectNumber");
    int32_t index = -1;
    if (!schema.complete || !field || field->type != "int" || !field->ops.empty() ||
        field->size != 4 || uint64_t(field->offset) + 4 > schema.size ||
        !memory.get(object + field->offset, index) || index < 0 || index >= 0x3ffe) return false;
    uintptr_t system = 0, currentMap = 0, mapped = 0, finalMapped = 0, finalMap = 0;
    uint32_t token = 0, finalToken = 0;
    const auto tokenAddress = level.map + 0x21ad0 + uint64_t(index) * 4;
    const auto pointerAddress = level.map + 0x1ad0 + uint64_t(index) * 8;
    if (!memory.get(base + profile.gameSystemRva, system) || !memory.get(system + 0x50, currentMap) || currentMap != level.map ||
        !memory.get(tokenAddress, token) || token != expectedToken || !memory.get(pointerAddress, mapped) || mapped != object) return false;
    int32_t finalIndex = -1;
    return memory.get(object + field->offset, finalIndex) && finalIndex == index &&
        memory.get(tokenAddress, finalToken) && finalToken == expectedToken &&
        memory.get(pointerAddress, finalMapped) && finalMapped == object &&
        memory.get(system + 0x50, finalMap) && finalMap == level.map;
}

// For a scene-identified entity without a borrowed managed-pointer token, obtain
// its current token, then prove the independent native pointer table binding.
static std::optional<uint32_t> encounterCurrentManagedToken(const WallMemory& memory, uintptr_t base,
    const GameProfile& profile, const LevelIdentity& level, const GraphLookup& lookup, uintptr_t object) {
    const auto& schema = lookup("idManagedClass");
    const auto* field = enemyTelemetryField(schema, "objectNumber");
    int32_t index = -1;
    uint32_t token = 0;
    if (!level || !schema.complete || !field || field->type != "int" || !field->ops.empty() || field->size != 4 ||
        uint64_t(field->offset) + 4 > schema.size || !memory.get(object + field->offset, index) || index < 0 || index >= 0x3ffe ||
        !memory.get(level.map + 0x21ad0 + uint64_t(index) * 4, token) ||
        !encounterManagedTokenIdentity(memory, base, profile, level, lookup, object, token)) return {};
    return token;
}
