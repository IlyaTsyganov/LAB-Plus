#pragma once

#include <optional>
#include <string>

// Requested state is distinct from whether both owned engine gates have been
// observed. This feedback is read only on the game-frame callback.
struct AiFreezeSwitchFeedback {
    bool requested = false;
    bool observed = false;
    bool pending = false;
    bool failed = false;
    std::string detail;
};

// The engine boolean is an input/mirror, never a second owner of AI gates.
// Remembering a verified mirror suppresses echoes after automatic OFF or a
// rejected request. A pending ON remains ON until the feature owner decides.
class AiFreezeSwitchPolicy {
    int sampled = 0;
    AiFreezeSwitchFeedback latest;
public:
    std::optional<int> observe(int value, bool companionAvailable) {
        if (value != 0 && value != 1) return {};
        if (value == sampled) return {};
        sampled = value;
        return companionAvailable ? value : 0;
    }
    int feedback(const AiFreezeSwitchFeedback& state, bool companionAvailable) {
        latest = state;
        return companionAvailable && state.requested ? 1 : 0;
    }
    void mirrored(int value) { sampled = value; }
    std::string status() const {
        return std::string("requested=") + (latest.requested ? "1" : "0") +
            "; observed=" + (latest.observed ? "yes" : "no") +
            "; pending=" + (latest.pending ? "yes" : "no") +
            "; failed=" + (latest.failed ? "yes" : "no");
    }
};
