#pragma once

#include "../src/player_state_idle.h"
#include "../src/player_state_blade.h"
#include <cstdint>
#include <cstring>
#include <vector>

namespace idle_fixture {
struct Image {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(0x40000);

    template<class T>
    bool get(uintptr_t address, T& value) const {
        if (address > bytes.size() || sizeof(value) > bytes.size() - address) return false;
        std::memcpy(&value, bytes.data() + address, sizeof(value));
        return true;
    }

    template<class T>
    void put(uintptr_t address, T value) {
        std::memcpy(bytes.data() + address, &value, sizeof(value));
    }

    void web(uintptr_t graph, uintptr_t models, int count, int16_t node, int64_t tick, int64_t age) {
        put(graph + 0x3a0, models);
        put(graph + 0x3a8, count);
        put(graph + 0x4cc, node);
        put(graph + 0x502, int16_t{-1});
        put(graph + 0x5a8, int16_t{-1});
        put(graph + 0x600, tick - age);
        put(graph + 0x7a0, tick);
        for (int i = 0; i < 11; ++i) put(graph + 0x6c4 + 16 * i, -1);
    }

    void stack(uintptr_t s, uintptr_t root, int64_t tick, bool item = false) {
        put(s + 0x688, root);
        put(s + 0x690, int64_t{-1});
        put(s + 0x170 + 0x4c0, tick);
        put(s + 0x170 + 0x4c8, uint8_t(item));
    }

