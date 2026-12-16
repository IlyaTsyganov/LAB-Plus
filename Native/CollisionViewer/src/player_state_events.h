#pragma once

#include "player_state_world.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace player11 {
// A diagnostic view of pending calls. The receiver is an index in the
// accompanying world, never a pointer. Argument values are not captured.
struct QueuedEvent {
    static constexpr uint16_t unbound = UINT16_MAX;
    uint64_t serial = 0;
    int64_t remaining = 0;
    uint16_t receiver = unbound, definition = 0;
    uint8_t arguments = 0;

    bool precedes(const QueuedEvent& other) const {
        return remaining < other.remaining || (remaining == other.remaining && serial < other.serial);
    }
};

struct EventQueue {
    // Bound the diagnostic sample, including cancelled heap entries.
    static constexpr size_t limit = 1024;
    std::vector<QueuedEvent> entries;

    bool valid(const WorldFrame& world) const {
        if (entries.size() > limit || !world.valid()) return false;
        std::unordered_set<uint64_t> seen;
        for (size_t i = 0; i < entries.size(); ++i) {
            const auto& e = entries[i];
            if (e.arguments > 8 || e.remaining < -world.tick || e.remaining > INT64_MAX - world.tick ||
                (i && !entries[i - 1].precedes(e)) || !seen.insert(e.serial).second) return false;
            if (e.receiver == QueuedEvent::unbound) continue;
            const auto found = std::lower_bound(world.entities.begin(), world.entities.end(), e.receiver,
                [](const WorldObject& item, uint16_t index) { return item.index < index; });
            if (found == world.entities.end() || found->index != e.receiver) return false;
        }
        return true;
    }

    std::string describe() const {
        const auto unbound = std::count_if(entries.begin(), entries.end(),
            [](const QueuedEvent& e) { return e.receiver == QueuedEvent::unbound; });
        return std::to_string(entries.size()) + " unbound=" + std::to_string(unbound);
    }
};

// Serials identify pending calls within this live map. An unbound receiver
// cannot be compared by identity even when both calls share the same serial.
inline std::string compareEvents(const EventQueue& saved, const EventQueue& now,
    const WorldFrame* before = nullptr, const WorldFrame* after = nullptr, int64_t anchor = -1) {
    // At readback an unchanged deadline has already counted down one step.
    // A replacement in the same entity slot is a different receiver.
    if (bool(before) != bool(after) || (before && (anchor < before->tick || after->tick < anchor ||
        !saved.valid(*before) || !now.valid(*after)))) return "unavailable";
    const auto elapsed = after ? after->tick - anchor : 0;
    std::unordered_map<uint64_t, const QueuedEvent*> pending;
    for (const auto& e : saved.entries) pending.emplace(e.serial, &e);
    size_t added = 0, changed = 0, timing = 0, unbound = 0;
    for (const auto& e : now.entries) {
        const auto found = pending.find(e.serial);
        if (found == pending.end()) {
            ++added;
            continue;
        }
        const auto& old = *found->second;
        bool sameReceiver = old.receiver == e.receiver;
        if (old.receiver == QueuedEvent::unbound || e.receiver == QueuedEvent::unbound) ++unbound;
        else if (before && sameReceiver) {
            const auto* a = worldObject(*before, old.receiver);
            const auto* b = worldObject(*after, e.receiver);
            sameReceiver = a && b && a->sameIdentity(*b);
        }
        if (!sameReceiver || old.definition != e.definition || old.arguments != e.arguments) ++changed;
        if (old.remaining - elapsed != e.remaining) ++timing;
        pending.erase(found);
    }
    return "missing=" + std::to_string(pending.size()) + " added=" + std::to_string(added) +
        " changed=" + std::to_string(changed) + " timing=" + std::to_string(timing) +
        " unboundPairs=" + std::to_string(unbound);
}
}
