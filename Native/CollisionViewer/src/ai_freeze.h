#pragma once

#include "ai_freeze_cvar_gate.h"
#include "ai_freeze_code.h"
#include "ai_freeze_switch.h"
#include "reflection_schema.h"
#include "game_timers.h"
#include "game_ui.h"
#include <array>
#include <atomic>
#include <sstream>

static const AiFreezeNativeProfile* aiFreezeRuntimeProfile(const GameProfile& profile) {
    for (const auto* known : kGameProfiles) {
        if (known->timestamp == profile.timestamp && known->imageSize == profile.imageSize &&
            known->gameSystemRva == profile.gameSystemRva && known->fingerprintRva == profile.fingerprintRva)
            return aiFreezeNativeProfile(profile.timestamp, profile.imageSize);
    }
    return nullptr;
}
static bool aiFreezeCodeMatches(const WallMemory& memory, uintptr_t base, const GameProfile& profile, std::string* failure = nullptr) {
    if (failure) failure->clear();
    const auto* native = aiFreezeRuntimeProfile(profile);
    if (!native) {
        if (failure) *failure = std::string("Unsupported game version: ") + profile.name + "; no audited AI freeze profile.";
        return false;
    }
    const auto checked = checkAiFreezeCode(*native, false, [&](uintptr_t rva, void* bytes, size_t length) {
        return memory.read(base + rva, bytes, length);
    });
    if (!checked.matched && failure) {
        std::ostringstream text;
        text << "AI gate code unreadable or modified at RVA 0x" << std::hex << checked.failedRva << "; acquisition withheld.";
        *failure = text.str();
    }
    return checked.matched;
}
// Snapshot the engine-owned static idCVar objects through the existing public
// value ABI. Cvar storage is never written directly by this feature.
static std::optional<AiFreezeCvarValue> readAiFreezeCvarValue(const WallMemory& memory, uintptr_t base,
    const GameProfile& profile, const LabCvarSystem& system, const char* name, uintptr_t variable = 0) {
    const auto* native = aiFreezeRuntimeProfile(profile);
    if (!native || !system) return {};
    const uintptr_t rva = !strcmp(name, "ai_enablePhysics") ? native->physicsCvar : !strcmp(name, "ai_enable") ? native->thinkCvar : 0;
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
    int flags = 0, afterFlags = 0, afterNumber = -1;
    std::string afterText;
    if (!memory.get(result.variable, result.data) || !result.data ||
        !readLabCvarValue(memory, result.variable, name, result.number, result.text) || !result.known() ||
        !memory.get(result.data + 64, flags) ||
        !memory.get(result.variable, after) || after != result.data ||
        !readLabCvarValue(memory, result.variable, name, afterNumber, afterText) ||
        afterNumber != result.number || afterText != result.text ||
        !memory.get(result.data + 64, afterFlags) || afterFlags != flags ||
        !memory.get(base + rva, afterStaticData) || afterStaticData != staticData) return {};
    result.bindingSupported = result.data == staticData && (flags & 3) == 1 && (flags & 0x10000) == 0;
    return result;
}
static bool aiFreezeCvarCodeMatches(const WallMemory& memory, uintptr_t base, const GameProfile& profile) {
    const auto* native = aiFreezeRuntimeProfile(profile);
    return native && checkAiFreezeCode(*native, true, [&](uintptr_t rva, void* bytes, size_t length) {
        return memory.read(base + rva, bytes, length);
    }).matched;
}
static LabCvarSystem aiFreezeCvarSystem(const MeathookHudApi& api, uintptr_t base, const GameProfile& profile) {
    const auto* native = aiFreezeRuntimeProfile(profile);
    const auto* abi = labCvarAbiProfile(profile);
    if (!api.executeCommand || !native || !abi || abi->setString != native->set) return {};
    const WallMemory memory;
    auto command = resolveLabCommandSystem(memory, reinterpret_cast<uintptr_t>(api.executeCommand), base, profile);
    if (!command) return {};
    auto system = resolveLabCvarSystem(memory, command, base, profile);
    uintptr_t vtable = 0, find = 0, set = 0;
    if (!system || !memory.get(system.object, vtable) || vtable != base + native->cvarVtable ||
        !memory.get(vtable + 0x20, find) || find != base + native->find ||
        !memory.get(vtable + 0x38, set) || set != base + native->set) return {};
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
static std::optional<uint32_t> aiFreezeClockOffset(const GraphType& schema) {
    const auto* field = enemyTelemetryField(schema, "flameBelchNextUseTime");
    if (!schema.complete || !schema.size || schema.size > 0x200000 || !timerTimeField(field) ||
        uint64_t(field->offset) + field->size > schema.size) return {};
    return field->offset;
}
class AiFreezeBridge {
    AiFreezeCvarGate gate{{"ai_enable", "ai_enablePhysics"}};
    AiFreezeGameClockGate clockGate;
    LevelIdentity enabledLevel;
    std::atomic<int> queuedRequest{-1};
    std::atomic<bool> queryRequested{false};
    std::string published;
    std::string rejection;
    ULONGLONG pollAt = 0;
    bool gameplayAcquisitionAllowed = false;
    std::optional<uint32_t> flameClockOffset;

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
    std::optional<uint32_t> validateClockField(const MeathookHudApi& api) {
        if (!api.findClass) return {};
        auto schema = readGraphType(WallMemory{}, reinterpret_cast<uintptr_t>(api.findClass("idPlayer")), "idPlayer");
        return aiFreezeClockOffset(schema);
    }
public:
    void request(int value) {
        if (value == 0 || value == 1) queuedRequest.store(value);
    }
    AiFreezeSwitchFeedback feedback() const {
        return {gate.requested(), gate.ready(),
            (gate.requested() && !gate.ready()) || (!gate.requested() && gate.tracking()),
            !rejection.empty() || gate.aborted(),
            rejection.empty() ? gate.status() : rejection + " " + gate.status()};
    }
    // Console callbacks only queue the latest switch or read immutable status.
    // Native cvar access and ownership belong to this game-frame callback.
    void command(const MeathookHudApi& api, const std::vector<std::string>& args) {
        if (args.size() == 1) {
            queryRequested.store(true);
            api.consolePrint("%s", "labplus_ai_freeze: read-only state query queued for the game callback.\n");
        } else {
            request(args[1] == "1" ? 1 : 0);
            api.consolePrint("%s", "labplus_ai_freeze: latest global switch queued; query for observed gates.\n");
        }
    }
    void frame(const MeathookHudApi& api, const GameProfile& profile, bool available) {
        const int request = queuedRequest.exchange(-1);
        const bool query = queryRequested.exchange(false);
        if (request < 0 && !query && !gate.requested() && !gate.tracking()) return;
        if (request >= 0) rejection.clear();
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        auto backend = operations(api, base, profile);
        if (query && request < 0 && !gate.requested() && !gate.tracking()) {
            publish(api, "Global AI freeze OFF; observed=no. " + feedback().detail + describeValues(backend), true);
            return;
        }
        if (request == 0 || !available) gate.request(false);
        std::string failure;
        if (!aiFreezeCodeMatches(WallMemory{}, base, profile, &failure)) {
            rejection = failure;
            gate.request(false);
            gate.poll(backend, false); // Release uses only its own cvar API guards.
            publish(api, failure + " " + gate.status());
            return;
        }
        const auto level = readLevelIdentity(WallMemory{}, base, profile);
        if (gate.requested() && level != enabledLevel) gate.request(false);
        if (request == 1 && !available) rejection = "LAB Plus companion unavailable; AI freeze request refused.";
        if (request == 1 && available && !gate.requested()) {
            if (gate.tracking()) {
                gate.poll(backend, false);
                rejection = "New ON refused while releasing the previous AI override; request ON again after release.";
                publish(api, rejection + " " + gate.status());
                return;
            }
            if (!level) {
                rejection = "Load a playable map before enabling global AI freeze.";
                publish(api, rejection);
                return;
            }
            flameClockOffset = validateClockField(api);
            if (!flameClockOffset) {
                rejection = "Scaled gameplay clock metadata unavailable; acquisition withheld.";
                publish(api, rejection);
                return;
            }
            gate.request(true);
            if (gate.requested()) {
                enabledLevel = level;
                clockGate = AiFreezeGameClockGate{}; // Explicit ON requires two fresh observations after idle.
            }
        }
        const auto clock = flameClockOffset && level ? readGameTimerClock(WallMemory{}, base, profile, level, *flameClockOffset) : GameTimerClock{};
        const bool advancing = clockGate.observe(level, clock.valid ? std::optional<int64_t>(clock.ticks) : std::nullopt);
        gameplayAcquisitionAllowed = available && advancing && gameplayVisible(WallMemory{}, base, profile);
        // Restoring normal process-global configuration neither dereferences AI
        // actors nor wakes their physics. Release therefore also runs in menus /
        // loading; otherwise map transitions could strand the entire AI gate.
        gate.poll(backend, gameplayAcquisitionAllowed);
        if (GetTickCount64() >= pollAt || request >= 0 || query) {
            pollAt = GetTickCount64() + 50;
            publish(api, std::string("Global AI freeze ") + (gate.requested() ? "ON" : "OFF") +
                "; observed=" + (gate.ready() ? "yes" : "no") + ". " + feedback().detail + describeValues(backend), query);
        }
    }
};
static AiFreezeBridge& aiFreezeBridge() {
    static auto* bridge = new AiFreezeBridge;
    return *bridge;
}
static void runAiFreezeCommand(const MeathookHudApi& api, const std::vector<std::string>& args) { aiFreezeBridge().command(api, args); }
static void queueAiFreezeRequest(int value) { aiFreezeBridge().request(value); }
static AiFreezeSwitchFeedback aiFreezeSwitchFeedback() { return aiFreezeBridge().feedback(); }
static void pollAiFreeze(const MeathookHudApi& api, const GameProfile& profile, bool available) { aiFreezeBridge().frame(api, profile, available); }
