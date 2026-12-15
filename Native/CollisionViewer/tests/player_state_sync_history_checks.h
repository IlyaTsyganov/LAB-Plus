#pragma once

#include "../src/player_state_sync_history.h"
#include "player_state_sync_checks.h"
#include <stdexcept>

inline void syncHistoryChecks() {
    using namespace player11;
    using Image = sync_fixture::Image;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    Image image;
    constexpr auto controller = Image::sync, actor = Image::actor;
    constexpr auto tick = Image::tick;
    constexpr uintptr_t baseLeaf = Image::leafAddress, actorLeaf = 0x28000, foreignTree = 0x29000;
    constexpr uintptr_t first = 0x2a000, second = 0x2b000;
    constexpr auto baseStack = controller + 0xc20, actorStack = actor + 0xc20;
    constexpr auto handler = actorStack + 0x170;
    constexpr auto born = tick - 300000;
    std::vector<uintptr_t> nodes{baseLeaf, actorLeaf};
    image.put(controller + 0x298, born);
    image.put(Image::active + 224, uint32_t{34});
    image.put(Image::active + 224 + 8, actor);
    image.put(Image::webAddress + 0x3a8, 5);
    image.put(Image::model + 128 * 4, actorLeaf);
    image.stack(actorStack, foreignTree, tick);
    for (auto node : nodes) {
        image.leaf(node, tick - 100000, 67, 3.f);
        image.put(node + 0x1d, uint8_t{});
        image.put(node + 0x1e, uint8_t{3});
    }
    auto list = [&](uintptr_t stack, uint32_t owner, uintptr_t records, int count) {
        image.put(stack + 0x168, owner);
        image.put(stack + 0x170, records);
        image.put(stack + 0x178, count);
        image.put(stack + 0x17c, count);
    };
    list(baseStack, 18, first, 2);
    list(actorStack, 34, second, 1);
    image.put(handler + 0x20, 1);
    image.put(handler + 0x4b8, 1);
    auto scene = image.sample().scene;
    check(scene && scene->clips && scene->participants.back().instance, "live history fixture");
    SyncFrame frame;
    frame.scene = *scene;
    frame.bindings = 3;
    frame.health = {100, 100, 0, 40, 40};
    frame.window.models = 5;
    const auto& clip = scene->clips->leaves.front();
    frame.window.leaves = {{0, clip}, {4, clip}};
    frame.window.markers = {{0, 0, 101, 1001}, {1, 2.5f, 102, 1002}, {0, 0, 101, 1003}, {1, 7, 103, 1004}};
    auto event = [&](uintptr_t at, size_t index, int64_t triggered) {
        const auto& marker = frame.window.markers[index];
        const auto node = nodes[marker.leaf];
        image.put(at, born);
        image.put(at + 8, triggered);
        image.put(at + 0x10, marker.number);
        image.put(at + 0x12, clip.counter);
        image.put(at + 0x14, marker.id);
        image.put(at + 0x18, node + 0x100);
        image.put(at + 0x20, marker.frame);
        image.put(at + 0x28, node);
    };
    event(first, 2, born + 4000);
    event(first + 48, 0, born + 4000);
    event(second, 1, tick);
    auto sample = [&] { return sampleSyncHistory(image, controller, frame, nodes); };
    const auto original = image.bytes;
    auto tracks = sample();
    check(tracks.size() == 2 && tracks[0].owner == 18 && tracks[0].leaf == 0 &&
        tracks[0].rows.size() == 2 && tracks[0].rows[0].marker == 2 && tracks[0].rows[1].marker == 0 &&
        tracks[0].rows[0].start == born && tracks[0].rows[0].triggered < clip.start &&
        tracks[1].owner == 34 && tracks[1].leaf == 1 && tracks[1].rows.size() == 1 &&
        tracks[1].rows[0].marker == 1 && tracks[1].rows[0].triggered == tick && image.bytes == original,
        "distinct same-frame occurrences, a consumed event on a non-root actor and pre-rewind times");
    auto excludeActor = [&](uintptr_t at, auto value, const char* message) {
        image.bytes = original;
        image.put(at, value);
        auto current = sample();
        check(current.size() == 1 && current.front().owner == 18, message);
    };
    image.put(actorStack + 0x699, uint8_t{1});
    auto local = sample();
    check(local.size() == 2 && local[1].local, "participant clock anchored to birth and current tick");
    image.put(second, born + 1);
    check(sample().size() == 1, "unanchored local time");
    excludeActor(actorStack + 0x699, uint8_t{2}, "invalid local clock");
    excludeActor(handler + 0x4b8, 0, "queued callback");
    excludeActor(handler + 0x38, 1, "open scope");
    excludeActor(handler + 0x428, 1, "critical callback");
    excludeActor(second + 8, tick - 1, "no current occurrence for the consumed event");
    excludeActor(second, born - 1, "occurrence predates this controller");
    excludeActor(second + 0x28, UINTPTR_MAX, "retired leaf is never dereferenced");
    excludeActor(second + 0x18, UINTPTR_MAX, "foreign animation");
    excludeActor(second + 0x10, int16_t{103}, "different event number");
    excludeActor(second + 0x12, uint8_t{2}, "different leaf initialization");
    excludeActor(second + 0x14, uint32_t{999}, "different event id");
    excludeActor(second + 0x20, 2.25f, "different marker frame");
    excludeActor(second + 0x24, int16_t{1}, "different loop");
    excludeActor(actorStack + 0x168, uint32_t{55}, "recycled stack owner");
    image.bytes = original;
    image.put(first + 0x14, uint32_t{1001});
    auto duplicate = sample();
    check(duplicate.size() == 1 && duplicate.front().owner == 34, "repeat cannot replace a missing event");
    image.bytes = original;
    image.put(handler + 8, 0);
    image.put(handler + 0x20, 0);
    image.put(handler + 0x4b8, 0);
    image.put(actorStack + 0x688, actorLeaf);
    check(sample().size() == 1, "direct root cannot hide missing history");
    frame.window.markers[1].frame = 4;
    auto empty = sample();
    check(empty.size() == 2 && empty.back().rows.empty(), "direct root before first event");
    image.put(actorStack + 0x688, foreignTree);
    check(sample().size() == 1, "zero records cannot establish a non-root binding");
    image.put(actorStack + 0x688, actorLeaf);
    image.stack(Image::player + 0xc20, actorLeaf, tick);
    image.put(Image::player + 0xc20 + 0x168, uint32_t{7});
    check(sample().size() == 1, "two different owners claim the same model");
    frame.window.markers[1].frame = 2.5f;
    image.bytes = original;
    image.put(handler + 8, 257);
    check(sample().empty(), "oversized history");
    image.bytes = original;
    image.put(Image::active + 224, uint32_t{35});
    check(sample().empty(), "different participant generation");
    image.bytes = original;
    image.unstable = second + 0x20;
    check(sample().empty(), "torn tracked frame");
    check(!syncHistoryLayoutMatches(GraphLookup{}), "missing reflected schema");
}
