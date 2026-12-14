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
