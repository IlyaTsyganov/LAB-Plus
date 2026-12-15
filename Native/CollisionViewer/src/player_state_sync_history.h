#pragma once

#include "player_state_sync_events.h"
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace player11 {
inline bool syncHistoryLayoutMatches(const GraphLookup& lookup) {
    constexpr auto tracked = "idAnimEventHandler::trackedEvent_t";
    return syncEventLayoutMatches(lookup) &&
        hudField(lookup, tracked, "startTime", timeType, 0, 8) &&
        hudField(lookup, tracked, "triggeredTime", timeType, 8, 8);
}

namespace sync_history_detail {
// Only nodes reached by the live graph walk are ever dereferenced. The
// handler can retain a leaf from a dead branch, even at the same address.
struct Leaf {
    uintptr_t animation = 0;
    uint32_t owner = 0;
    bool ambiguous = false;
    std::vector<uint16_t> markers;
};

template<class Memory>
struct Reader {
    StateObservation<Memory> observed;
    const SyncFrame& frame;
    const std::vector<uintptr_t>& nodes;
    std::vector<Leaf> leaves;
    std::vector<SyncTrack> tracks;
    int remaining = 2048;

    template<class T>
    bool same(uintptr_t at, T expected) const {
        T value{};
        return observed.get(at, value) && value == expected;
    }

    bool bindLeaves(uintptr_t controller) {
        const auto web = controller + 0x1da8;
        uintptr_t models = 0;
        if (!same(web + 0x870, controller) || !same(web + 0x7a0, frame.scene.tick) ||
            !same(controller + 0x27e8, uint8_t{1}) || !same(web + 0x3a8, frame.window.models) ||
            !observed.get(web + 0x3a0, models) ||
            !event_detail::readableRange(models, 128 * frame.window.models)) return false;
        for (size_t i = 0; i < nodes.size(); ++i) {
            const auto node = nodes[i];
            const auto& input = frame.window.leaves[i];
            const auto& clip = input.clip;
            if (!event_detail::readableRange(node, 0x60) ||
                std::find(nodes.begin(), nodes.begin() + i, node) != nodes.begin() + i ||
                !same(node + 12, uint8_t{2}) || !same(node + 0x1e, clip.counter) ||
                !same(node + 0x28, clip.start) || !same(node + 0x48, clip.lastEventFrame) ||
                !observed.get(node + 0x10, leaves[i].animation) || !leaves[i].animation) return false;
            // Revalidate this path up to the exact model root before
            // accepting handler evidence for a nested input.
            auto child = node;
            for (auto path = clip.path; path > 1; path >>= 1) {
                uintptr_t parent = 0;
                uint8_t type = 0;
                if (!observed.get(child, parent) || !event_detail::readableRange(parent, 0x38) ||
                    !observed.get(parent + 12, type) || (type != 0 && type != 3 && type != 4) ||
                    !same(parent + ((path & 1) ? 0x18 : 0x10), child)) return false;
                child = parent;
            }
            if (!same(models + 128 * input.model, child)) return false;
        }
        for (size_t i = 0; i < frame.window.markers.size(); ++i) {
            const auto& marker = frame.window.markers[i];
            if (frame.window.passed(i)) leaves[marker.leaf].markers.push_back(uint16_t(i));
        }
        return true;
    }

    size_t claim(uintptr_t node, uint32_t owner) {
        const auto index = size_t(std::find(nodes.begin(), nodes.end(), node) - nodes.begin());
        if (index < leaves.size()) {
            auto& leaf = leaves[index];
            if (leaf.owner && leaf.owner != owner) leaf.ambiguous = true;
            leaf.owner = owner;
        }
        return index;
    }

    bool occurrence(uintptr_t at, size_t index, SyncOccurrence& row) const {
        int16_t number = -1;
        uint32_t id = 0;
        float eventFrame = 0;
        const auto& leaf = leaves[index];
        const auto& clip = frame.window.leaves[index].clip;
        if (!same(at + 0x18, leaf.animation) || !same(at + 0x12, clip.counter) ||
            !same(at + 0x24, int16_t{}) || !observed.get(at + 0x10, number) ||
            !observed.get(at + 0x14, id) || !observed.get(at + 0x20, eventFrame) ||
            !observed.get(at, row.start) || !observed.get(at + 8, row.triggered)) return false;
        bool matched = false;
        for (auto i : leaf.markers) {
            const auto& marker = frame.window.markers[i];
            if (id != marker.id || number != marker.number || eventFrame != marker.frame) continue;
            if (matched) return false;
            row.marker = i;
            matched = true;
        }
        return matched;
    }

    bool inspect(uintptr_t entity, const SyncMember& member) {
        const auto stack = entity + 0xc20;
        const auto handler = stack + 0x170;
        const auto owner = member.entity.id;
        uintptr_t list = 0, root = 0;
        int count = 0, capacity = 0;
        if (!owner || !event_detail::readableRange(entity, 0x1b00) ||
            !same(entity + 0x298, member.spawned) || !same(entity + 0xa4, uint8_t{}) ||
            !same(entity + 0xac0, member.entity.pool) || !observed.get(stack + 0x688, root) ||
            !observed.get(handler + 8, count) || count < 0 || count > 256 || count > remaining) return false;
        auto index = claim(root, owner);
        if (!count && index == nodes.size()) return true;
        if (count && (!observed.get(handler, list) || !observed.get(handler + 12, capacity) ||
            capacity < count || capacity > 1024 || !event_detail::readableRange(list, 48 * count))) return false;
        remaining -= count;
        int triggered = 0;
        int64_t pause = 0;
        uint8_t local = 0;
        bool usable = same(stack + 0x168, owner) && observed.get(stack + 0x699, local) && local <= 1 &&
            observed.get(stack + 0x690, pause) && pause < 0 && same(handler + 0x4c0, frame.scene.tick) &&
            observed.get(handler + 0x20, triggered) && triggered >= 0 && triggered <= count &&
            same(handler + 0x4b8, triggered) && same(handler + 0x38, 0) && same(handler + 0x428, 0);

        // A participant can animate through an intermediate tree. Require
        // every tracked record to name one and the same verified play node.
        // Without any records only a direct root match is evidence.
        SyncTrack track;
        track.owner = owner;
        track.local = local != 0;
        int thisTick = 0;
        for (int i = 0; i < count; ++i) {
            const auto at = list + 48 * i;
            uintptr_t node = 0;
            if (!observed.get(at + 0x28, node)) return false;
            const auto current = claim(node, owner);
            if (index == nodes.size()) index = current;
            if (current == nodes.size() || current != index || leaves[current].markers.size() != size_t(count))
                usable = false;
            if (!usable) continue;
            auto& row = track.rows.emplace_back();
            if (!occurrence(at, current, row)) usable = false;
            if (row.triggered == frame.scene.tick) ++thisTick;
        }
        if (!usable || (triggered && triggered != thisTick)) return true;
        track.leaf = uint16_t(index);
        if (frame.validTrack(track)) tracks.push_back(std::move(track));
        return true;
    }
};
}

// Call only after sampling the live scene and its model declarations in
// this callback. Unrelated or incomplete handlers cannot attest a track.
template<class Memory>
std::vector<SyncTrack> sampleSyncHistory(const Memory& memory, uintptr_t controller,
    const SyncFrame& frame, const std::vector<uintptr_t>& nodes) {
    const auto& scene = frame.scene;
    if (nodes.size() != frame.window.leaves.size() || !frame.valid() ||
        !event_detail::readableRange(controller, 0x2ce0)) return {};
    sync_history_detail::Reader<Memory> reader{{memory, {}}, frame, nodes,
        std::vector<sync_history_detail::Leaf>(nodes.size()), {}};
    uintptr_t roles = 0;
    if (!reader.observed.get(controller + 0x1d90, roles) ||
        !reader.same(controller + 0x1d98, int(scene.participants.size())) ||
        !event_detail::readableRange(roles, 224 * scene.participants.size()) ||
        !reader.bindLeaves(controller) || !reader.inspect(controller, scene.controller)) return {};

    std::vector<std::pair<uintptr_t, uint32_t>> owners{{controller, scene.controller.entity.id}};
    for (size_t i = 0; i < scene.participants.size(); ++i) {
        const auto& instance = scene.participants[i].instance;
        const auto at = roles + 224 * i;
        uintptr_t entity = 0;
        if (!reader.observed.get(at + 8, entity) || bool(entity) != bool(instance)) return {};
        if (!instance) continue;
        const auto id = instance->entity.id;
        if (!reader.same(at, id)) return {};
        const auto old = std::find_if(owners.begin(), owners.end(), [&](const auto& entry) {
            return entry.first == entity || entry.second == id;
        });
        if (old != owners.end()) {
            if (old->first != entity || old->second != id) return {};
            continue;
        }
        owners.emplace_back(entity, id);
        if (!reader.inspect(entity, *instance)) return {};
    }
    if (!reader.observed.unchanged()) return {};
    auto& result = reader.tracks;
    result.erase(std::remove_if(result.begin(), result.end(), [&](const SyncTrack& track) {
        return reader.leaves[track.leaf].ambiguous;
    }), result.end());
    return std::move(result);
}
}
