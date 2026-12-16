#pragma once

#include "player_state_loss.h"
#include <iomanip>
#include <locale>
#include <sstream>

namespace player11::loss {
inline std::ostream& operator<<(std::ostream& out, const Difference& d) {
    switch (d.result) {
    case Result::Match: return out << "match";
    case Result::Missing: return out << "missing." << d.field;
    case Result::Skipped: return out << "skipped." << d.field;
    case Result::Incompatible: out << "incompatible."; break;
    case Result::Different: out << "diff."; break;
    }
    out << d.field;
    if (d.index >= 0) out << '[' << d.index << ']';
    if (d.expected != d.actual)
        out << '(' << d.expected << "->" << d.actual << ",d=" << d.delta() << ')';
    return out;
}

inline std::ostream& operator<<(std::ostream& out, const ClipDifference& d) {
    if (d.matched() || d.identity.result == Result::Missing) return out << d.identity;
    return out << "{id=" << d.identity << " clock=" << d.clock << " weight=" << d.weight
        << " phase=" << d.phase << " event=" << d.eventFrame << '}';
}

inline std::ostream& operator<<(std::ostream& out, const AnimationDifference& d) {
    if (d.matched()) return out << "match";
    return out << "{action=" << d.action << " route=" << d.route << " clock=" << d.clock
        << " cursor=" << d.cursor << " clips=" << d.clips << '}';
}

inline std::string traversalDifference(const PlayerState& saved, const PlayerState& live, int64_t anchor) {
    using namespace traversal;
    if (!saved.traversal || !live.traversal) return saved.traversal ? "missing.live" : "missing.source";
    const auto& a = *saved.traversal;
    const auto& b = *live.traversal;
    Difference state, binding, clock, kinematics;
    state.check("active", a.mask(), b.mask(), -1, Result::Incompatible);
    for (unsigned i = 0; i < Count; ++i) {
        if (!a.phases[i] || !b.phases[i]) continue;
        const auto& x = *a.phases[i];
        const auto& y = *b.phases[i];
        state.check(ranges[i].name, x.state, y.state);
        state.check("previous", x.previous, y.previous, int(i));
        state.check("next", x.next, y.next, int(i));
        state.check("transition", x.transition, y.transition, int(i));
    }
    state.check("shared", a.shared, b.shared);
    state.check("movement", a.movement, b.movement);
    state.check("inhibit", a.inhibit, b.inhibit);
    state.check("hideHands", a.hideHands, b.hideHands);
    state.check("ledgePlaying", a.ledgePlaying, b.ledgePlaying);
    state.check("barPlaying", a.barPlaying, b.barPlaying);
    auto point = [](Difference& d, const char* name, Vec3 x, Vec3 y) {
        d.check(name, x.x, y.x, 0);
        d.check(name, x.y, y.y, 1);
        d.check(name, x.z, y.z, 2);
    };
    const auto delta = anchor - saved.tick;
    auto time = [&](const char* name, int64_t x, int64_t y) {
        clock.check(name, x > 0 ? x + delta : x, y);
    };
    if (a.phases[Ledge] && b.phases[Ledge]) {
        point(binding, "destination", a.ledge.destination, b.ledge.destination);
        point(kinematics, "align", a.ledge.align, b.ledge.align);
        state.check("handsSeed", a.ledge.seed, b.ledge.seed);
        time("grabId", a.ledge.serial, b.ledge.serial);
        // Until release, end may still be the previous grab's timestamp.
        time("grabStart", a.ledge.start, b.ledge.start);
        if (a.ledge.end >= a.ledge.serial || b.ledge.end >= b.ledge.serial)
            time("grabEnd", a.ledge.end, b.ledge.end);
    }
    if (a.phases[WallGrab] && b.phases[WallGrab]) {
        point(binding, "grabNormal", a.grab.normal, b.grab.normal);
        point(kinematics, "grabAlign", a.grab.align, b.grab.align);
        time("mount", a.grab.mount, b.grab.mount);
        time("dismount", a.grab.dismount, b.grab.dismount);
    }
    if (a.phases[Climb] && b.phases[Climb]) {
        binding.check("mover", a.climb.mover, b.climb.mover);
        if (binding.matched() && a.climb.mover) binding = {Result::Skipped, "moverIdentity"};
        point(binding, "wall", a.climb.anchor, b.climb.anchor);
        point(binding, "normal", a.climb.normal, b.climb.normal);
        point(kinematics, "moveDir", a.climb.direction, b.climb.direction);
        kinematics.check("speed", a.climb.speed, b.climb.speed);
        point(kinematics, "view", a.climb.view, b.climb.view);
        point(kinematics, "angles", a.climb.angles, b.climb.angles);
        state.check("animation", a.climb.anim, b.climb.anim);
        time("attached", a.climb.attached, b.climb.attached);
        time("animation", a.climb.animation, b.climb.animation);
        time("moving", a.climb.moving, b.climb.moving);
    }
    if (a.phases[Gravity] && b.phases[Gravity]) {
        point(binding, "gravityWall", a.gravity.anchor, b.gravity.anchor);
        point(binding, "gravityNormal", a.gravity.normal, b.gravity.normal);
        point(kinematics, "gravityDir", a.gravity.direction, b.gravity.direction);
        time("disconnect", a.gravity.disconnect, b.gravity.disconnect);
    }
    if (a.phases[Spring] && b.phases[Spring]) {
        point(binding, "springGround", a.spring.ground, b.spring.ground);
        point(kinematics, "springVelocity", a.spring.velocity, b.spring.velocity);
        time("spring", a.spring.next, b.spring.next);
    }
    if (a.phases[Bar] && b.phases[Bar]) {
        binding.check("trigger", a.bar.trigger, b.bar.trigger);
        point(binding, "barOrigin", a.bar.origin, b.bar.origin);
        point(binding, "barOffset", a.bar.offset, b.bar.offset);
        for (size_t i = 0; i < a.bar.axis.size(); ++i)
            point(binding, "barAxis", a.bar.axis[i], b.bar.axis[i]);
        point(kinematics, "barVelocity", a.bar.velocity, b.bar.velocity);
        time("barNext", a.bar.next, b.bar.next);
        time("barId", a.bar.serial, b.bar.serial);
    }
    if (a.ledgePlaying && b.ledgePlaying) time("bodyLedge", a.ledgeStamp, b.ledgeStamp);
    if (a.barPlaying && b.barPlaying) time("bodyBar", a.barStamp, b.barStamp);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(12) << "state=" << state << " anchor=" << binding
        << " time=" << clock << " motion=" << kinematics;
    if (!a.body || !b.body) out << " body=" << missing(bool(a.body));
    else {
        Difference body;
        body.check("node", a.body->node, b.body->node);
        body.check("start", a.body->start + delta, b.body->start);
        out << " body=" << body << " route=" << route(a.body->route, b.body->route)
            << " clips=" << clips(view(a.body->clips), view(b.body->clips), saved.tick, anchor, live.tick,
                ClipUse::BodyObservation);
    }
    return out.str();
}

struct Operation {
    uint64_t id;
    unsigned slot;
    uint64_t revision;
    int64_t source;
    int64_t applied = -1;

