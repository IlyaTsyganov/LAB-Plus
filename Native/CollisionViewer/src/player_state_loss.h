#pragma once

#include "player_state.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

// Observations only. A difference after a step can also be ordinary simulation
// progress. In particular, a captured event frame is not the displayed pose.
namespace player11::loss {
enum class Result { Missing, Incompatible, Skipped, Match, Different };

struct Difference {
    Result result = Result::Match;
    const char* field = "";
    double expected = 0, actual = 0;
    int index = -1;

    double delta() const { return actual - expected; }
    bool matched() const { return result == Result::Match; }

    template<class A, class B>
    void check(const char* name, A wanted, B observed, int at = -1, Result failure = Result::Different) {
        if (matched() && wanted != observed)
            *this = {failure, name, double(wanted), double(observed), at};
    }
};

inline Difference missing(bool source) {
    return {Result::Missing, source ? "live" : "source"};
}

inline Difference route(const std::optional<AnimationRoute>& x, const std::optional<AnimationRoute>& y) {
    if (!x || !y) return missing(bool(x));
    Difference d;
    d.check("index", x->index, y->index);
    d.check("length", x->nodes.size(), y->nodes.size());
    for (size_t i = 0; d.matched() && i < x->nodes.size(); ++i)
        d.check("node", x->nodes[i], y->nodes[i], int(i));
    d.check("edgeNode", x->edgeNode, y->edgeNode);
    d.check("edge", x->edge, y->edge);
    d.check("destWeb", x->destWeb, y->destWeb);
    d.check("destState", x->destState, y->destState);
    d.check("viaWeb", x->viaWeb, y->viaWeb);
    d.check("viaState", x->viaState, y->viaState);
    d.check("startFrame", x->startFrame, y->startFrame);
    d.check("interruptPath", x->interruptPath, y->interruptPath);
    d.check("interruptBlend", x->interruptBlend, y->interruptBlend);
    d.check("blendEvents", x->blendEvents, y->blendEvents);
    d.check("eventCount", x->events.size(), y->events.size());
    for (size_t i = 0; d.matched() && i < x->events.size(); ++i) {
        const auto& a = x->events[i];
        const auto& b = y->events[i];
        d.check("eventSlot", a.slot, b.slot, int(i));
        d.check("eventNum", a.number, b.number, a.slot);
        d.check("priority", a.priority, b.priority, a.slot);
        d.check("eventWeb", a.subWeb, b.subWeb, a.slot);
        d.check("eventState", a.state, b.state, a.slot);
        d.check("eventViaWeb", a.viaWeb, b.viaWeb, a.slot);
        d.check("eventViaState", a.viaState, b.viaState, a.slot);
    }
    return d;
}

struct ClipDifference {
    Difference identity, clock, weight, phase, eventFrame;
    bool matched() const {
        return identity.matched() && clock.matched() && weight.matched() &&
            phase.matched() && eventFrame.matched();
    }
};

inline ClipDifference clips(const HandClips* x, const HandClips* y,
    int64_t source, int64_t applied, int64_t tick, ClipUse use = ClipUse::Playback) {
    if (!x || !y) {
        const auto d = missing(x != nullptr);
        return {d, d, d, d, d};
    }
    if (applied < source || tick < applied || !x->valid(source, use) || !y->valid(tick, use)) {
        const Difference d{Result::Incompatible, "sample"};
        return {d, d, d, d, d};
    }
    ClipDifference d;
    d.identity.check("count", x->leaves.size(), y->leaves.size());
    d.phase.check("interrupted", x->interrupted, y->interrupted);
    // Compare contributors by graph path. Never compare clocks across resources.
    size_t paired = 0;
    for (const auto& a : x->leaves) {
        const auto found = std::find_if(y->leaves.begin(), y->leaves.end(),
            [&](const auto& b) { return a.path == b.path; });
        const int path = int(a.path);
        if (found == y->leaves.end()) {
            d.identity.check("path", a.path, 0u, path);
            continue;
        }
        const auto& b = *found;
        Difference id;
        if (a.name != b.name) id = {Result::Different, "name", 0, 0, path};
        id.check("frames", a.frames, b.frames, path);
        id.check("fps", a.fps, b.fps, path);
        if (!id.matched()) {
            if (d.identity.matched()) d.identity = id;
            continue;
        }
        ++paired;
        const auto age = (source - a.start) + (tick - applied);
        if (a.ticksPerSecond && b.ticksPerSecond) d.clock.check("ageTicks", age, tick - b.start, path);
        else if (d.clock.matched()) d.clock = {Result::Skipped, "unevaluated", 0, 0, path};
        d.weight.check("weight", a.weight, b.weight, path);
        d.phase.check("fraction", a.fraction, b.fraction, path);
        d.phase.check("rate", a.rate, b.rate, path);
        d.phase.check("wrap", a.wrap, b.wrap, path);
        d.phase.check("counter", a.counter, b.counter, path);
        for (int j = 0; j < 3; ++j) d.phase.check("scale", a.scales[j], b.scales[j], path);
        // Only project a frame for the verified unit-rate clock. A different
        // rate or fractional origin needs its own engine clock observation.
        if (tick == applied) {
            d.eventFrame.check("eventFrame", a.lastEventFrame, b.lastEventFrame, path);
        } else if (a.rate == 1 && a.fraction == -1 && a.scales[0] == 1 &&
            a.scales[1] == 1 && a.scales[2] == 1 && a.lastEventFrame >= 0 &&
            idle_detail::frame(source - a.start, a.frames, a.fps, a.wrap != 0) == a.lastEventFrame &&
            idle_detail::frame(age, a.frames, a.fps, a.wrap != 0) >= 0) {
            d.eventFrame.check("eventFrame", idle_detail::frame(age, a.frames, a.fps, a.wrap != 0),
                b.lastEventFrame, path);
        } else if (d.eventFrame.matched()) {
            d.eventFrame = {Result::Skipped, "projection"};
        }
    }
    d.weight.check("blend", x->blending, y->blending);
    if (paired != x->leaves.size() || paired != y->leaves.size()) {
        for (auto* field : {&d.clock, &d.weight, &d.phase, &d.eventFrame}) {
            if (field->matched()) *field = {Result::Skipped, "unpaired"};
        }
    }
    return d;
}

inline Difference identity(const WorldObject* a, const WorldObject* b, int index) {
    if (!a || !b) return {Result::Incompatible, "present", double(bool(a)), double(bool(b)), index};
    Difference d;
    d.check("generation", a->generation, b->generation, index, Result::Incompatible);
    d.check("id", a->id, b->id, index, Result::Incompatible);
    d.check("type", a->type, b->type, index, Result::Incompatible);
    return d;
}

template<class T>
const T* byIndex(const std::vector<T>& records, uint32_t index) {
    const auto it = std::lower_bound(records.begin(), records.end(), index,
        [](const auto& item, uint32_t key) { return item.index < key; });
    return it != records.end() && it->index == index ? &*it : nullptr;
}

inline Difference world(const WorldFrame* x, const WorldFrame* y) {
    if (!x || !y) return missing(x != nullptr);
    Difference d;
    size_t i = 0;
    for (const auto& a : x->entities) {
        const auto* b = i < y->entities.size() ? &y->entities[i] : nullptr;
        if (b && b->index < a.index) return identity(nullptr, b, int(b->index));
        const int index = int(a.index);
        auto key = identity(&a, b && b->index == a.index ? b : nullptr, index);
        if (!key.matched()) return key;
        d.check("pool", a.pool, b->pool, index);
        d.check("think", a.think, b->think, index);
        ++i;
    }
    if (i < y->entities.size()) return identity(nullptr, &y->entities[i], int(y->entities[i].index));
    d.check("capacity", x->capacity, y->capacity);
    d.check("details", x->details.size(), y->details.size());
    for (size_t j = 0; d.matched() && j < x->details.size(); ++j) {
        const auto& a = x->details[j];
        const auto& b = y->details[j];
        const int index = int(a.index);
        d.check("index", a.index, b.index, index);
        d.check("kind", unsigned(a.kind), unsigned(b.kind), index);
        d.check("state", a.state, b.state, index);
        d.check("flags", a.flags, b.flags, index);
        d.check("time", a.time, b.time, index);
        d.check("health", a.health, b.health, index);
        d.check("x", a.origin.x, b.origin.x, index);
        d.check("y", a.origin.y, b.origin.y, index);
        d.check("z", a.origin.z, b.origin.z, index);
        d.check("vx", a.velocity.x, b.velocity.x, index);
        d.check("vy", a.velocity.y, b.velocity.y, index);
        d.check("vz", a.velocity.z, b.velocity.z, index);
    }
    return d;
}

inline Difference events(const PlayerState& x, const PlayerState& y, int64_t elapsed) {
    if (!x.events || !x.world || !y.events || !y.world) return missing(x.events && x.world);
    Difference d;
    const auto& left = x.events->entries;
    const auto& right = y.events->entries;
    d.check("count", left.size(), right.size());
    bool unbound = false;
    for (size_t i = 0; d.matched() && i < left.size(); ++i) {
        const auto& a = left[i];
        const auto& b = right[i];
        d.check("serial", a.serial, b.serial, int(i));
        d.check("receiver", a.receiver, b.receiver, int(i));
        if (d.matched() && a.receiver != QueuedEvent::unbound) {
            d = identity(byIndex(x.world->entities, a.receiver), byIndex(y.world->entities, b.receiver), a.receiver);
        }
        unbound |= a.receiver == QueuedEvent::unbound;
        d.check("definition", a.definition, b.definition, int(i));
        d.check("arguments", a.arguments, b.arguments, int(i));
        d.check("remainingTicks", a.remaining - elapsed, b.remaining, int(i));
    }
    if (unbound && d.matched()) return {Result::Missing, "receiver"};
    return d;
}

struct AnimationDifference {
    Difference action, route, clock, cursor;
    ClipDifference clips;
    Result result() const {
        auto status = Result::Match;
        for (const auto* d : {&action, &route, &clock, &cursor, &clips.identity,
            &clips.clock, &clips.weight, &clips.phase, &clips.eventFrame}) {
            if (d->result == Result::Incompatible) return d->result;
            if (d->result == Result::Different || status == Result::Match ||
                (status == Result::Skipped && d->result == Result::Missing)) status = d->result;
        }
        return status;
    }

