#pragma once

#include "../src/player_state_model_clocks.h"
#include "player_state_idle_checks.h"
#include <stdexcept>

inline void modelClockChecks() {
    using namespace player11;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    idle_fixture::Image m;
    constexpr uintptr_t player = 0x1000, hand = player + hands, web = hand + 0xfa8, item = hand + 0x2988;
    constexpr uintptr_t models = 0x20000, webDecl = 0x21000, info = 0x22000, inventory = 0x23000;
    constexpr uintptr_t render = 0x24000, joint = 0x25000, decl = 0x26000, itemDecl = 0x27000;
    constexpr uintptr_t root = 0x28000, left = 0x29000, right = 0x2a000, itemRoot = 0x2b000;
    constexpr uintptr_t active = 0x2c000, silent = 0x2d000, object = 0x2e000;
    constexpr int64_t source = 1000000, now = 5000000, anchor = now - 9000;
    auto resolve = [=](uintptr_t anim) {
        if (anim == left + 0x100) return "a.motion";
        if (anim == right + 0x100) return "b.motion";
        if (anim == active + 0x100) return "c.motion";
        if (anim == silent + 0x100) return "d.motion";
        return "";
    };

    m.put(hand + 0x338, player);
    m.put(hand + 0x350, render);
    m.put(render + 0x4c0, joint);
    m.put(joint, decl);
    m.put(web + 0x888, hand);
    m.put(web + 0x358, webDecl);
    m.put(webDecl + 0xf0, info);
    m.put(webDecl + 0xf8, 4);
    m.put(item + 8, inventory);
    m.put(inventory + 0xa0, itemDecl);
    m.put(item + 0x30, uint32_t{751});
    m.put(item + 0x38, object);
    m.put(object + 0xb0, player);
    m.put(object + 0x38, inventory);
    m.put(models, root);
    auto branch = [&](uintptr_t p, uintptr_t a, uintptr_t b) {
        m.put(p + 0x10, a);
        m.put(p + 0x18, b);
        m.put(p + 0x28, int64_t{-1});
        m.put(p + 0x30, int64_t{-1});
        m.put(a, p);
        m.put(b, p);
    };
    branch(root, left, right);
    branch(itemRoot, active, silent);

    auto pose = [&](int64_t tick, int64_t age, int slot, uint8_t counter, float frame) {
        m.web(web, models, 4, 17, tick, age);
        m.put(web + 0x5a8, int16_t{1});
        m.put(web + 0x5ac, int16_t{16});
        m.put(web + 0x5ae, int16_t{17});
        m.put(web + 0x5b0, int16_t{18});
        m.put(web + 0x5ec, 3);
        m.put(web + 0x6c4 + 16 * 2, 87);
        m.put(info + slot * 16 + 8, itemDecl);
        m.put(models + slot * 128, itemRoot);
        m.stack(hand + 0x358, root, tick);
        m.stack(item + 0x80, itemRoot, tick, true);
        m.put(hand + 0xf98, tick);
        m.put(item + 0xcc0, tick);
        m.leaf(left, tick - age, 81, frame, .75f);
        m.leaf(right, tick - age + 600, 41, frame, .25f);
        m.leaf(active, tick - age + 300, 81, frame);
        m.leaf(silent, tick - age - 5000, 23, frame, 0.f);
        m.put(active + 0x1d, uint8_t{});
        m.put(active + 0x1e, counter);
        m.put(active + 0x40, 1.25f);
        auto h = sampleHandPhase(m, player, tick);
        check(bool(h), "model clock phase");
        h->clips = sampleHandClips(m, player, tick, resolve);
        h->itemClips = idle_detail::sampleItemClips(m, player, *h, resolve);
        h->route = sampleRoute(m, web, h->node, h->start, h->updated);
        return *h;
    };
    const auto saved = pose(source, 400000, 1, 21, 15.f);
    auto clocks = sampleModelClocks(m, player, saved, resolve);
    check(clocks && clocks->seekable && clocks->hands.size() == 2 && clocks->item.size() == 2 &&
        clocks->item.back().weight == 0 && clocks->item.back().name == "d.motion" &&
        saved.itemClips->leaves.size() == 1, "preserve the complete tree alongside its active pose");
    m.put(silent + 0x10, uintptr_t{});
    const auto empty = sampleModelClocks(m, player, saved, resolve);
    check(empty && !empty->seekable && empty->item.size() == 1, "empty blend branch is diagnostic only");
    m.put(silent + 0x10, silent + 0x100);
    m.put(item + 0x80 + 0x688, uintptr_t{});
    const auto attached = sampleModelClocks(m, player, saved, resolve);
    check(attached && attached->seekable, "item with root owned directly by the current web");
    m.put(item + 0x80 + 0x688, itemRoot);
    m.put(item + 0x80 + 0x170 + 0x428, 1);
    auto diagnostic = sampleModelClocks(m, player, saved, resolve);
    check(diagnostic && !diagnostic->seekable && diagnostic->item.size() == 2,
        "an active critical event allows observation only");
    m.put(item + 0x80 + 0x170 + 0x428, 0);
    m.put(info + 16 + 8, uintptr_t{});
    m.put(models + 128, uintptr_t{});
    const auto live = pose(now, 140000, 2, 73, 5.f);
    auto plan = [&] { return planModelClocks(m, player, saved, *clocks, live, anchor, resolve); };
    {
        auto c = live.itemClips->leaves.front();
        c.rate = 1;
        c.fps = 30;
        c.fraction = -1;
        c.wrap = 0;
        c.scales[0] = c.scales[1] = c.scales[2] = 1;
        c.lastEventFrame = float(idle_detail::frame(now - c.start, c.frames, c.fps, false));
        auto limit = [&](float frame) {
            return model_clock_detail::beforeMarker(c, now, 300000, frame);
        };
        auto boundary = limit(7.5f);
        check(boundary && *boundary > 0 &&
            idle_detail::frame(now - c.start + *boundary, c.frames, c.fps, false) == 7 &&
            idle_detail::frame(now - c.start + *boundary + 1, c.frames, c.fps, false) == 8,
            "stop before the first simulation tick which would consume a fractional marker");
        check(!limit(2.f) && !limit(20.f), "no reverse seek or invented marker");
        c.wrap = 1;
        check(!limit(7.5f), "loop has no unambiguous next marker");
        c.wrap = 0;
        c.rate = 1.25f;
        check(!limit(7.5f), "custom playback rate");
        c.rate = 1;
        ++c.lastEventFrame;
        check(!limit(7.5f), "inconsistent event cursor");
    }
    const auto before = m.bytes;
    auto result = plan();
    check(result && result->clocks.size() == 5 && result->clocks[0].address == web + 0x600 &&
        result->clocks[0].after == anchor - 400000 && result->clocks[1].address == left + 0x28 &&
        result->clocks[2].after == anchor - 399400 && result->clocks[3].address == active + 0x28 &&
        result->clocks[3].after == anchor - 399700 && result->clocks[4].address == silent + 0x28 &&
        result->clocks[4].before == now - 145000 && result->clocks[4].after == anchor - 405000 &&
        m.bytes == before, "resolve the new model slot, retain individual clocks, never edit during planning");
    check(!planModelClocks(m, player, saved, {}, live, anchor, resolve), "no guessed clocks for old slots");
    check(!planModelClocks(m, player, saved, *diagnostic, live, anchor, resolve),
        "a fresh live tree cannot authorize a diagnostic source");
    auto change = [&](auto edit) {
        auto wrong = *clocks;
        edit(wrong.item.back());
        check(!planModelClocks(m, player, saved, wrong, live, anchor, resolve), "silent leaf mismatch");
    };
    change([](auto& c) { c.name += ".other"; });
    change([](auto& c) { c.path = 6; });
    change([](auto& c) { c.rate *= .5f; });
    change([](auto& c) { c.weight = .0005f; });
    change([](auto& c) { ++c.fps; });
    change([](auto& c) { c.scales[1] = 2.f; });
    auto mismatch = saved;
    ++mismatch.route->events.front().number;
    check(!planModelClocks(m, player, mismatch, *clocks, live, anchor, resolve), "different transition payload");
    auto reject = [&](uintptr_t at, auto replacement, const char* reason) {
        decltype(replacement) prior{};
        check(m.get(at, prior), "valid fixture address");
        m.put(at, replacement);
        check(!plan(), reason);
        m.put(at, prior);
    };
    reject(object + 0xb0, hand, "foreign owner");
    reject(item + 0x80 + 0x688, root, "foreign tree");
    reject(right, itemRoot, "wrong branch parent");
    reject(itemRoot + 0x18, active, "shared leaf");
    reject(root + 0x28, int64_t{42}, "branch time override");
    reject(silent + 0x44, 1, "synchronized background clip");
    reject(models + 2 * 128 + 0x78, uint8_t{1}, "model blend");
    reject(web + 0x6c4 + 16 * 2, 91, "stale route");
    reject(hand + 0x358 + 0x170 + 0x38, 1, "scoped event");
    reject(item + 0x80 + 0x170 + 0x428, 1, "critical event");
    reject(active + 0x1e, uint8_t{72}, "stale live leaf");

    // A real marker on an ancestor must match the handler's current leaf,
    // counter and id. The slot counter and the old model index are unrelated.
    constexpr uintptr_t parent = 0x30000, refs = 0x31000, events = 0x32000, rows = 0x33000;
    constexpr uintptr_t handler = item + 0x80 + 0x170;
    auto list = [&](uintptr_t at, uintptr_t data, int count) {
        m.put(at, data);
        m.put(at + 8, count);
        m.put(at + 12, count);
    };
    m.put(itemDecl + 0xb8, parent);
    list(parent + 0x298, refs, 1);
    m.put(refs, active + 0x300);
    list(refs + 8, events, 2);
    m.put(events + 0x34, 3.f);
    m.put(events + 0x38, int16_t{438});
    m.put(events + 0x40, uint32_t{20});
    m.put(events + 88 + 0x34, 9.5f);
    m.put(events + 88 + 0x38, int16_t{179});
    m.put(events + 88 + 0x40, uint32_t{21});
    check(!plan(), "a passed interrupt cannot be invented");
    list(handler, rows, 1);
    m.put(rows + 0x10, int16_t{438});
    m.put(rows + 0x12, uint8_t{73});
    m.put(rows + 0x14, uint32_t{20});
    m.put(rows + 0x18, active + 0x100);
    m.put(rows + 0x20, 3.f);
    m.put(rows + 0x28, active);
    check(bool(plan()), "matched live interrupt and a native item sound");
    reject(events + 88 + 0x38, int16_t{438}, "crossing an interrupt");
    reject(events + 88 + 0x28, 1, "unknown marker flags");
    reject(rows + 0x28, silent, "foreign event leaf");
    reject(rows + 0x12, uint8_t{21}, "stale event init counter");
    reject(rows + 0x14, uint32_t{19}, "different marker id");
    reject(parent + 0xb8, itemDecl, "cyclic declarations");
    reject(handler + 12, 0, "bogus tracked capacity");
    bool changed = false;
    auto torn = [&](uintptr_t anim) {
        if (!changed && anim == active + 0x100) {
            m.put(left + 0x28, now);
            changed = true;
        }
        return resolve(anim);
    };
    check(!planModelClocks(m, player, saved, *clocks, live, anchor, torn) && changed,
        "a late change to either model invalidates the entire plan");
}
