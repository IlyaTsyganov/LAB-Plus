#pragma once

#include "player_state_phase.h"
#include "scene_model.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace player11::traversal {
// Retail 1.1 uses inline states for the two grabs and external state
// machines for the other mechanics. State numbers belong to each owner.
enum Kind : unsigned { Ledge, WallGrab, Climb, Gravity, Spring, Bar, Count };
struct Range {
    const char* name;
    int first, limit, firstActive;
};
inline constexpr Range ranges[Count] = {
    {"ledge", -1, 16, 0}, {"wall-grab", 0, 14, 1}, {"climb", -1, 10, 2},
    {"gravity-wall", -1, 5, 2}, {"spring", -1, 5, 3}, {"bar", -1, 6, 2}
};

struct Phase {
    int state = -1, previous = -1, next = -1, transition = -1;

    bool valid(Kind kind) const {
        const auto& range = ranges[kind];
        if (state < range.firstActive || state >= range.limit ||
            previous < -1 || previous >= range.limit) return false;
        if (kind == WallGrab && state == 13) return false;
        if (kind == Ledge || kind == WallGrab) return next == -1 && transition == -1;
        return next >= -1 && next < range.limit && transition >= -1 && transition < 128;
    }
};

// The last ordinary airborne tick before the engine takes over motion.
// The slot owns values only. A brief contact direction is independent of held-input replay.
struct Approach {
    int64_t tick = 0;
    Vec3 origin{}, velocity{}, nonPushed{}, relativeVelocity{}, acceleration{};
    Vec3 previousVelocity{}, previousRelative{}, previousNonPushed{}, playerPrevious{};
    int jumps = 0, usedJump = 0, usedDouble = 0;
    uint8_t needsRelease = 0;
    bool forward = false;

    bool valid() const {
        auto bounded = [](Vec3 v, float limit) {
            return std::abs(v.x) < limit && std::abs(v.y) < limit && std::abs(v.z) < limit;
        };
        return tick > 0 && bounded(origin, 1000000) && bounded(velocity, 10000) &&
            bounded(nonPushed, 10000) && bounded(relativeVelocity, 10000) && bounded(acceleration, 1e7f) &&
            bounded(previousVelocity, 10000) && bounded(previousRelative, 10000) &&
            bounded(previousNonPushed, 10000) && bounded(playerPrevious, 10000) &&
            jumps >= 0 && jumps <= 10000 && usedJump >= 0 && usedJump <= 10000 &&
            usedDouble >= 0 && usedDouble <= 10000 && needsRelease <= 1;
    }

    template<class Player>
    void place(Player& player) const {
        player.origin = origin;
        player.velocity = velocity;
        player.nonPushed = nonPushed;
        player.relativeVelocity = relativeVelocity;
        player.acceleration = acceleration;
        player.previousVelocity = previousVelocity;
        player.previousRelative = previousRelative;
        player.previousNonPushed = previousNonPushed;
        player.playerPrevious = playerPrevious;
        player.jumps = jumps;
        player.usedJump = usedJump;
        player.usedDouble = usedDouble;
        player.needsRelease = needsRelease;
    }
};

struct Body {
    int16_t node = -1;
    int64_t start = 0, updated = 0;
    std::optional<AnimationRoute> route;
    std::optional<HandClips> clips;

    bool valid(int64_t tick) const {
        return node >= 0 && start >= 0 && start <= updated && updated <= tick &&
            (!route || route->valid(node)) && (!clips || clips->valid(tick, ClipUse::BodyObservation));
    }
};

// The aligned player model has its own channel and time base. Save the
// complete tree, including zero-weight leaves that delay the next state.
struct Aligned {
    uint32_t spawn = 0;
    uint16_t alias = 0;
    uint8_t synced = 0;
    int64_t start = 0;
    std::vector<HandClip> leaves;

    bool valid(int64_t tick) const {
        return spawn && synced <= 1 && start >= 0 && start <= tick && HandClips::validTree(leaves, tick, true);
    }
};

// Scalar inputs owned by the active controller. A wall contact is sampled
// on the search -> approach edge, before the physics origin is animated.
struct Contact {
    int left = -1, right = -1;
    Vec3 grab{};
    int64_t wait = 0;
    int64_t found = 0;
    Vec3 origin{}, angles{};
    float forward = 0, lateral = 0;

