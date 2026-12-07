#include "../src/game_timer_math.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

static void require(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static bool near(double actual, double expected) {
    return std::fabs(actual - expected) < .00001;
}

static void unavailableDefaults() {
    const GameTimerRow row;
    const GameTimerSnapshot snapshot;
    const GameTimerClock clock;
    require(row.state == "unavailable" && row.remaining == -1 && row.maximum == -1 &&
        snapshot.phase == "unavailable" && snapshot.rows.empty() && !clock.valid && clock.ticks == 0,
        "missing observations stay unavailable rather than becoming ready timers");
    const GameTimerRow positional{ "key", "group", "label", "active", "detail", 2 };
    require(positional.key == "key" && positional.group == "group" && positional.label == "label" &&
        positional.state == "active" && positional.detail == "detail" && positional.remaining == 2 && positional.maximum == -1,
        "existing aggregate row initialization preserves field order and unknown maximum");
    require(gameTimerTicksPerSecond == 999960.0, "the scaled game-time domain keeps its audited tick rate");
}

static void remainingAndMaximum() {
    double remaining = -1;
    require(timerRemaining(1999920, 999960, remaining) && remaining == 1, "game ticks convert to seconds");
    require(timerRemaining(0, 999960, remaining) && remaining == 0, "expired deadlines clamp to zero");
    require(timerRemaining(999960, 0, remaining, 1) && remaining == 1 &&
        !timerRemaining(999961, 0, remaining, 1), "the caller's range limit includes its endpoint only");
    remaining = 17;
    require(!timerRemaining(-1, 0, remaining) && !timerRemaining(0, -1, remaining) && remaining == 17,
        "negative clock sentinels fail without publishing a value");
    require(!timerRemaining(INT64_MAX, 0, remaining), "an unreasonable deadline is unavailable");
    require(timerRemaining(INT64_MAX, INT64_MAX - 999960, remaining) && remaining == 1,
        "large absolute timestamps retain the small remaining interval");

    GameTimerRow row;
    row.remaining = 3;
    timerSetMaximum(row, 2);
    require(row.maximum == -1, "a configured maximum below the countdown stays unknown");
    timerSetMaximum(row, 4);
    require(row.maximum == 4, "a verified maximum is retained beside remaining time");
    for (double invalid : { -1., 0., 86401., std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity() }) {
        timerSetMaximum(row, invalid);
        require(row.maximum == 4, "an invalid duration cannot replace a known maximum");
    }
    row.maximum = -1;
    timerSetMaximum(row, 2.9995);
    require(row.maximum == 3, "the existing rounding tolerance never publishes a maximum below remaining time");
    row = {};
    timerSetMaximum(row, 4);
    require(row.maximum == -1, "an unknown countdown cannot acquire a fabricated maximum");
}

static void clipDeadlines() {
    const float ordinary[]{ 1, 1, 1 };
    const float halfRate[]{ 1, 1, .5f };
    int64_t end = -1;
    require(timerLeafEnd(121, 60, 999960, ordinary, 1, end) && end == 2999880,
        "a clip counts frame intervals rather than frames");
    require(timerLeafEnd(121, 60, 999960, halfRate, 1, end) && end == 4999800,
        "clip rate scales change the actual deadline");
    require(timerLeafEnd(2, 7, 0, ordinary, .25f, end) && end == 571404,
        "native tick truncation happens before rate scaling");
    require(timerLeafEnd(2, 60, 0, ordinary, 3, end) && end == 5555,
        "the scaled native duration is truncated again before adding the start time");
    require(timerLeafEnd(2, 60, INT64_MAX - 5555, ordinary, 3, end) && end == INT64_MAX,
        "a deadline exactly at the timestamp boundary remains valid");
    end = 17;
    require(!timerLeafEnd(2, 60, INT64_MAX - 5554, ordinary, 3, end) && end == 17,
        "timestamp overflow is rejected before publishing the deadline");
    require(!timerLeafEnd(1, 60, 0, ordinary, 1, end) && !timerLeafEnd(121, 0, 0, ordinary, 1, end) &&
        !timerLeafEnd(121, 1001, 0, ordinary, 1, end) && !timerLeafEnd(121, 60, -1, ordinary, 1, end),
        "invalid frame counts, clock rates and start sentinels stay unavailable");
    require(!timerLeafEnd(65535, 1, 0, ordinary, 1, end) &&
        !timerLeafEnd(121, 60, 0, ordinary, std::numeric_limits<float>::min(), end),
        "unrepresentable native tick or scaled duration values are rejected");
    for (float invalid : { 0.f, -1.f, 101.f, std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity() }) {
        require(!timerLeafEnd(121, 60, 0, ordinary, invalid, end), "invalid or stopped clip rates stay unavailable");
    }
    for (float invalid : { 101.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() }) {
        const float scales[]{ 1, invalid, 1 };
        require(!timerLeafEnd(121, 60, 0, scales, 1, end), "nonfinite or unsupported clip scales stay unavailable");
    }
}

static void chargeThresholds() {
    const float at = .5f;
    const float below = std::nextafter(at, 0.f);
    const float above = std::nextafter(at, 1.f);
    const auto lower = stickyChargeTimers(below, .25f, 1, .125f, 0, 0);
    const auto exact = stickyChargeTimers(at, .25f, 1, .125f, 0, 0);
    const auto upper = stickyChargeTimers(above, .25f, 1, .125f, 0, 0);
    require(lower.valid && exact.valid && upper.valid && lower.capacity == 4 &&
        lower.available == 2 && exact.available == 2 && upper.available == 1,
        "adjacent float heat values preserve the native ceil charge threshold");
    require(exact.nextCharge == 2 && upper.nextCharge > 0 && upper.nextCharge < .00001,
        "crossing the charge threshold starts the next native recovery interval");

    const auto partial = stickyChargeTimers(.6f, .2f, 1, .08f, 749970, 0);
    require(partial.valid && partial.capacity == 5 && partial.available == 2 &&
        near(partial.nextCharge, 3.25) && partial.fullReload == 0,
        "partly used charges include cooling before sequential recovery");
    const auto empty = stickyChargeTimers(1, .2f, 1, .08f, 0, 1999920);
    require(empty.valid && empty.available == 0 && empty.nextCharge == 0 && empty.fullReload == 2,
        "an overheated weapon keeps a separate shared full reload");
    const auto ready = stickyChargeTimers(0, .2f, 1, .08f, 0, 0);
    require(ready.valid && ready.available == 5 && ready.nextCharge == 0 && ready.fullReload == 0,
        "a completed reload restores all charges without a countdown");
}

static void invalidChargeInputs() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float infinity = std::numeric_limits<float>::infinity();
    const int64_t tooLong = int64_t{ 999960 } * 3600 + 1;
    struct Input {
        float heat, increment, maximum, decrement;
        int64_t cooling, overheated;
    };
    const Input invalid[]{
        { nan, .25f, 1, .125f, 0, 0 }, { infinity, .25f, 1, .125f, 0, 0 },
        { .5f, nan, 1, .125f, 0, 0 }, { .5f, infinity, 1, .125f, 0, 0 },
        { .5f, .25f, nan, .125f, 0, 0 }, { .5f, .25f, infinity, .125f, 0, 0 },
        { .5f, .25f, 1, nan, 0, 0 }, { .5f, .25f, 1, infinity, 0, 0 },
        { -.5f, .25f, 1, .125f, 0, 0 }, { .5f, 0, 1, .125f, 0, 0 },
        { .5f, .25f, 0, .125f, 0, 0 }, { .5f, .25f, 1, 0, 0, 0 },
        { 1.01f, .25f, 1, .125f, 0, 0 }, { .5f, .3f, 1, .125f, 0, 0 },
        { .5f, .25f, 1, .125f, -1, 0 }, { .5f, .25f, 1, .125f, 0, -1 },
        { .5f, .25f, 1, .125f, tooLong, 0 }, { .5f, .25f, 1, .125f, 0, INT64_MAX },
        { .5f, std::numeric_limits<float>::min(), 1, .125f, 0, 0 },
        { .5f, .001f, 1, .125f, 0, 0 }
    };
    for (const auto& input : invalid) {
        require(!stickyChargeTimers(input.heat, input.increment, input.maximum, input.decrement,
            input.cooling, input.overheated).valid, "invalid charge observations cannot invent available charges or countdowns");
    }
}

