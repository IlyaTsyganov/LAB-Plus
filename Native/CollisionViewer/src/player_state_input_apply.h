#pragma once

#include "player_state_input_reader.h"
#include <intrin.h>

// Retail 1.1 creates an entirely new command *after* the premainloop
// callback. Editing the preceding command there both loses the input and
// invents release edges. Interpose only for the next local command, call the
// native producer first and return its original result to the game.
namespace player11 {
inline bool inputForeground() {
    DWORD process = 0;
    const auto window = GetForegroundWindow();
    return window && GetWindowThreadProcessId(window, &process) && process == GetCurrentProcessId();
}

inline bool localInputFrame(const WallMemory& memory, uintptr_t base, uintptr_t map, uintptr_t player,
    uintptr_t controller) {
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) actual{};
        return memory.get(at, actual) && actual == expected;
    };
    return map && controller && player && same(base + 0x6128718, map) &&
        same(map + kProfile11.mapPlayerOffset, player) && same(map + 0x128b58, controller) &&
        same(controller + 16, player) && same(controller, base + 0x2989240) &&
        same(map + 0xb11ce, uint32_t{0}) && same(map + 0xb11d3, uint8_t{1}) &&
        gameplayVisible(memory, base, kProfile11) && inputForeground();
}

// The incoming held bits must already be down in the previous command.
// Otherwise a stored jump would consume a second jump at the first step.
// Only the three verified current words will be rotated into prevcmd by the
// game. Leave the history ring, impulses, look, timestamps and filters alone.
template<class Read, class Replace>
bool continueButtons(HeldActions extra, Read read, Replace replace) {
    InputSample old[3]{};
    for (unsigned i = 0; i < 3; ++i) {
        if (!read(i, old[i]) || !old[i].playable() || old[i].tick != old[0].tick) return false;
    }
    for (unsigned i = 0; i < 3; ++i) {
        const auto before = old[i].buttons;
        const auto after = before | extra.buttons;
        if (after == before || replace(i, before, after)) continue;
        while (i) {
            --i;
            const auto prior = old[i].buttons;
            if ((prior | extra.buttons) != prior) replace(i, prior | extra.buttons, prior);
        }
        return false;
    }
    return true;
}

struct InputResult {
    HeldActions remaining;
    const char* reason = nullptr;
};

inline InputResult overlayCommand(const WallMemory& memory, uintptr_t controller, void* output,
    HeldActions actions, bool first) {
    // Only this generation's output is mutable. Its timestamp is assigned
    // later by the caller. Never overwrite it.
    InputSample live;
    if (!memory.read(reinterpret_cast<uintptr_t>(output), &live, 27) || live.bot || live.inhibited)
        return {{}, "input inhibited"};
    auto remaining = actions;
    const auto merged = HoldSession::overlay(remaining, live);
    if (!remaining.buttons) return {{}, "live control"};
    if (first) {
        const uintptr_t current[]{controller + 0x4188, controller + 0x6680,
            controller + 0x8b78};
        if (!continueButtons(remaining, [&](unsigned i, InputSample& old) {
            return memory.read(current[i], &old, 27);
        }, [&](unsigned i, uint64_t from, uint64_t to) {
            auto* word = reinterpret_cast<volatile LONG64*>(current[i] + 16);
            return uint64_t(InterlockedCompareExchange64(word, LONG64(to), LONG64(from))) == from;
        })) return {{}, "controller changed"};
    }
    static_assert(offsetof(InputSample, up) - offsetof(InputSample, buttons) + 1 == 11);
    std::memcpy(static_cast<unsigned char*>(output) + 16, reinterpret_cast<const unsigned char*>(&merged) + 16, 11);
    return {remaining, nullptr};
}

class FrameInput {
    using Generate = uintptr_t (*)(uintptr_t, void*, int, const void*, bool, int);
    // Complete idUsercmdGenLocal table, including RTTI, for the one audited
    // image. Neither the EXE nor its shared read-only table is modified.
    struct Dispatch {
        uintptr_t locator;
        uintptr_t methods[24];
    };
    struct Request {
        uintptr_t instance = 0, map = 0, player = 0, controller = 0;
        uint64_t deadline = 0;
        HeldActions actions;
        bool first = false;
    };
    Dispatch dispatch{};
    uintptr_t base = 0;
    SRWLOCK lock = SRWLOCK_INIT;
    Request next;
    InputResult result;
    bool prepared = false;

