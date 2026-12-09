#include "../src/ai_freeze_code.h"
#include "ai_freeze_gate_checks.h"
#include <cstring>

static void checkCodeScopes() {
    std::array<unsigned char, 128> image{};
    std::memcpy(image.data() + 16, "ABC", 3);
    std::memcpy(image.data() + 32, "DEF", 3);
    AiFreezeCodeGuard guards[]{
        {16, 3, 0xcbcc0150705c9addull, true},
        {32, 3, 0xf711b95088dcc952ull, false}
    };
    AiFreezeNativeProfile profile{1, 128, 40, 48, 64, 80, 88, guards, 2};
    size_t reads = 0;
    auto read = [&](uintptr_t rva, void* bytes, size_t length) {
        ++reads;
        if (rva > image.size() || length > image.size() - rva) return false;
        std::memcpy(bytes, image.data() + rva, length);
        return true;
    };
    checkAiGateExpect(checkAiFreezeCode(profile, false, read).matched && reads == 2,
        "acquisition validates both cvar API and AI consumer code");
    image[32] ^= 1;
    auto result = checkAiFreezeCode(profile, false, read);
    checkAiGateExpect(!result.matched && result.failedRva == 32,
        "modified AI consumer blocks acquisition and identifies its exact RVA");
    reads = 0;
    checkAiGateExpect(checkAiFreezeCode(profile, true, read).matched && reads == 1,
        "release remains possible after unrelated consumer code changes");
    image[16] ^= 1;
    result = checkAiFreezeCode(profile, true, read);
    checkAiGateExpect(!result.matched && result.failedRva == 16,
        "release never bypasses its own cvar API code guard");
    image[16] ^= 1;
    checkAiGateExpect(!checkAiFreezeCode(profile, true, [](uintptr_t, void*, size_t) { return false; }).matched,
        "unreadable cvar API is unavailable instead of accepted");
    reads = 0;
    guards[0].length = 4097;
    checkAiGateExpect(!checkAiFreezeCode(profile, true, read).matched && reads == 0,
        "oversized fingerprint is rejected before reading external data");
    guards[0].length = 3;
    guards[0].rva = 127;
    checkAiGateExpect(!checkAiFreezeCode(profile, true, read).matched && reads == 0,
        "out-of-image fingerprint range is rejected before external reads");
    guards[0].rva = 16;
    guards[0].release = false;
    checkAiGateExpect(!checkAiFreezeCode(profile, true, read).matched,
        "an empty release scope cannot authorize a setter");
    profile.guardCount = 0;
    checkAiGateExpect(!checkAiFreezeCode(profile, false, read).matched,
        "a missing guard table never becomes a compatible profile");
}

int main() {
    checkCodeScopes();
    checkAiFreezeCvarGate();
    {
        AiFreezeGameClockGate clock;
        LevelIdentity first{1, 2, "map"}, next{1, 3, "map"};
        checkAiGateExpect(!clock.observe(first, 100) && !clock.observe(first, 100),
            "first/equal game ticks never authorize global AI gate acquisition");
        checkAiGateExpect(clock.observe(first, 101), "advancing scaled gameplay authorizes acquisition");
        checkAiGateExpect(!clock.observe(first, 99) && !clock.observe(first, std::nullopt) && !clock.observe(first, 103),
            "reversal/missing sample resets clock proof");
        checkAiGateExpect(!clock.observe(next, 104) && clock.observe(next, 105),
            "world change requires fresh consecutive coherent clock samples");
        checkAiGateExpect(!clock.observe({}, 106), "unloaded level cannot authorize acquisition");
        checkAiGateExpect(!clock.observe(first, 200) && clock.observe(first, 201),
            "previous acquisition can leave an advancing same-map sample");
        // The frame owner resets the production clock gate on each accepted ON.
        // A sample from before an idle period cannot prove present progress.
        clock = AiFreezeGameClockGate{};
        checkAiGateExpect(!clock.observe(first, 500) && !clock.observe(first, 500),
            "new ON discards the old acquisition clock and rejects a stationary fresh sample");
        checkAiGateExpect(clock.observe(first, 501), "new ON needs two fresh advancing observations after idle");
    }
    {
        AiGateFixture f;
        AiFreezeGameClockGate clock;
        LevelIdentity map{10, 20, "game/sp/test"};
        f.gate.request(true);
        f.gate.poll(f.operations(), clock.observe(map, 10));
        checkAiGateExpect(!f.calls() && !f.gate.ready(), "ON waits for actual gameplay progress");
        f.gate.poll(f.operations(), clock.observe(map, 11));
        checkAiGateExpect(f.gate.ready() && f.calls() == 2, "ON acquires both observed global gates after clock proof");
        // The frame owner translates loading/map change and companion loss into
        // OFF. Global configuration release must remain possible without a map.
        const bool loadingClock = clock.observe({}, std::nullopt);
        f.gate.request(false);
        f.gate.poll(f.operations(), loadingClock);
        checkAiGateExpect(!f.gate.tracking() && !f.gate.ready() && f.calls() == 4,
            "loading OFF restores process-global state even when game clock is unavailable");
        const LevelIdentity next{30, 40, "game/sp/next"};
        f.gate.poll(f.operations(), clock.observe(next, 50));
        f.gate.poll(f.operations(), clock.observe(next, 51));
        checkAiGateExpect(!f.gate.requested() && f.calls() == 4,
            "next map clock progress never silently re-enables a released global gate");
        f.gate.request(true);
        f.gate.poll(f.operations(), true);
        checkAiGateExpect(f.gate.ready(), "explicit ON can acquire a new group after previous release");
        f.gate.request(false);
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(!f.gate.tracking() && f.calls() == 8,
            "companion OFF release restores only the newly owned overrides");
    }
    std::puts("PASS: global AI gate acquisition clock, loading release and explicit re-enable (no actor/script/FX operations)");
}
