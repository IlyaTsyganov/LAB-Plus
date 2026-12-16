#pragma once

#include "../src/player_state_sync_traversal.h"
#include "player_state_sync_seek_checks.h"
#include <stdexcept>

inline void syncTraversalChecks() {
    using namespace player11;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    auto saved = sync_seek_fixture::sample(400000);
    auto& frame = *saved.sync;
    auto& scene = frame.scene;
    auto actor = *scene.participants[1].target;
    actor.entity.type = aiEntityTable;
    scene.controller.entity.type = sync_cancel::controllerTable;
    scene.participants = {{0, 0, false, scene.player, actor}, {1, 1, false, actor, scene.player}};
    frame.health = {100, 0, 200, 200, 0};
    frame.tracks = {{1, actor.entity.id, {{0, scene.start, scene.tick}}}};
    auto& entry = frame.entry.emplace();
    entry.interaction = "test/interaction";
    entry.subweb = "test/group";
    entry.state = "front";
    entry.priority = 1.25f;
    entry.transform = {4, 5, 6, 1, 0, 0, 0, 1, 0, 0, 0, 1};

    PlayerState live;
    live.life = saved.life;
    live.tick = saved.tick + 10000;
    live.health = live.maxHealth = 100;
    auto& move = live.traversal.emplace();
    move.phases[traversal::Ledge] = traversal::Phase{1, 1};
    move.ledge.serial = live.tick - 100;
    bool available = true;
    int probes = 0;
    auto inspect = [&](const SyncFrame& target, const PlayerState& source) {
        ++probes;
        return &source == &live && &target == &frame && available &&
            sync_start::canStart(target, [](int n) { return n == 27; });
    };
    auto allowed = [&] { return sync_traversal::canRelease(saved, live, inspect); };
    check(!saved.compatible(live) && allowed() && probes == 1, "scene slot never enables placement");
    available = false;
    check(!allowed() && probes == 2, "target or layout lost after prior inspection");
    available = true;
    frame.health[3] = 100;
    check(!allowed() && probes == 3, "entry still needs the ordinary target checks");
    frame.health[3] = 200;

    live.health = 75;
    check(!allowed(), "player HP mismatch");
    live.health = 100;
    ++live.life.respawns;
    check(!allowed(), "replacement player");
    --live.life.respawns;
    live.tick = saved.tick;
    check(!allowed(), "scene has to predate the current tick");
    live.tick += 10000;
    move.phases[traversal::WallGrab] = traversal::Phase{1, 1};
    check(!allowed(), "two traversal owners");
    move = {};
    move.phases[traversal::Climb] = traversal::Phase{3, 3, 3};
    move.climb.mover = true;
    check(!allowed(), "moving wall");
    move.climb.mover = false;
    check(allowed(), "stable climb");
    move = {};
    move.phases[traversal::Bar] = traversal::Phase{3, 3, 3};
    check(!allowed(), "unbound bar");
    move.bar.trigger = 1;
    check(allowed() && probes == 5, "bound bar");
    live.sync = frame;
    check(!allowed(), "another scene is active");
    live.sync.reset();
    auto invalid = saved;
    invalid.sync->health.clear();
    check(!sync_traversal::canRelease(invalid, live, inspect), "invalid slot before health lookup");
    invalid = saved;
    invalid.sync->entry.reset();
    check(!sync_traversal::canRelease(invalid, live, inspect), "seek-only slot");
    ++scene.participants[0].target->entity.generation;
    check(!allowed(), "replaced participant");
    --scene.participants[0].target->entity.generation;
    live.traversal.reset();
    check(!allowed() && probes == 5 && saved.valid(), "no release after exit, slot intact");
}
