#pragma once

#include "encounter_execution_hooks.h"
#include "encounter_execution_reader.h"
#include <memory>
#include <unordered_set>

struct EncounterExecutionCodeGuard { uintptr_t rva; size_t length; uint64_t hash; };
static constexpr EncounterExecutionCodeGuard encounterExecutionCodeGuards[]{
    {0xf2e0c0, 942, 0x5d9bedd0e3109494ull},
    {0xf2d7a0, 127, 0x75a7af1ccac703a7ull},
    {0xff5910, 322, 0x3589c05e0683963aull},
    {0x450600, 104, 0x946a6d21a1088251ull},
    {0x452670, 481, 0x0389ae1051283a8aull},
    {0x452940, 261, 0x0bf720a7c60c5071ull},
    {0x1d33b50, 3345, 0x4beeab93b201d54cull},
    {0x44e6f0, 160, 0x55225d5180289a4aull},
    {0xf2a9a0, 69, 0x9daf7ea8b82eb605ull},
    {0x44e4f0, 393, 0xb3ff322a39d562f4ull},
    {0xf2c1e0, 537, 0x1bb0b6ab4e9cb11aull},
    {0x100a290, 46, 0xb0a2ccf4c017dbb4ull},
    {0xff2470, 1555, 0xedbb2f75111331e9ull},
};

// Hooks publish no files and retain no borrowed metadata closures. A frame
// supplies an immutable, copied schema/context. Thread-local dispatch frames in
// the hook owner isolate nested and concurrent event handlers.
class EncounterExecutionCapture {
    struct Context {
        EncounterInspectorRequest request;
        LevelIdentity level;
        EntityReference manager;
        uintptr_t base = 0;
        const GameProfile* profile = nullptr;
        std::unordered_map<std::string, GraphType> schemas;
        std::string key;
        GraphLookup lookup() const {
            return [this](const std::string& type) -> const GraphType& {
                const auto found = schemas.find(type);
                static const GraphType empty;
                return found == schemas.end() ? empty : found->second;
            };
        }
    };
    EncounterExecutionLedger ledger;
    EncounterExecutionHooks& hooks = EncounterExecutionHooks::instance();
    std::shared_ptr<const Context> context;
    std::mutex exchange;
    bool installAttempted = false;
    std::string unavailable = "Dispatch capture has not been installed.";

