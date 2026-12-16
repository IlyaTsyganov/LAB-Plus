#pragma once

#include "../src/player_state_sync_start.h"
#include "player_state_sync_seek_checks.h"
#include <limits>
#include <stdexcept>

inline void syncStartChecks() {
    using namespace player11;
    namespace start = sync_start;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    using Image = sync_fixture::Image;
    Image image;
    const auto scene = *image.sample().scene;
    constexpr auto attack = Image::player + start::melee;
    constexpr uintptr_t interaction = 0x30000, record = 0x31000, graph = 0x32000, node = 0x33000;
    constexpr uintptr_t list = Image::actor + start::aiMelee + 0x608, table = 0x35000;
    auto text = [](uintptr_t at) -> std::string {
        if (at == 1) return "test/interaction";
        if (at == 2) return "test/group";
        if (at == 3) return "front";
        return {};
    };
    const sync_cancel::Binding live{Image::sync, Image::actor, 0, interaction};
    image.put(attack + 0x260, 42);
    image.put(attack + 0x4b8, 42);
    image.put(attack + 0x2c8, interaction);
    image.put(attack + 0x320, Image::sync);
    image.put(attack + 0x2f8, graph);
    image.put(Image::sync + 0x1bf8, graph);
    image.put(attack + 0x300, node);
    image.put(node + 0x30, scene.node);
    image.put(attack + 0x308, 1.25f);
    const std::array<float, 12> basis{4, 5, 6, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    image.put(attack + 0x264, basis);
    image.put(attack + 0x2d8, uintptr_t{2});
    image.put(attack + 0x2e0, uintptr_t{3});
    image.put(interaction + 8, uintptr_t{1});
    image.put(interaction + 0xac, uint8_t{1});
    image.put(interaction + 0x1b8, record);
    image.put(interaction + 0x1c0, 1);
    image.put(interaction + 0x1c4, 2);
    image.put(record, uintptr_t{2});
    image.put(record + 8, uintptr_t{3});
    auto capture = [&] { return start::capture(image, Image::player, live, scene, text); };
    const auto key = capture();
    check(key && key->interaction == "test/interaction" && key->state == "front" &&
        key->subweb == "test/group" && key->transform == basis && key->priority == 1.25f,
        "accepted variant and transform");
    const auto before = image.bytes;
    auto reject = [&](uintptr_t at, auto value, const char* why) {
        image.put(at, value);
        check(!capture(), why);
        image.bytes = before;
    };
    reject(attack + 0x260, 41, "stale accepted state");
    reject(attack + 0x30c, uint8_t{1}, "unsupported time scale");
    reject(attack + 0x264, std::numeric_limits<float>::infinity(), "unbounded position");
    reject(attack + 0x270, -1.f, "reflected basis");
    reject(attack + 0x278, 1.f, "non-orthogonal basis");
    reject(attack + 0x300, uintptr_t{}, "missing node");
    reject(record + 8, uintptr_t{2}, "different state");
    reject(interaction + 0x1c0, 2, "random variant selection");
    reject(interaction + 0x120, 1, "boss stage transition");

    reject(interaction + 0x14c, uint8_t{1}, "server owned");
    constexpr uintptr_t storage = 0x13000;
    image.put(Image::actor + 0x58a0, storage);
    image.put(list, table);
    image.put(list + 8, 1);
    image.put(list + 12, 2);
    image.put(table, interaction);
    auto prepare = [&] { return start::prepare(image, Image::player, Image::actor, *key, text); };
    check(!prepare(), "no second request while busy");
    const auto busy = image.bytes;
    check(start::declaration(image, Image::actor, *key, text) == interaction && image.bytes == busy,
        "read-only declaration lookup before releasing the player");
    image.put(interaction + 0x1c0, 2);
    check(!start::declaration(image, Image::actor, *key, text), "reject ambiguous variant before release");
    image.bytes = busy;
    for (auto off : {0x2c8, 0x320, 0x380}) image.put(attack + off, uintptr_t{});
    const auto idle = image.bytes;
    const auto offer = prepare();
    check(offer && offer->declaration == interaction && offer->transform == basis &&
        offer->priority == key->priority && image.bytes == idle, "fresh declaration, no writes");
    image.put(storage + sync_cancel::aiInteraction, interaction);
    check(!prepare(), "another interaction owns this target");
    image.bytes = idle;
    image.put(Image::actor + start::aiMelee + 0x380, Image::sync);
    check(!prepare(), "another controller owns this target");
    image.bytes = idle;
    image.put(table + 8, interaction);
    image.put(list + 8, 2);
    check(!prepare(), "ambiguous declaration");
    image.bytes = idle;
    image.unstable = table;
    check(!prepare(), "torn declaration list");
    check(!start::layout(GraphLookup{}) &&
        !start::codeMatches([](auto at, auto, auto) { return at != start::execute; }),
        "refuse unresolved native execution");

    auto target = *sync_seek_fixture::sample(400000).sync;
    auto& cast = target.scene;
    auto actor = *cast.participants[1].target;
    actor.entity.type = aiEntityTable;
    cast.controller.entity.type = sync_cancel::controllerTable;
    cast.participants = {{0, 0, false, cast.player, actor}, {1, 1, false, actor, cast.player}};
    target.health = {100, 0, 200, 200, 0};
    target.tracks = {{1, actor.entity.id, {{0, cast.start, cast.tick}}}};
    target.entry = *key;
    int blocked = 42;
    check(start::canStart(target, [](int n) { return n == 27; }, &blocked) && blocked == -1 &&
        !start::canStart(target, [](int) { return false; }, &blocked) && blocked >= 0 &&
        size_t(blocked) < target.window.markers.size() && target.window.markers[blocked].number == 27,
        "identify the first marker that prevents reentry");
    target.health[2] = 100;
    check(!start::canStart(target, [](int) { return true; }), "inconsistent victim HP");
    target.health[2] = target.health[3];

    auto active = cast;
    check(!start::differentInteraction(target, active), "same scene uses clock seek");
    active.controller.entity.id += 50;
    active.controller.spawned = cast.tick + 1000;
    active.tick = active.controller.spawned + 10000;
    check(!start::differentInteraction(target, active), "repeated clip never bypasses seek guards");
    active.animation += "_other";
    check(start::differentInteraction(target, active), "different clip with same living target");
    active.participants[1].instance->entity.generation++;
    active.participants[0].target = active.participants[1].instance;
    check(!start::differentInteraction(target, active), "same token with new generation is not a new target");
    active.participants[1].instance->entity.id++;
    active.participants[0].target = active.participants[1].instance;
    active.animation = cast.animation;
    check(start::differentInteraction(target, active), "same clip with a distinct target");
    active.controller.spawned = cast.tick;
    check(!start::differentInteraction(target, active), "live controller must postdate the slot");
    active.controller.spawned = cast.tick + 1000;
    active.player.entity.generation++;
    active.participants[0].instance = active.player;
    active.participants[1].target = active.player;
    check(!start::differentInteraction(target, active), "new player generation");
    active.player = cast.player;
    active.participants[0].instance = active.player;
    active.participants[1].target = active.player;
    target.entry.reset();
    check(!start::differentInteraction(target, active), "active-only slot cannot request an abort");
    target.entry = *key;

    SyncWait wait{active.controller.entity.id, active.controller.spawned, active.tick, 100};
    wait.released = active.tick;
    ++wait.tick;
    check(!wait.readyForReplacement(wait.tick), "natural completion does not submit the replacement");
    wait.cancelledTarget = active.participants[1].instance->entity.id;
    wait.pendingVisibility.push_back(*active.participants[1].instance);
    check(!wait.readyForReplacement(wait.tick), "visibility must be settled first");
    wait.pendingVisibility.clear();
    --wait.tick;
    check(!wait.readyForReplacement(wait.tick), "never submit on the release tick");
    ++wait.tick;
    check(wait.readyForReplacement(wait.tick) && !wait.readyForReplacement(wait.tick + 1),
        "replacement uses the same observed post-release tick");
    wait.entering = true;
    check(!wait.readyForReplacement(wait.tick), "pending cancellation cannot be reused as a release");
    wait.entering = false;
    wait.tick = wait.released + FirstSyncTick::limit + 1;
    check(!wait.readyForReplacement(wait.tick), "release window cannot be renewed by polling");

    image.bytes = before;
    image.unstable = 0;
    constexpr uint32_t token = 1234;
    image.put(Image::sync, Image::base + sync_cancel::controllerTable);
    image.put(Image::sync + 0x298, Image::tick);
    image.put(Image::sync + 0x27e8, uint8_t{});
    image.put(Image::sync + 0x1d98, 0);
    image.put(node + 0x30, cast.node);
    image.put(Image::player + 0x70c8, uintptr_t{});
    image.put(attack + 0x338, interaction);
    image.put(attack + 0x318, token);
    image.put(attack + 0x31c, token);
    image.put(attack + 0x378, token);
    image.put(Image::actor + start::aiMelee + 0x380, Image::sync);
    auto inspect = [&](int id) {
        uint32_t received = 0;
        return start::admission(image, Image::base, Image::player, Image::actor, interaction,
            cast, id, Image::tick, received);
    };
    using State = start::Admission;
    check(inspect(42) == State::Empty && inspect(41) == State::Changed,
        "only this callback's new request can be completed");
    image.put(interaction + 0x10c, uint8_t{1});
    check(inspect(42) == State::Empty, "saved placement remains available");
    image.put(interaction + 0x14c, uint8_t{1});
    check(inspect(42) == State::Changed, "server initiated");
    image.put(interaction + 0x14c, uint8_t{});
    image.put(Image::sync + 0x1d98, 2);
    check(inspect(42) == State::Changed, "never bind partially initialized roles");
    image.put(Image::sync + 0x27e8, uint8_t{1});
    image.put(attack + 0x220, cast.player.entity.id);
    image.put(attack + 0x228, Image::player);
    image.put(attack + 0x240, actor.entity.id);
    image.put(attack + 0x248, Image::actor);
    image.put(Image::player + 0x7718, Image::sync);
    check(inspect(42) == State::Running, "never initialize a working controller twice");
    image.put(attack + 0x248, Image::model);
    check(inspect(42) == State::Changed, "replacement participant");
    image.put(attack + 0x248, Image::actor);
    image.unstable = attack + 0x318;
    image.reads = 0;
    check(inspect(42) == State::Changed, "controller changed while reading");
    cast.controller.spawned = cast.start + 200000;
    check(target.valid(), "fast forward may shift the clock before controller birth");
    target.tracks[0].rows[0].triggered = cast.controller.spawned - 1;
    check(!target.valid(), "event cannot fire before birth");
    target.tracks[0].rows[0].triggered = cast.tick;
    ++target.tracks[0].rows[0].start;
    check(!target.valid(), "unrelated pre-birth clock");
    const auto early = *sync_seek_fixture::sample(100000).sync;
    check(start::forwardOnly(target, early) && !start::forwardOnly(early, target),
        "model initialization is one way");
    SyncCueDefinition cue{2, 2, 4, "ae_hideParticipant_ByIndex", "4i", "idMD6Anim*;int;", "anim;index;"};
    check(cue.initializesModel() && !cue.presentation(), "only a fresh cast may initialize its models");
    cue.format = "4s";
    check(!cue.initializesModel(), "reused name with different signature");
}
