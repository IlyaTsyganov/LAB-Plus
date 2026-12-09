#pragma once

// Uses the production Win32 reader with synthetic process memory, not copied
// result DTOs. No retail instructions, assets or live game process are used.
static void checkEncounterInspectorReader() {
    auto* image = static_cast<unsigned char*>(VirtualAlloc(nullptr, 0x7000000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    expect(image != nullptr, "inspector fixture image allocation");
    const uintptr_t base = reinterpret_cast<uintptr_t>(image);
    const auto& profile = kProfile11;
    std::unordered_map<std::string, GraphType> schemas;
    const std::string healthType = "idHealthT < aiHealthComponent_t , AI_HEALTH_MAX , AI_HEALTH_HITPOINTS >";
    const std::string componentType = healthType + "::component_t";
    schemas["idEntity"] = {0x400, "", {{"name", "idStr", "", 0x40, 48}}, true};
    schemas["idStr"] = {48, "", {{"data", "char", "*", 8, 8}}, true};
    schemas["idBloatedEntity"] = {0xb58, "idEntity", {{"thinkFlags", "int", "", 0x628, 4}}, true};
    schemas["idManagedClass"] = {0x28, "", {{"objectNumber", "int", "", 0x10, 4}}, true};
    schemas["idEncounterManager"] = {0xfe0, "idBloatedEntity", {
        {"activeScriptCommands", "idList < idEncounterEvent * , TAG_IDLIST , false >", "", 0xc50, 24},
        {"activeScriptIndex", "int", "", 0xd00, 4},
        {"managedEncounterSpawns", "idList < idEncounterSpawn_t , TAG_IDLIST , false >", "", 0xc38, 24},
        {"adoptedStandAloneAI", "idList < idManagedClassPtr < idAI2 > , TAG_IDLIST , false >", "", 0xeb0, 24}}, true};
    schemas["idEncounterSpawn_t"] = {0x68, "", {{"actor", "idManagedClassPtr < idEntity >", "", 8, 32}}, true};
    for (const char* type : {"idEntity", "idAI2", "idEncounterManager"}) {
        const auto key = std::string("idManagedClassPtr < ") + type + " >";
        schemas[key] = {32, "", {{"spawnId", "idSpawnId", "", 0, 4}, {"serializedSpawnId", "idSpawnId", "", 4, 4}, {"ptr", type, "*", 8, 8}}, true};
    }
    schemas["idEncounterEvent"] = {0x90, "idManagedClass", {{"owner", "idManagedClassPtr < idEncounterManager >", "", 0x38, 32}, {"label", "idStr", "", 0x58, 48}}, true};
    schemas["idEncounterEvent_MaintainAICount"] = {0x120, "idEncounterEvent", {
        {"desiredAiCount", "int", "", 0x90, 4}, {"currentCount", "int", "", 0xc8, 4}, {"maxAIToRespawn", "int", "", 0x94, 4},
        {"disabled", "bool", "", 0xcc, 1}, {"initialized", "bool", "", 0xcd, 1}, {"waitingToRespawn", "bool", "", 0xbc, 1},
        {"trackedActors", "idList < idEncounterSpawn_t , TAG_IDLIST , false >", "", 0xf0, 24}}, true};
    schemas["idEncounterEvent_Wait"] = {0xa8, "idEncounterEvent", {}, true};
    schemas["idEncounterEvent_WaitKillCount"] = {0xb8, "idEncounterEvent_Wait", {{"desiredkillCount", "int", "", 0xac, 4}, {"activeKillCount", "int", "", 0xa8, 4}}, true};
    schemas["idAI2"] = {65536, "idEntity", {{"aiHealth", "idAIHealth", "", 0x1000, 0x100}}, true};
    schemas["idAIHealth"] = {0x100, healthType, {}, true};
    schemas[healthType] = {0x100, "", {{"components", componentType, "[2]", 16, 176}, {"isDead", "bool", "", 0xe8, 1}}, true};
    schemas[componentType] = {88, "", {{"type", "aiHealthComponent_t", "", 0, 4}, {"cur", "float", "", 12, 4}, {"max", "float", "", 4, 4}}, true};
    GraphLookup lookup = [&](const std::string& type) -> const GraphType& {
        const auto found = schemas.find(type);
        static const GraphType empty;
        return found == schemas.end() ? empty : found->second;
    };
    std::vector<unsigned char> system(96), map(profile.mapEntitiesOffset + 16), manager(0x1000), actor(65536), deadActor(65536), physics(0x100), havok(0x210b8);
    struct Entry { uint32_t id, generation; uintptr_t entity, previous, next; };
    std::array<Entry, 3> entries{{{12, 3, reinterpret_cast<uintptr_t>(manager.data()), 0, 0},
        {33, 4, reinterpret_cast<uintptr_t>(actor.data()), 0, 0}, {34, 5, reinterpret_cast<uintptr_t>(deadActor.data()), 0, 0}}};
    std::array<unsigned char, 0x120> maintain{};
    std::array<unsigned char, 0xb8> kill{};
    std::array<uintptr_t, 2> commands{{reinterpret_cast<uintptr_t>(maintain.data()), reinterpret_cast<uintptr_t>(kill.data())}};
    std::array<unsigned char, 0x68 * 2> spawns{};
    std::array<unsigned char, 32> adopted{};
    uint64_t world = 123;
    const char* mapName = "test_map";
    put(image, profile.gameSystemRva, reinterpret_cast<uintptr_t>(system.data()));
    put(system.data(), 0x44, uint32_t(2));
    put(system.data(), 0x50, reinterpret_cast<uintptr_t>(map.data()));
    put(map.data(), 0x20, reinterpret_cast<uintptr_t>(mapName));
    put(map.data(), 0x28, uint32_t(strlen(mapName)));
    put(map.data(), profile.mapPlayerOffset, reinterpret_cast<uintptr_t>(actor.data()));
    put(map.data(), profile.mapEntitiesOffset, reinterpret_cast<uintptr_t>(entries.data()));
    put(map.data(), profile.mapEntitiesOffset + 8, uint32_t(entries.size()));
    put(actor.data(), 0x1d0, reinterpret_cast<uintptr_t>(physics.data()));
    put(physics.data(), 0x80, reinterpret_cast<uintptr_t>(havok.data()));
    put(havok.data(), 0x210b0, reinterpret_cast<uintptr_t>(&world));
    const unsigned char getter[]{0x48, 0x8d, 0x05, 0, 0, 0, 0, 0xc3};
    const char* classes[]{"idEncounterManager", "idAI2", "idEncounterEvent_MaintainAICount", "idEncounterEvent_WaitKillCount"};
    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t vt = 0x200000 + i * 0x100, fn = 0x210000 + i * 0x100, info = 0x220000 + i * 0x100;
        memcpy(image + fn, getter, 8);
        put(image, fn + 3, int32_t(info - fn - 7));
        put(image, vt + 16, base + fn);
        put(image, info, reinterpret_cast<uintptr_t>(classes[i]));
        const uint32_t col = 0x240000 + i * 0x100, descriptor = 0x250000 + i * 0x100;
        put(image, vt - 8, base + col);
        put(image, col, uint32_t(1));
        put(image, col + 12, descriptor);
        put(image, col + 20, col);
        const auto decorated = std::string(".?AV") + classes[i] + "@@";
        memcpy(image + descriptor + 16, decorated.c_str(), decorated.size() + 1);
    }
    put(manager.data(), 0, base + 0x200000);
    put(actor.data(), 0, base + 0x200100);
    put(deadActor.data(), 0, base + 0x200100);
    put(maintain.data(), 0, base + 0x200200);
    put(kill.data(), 0, base + 0x200300);
    put(manager.data(), 0x10, int32_t(10));
    put(actor.data(), 0x10, int32_t(11));
    put(deadActor.data(), 0x10, int32_t(12));
    put(map.data(), 0x1ad0 + 10 * 8, entries[0].entity);
    put(map.data(), 0x21ad0 + 10 * 4, uint32_t(51));
    put(map.data(), 0x1ad0 + 11 * 8, entries[1].entity);
    put(map.data(), 0x21ad0 + 11 * 4, uint32_t(101));
    put(map.data(), 0x1ad0 + 12 * 8, entries[2].entity);
    put(map.data(), 0x21ad0 + 12 * 4, uint32_t(102));
    put(manager.data(), 0x48, reinterpret_cast<uintptr_t>("manager"));
    put(actor.data(), 0x48, reinterpret_cast<uintptr_t>("live"));
    put(deadActor.data(), 0x48, reinterpret_cast<uintptr_t>("dead"));
    put(manager.data(), 0xd00, int32_t(2));
    put(manager.data(), 0xc50, reinterpret_cast<uintptr_t>(commands.data()));
    put(manager.data(), 0xc58, int32_t(2));
    put(manager.data(), 0xc38, reinterpret_cast<uintptr_t>(spawns.data()));
    put(manager.data(), 0xc40, int32_t(2));
    put(manager.data(), 0xeb0, reinterpret_cast<uintptr_t>(adopted.data()));
    put(manager.data(), 0xeb8, int32_t(1));
    for (unsigned i = 0; i < 2; ++i) {
        put(spawns.data(), i * 0x68 + 8, uint32_t(101 + i));
        put(spawns.data(), i * 0x68 + 12, uint32_t(101 + i));
        put(spawns.data(), i * 0x68 + 16, entries[i + 1].entity);
        auto* target = i ? deadActor.data() : actor.data();
        put(target, 0x1000 + 16, int32_t(0));
        put(target, 0x1000 + 16 + 4, 125.f);
        put(target, 0x1000 + 16 + 12, i ? 75.f : 0.f);
        put(target, 0x1000 + 0xe8, uint8_t(i));
    }
    put(adopted.data(), 0, uint32_t(101));
    put(adopted.data(), 4, uint32_t(101));
    put(adopted.data(), 8, entries[1].entity);
    for (auto object : {maintain.data(), kill.data()}) {
        put(object, 0x38, uint32_t(51));
        put(object, 0x3c, uint32_t(51));
        put(object, 0x40, reinterpret_cast<uintptr_t>(manager.data()));
        put(object, 0x60, reinterpret_cast<uintptr_t>("group"));
    }
    put(maintain.data(), 0x10, int32_t(777));
    put(kill.data(), 0x10, int32_t(778));
    put(maintain.data(), 0x90, int32_t(3));
    put(maintain.data(), 0x94, int32_t(10));
    put(maintain.data(), 0xc8, int32_t(8));
    put(maintain.data(), 0xcd, uint8_t(1));
    put(maintain.data(), 0xf0, reinterpret_cast<uintptr_t>(spawns.data()));
    put(maintain.data(), 0xf8, int32_t(2));
    put(kill.data(), 0xa8, int32_t(4));
    put(kill.data(), 0xac, int32_t(5));
    const LevelIdentity level{reinterpret_cast<uintptr_t>(map.data()), world, mapName};
    const EncounterInspectorRequest request{12, 12, 3, 1000, std::string(32, 'a')};
    auto capture = [&] { return EncounterInspectorReader(WallMemory{}, base, profile, lookup).capture(request, 1000, level); };
    auto snapshot = capture();
    expect(snapshot.phase == "live" && snapshot.commands.size() == 2 && snapshot.actors.size() == 5, "production reader observes commands, tracked membership, manager membership and typed adopted AI");
    expect(snapshot.commands[0].target == 3 && snapshot.commands[0].progress == 8 && snapshot.commands[0].budget == 10 && snapshot.commands[0].tracked == 2,
        "target, cumulative respawns, maximum budget and tracked references stay distinct");
    expect(snapshot.commands[1].threshold == "pending" && snapshot.actors[0].state == "alive" && snapshot.actors[0].health == 0 && snapshot.actors[1].state == "dead" && snapshot.actors[1].health == 75,
        "explicit death flag wins over positive/zero HP and kill threshold remains separate");
    put(kill.data(), 0xa8, int32_t(5));
    expect(capture().commands[1].threshold == "met", "read-only native kill counter threshold");
    put(kill.data(), 0x3c, uint32_t(99));
    expect(capture().commands.size() == 1, "unresolved managed owner token cannot publish a command");
    put(kill.data(), 0x3c, uint32_t(51));
    put(spawns.data(), 12, uint32_t(999));
    snapshot = capture();
    expect(snapshot.actors.size() == 3 && snapshot.unavailable > 0, "unresolved actor managed tokens never inherit stale membership");
    put(spawns.data(), 12, uint32_t(101));
    // Both cached link tokens can agree while referring to the previous
    // occupant of a reused address. The independent map token must also match.
    put(map.data(), 0x21ad0 + 11 * 4, uint32_t(999));
    snapshot = capture();
    expect(snapshot.actors.size() == 2 && snapshot.unavailable > 0, "equal stale managed tokens cannot assign a new actor at a reused address to the old encounter");
    put(map.data(), 0x21ad0 + 11 * 4, uint32_t(101));
    put(map.data(), 0x1ad0 + 11 * 8, entries[2].entity);
    expect(capture().actors.size() == 2, "native token match alone cannot authorize a different registry pointer");
    put(map.data(), 0x1ad0 + 11 * 8, entries[1].entity);
    put(map.data(), 0x21ad0 + 10 * 4, uint32_t(999));
    expect(capture().commands.empty(), "equal cached owner tokens cannot borrow a new manager generation");
    put(map.data(), 0x21ad0 + 10 * 4, uint32_t(51));
    ++entries[0].generation;
    expect(capture().phase == "manager_unavailable", "request generation prevents manager-slot reuse");
    --entries[0].generation;
    put(image, 0x240200 + 20, uint32_t(0));
    expect(capture().commands.size() == 1, "forged command RTTI locator rejected");
    put(image, 0x240200 + 20, uint32_t(0x240200));
    schemas["idEncounterEvent_MaintainAICount"].fields[1].type = "float";
    expect(!capture().commands[0].progress, "unknown optional field does not become zero");
    schemas["idEncounterEvent_MaintainAICount"].fields[1].type = "int";
    const auto originalCommandSize = schemas["idEncounterEvent_MaintainAICount"].size;
    schemas["idEncounterEvent_MaintainAICount"].size = 0x80;
    expect(capture().commands.size() == 1, "derived command smaller than its reflected base cannot borrow owner/state fields");
    schemas["idEncounterEvent_MaintainAICount"].size = originalCommandSize;
    bool replaced = false;
    GraphLookup replacePointer = [&](const std::string& type) -> const GraphType& {
        if (!replaced && type == "idEncounterEvent_MaintainAICount") {
            replaced = true;
            commands[0] = commands[1];
        }
        return lookup(type);
    };
    snapshot = EncounterInspectorReader(WallMemory{}, base, profile, replacePointer).capture(request, 1000, level);
    expect(snapshot.phase == "read_error" && snapshot.commands.empty() && snapshot.actors.empty(), "same-size command pointer replacement cannot publish a detached command");
    commands[0] = reinterpret_cast<uintptr_t>(maintain.data());
    unsigned checkpoints = 0;
    snapshot = EncounterInspectorReader(WallMemory{}, base, profile, lookup, [&] { return ++checkpoints >= 4; }).capture(request, 1000, level);
    expect(snapshot.phase == "live" && snapshot.unavailable > 0 && snapshot.detail.find("Capture time budget reached") != std::string::npos &&
        std::none_of(snapshot.actors.begin(), snapshot.actors.end(), [](const auto& observed) { return observed.state == "dead"; }),
        "deterministic soft cancellation publishes only copied partial rows without inventing unseen deaths");
    snapshot = EncounterInspectorReader(WallMemory{}, base, profile, lookup, [] { return true; }).capture(request, 1000, level);
    expect(snapshot.phase == "read_error" && snapshot.actors.empty(), "time-limited map lookup is unavailable, not a confirmed missing manager");
    std::vector<unsigned char> emptyReferences(4096 * 0x68);
    put(maintain.data(), 0xf0, reinterpret_cast<uintptr_t>(emptyReferences.data()));
    put(maintain.data(), 0xf8, int32_t(4096));
    put(manager.data(), 0xc38, reinterpret_cast<uintptr_t>(emptyReferences.data()));
    put(manager.data(), 0xc40, int32_t(4096));
    snapshot = capture();
    expect(snapshot.phase == "live" && snapshot.unavailable > 0 && snapshot.actors.empty() && snapshot.detail.find("Reference visit budget reached") != std::string::npos,
        "invalid/null reference visits share a global bound and never imply encounter completion");
    put(maintain.data(), 0xf0, reinterpret_cast<uintptr_t>(spawns.data()));
    put(maintain.data(), 0xf8, int32_t(2));
    put(manager.data(), 0xc38, reinterpret_cast<uintptr_t>(spawns.data()));
    put(manager.data(), 0xc40, int32_t(2));
    auto unsupported = profile;
    ++unsupported.timestamp;
    expect(EncounterInspectorReader(WallMemory{}, base, unsupported, lookup).capture(request, 1000, level).phase == "unsupported_profile", "unverified patch fails closed");
    put(system.data(), 0x44, uint32_t(1));
    expect(capture().phase == "read_error" && capture().actors.empty(), "loading transition discards old actor rows");
    VirtualFree(image, 0, MEM_RELEASE);
    puts("PASS: production encounter inspector reader, typed membership, explicit death, cumulative counters, stale managed tokens, RTTI, generation and loading boundaries (synthetic memory only).");
}
