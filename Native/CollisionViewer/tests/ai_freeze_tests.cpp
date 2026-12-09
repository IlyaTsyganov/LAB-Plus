#include "ai_freeze_gate_checks.h"

int main() {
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
