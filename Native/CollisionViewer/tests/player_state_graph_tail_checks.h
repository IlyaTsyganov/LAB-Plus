#pragma once

#include "../src/player_state_graph_tail.h"
#include "player_state_idle_checks.h"

template<class Check>
void graphTailChecks(Check check) {
    using namespace player11;
    idle_fixture::Image memory;
    constexpr uintptr_t web = 0x3000;
    HandPhase saved;
    saved.sampled = saved.updated = 2000000;
    saved.held = 100;
    saved.start = 1800000;
    saved.node = 15;
    saved.previous = 13;
    saved.pathIndex = 1;
    saved.pathSize = 3;
    saved.handsEvents = {0, saved.sampled, saved.sampled, 0, 0};
    saved.itemEvents = {0, saved.sampled, saved.sampled, 0, 1};
    auto& r = saved.route.emplace();
    r.index = 1;
    r.edgeNode = 15;
    r.edge = 3;
    r.nodes = {13, 15, 19};
    r.viaWeb = 4;
    r.viaState = 14;
    auto& clip = saved.clips.emplace().leaves.emplace_back();
    clip.path = 1;
    clip.name = "transition";
    clip.start = saved.start;
    clip.weight = clip.rate = 1;
    clip.ticksPerSecond = int64_t(gameTimerTicksPerSecond);
    clip.frames = 24;
    clip.fps = 30;
    auto live = saved;
    live.sampled = live.updated = 3000000;
    live.start = 2500000;
    live.handsEvents.processed = live.handsEvents.built = live.sampled;
    live.itemEvents.processed = live.itemEvents.built = live.sampled;
    live.node = 19;
    live.previous = 15;
    live.pathIndex = -1;
    live.pathSize = 0;
    live.route.emplace();
    const GraphTail source{1500000, -180, 7, 42};
    check(tail_detail::compatible(saved, live), "quiet final edge can resume from its own destination");
    auto other = live;
    other.held = 101;
    check(!tail_detail::compatible(saved, other), "different inventory owner");
    other = live;
    other.node = 20;
    check(!tail_detail::compatible(saved, other), "unrelated terminal node");
    other = live;
    other.itemEvents.cursor = 1;
    check(!tail_detail::compatible(saved, other), "live item still has pending events");
    other = live;
    other.route->events.push_back({1, 4, 17, -1, -1, 54, 1});
    check(!tail_detail::compatible(saved, other), "unrelated queued notification");
    r.nodes[0] = 9;
    check(!tail_detail::candidate(saved), "incorrect predecessor");
    r.nodes[0] = 13;
    memory.put(web + 0x5b2, int16_t{202});
    memory.put(web + 0x508, int16_t{117});
    memory.put(web + 0x4cc, live.node);
    memory.put(web + 0x4ce, live.previous);
    memory.put(web + 0x600, live.start);
    WindupPlan plan;
    check(tail_detail::routeEdits(memory, web, saved, source, live, plan), "prepare route transaction");
    auto original = memory.bytes;
    auto matches = [&](const WindupEdit& edit, int64_t expected) {
        return !std::memcmp(&memory.bytes[edit.at], &expected, edit.width);
    };
    auto apply = [&](const WindupEdit& edit, int64_t before, int64_t after) {
        if (!matches(edit, before)) return false;
        std::memcpy(&memory.bytes[edit.at], &after, edit.width);
        return true;
    };
    for (size_t j = 0; j < plan.edits.size(); ++j) {
        size_t writes = 0;
        const auto result = applyWindup(plan, matches, [&](const WindupEdit& x, int64_t a, int64_t b) {
            return writes++ != j && apply(x, a, b);
        });
        check(result == (j ? WriteResult::RolledBack : WriteResult::Refused) &&
            memory.bytes == original, "partial route update rolls back all successful writes");
    }
    check(applyWindup(plan, matches, apply) == WriteResult::Confirmed, "apply route");
    int16_t neighbor = 0;
    int64_t tick = 0;
    check(memory.get(web + 0x5b2, neighbor) && neighbor == 202 &&
        memory.get(web + 0x508, neighbor) && neighbor == 117 &&
        memory.get(web + 0x600, tick) && tick == 2800000 &&
        memory.get(web + 0x608, tick) && tick == 2500000,
        "clock rebasing preserves half words beyond the path and edge");
}
