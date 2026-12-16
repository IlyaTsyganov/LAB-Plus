#pragma once

#include "game_timer_model.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// Pointer-free observations. Each timestamp belongs to the source sample,
// even when comparing it to a later simulation step.
namespace player11 {
// Inventory spawn IDs within the current player lifetime. A lowered item can
// still be visible while the destination is already the primary selection.
struct WeaponSelection {
    uint32_t primary = 0, previous = 0;

    bool valid() const { return primary && primary != previous; }
};

struct AnimEventSample {
    int cursor = -1;
    int64_t processed = 0, built = 0;
    uint8_t local = 0, ignoreEventTime = 0;

    bool valid() const {
        return cursor >= -1 && local <= 1 && ignoreEventTime <= 1;
    }
};

namespace idle_detail {
// Retail 1.1 0x5F5390 rounds elapsed ticks to float before multiplying by
// fps. The last sample duplicates frame zero on looping clips.
inline int frame(int64_t age, uint16_t frames, uint16_t fps, bool loop = true) {
    if (age < 0 || age > INT64_C(1000000000000) || frames < 2 || !fps || fps > 1000) return -1;
    const auto ticks = int64_t(float(age));
    const auto value = float(double(ticks * fps) / gameTimerTicksPerSecond);
    return loop ? int(value) % (frames - 1) : (std::min)(int(value), int(frames) - 1);
}
}

// An inactive third-person body can retain a graph whose leaf clock
// has not been evaluated. Preserve the observed zero for diagnostics.
enum class ClipUse { Playback, BodyObservation };

struct HandClip {
    uint32_t path = 0;
    std::string name;
    int64_t start = 0, ticksPerSecond = 0;
    float weight = 0, scales[3]{}, fraction = -1, rate = 0, lastEventFrame = -1;
    uint16_t frames = 0, fps = 0;
    uint8_t wrap = 0, counter = 0;

    bool valid(int64_t tick, bool includeSilent = false, ClipUse use = ClipUse::Playback) const {
        if (!path || path > 65535 || name.empty() || name.size() > 512 ||
            name.find_first_of("\r\n\0", 0, 3) != std::string::npos ||
            start < 0 || start > tick ||
            (ticksPerSecond != int64_t(gameTimerTicksPerSecond) &&
                !(use == ClipUse::BodyObservation && !ticksPerSecond && lastEventFrame == -1)) ||
            !((includeSilent ? weight >= 0 : weight > .001f) && weight <= 1.001f) || !(rate > 0 && rate <= 100) ||
            !(fraction >= -1 && fraction <= 1) || !(lastEventFrame >= -1 && lastEventFrame <= frames) ||
            frames < 2 || !fps || fps > 1000 || wrap > 1) return false;
        for (auto scale : scales) {
            if (!std::isfinite(scale) || std::abs(scale) > 100) return false;
        }
        return true;
    }
};

struct HandClips {
    static constexpr size_t limit = 8;
    uint8_t blending = 0, interrupted = 0;
    std::vector<HandClip> leaves;

    bool valid(int64_t tick, ClipUse use = ClipUse::Playback) const {
        return blending <= 1 && interrupted <= 1 && validTree(leaves, tick, false, use);
    }

    static bool validTree(const std::vector<HandClip>& leaves, int64_t tick, bool includeSilent,
        ClipUse use = ClipUse::Playback) {
        if (leaves.empty() || leaves.size() > limit) return false;
        bool playing = false;
        for (size_t i = 0; i < leaves.size(); ++i) {
            if (!leaves[i].valid(tick, includeSilent, use)) return false;
            playing |= leaves[i].weight > .001f;
            for (size_t j = 0; j < i; ++j) {
                // A leaf and one of its ancestors cannot both be playing clips.
                auto a = leaves[i].path;
                auto b = leaves[j].path;
                if (a < b) std::swap(a, b);
                while (a > b) a >>= 1;
                if (a == b) return false;
            }
        }
        return playing;
    }
};

// An inactive branch can become visible on the next step. Its source clock
// belongs to this tree, but it does not count as a playing clip.
struct ModelClocks {
    static constexpr size_t limit = HandClips::limit;
    std::vector<HandClip> hands, item;
    bool seekable = false;

    bool valid(int64_t tick) const {
        return HandClips::validTree(hands, tick, true) && HandClips::validTree(item, tick, true);
    }
};

struct ModuleAction {
    static constexpr size_t limit = 32;
    ModelClocks clocks;
    int mode = 0, chargeState = 0;
    int64_t start = -1, duration = 0;
    float progress = 0, threshold = 0;
    std::vector<float> values;