    bool exchange(uintptr_t instance, uintptr_t from, uintptr_t to) {
        return InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(instance),
            reinterpret_cast<void*>(to), reinterpret_cast<void*>(from)) == reinterpret_cast<void*>(from);
    }
    bool detach() {
        const auto instance = next.instance;
        next.instance = 0;
        return !instance || exchange(instance, reinterpret_cast<uintptr_t>(dispatch.methods), base + 0x260e618);
    }
    static uintptr_t generate(uintptr_t instance, void* output, int device, const void* parameters,
        bool inhibited, int user) noexcept;
    bool prepare(const WallMemory& memory, uintptr_t image) {
        if (prepared) return base == image;
        if (!inputCodeMatches(memory, image) || !memory.read(image + 0x260e610, &dispatch, sizeof(dispatch)) ||
            dispatch.locator != image + 0x2fbde18 || dispatch.methods[18] != image + 0x46c400) return false;
        for (auto method : dispatch.methods)
            if (method < image || method - image >= kProfile11.imageSize) return false;
        // A producer could have fetched this address just before cancellation.
        // Keep code resident even then. No pin or dispatch on the default path.
        HMODULE resident = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
            reinterpret_cast<LPCWSTR>(&generate), &resident)) return false;
        base = image;
        dispatch.methods[18] = reinterpret_cast<uintptr_t>(&generate);
        prepared = true;
        return true;
    }
    InputResult update(const Request& request, void* output, bool inhibited) const {
        const WallMemory memory;
        if (!output || inhibited || GetTickCount64() > request.deadline ||
            !localInputFrame(memory, base, request.map, request.player, request.controller))
            return {{}, "input unavailable"};
        return overlayCommand(memory, request.controller, output, request.actions, request.first);
    }
public:
    bool arm(const WallMemory& memory, uintptr_t image, const PlayerLifetime& life, HeldActions actions, bool first) {
        InputFrame frame;
        uintptr_t instance = 0, other = 0, table = 0;
        if (!actions.buttons || !actions.valid() || !frame.read(memory, image, life) || !frame.capture() ||
            !localInputFrame(memory, image, life.level.map, life.player, frame.controller) ||
            !memory.get(image + 0x4044ad0, instance) || !instance || !memory.get(image + 0x537e670, other) ||
            instance != other || !memory.get(instance, table) || table != image + 0x260e618 ||
            !prepare(memory, image)) return false;
        AcquireSRWLockExclusive(&lock);
        next = {instance, life.level.map, life.player, frame.controller, GetTickCount64() + 100, actions, first};
        result = {};
        const bool armed = exchange(instance, table, reinterpret_cast<uintptr_t>(dispatch.methods));
        if (!armed) next = {};
        ReleaseSRWLockExclusive(&lock);
        return armed;
    }
    InputResult retire() {
        AcquireSRWLockExclusive(&lock);
        if (next.instance) result = {{}, "no local command"};
        detach();
        auto last = result;
        result = {};
        ReleaseSRWLockExclusive(&lock);
        return last;
    }
};
static FrameInput frameInput;

inline uintptr_t FrameInput::generate(uintptr_t instance, void* output, int device, const void* parameters,
    bool inhibited, int user) noexcept {
    auto& host = frameInput;
    const auto native = reinterpret_cast<Generate>(host.base + 0x46c400);
    const auto value = native(instance, output, device, parameters, inhibited, user);
    if (device || user || reinterpret_cast<uintptr_t>(_ReturnAddress()) != host.base + 0x97f55b) return value;
    AcquireSRWLockExclusive(&host.lock);
    if (host.next.instance == instance) {
        const auto request = host.next;
        if (host.detach()) host.result = host.update(request, output, inhibited);
        else host.result = {{}, "producer changed"};
    }
    ReleaseSRWLockExclusive(&host.lock);
    return value;
}
}