    bool matched() const { return result() == Result::Match; }
};

template<class Graph>
AnimationDifference animation(const Graph& a, const Graph& b, const HandClips* x, const HandClips* y,
    int64_t source, int64_t applied, int64_t tick) {
    AnimationDifference d;
    d.action.check("node", a.node, b.node);
    d.route = route(a.route, b.route);
    d.clock.check("ageTicks", (source - a.start) + (tick - applied), tick - b.start);
    d.clock.check("updated", tick, b.updated);
    d.clips = clips(x, y, source, applied, tick);
    return d;
}

inline const HandClips* view(const std::optional<HandClips>& c) {
    return c ? &*c : nullptr;
}

inline AnimationDifference hands(const HandPhase& a, const HandPhase& b, int64_t applied) {
    auto d = animation(a, b, view(a.clips), view(b.clips), a.sampled, applied, b.sampled);
    if (a.held != b.held) {
        d.action = {Result::Incompatible, "held", double(a.held), double(b.held)};
        const Difference skipped{Result::Skipped, "owner"};
        d.clips = {skipped, skipped, skipped, skipped, skipped};
    }
    d.action.check("switching", a.switching, b.switching);
    d.action.check("previous", a.previous, b.previous);
    d.action.check("queued", a.queued, b.queued);
    d.cursor.check("hands", a.handsEvents.cursor, b.handsEvents.cursor);
    d.cursor.check("item", a.itemEvents.cursor, b.itemEvents.cursor);
    return d;
}

inline Difference actorOwner(const WorldFrame& x, const WorldFrame& y, uint32_t index) {
    const auto* a = byIndex(x.entities, index);
    const auto* b = byIndex(y.entities, index);
    auto d = identity(a, b, int(index));
    if (!d.matched()) return d;
    d.check("pool", a->pool, b->pool, int(index), Result::Incompatible);
    const auto* left = byIndex(x.details, index);
    const auto* right = byIndex(y.details, index);
    if (!left || !right) return missing(left != nullptr);
    d.check("kind", unsigned(left->kind), unsigned(right->kind), int(index), Result::Incompatible);
    d.check("spawn", left->time, right->time, int(index), Result::Incompatible);
    d.check("life", left->state, right->state, int(index), Result::Incompatible);
    return d;
}

inline AnimationDifference actor(const ActorAnimation& a, const ActorAnimation& b,
    int64_t source, int64_t applied, int64_t tick) {
    auto d = animation(a, b, &a.clips, &b.clips, source, applied, tick);
    d.action.check("pending", a.pending, b.pending);
    d.action.check("previous", a.previous, b.previous);
    d.cursor.check("actor", a.events.cursor, b.events.cursor);
    d.clips.phase.check("channels", a.sync.size(), b.sync.size());
    for (size_t i = 0; d.clips.phase.matched() && i < a.sync.size(); ++i) {
        d.clips.phase.check("syncData", a.sync[i].data, b.sync[i].data, int(i));
        d.clips.phase.check("syncGroup", a.sync[i].group, b.sync[i].group, int(i));
        d.clips.phase.check("syncFlags", a.sync[i].flags, b.sync[i].flags, int(i));
    }
    return d;
}
}
