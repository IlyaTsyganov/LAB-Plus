#pragma once

#include "../src/player_state_sync_cues.h"
#include "player_state_sync_seek_checks.h"
#include <stdexcept>

inline void syncCueChecks() {
    using namespace player11;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    sync_fixture::Image mem;
    constexpr uintptr_t base = 0x10000, table = 0x12000, def = 0x20000;
    const auto number = 27;
    mem.put(table + 8 * number, def);
    mem.put(def + 0x34, number);
    mem.put(def + 0x2c, 2);
    mem.put(def + 0x3c, 2);
    mem.put(def + 0x38, 4);
    for (uintptr_t i = 0; i < 4; ++i) mem.put(def + i * 8, i + 1);
    std::string fields[]{"", "ae_startFX", "4i", "idMD6Anim*;fxCondition_t;", "anim;condition;"};
    auto cue = [&](int index) {
        return presentationCue(mem, base, 0x30000, table, index,
            [&](uintptr_t key) { return key < 5 ? fields[key] : ""; });
    };
    check(cue(number) && !cue(number + 1) && !cue(-1) && !cue(4096), "validated point event identity");
    fields[1] = "ae_dropFatLoot";
    check(!cue(number), "world callback at the same event number");
    fields[1] = "ae_playAIVO";
    check(!cue(number), "name without signature");
    fields[2] = "4id";
    fields[3] = "idMD6Anim*;idDeclAIVoiceOver::aiVoiceOverCategory_t;idDeclAIVoiceOver*;";
    fields[4] = "anim;category;voiceOverDecl;";
    mem.put(def + 0x2c, 3);
    check(cue(number), "voice declaration");
    mem.unstable = def + 0x34;
    check(!cue(number), "declaration changed during classification");
    mem.unstable = 0;
    auto a = *sync_seek_fixture::sample(100000).sync;
    auto b = *sync_seek_fixture::sample(400000).sync;
    const auto owner = a.scene.player.entity.id;
    a.tracks = {{1, owner, {}}};
    b.tracks = {{1, owner, {{0, b.scene.start, b.scene.start + 366652}}}};
    check(a.valid() && b.valid(), "before and after event histories");
    SyncBinding binding{mem.sync, 3, {mem.leafAddress, mem.leafAddress + 0x3000}};
    for (auto node : binding.nodes) {
        mem.put(node + 12, uint8_t{2});
        mem.put(node + 0x1e, b.window.leaves[0].clip.counter);
    }
    const auto rewind = planSyncSeek(mem, a, b, binding, cue);
    const auto forward = planSyncSeek(mem, b, a, binding, cue);
    check(rewind && rewind->edits.size() == 5 && rewind->crossing.markers.size() == 1 &&
        rewind->crossing.advance.none(), "retire future events on rewind");
    check(forward && forward->edits.size() == 4 && forward->crossing.advance[1] &&
        std::none_of(forward->edits.begin(), forward->edits.end(), [&](const auto& e) {
            return e.at == binding.nodes[1] + 0x48;
        }), "let engine emit crossed cue on forward seek");
    check(!planSyncSeek(mem, a, b, binding), "no live classification, no crossing");
    auto previous = b;
    previous.tracks.clear();
    check(!planSyncSeek(mem, a, previous, binding, cue), "old untracked slots remain interval-bound");
    previous = b;
    previous.tracks.front().owner = b.scene.controller.entity.id;
    check(!planSyncSeek(mem, a, previous, binding, cue), "event changed owner");
    previous = b;
    previous.tracks.front().rows.clear();
    check(!planSyncSeek(mem, a, previous, binding, cue), "missing occurrence");
    previous = b;
    previous.tracks.front().local = true;
    previous.tracks.front().rows.front().start = previous.scene.controller.spawned;
    check(previous.valid() && !planSyncSeek(mem, a, previous, binding, cue),
        "aligned local and global handlers cannot be exchanged");
    const auto applied = b.scene.tick + 40000;
    auto after = [=](SyncFrame frame) {
        auto& scene = frame.scene;
        const auto elapsed = applied + 4000 - scene.tick;
        scene.tick += elapsed;
        scene.updated = scene.events.built = scene.tick;
        scene.start += elapsed;
        for (auto& leaf : frame.window.leaves) leaf.clip.start += elapsed;
        for (auto& clip : scene.clips->leaves) clip.start += elapsed;
        return frame;
    };
    auto next = after(b);
    check(next.valid() && !syncCuesObserved(b, next, applied, {0}), "old trigger is not a new delivery");
    next.tracks.front().rows.front().triggered = next.scene.tick;
    check(next.valid() && syncCuesObserved(b, next, applied, {0}) &&
        !syncCuesObserved(b, next, b.scene.tick - 1, {0}), "delivery belongs to this seek");
    check(syncCuesObserved(a, after(a), applied, {0}) &&
        !syncCuesObserved(a, next, applied, {0}), "retired marker absent on next tick");
    next.scene.controller.entity.generation++;
    check(!syncCuesObserved(b, next, applied, {0}), "replacement controller cannot confirm delivery");
    a.window.markers.push_back({0, 7, 90, 900});
    b.window.markers.push_back({0, 7, 90, 900});
    a.tracks.push_back({0, a.scene.controller.entity.id, {}});
    b.tracks.push_back({0, b.scene.controller.entity.id, {{1, b.scene.start, b.scene.start + 233324}}});
    check(a.valid() && b.valid() && !planSyncSeek(mem, a, b, binding, cue),
        "one unverified world marker blocks the whole crossing");
}
