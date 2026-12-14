#pragma once

#include <new>

namespace player11 {
inline constexpr char holdName[] = "labplus_state_hold";
inline constexpr char holdHelp[] =
    "1.1 campaign. 0 uses live input (default). 1 resumes saved held actions on load until you take over. "
    "Excludes dash and one-shot commands. Session only. See labplus_state_status for actual input.";

// The retail engine retains the idCVar AND its strings. The development
// loader can unload this DLL between frames. Keep one data-only registration
// for the process lifetime, with no callbacks or pointers into the DLL.
struct HoldRegistration {
    OwnedLabCvar owned;
    uint64_t signature = 0x4c50484f4c440001ull;
    const HoldRegistration* identity = this;
    char name[48]{};
    char description[384]{};
    char zero[2] = "0", one[2] = "1";
    const char* values[3]{zero, one, nullptr};

    LabCvarDefinition definition() {
        strcpy_s(name, holdName);
        strcpy_s(description, holdHelp);
        strcpy_s(owned.initial, zero);
        return {name, nullptr, nullptr, 0, 0, 1, nullptr, description, values};
    }
    static bool matches(uintptr_t address) {
        MEMORY_BASIC_INFORMATION region{};
        auto p = reinterpret_cast<const HoldRegistration*>(address);
        if (!p || !VirtualQuery(p, &region, sizeof(region)) || region.AllocationBase != p ||
            region.State != MEM_COMMIT || region.Type != MEM_PRIVATE || region.Protect != PAGE_READWRITE ||
            region.RegionSize < sizeof(HoldRegistration)) return false;
        HoldRegistration copy;
        return WallMemory{}.get(address, copy) && copy.identity == p && copy.signature == HoldRegistration{}.signature &&
            !std::memcmp(copy.name, holdName, sizeof(holdName)) && copy.values[0] == p->zero &&
            copy.values[1] == p->one && !copy.values[2] && !std::memcmp(copy.zero, "0", 2) &&
            !std::memcmp(copy.one, "1", 2) && !std::memcmp(copy.owned.initial, "0", 2);
    }
};
static_assert(offsetof(HoldRegistration, owned) == 0 && offsetof(OwnedLabCvar, object) == 0);

class HoldSwitch {
    LabCvarBackend backend;
    uintptr_t variable = 0;
    bool blocked = false;
    std::atomic<bool> ready{false};
    ULONGLONG retry = 0;

    std::optional<bool> read() const {
        const WallMemory memory;
        int value = -1, flags = 0;
        std::string text;
        uintptr_t data = 0, after = 0, help = 0, values = 0;
        if (!variable || backend.find(holdName) != variable || !memory.get(variable, data) || data != variable + 8 ||
            !memory.get(data + 64, flags) || (flags & 0x10013) != 0x11 ||
            !memory.get(data + 56, help) || help != variable + offsetof(HoldRegistration, description) ||
            !memory.get(data + 80, values) || values != variable + offsetof(HoldRegistration, values) ||
            !readLabCvarValue(memory, variable, holdName, value, text) || (value != 0 && value != 1) ||
            text != std::to_string(value) || !memory.get(variable, after) || after != data ||
            backend.find(holdName) != variable) return {};
        return value == 1;
    }
    bool refuse() {
        ready = false;
        blocked = true;
        return false;
    }

public:
    bool registered() const { return ready; }
    bool initialize(LabCvarBackend engine) {
        if (blocked || ready || !engine.find || !engine.create || !engine.write) return ready;
        int known = 0;
        std::string text;
        if (!readLabCvarValue(WallMemory{}, engine.find("com_debugHUD"), "com_debugHUD", known, text)) return false;
        backend = std::move(engine);
        variable = backend.find(holdName);
        const bool fresh = !variable;
        if (fresh) {
            void* page = VirtualAlloc(nullptr, sizeof(HoldRegistration), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (!page) return false;
            auto& record = *new(page) HoldRegistration{};
            auto definition = record.definition();
            variable = reinterpret_cast<uintptr_t>(page);
            backend.create(record.owned, definition);
            if (backend.find(holdName) != variable || !completeOwnedLabCvarMetadata(record.owned, definition))
                return refuse();
        }
        if (!HoldRegistration::matches(variable)) return refuse();
        const auto initial = read();
        if (!initial || (fresh && *initial)) return refuse();
        ready = true;
        return true;
    }
    std::optional<bool> sample(bool available) {
        if (!ready) return {};
        auto value = read();
        if (value && *value && !available) {
            backend.write(holdName, "0");
            value = read();
            if (value && *value) value.reset();
        }
        if (!value) refuse();
        return value;
    }
    std::optional<bool> poll(const MeathookHudApi& api, bool available) {
        if (blocked) return {};
        if (!ready && available && api.executeCommand && GetTickCount64() >= retry) {
            retry = GetTickCount64() + 2000;
            const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
            const WallMemory memory;
            auto command = resolveLabCommandSystem(memory, reinterpret_cast<uintptr_t>(api.executeCommand), base, kProfile11);
            auto system = resolveLabCvarSystem(memory, command, base, kProfile11);
            auto factory = resolveLabCvarFactory(memory, system, base, kProfile11);
            if (system && factory) initialize(nativeLabCvarBackend(system, factory));
        }
        const auto result = sample(available);
        if (blocked) api.consolePrint("%s unavailable. Live input only.\n", holdName);
        return result;
    }
};
static HoldSwitch holdSwitch;
}
