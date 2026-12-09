#pragma once

#include "encounter_inspector_reader.h"
#include "encounter_execution_capture.h"
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <thread>

struct EncounterInspectorCodeGuard { uintptr_t rva; size_t length; uint64_t hash; };
// Retail 1.1: reflected values are interpreted only with their audited consumers.
// verify_encounter_inspector_profile.py checks the image and corrupt-copy rejection.
static constexpr EncounterInspectorCodeGuard encounterInspectorCodeGuards[]{
    {0x100a2c0, 400, 0xb0652aee0f1fd018ull},
    {0x1015a20, 1546, 0xfaaebb0d3314bec3ull},
    {0x10048c0, 327, 0xce24b80f3d31388cull},
    {0x1004f50, 1229, 0x90a1add8f5495777ull},
    {0x1004e80, 142, 0xfbd30209a5b6a84ull},
    {0x1005420, 353, 0xcb8fd94769ce55bbull},
    {0xb9ec30, 49, 0x4edaddbd37ba8e3dull},
    {0xb9e9e0, 374, 0x054e8c9cf22dea0eull},
};
static bool encounterInspectorCodeMatches(const WallMemory& memory, uintptr_t base, const GameProfile& profile) {
    if (profile.timestamp != kProfile11.timestamp || profile.imageSize != kProfile11.imageSize ||
        profile.gameSystemRva != kProfile11.gameSystemRva) return false;
    for (const auto& codeGuard : encounterInspectorCodeGuards) {
        std::array<unsigned char, 2048> bytes{};
        if (codeGuard.length > bytes.size() || !memory.read(base + codeGuard.rva, bytes.data(), codeGuard.length)) return false;
        uint64_t hash = 1469598103934665603ull;
        for (size_t i = 0; i < codeGuard.length; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
        if (hash != codeGuard.hash) return false;
    }
    return true;
}
static std::optional<EncounterInspectorRequest> readEncounterInspectorRequest(const std::filesystem::path& directory, uint64_t now) {
    const uint32_t process = GetCurrentProcessId();
    const auto path = directory / (L"encounter-inspector-" + std::to_wstring(process) + L".request");
    try {
        std::ifstream input(path, std::ios::binary);
        return readEncounterInspectorRequestRecord(input, process, now);
    } catch (const std::filesystem::filesystem_error&) {
        return {};
    }
}
static bool writeEncounterInspector(const EncounterInspectorSnapshot& snapshot, const std::filesystem::path& directory) {
    const auto text = serializeEncounterInspector(snapshot);
    if (directory.empty() || text.empty()) return false;
    try {
        std::filesystem::create_directories(directory);
        auto path = directory / (L"encounter-inspector-" + std::to_wstring(snapshot.request.process) + L".tsv");
        auto temporary = path;
        temporary += L".tmp";
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(text.data(), std::streamsize(text.size()));
        out.close();
        return out && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    } catch (const std::filesystem::filesystem_error&) {
        return false;
    }
}
static bool writeEncounterExecution(const EncounterExecutionSnapshot& snapshot, const std::filesystem::path& directory) {
    const auto text = serializeEncounterExecution(snapshot);
    if (directory.empty() || text.empty()) return false;
    try {
        std::filesystem::create_directories(directory);
        auto path = directory / (L"encounter-execution-" + std::to_wstring(snapshot.request.process) + L".tsv");
        auto temporary = path;
        temporary += L".tmp";
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(text.data(), std::streamsize(text.size()));
        out.close();
        return out && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
    } catch (const std::filesystem::filesystem_error&) {
        return false;
    }
}

// Existing meathook callback owns capture and all metadata API access. A pinned
// process-lifetime worker owns request/file I/O; no game object pointer crosses
// that exchange. Demand expires independently of companion/UI shutdown.
class EncounterInspectorBridge {
    std::mutex exchange;
    std::optional<EncounterInspectorRequest> requested;
    std::shared_ptr<const EncounterInspectorSnapshot> latest;
    std::shared_ptr<const EncounterExecutionSnapshot> latestExecution;
    std::unordered_map<std::string, GraphType> schemas;
    std::unordered_map<std::string, ULONGLONG> retryMetadata;
    const MeathookHudApi* api = nullptr;
    const GameProfile* profile = nullptr;
    bool started = false, registered = false;
    ULONGLONG retryAt = 0, captureAt = 0;
    std::string capturedToken;
    static void callback(void* self) { static_cast<EncounterInspectorBridge*>(self)->onFrame(); }
    void onFrame() {
        if (!labAppAvailable()) return;
        std::optional<EncounterInspectorRequest> request;
        {
            std::lock_guard<std::mutex> lock(exchange);
            request = requested;
        }
        const auto now = encounterEpochMillis();
        if (!request || (now >= request->captured && now - request->captured > 4000) ||
            (request->captured > now && request->captured - now > 1000)) return;
        const auto ticks = GetTickCount64();
        if (request->token == capturedToken && ticks < captureAt) return;
        captureAt = ticks + 100;
        capturedToken = request->token;
        EncounterInspectorSnapshot snapshot;
        std::optional<EncounterExecutionSnapshot> execution;
        snapshot.request = *request;
        snapshot.captured = now;
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        try {
            if (!profile || profile->timestamp != kProfile11.timestamp || profile->imageSize != kProfile11.imageSize) {
                snapshot.phase = "unsupported_profile";
                snapshot.detail = "Encounter command inspection is audited only for retail 1.1.";
            } else if (!encounterInspectorCodeMatches(WallMemory{}, base, *profile)) {
                snapshot.phase = "metadata_unavailable";
                snapshot.detail = "Retail encounter consumer code is modified or unreadable; observation withheld.";
            } else {
                unsigned metadataBudget = 4;
                GraphLookup lookup = [&](const std::string& type) -> const GraphType& {
                    auto found = schemas.find(type);
                    if (found != schemas.end() && found->second.complete) return found->second;
                    if (metadataBudget && (found != schemas.end() || schemas.size() < 256) && ticks >= retryMetadata[type]) {
                        --metadataBudget;
                        schemas[type] = readGraphType(WallMemory{}, reinterpret_cast<uintptr_t>(api->findClass(type.c_str())), type);
                        retryMetadata[type] = ticks + 2000;
                        return schemas[type];
                    }
                    static const GraphType empty;
                    return empty;
                };
                const auto level = readLevelIdentity(WallMemory{}, base, *profile);
                const auto deadline = GetTickCount64() + 3;
                const WallMemory memory;
                std::vector<EncounterExecutionCommandReference> commands;
                EncounterInspectorReader reader(memory, base, *profile, lookup,
                    [deadline] { return GetTickCount64() >= deadline; },
                    [&](uintptr_t object, uintptr_t vtable, int32_t number, const std::string& key, uint64_t lifetime) {
                        commands.push_back({object, vtable, number, key, lifetime});
                    }, [](uintptr_t object) { return encounterExecutionCapture().registrationVersion(object); });
                snapshot = reader.capture(*request, now, level);
                if (snapshot.phase == "live" && !gameplayVisible(WallMemory{}, base, *profile)) snapshot.phase = "paused";
                // Populate missing typed schemas only through the existing
                // bounded game-frame metadata owner, never from a detour.
                encounterExecutionLayout(lookup);
                for (const char* type : {"idTargetSpawnGroup", "idTarget", "idTrigger"}) lookup(type);
                execution = encounterExecutionCapture().capture(snapshot, base, *profile, level, reader.selectedManager(), schemas, commands);
            }
        } catch (...) {
            snapshot.commands.clear();
            snapshot.actors.clear();
            snapshot.phase = "read_error";
            snapshot.detail = "Read-only encounter capture failed.";
        }
        if (!execution) {
            encounterExecutionCapture().suspend();
            EncounterExecutionSnapshot unavailable;
            unavailable.request = snapshot.request;
            unavailable.captured = snapshot.captured;
            unavailable.phase = snapshot.phase;
            unavailable.map = snapshot.map;
            unavailable.world = snapshot.world;
            unavailable.script = snapshot.script;
            unavailable.detail = "Dispatch provenance is unavailable for this observation.";
            execution = std::move(unavailable);
        }
        std::lock_guard<std::mutex> lock(exchange);
        latest = std::make_shared<const EncounterInspectorSnapshot>(std::move(snapshot));
        latestExecution = std::make_shared<const EncounterExecutionSnapshot>(std::move(*execution));
    }
    void run() {
        const auto directory = researchDirectory();
        std::shared_ptr<const EncounterInspectorSnapshot> written;
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            const auto request = labAppAvailable() ? readEncounterInspectorRequest(directory, encounterEpochMillis()) : std::nullopt;
            std::shared_ptr<const EncounterInspectorSnapshot> snapshot;
            std::shared_ptr<const EncounterExecutionSnapshot> execution;
            {
                std::lock_guard<std::mutex> lock(exchange);
                requested = request;
                if (!request) {
                    latest.reset();
                    latestExecution.reset();
                }
                snapshot = latest;
                execution = latestExecution;
            }
            if (!request) {
                encounterExecutionCapture().suspend();
                written.reset();
                continue;
            }
            if (snapshot && snapshot->request.token == request->token && snapshot->request.manager == request->manager &&
                snapshot->request.generation == request->generation) {
                if (snapshot != written && execution && execution->captured == snapshot->captured &&
                    execution->request.token == snapshot->request.token && writeEncounterInspector(*snapshot, directory) &&
                    writeEncounterExecution(*execution, directory)) written = snapshot;
            } else {
                EncounterInspectorSnapshot waiting;
                waiting.request = *request;
                waiting.captured = encounterEpochMillis();
                waiting.detail = "Waiting for the read-only game callback and metadata; no game operation was requested.";
                if (profile && (profile->timestamp != kProfile11.timestamp || profile->imageSize != kProfile11.imageSize)) waiting.phase = "unsupported_profile";
                writeEncounterInspector(waiting, directory);
            }
        }
    }
public:
    void connect() {
        if (!labAppAvailable()) return;
        HMODULE pinned = nullptr;
        if (!started) {
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                reinterpret_cast<LPCWSTR>(&callback), &pinned)) return;
            profile = currentGameProfile();
            started = true;
            std::thread([this] { run(); }).detach();
        }
        if (registered || GetTickCount64() < retryAt) return;
        retryAt = GetTickCount64() + 2000;
        HMODULE module = GetModuleHandleW(L"XINPUT1_3.dll");
        if (!module) return;
        auto getter = reinterpret_cast<const MeathookHudApi* (*)()>(GetProcAddress(module, "mh_api_get"));
        if (!getter) return;
        const auto* candidate = getter();
        MeathookHudApi copy{};
        if (!candidate || !WallMemory{}.get(reinterpret_cast<uintptr_t>(candidate), copy) || !copy.findClass || !copy.registerPreFrame) return;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(getter), &pinned)) return;
        api = candidate;
        registered = true;
        api->registerPreFrame(callback, this);
        note("Encounter inspector: demand-driven read-only callback registered; no game predicates or actor mutations.");
    }
};
static EncounterInspectorBridge& encounterInspector() {
    static auto* bridge = new EncounterInspectorBridge;
    return *bridge;
}
