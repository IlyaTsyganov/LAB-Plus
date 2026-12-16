#pragma once

#include "../src/player_state_population.h"
#include <stdexcept>

inline void populationChecks() {
    using namespace player11;
    namespace pop = player11::population;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    WorldFrame old;
    old.tick = 100;
    old.capacity = 16;
    old.entities = {{1, 101, 2, aiEntityTable, -1, 0}};
    old.details = {{1, WorldKind::Actor, {}, {}, 200, 0, 85, aiMotionFlags}};
    auto now = old;
    now.tick = 140;
    now.entities.front().index = now.details.front().index = 5;
    now.entities.push_back({6, 102, 3, aiEntityTable, -1, 0});
    now.details.push_back({6, WorldKind::Actor, {}, {}, 400, 0, 110, aiMotionFlags});
    const auto plan = pop::compare(old, now);
    check(plan.moved == 1 && plan.changes.size() == 1 && !plan.changes.front().enable &&
        plan.changes.front().entity.id == 102, "only the newly active actor should leave");
    auto dormant = now;
    dormant.tick = 150;
    dormant.entities.back().think = 0;
    dormant.details.back().flags = aiSuspended;
    check(pop::compare(old, dormant).changes.empty(), "replaying an old slot must be idempotent");
    check(pop::compare(dormant, now).changes.size() == 1, "a save after suspension keeps the absence");
    const auto wake = pop::compare(now, dormant);
    check(wake.changes.size() == 1 && wake.changes.front().enable, "resume a saved live actor");
    {
        auto both = dormant;
        both.entities.front().think = 0;
        both.details.front().flags = aiSuspended;
        const auto& target = now.entities.front();
        auto paired = now;
        paired.details.front().flags = 0;
        const auto cast = pop::scenePlan(&paired, both, target, 85);
        check(cast.changes.size() == 2 && cast.changes[0].enable && cast.changes[1].enable &&
            cast.changes[0].entity.id != cast.changes[1].entity.id, "scene should resume both original actors");
        check(pop::scenePlan(nullptr, both, target, 85).changes.size() == 1 &&
            pop::scenePlan(&now, both, target, 85).changes.size() == 2 &&
            pop::scenePlan(&paired, both, target, 86).changes.empty(), "no duplicate or stale scene wake");
        ++both.entities.front().generation;
        check(pop::scenePlan(&paired, both, target, 85).changes.empty(),
            "a replaced target cannot initiate changes to the world");
    }
    auto checkConflict = [&](auto edit) {
        auto wrong = dormant;
        edit(wrong);
        const auto result = pop::compare(now, wrong);
        check(result.changes.empty() && result.conflict, "recycled identity must not be resumed");
    };
    checkConflict([](auto& w) { ++w.entities.back().generation; });
    checkConflict([](auto& w) { ++w.entities.back().type; });
    checkConflict([](auto& w) { ++w.details.back().time; });
    checkConflict([](auto& w) { w.entities.back().pool = 2; });
    checkConflict([](auto& w) { w.entities.push_back({8, 102, 19, aiEntityTable, -1, 0}); });
    auto before = now;
    before.details.back().time = old.tick;
    check(pop::compare(old, before).changes.empty(), "equal birth and save tick are ambiguous");
    before = now;
    before.entities.back().pool = 1;
    check(pop::compare(old, before).changes.empty(), "pooled entities belong to the engine");
    before = now;
    before.details.back().state = 1;
    check(pop::compare(now, before).missing == 1 && pop::compare(now, before).changes.empty(),
        "death requires reconstruction, not activation");

    struct Fake {
        struct State { bool actor = true, enabled = true, physical = true, physicsKnown = true; };
        State live[2];
        unsigned count = 0;
        bool fail = false;
        State read(const pop::Change& item) const { return live[item.entity.id - 101]; }
        bool ready(State state) const { return state.actor; }
        bool set(const pop::Change& item, bool enable) {
            ++count;
            live[item.entity.id - 101].enabled = enable;
            return !fail || enable || item.entity.id != 102;
        }
    } access;
    pop::Batch batch;
    std::vector<pop::Change> changes{{now.entities.front(), 85, false}, plan.changes.front()};
    auto stage = [&](int64_t tick) { return pop::prepare(batch, changes, tick, access); };
    access.live[1].actor = false;
    check(stage(140) == pop::Phase::Refused && !access.count, "preflight covers the entire group");
    access.live[1].actor = true;
    access.fail = true;
    check(stage(140) == pop::Phase::Refused && pop::rollback(batch, access) &&
        access.live[0].enabled && access.live[1].enabled, "roll back the uncertain member too");
    access.fail = false;
    access.count = 0;
    check(stage(141) == pop::Phase::Waiting && stage(142) == pop::Phase::Waiting && access.count == 2,
        "do not re-submit while physics is catching up");
    access.live[0].physical = access.live[1].physical = false;
    access.live[1].physicsKnown = false;
    check(stage(143) == pop::Phase::Waiting, "a missing physics sample is not a detached body");
    access.live[1].physicsKnown = true;
    check(stage(144) == pop::Phase::Ready && stage(145) == pop::Phase::Ready && access.count == 2,
        "commit once when every body agrees");
}
