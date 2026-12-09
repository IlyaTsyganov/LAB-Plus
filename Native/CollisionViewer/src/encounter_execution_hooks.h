#pragma once

#include "../../../third_party/MinHook/include/MinHook.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <mutex>
#include <utility>

// Four typed detours; MinHook owns decoding, relocation and thread-IP repair.
// The production module and successful trampolines are retained until process
// exit. Disable is safe for in-flight detours; freeing their code is not.
class EncounterExecutionHooks {
public:
    using Dispatch = void(*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
    using Registration = void(*)(uintptr_t, uintptr_t);
    // The audited base destructor tail-jumps to 457A60, whose final LEA leaves
    // a defined pointer in RAX. Forward it even though ordinary callers ignore
    // it; this is not the scalar-deleting destructor that consumes EDX flags.
    using Destruction = uintptr_t(*)(uintptr_t);
    using NativeEvent = uintptr_t(*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
    struct Observers {
        std::function<uint64_t(uintptr_t, uintptr_t, uintptr_t, uintptr_t)> dispatch;
        std::function<void(uint64_t, bool)> finish;
        std::function<uint64_t(uintptr_t)> registering;
        std::function<void(uintptr_t, uintptr_t, uint64_t, uint64_t)> registration;
        std::function<void(uintptr_t)> destruction;
    };
private:
    inline static EncounterExecutionHooks* owner = nullptr;
    struct ThreadFrames {
        unsigned depth = 0, nativeDepth = 0;
        std::array<uint64_t, 8> occurrences{};
        std::array<uintptr_t, 8> definitions{}, targets{};
        std::array<unsigned, 8> eligibleNativeDepth{};
        std::array<bool, 8> nativeAssigned{};
    };
    static ThreadFrames& threadFrames() {
        static thread_local ThreadFrames frames;
        return frames;
    }
    std::mutex lifecycle;
    std::atomic<bool> accepting{false};
    Observers observers;
    Dispatch originalDispatch = nullptr;
    Registration originalRegistration = nullptr;
    Destruction originalDestruction = nullptr;
    NativeEvent originalNativeEvent = nullptr;
    std::array<void*, 4> targets{};
    std::array<std::array<unsigned char, 16>, 4> originals{}, patches{};
    bool created = false;
    std::atomic<bool> enabled{false};
    std::atomic<uint64_t> observationFailures{0};

    static void finishFrame(EncounterExecutionHooks& self, unsigned depth, uint64_t occurrence, bool returned) noexcept {
        auto& frames = threadFrames();
        frames.depth = depth;
        if (depth < frames.occurrences.size()) {
            frames.occurrences[depth] = 0;
            frames.definitions[depth] = frames.targets[depth] = 0;
            frames.eligibleNativeDepth[depth] = 0;
            frames.nativeAssigned[depth] = false;
        }
        try {
            if (occurrence && self.observers.finish) self.observers.finish(occurrence, returned);
        } catch (...) {
            ++self.observationFailures;
        }
    }
    // Kept separate from C++ observation scopes so MSVC's SEH finally can
    // retire TLS during either engine SEH or C++ unwinding. Exceptions continue
    // to the engine's original caller; the operation is never retried.
    static void invokeOriginal(EncounterExecutionHooks& self, unsigned depth, uint64_t occurrence,
        uintptr_t component, uintptr_t target, uintptr_t definition, uintptr_t arguments) {
        bool returned = false;
        __try {
            self.originalDispatch(component, target, definition, arguments);
            returned = true;
        } __finally {
            finishFrame(self, depth, occurrence, returned);
        }
    }

    static void dispatch(uintptr_t component, uintptr_t target, uintptr_t definition, uintptr_t arguments) {
        auto& self = *owner;
        auto& frames = threadFrames();
        const auto depth = frames.depth++;
        uint64_t occurrence = 0;
        if (depth < frames.occurrences.size() && self.accepting.load(std::memory_order_acquire)) {
            try {
                if (self.observers.dispatch) occurrence = self.observers.dispatch(component, target, definition, arguments);
            } catch (...) {
                ++self.observationFailures;
            }
        }
        if (depth < frames.occurrences.size()) {
            frames.occurrences[depth] = occurrence;
            frames.definitions[depth] = definition;
            frames.targets[depth] = target;
            frames.eligibleNativeDepth[depth] = 0;
            frames.nativeAssigned[depth] = false;
        }
        invokeOriginal(self, depth, occurrence, component, target, definition, arguments);
    }
    static uintptr_t nativeEvent(uintptr_t target, uintptr_t result, uintptr_t definition, uintptr_t arguments) {
        auto& self = *owner;
        auto& frames = threadFrames();
        const auto previousDepth = frames.nativeDepth++;
        if (frames.depth && frames.depth <= frames.occurrences.size()) {
            const auto frame = frames.depth - 1;
            if (!frames.nativeAssigned[frame]) {
                frames.nativeAssigned[frame] = true;
                if (frames.targets[frame] == target && frames.definitions[frame] == definition) {
                    frames.eligibleNativeDepth[frame] = frames.nativeDepth;
                }
            }
        }
        uintptr_t returned = 0;
        __try {
            returned = self.originalNativeEvent(target, result, definition, arguments);
        } __finally {
            frames.nativeDepth = previousDepth;
        }
        return returned;
    }
    static void registration(uintptr_t manager, uintptr_t command) {
        auto& self = *owner;
        // Every registration first invalidates an older pointer association,
        // even outside a selected dispatch or after its observation lease ends.
        uint64_t receipt = 0;
        try {
            if (self.observers.registering) receipt = self.observers.registering(command);
        } catch (...) {
            ++self.observationFailures;
        }
        self.originalRegistration(manager, command);
        const auto& frames = threadFrames();
        const auto frame = frames.depth ? frames.depth - 1 : unsigned(frames.occurrences.size());
        const auto occurrence = frame < frames.occurrences.size() && frames.eligibleNativeDepth[frame] &&
            frames.eligibleNativeDepth[frame] == frames.nativeDepth ? frames.occurrences[frame] : 0;
        if (receipt) {
            try {
                if (self.observers.registration) self.observers.registration(manager, command,
                    self.accepting.load(std::memory_order_acquire) ? occurrence : 0, receipt);
            } catch (...) {
                ++self.observationFailures;
            }
        }
    }
    static uintptr_t destruction(uintptr_t object) {
        auto& self = *owner;
        try {
            if (self.observers.destruction) self.observers.destruction(object);
        } catch (...) {
            ++self.observationFailures;
        }
        return self.originalDestruction(object);
    }
public:
    EncounterExecutionHooks(const EncounterExecutionHooks&) = delete;
    EncounterExecutionHooks& operator=(const EncounterExecutionHooks&) = delete;
    static EncounterExecutionHooks& instance() {
        static auto* hooks = new EncounterExecutionHooks();
        return *hooks;
    }
    bool install(Dispatch dispatchTarget, Registration registrationTarget, Destruction destructionTarget, NativeEvent nativeEventTarget, Observers next) {
        std::lock_guard<std::mutex> lock(lifecycle);
        if (created) return enabled;
        if (owner && owner != this) return false;
        const auto initialized = MH_Initialize();
        if (initialized != MH_OK && initialized != MH_ERROR_ALREADY_INITIALIZED) return false;
        targets = {reinterpret_cast<void*>(dispatchTarget), reinterpret_cast<void*>(registrationTarget), reinterpret_cast<void*>(destructionTarget), reinterpret_cast<void*>(nativeEventTarget)};
        for (size_t i = 0; i < targets.size(); ++i) {
            if (!targets[i]) return false;
            for (size_t j = 0; j < i; ++j) if (targets[j] == targets[i]) return false;
        }
        for (size_t i = 0; i < targets.size(); ++i) {
            SIZE_T read = 0;
            if (!ReadProcessMemory(GetCurrentProcess(), targets[i], originals[i].data(), originals[i].size(), &read) || read != originals[i].size()) return false;
        }
        std::array<void*, 4> detours{reinterpret_cast<void*>(&dispatch), reinterpret_cast<void*>(&registration), reinterpret_cast<void*>(&destruction), reinterpret_cast<void*>(&nativeEvent)};
        std::array<void*, 4> trampolines{};
        for (size_t i = 0; i < targets.size(); ++i) {
            if (MH_CreateHook(targets[i], detours[i], &trampolines[i]) != MH_OK) {
                for (size_t previous = 0; previous < i; ++previous) MH_RemoveHook(targets[previous]);
                return false;
            }
        }
        originalDispatch = reinterpret_cast<Dispatch>(trampolines[0]);
        originalRegistration = reinterpret_cast<Registration>(trampolines[1]);
        originalDestruction = reinterpret_cast<Destruction>(trampolines[2]);
        originalNativeEvent = reinterpret_cast<NativeEvent>(trampolines[3]);
        observers = std::move(next);
        owner = this;
        created = true;
        auto removeUnreached = [&] {
            for (auto target : targets) MH_RemoveHook(target);
            observers = {};
            owner = nullptr;
            created = false;
        };
        // Pin before any game thread can enter a detour. The isolated fixture
        // exercises this same path against its own executable's functions.
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
            reinterpret_cast<LPCWSTR>(&dispatch), &module)) {
            removeUnreached();
            return false;
        }
        for (auto target : targets) {
            if (MH_QueueEnableHook(target) != MH_OK) {
                for (auto queued : targets) MH_QueueDisableHook(queued);
                // Nothing has been applied yet; these trampolines were never
                // reachable by a target thread and can be released normally.
                removeUnreached();
                return false;
            }
        }
        if (MH_ApplyQueued() != MH_OK) {
            for (auto target : targets) MH_QueueDisableHook(target);
            MH_ApplyQueued();
            for (auto target : targets) MH_DisableHook(target);
            // ApplyQueued can have enabled a subset before failing. Keep all
            // four buffers and the pinned owner even after disabling entries.
            return false;
        }
        for (size_t i = 0; i < targets.size(); ++i) std::memcpy(patches[i].data(), targets[i], patches[i].size());
        enabled = true;
        accepting.store(true, std::memory_order_release);
        return true;
    }
    bool disable() {
        std::lock_guard<std::mutex> lock(lifecycle);
        accepting.store(false, std::memory_order_release);
        if (!created) return true;
        bool disabled = true;
        for (size_t i = 0; i < targets.size(); ++i) {
            std::array<unsigned char, 16> current{};
            SIZE_T read = 0;
            if (!ReadProcessMemory(GetCurrentProcess(), targets[i], current.data(), current.size(), &read) || read != current.size() ||
                (current != patches[i] && current != originals[i])) {
                // A foreign hook replaced this entry after installation. Keep
                // our trampoline alive and never restore bytes over its owner.
                disabled = false;
                continue;
            }
            const auto status = MH_DisableHook(targets[i]);
            if (status != MH_OK && status != MH_ERROR_DISABLED) disabled = false;
        }
        if (disabled) enabled = false;
        return disabled;
    }
    bool active() const { return accepting.load(std::memory_order_acquire); }
    uint64_t failures() const { return observationFailures.load(); }
    template<class Memory>
    bool restoreGuardPrefix(const Memory& memory, uintptr_t address, unsigned char* bytes, size_t count) const {
        if (!created) return true;
        for (size_t i = 0; i < targets.size(); ++i) {
            if (address != reinterpret_cast<uintptr_t>(targets[i])) continue;
            if (count < originals[i].size()) return false;
            const auto& expected = enabled.load() ? patches[i] : originals[i];
            if (std::memcmp(bytes, expected.data(), expected.size()) != 0) return false;
            std::memcpy(bytes, originals[i].data(), originals[i].size());
        }
        (void)memory;
        return true;
    }
private:
    EncounterExecutionHooks() = default;
    ~EncounterExecutionHooks() = default;
};
