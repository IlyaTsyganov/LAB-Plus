#include "../src/encounter_execution_hooks.h"
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <thread>
#include <vector>

static void check(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
static std::atomic<unsigned> dispatchCalls{0}, registrations{0}, destructions{0};
static std::mutex observedMutex;
static std::vector<std::pair<uintptr_t, uint64_t>> observed;
static std::atomic<uint64_t> sequence{0};
static std::atomic<unsigned> failedReturns{0};
static void originalDispatch(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
static void originalRegistration(uintptr_t, uintptr_t);
static uintptr_t originalDestruction(uintptr_t);
static uintptr_t originalNativeEvent(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
static EncounterExecutionHooks::Dispatch volatile dispatchEntry = &originalDispatch;
static EncounterExecutionHooks::Registration volatile registrationEntry = &originalRegistration;
static EncounterExecutionHooks::Destruction volatile destructionEntry = &originalDestruction;
static EncounterExecutionHooks::NativeEvent volatile nativeEntry = &originalNativeEvent;
__declspec(noinline) static void originalRegistration(uintptr_t owner, uintptr_t command) {
    registrations.fetch_add(unsigned((owner != 0) + (command == 0)), std::memory_order_relaxed);
}
__declspec(noinline) static uintptr_t originalDestruction(uintptr_t object) {
    destructions.fetch_add(1, std::memory_order_relaxed);
    return object ^ 0x1234;
}
__declspec(noinline) static void originalDispatch(uintptr_t component, uintptr_t target, uintptr_t definition, uintptr_t arguments) {
    dispatchCalls.fetch_add(1, std::memory_order_relaxed);
    check(nativeEntry(target, component, definition, arguments) == (component ^ 0x5678), "native process result register preserved");
}
__declspec(noinline) static uintptr_t originalNativeEvent(uintptr_t target, uintptr_t result, uintptr_t definition, uintptr_t arguments) {
    if (result == 777) throw std::runtime_error("original exception");
    if (result == 888) RaiseException(0xe0011234, 0, 0, nullptr);
    if (result == 1) dispatchEntry(2, target + 1, definition, arguments);
    if (result == 3) dispatchEntry(9, target + 1, definition, arguments);
    if (result == 6) nativeEntry(target, 66, definition + 1, arguments);
    if (result == 7) nativeEntry(target, 67, definition, arguments);
    registrationEntry(target, result);
    return result ^ 0x5678;
}
static bool originalSehReachedCaller() {
    __try {
        dispatchEntry(888, 1, 0, 0);
    } __except (GetExceptionCode() == 0xe0011234 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return true;
    }
    return false;
}
int main() {
    auto& hooks = EncounterExecutionHooks::instance();
    EncounterExecutionHooks::Observers callbacks;
    callbacks.dispatch = [](uintptr_t component, uintptr_t, uintptr_t, uintptr_t) { return component == 9 ? 0 : ++sequence; };
    callbacks.finish = [](uint64_t, bool returned) { if (!returned) ++failedReturns; };
    callbacks.registering = [](uintptr_t) { return 1; };
    callbacks.registration = [](uintptr_t, uintptr_t command, uint64_t occurrence, uint64_t) {
        if (!occurrence) return;
        std::lock_guard<std::mutex> lock(observedMutex);
        observed.emplace_back(command, occurrence);
    };
    check(hooks.install(&originalDispatch, &originalRegistration, &originalDestruction, &originalNativeEvent, std::move(callbacks)), "real isolated MinHook installation");
    dispatchEntry(1, 10, 0, 0);
    check(dispatchCalls == 2 && registrations == 2 && observed.size() == 2, "nested originals execute exactly once");
    check(observed[0].first == 2 && observed[1].first == 1 && observed[0].second != observed[1].second, "nested dispatches retain independent provenance");
    dispatchEntry(3, 10, 0, 0);
    check(observed.size() == 3 && observed.back().first == 3, "unobserved nested dispatch cannot inherit outer occurrence");
    dispatchEntry(6, 10, 100, 0);
    dispatchEntry(7, 10, 100, 0);
    check(observed.size() == 5 && observed[3].first == 6 && observed[4].first == 7,
        "nested foreign and same-definition native calls cannot inherit authored source provenance");
    try {
        dispatchEntry(777, 10, 0, 0);
        check(false, "original C++ exception must propagate");
    } catch (const std::runtime_error&) {}
    check(originalSehReachedCaller() && failedReturns == 2, "original SEH and C++ exceptions propagate and retire TLS");
    const auto previous = observed.size();
    registrationEntry(1, 90);
    check(observed.size() == previous, "exception cleanup leaves no stale TLS provenance");
    std::thread a([] { for (unsigned i = 0; i < 50; ++i) dispatchEntry(4, 10, 0, 0); });
    std::thread b([] { for (unsigned i = 0; i < 50; ++i) dispatchEntry(5, 11, 0, 0); });
    a.join();
    b.join();
    check(observed.size() == previous + 100, "concurrent original calls retain their own thread contexts");
    check(destructionEntry(100) == (100 ^ 0x1234) && destructions == 1, "destructor return register and original delivery preserved");
    auto* entry = reinterpret_cast<unsigned char*>(&originalDispatch);
    const auto patchByte = *entry;
    DWORD protection = 0;
    check(VirtualProtect(entry, 1, PAGE_EXECUTE_READWRITE, &protection) != 0, "isolated foreign-entry fixture protection");
    *entry = 0x90;
    FlushInstructionCache(GetCurrentProcess(), entry, 1);
    check(!hooks.disable() && *entry == 0x90, "disable never overwrites an entry replaced by a foreign owner");
    *entry = patchByte;
    FlushInstructionCache(GetCurrentProcess(), entry, 1);
    DWORD ignored = 0;
    VirtualProtect(entry, 1, protection, &ignored);
    check(hooks.disable(), "disable restores isolated owned target entries and accepts already-disabled entries");
    const auto finalObserved = observed.size();
    dispatchEntry(1, 1, 0, 0);
    check(observed.size() == finalObserved && !hooks.active(), "disabled hooks stop observation while originals still run");
    std::puts("Encounter execution real isolated hook checks passed; no game was opened.");
}
