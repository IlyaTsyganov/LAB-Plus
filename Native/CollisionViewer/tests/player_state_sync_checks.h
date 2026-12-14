#pragma once

#include "../src/player_state_sync.h"
#include "../src/player_state_sync_drops.h"
#include "../src/player_state_sync_wait.h"
#include "player_state_idle_checks.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <unordered_map>

namespace sync_fixture {
struct Image : idle_fixture::Image {
    static constexpr uintptr_t base = 0x140000000, map = 0x10000, player = 0x12000, sync = 0x1b000;
    static constexpr uintptr_t slots = 0x20000, active = 0x21000, roles = 0x22000, actor = 0x23000;
    static constexpr uintptr_t model = 0x26000, leafAddress = 0x27000, webAddress = sync + 0x1da8;
    static constexpr uintptr_t mapEntitiesOffset = 0x180, mapPlayerOffset = 0x1a0;
    static constexpr uint32_t playerVtableRva = 0x3000, imageSize = 0x10000;
    static constexpr int64_t tick = 2500000;
    PlayerLifetime life;
    uintptr_t unstable = 0;
    mutable int reads = 0;

    template<class T>
    bool get(uintptr_t at, T& value) const {
        if (at == unstable && ++reads > 1) return false;
        return idle_fixture::Image::get(at, value);
    }

    bool read(uintptr_t at, void* output, size_t count) const {
        if (at > bytes.size() || count > bytes.size() - at) return false;
        std::memcpy(output, bytes.data() + at, count);
        return true;
    }

    Image() {
        life.level = {map, 123, "game/sp/test"};
        life.player = player;
        life.id = 7;
        life.generation = 1;
        put(map + mapPlayerOffset, player);
        put(map + mapEntitiesOffset, slots);
        put(map + mapEntitiesOffset + 8, 4);
        put(slots, player11::event_detail::Slot{7, 1, player, 0, 0});
        put(slots + 32, player11::event_detail::Slot{18, 2, sync, 0, 0});
        put(slots + 64, player11::event_detail::Slot{34, 3, actor, 0, 0});
        put(player, base + playerVtableRva);
        put(sync, base + 0x4000);
        put(actor, base + 0x5000);
        put(player + 0x70c0, 18);
        put(player + 0x70c8, sync);
        put(player + 0x7460, 18);
        put(player + 0x7468, sync);
        put(sync + 0x1b00, life.id);
        put(sync + 0x1b08, player);
        put(sync + 0x27e8, uint8_t{1});
        put(webAddress + 0x870, sync);
        auto list = [&](uintptr_t at, uintptr_t address, int count) {
            put(at, address);
            put(at + 8, count);
            put(at + 12, count);
        };
        list(sync + 0x1d90, active, 2);
        list(sync + 0x1c18, roles, 2);
        put(active + 0xd8, roles);
        put(active + 8, player);
        put(active, life.id);
        put(active + 224 + 0xd8, roles + 184);
        put(active + 224 + 0x28, actor);
        put(active + 224 + 0x20, 34);
        put(roles + 0xa0, 1);
        put(roles + 184 + 0xa0, 1);
        web(webAddress, model, 1, 23, tick, 100000);
        stack(sync + 0xc20, leafAddress, tick);
        put(model, leafAddress);
        leaf(leafAddress, tick - 100000, 67, 3.25f);
        put(sync + 0x27f0, leafAddress + 0x100);
        put(sync + 0x2818, 3);
    }

