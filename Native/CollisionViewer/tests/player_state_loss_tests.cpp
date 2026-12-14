#include "../src/player_state_action_apply.h"
#include "../src/player_state_report.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(_WINDOWS_) || defined(VK_VERSION_1_0)
#error Frame comparisons must be independent of Windows and Vulkan.
#endif

using namespace player11;
namespace audit = player11::loss;

static void check(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static PlayerState sample(int64_t tick) {
    PlayerState s;
    s.tick = tick;
    s.life.player = 1;
    auto world = std::make_shared<WorldFrame>();
    world->tick = tick;
    world->capacity = 100;
    world->entities.push_back({42, 109, 17, 66, 1, 0});
    world->details.push_back({42, WorldKind::Actor, {}, {}, 200, 0, 500});
    s.world = world;
    s.events.emplace().entries.push_back({39, 500, 42, 3, 2});
    auto& h = s.handPhase.emplace();
    h.sampled = h.updated = tick;
    h.held = 15;
    h.node = 4;
    h.pathIndex = 0;
    h.pathSize = 2;
    h.route.emplace().nodes = {4, 6};
    h.route->index = 0;
    h.start = tick - 250000;
    h.clips.emplace().leaves.push_back({2, "example", h.start, 999960, 1, {1, 1, 1}, -1, 1, 15, 60, 60, 1, 1});
    h.itemClips = h.clips;
    auto& a = s.actorAnimations.emplace_back();
    a.index = 42;
    a.node = h.node;
    a.route = h.route;
    a.updated = tick;
    a.start = h.start;
    a.clips = *h.clips;
    a.sync.emplace_back();
    check(a.valid(tick) && h.valid(tick) && s.events->valid(*world), "invalid fixture");
    return s;
}

struct ActionMemory {
    static constexpr uintptr_t player = 0x10000, item = 0x40000;
    uintptr_t owner = player;
    mutable int reads = 0;
    bool change = false;

    template<class T>
    bool get(uintptr_t at, T& result) const {
        result = {};
        auto put = [&](auto value) {
            if (sizeof(value) != sizeof(result)) return false;
            std::memcpy(&result, &value, (std::min)(sizeof(value), sizeof(result)));
            return true;
        };
        if (at == player + player11::hands + 0x338 || at == item + 0xb0) return put(owner);
        if (at == player + rightItem) return put(uint32_t{7});
        if (at == player + rightItem + 8) return put(item);
        if (at == item + 0x1a30) return put(std::array<int64_t, 2>{-1, 1030});
        if (at == item + 0x3168) return put(int64_t{1200} + (change ? reads++ : 0));
        return true;
    }
};

static void actionChecks() {
    ActionMemory memory;
    auto observe = [&] {
        return sampleAction(memory, ActionMemory::player, ActionMemory::item, 7, [] { return true; });
    };
    const auto value = observe();
    check(value && value->describe(1000).find("nextFire=0/30") != std::string::npos &&
        value->describe(1000).find("canCharge=200") != std::string::npos &&
        value->describe(1300).find("canCharge=0") != std::string::npos, "relative action deadlines");
    memory.change = true;
    check(!observe(), "accepted unstable action");
    memory.change = false;
    memory.owner++;
    check(!observe(), "accepted foreign owner");
    memory.owner--;
    unsigned calls = 0;
    check(!sampleAction(memory, ActionMemory::player, ActionMemory::item, 7, [&] { return ++calls == 1; }),
        "accepted replaced inventory entry");
}

static void deadlineChecks() {
    PlayerState s;
    s.tick = 1000;
    s.actionDeadlines = ActionDeadlines{7, 20, 30, {-1, 0}, 1600, 800};
    const auto later = s.atTick(5000);
    const auto& ready = *later.actionDeadlines;
    check(ready.fireAt[0] == -1 && ready.fireAt[1] == 0 && ready.chargeAt == 5600 &&
        ready.cooldownStart == 4800 && s.actionDeadlines->chargeAt == 1600, "rebased cooldown window");
    const ActionDeadlines current{7, 20, 30, {5900, 5800}, 6500, 4700};
    const auto item = ActionMemory::item;
    const std::array<uintptr_t, 4> addresses{item + 0x1a30, item + 0x1a38, item + 0x3160, item + 0x3168};
    const std::array<int64_t, 4> original{5900, 5800, 4700, 6500};
    const std::array<int64_t, 4> target{-1, 0, 4800, 5600};
    auto values = original;
    unsigned calls = 0, fail = 0;
    bool changed = false, bound = true;
    auto index = [&](uintptr_t at) {
        const auto i = std::find(addresses.begin(), addresses.end(), at);
        check(i != addresses.end(), "address outside action clocks");
        return size_t(i - addresses.begin());
    };
    auto apply = [&](const ActionDeadlines& before, const ActionDeadlines& after) {
        return applyActionDeadlines(before, after, 5000, item, [&] { return bound; },
            [&](uintptr_t at, int64_t value) { return values[index(at)] == value; },
            [&](uintptr_t at, int64_t old, int64_t next) {
                if (++calls == fail) {
                    if (changed) values[0] = 777;
                    return false;
                }
                auto& v = values[index(at)];
                if (v != old) return false;
                v = next;
                return true;
            });
    };
    auto other = ready;
    other.modifier++;
    check(apply(current, other) == WriteResult::Refused && !calls, "changed resource accepted");
    other = ready;
    other.token++;
    check(apply(current, other) == WriteResult::Refused && !calls, "changed item accepted");
    other = ready;
    other.cooldownStart = 5800;
    check(apply(current, other) == WriteResult::Refused && !calls, "negative cooldown window");
    bound = false;
    check(apply(current, ready) == WriteResult::Refused && !calls, "stale binding");
    bound = true;
    values.back()++;
    check(apply(current, ready) == WriteResult::Refused && !calls, "no complete preflight");
    values = original;
    check(apply(current, ready) == WriteResult::Confirmed && values == target, "restore action clocks");
    check(apply(ready, current) == WriteResult::Confirmed && values == original, "reverse action clocks");
    for (fail = 1; fail <= 4; ++fail) {
        calls = 0;
        check(apply(current, ready) == (fail == 1 ? WriteResult::Refused : WriteResult::RolledBack) &&
            values == original, "failed action write did not roll back");
    }
    changed = true;
    calls = 0;
    fail = 4;
    check(apply(current, ready) == WriteResult::Uncertain && values[0] == 777 &&
        values[1] == original[1] && values[2] == original[2], "concurrent update overwritten");
}

int main() {
    actionChecks();
    deadlineChecks();
    const auto saved = sample(500000);
    auto live = sample(900000);
    const auto& a = *saved.handPhase;
    auto& b = *live.handPhase;
    check(audit::hands(a, b, live.tick).matched() &&
        audit::actor(saved.actorAnimations.front(), live.actorAnimations.front(), saved.tick, live.tick, live.tick).matched() &&
        audit::world(saved.world.get(), live.world.get()).matched() &&
        audit::events(saved, live, 0).matched(), "identical frame with rebased clocks");
    b.route->nodes[1] = 8;
    auto& clip = b.clips->leaves.front();
    clip.start += 130;
    clip.weight -= .125f;
    clip.fraction = .25f;
    auto graph = audit::hands(a, b, live.tick);
    check(graph.route.index == 1 && graph.route.delta() == 2 &&
        graph.clips.identity.matched() && graph.clips.clock.delta() == -130 &&
        graph.clips.weight.delta() == -.125 && graph.clips.phase.delta() == 1.25,
        "independent route, fraction, weight and sub-ms drift");
    check(audit::compare(saved, live, live.tick).find("ageTicks[2](250000->249870,d=-130)") != std::string::npos,
        "clock delta missing in report");
    clip.name = "different";
    graph = audit::hands(a, b, live.tick);
    check(!graph.clips.identity.matched() && graph.clips.clock.result == audit::Result::Skipped,
        "compared clocks of unrelated resources");
    b.route.reset();
    b.clips.reset();
    graph = audit::hands(a, b, live.tick);
    check(graph.route.result == audit::Result::Missing && graph.clips.identity.result == audit::Result::Missing,
        "missing route or clips became equal");
    auto changed = std::make_shared<WorldFrame>(*live.world);
    live.world = changed;
    changed->entities[0].generation++;
    check(audit::world(saved.world.get(), live.world.get()).result == audit::Result::Incompatible &&
        audit::actorOwner(*saved.world, *live.world, 42).delta() == 1 &&
        audit::events(saved, live, 0).result == audit::Result::Incompatible, "reused actor or receiver");
    changed->entities[0].generation--;
    changed->details[0].time++;
    check(audit::actorOwner(*saved.world, *live.world, 42).result == audit::Result::Incompatible,
        "different actor incarnation");
    live.events->entries.clear();
    auto empty = saved;
    empty.events->entries.clear();
    check(audit::events(empty, live, 0).matched(), "observed empty");
    live.events.reset();
    check(audit::events(empty, live, 0).result == audit::Result::Missing, "unread queue counted as empty");
    live.world.reset();
    check(audit::world(saved.world.get(), nullptr).result == audit::Result::Missing, "unavailable world");
    live = sample(901000);
    live.events->entries[0].remaining -= 1000;
    live.handPhase->start -= 1000;
    live.handPhase->clips->leaves[0].start -= 1000;
    check(audit::events(saved, live, 1000).matched() && audit::hands(a, *live.handPhase, 900000).matched(),
        "elapsed time counted twice");
    live.events->entries[0].receiver = QueuedEvent::unbound;
    auto unbound = saved;
    unbound.events->entries[0].receiver = QueuedEvent::unbound;
    check(!audit::events(unbound, live, 1000).matched(), "unverified receiver reported matched");
    live.actorAnimations[0].sync[0].group++;
    check(!audit::actor(saved.actorAnimations[0], live.actorAnimations[0], saved.tick, live.tick, live.tick)
        .clips.phase.matched(), "sync channel changed");
    live.tick++;
    check(audit::compare(saved, live, 900000) == "incompatible.owner-or-tick", "torn frame compared");
    audit::Operation load{12, 2, 10, 500000, 900000};
    check(load.prefix("verify").find("op=12 slot=2 rev=10 source=500000 applied=900000 stage=verify") !=
        std::string::npos, "operation identity");
    std::puts("PASS: frame losses, clock drift, route, actor and event identity, absent sections.");
}
