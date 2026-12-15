#pragma once

#include "player_state_world.h"
#include "player_state_sync_event_window.h"
#include <algorithm>
#include <array>
#include <string>
#include <bitset>
#include <cmath>
#include <optional>

namespace player11 {
// The map slot and the managed reference are separate identity checks.
// No address or event dispatch crosses this boundary.
struct SyncMember {
    WorldObject entity;
    int64_t spawned = 0;

    bool same(const SyncMember& other) const {
        // The entity table is compacted during a scene. Each sample
        // resolves the managed reference again before comparing identities.
        return entity.id == other.entity.id && entity.generation == other.entity.generation &&
            entity.type == other.entity.type && entity.pool == other.entity.pool && spawned == other.spawned;
    }
};

struct SyncRole {
    int type = -1, index = -1;
    bool thirdPerson = false;
    std::optional<SyncMember> instance, target;
};

struct SyncScene {
    SyncMember controller, player;
    std::vector<SyncRole> participants;
    int64_t tick = 0, start = 0, updated = 0;
    int16_t node = -1;
    int camera = -1;
    AnimEventSample events;
    std::string animation;
    std::optional<HandClips> clips;

    bool sameCast(const SyncScene& other) const {
        if (!controller.same(other.controller) || !player.same(other.player) ||
            participants.size() != other.participants.size()) return false;
        auto same = [](const auto& a, const auto& b) {
            return a && b ? a->same(*b) : !a && !b;
        };
        for (size_t i = 0; i < participants.size(); ++i) {
            const auto& a = participants[i];
            const auto& b = other.participants[i];
            if (a.type != b.type || a.index != b.index || a.thirdPerson != b.thirdPerson ||
                !same(a.instance, b.instance) || !same(a.target, b.target)) return false;
        }
        return true;
    }
};

// A controller can become visible one tick before the engine builds its
// first tree. Keep the original save exclusive until that particular tree
// arrives. Never turn its disappearance into an ordinary movement save.
struct FirstSyncTick {
    unsigned slot = 0;
    uint64_t operation = 0, requested = 0;
    SyncMember controller, player;

    static constexpr int64_t limit = 200000;
    static bool entering(const SyncScene& s) {
        return s.controller.spawned >= 0 && s.tick >= s.controller.spawned &&
            s.tick - s.controller.spawned <= limit;
    }
    static bool unbuilt(const SyncScene& s) {
        return s.controller.entity.id && s.tick == s.controller.spawned && !s.events.built && !s.clips;
    }
    bool matches(const SyncScene& s, uint64_t now) const {
        return slot && now >= requested && now - requested <= uint64_t(limit / 1000) && entering(s) &&
            controller.same(s.controller) && player.same(s.player);
    }
};

inline bool mutedSyncInput(const HandClip& c, int64_t tick) {
    if (c.weight != 0 || !c.path || c.path > 65535 || c.name.size() > 512) return false;
    if (c.name.empty()) return c.path == 1 && c.lastEventFrame == -1;
    return c.valid(tick, true) || (c.lastEventFrame == -1 && c.start >= 0 && c.start <= tick);
}

// A row identifies one occurrence in the declaration, never an address.
// Its timestamps belong to the simulation in which the event was observed.
// They can predate the current leaf start after a previous rewind.
struct SyncOccurrence {
    uint16_t marker = 0;
    int64_t start = 0, triggered = 0;
};

struct SyncTrack {
    uint16_t leaf = 0;
    uint32_t owner = 0;
    std::vector<SyncOccurrence> rows;
    bool local = false;
};

// Only values from the accepted interaction survive controller teardown.
// The engine must create a new request ID, participants and animation web.
struct SyncEntry {
    std::string interaction, subweb, state;
    std::array<float, 12> transform{}; // position followed by the three basis vectors
    float priority = 0;
    bool slowMotion = false;

    static bool name(const std::string& value) {
        return !value.empty() && value.size() <= 255 &&
            std::all_of(value.begin(), value.end(), [](unsigned char ch) {
                return ch >= 32 && ch < 127 && ch != '?';
            });
    }

    bool valid() const {
        if (!name(interaction) || !name(subweb) || !name(state) || slowMotion ||
            !(priority >= 0 && priority <= 1e6f)) return false;
        const auto& t = transform;
        for (auto v : t) if (!(std::abs(v) <= 1e6f)) return false;
        for (int i = 3; i < 12; i += 3) {
            for (int j = i; j < 12; j += 3) {
                const auto dot = t[i] * t[j] + t[i + 1] * t[j + 1] + t[i + 2] * t[j + 2];
                if (std::abs(dot - (i == j ? 1.f : 0.f)) > .002f) return false;
            }
        }
        const auto determinant = t[3] * (t[7] * t[11] - t[8] * t[10]) -
            t[4] * (t[6] * t[11] - t[8] * t[9]) + t[5] * (t[6] * t[10] - t[7] * t[9]);
        return std::abs(determinant - 1.f) <= .003f;
    }
};

// A live-scene slot carries no physics checkpoint and no engine addresses.
// Bindings disambiguate master, melee and saved references to the same owner.
struct SyncFrame {
    static constexpr size_t maxLeaves = 128;
    SyncScene scene;
    SyncEventWindow window;
    uint8_t bindings = 0;
    std::vector<float> health;
    std::vector<SyncTrack> tracks;
    std::optional<SyncEntry> entry;

    static const SyncTrack* findTrack(const std::vector<SyncTrack>& history, size_t leaf) {
        for (const auto& t : history) if (t.leaf == leaf) return &t;
        return nullptr;
    }

