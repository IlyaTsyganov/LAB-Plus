#pragma once

#include "../dev/state_transfer.h"
#include "player_state_sync_seek_checks.h"
#include <algorithm>
#include <stdexcept>
#include <vector>

inline void syncTransferChecks() {
    using namespace player11;
    using devStates::Transfer;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    auto scene = sync_seek_fixture::sample();
    check(scene.valid() && scene.sync && !scene.sync->window.leaves.empty(), "valid scene for handoff");
    scene.origin.x = 37;
    scene.health = 91;
    auto& frame = *scene.sync;
    auto& window = frame.window;
    if (window.markers.empty()) window.markers.push_back({0, 4.5f, 179, 701});
    HandClip empty;
    empty.path = 1;
    empty.counter = 7;
    window.silent.push_back({window.models++, empty});

    // An earlier v19 slot must not hide a later scene from schema selection.
    PlayerState ordinary;
    ordinary.life = scene.life;
    ordinary.tick = scene.tick;
    ordinary.health = 60;
    ordinary.maxHealth = 100;
    ordinary.selection = WeaponSelection{9, 17};
    auto& phase = ordinary.handPhase.emplace();
    phase.sampled = ordinary.tick;
    phase.node = 1;
    phase.held = 9;
    ordinary.held = HeldActions{HeldActions::attack};
    ordinary.continuingAttack = true;
    ordinary.actionDeadlines = ActionDeadlines{9, 31};
    auto& clocks = ordinary.moduleAction.emplace().clocks;
    clocks.hands.push_back(window.leaves.front().clip);
    clocks.item = clocks.hands;
    ordinary.loopPrefix = LoopPrefix{0x1234, 2};

    PlayerStateSession source;
    std::vector<unsigned char> data(devStates::maxTransferBytes);
    uint32_t length = 0;
    auto save = [&](const PlayerStateSession& session) {
        return Transfer::save(session, data.data(), devStates::maxTransferBytes, &length);
    };
    check(source.store(1, ordinary) && save(source) && data[0] == 19, "retain v19 without scenes");
    const std::vector<unsigned char> legacy(data.begin(), data.begin() + length);
    check(source.store(10, scene) && save(source) && data[0] == 20, "scene after v19 slot selects v20");
    uint32_t rejected = 0;
    check(!Transfer::save(source, data.data(), length - 1, &rejected), "short v20 buffer must fail");

    // The old final presence flag now precedes the last lifetime. Slot one
    // gained one discriminator. The two strings have uint32 length prefixes.
    const auto lifetimeBytes = 4 * sizeof(uintptr_t) + 6 * sizeof(uint32_t) + sizeof(int64_t) +
        scene.life.level.name.size() + scene.life.campaignSlot.size();
    const auto tag = legacy.size() + 1 + lifetimeBytes;
    check(tag + sizeof(int64_t) < length && data[tag] == 1, "scene discriminator follows lifetime");
    PlayerStateSession restored;
    auto reject = [&](size_t at, unsigned char bad, const char* message) {
        const auto original = data.at(at);
        data[at] = bad;
        check(!Transfer::restore(restored, data.data(), length) && !restored.active(), message);
        data[at] = original;
    };
    reject(0, 21, "unknown schema");
    reject(tag, 2, "nonbinary scene discriminator");
    reject(tag + 1, static_cast<unsigned char>(data[tag + 1] ^ 1), "slot and scene clock mismatch");
    constexpr size_t markerBytes = sizeof(uint8_t) + sizeof(float) + sizeof(int16_t) + sizeof(uint32_t);
    reject(length - markerBytes, 255, "event marker with no owning leaf");
    reject(length - markerBytes * window.markers.size() - 1, 255, "oversized event list");
    check(!Transfer::restore(restored, data.data(), length - 1) && !restored.active(),
        "truncated scene must not import an earlier slot");
    check(Transfer::restore(restored, data.data(), length), "import mixed slots after rejected handoffs");
    const auto* first = restored.get(1);
    const auto* last = restored.get(10);
    check(first && !first->sync && first->health == 60 && first->loopPrefix &&
        first->loopPrefix->signature == 0x1234 && !restored.get(2), "ordinary slot and holes preserved");
    check(last && last->sync && last->life == scene.life && last->tick == scene.tick &&
        last->origin.x == 0 && last->health == 0 &&
        last->sync->scene.sameCast(frame.scene) && last->sync->scene.animation == frame.scene.animation &&
        last->sync->scene.controller.entity.index == frame.scene.controller.entity.index &&
        last->sync->scene.events.built == frame.scene.events.built && last->sync->health == frame.health &&
        last->sync->bindings == frame.bindings && last->sync->window.sameInterval(window),
        "scene cast, model clocks, events and health preserved");
    const std::vector<unsigned char> mixed(data.begin(), data.begin() + length);
    check(save(restored) && length == mixed.size() && std::equal(mixed.begin(), mixed.end(), data.begin()),
        "v20 changed on repeat handoff");
    source.reset();
    check(source.store(1, *first) && save(source) && length == legacy.size() &&
        std::equal(legacy.begin(), legacy.end(), data.begin()), "ordinary v19 wire format changed");
}
