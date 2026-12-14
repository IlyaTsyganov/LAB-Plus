#include "../src/player_state_serializer.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#if defined(_WINDOWS_) || defined(VK_VERSION_1_0)
#error Serializer observations must be testable without Windows or Vulkan.
#endif

namespace {
using Status = player11::SerializerSample::Status;

void expect(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

using Schemas = std::unordered_map<std::string, GraphType>;

Schemas retailTypes() {
    constexpr auto requests = "idGrowableList < idSaveGameRequestParms , 2 , TAG_IDLIST >";
    constexpr auto local = "idStaticList < idSaveGameRequestParms , 2 , true , TAG_IDLIST >";
    constexpr auto entries = "idStaticList < serializerEntry_t , 11264 , false , TAG_SAVEGAMES >";
    constexpr auto rows = "idStaticList < serializerData_t , 11264 , false , TAG_SAVEGAMES >";
    constexpr auto queue = "saveGameSerializerCompressQueue_t";
    const GraphType list{24, "", {{"num", "int", "", 8, 4}, {"size", "int", "", 12, 4}}, true};
    return {
        {"idGameSystemLocal", {0x9e18, "idGameSystem", {
            {"mapInstance", "idMapInstance_Interface", "*", 0x50, 8},
            {"saveGameSerializer", "idSaveGameSerializer", "*", 0xb0, 8},
            {"pendingSaveGameRequests", requests, "", 0x9c30, 0xf8},
            {"lastGameSaveTime", "idTypesafeTime < long long , gameTimeUnique_t , 999960 >", "", 0x9d30, 8}
        }, true}},
        {requests, {0xf8, local, {}, true}},
        {local, {0xf8, "idList < idSaveGameRequestParms , TAG_IDLIST , false >", {}, true}},
        {"idList < idSaveGameRequestParms , TAG_IDLIST , false >", list},
        {"idSaveGameSerializer", {0x1e4128, "", {
            {"slotSaveData", "serSaveFileData_t", "", 0, 0x1e4090},
            {"jobData", "saveGameSerializerCollectData_t", "", 0x1e40e8, 48},
            {"compressQueue", queue, "*", 0x1e4118, 8}
        }, true}},
        {"serSaveFileData_t", {0x1e4090, "", {
            {"serSaveEntries", entries, "", 0, 0xdc018},
            {"serSaveDataList", rows, "", 0xdc018, 0x108018}
        }, true}},
        {entries, {0xdc018, "idList < serializerEntry_t , TAG_SAVEGAMES , false >", {}, true}},
        {rows, {0x108018, "idList < serializerData_t , TAG_SAVEGAMES , false >", {}, true}},
        {"idList < serializerEntry_t , TAG_SAVEGAMES , false >", list},
        {"idList < serializerData_t , TAG_SAVEGAMES , false >", list},
        {"saveGameSerializerCollectData_t", {48, "", {
            {"serializer", "idSaveGameSerializer", "*", 0, 8},
            {"file", "idFile_SaveGame", "*", 8, 8},
            {"writeDataJob", "jobHandle_t", "", 24, 8},
            {"compressQueue", queue, "*", 40, 8}
        }, true}},
        {"jobHandle_t", {8, "", {{"packed", "unsigned long long", "", 0, 8}}, true}}
    };
}

constexpr uintptr_t root = 0x10000, systemAddress = 0x20000, map = 0x30000, owner = 0x40000;
constexpr uintptr_t job = owner + 0x1e40e8;

// Any read outside the explicit metadata fields fails the test, even on an
// observation that was expected to fail for another reason.
struct Memory {
    std::unordered_map<uintptr_t, uint64_t> values{
        {root, systemAddress}, {systemAddress + 0x50, map}, {systemAddress + 0xb0, owner},
        {systemAddress + 0x9c38, 0}, {systemAddress + 0x9c3c, 2}, {systemAddress + 0x9d30, 5200000},
        {owner + 8, 197}, {owner + 12, 11264}, {owner + 0xdc020, 336}, {owner + 0xdc024, 11264},
        {job, owner}, {job + 8, 0}, {job + 24, 0}, {job + 40, 0}, {owner + 0x1e4118, 0x300000}
    };
    uintptr_t changing = 0, unreadable = 0;
    mutable unsigned hits = 0, reads = 0;

    template<class T>
    bool get(uintptr_t address, T& value) const {
        ++reads;
        const auto it = values.find(address);
        expect(it != values.end(), "unexpected access outside serializer headers");
        if (address == unreadable) return false;
        auto raw = it->second;
        if (address == changing && ++hits == 2) raw += 8;
        std::memcpy(&value, &raw, sizeof(value));
        return true;
    }
};

player11::SerializerSample observe(const Memory& memory, const Schemas& types, bool advance = false) {
    const GraphType missing;
    GraphLookup lookup = [&](const std::string& key) -> const GraphType& {
        auto it = types.find(key);
        return it == types.end() ? missing : it->second;
    };
    unsigned passes = 0;
    return player11::sampleSerializer(memory, root, lookup, map, [&] { return !advance || ++passes == 1; });
}
}

int main() {
    auto types = retailTypes();
    Memory memory;
    auto initial = observe(memory, types);
    expect(initial.status == Status::Observed && initial.registrations == 197 && initial.rows == 336 &&
        initial.pending == 0 && initial.lastSave == 5200000 && initial.jobOwner && initial.queue &&
        !initial.file && !initial.jobNonzero && !initial.jobQueue, "slot metadata with no current file");
    memory.values[job + 8] = 0x500000;
    memory.values[job + 24] = 0x123456789ull;
    memory.values[job + 40] = 0x300000;
    memory.values[systemAddress + 0x9c38] = 1;
    expect(observe(memory, types).describe() == "registrations=197 rows=336 pending=1 lastSave=5200000 "
        "jobOwner=1 file=1 jobNonzero=1 queue=1 jobQueue=1", "no addresses or completion claims");
    for (const auto field : {owner + 8, owner + 0xdc020, job + 8, job + 24, job + 40, systemAddress + 0x50}) {
        auto unstable = memory;
        unstable.changing = field;
        expect(observe(unstable, types).status == Status::Changed, "torn metadata sample");
    }
    expect(observe(memory, types, true).status == Status::Changed, "simulation advanced");
    memory.unreadable = job + 8;
    expect(observe(memory, types).describe() == "unavailable", "read failure cannot imply empty file");
    memory = {};
    memory.values[job] = 0;
    memory.values[owner + 8] = memory.values[owner + 0xdc020] = 0;
    expect(observe(memory, types).status == Status::Observed, "empty slot and unassigned job");
    memory.values[job] = 0x600000;
    expect(observe(memory, types).status == Status::Unavailable, "foreign job owner");
    memory = {};
    memory.values[owner + 0xdc020] = 11265;
    expect(observe(memory, types).status == Status::Unavailable, "invalid slot count");
    memory = {};
    memory.values[systemAddress + 0x50] = 0x700000;
    expect(observe(memory, types).status == Status::Unavailable, "foreign map");
    memory = {};
    types.at("saveGameSerializerCollectData_t").fields[1].offset = 16;
    expect(observe(memory, types).status == Status::Layout && !memory.reads, "foreign file layout");
    types = retailTypes();
    types.erase("idList < serializerEntry_t , TAG_SAVEGAMES , false >");
    expect(observe(memory, types).status == Status::Layout && !memory.reads, "missing list ancestor");
    std::puts("PASS: read-only serializer metadata, ownership, layout, bounds and torn samples.");
}