    const SyncTrack* track(size_t leaf) const { return findTrack(tracks, leaf); }

    bool validTrack(const SyncTrack& t) const {
        if (!t.owner || t.leaf >= window.leaves.size() || t.rows.size() > 256 ||
            window.markers.size() > 4096) return false;
        if (t.owner != scene.controller.entity.id && std::none_of(scene.participants.begin(),
            scene.participants.end(), [&](const SyncRole& role) {
                return role.instance && role.instance->entity.id == t.owner;
            })) return false;
        size_t expected = 0;
        for (size_t i = 0; i < window.markers.size(); ++i)
            if (window.markers[i].leaf == t.leaf && window.passed(i)) ++expected;
        if (expected != t.rows.size()) return false;
        // Some participants use client-local time. Only recognize an
        // aligned clock when the handler still has a row starting exactly
        // at controller birth. The reader also checks its current tick.
        if (t.local && std::none_of(t.rows.begin(), t.rows.end(), [&](const auto& row) {
            return row.start == scene.controller.spawned;
        })) return false;
        std::bitset<4096> seen;
        for (const auto& row : t.rows) {
            if (row.marker >= window.markers.size() || seen[row.marker] ||
                window.markers[row.marker].leaf != t.leaf || !window.passed(row.marker) ||
                row.start < 0 || row.start > row.triggered || row.triggered > scene.tick ||
                row.triggered < scene.controller.spawned) return false;
            // Advancing a fresh controller shifts its clip start behind its
            // birth. Only the exact play clock can explain an earlier start.
            if (row.start < scene.controller.spawned && row.start != window.leaves[t.leaf].clip.start)
                return false;
            seen.set(row.marker);
        }
        return true;
    }

    bool blendingIn() const {
        return std::any_of(window.leaves.begin(), window.leaves.end(), [](const auto& leaf) {
            return leaf.clip.weight > .001f && leaf.clip.weight < 1;
        });
    }

    bool valid() const {
        const auto& s = scene;
        if (!bindings || bindings > 7 || s.tick < 0 || s.tick > INT64_C(31536000000000) || !s.controller.entity.id ||
            !s.player.entity.id || s.controller.spawned < 0 || s.controller.spawned > s.tick ||
            s.node < 0 || s.start < -1 || s.start > s.tick || s.updated != s.tick ||
            !s.events.valid() || s.events.built != s.tick || s.events.local ||
            s.animation.empty() || s.animation.size() > 512 || s.participants.empty() ||
            s.participants.size() > 32 || !s.clips || !s.clips->valid(s.tick) ||
            s.clips->interrupted || s.clips->blending || health.size() != 1 + 2 * s.participants.size() ||
            !(health.front() > 0) || window.models <= 0 || window.models > 64 ||
            window.leaves.empty() || window.leaves.size() > maxLeaves || window.silent.size() > maxLeaves ||
            window.leaves.front().model != 0 || window.markers.size() > 4096) return false;
        for (auto v : health) if (!(v >= 0 && v <= 1e9f)) return false;
        for (const auto& role : s.participants) {
            if (role.type < 0 || role.index < 0 || role.index >= 32) return false;
        }
        int prior = -1;
        size_t base = 0;
        for (const auto& leaf : window.leaves) {
            const auto& c = leaf.clip;
            if (leaf.model < prior || leaf.model >= window.models || !c.valid(s.tick) ||
                c.wrap || c.rate != 1 || c.fraction != -1 || c.scales[0] != 1 ||
                c.scales[1] != 1 || c.scales[2] != 1 || c.weight != 1 ||
                c.lastEventFrame != float(idle_detail::frame(s.tick - c.start, c.frames, c.fps, false)))
                return false;
            if (!leaf.model) {
                if (base >= s.clips->leaves.size()) return false;
                const auto& b = s.clips->leaves[base++];
                if (b.name != c.name || b.path != c.path || b.counter != c.counter ||
                    b.start != c.start || b.lastEventFrame != c.lastEventFrame) return false;
            }
            prior = leaf.model;
        }
        if (base != s.clips->leaves.size() || s.animation != window.leaves.front().clip.name) return false;
        for (const auto& leaf : window.silent) {
            const auto& c = leaf.clip;
            if (leaf.model < 0 || leaf.model >= window.models || !mutedSyncInput(c, s.tick)) return false;
        }
        for (const auto& marker : window.markers) {
            if (marker.leaf >= window.leaves.size() || marker.id == UINT32_MAX ||
                marker.number < 0 || marker.number > 4095 ||
                !(marker.frame >= 0 && marker.frame < window.leaves[marker.leaf].clip.frames)) return false;
        }
        if (tracks.size() > 33 || (entry && (tracks.empty() || !entry->valid()))) return false;
        std::bitset<maxLeaves> seen;
        for (const auto& t : tracks) {
            if (!validTrack(t) || seen[t.leaf]) return false;
            seen.set(t.leaf);
        }
        return true;
    }
};

// A requested clock position and the observed handler bindings can come
// from different ticks. Only a verified repeat may pair them separately.
class SyncSeekTarget {
    friend class RepeatedPhase;
    const std::vector<SyncTrack>& history;

    SyncSeekTarget(const SyncFrame& clocks, const std::vector<SyncTrack>& owners)
        : history(owners), phase(clocks) {}

public:
    const SyncFrame& phase;

    SyncSeekTarget(const SyncFrame& frame) : SyncSeekTarget(frame, frame.tracks) {}
    const SyncTrack* track(size_t leaf) const { return SyncFrame::findTrack(history, leaf); }
};
}