    bool valid(int64_t tick) const {
        return mode >= 0 && mode <= 1 && chargeState >= 0 && chargeState <= 6 &&
            start >= -1 && start <= tick && duration >= -1 && duration <= INT64_C(3600000000) &&
            progress >= 0 && progress <= 1 && threshold >= 0 && threshold <= 1 &&
            values.size() <= limit && std::all_of(values.begin(), values.end(),
                [](float value) { return std::isfinite(value); }) && clocks.valid(tick);
    }
};

// An observation window counts distinct simulation steps, never UI polls.
// The immutable slot does not own this schedule or any live addresses.
struct PlaybackWindow {
    unsigned slot = 0, step = 0;
    int64_t anchor = 0, last = 0;
    uint64_t operation = 0;
    bool control = false;

    bool active() const { return slot && step < 60; }

    bool sample(int64_t tick, bool cancelled) {
        if (!active()) return false;
        if (cancelled || tick < last) {
            *this = {};
            return false;
        }
        if (tick == last) return false;
        last = tick;
        ++step;
        return step == 1 || step == 10 || step == 60;
    }
};

struct ClipSync {
    int32_t data = -1;
    uint8_t group = 0, flags = 0;
};

// Shared by the first-person graph and actor graphs. Event slots describe
// where a pending notification belongs. They are never calls to replay.
struct GraphEvent {
    uint8_t slot = 0;
    int16_t subWeb = -1, state = -1, viaWeb = -1, viaState = -1;
    int32_t number = -1, priority = 0;

    bool operator==(const GraphEvent& b) const {
        return slot == b.slot && subWeb == b.subWeb && state == b.state && viaWeb == b.viaWeb &&
            viaState == b.viaState && number == b.number && priority == b.priority;
    }
};

struct AnimationRoute {
    int16_t index = -1, edgeNode = -1, edge = -1;
    int16_t destWeb = -1, destState = -1, viaWeb = -1, viaState = -1;
    int32_t startFrame = 0, interruptPath = 0, interruptBlend = 0, blendEvents = 0;
    std::vector<int16_t> nodes;
    std::vector<GraphEvent> events;

    uint16_t pending() const {
        uint16_t mask = 0;
        for (const auto& event : events) if (event.slot < 11) mask |= uint16_t(1u << event.slot);
        return mask;
    }

    bool valid(int16_t node) const {
        if (node < 0 || nodes.size() > 32 || events.size() > 11 || index < -1 ||
            index >= int(nodes.size()) ||
            (index >= 0 && nodes[index] != node &&
                !(edge == INT16_MAX && index > 0 && nodes[index - 1] == node)) ||
            edgeNode < -1 || edge < -1 || destWeb < -1 || destState < -1 ||
            viaWeb < -1 || viaState < -1 || startFrame < -1 || startFrame > 65535) return false;
        for (auto value : nodes) if (value < 0) return false;
        int previous = -1;
        for (const auto& e : events) {
            if (e.slot <= previous || e.slot >= 11 || e.number < 0 || e.priority < 0 ||
                e.subWeb < -1 || e.state < -1 || e.viaWeb < -1 || e.viaState < -1) return false;
            previous = e.slot;
        }
        return true;
    }

    bool operator==(const AnimationRoute& b) const {
        return index == b.index && edgeNode == b.edgeNode && edge == b.edge && destWeb == b.destWeb &&
            destState == b.destState && viaWeb == b.viaWeb && viaState == b.viaState &&
            startFrame == b.startFrame && interruptPath == b.interruptPath &&
            interruptBlend == b.interruptBlend && blendEvents == b.blendEvents &&
            nodes == b.nodes && events == b.events;
    }
};

// One base animation graph per live actor. Its clock belongs to WorldFrame.
struct ActorAnimation {
    static constexpr size_t limit = 128;
    uint32_t index = 0;
    int16_t node = -1, previous = -1;
    int64_t start = 0, updated = 0;
    uint16_t pending = 0;
    AnimEventSample events;
    HandClips clips;
    std::vector<ClipSync> sync;
    std::optional<AnimationRoute> route;