    bool valid(int64_t tick) const {
        auto bounded = [](Vec3 v, float limit) {
            return std::abs(v.x) < limit && std::abs(v.y) < limit && std::abs(v.z) < limit;
        };
        return left >= -1 && left < 256 && right >= -1 && right < 256 && bounded(grab, 1e6f) &&
            tick >= 0 && wait >= 0 && wait - tick <= 10000000 && found >= 0 && found <= tick &&
            bounded(origin, 1e6f) && bounded(angles, 1000) && std::abs(angles.z) <= .25f &&
            std::abs(forward) <= 128 && std::abs(lateral) <= 128;
    }
};

// Only scalar state from a resolved, uninterrupted linear blend.
// The two model roots and their event handlers stay owned by the web.
struct HandBlend {
    int64_t previousStart = 0;
    float alpha = 0, rate = 0;
    int declaration = -1;

    bool valid(int64_t tick) const {
        return previousStart >= 0 && previousStart <= tick && declaration >= 0 &&
            alpha > 0 && alpha < 1 && rate > 0 && rate <= 1000;
    }
};

// Multiple mechanics may be active at the lip of a wall. Save all owners
// from one tick, without job handles, engine pointers or pending queries.
struct Frame {
    std::array<std::optional<Phase>, Count> phases{};
    int shared = 0, movement = 0, inhibit = 0, hideHands = 0;
    uint8_t ledgePlaying = 0, barPlaying = 0;
    int64_t ledgeStamp = 0, barStamp = 0;
    struct LedgeData {
        Vec3 destination{}, align{};
        int64_t start = 0, end = 0, serial = 0;
        uint32_t seed = 0;
    } ledge;
    struct GrabData {
        Vec3 normal{}, align{};
        int64_t mount = 0, dismount = 0;
    } grab;
    struct ClimbData {
        Vec3 anchor{}, normal{}, direction{}, view{}, angles{};
        int64_t attached = 0, animation = 0, moving = 0;
        float speed = 0;
        int anim = 0;
        bool mover = false;
    } climb;
    struct GravityData {
        Vec3 anchor{}, normal{}, direction{};
        int64_t disconnect = 0;
    } gravity;
    struct SpringData {
        Vec3 velocity{}, ground{};
        int64_t next = 0;
    } spring;
    struct BarData {
        Vec3 origin{}, offset{}, velocity{};
        std::array<Vec3, 3> axis{};
        int64_t next = 0, serial = 0;
        uint32_t trigger = 0;
    } bar;
    std::optional<Body> body;
    std::optional<Approach> approach;
    std::optional<Aligned> aligned;
    std::optional<Contact> contact;
    // The visible pose omits zero-weight siblings. A seek requires all
    // of their actual clocks, even when they happen to start together.
    std::vector<HandClip> handTree;
    std::optional<HandBlend> handBlend;

    std::optional<Kind> releaseKind() const {
        if (mask() == (1u << Ledge) && phases[Ledge]->state == 1) return Ledge;
        for (auto k : {Climb, Bar}) {
            if (mask() != (1u << k)) continue;
            const auto& ph = *phases[k];
            if (ph.next != ph.state || ph.previous != ph.state || ph.transition != -1) return {};
            if (k == Climb && !climb.mover && (ph.state == 3 || ph.state == 6 || ph.state == 7)) return k;
            if (k == Bar && ph.state == 3 && bar.trigger) return k;
        }
        return {};
    }

    int64_t activationTick() const {
        return phases[Climb] ? climb.attached : entryTick();
    }

    // Only a new, stationary grab with an engine-owned start stamp
    // can be paired to the immediately preceding airborne sample.
    int64_t entryTick() const {
        if (mask() == (1u << Ledge)) return ledge.serial;
        if (mask() == (1u << Bar) && phases[Bar]->state == 3 && bar.trigger) return bar.serial;
        return 0;
    }

    // A trigger owns its own intersection test. The last airborne
    // sample may already be inside it, with a large downward velocity.
    bool useApproach() const {
        return approach && !bar.trigger && mask() == (1u << Ledge);
    }

    bool accepts(const Approach& a, int64_t tick, Vec3 origin) const {
        const auto start = entryTick();
        return a.valid() && start > a.tick && start - a.tick <= 50000 &&
            tick >= start && tick - start <= 1000000 &&
            std::abs(origin.x - a.origin.x) < 1.f && std::abs(origin.y - a.origin.y) < 1.f &&
            std::abs(origin.z - a.origin.z) < 1.f;
    }

    unsigned mask() const {
        unsigned result = 0;
        for (unsigned i = 0; i < Count; ++i) {
            if (phases[i]) result |= 1u << i;
        }
        return result;
    }

