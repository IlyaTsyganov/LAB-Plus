#pragma once

#include "player_state_events.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace player11::event_detail {
// Borrowed addresses are confined to the two reads on the simulation thread.
inline bool readableRange(uintptr_t start, size_t bytes) {
    constexpr uintptr_t end = 0x800000000000ull;
    return start >= 0x10000 && !(start & 7) && start < end && bytes <= end - start;
}

struct Row {
    uintptr_t event = 0, receiver = 0;
    int64_t due = 0;
    uint64_t serial = 0;

    bool operator==(const Row& other) const {
        return event == other.event && receiver == other.receiver && due == other.due && serial == other.serial;
    }
};

struct Slot {
    uint32_t id, generation;
    uintptr_t entity, previous, next;
};
static_assert(sizeof(Row) == 32 && sizeof(Slot) == 32);

struct Header {
    uintptr_t queue = 0, rows = 0, slots = 0;
    int32_t count = 0, capacity = 0;
    uint64_t nextSerial = 0;

    bool operator==(const Header& other) const {
        return queue == other.queue && rows == other.rows && slots == other.slots &&
            count == other.count && capacity == other.capacity && nextSerial == other.nextSerial;
    }
};

template<class Memory>
bool readHeader(const Memory& memory, uintptr_t base, uintptr_t map, uintptr_t table,
    uint32_t slotCount, Header& h) {
    uintptr_t active = 0, vtable = 0;
    uint32_t count = 0;
    return memory.get(base + 0x6128718, active) && active == map &&
        memory.get(map + 0x9d010, h.queue) && readableRange(h.queue, 0x50) &&
        memory.get(h.queue, vtable) && vtable == base + 0x28dd270 &&
        memory.get(h.queue + 0x30, h.rows) && memory.get(h.queue + 0x38, h.count) &&
        memory.get(h.queue + 0x3c, h.capacity) && memory.get(h.queue + 0x48, h.nextSerial) &&
        h.count >= 0 && size_t(h.count) <= EventQueue::limit && h.capacity >= h.count &&
        (!h.capacity || readableRange(h.rows, size_t(h.capacity) * sizeof(Row))) &&
        memory.get(table, h.slots) && memory.get(table + 8, count) && count == slotCount &&
        readableRange(h.slots, count * sizeof(Slot));
}

struct Description {
    uintptr_t definition = 0;
    int32_t number = 0, arguments = 0;
    uint16_t receiver = QueuedEvent::unbound;

    bool operator==(const Description& other) const {
        return definition == other.definition && number == other.number &&
            arguments == other.arguments && receiver == other.receiver;
    }
};

struct Sample {
    std::vector<Row> heap;
    std::vector<Description> descriptions;
};

template<class Memory>
bool readSample(const Memory& memory, uintptr_t base, const WorldFrame& world, const Header& h, Sample& out) {
    if (!h.count) return true;
    out.heap.resize(h.count);
    out.descriptions.resize(h.count);
    if (!memory.read(h.rows, out.heap.data(), out.heap.size() * sizeof(Row))) return false;
    std::unordered_set<uintptr_t> active;
    std::unordered_map<uintptr_t, uint16_t> receivers;
    for (size_t i = 0; i < out.heap.size(); ++i) {
        const auto& row = out.heap[i];
        if (i) {
            const auto& parent = out.heap[(i - 1) / 2];
            if (row.due < parent.due || (row.due == parent.due && row.serial <= parent.serial)) return false;
        }
        // Cancellation clears only the first pointer. The receiver can
        // already be gone, so never follow the rest of a cancelled row.
        if (!row.event) continue;
        auto& d = out.descriptions[i];
        uintptr_t vtable = 0, receiver = 0;
        int64_t due = 0;
        if (row.serial >= h.nextSerial || row.due < 0 || !readableRange(row.event, 0x100) ||
            !readableRange(row.receiver, 0x38) || !active.insert(row.event).second ||
            !memory.get(row.event, vtable) || vtable != base + 0x28dd250 ||
            !memory.get(row.event + 0x10, d.definition) || !readableRange(d.definition, 0x60) ||
            !memory.get(row.event + 0xf0, due) || due != row.due ||
            !memory.get(row.event + 0xf8, receiver) || receiver != row.receiver ||
            !memory.get(d.definition + 0x2c, d.arguments) || d.arguments < 0 || d.arguments > 8 ||
            !memory.get(d.definition + 0x34, d.number) || d.number < 0 || d.number > UINT16_MAX) return false;
        receivers.emplace(row.receiver, QueuedEvent::unbound);
    }
    if (receivers.empty()) return true;
    std::vector<Slot> slots(world.capacity);
    if (!memory.read(h.slots, slots.data(), slots.size() * sizeof(Slot))) return false;
    for (const auto& object : world.entities) {
        const auto& slot = slots[object.index];
        if (!slot.entity || slot.id != object.id || slot.generation != object.generation) return false;
        const auto it = receivers.find(slot.entity);
        if (it == receivers.end()) continue;
        uintptr_t vtable = 0;
        uint8_t removed = 0;
        if (it->second != QueuedEvent::unbound || !readableRange(slot.entity, 0xa5) ||
            !memory.get(slot.entity, vtable) || vtable != base + object.type ||
            !memory.get(slot.entity + 0xa4, removed) || removed) return false;
        it->second = uint16_t(object.index);
    }
    for (size_t i = 0; i < out.heap.size(); ++i) {
        const auto& row = out.heap[i];
        if (row.event) out.descriptions[i].receiver = receivers.at(row.receiver);
    }
    return true;
}

template<class Memory, class Current>
std::optional<EventQueue> capture(const Memory& memory, uintptr_t base, uintptr_t map,
    uintptr_t tableOffset, const WorldFrame& world, Current current) {
    if (!world.valid() || !readableRange(base, 0x6128720) || !readableRange(map, 0x9d018) ||
        tableOffset > UINTPTR_MAX - map || !readableRange(map + tableOffset, 16) || !current()) return {};
    Header header, check;
    Sample first, second;
    const auto table = map + tableOffset;
    auto unchanged = [&] {
        return readHeader(memory, base, map, table, world.capacity, check) && check == header && current();
    };
    if (!readHeader(memory, base, map, table, world.capacity, header) ||
        !readSample(memory, base, world, header, first) || !unchanged() ||
        !readSample(memory, base, world, header, second) || !unchanged() ||
        first.heap != second.heap || first.descriptions != second.descriptions) return {};

    EventQueue result;
    result.entries.reserve(first.heap.size());
    for (size_t i = 0; i < first.heap.size(); ++i) {
        const auto& row = first.heap[i];
        if (!row.event) continue;
        const auto& d = first.descriptions[i];
        result.entries.push_back({row.serial, row.due - world.tick, d.receiver, uint16_t(d.number), uint8_t(d.arguments)});
    }
    // The heap array itself is not execution order. The 1.1 comparator
    // orders signed deadlines first and unsigned insertion serials second.
    std::sort(result.entries.begin(), result.entries.end(),
        [](const QueuedEvent& a, const QueuedEvent& b) { return a.precedes(b); });
    if (!result.valid(world)) return {};
    return result;
}
}