    std::string prefix(const char* stage) const {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << "State audit op=" << id << " slot=" << slot << " rev=";
        if (revision) out << revision;
        else if (source >= 0) out << "import-" << source;
        else out << "none";
        out << " source=" << source << " applied=" << applied << " stage=" << stage << ' ';
        return out.str();
    }
};

inline std::string coverage(const PlayerState& s) {
    std::ostringstream out;
    out << "player=read hands=" << (s.handPhase ? "read" : "missing")
        << " route=" << (s.handPhase && s.handPhase->route ? "read" : "missing")
        << " clips=" << (s.handPhase && s.handPhase->clips ? "read" : "missing")
        << " item=" << (s.handPhase && s.handPhase->itemClips ? "read" : "missing")
        << " charge=" << (s.blade ? "read" : "missing")
        << " moduleAction=" << (!s.moduleAction ? "missing" : s.moduleAction->clocks.seekable ? "ready" : "read")
        << " actionClocks=" << (s.actionDeadlines ? "read" : "missing")
        << " world=" << (s.world ? std::to_string(s.world->entities.size()) : "missing")
        << " actorGraphs=" << (s.actorAnimations.empty() ? "missing" : std::to_string(s.actorAnimations.size()))
        << " events=" << (s.events ? std::to_string(s.events->entries.size()) : "missing");
    return out.str();
}

inline void reportActors(std::ostream& out, const PlayerState& saved, const PlayerState& live, int64_t anchor) {
    if (!saved.world || !live.world || saved.actorAnimations.empty()) {
        out << " actorGraphs=" << missing(saved.world && !saved.actorAnimations.empty());
        return;
    }
    size_t matches = 0, absent = 0, incompatible = 0, changed = 0, skipped = 0;
    auto count = [&](Result result) -> size_t& {
        switch (result) {
        case Result::Match: return matches;
        case Result::Different: return changed;
        case Result::Skipped: return skipped;
        case Result::Incompatible: return incompatible;
        default: return absent;
        }
    };
    // Keep one example of each outcome even on crowded maps.
    for (const auto& a : saved.actorAnimations) {
        auto owner = actorOwner(*saved.world, *live.world, a.index);
        const auto* b = byIndex(live.actorAnimations, a.index);
        if (!owner.matched() || !b) {
            if (owner.matched()) owner = missing(true);
            if (++count(owner.result) == 1) out << " ai[" << a.index << "]=" << owner;
            continue;
        }
        auto graph = actor(a, *b, saved.tick, anchor, live.tick);
        if (++count(graph.result()) == 1) {
            out << " ai[" << a.index << "]=" << graph;
            const auto* target = byIndex(saved.world->details, a.index);
            const auto* actual = byIndex(live.world->details, a.index);
            const double dx = actual->origin.x - target->origin.x;
            const double dy = actual->origin.y - target->origin.y;
            const double dz = actual->origin.z - target->origin.z;
            out << " hpDelta=" << actual->health - target->health
                << " distanceM=" << std::sqrt(dx * dx + dy * dy + dz * dz);
        }
    }
    out << " actorGraphs(match/diff/missing/incompatible/skipped)=" << matches << '/' << changed << '/'
        << absent << '/' << incompatible << '/' << skipped;
}

// These comparisons do not authorize any write. Compare the same absolute
// deadlines after rebasing and show ordinary motion relative to S separately.
inline std::string compare(const PlayerState& saved, const PlayerState& live, int64_t anchor) {
    if (!(saved.life == live.life) || anchor < saved.tick || live.tick < anchor ||
        (live.world && live.world->tick != live.tick) || (saved.world && saved.world->tick != saved.tick) ||
        (live.handPhase && live.handPhase->sampled != live.tick) ||
        (saved.handPhase && saved.handPhase->sampled != saved.tick))
        return "incompatible.owner-or-tick";
    const int64_t elapsed = live.tick - anchor;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(12) << "tick=" << live.tick << " elapsed=" << elapsed;
    Difference player;
    player.check("hp", saved.health, live.health);
    player.check("armor", saved.armor, live.armor);
    player.check("jumps", saved.jumps, live.jumps);
    player.check("x", saved.origin.x, live.origin.x);
    player.check("y", saved.origin.y, live.origin.y);
    player.check("z", saved.origin.z, live.origin.z);
    player.check("vx", saved.velocity.x, live.velocity.x);
    player.check("vy", saved.velocity.y, live.velocity.y);
    player.check("vz", saved.velocity.z, live.velocity.z);
    out << " vitalsMotion=" << player;
    if (live.held && saved.held) out << " input=" << saved.held->describe() << "->" << live.held->describe();
    else out << " input=" << missing(bool(saved.held));
    if (!saved.actionDeadlines || !live.actionDeadlines) {
        out << " actionClocks=" << missing(bool(saved.actionDeadlines));
    } else if (!saved.actionDeadlines->sameItem(*live.actionDeadlines)) {
        out << " actionClocks=incompatible.owner";
    } else {
        auto expected = *saved.actionDeadlines;
        expected.rebase([&](int64_t& t) { if (t > 0) t += anchor - saved.tick; });
        Difference clocks;
        for (int i = 0; i < 2; ++i)
            clocks.check("fireAt", expected.fireAt[i], live.actionDeadlines->fireAt[i], i);
        clocks.check("chargeAt", expected.chargeAt, live.actionDeadlines->chargeAt);
        clocks.check("cooldownStart", expected.cooldownStart, live.actionDeadlines->cooldownStart);
        out << " actionClocks=" << clocks;
    }
    if (saved.blade && live.blade && saved.blade->token == live.blade->token) {
        const auto& a = *saved.blade;
        const auto& b = *live.blade;
        out << " charge=" << a.percent << "->" << b.percent << " durationDeltaTicks="
            << b.duration - a.duration << " chargeState=" << a.state << "->" << b.state
            << " eventThreshold=" << a.trigger << "->" << b.trigger
            << " eventParams=" << a.values.size() << "->" << b.values.size()
            << " chargeStarted=" << a.start << "->" << b.start;
        if (a.nominal > 0 && a.nominal == b.nominal && a.duration + elapsed <= a.nominal)
            out << " linearChargeDelta=" << b.percent - double(a.duration + elapsed) / a.nominal;
    } else if (saved.blade && live.blade) {
        out << " charge=incompatible.owner";
    } else {
        out << " charge=" << missing(bool(saved.blade));
    }
    if (saved.handPhase && live.handPhase) {
        const auto& a = *saved.handPhase;
        const auto& b = *live.handPhase;
        out << " node=" << a.node << "->" << b.node << " hands=" << hands(a, b, anchor);
        if (a.held != b.held) out << " item=incompatible.owner";
        else out << " item=" << clips(view(a.itemClips), view(b.itemClips), saved.tick, anchor, live.tick);
    } else {
        out << " hands=" << missing(bool(saved.handPhase)) << " item=skipped.hands";
    }
    out << " world=" << world(saved.world.get(), live.world.get())
        << " events=" << events(saved, live, elapsed);
    reportActors(out, saved, live, anchor);
    return out.str();
}
}