    bool valid(int64_t tick) const {
        if (handBlend && (!handBlend->valid(tick) || handTree.size() < 2)) return false;
        if (!handTree.empty() && (!aligned || !HandClips::validTree(handTree, tick, true))) return false;
        if (aligned && !aligned->valid(tick)) return false;
        if (contact && (!aligned || !contact->valid(tick) || !releaseKind())) return false;
        if (contact && contact->found && (mask() != (1u << Climb) || contact->found > climb.attached ||
            climb.attached - contact->found > 1000000)) return false;
        if (tick < 0 || !mask() || ledgePlaying > 1 || barPlaying > 1 || (body && !body->valid(tick)))
            return false;
        for (unsigned i = 0; i < Count; ++i) {
            if (phases[i] && !phases[i]->valid(Kind(i))) return false;
        }
        auto point = [](const Vec3& v) {
            return std::abs(v.x) < 1e6f && std::abs(v.y) < 1e6f && std::abs(v.z) < 1e6f;
        };
        auto clock = [](int64_t value) {
            return value >= -INT64_C(3600000000) && value < INT64_C(32000000000000);
        };
        if ((ledgePlaying && !clock(ledgeStamp)) || (barPlaying && !clock(barStamp))) return false;
        if (phases[Ledge] && (!point(ledge.destination) || !point(ledge.align) ||
            !clock(ledge.start) || !clock(ledge.end) || !clock(ledge.serial) || ledge.end < ledge.start))
            return false;
        if (phases[WallGrab] && (!point(grab.normal) || !point(grab.align) ||
            !clock(grab.mount) || !clock(grab.dismount))) return false;
        if (phases[Climb] && (!point(climb.anchor) || !point(climb.normal) || !point(climb.direction) ||
            !point(climb.view) || !point(climb.angles) || !clock(climb.attached) || !clock(climb.animation) ||
            !clock(climb.moving) || !(std::abs(climb.speed) < 10000))) return false;
        if (phases[Gravity] && (!point(gravity.anchor) || !point(gravity.normal) ||
            !point(gravity.direction) || !clock(gravity.disconnect))) return false;
        if (phases[Spring] && (!point(spring.velocity) || !point(spring.ground) || !clock(spring.next))) return false;
        if (phases[Bar]) {
            if (!point(bar.origin) || !point(bar.offset) || !point(bar.velocity) ||
                !clock(bar.next) || !clock(bar.serial)) return false;
            for (const auto& axis : bar.axis) if (!point(axis)) return false;
        }
        return true;
    }

    std::string describe() const {
        std::ostringstream s;
        for (unsigned i = 0; i < Count; ++i) {
            if (!phases[i]) continue;
            const auto& phase = *phases[i];
            s << ranges[i].name << '=' << phase.state << '/' << phase.previous << '/'
                << phase.next << '/' << phase.transition << ' ';
        }
        if (phases[Ledge]) s << "grab=" << ledge.start << '/' << ledge.end << ' ';
        if (phases[Climb]) s << "wall=" << climb.attached << '/' << climb.animation << ' ';
        if (phases[Bar]) s << "trigger=" << bar.trigger << " swing=" << bar.serial << '/' << bar.next << ' ';
        s << "approach=" << (approach ? approach->tick : 0) << " shared=" << shared << " inhibit=" << inhibit << " hidden=" << hideHands
            << " node=" << (body ? body->node : -1) << " route=" << (body && body->route)
            << " aligned=" << (aligned ? aligned->leaves.size() : 0) << " clips=" << (body && body->clips ? body->clips->leaves.size() : 0);
        return s.str();
    }
};

struct Resume {
    unsigned slot = 0;
    int64_t placed = 0, anchor = 0;
    uint64_t revision = 0;
    unsigned impulses = 0;
    const char* status = "entry";
    int64_t last = 0;
    bool pulse = false, boundBody = false, liveHandBlend = false;
    bool soughtBlend = false, retried = false, hadContact = false;
    std::vector<uint8_t> rebound;
};

// References used for lookup stay in this session and are never handed
// to the next module. Several ticks cover a deferred owner transition.
struct History {
    uintptr_t map = 0, player = 0;
    int64_t birth = 0;
    std::array<Approach, 8> recent{};
    Contact wall{};
    struct Activation {
        // Slots saved before the first seek share source. Each later save
        // records its own stamp, so repeating one load never evicts another.
        static constexpr unsigned slotLimit = 10;
        std::optional<Kind> kind;
        int64_t source = 0, live = 0;
        std::array<int64_t, slotLimit> saved{};
        // Only the live contact may vouch for a regenerated hand tree.
        std::vector<uint8_t> rebound;

