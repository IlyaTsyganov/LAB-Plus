#pragma once

#include "../src/player_state_sync_reentry.h"
#include "player_state_sync_seek_checks.h"
#include "player_state_sync_checks.h"
#include <stdexcept>

inline void syncCancelChecks() {
    using namespace player11;
    namespace stop = player11::sync_cancel;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    using Image = sync_fixture::Image;
    SyncWait wait{53, 30000, 30000, 100};
    const auto limit = FirstSyncTick::limit;
    check(!wait.retryEntry(34000, 104, limit), "ordinary release wait cannot trigger cancellation");
    wait.entering = true;
    check(!wait.retryEntry(30000, 100, limit) && wait.retryEntry(34000, 104, limit) &&
        !wait.retryEntry(34000, 301, limit) && !wait.retryEntry(230001, 104, limit),
        "retry needs a new animation tick and both entry deadlines");
    wait.cancelledTarget = 34;
    check(!wait.retryEntry(38000, 108, limit), "no repeated abort after submission");

    Image image;
    auto scene = *image.sample().scene;
    scene.controller.entity.type = stop::controllerTable;
    scene.controller.spawned = 9000;
    auto victim = scene.participants[1].target.value();
    victim.entity.type = aiEntityTable;
    victim.entity.pool = 0;
    victim.spawned = 7500;
    auto& roles = scene.participants;
    roles = {{0, 0, false, scene.player, victim}, {1, 1, false, victim, scene.player}};
    SyncMember model = victim;
    model.entity.id = 42;
    model.entity.type = 0x8100;
    model.spawned = scene.controller.spawned;
    roles.push_back({2, 2, false, model, victim});

    constexpr auto player = Image::player, ctl = Image::sync, ai = Image::actor, base = Image::base;
    constexpr uintptr_t storage = 0x30000, decl = 0x2a000, list = 0x2b000, prop = 0x2c000;
    constexpr auto attack = player + 0x70e8, recipient = Image::active + 224;
    auto link = [&](uintptr_t at, const SyncMember& entity, uintptr_t address) {
        image.put(at, entity.entity.id);
        image.put(at + 4, entity.entity.id);
        image.put(at + 8, address);
    };
    link(attack + 0x378, scene.controller, ctl);
    link(attack + 0x220, scene.player, player);
    link(attack + 0x240, victim, ai);
    link(recipient, victim, ai);
    link(recipient + 224, model, prop);
    link(list, model, prop);
    image.put(ctl, base + stop::controllerTable);
    image.put(ctl + 0x298, scene.controller.spawned);
    image.put(ctl + 0x1b28, uint8_t{1});
    image.put(ctl + 0x1cab, uint8_t{1});
    image.put(ctl + 0x1c90, 4);
    image.put(ctl + 0x1d98, 3);
    image.put(ctl + 0x2c50, list);
    image.put(ctl + 0x2c58, 1);
    image.put(ctl + 0x2c5c, 1);
    image.put(prop, base + model.entity.type);
    image.put(prop + 0x298, model.spawned);
    image.put(Image::roles + 184 + 0xa0, 1);
    image.put(Image::roles + 184 + 0x90, 3);
    image.put(ai, base + aiEntityTable);
    image.put(ai + 0x298, victim.spawned);
    image.put(ai + 0x58a0, storage);
    image.put(attack + 0x338, decl);
    image.put(storage + stop::aiInteraction, decl);
    image.put(decl + 0xac, uint8_t{1});
    const auto original = image.bytes;
    auto resolve = [&] { return stop::resolve(image, base, player, ctl, scene); };
    const auto bound = resolve();
    check(bound && bound->actor == ai && bound->controller == ctl && bound->storage == storage &&
        bound->interaction == decl && image.bytes == original, "borrowed cancel owners");
    {
        constexpr auto table = Image::map + Image::mapEntitiesOffset;
        constexpr auto propRow = Image::slots + 96;
        const event_detail::Slot standIn{model.entity.id, model.entity.generation, prop, 0, 0};
        image.put(propRow, standIn);
        image.put(ai + stop::flagsOffset, uint8_t{0x88});
        image.put(prop + stop::flagsOffset, uint8_t{0x80});
        const auto hiddenVictim = image.bytes;
        const std::vector<SyncMember> cast{victim, model};
        unsigned calls = 0;
        auto restore = [&](bool available, bool effective) {
            calls = 0;
            return stop::restoreVisibility(image, base, table, victim.entity.id, cast,
                [&](uintptr_t actor) { return actor == ai && available; },
                [&](stop::Visual visual) {
                    const bool show = visual.state == stop::Visibility::Show && visual.instance == ai;
                    const bool hide = visual.state == stop::Visibility::Hide && visual.instance == prop;
                    check(show || hide, "only show the victim and hide its own stand-in");
                    ++calls;
                    if (effective) image.put(visual.instance + stop::flagsOffset, uint8_t(show ? 0x80 : 0x88));
                    return true;
                });
        };
        auto result = restore(true, true);
        check(result.confirmed && result.shown == 1 && result.hidden == 1 && calls == 2,
            "a live victim and a delayed corpse require opposite visibility changes");
        check(restore(true, true).confirmed && calls == 0, "an already restored cast needs no dispatch");
        image.put(propRow, event_detail::Slot{});
        result = restore(true, true);
        check(result.confirmed && result.retired == 1 && !calls, "engine already removed a stand-in");
        image.put(propRow, standIn);
        image.put(prop + 0xa4, uint8_t{1});
        check(restore(true, true).retired == 1 && !calls, "never touch a retiring model");
        image.bytes = hiddenVictim;
        check(!restore(false, true).confirmed && !calls, "no changes after death or another interaction");
        check(!restore(true, false).confirmed && calls == 1, "a successful call alone cannot confirm visibility");
        auto reject = [&](uintptr_t at, auto value) {
            image.put(at, value);
            check(!restore(true, true).confirmed && !calls, "do not reveal an unverified actor");
            image.bytes = hiddenVictim;
        };
        reject(Image::slots + 68, victim.entity.generation + 1);
        reject(ai + 0x298, victim.spawned + 1);
        reject(ai + 0xac0, 1);
        reject(ai + 0xa4, uint8_t{1});
        reject(ai + stop::flagsOffset, uint8_t{0x89});
        reject(propRow, victim.entity.id);
        image.put(propRow + 4, model.entity.generation + 1);
        check(!restore(true, true).confirmed && calls == 1, "never hide a replacement at a reused index");
        image.bytes = hiddenVictim;
        image.put(Image::slots + 64, standIn);
        image.put(propRow, event_detail::Slot{victim.entity.id, victim.entity.generation, ai, 0, 0});
        check(restore(true, true).confirmed && calls == 2, "table compaction preserves cast identity");
        image.bytes = hiddenVictim;
        image.unstable = ai + stop::flagsOffset;
        check(!restore(true, true).confirmed && !calls, "reject a torn visibility sample");
        image.unstable = 0;
        image.reads = 0;
        image.bytes = original;
        for (auto method : {stop::showActor, stop::hideModel}) {
            check(!stop::codeMatches([&](auto at, auto, auto) { return at != method; }),
                "visibility methods must match before aborting");
        }
    }
    auto refuse = [&](uintptr_t at, auto value, const char* message) {
        image.put(at, value);
        check(!resolve(), message);
        image.bytes = original;
    };
    for (int action : {0, 3, 4}) {
        image.put(ctl + 0x1c90, action);
        for (int finish : {0, 3}) {
            image.put(Image::roles + 184 + 0x90, finish);
            check(resolve().has_value(), "non-removing participant lifecycle");
        }
    }
    image.bytes = original;
    for (int action : {-1, 1, 2, 5}) refuse(ctl + 0x1c90, action, "unsafe controller lifetime");
    for (int action : {-1, 1, 2, 4, 5})
        refuse(Image::roles + 184 + 0x90, action, "unsafe victim lifetime");
    refuse(ctl + 0x1cd5, uint8_t{1}, "player-only abort is not a full release");
    refuse(ctl + 0x2ba8, uintptr_t{1}, "scripted controller");
    refuse(ctl + 0x2c58, 2, "short list of owned models");
    refuse(list + 4, 33u, "stale temporary model");
    refuse(attack + 0x248, player, "different attack target");
    refuse(attack + 0x338, uintptr_t{}, "missing interaction");
    refuse(storage + stop::aiInteraction, decl + 8, "AI and attack disagree");
    refuse(decl + 0xac, uint8_t{}, "not a lethal interaction");
    refuse(decl + 0x120, 7, "scripted stage transition");
    refuse(ai + 0x298, int64_t{7501}, "recycled victim");
    refuse(ctl + 0x27e8, uint8_t{}, "inactive controller");
    image.unstable = list + 8;
    check(!resolve(), "torn attachment");
    roles[2].instance->spawned--;
    check(!stop::target(scene), "unowned model");

    WorldFrame world;
    world.tick = 8100;
    world.capacity = 16;
    world.entities = {victim.entity};
    world.details = {{victim.entity.index, WorldKind::Actor, {}, {}, 200, 0, victim.spawned, aiMotionFlags}};
    auto canExit = [&](const SyncMember& actor) {
        return stop::canReleaseTo(world, actor, scene.controller.spawned);
    };
    check(canExit(victim), "same live target");
    auto newcomer = victim;
    newcomer.entity.id = 55;
    newcomer.entity.generation = 55;
    newcomer.spawned = 8500;
    check(canExit(newcomer), "load a slot saved before this target spawned at a reused index");
    auto now = world;
    now.tick = scene.tick;
    now.entities.front() = newcomer.entity;
    now.details.front().time = newcomer.spawned;
    now.details.front().health = 100;
    const auto plan = planActorHealth(world, now);
    check(plan.changes.empty() && plan.moves.empty() && plan.unmatched == 1,
        "an extra participant cannot inherit a saved actor's HP or motion");
    newcomer.entity.pool = 1;
    check(!canExit(newcomer), "pooled participant");
    newcomer.entity.pool = 0;
    newcomer.spawned = world.tick;
    check(!canExit(newcomer), "missing actor at the snapshot boundary");
    newcomer.spawned = victim.spawned;
    check(!canExit(newcomer), "no evidence that the missing actor was spawned later");
    newcomer.spawned = scene.controller.spawned + 1;
    check(!canExit(newcomer), "replacement participant born after the scene");
    newcomer.spawned = 8500;
    newcomer.entity.id = victim.entity.id;
    check(!canExit(newcomer), "conflicting saved ID even with a later birth");
    world.details.front().state = 1;
    check(!canExit(victim), "destination already dead");
    world.details.front().state = 0;
    world.entities.front().generation++;
    check(!canExit(victim), "another incarnation in destination");
    check(!stop::layout(GraphLookup{}) && !stop::codeMatches([](auto at, auto, auto) {
        return at != stop::setInteraction;
    }), "no call without matching layout and AI writer");

    auto episode = [&](int64_t age, int64_t shift, uint32_t generation) {
        auto frame = *sync_seek_fixture::sample(age).sync;
        auto& current = frame.scene;
        current.tick += shift;
        current.events.built = current.updated = current.tick;
        current.start += shift;
        current.controller.entity.type = stop::controllerTable;
        current.controller.entity.id = current.controller.entity.generation = generation;
        current.controller.spawned = current.start;
        auto temp = model;
        temp.entity.id = temp.entity.generation = generation + 1;
        temp.spawned = current.start;
        current.participants = {{0, 0, false, current.player, victim},
            {1, 1, false, victim, current.player}, {2, 2, false, temp, victim}};
        frame.health = {100, 0, 200, 200, 0, 0, 200};
        for (auto& leaf : frame.window.leaves) leaf.clip.start += shift;
        current.clips->leaves[0].start += shift;
        HandClip silent;
        silent.path = 1;
        silent.start = current.start;
        frame.window.silent.push_back({2, silent});
        frame.tracks = {{0, generation, {}}, {1, temp.entity.id, {}}};
        return frame;
    };
    auto first = episode(100000, 0, 45);
    auto second = episode(200000, 1000000, 82);
    auto entering = first.scene;
    entering.clips->leaves[0].weight = .25f;
    check(stop::builtForExit(entering), "native abort need not wait for full pose");
    entering.events.built--;
    check(!stop::builtForExit(entering), "missing handler update");
    const auto projected = repeatedPhase(first, second);
    check(projected && projected->target().phase.scene.sameCast(second.scene) &&
        projected->target().phase.scene.tick - projected->target().phase.scene.start == 100000 &&
        projected->target().track(1) && projected->target().track(1)->owner == 83 && first.tracks.back().owner == 46 &&
        projected->target().phase.window.silent.front().clip.start == second.scene.controller.spawned &&
        !sameSyncScene(first, second), "repeated phase keeps new owners and original slot");
    auto changed = second;
    changed.scene.participants[1].instance->entity.generation++;
    check(!repeatedPhase(first, changed), "victim replaced");
    changed = second;
    changed.scene.participants.back().instance->entity.type++;
    check(!repeatedPhase(first, changed), "replacement asset class differs");
    changed = second;
    changed.tracks.back().owner = victim.entity.id;
    check(!repeatedPhase(first, changed), "event reassigned to different role");
    changed = second;
    changed.window.silent.front().clip.start--;
    check(!repeatedPhase(first, changed), "unrelated inactive clock");
    first.window.markers[0].frame = 5;
    changed = second;
    changed.window.markers[0].frame = 5;
    changed.tracks.back().rows.push_back({0, changed.scene.start, changed.scene.tick});
    const auto earlier = repeatedPhase(first, changed);
    SyncBinding binding{ctl, 3, {Image::leafAddress, Image::leafAddress + 0x3000}};
    for (auto node : binding.nodes) {
        image.put(node + 12, uint8_t{2});
        image.put(node + 0x1e, changed.window.leaves.front().clip.counter);
    }
    check(earlier && earlier->target().phase.tracks.empty() && changed.tracks.back().rows.size() == 1 &&
        !planSyncSeek(image, earlier->target(), changed, binding), "world marker still requires authorization");
    const auto allowed = planSyncSeek(image, earlier->target(), changed, binding, [](int n) { return n == 27; });
    check(allowed && allowed->crossing.markers.size() == 1, "verified cue on repeated controller");
    first = episode(200000, 0, 45);
    first.window.markers[0].frame = 5;
    first.tracks.back().rows.push_back({0, first.scene.start, first.scene.tick});
    auto beforeEvent = episode(100000, 1000000, 82);
    beforeEvent.window.markers[0].frame = 5;
    const auto later = repeatedPhase(first, beforeEvent);
    check(later && later->target().phase.tracks.empty() && later->target().track(1) &&
        later->target().track(1)->rows.empty() && first.tracks.back().rows.size() == 1 &&
        !planSyncSeek(image, later->target(), beforeEvent, binding),
        "repeat cannot invent an occurrence or bypass declaration verification");
    const auto advance = planSyncSeek(image, later->target(), beforeEvent, binding,
        [](int n) { return n == 27; });
    check(advance && advance->crossing.markers.size() == 1 && advance->crossing.advance[1] &&
        std::none_of(advance->edits.begin(), advance->edits.end(), [&](const auto& edit) {
            return edit.at == binding.nodes[1] + 0x48;
        }), "retain the new handler cursor until it delivers the cue");
    const auto applied = beforeEvent.scene.tick;
    auto next = episode(204000, 1004000, 82);
    next.scene.controller.spawned = beforeEvent.scene.controller.spawned;
    next.scene.participants.back().instance->spawned = next.scene.controller.spawned;
    next.window.silent.front().clip.start = next.scene.controller.spawned;
    next.window.markers[0].frame = 5;
    next.tracks.back().rows.push_back({0, next.scene.controller.spawned, applied});
    check(syncProgressed(later->target().phase, next, applied) &&
        !syncCuesObserved(later->target(), next, applied, {0}), "old trigger does not confirm the repeat");
    next.tracks.back().rows[0].triggered = next.scene.tick;
    check(syncCuesObserved(later->target(), next, applied, {0}), "new owner delivered after seek");
    next.tracks.back().owner = victim.entity.id;
    check(!syncCuesObserved(later->target(), next, applied, {0}), "different handler cannot confirm");
    first.tracks.back().rows.clear();
    check(!repeatedPhase(first, beforeEvent), "the saved controller must have delivered the marker");
    changed.tracks.back().local = true;
    first = episode(100000, 0, 45);
    first.window.markers[0].frame = 5;
    first.window.markers.push_back({1, 1, 27, 171});
    changed.window.markers.push_back({1, 1, 27, 171});
    first.tracks.back().local = true;
    first.tracks.back().rows.push_back({1, first.scene.start, first.scene.tick});
    changed.tracks.back().rows.push_back({1, changed.scene.start + 1, changed.scene.tick});
    check(first.valid() && changed.valid() && !repeatedPhase(first, changed),
        "a rewind cannot lose the only anchor for a local clock");
}