    player11::PlayerSyncSample sample() const {
        return player11::sync_detail::capture(*this, base, life, tick, *this,
            [](uintptr_t) { return "test/paired-motion"; });
    }
};

template<class Expect>
void dropChecks(Expect expect) {
    using namespace player11;
    PlayerState saved, live;
    saved.ammo = {{"test", 4, 60, 0, 56}};
    live.ammo = saved.ammo;
    expect(!freesInventory(saved, live), "equal inventories do not trigger a pickup wait");
    live.ammo.front().count = 60;
    expect(freesInventory(saved, live), "lowering a pool enables another pickup");
    ++live.ammo.front().token;
    expect(!freesInventory(saved, live), "do not compare unrelated pools");
    live.health = 100;
    saved.health = 90;
    expect(freesInventory(saved, live), "the same rule applies to health");

    Image image;
    constexpr uintptr_t prop = Image::actor, component = 0x30000, definition = 0x32000;
    image.put(prop + 0x298, int64_t{1200});
    image.put(prop + 7588, uint8_t{1});
    image.put(prop + 7120, component);
    image.put(component, Image::base + 0x6000);
    image.put(component + 112, definition);
    image.put(definition + 256, 10.f);
    SyncWait wait{18, 1100, 1250, 100};
    wait.released = 1400;
    Vec3 position{3, 4, 0};
    auto pending = [&] {
        return drop_detail::pending(image, Image::map + Image::mapEntitiesOffset, wait, {},
            [](uintptr_t type) -> std::string {
                if (type == Image::base + 0x5000) return "idProp2";
                if (type == Image::base + 0x6000) return "idMovementThinkComponent";
                return {};
            },
            [&](uintptr_t address, Vec3& out) {
                out = position;
                return address == prop;
            });
    };
    const auto original = image.bytes;
    expect(pending() == true && original == image.bytes, "nearby dormant drop is observed without writes");
    position.x = 11;
    expect(pending() == false, "outside the attraction radius at the destination");
    position.x = 3;
    image.put(prop + 0x298, int64_t{1099});
    expect(pending() == false, "an older drop cannot block a scene load");
    image.put(prop + 0x298, int64_t{1401});
    expect(pending() == false, "unrelated drops after release cannot extend the wait");
    image.bytes = original;
    image.put(prop + 7588, uint8_t{0});
    expect(pending() == false, "ordinary props are ignored");
    image.bytes = original;
    image.put(prop + 0xac0, 1);
    expect(pending() == false, "pooled drop has finished");
    image.bytes = original;
    image.put(prop + 0xa4, uint8_t{1});
    expect(pending() == false, "deleted drop has finished");
    image.bytes = original;
    image.put(component + 112, uintptr_t{});
    expect(!pending(), "missing declaration cannot prove release");
    image.bytes = original;
    image.unstable = Image::slots + 68;
    expect(!pending() && wait.deadline() == 5100, "a torn generation cannot confirm or prolong a load");
}

template<class Expect>
void checks(Expect expect) {
    dropChecks(expect);
    using namespace player11;
    using State = PlayerSyncSample::State;
    std::unordered_map<std::string, GraphType> types;
    for (const auto& f : sync_detail::fields) {
        auto& type = types[f.type];
        type.complete = true;
        type.size = (std::max)(type.size, f.offset + f.size);
        type.fields.push_back({f.key, f.value, "", f.offset, f.size});
    }
    types["idSyncEntity"].parent = "idAnimatedEntity";
    types["idAnimator_SyncEntity"].parent = "idAnimator_AnimWeb";
    types["idSyncParticipant"].size = 184;
    GraphLookup lookup = [&](const std::string& name) -> const GraphType& { return types.at(name); };
    expect(sync_detail::layout(lookup), "sync reflected layout");
    ++types["idActiveSyncParticipant"].size;
    expect(!sync_detail::layout(lookup), "changed participant stride must reject before any reads");

    Image image;
    const auto before = image.bytes;
    const auto saved = image.sample();
    expect(saved.state == State::Active && saved.blocksPlacement() && saved.scene && saved.scene->node == 23 &&
        saved.scene->participants.size() == 2 && saved.scene->participants[1].target &&
        saved.scene->participants[1].target->entity.id == 34 && saved.scene->clips &&
        saved.scene->clips->leaves.front().lastEventFrame == 3.25f && image.bytes == before,
        "read the live cast and clip without changing a single byte");
    auto moved = *saved.scene;
    moved.controller.entity.index += 10;
    moved.participants[0].instance->entity.index += 3;
    expect(moved.sameCast(*saved.scene), "compacting the map table preserves live identities");
    ++moved.controller.spawned;
    expect(!moved.sameCast(*saved.scene), "another spawn at the same slot cannot claim a scene");
    image.put(Image::slots + 68, 4);
    auto next = image.sample();
    expect(next.scene && !saved.scene->sameCast(*next.scene) &&
        saved.scene->participants[1].target->entity.generation == 3,
        "map slot reuse must invalidate the cast while retaining its original identity");
    image.bytes = before;
    image.put(Image::active + 224 + 0xd8, Image::roles);
    next = image.sample();
    expect(next.scene && !saved.scene->sameCast(*next.scene),
        "two authored roles of the same type have distinct identities");
    image.bytes = before;
    image.put(Image::leafAddress + 0xc, uint8_t{99});
    next = image.sample();
    expect(next.scene && next.scene->sameCast(*saved.scene) && !next.scene->clips &&
        next.describe().find("clips=missing") != std::string::npos, "partial clip evidence must remain explicit");

    auto reject = [&](uintptr_t at, auto value, const char* message) {
        image.bytes = before;
        image.put(at, value);
        const auto result = image.sample();
        expect(result.state == State::Missing && !result.scene && result.blocksPlacement(), message);
    };
    reject(Image::sync + 0x1b08, Image::actor, "foreign sync owner");
    reject(Image::webAddress + 0x870, Image::actor, "foreign web owner");
    reject(Image::player + 0x7468, Image::actor, "conflicting live controller references");
    reject(Image::slots + 96 + 8, Image::actor, "ambiguous map row");
    reject(Image::active + 224 + 0x20, 35, "stale target token with the same entity address");
    reject(Image::active + 0xd8, Image::roles + 1, "misaligned static role");
    reject(Image::sync + 0x1d98, 3, "active cast larger than capacity");
    reject(Image::actor + 0xa4, uint8_t{1}, "target marked for deletion");
    reject(Image::slots + 4, 6, "player incarnation changed");
    image.bytes = before;
    for (auto at : {Image::slots + 68, Image::active + 224 + 0x20,
                    Image::webAddress + 0x600, Image::sync + 0x27e8}) {
        image.unstable = at;
        image.reads = 0;
        const auto changed = image.sample();
        expect(!changed.scene && changed.blocksPlacement(), "torn participant identity or phase");
    }
    image.unstable = 0;
    int64_t animationTick = 0;
    auto poll = [&] { return pollSyncRelease(image, Image::player, 18, 0, animationTick); };
    image.put(Image::webAddress + 0x7a0, Image::tick);
    expect(poll() == ReleasePoll::Busy && animationTick == Image::tick, "read the active scene clock");
    SyncWait wait{18, 0, Image::tick, 100};
    wait.tick += 4000000;
    wait.observe(animationTick, 4100);
    expect(wait.deadline() == 5100, "game time alone cannot prolong a stalled scene");
    wait.observe(wait.tick + 1, 4100);
    expect(wait.deadline() == 5100, "a future scene clock cannot extend the wait");
    image.put(Image::webAddress + 0x7a0, wait.tick);
    expect(poll() == ReleasePoll::Busy, "sample an advancing controller");
    wait.observe(animationTick, 4100);
    expect(wait.deadline() == 9100, "a long progressing scene can release after five seconds");
    wait.observe(animationTick, 8000);
    expect(wait.deadline() == 9100, "the same animation tick cannot renew the wait");
    SyncWait expired = wait;
    expired.tick++;
    expired.observe(expired.tick, 9100);
    expect(expired.deadline() == 9100, "an expired request cannot be revived");
    for (uint64_t now = 8100; now <= 24100; now += 4000) {
        wait.tick += 4000000;
        wait.observe(wait.tick, now);
    }
    expect(wait.deadline() == 29100, "a progressing phase transition survives until release at 25 s");
    SyncWait released = wait;
    released.released = released.tick;
    released.tick++;
    released.observe(released.tick, 28100);
    expect(released.deadline() == 29100, "updates after release cannot renew the wait");
    for (uint64_t now = 28100; now <= 44100; now += 4000) {
        wait.tick += 4000000;
        wait.observe(wait.tick, now);
    }
    expect(wait.deadline() == 45100, "continuous updates cannot exceed the absolute limit");
    image.unstable = Image::webAddress + 0x7a0;
    image.reads = 0;
    expect(poll() == ReleasePoll::Changed, "a torn animation clock must cancel the wait");
    image.unstable = 0;
    image.bytes = before;
    expect(poll() == ReleasePoll::Busy, "bound scene cannot release a deferred load");
    image.put(Image::sync + 0x298, int64_t{13});
    expect(poll() == ReleasePoll::Changed, "a reused token must cancel the wait");
    image.bytes = before;
    image.put(Image::player + 0x7460, 7);
    expect(poll() == ReleasePoll::Changed, "different controller must cancel the wait");
    image.bytes = before;
    image.unstable = Image::player + 0x7468;
    image.reads = 0;
    expect(poll() == ReleasePoll::Changed, "torn sync references must cancel the wait");
    image.unstable = 0;
    image.put(Image::player + 0x70c8, uintptr_t{});
    expect(image.sample().state == State::Active, "active melee ownership persists without a master link");
    image.put(Image::sync + 0x27e8, uint8_t{});
    expect(!image.sample().blocksPlacement(), "retained inactive melee reference has released control");
    image.put(Image::player + 0x7468, uintptr_t{});
    expect(image.sample().state == State::Idle, "empty sync references are a known idle observation");
    expect(poll() == ReleasePoll::Released, "the last link must leave before placement");
    image.put(Image::player + 0x7730, 18);
    image.put(Image::player + 0x7738, Image::sync);
    image.put(Image::sync + 0x27e8, uint8_t{1});
    expect(poll() == ReleasePoll::Busy, "detachment does not complete outstanding scene effects");
    expect(image.sample().state == State::Active, "new request after detachment still sees the scene");
    image.put(Image::sync + 0x27e8, uint8_t{});
    expect(poll() == ReleasePoll::Released, "completed scene can be retained as most recent");
    image.put(Image::player + 0x7730, 22);
    expect(poll() == ReleasePoll::Changed, "a different recent scene invalidates the wait");
}
}