    void leaf(uintptr_t p, int64_t start, uint16_t frames, float frame, float weight = 1.f) {
        put(p + 0xc, uint8_t{2});
        put(p + 0x10, p + 0x100);
        put(p + 0x18, weight);
        put(p + 0x1d, uint8_t{1});
        put(p + 0x28, start);
        for (int i = 0; i < 3; ++i) put(p + 0x30 + 4 * i, 1.f);
        put(p + 0x3c, -1.f);
        put(p + 0x40, 1.f);
        put(p + 0x44, -1);
        put(p + 0x48, frame);
        put(p + 0x50, int64_t{999960});
        put(p + 0x108, p + 0x300);
        put(p + 0x300, 'm');
        put(p + 0x178, p + 0x200);
        put(p + 0x210, frames);
        put(p + 0x212, uint16_t{30});
    }
};

template<class Expect>
void actorChecks(Expect expect) {
    using namespace player11;
    Image m;
    constexpr uintptr_t base = 0x100000, entity = 0x1000, stack = entity + 0xc20;
    constexpr uintptr_t owner = 0x8000, web = owner + 0x9870, joint = 0x20000, model = 0x21000;
    constexpr uintptr_t leaf = 0x22000, decl = 0x23000, parent = 0x24000, entries = 0x25000;
    constexpr int64_t source = 6000000, now = 12000000, next = now + 40000;
    WorldObject id{5966, 1234, 3, aiEntityTable, 2, 0};
    auto resolve = [](uintptr_t) { return "md6/characters/monsters/imp/base/motion/combat/idle.md6anim"; };
    m.put(entity, base + aiEntityTable);
    m.put(entity + 0x58a0, owner);
    m.put(entity + 0x18c0, UINT64_C(0x01fffffe01fffffe));
    m.put(entity + 0x19b4, 1.f);
    m.put(entity + 0x1a20, joint);
    m.put(joint, decl);
    m.put(decl + 0xb8, parent);
    m.put(web, base + aiWebTable);
    m.put(web + 0x888, entity);
    m.put(stack + 0x168, id.id);
    m.put(stack + 0x640, model + 0x500);
    m.put(stack + 0x648, 1);
    m.put(model + 0x500, web);
    m.put(stack + 0x699, uint8_t{1});
    m.put(model, leaf);
    auto pose = [&](int64_t tick, int64_t age, float event) {
        m.web(web, model, 1, 21, tick, age);
        m.stack(stack, leaf, tick);
        m.leaf(leaf, tick - age, 86, event);
    };
    pose(source, 2016093, 60.f);
    auto saved = sampleActorAnimation(m, base, entity, id, source, resolve);
    expect(bool(saved), "capture the imp idle at frame 60");
    pose(now, 5501593, 80.f);
    auto plan = [&] { return planActorIdle(m, base, entity, id, source, *saved, now, resolve); };
    auto expected = plan();
    expect(expected && expected->clocks.size() == 2 && expected->clocks[0].address == web + 0x600 &&
        expected->clocks[1].address == leaf + 0x28 && expected->clocks[1].before == now - 5501593 &&
        expected->clocks[1].after == now - 2016093, "rebase both idle clocks across a wrapped cycle");
    auto moving = [](uintptr_t) { return "md6/example/constant_motion.md6anim"; };
    auto loop = sampleActorAnimation(m, base, entity, id, now, moving, true);
    expect(loop && loop->route && loop->route->events.empty(), "non-idle animation route");
    loop->start = saved->start;
    loop->updated = source;
    loop->events = saved->events;
    loop->clips = saved->clips;
    loop->clips.leaves.front().name = moving(0);
    expect(bool(planActorIdle(m, base, entity, id, source, *loop, now, moving)),
        "event-free loop must not depend on the name idle");
    loop->route->destState = 7;
    expect(!planActorIdle(m, base, entity, id, source, *loop, now, moving), "pending route was ignored");
    for (uintptr_t field : {stack + 0x178, stack + 0x190, stack + 0x1a8, stack + 0x598,
            stack + 0x628, web + 0x610}) {
        m.put(field, 1);
        expect(!plan(), "pending event, handler cursor or a custom start frame");
        m.put(field, 0);
    }
    m.put(parent + 0x298, entries);
    m.put(parent + 0x2a0, 1);
    m.put(entries, leaf + 0x300);
    m.put(entries + 0x10, 1);
    expect(!plan(), "a marker inherited from the parent forbids the seek even with empty queues");
    m.put(entries, leaf + 0x340);
    expect(bool(plan()), "a marker on another resource is unrelated");
    m.put(parent + 0xb8, decl);
    expect(!plan(), "cyclic declarations");
    m.put(parent + 0xb8, uintptr_t{});
    m.put(leaf + 0x44, 0);
    expect(!plan(), "synchronized AI clip");
    pose(next, 2056093, 61.f);
    auto advanced = [&] { return actorIdleAdvanced(m, base, entity, id, expected->check, next, resolve); };
    expect(advanced(), "fresh event build and the saved phase progressed by 40000 ticks");
    m.put(leaf + 0x48, 60.f);
    expect(!advanced(), "stale frame after a seek");
    m.put(leaf + 0x48, 61.f);
    ++id.generation;
    expect(!advanced(), "replacement actor cannot confirm the seek");
}

template<class Expect>
void handChecks(Expect expect) {
    using namespace player11;
    Image m;
    constexpr uintptr_t player = 0x1000, h = player + hands, web = h + 0xfa8, item = h + 0x2988;
    constexpr uintptr_t models = 0x20000, webDecl = 0x21000, info = 0x22000, inventory = 0x23000;
    constexpr uintptr_t render = 0x24000, joint = 0x25000, decl = 0x26000, itemDecl = 0x27000;
    constexpr uintptr_t root = 0x28000, leaf = 0x29000, spare = 0x2a000, itemLeaf = 0x2b000;
    constexpr int64_t source = 6000000, now = 12000000;
    auto resolve = [=](uintptr_t p) {
        return p == itemLeaf + 0x100 ? "gauss_rifle/motion/player/human/base/core/destroyer_charge_idle.md6anim"
            : "md6/motion/core/energy/gauss_rifle/destroyer_charge_idle.md6anim";
    };
    m.put(h + 0x338, player);
    m.put(h + 0x350, render);
    m.put(render + 0x4c0, joint);
    m.put(joint, decl);
    m.put(web + 0x888, h);
    m.put(web + 0x358, webDecl);
    m.put(webDecl + 0xf0, info);
    m.put(webDecl + 0xf8, 4);
    m.put(info + 3 * 16 + 8, itemDecl);
    m.put(item + 8, inventory);
    m.put(inventory + 0xa0, itemDecl);
    m.put(item + 0x30, uint32_t{11023});
    m.put(item + 0x38, uintptr_t{0x30000});
    m.put(models, root);
    m.put(root + 0x10, leaf);
    m.put(root + 0x18, spare);
    m.put(models + 3 * 128, itemLeaf);
    auto pose = [&](int64_t tick, int64_t age, float frame) {
        m.web(web, models, 4, 148, tick, age);
        m.stack(h + 0x358, root, tick);
        m.stack(item + 0x80, itemLeaf, tick, true);
        m.put(h + 0xf98, tick);
        m.put(item + 0xcc0, tick);
        m.leaf(leaf, tick - age, 23, frame);
        m.leaf(spare, tick - age, 121, frame, 0.f);
        m.leaf(itemLeaf, tick - age, 23, frame);
    };
    pose(source, 278732, 8.f);
    auto saved = sampleHandPhase(m, player, source);
    expect(bool(saved), "hands ownership and clocks");
    saved->clips = sampleHandClips(m, player, source, resolve);
    constexpr uintptr_t weapon = 0x30000, mod = weapon + 0x3310 + 984, c = weapon + 0x3140;
    constexpr uintptr_t values = 0x35000, destroyer = 0x36000;
    m.put(weapon + 0x38, inventory);
    m.put(mod + 8, destroyer);
    m.put(mod + 0xc0, int64_t{1999920});
    m.put(mod + 0x178, int64_t{-1});
    m.put(weapon + 0x19d0, 1);
    m.put(c, 5);
    m.put(c + 4, 3);
    m.put(c + 8, 2);
    m.put(c + 0x10, 1.f);
    m.put(c + 0x48, source - 2278652);
    m.put(c + 0x70, int64_t{1999920});
    m.put(c + 0x78, int64_t{1999920});
    m.put(c + 0x80, 1.f);
    m.put(c + 0x88, uint8_t{1});
    m.put(c + 0x89, uint8_t{1});
    m.put(c + 0xb0, .337013f);
    m.put(c + 0xb8, values);
    m.put(c + 0xc0, 10);
    m.put(values, 800.667f);
    m.put(values + 4, 16.6667f);
    auto blade = [&](bool mutate = false) {
        return sampleBlade(m, player, weapon, *saved, [&](uintptr_t resource) {
            if (resource == inventory) return "weapon/player/gauss_rifle";
            if (resource == destroyer) return "weapon/player/gauss_rifle_destroyer";
            if (mutate) m.put(values, 200.f);
            return resolve(resource);
        }, [] { return true; });
    };
    auto full = blade();
    expect(full && full->model && full->model->leaves.size() == 1 && full->model->leaves[0].name ==
        resolve(itemLeaf + 0x100) && full->state == 3 && full->duration == 1999920 &&
        full->values.size() == 10 && full->values[0] == 800.667f, "full charge, item model and event parameters");
    expect(!blade(true), "changed event payload while resolving the model");
    m.put(c + 0xc0, 33);
    expect(!blade(), "oversized event list read");
    m.put(c + 0xc0, 0);
    m.put(mod + 8, inventory);
    expect(!blade(), "unrelated mod accepted");
    m.put(mod + 8, destroyer);
    pose(now, 400000, 12.f);
    auto plan = [&] { return planHandIdle(m, player, *saved, now, resolve); };
    const auto expected = plan();
    const auto rebound = planHandIdle(m, player, *saved, now, resolve, now - 4000);
    expect(rebound && rebound->check.start == now - 4000 - 278732 &&
        !planHandIdle(m, player, *saved, now, resolve, now + 1), "replacement clock uses original load time");
    expect(expected && expected->clocks.size() == 4 && expected->clocks[2].address == spare + 0x28 &&
        expected->clocks[3].address == itemLeaf + 0x28, "include the inactive leaf and the right-hand item");
    m.put(itemDecl + 0x298, info + 0x100);
    m.put(itemDecl + 0x2a0, 1);
    m.put(info + 0x100, itemLeaf + 0x300);
    m.put(info + 0x110, 1);
    expect(!plan(), "an event on the item blocks both trees");
    m.put(itemDecl + 0x2a0, 0);
    pose(now + 40000, 318732, 9.f);
    expect(handIdleAdvanced(m, player, expected->check, now + 40000, resolve), "both models advanced");
    m.put(spare + 0x28, now - 400000);
    expect(!handIdleAdvanced(m, player, expected->check, now + 40000, resolve), "mixed clocks rejected");
}
}

template<class Expect>
void idleChecks(Expect expect) {
    idle_fixture::actorChecks(expect);
    idle_fixture::handChecks(expect);
}