        void record(unsigned slot, const Frame* frame) {
            if (!slot || slot > saved.size()) return;
            saved[slot - 1] = frame && kind && frame->releaseKind() == kind &&
                frame->activationTick() == live ? live : 0;
        }

        bool matches(const Frame& frame, int64_t current) const {
            const auto stamp = frame.activationTick();
            if (!kind || frame.releaseKind() != kind || stamp <= 0 || current <= 0 || live != current)
                return false;
            if (stamp == source) return true;
            for (const auto earlier : saved) {
                if (stamp == earlier) return true;
            }
            return false;
        }
    } activation;
    unsigned index = 0;

    void observe(uintptr_t level, uintptr_t actor, int64_t spawned, const Approach& value) {
        if (map != level || player != actor || birth != spawned) {
            *this = {};
            map = level;
            player = actor;
            birth = spawned;
        }
        auto& current = recent[index];
        if (value.tick < current.tick) {
            recent = {};
            wall = {};
            activation = {};
        }
        if (value.tick != current.tick) index = (index + 1) % recent.size();
        recent[index] = value;
    }

    // Replace the pre-entry sample along with its controller clock.
    // Otherwise an immediate second save pairs an old trace with a new
    // activation or loses its approach altogether.
    void restored(const Frame& f, int64_t delta, uintptr_t level, uintptr_t actor, int64_t spawned,
        Activation previous, int64_t before) {
        if (delta < 0 || !f.releaseKind()) return;
        *this = {};
        map = level;
        player = actor;
        birth = spawned;
        if (previous.matches(f, before)) {
            activation = previous;
        } else {
            activation.kind = f.releaseKind();
            activation.source = f.activationTick();
        }
        activation.live = f.activationTick() + delta;
        if (f.phases[Climb] && f.contact && f.contact->found > 0) {
            wall = *f.contact;
            wall.found += delta;
        } else if (f.entryTick() && f.approach) {
            recent.front() = *f.approach;
            recent.front().tick += delta;
        }
    }

    // A re-entry starts a new lineage even on the same trigger.
    void restored(const Frame& f, int64_t delta, uintptr_t level, uintptr_t actor, int64_t spawned) {
        restored(f, delta, level, actor, spawned, {}, 0);
    }

    std::optional<Approach> find(const Frame& f, int64_t tick, Vec3 origin,
        uintptr_t level, uintptr_t actor, int64_t spawned) const {
        if (map != level || player != actor || birth != spawned) return {};
        const Approach* best = nullptr;
        for (const auto& a : recent) {
            if (a.tick >= f.entryTick() || a.tick <= 0) continue;
            if (!best || a.tick > best->tick) best = &a;
        }
        if (!best || !f.accepts(*best, tick, origin)) return {};
        return *best;
    }
};

struct ReleaseWait {
    bool active = false, attempted = false;
    int64_t wallExit = 0;

    // A busy checkpoint can postpone the first capture past the mailbox
    // callback. Keep only the stamps until that capture actually starts.
    void prepare(History& history) {
        finishRequest();
        first = history.activation;
        history = {};
    }

    std::optional<History::Activation> takeFirst() {
        return std::exchange(first, std::nullopt);
    }

    // A rapid wall -> ledge -> wall sequence uses two requests. The game's
    // disconnect is still from the first request. Keep its exact timestamp
    // within this session, never across player lifetimes or hot reloads.
    void finishRequest() {
        active = attempted = false;
        first.reset();
    }

    // Only an exit requested by this session may expire. A manual detach
    // always has a different stamp. The configured delay stays unchanged.
    std::optional<int64_t> reconnect(int64_t tick, int64_t disconnected, float delay) const {
        if (wallExit <= 0 || disconnected != wallExit || tick < disconnected ||
            !(delay > 0 && delay <= 1)) return {};
        const auto span = int64_t(delay * gameTimerTicksPerSecond);
        if (tick <= span + 1 || tick - disconnected >= span) return {};
        return tick - span - 1;
    }
    bool begin(uint64_t now, uint64_t& deadline, bool eligible) {
        if (!eligible || now >= deadline) return false;
        first.reset();
        if (!active) deadline = now + 1500;
        active = true;
        return true;
    }
    void release(uint64_t now, uint64_t& deadline) {
        if (active) deadline = now + 250;
        active = attempted = false;
    }

private:
    std::optional<History::Activation> first;
};
}
