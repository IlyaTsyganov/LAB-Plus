#pragma once

#include "../src/player_state_sync_seek.h"
#include "player_state_sync_checks.h"
#include <stdexcept>

namespace sync_seek_fixture {
inline PlayerState sample(int64_t age = 100000) {
    using namespace player11;
    sync_fixture::Image image;
    PlayerState slot;
    slot.life = image.life;
    slot.life.record = 55;
    slot.life.campaignSlot = "test";
    slot.tick = image.tick;
    auto& frame = slot.sync.emplace();
    frame.scene = *image.sample().scene;
    frame.bindings = 3;
    auto& s = frame.scene;
    s.controller.spawned = 1000;
    s.start = s.tick - age;
    s.updated = s.events.built = s.tick;
    frame.health = {100, 0, 0, 0, 30};
    auto& c = s.clips->leaves.front();
    c.start = s.start;
    c.rate = c.weight = c.scales[0] = c.scales[1] = c.scales[2] = 1;
    c.wrap = 0;
    c.fraction = -1;
    c.frames = 90;
    c.fps = 30;
    c.lastEventFrame = float(idle_detail::frame(age, c.frames, c.fps, false));
    frame.window.models = 4;
    frame.window.leaves = {{0, c}, {3, c}};
    frame.window.markers = {{1, 10.5f, 27, 170}};
    return slot;
}

inline void checks() {
    using namespace player11;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    sync_fixture::Image mem;
    auto slot = sample();
    check(slot.valid(), "sync slot without any placement");
    auto saved = *slot.sync;
    auto first = saved.scene;
    first.tick = first.controller.spawned;
    first.clips.reset();
    first.events.built = 0;
    check(FirstSyncTick::unbuilt(first), "first controller observation without a graph");
    FirstSyncTick pending{1, 1, 100, first.controller, first.player};
    first.tick += 4200;
    check(!FirstSyncTick::unbuilt(first) && pending.matches(first, 105), "next tick within same controller");
    check(!pending.matches(first, 301), "no delayed save after pause");
    first.controller.entity.generation++;
    check(!pending.matches(first, 105), "first tick from replacement controller");
    auto live = *sample(300000).sync;
    SyncBinding binding{mem.sync, 3, {mem.leafAddress, mem.leafAddress + 0x3000}};
    for (auto node : binding.nodes) {
        mem.put(node + 12, uint8_t{2});
        mem.put(node + 0x1e, live.window.leaves[0].clip.counter);
        mem.put(node + 0x28, live.scene.start);
        mem.put(node + 0x48, live.window.leaves[0].clip.lastEventFrame);
    }
    mem.put(mem.webAddress + 0x600, live.scene.start);
    mem.put(mem.sync + 0x298, live.scene.controller.spawned);
    mem.put(mem.sync + 0x27f8, 1.f);
    mem.put(mem.webAddress + 0x878, 1.f);
    SyncBinding bound;
    auto bind = [&] { return bindSync(mem, mem.player, live.scene, bound); };
    check(bind() && bound.mask == binding.mask && bound.controller == mem.sync, "bound complete sync");
    mem.put(mem.sync + 0x2cc8, 1);
    check(!bind(), "camera cut history");
    mem.put(mem.sync + 0x2cc8, 0);
    mem.put(mem.sync + 0x1b50, live.scene.tick + 1);
    check(!bind(), "active interpolation");
    mem.put(mem.sync + 0x1b50, int64_t{0});
    mem.put(mem.sync + 0x2820, uintptr_t{0x10000});
    check(!bind(), "time curve");
    mem.put(mem.sync + 0x2820, uintptr_t{});
    mem.put(mem.sync + 0x27f8, .5f);
    check(!bind(), "scaled time");
    mem.put(mem.sync + 0x27f8, 1.f);
    check(bind(), "stable owner restored");
    const auto plan = planSyncSeek(mem, saved, live, binding);
    check(plan && plan->edits.size() == 5, "one node, two clocks and two event cursors");
    const auto initial = mem.bytes;
    auto matches = [&](const WindupEdit& edit, int64_t value) {
        return !std::memcmp(&mem.bytes[edit.at], &value, edit.width);
    };
    auto exchange = [&](const WindupEdit& edit, int64_t before, int64_t after) {
        if (!matches(edit, before)) return false;
        std::memcpy(&mem.bytes[edit.at], &after, edit.width);
        return true;
    };
    int writes = 0;
    check(applyWindup(*plan, matches, [&](auto& edit, auto before, auto after) {
        return ++writes != 4 && exchange(edit, before, after);
    }) == WriteResult::RolledBack && initial == mem.bytes, "partial seek is rolled back");
    check(applyWindup(*plan, matches, exchange) == WriteResult::Confirmed, "sync seek");
    for (auto node : binding.nodes) {
        int64_t start = -1;
        float frame = -1;
        check(mem.get(node + 0x28, start) && start == saved.scene.start &&
            mem.get(node + 0x48, frame) && frame == 3, "all models advanced to saved phase");
    }
    auto next = *sample(125000).sync;
    // The source is older than the application and one more tick elapsed.
    saved.scene.tick -= 50000;
    saved.scene.events.built = saved.scene.updated = saved.scene.tick;
    saved.scene.start -= 50000;
    saved.scene.clips->leaves[0].start -= 50000;
    for (auto& leaf : saved.window.leaves) leaf.clip.start -= 50000;
    check(syncProgressed(saved, next, next.scene.tick - 25000), "rebased clocks survive next update");
    next.window.leaves[1].clip.start++;
    check(!syncProgressed(saved, next, next.scene.tick - 25000), "secondary track drift");
    saved = *slot.sync;
    check(!sameSyncInterval(saved, *sample(400000).sync), "secondary model event boundary");
    check(!sameSyncInterval(*sample(400000).sync, saved), "forward event boundary");
    live.scene.participants.back().target->entity.generation++;
    check(!sameSyncInterval(saved, live), "replaced actor generation");
    live = *sample(300000).sync;
    live.health.back()--;
    check(!sameSyncInterval(saved, live), "participant damage");
    live = *sample(300000).sync;
    live.window.leaves[1].clip.weight = .5f;
    check(live.blendingIn() && !live.valid(), "incomplete entry blend cannot be sought");
    live = *sample(300000).sync;
    live.bindings = 2;
    check(!sameSyncInterval(saved, live), "detaching scene");
    live = *sample(300000).sync;
    live.scene.start = -1;
    check(!sameSyncInterval(saved, live), "missing node clock");
    live = *sample(300000).sync;
    live.scene.camera++;
    check(!sameSyncInterval(saved, live), "new camera");
    live = *sample(300000).sync;
    live.window.leaves[1].clip.counter++;
    check(!sameSyncInterval(saved, live), "leaf restarted");
    PlayerStateSession session;
    check(session.store(3, slot) && session.status().find("3(sync)") != std::string::npos, "sync state status");
    slot.sync->window.markers.front().leaf = 12;
    check(!session.store(3, slot) && session.get(3)->valid(), "bad sync leaves previous slot intact");
    session.reset();
    check(!session.get(3), "cleared at level change");
}
}
