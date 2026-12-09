#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Published observations keep an unavailable value distinct from a ready timer.
struct GameTimerRow {
    std::string key;
    std::string group;
    std::string label;
    std::string state = "unavailable";
    std::string detail;
    double remaining = -1;
    double maximum = -1;
};

struct GameTimerSnapshot {
    std::string phase = "unavailable";
    std::vector<GameTimerRow> rows;
};

// This domain is scaled game time, never an operating-system stopwatch.
static constexpr double gameTimerTicksPerSecond = 999960.0;

struct GameTimerClock {
    bool valid = false;
    int64_t ticks = 0;
    std::string detail = "Game clock has not been audited for this executable";
};
