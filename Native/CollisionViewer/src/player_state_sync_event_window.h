#pragma once

#include "player_state_phase.h"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace player11 {
// Only the model index and the path within that model identify a leaf.
// Two models can play the same animation with different event declarations.
struct SyncEventLeaf {
    int model = -1;
    HandClip clip;
};

struct SyncEventMarker {
    size_t leaf = 0;
    float frame = 0;
    int16_t number = -1;
    uint32_t id = 0;
};

struct SyncEventWindow {
    int models = 0;
    std::vector<SyncEventLeaf> leaves;
    std::vector<SyncEventLeaf> silent;
    std::vector<SyncEventMarker> markers;

    // Compare the side of every point event, in both playback directions.
    // Marker order and identity matter even when the totals are identical.
    bool sameInterval(const SyncEventWindow& other) const {
        if (models < 1 || models > 64 || models != other.models || leaves.empty() ||
            leaves.size() != other.leaves.size() || silent.size() != other.silent.size() ||
            markers.size() != other.markers.size()) return false;
        for (size_t i = 0; i < silent.size(); ++i) {
            const auto& a = silent[i].clip;
            const auto& b = other.silent[i].clip;
            if (silent[i].model != other.silent[i].model || a.path != b.path || a.name != b.name ||
                a.counter != b.counter || a.start != b.start || a.lastEventFrame != b.lastEventFrame)
                return false;
        }
        for (size_t i = 0; i < leaves.size(); ++i) {
            const auto& a = leaves[i].clip;
            const auto& b = other.leaves[i].clip;
            if (leaves[i].model != other.leaves[i].model || a.path != b.path || a.name != b.name ||
                a.counter != b.counter || a.frames != b.frames || a.fps != b.fps || a.weight != b.weight)
                return false;
        }
        for (size_t i = 0; i < markers.size(); ++i) {
            const auto& a = markers[i];
            const auto& b = other.markers[i];
            if (a.leaf >= leaves.size() || a.leaf != b.leaf || a.frame != b.frame ||
                a.number != b.number || a.id != b.id) return false;
            const bool passed = leaves[a.leaf].clip.lastEventFrame >= a.frame;
            if (passed != (other.leaves[b.leaf].clip.lastEventFrame >= b.frame)) return false;
        }
        return true;
    }
};
}
