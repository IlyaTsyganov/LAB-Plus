#pragma once

#include "game_timer_model.h"
#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

static bool timerRemaining(int64_t deadline, int64_t now, double& remaining, double limit = 86400) {
    if (deadline < 0 || now < 0) {
        return false;
    }
    remaining = deadline <= now ? 0 : double(deadline - now) / gameTimerTicksPerSecond;
    return std::isfinite(remaining) && remaining <= limit;
}

static void timerSetMaximum(GameTimerRow& row, double duration) {
    if (std::isfinite(duration) && duration > 0 && duration <= 86400 &&
        row.remaining >= 0 && duration + .001 >= row.remaining) {
        row.maximum = std::max(duration, row.remaining);
    }
}

// The engine's end-time calculation for a clamped idMD6LeafPlay, audited in
// 5.1 at 0x627900 / 0x605e60. This describes the current clip, not future nodes
// in an animation web or the predicted end of a whole sequence.
static bool timerLeafEnd(uint16_t frames, uint16_t fps, int64_t start,
                         const float (&scales)[3], float rateScale, int64_t& end) {
    if (frames < 2 || !fps || fps > 1000 || start < 0 || !std::isfinite(rateScale)) {
        return false;
    }
    for (float value : scales) {
        if (!std::isfinite(value) || fabsf(value) > 100) {
            return false;
        }
    }
    float effective = (((scales[2] * scales[0]) - 1.f) * scales[1] + 1.f) * rateScale;
    if (!std::isfinite(effective) || effective <= 0 || effective > 100) {
        return false;
    }
    float seconds = (float(frames) - 1.f) / float(fps);
    float ticks = float(gameTimerTicksPerSecond) * seconds;
    if (!std::isfinite(ticks) || ticks <= 0 || ticks >= float(INT32_MAX)) {
        return false;
    }
    // Both integer truncations and their position in this float calculation
    // follow the engine; postponing either conversion changes some deadlines.
    float duration = (1.f / effective) * float(static_cast<int32_t>(ticks));
    if (!std::isfinite(duration) || duration < 0 || duration >= float(INT32_MAX) ||
        start > INT64_MAX - static_cast<int32_t>(duration)) {
        return false;
    }
    end = start + static_cast<int32_t>(duration);
    return true;
}

struct StickyChargeTimers {
    bool valid = false;
    int capacity = 0;
    int available = 0;
    double nextCharge = 0;
    double fullReload = 0;
};

static double stickyReloadMaximum(double configured, int heatFireMode,
                                  const std::array<double, 2>& overrides) {
    auto mode = [&](unsigned index) {
        double value = overrides[index];
        if (!std::isfinite(value)) {
            return -1.;
        }
        if (value == -1) {
            value = configured;
        }
        return std::isfinite(value) && value >= 0 && value <= 3600 ? value : -1.;
    };
    if (heatFireMode == 0 || heatFireMode == 1) {
        return mode(static_cast<unsigned>(heatFireMode));
    }
    if (heatFireMode == 2) {
        double first = mode(0);
        double second = mode(1);
        if (first >= 0 && second >= 0 && fabs(first - second) < .001) {
            return std::max(first, second);
        }
    }
    return -1;
}

static StickyChargeTimers stickyChargeTimers(float heat, float increment, float maximum,
                                            float decrement, int64_t cooling, int64_t overheated) {
    StickyChargeTimers result;
    if (!std::isfinite(heat) || !std::isfinite(increment) || !std::isfinite(maximum) ||
        !std::isfinite(decrement) || heat < 0 || increment <= 0 || maximum <= 0 ||
        heat > maximum + .0001f || decrement <= 0 || cooling < 0 || overheated < 0 ||
        cooling > int64_t(gameTimerTicksPerSecond * 3600) ||
        overheated > int64_t(gameTimerTicksPerSecond * 3600)) {
        return result;
    }
    float count = maximum / increment;
    float rounded = roundf(count);
    if (!std::isfinite(count) || rounded < 1 || rounded > 100 || fabsf(count - rounded) > .001f) {
        return result;
    }
    result.capacity = static_cast<int>(rounded);
    // Same single-precision ceil used by the weapon's heat/charge HUD.
    int used = std::clamp(static_cast<int>(ceilf(heat / increment)), 0, result.capacity);
    result.available = result.capacity - used;
    if (overheated > 0) {
        result.available = 0;
        result.fullReload = double(overheated) / gameTimerTicksPerSecond;
    } else if (used > 0) {
        float untilNext = std::max(0.f, heat - float(used - 1) * increment);
        result.nextCharge = double(cooling) / gameTimerTicksPerSecond + double(untilNext) / decrement;
        if (!std::isfinite(result.nextCharge) || result.nextCharge > 3600) {
            return StickyChargeTimers{};
        }
    }
    result.valid = true;
    return result;
}

static std::vector<GameTimerRow> stickyChargeQueue(const StickyChargeTimers& timers, float increment,
                                                 float decrement, double coolingMaximum, double reloadMaximum) {
    std::vector<GameTimerRow> result;
    if (!timers.valid || timers.available < 0 || timers.available > timers.capacity || timers.capacity > 100 ||
        !std::isfinite(increment) || !std::isfinite(decrement) || increment <= 0 || decrement <= 0) {
        return result;
    }
    const double interval = double(increment) / decrement;
    if (!std::isfinite(interval) || interval <= 0 || interval > 3600) {
        return result;
    }
    const int missing = timers.capacity - timers.available;
    for (int i = 0; i < missing; ++i) {
        const bool shared = timers.fullReload > 0;
        GameTimerRow row;
        row.key = "sticky_charge_" + std::to_string(i + 1);
        row.group = "sticky_charges";
        row.label = "Charge " + std::to_string(i + 1);
        row.state = "cooldown";
        row.remaining = shared ? timers.fullReload : timers.nextCharge + double(i) * interval;
        row.detail = shared ? "Shared full reload: all missing charges become ready together" :
            "Sequential recovery from the shared heat value; current recharge rate";
        if (shared) {
            timerSetMaximum(row, reloadMaximum);
        } else if (coolingMaximum >= 0) {
            timerSetMaximum(row, coolingMaximum + double(i + 1) * interval);
        }
        result.push_back(std::move(row));
    }
    return result;
}
