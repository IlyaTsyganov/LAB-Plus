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
    reject(0, 23, "unknown schema");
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

    // Both clips are on frame three. The first owner is resolved before
    // its first event. The second has already crossed two of its markers.
    restored.reset();
    window.markers = {{0, 7.f, 27, 170}, {1, 1.f, 27, 171}, {1, 2.f, 27, 172}, {1, 8.f, 27, 173}};
    check(source.store(9, scene) && source.store(10, scene) && save(source) && data[0] == 20,
        "unresolved scene histories retain v20");
    const std::vector<unsigned char> untracked(data.begin(), data.begin() + length);
    const auto start = frame.scene.start;
    const auto controller = frame.scene.controller.entity.id;
    const auto participant = frame.scene.participants.at(0).instance.value().entity.id;
    frame.tracks = {{0, controller, {}}, {1, participant, {{1, start, start + 33332}, {2, start, start + 66664}}}};
    check(source.store(10, scene) && save(source) && data[0] == 21,
        "a later resolved scene selects v21 after an earlier v20 scene");
    constexpr size_t header = 2 * sizeof(uint16_t) + sizeof(uint32_t) + sizeof(uint8_t);
    constexpr size_t row = sizeof(uint16_t) + 2 * sizeof(int64_t);
    const auto trackCount = untracked.size() + sizeof(uint16_t); // empty track list in slot nine
    const auto firstTrack = trackCount + sizeof(uint16_t);
    const auto secondTrack = firstTrack + header;
    const auto rows = secondTrack + header;
    check(length == rows + 2 * row, "unexpected size of v21 track records");
    reject(trackCount, 34, "too many tracks");
    reject(firstTrack, 2, "track without a matching leaf");
    reject(firstTrack + 2, 34, "a target without an instance cannot own a track");
    reject(secondTrack, 0, "duplicate leaf");
    reject(firstTrack + 6, 2, "invalid clock domain");
    reject(firstTrack + 6, 1, "unanchored local clock");
    reject(secondTrack + header - 1, 2, "oversized occurrence list");
    reject(rows, 2, "duplicated occurrence hides an earlier marker");
    reject(rows + row, 3, "future event in history");
    reject(rows + 9, 255, "occurrence before controller birth");
    reject(rows + row - 1, 1, "occurrence after snapshot");
    check(!Transfer::restore(restored, data.data(), length - 1) && !restored.active(),
        "truncated history cannot import earlier slots");
    check(Transfer::restore(restored, data.data(), length) && restored.get(9) && restored.get(9)->sync &&
        restored.get(9)->sync->tracks.empty() && restored.get(10) && restored.get(10)->sync,
        "mixed scene histories lost slot boundaries");
    const auto& tracks = restored.get(10)->sync->tracks;
    check(tracks.size() == 2 && tracks[0].leaf == 0 && tracks[0].owner == controller &&
        tracks[0].rows.empty() && tracks[1].leaf == 1 && tracks[1].owner == participant &&
        tracks[1].rows.size() == 2 && tracks[1].rows[0].marker == 1 && tracks[1].rows[0].start == start &&
        tracks[1].rows[1].marker == 2 && tracks[1].rows[1].triggered == start + 66664,
        "owner, marker or occurrence clocks changed in v21");
    restored.reset();
    auto& local = frame.tracks[1];
    local.local = true;
    local.rows.front().start = frame.scene.controller.spawned;
    check(source.store(10, scene) && save(source) && data[0] == 21 &&
        Transfer::restore(restored, data.data(), length) && restored.get(10) &&
        restored.get(10)->sync && restored.get(10)->sync->tracks.size() == 2 &&
        restored.get(10)->sync->tracks[1].local && !restored.get(10)->sync->tracks[0].local,
        "clock domains survive v21 handoff");
    check(!restored.get(10)->sync->entry, "old scene acquired an entry on v21 import");
    restored.reset();
    const auto plain = *source.get(9);
    check(source.store(9, scene) && source.store(10, plain) && save(source) && data[0] == 21,
        "a later v20 scene cannot lower the schema");
    check(source.store(10, scene) && save(source) && data[0] == 21, "both scenes have tracks");
    const std::vector<unsigned char> tracked(data.begin(), data.begin() + length);
    auto& entry = frame.entry.emplace();
    entry.interaction = "test/interaction";
    entry.subweb = "test/subweb";
    entry.state = "start";
    entry.transform = {1, 2, 3, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    entry.priority = 1.25f;
    entry.slowMotion = false;
    check(source.store(10, scene) && save(source) && data[0] == 22, "v21 slot hid a later v22 entry");
    // Slot nine gains an absent-entry flag before the final scene.
    const auto present = tracked.size() + 1;
    check(present < length && data.at(present) == 1, "missing scene entry flag");
    reject(present, 2, "nonbinary entry flag");
    reject(present + 1 + sizeof(uint32_t), 0, "embedded null in interaction name");
    reject(length - 1, 2, "nonbinary slow motion flag");
    check(!Transfer::restore(restored, data.data(), length - 1) && !restored.active(),
        "truncated entry accepted earlier slots");
    const std::vector<unsigned char> keyed(data.begin(), data.begin() + length);
    check(!Transfer::save(source, data.data(), length - 1, &rejected), "short v22 buffer accepted");
    check(Transfer::restore(restored, keyed.data(), length) && restored.get(9) && restored.get(9)->sync &&
        !restored.get(9)->sync->entry && restored.get(10) && restored.get(10)->sync &&
        restored.get(10)->sync->entry, "mixed v21 and v22 entry presence lost");
    const auto& key = *restored.get(10)->sync->entry;
    check(key.interaction == entry.interaction && key.subweb == entry.subweb && key.state == entry.state &&
        key.transform == entry.transform && key.priority == entry.priority && key.slowMotion == entry.slowMotion,
        "scene entry changed on import");
    check(save(restored) && length == keyed.size() && std::equal(keyed.begin(), keyed.end(), data.begin()),
        "v22 changed on repeat handoff");
    check(source.store(9, scene) && source.store(10, plain) && save(source) && data[0] == 22,
        "later v20 scene displaced entry");
    frame.entry.reset();
    check(source.store(9, scene) && source.store(10, scene) && save(source) && length == tracked.size() &&
        std::equal(tracked.begin(), tracked.end(), data.begin()), "removing entries must recover v21 exactly");
    check(source.store(9, plain), "restore untracked neighbor");
    frame.tracks.resize(1);
    check(source.store(10, scene) && save(source) && data[0] == 21,
        "a resolved track with no prior marker still needs v21");
    frame.tracks.clear();
    check(source.store(10, scene) && save(source) && length == untracked.size() &&
        std::equal(untracked.begin(), untracked.end(), data.begin()), "removing tracks must recover v20 exactly");
}