    bool valid(int64_t tick) const {
        if (node < 0 || previous < -1 || start < 0 || updated < start || updated > tick ||
            pending >= (1u << 11) || !events.valid() || !clips.valid(tick) ||
            sync.size() != clips.leaves.size() ||
            (route && (!route->valid(node) || route->pending() != pending))) return false;
        for (const auto& channel : sync) if (channel.data < -1) return false;
        return true;
    }
};

// Source-time charge and the second visible model of the 1.1 Ballista.
// Numbers describe the active mod. No handles to effects, audio or lists
// survive the frame. The hands graph can lead the charge by one game step.
struct BladeCharge {
    static constexpr size_t limit = 32;
    uint32_t token = 0;
    int32_t mode = 0, count = 0, state = 0, previous = 0;
    float percent = 0, last = 0, discharge = 0, trigger = 0;
    int64_t start = -1, duration = 0, lastDuration = -1, nominal = 0, once = -1;
    uint8_t playing = 0, fx = 0;
    std::vector<float> values;
    std::optional<HandClips> model;

    bool valid(int64_t tick) const {
        constexpr int64_t minute = int64_t(gameTimerTicksPerSecond) * 60;
        auto unit = [](float x) { return x >= 0 && x <= 1; };
        if (!token || mode < 0 || mode > 1 || count < 0 || state < 0 || state > 5 ||
            previous < 0 || previous > 5 || !unit(percent) || !unit(last) ||
            !unit(discharge) || !unit(trigger) || playing > 1 || fx > 1 ||
            start < -1 || start > tick || duration < 0 || duration > minute ||
            lastDuration < -1 || lastDuration > minute || nominal <= 0 || nominal > minute ||
            once < -1 || once > minute || values.size() > limit || (model && !model->valid(tick))) return false;
        // The game stores heterogeneous event parameters here. The first
        // three in a retail sample were 800.667, 16.6667 and 1.66667.
        for (auto v : values) if (!std::isfinite(v)) return false;
        return true;
    }
};

// Source facts for resuming the last leg of a graph route. No references
// to the animator, its cache, queued events or mutable leaf storage.
struct GraphTail {
    int64_t previousStart = 0;
    int32_t cost = 0, changeId = 0;
    uint64_t models = 0;
};

// Signature of a homogeneous marker sequence and position in the
// current cycle. Never used to recreate or dispatch events.
struct LoopPrefix {
    uint64_t signature = 0;
    uint8_t count = 0;
};

struct HandPhase {
    int16_t node = -1, previous = -1, pathIndex = -1;
    int pathSize = 0;
    int64_t sampled = 0, start = 0, updated = 0;
    uint32_t held = 0;
    bool switching = false, queued = false;
    AnimEventSample handsEvents, itemEvents;
    std::optional<HandClips> clips;
    std::optional<AnimationRoute> route;
    std::optional<HandClips> itemClips;

    bool valid(int64_t tick) const {
        return node >= 0 && previous >= -1 && pathSize >= 0 && pathSize <= 32 &&
            pathIndex >= -1 && pathIndex < pathSize && start >= 0 && start <= sampled &&
            sampled <= tick && handsEvents.valid() && itemEvents.valid() &&
            (!clips || clips->valid(sampled)) && (!itemClips || itemClips->valid(sampled)) &&
            (!route || (route->valid(node) && route->index == pathIndex && int(route->nodes.size()) == pathSize));
    }

    int64_t elapsed() const { return sampled - start; }

    std::string describe() const {
        std::ostringstream result;
        result << "tick=" << sampled << " node=" << node << " prev=" << previous
            << " elapsedTicks=" << elapsed() << " update=" << updated
            << " path=" << pathIndex << "/" << pathSize << " held=" << held
            << " switching=" << switching << " queued=" << queued;
        auto events = [&](const char* name, const AnimEventSample& sample) {
            result << " " << name << "(cursor=" << sample.cursor << " built=" << sample.built
                << " processed=" << sample.processed << " local=" << int(sample.local)
                << " ignoreTime=" << int(sample.ignoreEventTime) << ")";
        };
        events("hands", handsEvents);
        events("item", itemEvents);
        if (clips) {
            result << " blend=" << int(clips->blending) << " clips=" << clips->leaves.size();
            for (const auto& clip : clips->leaves) {
                const auto slash = clip.name.find_last_of('/');
                result << " [" << clip.path << " " << clip.name.substr(slash == std::string::npos ? 0 : slash + 1)
                    << " ticks=" << sampled - clip.start << " weight=" << clip.weight
                    << " eventFrame=" << clip.lastEventFrame << "]";
            }
        } else {
            result << " clips=unavailable";
        }
        return result.str();
    }
};

}
