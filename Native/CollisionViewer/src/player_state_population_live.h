#pragma once

#include "player_state_population.h"
#include "player_state_actors_live.h"
#include "player_state_sync_start.h"

namespace player11::population {
// Retail 1.1 single player. These are the AI lifecycle methods, distinct
// from hiding a render model during a joint animation.
constexpr uint32_t suspendActor = 0xbc4350;
constexpr uint32_t resumeActor = 0xbca720;

inline bool verified(const WallMemory& memory, uintptr_t base, const GraphLookup& lookup) {
    return actorMotionLayoutMatches(lookup) && actorMotionCodeMatches(memory, base) &&
        sync_cancel::layout(lookup) &&
        hudField(lookup, "idBloatedEntity", "isSpawnProxy", "bool", 0x988, 1) &&
        hudField(lookup, "idBloatedEntity", "isControlledBySceneDirector", "bool", 0x989, 1) &&
        hudField(lookup, "idActor", "spawnPending", "bool", 0x1c08, 1) &&
        playerCodeMatches(memory, base + suspendActor, 0x200, 0x234ccd994b5e4635ull) &&
        playerCodeMatches(memory, base + resumeActor, 0x100, 0x3bfa2b5ef0c36ec5ull) &&
        playerCodeMatches(memory, base + 0xbca830, 0x3a9, 0x349b77e348afd4ceull);
}

struct Binding {
    uintptr_t actor = 0;
    bool enabled = false, physical = false, physicsKnown = false;
};

// A failed active-body read is ambiguous. A detached record still has the
// same body ID, but Havok explicitly gives it the invalid motion index.
template<class Memory>
bool detached(const Memory& raw, uintptr_t body) {
    StateObservation<Memory> memory{raw, {}};
    uintptr_t havok = 0, world = 0, rows = 0;
    int32_t count = 0, motionIndex = 0;
    uint32_t id = 0, stored = 0;
    if (!memory.get(body + 0x80, havok) || !havok || !memory.get(body + 0x88, id) ||
        !memory.get(havok + 0x21020, world) || !world || !memory.get(world + 0x28, rows) || !rows ||
        !memory.get(world + 0x30, count) || count < 1 || count > 0x1000000) return false;
    const auto index = id & 0xffffffu;
    if (index == 0xffffffu || index >= uint32_t(count)) return false;
    const auto record = rows + uintptr_t(index) * 0xb0;
    return memory.get(record + 0x70, stored) && stored == id &&
        memory.get(record + 0x78, motionIndex) && motionIndex == -1 && memory.unchanged();
}

// Read the same managed incarnation afresh even during readback. The engine
// can compact the map and enqueue Havok work while hiding/showing an AI.
inline Binding bind(const WallMemory& memory, uintptr_t base, const LevelIdentity& level, const Change& item) {
    using event_detail::Slot;
    const auto& id = item.entity;
    const auto table = level.map + kProfile11.mapEntitiesOffset;
    uintptr_t slots = 0;
    uint32_t count = 0;
    if (!id.id || id.type != aiEntityTable || (id.pool != 0 && id.pool != 2) ||
        !memory.get(table, slots) || !memory.get(table + 8, count) || !count || count > 32768 ||
        !event_detail::readableRange(slots, count * sizeof(Slot))) return {};
    std::vector<Slot> rows(count);
    if (!memory.read(slots, rows.data(), count * sizeof(Slot))) return {};
    auto matches = [&](const Slot& row) { return row.id == id.id; };
    const auto it = std::find_if(rows.begin(), rows.end(), matches);
    if (it == rows.end() || it->generation != id.generation || std::any_of(it + 1, rows.end(), matches)) return {};
    const auto actor = it->entity;
    const auto at = slots + (it - rows.begin()) * sizeof(Slot);
    StateObservation<WallMemory> sample{memory, {}};
    auto same = [&](uintptr_t address, auto expected) {
        decltype(expected) value{};
        return sample.get(address, value) && value == expected;
    };
    uintptr_t storage = 0, body = 0;
    uint8_t flags = 0;
    int think = 0;
    float hp = 0;
    int firstType = -1;
    if (!event_detail::readableRange(actor, 0x64b8) || !same(base + 0x6128718, level.map) ||
        !same(table, slots) || !same(table + 8, count) || !same(at, id.id) ||
        !same(at + 4, id.generation) || !same(at + 8, actor) || !same(actor, base + aiEntityTable) ||
        !same(base + aiEntityTable + 0x6e8, base + suspendActor) ||
        !same(base + aiEntityTable + 0x6f0, base + resumeActor) ||
        !same(actor + 0x298, item.spawned) || !same(actor + 0xac0, id.pool) ||
        !same(actor + 0xa4, uint8_t{}) || !same(actor + 0x988, uint8_t{}) ||
        !same(actor + 0x989, uint8_t{}) || !same(actor + 0x1c08, uint8_t{}) ||
        !same(actor + 0x528, uint64_t{0x01fffffe01fffffe}) || !same(actor + 0x530, uintptr_t{}) ||
        !((same(actor + 0x548, uint64_t{0x01fffffe01fffffe}) && same(actor + 0x550, uintptr_t{})) ||
            (same(actor + 0x548, id.id) && same(actor + 0x54c, id.id) && same(actor + 0x550, actor))) ||
        !sample.get(actor + 0x58a0, storage) || !event_detail::readableRange(storage, 0x12cf2) ||
        !same(storage + 0x12748, 2) || !same(storage + 0x12cf1, uint8_t{}) ||
        !same(storage + 0x12cec, 0) || !sync_start::actorAvailable(sample, actor) ||
        !sample.get(actor + 0x1d0, body) || body != storage + 0x18 ||
        !same(body, base + aiPhysicsTable) || !same(body + 0x70, level.map) ||
        !same(body + 0x150, uint8_t{}) || !same(body + 0x155, uint8_t{}) ||
        !sample.get(actor + 0x628, think) || !sample.get(actor + sync_cancel::flagsOffset, flags) ||
        !sample.get(actor + 0x63a0 + 16, firstType) ||
        !sample.get(actor + 0x63a0 + (firstType == 0 ? 16 : 104) + 12, hp)) return {};
    const bool activeThink = (think & 2) && !(flags & 13);
    if (!activeThink && (think || (flags & 13) != 9)) return {};
    ActorChange change{id, item.spawned, hp, hp};
    change.identity.index = uint32_t(it - rows.begin());
    const ActorHealthBindings actors{memory, level, base};
    uintptr_t owner = 0;
    if (!actors.address(change, hp, &owner) || owner != actor || !sample.unchanged()) return {};
    ActorBody active;
    const bool physical = readActorBody(memory, base, level.map, actor, active);
    return {actor, activeThink, physical, physical || detached(memory, body)};
}

inline bool dispatch(uintptr_t base, uintptr_t actor, bool enable) {
    using Method = void (*)(uintptr_t);
    __try {
        reinterpret_cast<Method>(base + (enable ? resumeActor : suspendActor))(actor);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct Access {
    const WallMemory& memory;
    uintptr_t base;
    const LevelIdentity& level;

    bool ready(const Binding& binding) const {
        if (!binding.actor) return false;
        ActorBody body;
        body.entity = binding.actor;
        PhysicsQueue queue;
        const int slot = actorQueueIndex(memory, base);
        return slot >= 0 && memory.get(binding.actor + 0x1d0, body.physics) &&
            actorCanTeleport(memory, body) &&
            readPhysicsQueue(memory, base, body.physics, level.map, slot, queue) &&
            slot == actorQueueIndex(memory, base);
    }

    Binding read(const Change& item) const { return bind(memory, base, level, item); }

    bool set(const Change& item, bool enable) const {
        const auto before = read(item);
        if (!before.actor) return false;
        if (before.enabled == enable) return true;
        if (!ready(before) || !dispatch(base, before.actor, enable)) return false;
        const auto after = read(item);
        return after.actor && after.enabled == enable;
    }
};
}
