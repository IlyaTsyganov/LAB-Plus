#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace player11 {
// An event payload belongs to an action, not an animation leaf. Keep an
// owned copy during a load so a later callback can distinguish unconsumed
// parameters from an event produced by the newly started action.
struct PriorActionEvent {
    uint32_t token = 0;
    float threshold = 0;
    std::vector<float> values;

    bool unchanged(uint32_t owner, float liveThreshold, const std::vector<float>& liveValues) const {
        return token && token == owner && threshold > 0 && threshold <= 1 &&
            liveThreshold == threshold && !values.empty() && values == liveValues;
    }
};

// A new action may still expose the previous event. Only an unchanged
// payload ahead of the live progress can be attributed to the old action.
// Both descriptors must already have storage of the same size.
inline bool canRestoreActionEvent(const PriorActionEvent* previous, uint32_t token,
    float liveProgress, float liveThreshold, const std::vector<float>& liveValues,
    float savedProgress, float savedThreshold, const std::vector<float>& savedValues) {
    auto finite = [](const auto& values) {
        return std::all_of(values.begin(), values.end(), [](float v) { return std::isfinite(v); });
    };
    return previous && previous->unchanged(token, liveThreshold, liveValues) &&
        liveProgress >= 0 && liveProgress < liveThreshold &&
        savedThreshold > 0 && savedThreshold <= savedProgress && savedProgress <= 1 &&
        savedValues.size() == liveValues.size() && finite(liveValues) && finite(savedValues);
}
}
