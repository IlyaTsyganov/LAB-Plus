#pragma once

#include "ai_freeze_cvar_gate.h"
#include "reflection_schema.h"
#include "game_timers.h"
#include "game_ui.h"
#include <array>
#include <atomic>
#include <sstream>

struct AiFreezeCodeGuard { uintptr_t rva; size_t length; uint64_t hash; };
// Exact retail 1.1 SHA/profile in verify_ai_freeze_profile.py. The engine's
// own AI Think/physics consumers and normal cvar setter are audited separately.
static constexpr AiFreezeCodeGuard aiFreezeCodeGuards[]{
    {0x1ea4a0, 73, 0xc5ad5866bd0cfd49ull},
    {0xbc77a0, 427, 0xc02d4a525f63fc52ull},
    {0xc72800, 818, 0x111aaf5d7687040bull},
    {0x1ea220, 73, 0x20ab126f8df6b9dcull},
    {0xbcc310, 63, 0x2709e8783e97c4b3ull},
    {0x417e50, 233, 0x7ecb72600f532611ull},
    {0x4191d0, 48, 0xc447919fd90e5904ull},
    {0x339d90, 5, 0x854808ed4651ececull},
    {0x339b10, 340, 0xb135f93e8511c630ull},
};
static bool aiFreezeProfile(const GameProfile& profile) {
    return profile.timestamp == kProfile11.timestamp && profile.imageSize == kProfile11.imageSize &&
        profile.gameSystemRva == kProfile11.gameSystemRva;
}
static bool aiFreezeCodeMatches(const WallMemory& memory, uintptr_t base, const GameProfile& profile, std::string* failure = nullptr) {
    if (failure) failure->clear();
    if (!aiFreezeProfile(profile)) {
        if (failure) *failure = std::string("Unsupported game version: ") + profile.name + "; AI freeze is audited only for retail 1.1.";
        return false;
    }
    for (const auto& codeGuard : aiFreezeCodeGuards) {
        std::array<unsigned char, 1024> bytes{};
        uint64_t hash = 1469598103934665603ull;
        if (codeGuard.length <= bytes.size() && memory.read(base + codeGuard.rva, bytes.data(), codeGuard.length)) {
            for (size_t i = 0; i < codeGuard.length; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
            if (hash == codeGuard.hash) continue;
        }
        if (failure) {
            std::ostringstream text;
            text << "AI gate code unreadable or modified at RVA 0x" << std::hex << codeGuard.rva << "; acquisition withheld.";
            *failure = text.str();
        }
        return false;
    }
    return true;
}
// Snapshot the engine-owned static idCVar objects through the existing public
// value ABI. Cvar storage is never written directly by this feature.
static std::optional<AiFreezeCvarValue> readAiFreezeCvarValue(const WallMemory& memory, uintptr_t base,
    const GameProfile& profile, const LabCvarSystem& system, const char* name, uintptr_t variable = 0) {
    if (!aiFreezeProfile(profile) || !system) return {};
    uintptr_t rva = !strcmp(name, "ai_enablePhysics") ? 0x612f4d0 : !strcmp(name, "ai_enable") ? 0x612f450 : 0;
    if (!rva) return {};
    AiFreezeCvarValue result;
    result.system = system.object;
    result.variable = variable ? variable : base + rva;
    uintptr_t staticData = 0, afterStaticData = 0;
    // RegisterStaticVar shares canonical.data with duplicate static declarations.
    // The consumer and Find result may be different objects but must share the
    // exact current data block, not merely a matching name or numeric value.
    if (!memory.get(base + rva, staticData) || !staticData) return {};
    uintptr_t after = 0;
    int afterNumber = -1;
    std::string afterText;
    if (!memory.get(result.variable, result.data) || !result.data ||
        !readLabCvarValue(memory, result.variable, name, result.number, result.text) || !result.known() ||
        !memory.get(result.variable, after) || after != result.data ||
        !readLabCvarValue(memory, result.variable, name, afterNumber, afterText) ||
        afterNumber != result.number || afterText != result.text ||
        !memory.get(base + rva, afterStaticData) || afterStaticData != staticData) return {};
    result.bindingSupported = result.data == staticData;
    return result;
}
static bool aiFreezeCvarCodeMatches(const WallMemory& memory, uintptr_t base, const GameProfile& profile) {
    if (!aiFreezeProfile(profile)) return false;
    // Release must not depend on unrelated actor/animation code or a loaded map.
    for (const auto& codeGuard : aiFreezeCodeGuards) {
        if (codeGuard.rva != 0x417e50 && codeGuard.rva != 0x4191d0 && codeGuard.rva != 0x339d90 && codeGuard.rva != 0x339b10 &&
            codeGuard.rva != 0x1ea220 && codeGuard.rva != 0x1ea4a0) continue;
        std::array<unsigned char, 1024> bytes{};
        if (codeGuard.length > bytes.size() || !memory.read(base + codeGuard.rva, bytes.data(), codeGuard.length)) return false;
        uint64_t hash = 1469598103934665603ull;
        for (size_t i = 0; i < codeGuard.length; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
        if (hash != codeGuard.hash) return false;
    }
    return true;
}
static LabCvarSystem aiFreezeCvarSystem(const MeathookHudApi& api, uintptr_t base, const GameProfile& profile) {
    if (!api.executeCommand) return {};
    const WallMemory memory;
    auto command = resolveLabCommandSystem(memory, reinterpret_cast<uintptr_t>(api.executeCommand), base, profile);
    if (!command) return {};
    auto system = resolveLabCvarSystem(memory, command, base, profile);
    uintptr_t vtable = 0, find = 0, set = 0;
    if (!system || !memory.get(system.object, vtable) || vtable != base + 0x25ffdd0 ||
        !memory.get(vtable + 0x20, find) || find != base + 0x417e50 ||
        !memory.get(vtable + 0x38, set) || set != base + 0x4191d0) return {};
    return system;
}
static bool deliverAiFreezeCvarValue(const WallMemory& memory, uintptr_t base, const GameProfile& profile,
    const LabCvarSystem& system, const LabCvarFactory& factory, const char* name,
    const AiFreezeCvarValue& expected, const char* text) {
    if (!factory || !system || (strcmp(text, "0") && strcmp(text, "1"))) return false;
    auto backend = nativeLabCvarBackend(system, factory);
    if (backend.find(name) != expected.variable) return false;
    auto before = readAiFreezeCvarValue(memory, base, profile, system, name, expected.variable);
    if (!before || !before->bindingSupported || !before->sameIdentity(expected) || !before->sameValue(expected)) return false;
    backend.write(name, text);
    return true; // Void native setter delivery, not proof of the resulting value.
}
class AiFreezeBridge {
    AiFreezeCvarGate gate{{"ai_enable", "ai_enablePhysics"}};
    AiFreezeGameClockGate clockGate;
    LevelIdentity enabledLevel;
    std::atomic<int> queuedRequest{-1};
    std::atomic<bool> queryRequested{false};
    std::string published;
    ULONGLONG pollAt = 0;
    bool metadataValid = false, gameplayAcquisitionAllowed = false;

    AiFreezeCvarOperations operations(const MeathookHudApi& api, uintptr_t base, const GameProfile& profile) {
        return {
            [&api, base, &profile](const char* name) -> std::optional<AiFreezeCvarValue> {
                const WallMemory memory;
                if (!aiFreezeCvarCodeMatches(memory, base, profile)) return {};
                auto system = aiFreezeCvarSystem(api, base, profile);
                if (!system) return {};
                using Find = void* (*)(void*, const char*);
                auto binding = reinterpret_cast<uintptr_t>(reinterpret_cast<Find>(system.find)(reinterpret_cast<void*>(system.object), name));
                if (!binding) return {};
                return readAiFreezeCvarValue(memory, base, profile, system, name, binding);
            },
            [this, &api, base, &profile](const char* name, const AiFreezeCvarValue& expected, const char* text) {
                const WallMemory memory;
                if (!strcmp(text, "0") && (!gameplayAcquisitionAllowed || !gameplayVisible(memory, base, profile))) return false;
                if (!aiFreezeCvarCodeMatches(memory, base, profile)) return false;
                auto system = aiFreezeCvarSystem(api, base, profile);
                const auto* abi = labCvarAbiProfile(profile);
                if (!system || !abi) return false;
                // Only SetString is used. Constructor/registration are never
                // called and no new cvar or persistent setting is created.
                LabCvarFactory factory{base + abi->construct, base + abi->registerVariable, base + abi->setString};
                return deliverAiFreezeCvarValue(memory, base, profile, system, factory, name, expected, text);
            }
        };
    }
    std::string describeValues(const AiFreezeCvarOperations& backend) const {
        std::string status;
        for (const char* name : {"ai_enable", "ai_enablePhysics"}) {
            auto value = backend.read(name);
            status += std::string(" ") + name + " current=" + (value && value->known() && value->bindingSupported ? value->text : "unavailable/binding changed") + ".";
        }
        return status;
    }
    void publish(const MeathookHudApi& api, std::string status, bool force = false) {
        if (status == published && !force) return;
        published = std::move(status);
        api.consolePrint("labplus_ai_freeze: %s\n", published.c_str());
        note(("labplus_ai_freeze: " + published).c_str());
    }
    bool validateClockField(const MeathookHudApi& api) {
        if (!api.findClass) return false;
        auto schema = readGraphType(WallMemory{}, reinterpret_cast<uintptr_t>(api.findClass("idPlayer")), "idPlayer");
        const auto* field = enemyTelemetryField(schema, "flameBelchNextUseTime");
        return schema.complete && timerTimeField(field) && field->offset == 0x6628;
    }
public:
    // Console callbacks only queue the latest switch or read immutable status.
    // Native cvar access and ownership belong to this game-frame callback.
    void command(const MeathookHudApi& api, const std::vector<std::string>& args) {
        if (args.size() == 1) {
            queryRequested.store(true);
            api.consolePrint("%s", "labplus_ai_freeze: read-only state query queued for the game callback.\n");
        } else {
            queuedRequest.store(args[1] == "1" ? 1 : 0);
            api.consolePrint("%s", "labplus_ai_freeze: latest global switch queued; query for observed gates.\n");
        }
    }
    void frame(const MeathookHudApi& api, const GameProfile& profile, bool available) {
        const int request = queuedRequest.exchange(-1);
        const bool query = queryRequested.exchange(false);
        if (request < 0 && !query && !gate.requested() && !gate.tracking()) return;
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        auto backend = operations(api, base, profile);
        if (query && request < 0 && !gate.requested() && !gate.tracking()) {
            publish(api, "Global AI freeze OFF; observed=no. " + gate.status() + describeValues(backend), true);
            return;
        }
        if (request == 0 || !available) gate.request(false);
        std::string failure;
        if (!aiFreezeCodeMatches(WallMemory{}, base, profile, &failure)) {
            gate.request(false);
            gate.poll(backend, false); // Release uses only its own cvar API guards.
            publish(api, failure + " " + gate.status());
            return;
        }
        const auto level = readLevelIdentity(WallMemory{}, base, profile);
        if (gate.requested() && level != enabledLevel) gate.request(false);
        if (request == 1 && available && !gate.requested()) {
            if (!level) {
                publish(api, "Load a playable map before enabling global AI freeze.");
                return;
            }
            metadataValid = validateClockField(api);
            if (!metadataValid) {
                publish(api, "Scaled gameplay clock metadata unavailable; acquisition withheld.");
                return;
            }
            gate.request(true);
            if (gate.requested()) {
                enabledLevel = level;
                clockGate = AiFreezeGameClockGate{}; // Explicit ON requires two fresh observations after idle.
            }
        }
        const auto clock = metadataValid && level ? readGameTimerClock(WallMemory{}, base, profile, level, 0x6628) : GameTimerClock{};
        const bool advancing = clockGate.observe(level, clock.valid ? std::optional<int64_t>(clock.ticks) : std::nullopt);
        gameplayAcquisitionAllowed = available && advancing && gameplayVisible(WallMemory{}, base, profile);
        // Restoring normal process-global configuration neither dereferences AI
        // actors nor wakes their physics. Release therefore also runs in menus /
        // loading; otherwise map transitions could strand the entire AI gate.
        gate.poll(backend, gameplayAcquisitionAllowed);
        if (GetTickCount64() >= pollAt || request >= 0 || query) {
            pollAt = GetTickCount64() + 50;
            publish(api, std::string("Global AI freeze ") + (gate.requested() ? "ON" : "OFF") +
                "; observed=" + (gate.ready() ? "yes" : "no") + ". " + gate.status() + describeValues(backend), query);
        }
    }
};
static AiFreezeBridge& aiFreezeBridge() {
    static auto* bridge = new AiFreezeBridge;
    return *bridge;
}
static void runAiFreezeCommand(const MeathookHudApi& api, const std::vector<std::string>& args) { aiFreezeBridge().command(api, args); }
static void pollAiFreeze(const MeathookHudApi& api, const GameProfile& profile, bool available) { aiFreezeBridge().frame(api, profile, available); }
