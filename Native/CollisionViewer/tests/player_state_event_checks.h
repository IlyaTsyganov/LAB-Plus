#pragma once

#include "../src/player_state_event_capture.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace event_fixture {
using player11::event_detail::Row;
using player11::event_detail::Slot;

struct Image {
    static constexpr uintptr_t base = 0x140000000, map = 0x200000, queue = 0x300000;
    static constexpr uintptr_t table = 0x61cb0, slots = 0x400000, rows = 0x410000;
    static constexpr uintptr_t receiver = 0x500000, outside = 0x510000, definition = base + 0x6200000;
    static constexpr uintptr_t first = queue + 0x50, second = first + 0x100, third = second + 0x100;
    player11::WorldFrame world{1000, 3, {{2, 17, 5, 0x1000}}, {}};
    std::array<Slot, 3> entities{};
    std::array<Row, 4> heap{{
        {0, UINTPTR_MAX, 950, 1}, // cancelled, discarded without consulting its stale receiver
        {first, receiver, 1100, 5},
        {second, outside, 990, 3},
        {third, receiver, 1100, 7}
    }};
    std::unordered_map<uintptr_t, std::vector<uint8_t>> cells;

    template<class T>
    void put(uintptr_t address, const T& value) {
        static_assert(std::is_trivially_copyable_v<T>);
        auto& bytes = cells[address];
        bytes.resize(sizeof(T));
        std::memcpy(bytes.data(), &value, sizeof(T));
    }

    bool read(uintptr_t address, void* output, size_t size) const {
        const auto it = cells.find(address);
        if (it == cells.end() || it->second.size() != size) return false;
        std::memcpy(output, it->second.data(), size);
        return true;
    }

    template<class T>
    bool get(uintptr_t address, T& value) const {
        return read(address, &value, sizeof(T));
    }

    Image() {
        put(base + 0x6128718, map);
        put(map + 0x9d010, queue);
        put(queue, base + 0x28dd270);
        put(queue + 0x30, rows);
        put(queue + 0x38, int32_t{4});
        put(queue + 0x3c, int32_t{8});
        put(queue + 0x48, uint64_t{8});
        put(map + table, slots);
        put(map + table + 8, world.capacity);
        entities[2] = {17, 5, receiver, 0, 0};
        put(slots, entities);
        put(receiver, base + 0x1000);
        put(receiver + 0xa4, uint8_t{0});
        put(rows, heap);
        put(definition + 0x2c, int32_t{2});
        put(definition + 0x34, int32_t{300});
        for (const auto& row : heap) {
            if (!row.event) continue;
            put(row.event, base + 0x28dd250);
            put(row.event + 0x10, definition);
            put(row.event + 0xf0, row.due);
            put(row.event + 0xf8, row.receiver);
        }
    }

    auto sample() const {
        return player11::event_detail::capture(*this, base, map, table, world, [] { return true; });
    }
};
}

template<class Expect>
void eventQueueChecks(Expect expect) {
    using event_fixture::Image;
    using player11::QueuedEvent;
    Image image;
    const auto saved = image.sample();
    expect(saved && saved->valid(image.world) && saved->entries.size() == 3, "omit cancelled events");
    const auto& pending = saved->entries;
    expect(pending[0].remaining == -10 && pending[0].receiver == QueuedEvent::unbound &&
        pending[1].receiver == 2 && pending[1].definition == 300 && pending[1].arguments == 2 &&
        pending[1].remaining == 100 && pending[1].serial == 5 && pending[2].serial == 7,
        "preserve overdue calls, identify entity slots and order equal deadlines by serial");
    auto now = *saved;
    now.entries.erase(now.entries.begin());
    now.entries.front().remaining = 50;
    now.entries.back().definition = 301;
    now.entries.push_back({9, 200, 2, 302, 1});
    expect(player11::compareEvents(*saved, now) ==
        "missing=1 added=1 changed=1 timing=1 unboundPairs=0", "separate queue changes from elapsed time");
    {
        auto after = image.world;
        after.tick += 500;
        auto progressed = *saved;
        for (auto& event : progressed.entries) event.remaining -= 50;
        const auto anchor = after.tick - 50;
        expect(player11::compareEvents(*saved, progressed, &image.world, &after, anchor) ==
            "missing=0 added=0 changed=0 timing=0 unboundPairs=1", "advance from the seek tick");
        ++after.entities.front().generation;
        expect(player11::compareEvents(*saved, progressed, &image.world, &after, anchor) ==
            "missing=0 added=0 changed=2 timing=0 unboundPairs=1", "detect a replaced receiver");
        expect(player11::compareEvents(*saved, progressed, &image.world, &after, after.tick + 1) ==
            "unavailable", "reject a future seek tick");
    }
    now.entries.back().serial = now.entries.front().serial;
    expect(!now.valid(image.world), "a serial cannot identify two calls");
    now = *saved;
    now.entries.back().receiver = 1;
    expect(!now.valid(image.world), "a bound event requires a populated world slot");
    now = *saved;
    now.entries.back().remaining = INT64_MAX;
    expect(!now.valid(image.world), "reject a delay that would overflow the deadline");

    auto reject = [&](auto damage, const char* message) {
        Image changed;
        damage(changed);
        expect(!changed.sample(), message);
    };
    reject([](Image& i) { i.put(Image::queue, uintptr_t{}); }, "unrecognized event system");
    reject([](Image& i) { i.put(Image::queue + 0x3c, int32_t{3}); }, "count beyond capacity");
    reject([](Image& i) {
        i.put(Image::queue + 0x38, int32_t{1025});
        i.put(Image::queue + 0x3c, int32_t{1025});
    }, "never truncate an oversized heap");
    reject([](Image& i) { i.put(Image::definition + 0x2c, int32_t{9}); }, "argument count exceeds storage");
    reject([](Image& i) { i.put(Image::definition + 0x34, int32_t{-1}); }, "invalid event definition");
    reject([](Image& i) { i.put(Image::first + 0xf8, Image::outside); }, "receiver mismatch");
    reject([](Image& i) { i.put(Image::first + 0xf0, int64_t{1101}); }, "deadline mismatch");
    reject([](Image& i) { ++i.world.entities[0].generation; }, "receiver slot reused");
    reject([](Image& i) { i.cells.erase(Image::second + 0x10); }, "incomplete event read");

    auto rejectRace = [&](auto change, const char* message) {
        Image changing;
        unsigned checks = 0;
        auto state = player11::event_detail::capture(changing, Image::base, Image::map, Image::table,
            changing.world, [&] {
                if (++checks == 2) change(changing);
                return true;
            });
        expect(!state, message);
    };
    rejectRace([](Image& i) { i.put(Image::definition + 0x34, int32_t{301}); },
        "definition changes between samples");
    rejectRace([](Image& i) {
        i.heap[1].event = 0;
        i.put(Image::rows, i.heap);
    }, "cancellation does not change the count");
    rejectRace([](Image& i) { i.put(Image::queue + 0x48, uint64_t{9}); }, "queue modified between reads");
    unsigned ticks = 0;
    expect(!player11::event_detail::capture(image, Image::base, Image::map, Image::table, image.world,
        [&] { return ++ticks < 3; }), "do not publish after a simulation tick change");
    image.put(Image::queue + 0x38, int32_t{0});
    image.put(Image::queue + 0x3c, int32_t{0});
    image.put(Image::queue + 0x30, uintptr_t{});
    const auto empty = image.sample();
    expect(empty && empty->entries.empty(), "an empty event queue is an observed state");
}
