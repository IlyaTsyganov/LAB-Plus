#pragma once
#include "../src/encounter_highlight_reader.h"

static void checkEncounterHighlightReader() {
    auto* image = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x7000000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    expect(image != nullptr, "highlight synthetic image allocation");
    const auto base = reinterpret_cast<uintptr_t>(image);
    const auto& profile = kProfile11;
    std::unordered_map<std::string, GraphType> schemas;
    schemas["idManagedClass"] = {0x28, "", {{"objectNumber", "int", "", 0x10, 4}}, true};
    schemas["idEntity"] = {0x400, "idManagedClass", {{"name", "idStr", "", 0x40, 48}, {"physics", "idPhysics", "*", 0x1d0, 8}}, true};
    schemas["idStr"] = {48, "", {{"data", "char", "*", 8, 8}}, true};
    schemas["idPhysics"] = {0x80, "", {{"mapInstance", "idMapInstance", "*", 0x70, 8}}, true};
    schemas["idHavokPhysics_Base"] = {0x208, "idPhysics", {{"bodyBoundsWorld", "idBounds", "", 0xe0, 24}}, true};
    const std::string managed = "idManagedClassPtr < idEncounterTrigger_Commit >";
    schemas[managed] = {32, "", {{"spawnId", "idSpawnId", "", 0, 4}, {"serializedSpawnId", "idSpawnId", "", 4, 4}, {"ptr", "idEncounterTrigger_Commit", "*", 8, 8}}, true};
    schemas["idEncounterManager"] = {0xfe0, "idEntity", {{"commitTriggers", "idList < " + managed + " , TAG_IDLIST , false >", "", 0xdd0, 24}}, true};
    schemas["idEncounterTrigger_Commit"] = {0x1000, "idEntity", {}, true};
    GraphLookup lookup = [&](const std::string& name) -> const GraphType& {
        static const GraphType missing;
        const auto found = schemas.find(name);
        return found == schemas.end() ? missing : found->second;
    };
    std::vector<unsigned char> system(96), map(std::max<size_t>(profile.mapEntitiesOffset + 16, 0x40000)), manager(0x1000), trigger(0x1000), physics(0x208), havok(0x210b8);
    struct Entry { uint32_t id, generation; uintptr_t entity, previous, next; };
    std::array<Entry, 2> entries{{{8, 3, reinterpret_cast<uintptr_t>(manager.data()), 0, 0}, {9, 4, reinterpret_cast<uintptr_t>(trigger.data()), 0, 0}}};
    std::array<unsigned char, 32> association{};
    uint64_t world = 200;
    const char* mapName = "highlight_map";
    put(image, profile.gameSystemRva, reinterpret_cast<uintptr_t>(system.data()));
    put(system.data(), 0x44, uint32_t(2)); put(system.data(), 0x50, reinterpret_cast<uintptr_t>(map.data()));
    put(map.data(), 0x20, reinterpret_cast<uintptr_t>(mapName)); put(map.data(), 0x28, uint32_t(strlen(mapName)));
    put(map.data(), profile.mapPlayerOffset, entries[1].entity);
    put(map.data(), profile.mapEntitiesOffset, reinterpret_cast<uintptr_t>(entries.data())); put(map.data(), profile.mapEntitiesOffset + 8, uint32_t(2));
    put(trigger.data(), 0x1d0, reinterpret_cast<uintptr_t>(physics.data())); put(physics.data(), 0x70, reinterpret_cast<uintptr_t>(map.data()));
    put(physics.data(), 0x80, reinterpret_cast<uintptr_t>(havok.data())); put(havok.data(), 0x210b0, reinterpret_cast<uintptr_t>(&world));
    const float box[]{-1,-2,-3,1,2,3}; memcpy(physics.data() + 0xe0, box, 24);
    const char* classes[]{"idEncounterManager", "idEncounterTrigger_Commit", "idHavokPhysics_Base"};
    for (unsigned i = 0; i < 3; ++i) {
        const uint32_t vt = 0x200000 + i * 0x100, fn = 0x210000 + i * 0x100, info = 0x220000 + i * 0x100;
        const unsigned char getter[]{0x48,0x8d,0x05,0,0,0,0,0xc3}; memcpy(image + fn, getter, 8);
        put(image, fn + 3, int32_t(info - fn - 7)); put(image, vt + 16, base + fn); put(image, info, reinterpret_cast<uintptr_t>(classes[i]));
    }
    put(manager.data(), 0, base + 0x200000); put(trigger.data(), 0, base + 0x200100); put(physics.data(), 0, base + 0x200200);
    put(manager.data(), 0x10, int32_t(10)); put(trigger.data(), 0x10, int32_t(11));
    put(map.data(), 0x1ad0 + 10 * 8, entries[0].entity); put(map.data(), 0x21ad0 + 10 * 4, uint32_t(51));
    put(map.data(), 0x1ad0 + 11 * 8, entries[1].entity); put(map.data(), 0x21ad0 + 11 * 4, uint32_t(101));
    put(manager.data(), 0xdd0, reinterpret_cast<uintptr_t>(association.data())); put(manager.data(), 0xdd8, int32_t(1));
    put(association.data(), 0, uint32_t(101)); put(association.data(), 4, uint32_t(101)); put(association.data(), 8, entries[1].entity);
    put(trigger.data(), 0x48, reinterpret_cast<uintptr_t>("commit_volume"));
    const LevelIdentity level{reinterpret_cast<uintptr_t>(map.data()), world, mapName};
    EncounterHighlightRequest request{12, 8, 3, 9, 4, 1000, 1, std::string(32,'a'), "pin", mapName, std::to_string(level.map) + ":200", classes[1]};
    auto capture = [&] { return EncounterHighlightReader(WallMemory{}, base, profile, lookup).capture(request, 1000, level, true); };
    auto result = capture();
    expect(result.status == "ready" && result.geometry == "bounds" && result.triggers.size() == 1 && result.target.id == 9, "validated live manager association resolves one independent selected bounds target");
    put(map.data(), 0x1ad0 + 10 * 8, entries[1].entity);
    expect(capture().status != "ready", "manager scene identity alone cannot authorize a different native registry pointer");
    put(map.data(), 0x1ad0 + 10 * 8, entries[0].entity);
    put(map.data(), 0x21ad0 + 10 * 4, uint32_t(0x1fffffd));
    expect(capture().status != "ready", "reserved native manager tokens are unavailable");
    put(map.data(), 0x21ad0 + 10 * 4, uint32_t(51));
    bool changedManager = false;
    GraphLookup changingManager = [&](const std::string& name) -> const GraphType& {
        if (!changedManager && name == "idEncounterTrigger_Commit") { changedManager = true; put(map.data(), 0x21ad0 + 10 * 4, uint32_t(52)); }
        return lookup(name);
    };
    result = EncounterHighlightReader(WallMemory{}, base, profile, changingManager).capture(request, 1000, level, true);
    expect(result.status != "ready" && result.triggers.empty(), "manager token changes during capture withdraw all associations");
    put(map.data(), 0x21ad0 + 10 * 4, uint32_t(51));
    request.mode = "inspect"; expect(capture().status == "inspected" && capture().geometry == "none", "discovery never acquires the render lease"); request.mode = "pin";
    put(map.data(), 0x21ad0 + 11 * 4, uint32_t(999)); expect(capture().status != "ready", "equal stale managed tokens cannot highlight a reused address"); put(map.data(), 0x21ad0 + 11 * 4, uint32_t(101));
    ++entries[1].generation; expect(capture().status != "ready", "scene id/generation is separate from the managed spawn token"); --entries[1].generation;
    put(manager.data(), 0xdd8, int32_t(0)); expect(capture().status != "ready", "source declaration identity without live manager membership never highlights"); put(manager.data(), 0xdd8, int32_t(1));
    put(trigger.data(), 0xa4, uint8_t(1)); expect(capture().status != "ready", "removed trigger cannot retain the outline"); put(trigger.data(), 0xa4, uint8_t(0));
    put(physics.data(), 0xec, -1.f); expect(capture().geometry == "none", "zero extent bounds remain explicitly unavailable"); put(physics.data(), 0xec, 1.f);
    request.world = "1:2"; expect(capture().status == "loading", "world changes invalidate the selected target");
    VirtualFree(image, 0, MEM_RELEASE);
    puts("PASS: encounter selected-trigger reader, native association, independent tokens, world and bounds (synthetic memory only).");
}
