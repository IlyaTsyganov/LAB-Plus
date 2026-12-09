#pragma once

static void checkEncounterExecutionReader() {
    auto* image = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x7000000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    expect(image != nullptr, "execution reader image allocation");
    const uintptr_t base = reinterpret_cast<uintptr_t>(image);
    const auto& profile = kProfile11;
    std::unordered_map<std::string, GraphType> schemas;
    schemas["idManagedClass"] = {0x38, "", {{"objectNumber", "int", "", 0x10, 4}}, true};
    schemas["idEncounterManager"] = {0x1000, "idEntity", {{"encounterComponent", "idComponentEncounterManager", "", 0xd38, 128}}, true};
    schemas["idEncounterEvent"] = {0x90, "idManagedClass", {{"owner", "idManagedClassPtr < idEncounterManager >", "", 0x38, 32}}, true};
    schemas["idComponentTimeLine"] = {0x80, "", {
        {"entityEvents", "idList < idComponentTimeLine::idTimeLineEntity , TAG_IDLIST , false >", "", 0x10, 24},
        {"nextEventIndices", "idList < int , TAG_IDLIST , false >", "", 0x30, 24}}, true};
    schemas["idComponentTimeLine::idTimeLineEntity"] = {0x70, "", {
        {"entity", "idManagedClassPtr < idEntity >", "", 0, 32},
        {"events", "idList < idComponentTimeLine::idTimeLineEvent , TAG_IDLIST , false >", "", 0x50, 24}}, true};
    schemas["idComponentTimeLine::idTimeLineEvent"] = {0xd8, "", {
        {"eventCall", "idEventCallInfo", "", 8, 200}, {"eventEnabled", "bool", "", 0xd0, 1}, {"clientDisabled", "bool", "", 0xd1, 1}}, true};
    schemas["idEventCallInfo"] = {200, "", {
        {"eventDef", "idHandle < short , invalidEvent_t , INVALID_EVENT_HANDLE >", "", 0, 2},
        {"args", "idEventArg", "[8]", 8, 192}}, true};
    schemas["idEventArg"] = {24, "", {{"type", "char", "", 0, 1}, {"value", "idEventArg::anon_2", "", 8, 16}}, true};
    schemas["idEventDef"] = {96, "", {{"name", "char", "*", 0, 8}, {"formatspec", "char", "*", 8, 8},
        {"argTypes", "char", "*", 16, 8}, {"numargs", "int", "", 44, 4}, {"eventnum", "int", "", 52, 4}}, true};
    schemas["idEntity"] = {0x400, "", {{"name", "idStr", "", 0x40, 48}}, true};
    schemas["idStr"] = {48, "", {{"data", "char", "*", 8, 8}}, true};
    GraphLookup lookup = [&](const std::string& type) -> const GraphType& {
        const auto found = schemas.find(type);
        static const GraphType empty;
        return found == schemas.end() ? empty : found->second;
    };
    expect(encounterExecutionLayout(lookup), "production execution metadata proof");
    schemas["idEventCallInfo"].fields.back().ops.clear();
    expect(!encounterExecutionLayout(lookup), "missing fixed eight-argument array contract rejected");
    schemas["idEventCallInfo"].fields.back().ops = "[8]";
    std::vector<unsigned char> map(profile.mapEntitiesOffset + 16), manager(0x1000), system(96);
    struct Entry { uint32_t id, generation; uintptr_t address, previous, next; } entry{12, 3, reinterpret_cast<uintptr_t>(manager.data()), 0, 0};
    const uintptr_t object = entry.address, component = object + 0xd38;
    put(image, profile.gameSystemRva, reinterpret_cast<uintptr_t>(system.data()));
    put(system.data(), 0x50, reinterpret_cast<uintptr_t>(map.data()));
    put(map.data(), profile.mapEntitiesOffset, reinterpret_cast<uintptr_t>(&entry));
    put(map.data(), profile.mapEntitiesOffset + 8, uint32_t(1));
    put(manager.data(), 0x10, int32_t(5));
    put(manager.data(), 0x48, reinterpret_cast<uintptr_t>("manager"));
    put(map.data(), 0x1ad0 + 5 * 8, object);
    put(map.data(), 0x21ad0 + 5 * 4, uint32_t(123));
    std::array<unsigned char, 0x70 * 2> scripts{};
    std::array<int32_t, 2> cursors{{0, 1}};
    std::array<unsigned char, 0xd8 * 2> events{};
    put(manager.data(), 0xd38, base + 0x27774e8);
    put(image, 0x27774e8 + 8, base + 0xf2c1e0);
    put(manager.data(), 0xd38 + 0x10, reinterpret_cast<uintptr_t>(scripts.data()));
    put(manager.data(), 0xd38 + 0x18, int32_t(2));
    put(manager.data(), 0xd38 + 0x30, reinterpret_cast<uintptr_t>(cursors.data()));
    put(manager.data(), 0xd38 + 0x38, int32_t(2));
    put(scripts.data(), 0x70, uint32_t(123));
    put(scripts.data(), 0x74, uint32_t(123));
    put(scripts.data(), 0x78, object);
    put(scripts.data(), 0x70 + 0x50, reinterpret_cast<uintptr_t>(events.data()));
    put(scripts.data(), 0x70 + 0x58, int32_t(2));
    const uintptr_t definition = base + 0x200000;
    put(image, 0x200000, reinterpret_cast<uintptr_t>("waitAIRemaining"));
    put(image, 0x200008, reinterpret_cast<uintptr_t>("iisb"));
    put(image, 0x200010, reinterpret_cast<uintptr_t>("eEncounterSpawnType_t;int;char*;bool;"));
    put(image, 0x20002c, int32_t(4));
    put(image, 0x200034, int32_t(0x570));
    put(events.data(), 0xd8 + 8, int16_t(0x570));
    put(events.data(), 0xd8 + 0xd0, uint8_t(1));
    const uintptr_t arguments = reinterpret_cast<uintptr_t>(events.data()) + 0xd8 + 0x10;
    put(events.data(), 0xd8 + 0x10, uint8_t('i'));
    put(events.data(), 0xd8 + 0x18, uint64_t(8));
    put(events.data(), 0xd8 + 0x28, uint8_t('d'));
    put(events.data(), 0xd8 + 0x30, uint64_t(3));
    put(events.data(), 0xd8 + 0x40, uint8_t('s'));
    put(events.data(), 0xd8 + 0x48, reinterpret_cast<uintptr_t>("group"));
    put(events.data(), 0xd8 + 0x58, uint8_t('d'));
    put(events.data(), 0xd8 + 0x60, uint64_t(0));
    const EntityReference ref{object, reinterpret_cast<uintptr_t>(map.data()), reinterpret_cast<uintptr_t>(&entry), 12, 3, "idEncounterManager"};
    const LevelIdentity level{ref.map, 77, "map"};
    auto read = [&] { return readEncounterExecutionDispatch(WallMemory{}, base, profile, level, lookup, ref, component, object, definition, arguments); };
    auto result = read();
    expect(result && result->script == 1 && result->event == 1 && result->quality == "exact", "exact pointer and live cursor select event, never cursor minus one");
    expect(result->arguments.size() == 4 && result->arguments[0].schema == "eEncounterSpawnType_t" &&
        result->arguments[2].hex == "67726f7570" && result->arguments[3].kind == "bool", "production typed arguments retain enum schema and exact literal bytes");
    cursors[1] = 0;
    expect(!read(), "earlier persistent command cannot be reconstructed from current cursor");
    cursors[1] = 1;
    put(map.data(), 0x21ad0 + 5 * 4, uint32_t(124));
    expect(!read(), "equal stale managed tokens do not prove source owner membership");
    put(map.data(), 0x21ad0 + 5 * 4, uint32_t(123));
    put(events.data(), 0xd8 + 0x40, uint8_t('8'));
    result = read();
    expect(result && result->quality == "unknown" && result->arguments[2].quality == "unknown", "custom union arguments are not executed or fabricated");
    put(events.data(), 0xd8 + 0x40, uint8_t('s'));
    put(events.data(), 0xd8 + 0x48, reinterpret_cast<uintptr_t>("non\nASCII"));
    result = read();
    expect(result && result->quality == "unknown", "sanitized display literals never become exact matching evidence");
    std::vector<unsigned char> spawnGroup(0x800);
    const unsigned char getter[]{0x48, 0x8d, 0x05, 0, 0, 0, 0, 0xc3};
    std::memcpy(image + 0x231000, getter, sizeof(getter));
    put(image, 0x231003, int32_t(0x232000 - 0x231000 - 7));
    put(image, 0x230000 + 16, base + 0x231000);
    put(image, 0x232000, reinterpret_cast<uintptr_t>("idTargetSpawnGroup"));
    put(spawnGroup.data(), 0, base + 0x230000);
    put(spawnGroup.data(), 0x10, int32_t(7));
    put(spawnGroup.data(), 0x48, reinterpret_cast<uintptr_t>("spawn_group"));
    put(map.data(), 0x1ad0 + 7 * 8, reinterpret_cast<uintptr_t>(spawnGroup.data()));
    put(map.data(), 0x21ad0 + 7 * 4, uint32_t(456));
    schemas["idTargetSpawnGroup"] = {0x800, "idEntity", {}, true};
    schemas["idPhysics"] = {0x100, "", {}, true};
    put(image, 0x200008, reinterpret_cast<uintptr_t>("iieb"));
    put(image, 0x200010, reinterpret_cast<uintptr_t>("eEncounterSpawnType_t;int;idEntity*;bool;"));
    put(events.data(), 0xd8 + 0x40, uint8_t('e'));
    put(events.data(), 0xd8 + 0x48, uint64_t(456));
    expect(readEntityClass(WallMemory{}, base + 0x230000, base, profile) == "idTargetSpawnGroup", "execution entity argument runtime class getter proof");
    expect(encounterExecutionDerived("idTargetSpawnGroup", "idEntity", lookup), "execution entity argument reflected ancestry proof");
    expect(encounterManagedTokenIdentity(WallMemory{}, base, profile, level, lookup, reinterpret_cast<uintptr_t>(spawnGroup.data()), 456),
        "execution entity argument independent token and pointer proof");
    const auto directEntity = encounterExecutionEntity(WallMemory{}, base, profile, level, lookup, 456, "idEntity*", 0x40, 8);
    expect(directEntity && *directEntity == "spawn_group", "execution entity argument current named reference proof");
    result = read();
    expect(result && result->quality == "exact" && result->arguments[2].kind == "entity" && result->arguments[2].text == "spawn_group",
        "declared base entity pointer accepts reflected derived spawn-group identity");
    put(image, 0x232000, reinterpret_cast<uintptr_t>("idPhysics"));
    result = read();
    expect(result && result->quality == "unknown", "unrelated managed class is never cast to an entity argument");
    put(image, 0x232000, reinterpret_cast<uintptr_t>("idTargetSpawnGroup"));
    unsigned entityReads = 0;
    GraphLookup renamed = [&](const std::string& type) -> const GraphType& {
        if (type == "idTargetSpawnGroup" && ++entityReads == 2) put(spawnGroup.data(), 0x48, reinterpret_cast<uintptr_t>("changed_name"));
        return lookup(type);
    };
    expect(!readEncounterExecutionDispatch(WallMemory{}, base, profile, level, renamed, ref, component, object, definition, arguments),
        "entity name changed between argument copy and final validation withdraws exact source binding");
    entry.generation = 4;
    expect(!read(), "reused manager slot generation invalidates captured dispatch");
    std::puts("PASS: exact loaded dispatch pointer/cursor, typed args, enum schemas, stale owner tokens, unsupported literals and generation boundaries (synthetic memory only).");
    VirtualFree(image, 0, MEM_RELEASE);
}