    bool codeMatches(uintptr_t base, const GameProfile& profile) const {
        if (profile.timestamp != kProfile11.timestamp || profile.imageSize != kProfile11.imageSize ||
            profile.gameSystemRva != kProfile11.gameSystemRva) return false;
        const WallMemory memory;
        for (const auto& codeGuard : encounterExecutionCodeGuards) {
            std::array<unsigned char, 4096> bytes{};
            if (codeGuard.length > bytes.size() || !memory.read(base + codeGuard.rva, bytes.data(), codeGuard.length) ||
                !hooks.restoreGuardPrefix(memory, base + codeGuard.rva, bytes.data(), codeGuard.length)) return false;
            uint64_t hash = 1469598103934665603ull;
            for (size_t i = 0; i < codeGuard.length; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
            if (hash != codeGuard.hash) return false;
        }
        uintptr_t componentDispatch = 0, managerDispatch = 0;
        return memory.get(base + 0x27774e8 + 0x48, componentDispatch) && componentDispatch == base + 0xf2d7a0 &&
            memory.get(base + 0x2779338 + 0x30, managerDispatch) && managerDispatch == base + 0x1d33b50;
    }
    std::shared_ptr<const Context> current() {
        std::lock_guard<std::mutex> lock(exchange);
        return context;
    }
    uint64_t dispatch(uintptr_t component, uintptr_t target, uintptr_t definition, uintptr_t arguments) {
        const auto copied = current();
        const auto now = encounterEpochMillis();
        if (!copied || now < copied->request.captured || now - copied->request.captured > 4000 ||
            !codeMatches(copied->base, *copied->profile) ||
            readLevelIdentity(WallMemory{}, copied->base, *copied->profile) != copied->level) return 0;
        const auto lookup = copied->lookup();
        const auto event = readEncounterExecutionDispatch(WallMemory{}, copied->base, *copied->profile, copied->level,
            lookup, copied->manager, component, target, definition, arguments);
        return event ? ledger.begin(copied->key, *event, now) : 0;
    }
    void registration(uintptr_t manager, uintptr_t command, uint64_t occurrence, uint64_t receipt) {
        const auto copied = current();
        const WallMemory memory;
        if (!occurrence || !copied || manager != copied->manager.address || readLevelIdentity(memory, copied->base, *copied->profile) != copied->level) {
            ledger.registration(command, 0, -1, 0, receipt);
            return;
        }
        uintptr_t vtable = 0, owner = 0;
        int32_t number = -1;
        uint32_t token = 0, serialized = 0;
        const auto lookup = copied->lookup();
        if (!memory.get(command, vtable) || vtable < copied->base || vtable >= copied->base + copied->profile->imageSize ||
            !memory.get(command + 0x10, number) || !memory.get(command + 0x38, token) ||
            !memory.get(command + 0x3c, serialized) || serialized != token || !memory.get(command + 0x40, owner) || owner != manager ||
            !encounterManagedTokenIdentity(memory, copied->base, *copied->profile, copied->level, lookup, owner, token)) {
            ledger.registration(command, 0, -1, 0, receipt);
            return;
        }
        ledger.registration(command, vtable, number, occurrence, receipt);
    }
public:
    static EncounterExecutionCapture& instance() {
        static auto* capture = new EncounterExecutionCapture();
        return *capture;
    }
    uint64_t registrationVersion(uintptr_t object) const { return ledger.version(object); }
    void suspend() {
        {
            std::lock_guard<std::mutex> lock(exchange);
            context.reset();
        }
        ledger.reset("");
    }
    bool stop() {
        suspend();
        return hooks.disable();
    }
    EncounterExecutionSnapshot capture(const EncounterInspectorSnapshot& inspected, uintptr_t base, const GameProfile& profile,
        const LevelIdentity& level, const EntityReference& manager, const std::unordered_map<std::string, GraphType>& schemas,
        const std::vector<EncounterExecutionCommandReference>& commands) {
        EncounterExecutionSnapshot output;
        output.request = inspected.request;
        output.captured = inspected.captured;
        output.phase = inspected.phase;
        output.map = inspected.map;
        output.world = inspected.world;
        output.script = inspected.script;
        if ((inspected.phase != "live" && inspected.phase != "paused") || !manager || !level) {
            suspend();
            output.detail = "Current manager/world is unavailable; dispatch provenance withdrawn.";
            return output;
        }
        auto next = std::make_shared<Context>();
        next->request = inspected.request;
        next->level = level;
        next->manager = manager;
        next->base = base;
        next->profile = &profile;
        next->schemas = schemas;
        next->key = encounterExecutionContextKey(inspected.request, inspected.map, inspected.world);
        const auto lookup = next->lookup();
        uintptr_t componentVtable = 0;
        if (!encounterExecutionLayout(lookup) || !codeMatches(base, profile) ||
            !WallMemory{}.get(manager.address + 0xd38, componentVtable) || componentVtable != base + 0x27774e8) {
            suspend();
            output.detail = "Verified dispatch/argument layout or original code unavailable; no source binding is guessed.";
            return output;
        }
        ledger.reset(next->key);
        {
            std::lock_guard<std::mutex> lock(exchange);
            context = next;
        }
        if (!installAttempted) {
            installAttempted = true;
            EncounterExecutionHooks::Observers observers;
            observers.dispatch = [this](uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d) { return dispatch(a, b, c, d); };
            observers.finish = [this](uint64_t occurrence, bool returned) { ledger.finish(occurrence, returned); };
            observers.registering = [this](uintptr_t object) { return ledger.beginRegistration(object); };
            observers.registration = [this](uintptr_t owner, uintptr_t object, uint64_t occurrence, uint64_t receipt) { registration(owner, object, occurrence, receipt); };
            observers.destruction = [this](uintptr_t object) { ledger.retire(object); };
            if (!hooks.install(reinterpret_cast<EncounterExecutionHooks::Dispatch>(base + 0xf2d7a0),
                reinterpret_cast<EncounterExecutionHooks::Registration>(base + 0xff5910),
                reinterpret_cast<EncounterExecutionHooks::Destruction>(base + 0x450600),
                reinterpret_cast<EncounterExecutionHooks::NativeEvent>(base + 0x1d33b50), std::move(observers))) {
                unavailable = "Audited dispatch hooks could not be installed; commands observed earlier remain unbound.";
            }
        }
        if (!hooks.active()) {
            suspend();
            output.detail = unavailable;
            return output;
        }
        std::unordered_set<std::string> present;
        for (const auto& row : inspected.commands) present.insert(row.key);
        std::vector<EncounterExecutionCommandReference> currentCommands;
        for (const auto& command : commands) {
            if (!present.count(command.key)) continue;
            currentCommands.push_back(command);
        }
        ledger.copy(output, currentCommands);
        output.enums = encounterExecutionEnums(WallMemory{}, base);
        if (hooks.failures()) {
            output.quality = "partial";
            output.detail += " Some observation callbacks failed; no missing execution is invented.";
        }
        return output;
    }
};
static EncounterExecutionCapture& encounterExecutionCapture() { return EncounterExecutionCapture::instance(); }