static void reloadOverrides() {
    require(stickyReloadMaximum(2.5, 0, { -1, 2 }) == 2.5 && stickyReloadMaximum(2.5, 1, { -1, 2 }) == 2,
        "reload overrides use the selected heating mode and configured fallback");
    require(stickyReloadMaximum(2.5, 2, { -1, 2 }) == -1 && stickyReloadMaximum(2.5, 2, { 2, 2 }) == 2,
        "both-mode reloads require consistent known durations");
    require(stickyReloadMaximum(2.5, 2, { 2, 2.0005 }) == 2.0005 &&
        stickyReloadMaximum(2.5, 2, { 2, 2.002 }) == -1, "the existing agreement tolerance preserves the larger known duration");
    require(stickyReloadMaximum(-1, 0, { -1, 2 }) == -1 && stickyReloadMaximum(2, 3, { 2, 2 }) == -1,
        "unknown configured durations and heating modes do not invent a maximum");
    require(stickyReloadMaximum(2, 0, { std::numeric_limits<double>::quiet_NaN(), 2 }) == -1 &&
        stickyReloadMaximum(2, 1, { 2, std::numeric_limits<double>::infinity() }) == -1,
        "nonfinite overrides remain unavailable instead of using an unrelated fallback");
}

static void chargeQueues() {
    auto timers = stickyChargeTimers(.6f, .2f, 1, .08f, 749970, 0);
    auto rows = stickyChargeQueue(timers, .2f, .08f, .75, 2);
    require(rows.size() == 3, "only missing charges create queue entries");
    const double completion[]{ 3.25, 5.75, 8.25 };
    for (size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        require(row.key == "sticky_charge_" + std::to_string(i + 1) && row.group == "sticky_charges" &&
            row.label == "Charge " + std::to_string(i + 1) && row.state == "cooldown" &&
            row.detail == "Sequential recovery from the shared heat value; current recharge rate" &&
            near(row.remaining, completion[i]), "sequential queue order, labels and countdowns preserve the published contract");
    }
    require(near(rows.back().maximum, 8.25), "sequential maximum includes one cooling delay and all missing intervals");
    rows = stickyChargeQueue(timers, .2f, .08f, -1, -1);
    require(rows.size() == 3 && near(rows[0].remaining, 3.25) &&
        std::all_of(rows.begin(), rows.end(), [](const auto& row) { return row.maximum == -1; }),
        "unknown configured maxima preserve real countdowns without invented totals");

    timers = stickyChargeTimers(1, .2f, 1, .08f, 0, 1999920);
    rows = stickyChargeQueue(timers, .2f, .08f, .75, 2);
    require(rows.size() == 5 && std::all_of(rows.begin(), rows.end(), [](const auto& row) {
        return row.remaining == 2 && row.maximum == 2 &&
            row.detail == "Shared full reload: all missing charges become ready together";
    }), "a full reload gives every missing charge the same completion time");
    timers = stickyChargeTimers(0, .2f, 1, .08f, 0, 0);
    require(stickyChargeQueue(timers, .2f, .08f, .75, 2).empty(), "ready charges do not create queue entries");
    require(stickyChargeQueue({}, .2f, .08f, .75, 2).empty(), "an unavailable observation has no queue");
    require(stickyChargeQueue(timers, std::numeric_limits<float>::quiet_NaN(), .08f, .75, 2).empty() &&
        stickyChargeQueue(timers, .2f, 0, .75, 2).empty(), "an unsupported recovery interval has no queue");
}

int main() {
    unavailableDefaults();
    remainingAndMaximum();
    clipDeadlines();
    chargeThresholds();
    invalidChargeInputs();
    reloadOverrides();
    chargeQueues();
    std::puts("PASS: standalone game timer calculations: clock sentinels, native float truncations, overflow, adjacent charge thresholds, reload overrides and ordered charge queues.");
}
