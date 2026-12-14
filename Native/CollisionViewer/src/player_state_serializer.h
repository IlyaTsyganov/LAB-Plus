#pragma once

#include "player_state_hud.h"
#include <cstdint>
#include <string>
#include <tuple>

namespace player11 {
// Presence only. The engine may retain a file or clear a handle while another
// job still owns the dependency. No combination of flags authorizes a restore.
struct SerializerSample {
    enum class Status { Unavailable, Layout, Changed, Observed };
    Status status = Status::Unavailable;
    int registrations = 0, rows = 0, pending = 0;
    int64_t lastSave = 0;
    bool jobOwner = false, file = false, jobNonzero = false, queue = false, jobQueue = false;

    std::string describe() const {
        if (status == Status::Layout) return "unavailable(layout)";
        if (status == Status::Changed) return "unavailable(changed)";
        if (status != Status::Observed) return "unavailable";
        return "registrations=" + std::to_string(registrations) + " rows=" + std::to_string(rows) +
            " pending=" + std::to_string(pending) + " lastSave=" + std::to_string(lastSave) +
            " jobOwner=" + std::to_string(jobOwner) + " file=" + std::to_string(file) +
            " jobNonzero=" + std::to_string(jobNonzero) + " queue=" + std::to_string(queue) +
            " jobQueue=" + std::to_string(jobQueue);
    }
};

inline bool serializerLayoutMatches(const GraphLookup& lookup) {
    constexpr auto system = "idGameSystemLocal";
    constexpr auto serializer = "idSaveGameSerializer";
    constexpr auto slot = "serSaveFileData_t";
    constexpr auto job = "saveGameSerializerCollectData_t";
    constexpr auto queue = "saveGameSerializerCompressQueue_t*";
    constexpr auto requests = "idGrowableList < idSaveGameRequestParms , 2 , TAG_IDLIST >";
    constexpr auto local = "idStaticList < idSaveGameRequestParms , 2 , true , TAG_IDLIST >";
    constexpr auto entries = "idStaticList < serializerEntry_t , 11264 , false , TAG_SAVEGAMES >";
    constexpr auto rows = "idStaticList < serializerData_t , 11264 , false , TAG_SAVEGAMES >";
    auto list = [&](const char* type, uint32_t size, const char* parent) {
        const auto& schema = lookup(type);
        return schema.complete && schema.size == size && schema.parent == parent &&
            hudField(lookup, parent, "num", "int", 8, 4) &&
            hudField(lookup, parent, "size", "int", 12, 4);
    };
    return lookup(system).size == 0x9e18 && lookup(serializer).size == 0x1e4128 &&
        lookup(slot).size == 0x1e4090 && lookup(job).size == 0x30 &&
        hudField(lookup, system, "mapInstance", "idMapInstance_Interface*", 0x50, 8) &&
        hudField(lookup, system, "saveGameSerializer", "idSaveGameSerializer*", 0xb0, 8) &&
        hudField(lookup, system, "pendingSaveGameRequests", requests, 0x9c30, 0xf8) &&
        hudField(lookup, system, "lastGameSaveTime", timeType, 0x9d30, 8) &&
        lookup(requests).complete && lookup(requests).size == 0xf8 && lookup(requests).parent == local &&
        list(local, 0xf8, "idList < idSaveGameRequestParms , TAG_IDLIST , false >") &&
        hudField(lookup, serializer, "slotSaveData", slot, 0, 0x1e4090) &&
        hudField(lookup, slot, "serSaveEntries", entries, 0, 0xdc018) &&
        hudField(lookup, slot, "serSaveDataList", rows, 0xdc018, 0x108018) &&
        list(entries, 0xdc018, "idList < serializerEntry_t , TAG_SAVEGAMES , false >") &&
        list(rows, 0x108018, "idList < serializerData_t , TAG_SAVEGAMES , false >") &&
        hudField(lookup, serializer, "jobData", job, 0x1e40e8, 0x30) &&
        hudField(lookup, job, "serializer", "idSaveGameSerializer*", 0, 8) &&
        hudField(lookup, job, "file", "idFile_SaveGame*", 8, 8) &&
        hudField(lookup, job, "writeDataJob", "jobHandle_t", 0x18, 8) &&
        hudField(lookup, "jobHandle_t", "packed", "unsigned long long", 0, 8) &&
        hudField(lookup, job, "compressQueue", queue, 0x28, 8) &&
        hudField(lookup, serializer, "compressQueue", queue, 0x1e4118, 8);
}

// Retail 1.1 game callback only. Read headers through the slot owner, never
// the profile, registration targets, row payloads, files or queue contents.
template<class Memory, class SameFrame>
SerializerSample sampleSerializer(const Memory& memory, uintptr_t systemSlot, const GraphLookup& lookup,
    uintptr_t map, SameFrame sameFrame) {
    using Status = SerializerSample::Status;
    if (!lookup || !serializerLayoutMatches(lookup)) return {Status::Layout};
    auto range = [](uintptr_t address, uintptr_t bytes) {
        return address >= 0x10000 && !(address & 7) && address <= 0x800000000000ull - bytes;
    };
    if (!range(systemSlot, 8) || !range(map, 8) || !sameFrame()) return {};

    // Compare actual borrowed identities before reducing them to booleans.
    struct Headers {
        uintptr_t system = 0, owner = 0, jobOwner = 0, file = 0, queue = 0, jobQueue = 0;
        uint64_t handle = 0;
        int64_t lastSave = 0;
        int entries = 0, entryCapacity = 0, rows = 0, rowCapacity = 0, pending = 0, requestCapacity = 0;

        auto fields() const {
            return std::tie(system, owner, jobOwner, file, queue, jobQueue, handle, lastSave,
                entries, entryCapacity, rows, rowCapacity, pending, requestCapacity);
        }
    };
    auto read = [&](Headers& h) {
        uintptr_t active = 0;
        if (!memory.get(systemSlot, h.system) || !range(h.system, 0x9e18) ||
            !memory.get(h.system + 0x50, active) || active != map ||
            !memory.get(h.system + 0xb0, h.owner) || !range(h.owner, 0x1e4128)) return false;
        const auto jobHeader = h.owner + 0x1e40e8;
        return memory.get(h.system + 0x9c38, h.pending) && memory.get(h.system + 0x9c3c, h.requestCapacity) &&
            h.pending >= 0 && h.pending <= h.requestCapacity && memory.get(h.system + 0x9d30, h.lastSave) &&
            memory.get(h.owner + 8, h.entries) && memory.get(h.owner + 12, h.entryCapacity) &&
            h.entries >= 0 && h.entries <= h.entryCapacity && h.entryCapacity <= 11264 &&
            memory.get(h.owner + 0xdc020, h.rows) && memory.get(h.owner + 0xdc024, h.rowCapacity) &&
            h.rows >= 0 && h.rows <= h.rowCapacity && h.rowCapacity <= 11264 &&
            memory.get(jobHeader, h.jobOwner) && (!h.jobOwner || h.jobOwner == h.owner) &&
            memory.get(jobHeader + 8, h.file) && (!h.file || (h.jobOwner && range(h.file, 8))) &&
            memory.get(jobHeader + 0x18, h.handle) && memory.get(jobHeader + 0x28, h.jobQueue) &&
            (!h.jobQueue || range(h.jobQueue, 8)) && memory.get(h.owner + 0x1e4118, h.queue) &&
            (!h.queue || range(h.queue, 8));
    };
    Headers first, second;
    if (!read(first)) return {};
    uintptr_t check = 0;
    if (!read(second) || first.fields() != second.fields() ||
        !memory.get(first.system + 0xb0, check) || check != first.owner ||
        !memory.get(first.system + 0x50, check) || check != map ||
        !memory.get(systemSlot, check) || check != first.system || !sameFrame()) return {Status::Changed};
    return {Status::Observed, first.entries, first.rows, first.pending, first.lastSave,
        first.jobOwner != 0, first.file != 0, first.handle != 0, first.queue != 0, first.jobQueue != 0};
}
}
