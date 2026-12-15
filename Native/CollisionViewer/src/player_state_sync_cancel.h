#pragma once

#include "player_state_actors.h"
#include "player_state_sync.h"
#include <algorithm>
#include <bitset>
#include <optional>
#include <vector>

namespace player11 {
// Steam 1.1. Cancel through the controller on the owning game callback.
// The target has its own completion policy. If it still owns a lethal
// interaction, ending the controller also kills the target on an abort.
namespace sync_cancel {
constexpr uint32_t controllerTable = 0x2830860;
constexpr uint32_t dispatch = 0x1d90f50;
constexpr uint32_t abortDefinition = 0x621cd60;
constexpr uint32_t abortController = 0x116d750;
constexpr uint32_t setInteraction = 0xbc9ab0;
constexpr uint32_t aiEnd = 0xbf3550;
constexpr uint32_t aiInteraction = 0xc7b8;
constexpr int abortNumber = 550;
constexpr uint32_t showActor = 0xbca820;
constexpr uint32_t hideModel = 0x102f8b0;
constexpr uint32_t flagsOffset = 0x2a2;
constexpr uint8_t entityHidden = 1;
constexpr uint8_t modelHidden = 8;

inline bool layout(const GraphLookup& lookup) {
    constexpr auto controls = "idSyncEntity";
    constexpr auto props = "idList < idManagedClassPtr < idEntity > , TAG_IDLIST , false >";
    constexpr auto handle = "idManagedClassPtr < idEntity >";
    using namespace sync_detail;
    return lookup && hudField(lookup, controls, "abortPlayerOnly", "bool", 0x1cd5, 1) &&
        hudField(lookup, "idBloatedEntity", "flags", "idBloatedEntity::entityFlags_t", flagsOffset, 4) &&
        hudField(lookup, "idAI2", "aiConstants", "idAI2::idAIConstant", 0x4bb0, 0x858) &&
        hudField(lookup, "idAI2::idAIConstant", "syncMelee", "idSyncAttack", 0x200, 0x628) &&
        hudField(lookup, controls, "playerDied", "bool", 0x1b21, 1) &&
        hudField(lookup, controls, "isInteractableSync", "bool", 0x2c44, 1) &&
        hudField(lookup, controls, "removeAfterSyncEnd", "bool", 0x1b28, 1) &&
        hudField(lookup, controls, "clearParticipantsAtEnd", "bool", 0x1cab, 1) &&
        hudField(lookup, controls, "finishSyncAction", "idSyncEntity::finishAction_t", 0x1c90, 4) &&
        hudField(lookup, controls, "logicNode", "idLogicPlayerCineractive*", 0x2ba8, 8) &&
        hudField(lookup, controls, "eventSource", actorPtr, 0x2b88, 32) &&
        hudField(lookup, controls, "spawnedEnts", props, 0x2c50, 24) &&
        hudField(lookup, props, "list", "idManagedClassPtr < idEntity >*", 0, 8) &&
        hudField(lookup, props, "num", "int", 8, 4) && hudField(lookup, props, "size", "int", 12, 4) &&
        hudField(lookup, handle, "ptr", "idEntity*", 8, 8) &&
        hudField(lookup, handle, "spawnId", "idSpawnId", 0, 4) &&
        hudField(lookup, handle, "serializedSpawnId", "idSpawnId", 4, 4) &&
        hudField(lookup, actorPtr, "serializedSpawnId", "idSpawnId", 4, 4) &&
        hudField(lookup, syncPtr, "serializedSpawnId", "idSpawnId", 4, 4) &&
        hudField(lookup, "idSyncAttack", "savedInstigator", actorPtr, 0x220, 32) &&
        hudField(lookup, "idSyncAttack", "savedTarget", actorPtr, 0x240, 32) &&
        hudField(lookup, "idSyncAttack", "savedInteraction", "idDeclSyncInteraction*", 0x338, 8) &&
        hudField(lookup, "idSyncParticipant", "finishAction", "idSyncEntity::finishAction_t", 0x90, 4) &&
        hudField(lookup, "idAI2", "aiVolatile", "idAIVolatile*", 0x58a0, 8) &&
        hudField(lookup, "idDeclSyncInteraction", "syncIsKill", "bool", 0xac, 1) &&
        hudField(lookup, "idDeclSyncInteraction", "syncStageTransition", "idStr", 0x110, 48) &&
        hudField(lookup, "idStr", "len", "int", 16, 4);
}

// The opaque AI storage is identified independently by its writer and
// consumer. Verify those, the two start paths and the abort dispatch.
template<class Verify>
bool codeMatches(Verify verify) {
    struct Range {
        uint32_t rva, size;
        uint64_t hash;
    };
    constexpr Range ranges[] = {
        {dispatch, 0x1ef, 0x8b9fdcec08ec5957ull},
        {0x1d917bc, 0x20, 0xa3c212f025ea62b7ull},
        {0x11746e0, 0x19, 0xc97a9f6c6cb00d92ull},
        {0x1175dc0, 0x444, 0xb5ad22d5730677c4ull},
        {abortController, 0x49d, 0x44a8a63c6ddd00ceull},
        {0x117a850, 0x80, 0x2b49c2011a7eaf13ull},
        {0x117f6d0, 0x44e, 0xc4e0cbf4013cabc5ull},
        {0x117fbc5, 0x148, 0x4f15f831c6a816f7ull},
        {0xfbcca0, 0x94, 0xf46d5336abb638d9ull},
        {showActor, 5, 0x18f1bace667db3ecull},
        {0x1039940, 0x93, 0xb9bea81dbc0a382eull},
        {hideModel, 0x8b, 0x50503d13e1bb58f7ull},
        {aiEnd, 0x1e7, 0x65fc0b83fcb219aeull},
        {0xbc3b90, 0xe, 0xac144298cef0ebf0ull},
        {setInteraction, 0xf, 0xbdc482cfb6fd37bcull},
        {0x18d6363, 0x25, 0x3a510ba5c4acd0d2ull},
        {0x18d67ad, 0x8e, 0x9dc6d41ae7ef4d3full},
    };
    for (const auto& range : ranges)
        if (!verify(range.rva, range.size, range.hash)) return false;
    return true;
}

inline const SyncMember* target(const SyncScene& scene) {
    if (scene.controller.entity.type != controllerTable || scene.participants.size() < 2 ||
        scene.participants.size() > 32) return nullptr;
    const auto& player = scene.participants[0];
    const auto& actor = scene.participants[1];
    if (player.type != 0 || !player.instance || !scene.player.same(*player.instance) ||
        actor.type != 1 || !actor.instance || actor.instance->entity.type != aiEntityTable ||
        !actor.target || !actor.target->same(scene.player) || !player.target ||
        !player.target->same(*actor.instance)) return nullptr;
    for (const auto& role : scene.participants) {
        if (role.thirdPerson) return nullptr;
        if (&role == &player || &role == &actor) continue;
        if (role.type != 2 || (role.target && !role.target->same(*actor.instance)) ||
            (role.instance && role.instance->spawned != scene.controller.spawned)) return nullptr;
    }
    return &*actor.instance;
}

// A native abort does not seek any leaf. During the initial blend the
// controller can own a complete cast before the first full-weight pose.
inline bool builtForExit(const SyncScene& scene) {
    return scene.node >= 0 && !scene.animation.empty() && scene.events.valid() &&
        !scene.events.local && scene.updated == scene.tick && scene.events.built == scene.tick;
}

inline bool savedAlive(const WorldFrame& saved, const SyncMember& actor) {
    const auto* row = WorldRows(saved).find(actor.entity);
    const auto* detail = row ? livingActor(saved, row->index) : nullptr;
    return detail && detail->time == actor.spawned && saved.tick >= actor.spawned &&
        (row->pool == 0 || row->pool == 2);
}

// A target born after the snapshot needs no matching health or motion
// record. Only release the live interaction. Never substitute a different
// actor for a missing row or remove the new actor from the map.
inline bool canReleaseTo(const WorldFrame& saved, const SyncMember& actor, int64_t controllerBirth) {
    const auto& id = actor.entity;
    if (!id.id || id.type != aiEntityTable || (id.pool != 0 && id.pool != 2) ||
        saved.tick < 0 || saved.tick > controllerBirth || actor.spawned < 0 || actor.spawned > controllerBirth)
        return false;
    if (actor.spawned <= saved.tick) return savedAlive(saved, actor);
    return std::none_of(saved.entities.begin(), saved.entities.end(),
        [&](const WorldObject& row) { return row.id == id.id; });
}

// A scene can hide the model without hiding the entity. The living AI
// continues to think in that state. Temporary stand-ins can have a delayed
// removal event, so their lifetime must still be left to the controller.
enum class Visibility { Ready, Show, Hide, Retired, Changed };

struct Visual {
    Visibility state = Visibility::Changed;
    uintptr_t instance = 0;
};

template<class Memory>
Visual visual(const Memory& raw, uintptr_t base, uintptr_t table, const SyncMember& member, bool actor) {
    using namespace event_detail;
    const auto& id = member.entity;
    if (!id.id || (id.pool != 0 && id.pool != 2) || actor != (id.type == aiEntityTable)) return {};
    StateObservation<Memory> memory{raw, {}};
    uintptr_t slots = 0;
    uint32_t count = 0;
    if (!memory.get(table, slots) || !memory.get(table + 8, count) || !count || count > 32768 ||
        !readableRange(slots, count * sizeof(Slot))) return {};
    std::vector<Slot> rows(count);
    if (!raw.read(slots, rows.data(), count * sizeof(Slot))) return {};
    const auto match = [&](const Slot& row) { return row.id == id.id; };
    const auto it = std::find_if(rows.begin(), rows.end(), match);
    if (it == rows.end()) {
        if (!actor && memory.unchanged()) return {Visibility::Retired};
        return {};
    }
    const auto at = slots + (it - rows.begin()) * sizeof(Slot);
    const auto address = it->entity;
    auto same = [&](uintptr_t field, auto expected) {
        decltype(expected) value{};
        return memory.get(field, value) && value == expected;
    };
    uintptr_t type = 0;
    uint8_t flags = 0, removed = 0;
    if (std::any_of(it + 1, rows.end(), match) || it->generation != id.generation ||
        !readableRange(address, 0xac4) || !same(at, id.id) || !same(at + 4, id.generation) ||
        !same(at + 8, address) || !memory.get(address, type) || type != base + id.type ||
        !same(address + 0x298, member.spawned) || !same(address + 0xac0, id.pool) ||
        !memory.get(address + 0xa4, removed) || !memory.get(address + flagsOffset, flags) ||
        (id.type == controllerTable && !removed && !same(address + 0x27e8, uint8_t{})) ||
        !memory.unchanged()) return {};
    if (!actor && removed == 1) return {Visibility::Retired};
    if (removed || (actor && (flags & entityHidden))) return {};
    if (actor && (flags & modelHidden)) return {Visibility::Show, address};
    if (!actor && !(flags & (modelHidden | entityHidden))) return {Visibility::Hide, address};
    return {Visibility::Ready, address};
}

struct VisibilityReport {
    unsigned shown = 0, hidden = 0, retired = 0;
    bool confirmed = false;
};

// Only the validated victim and the controller-owned models enter this list.
// A call can change the map, so even the readback starts from the slot table.
template<class Memory, class Available, class Invoke>
VisibilityReport restoreVisibility(const Memory& memory, uintptr_t base, uintptr_t table,
    uint32_t targetId, const std::vector<SyncMember>& cast, Available available, Invoke invoke) {
    VisibilityReport report;
    if (cast.empty() || !targetId || cast.front().entity.id != targetId) return report;
    for (size_t i = 0; i < cast.size(); ++i) {
        const auto& member = cast[i];
        const bool actor = i == 0;
        const auto before = visual(memory, base, table, member, actor);
        if (before.state == Visibility::Changed || (actor && !available(before.instance))) return report;
        if (before.state == Visibility::Ready) continue;
        if (before.state == Visibility::Retired) {
            ++report.retired;
            continue;
        }
        if (!invoke(before)) return report;
        const auto after = visual(memory, base, table, member, actor);
        if (after.state != Visibility::Ready && after.state != Visibility::Retired) return report;
        if (actor) ++report.shown;
        else ++report.hidden;
    }
    report.confirmed = true;
    return report;
}

// Borrowed only for a synchronous call. The session keeps no addresses.
struct Binding {
    uintptr_t controller = 0, actor = 0, storage = 0, interaction = 0;
};

template<class Memory>
std::optional<Binding> resolve(const Memory& raw, uintptr_t base, uintptr_t player,
    uintptr_t ctl, const SyncScene& scene) {
    using event_detail::readableRange;
    const auto* victim = target(scene);
    if (!victim || !base || !readableRange(player, 0x7750) || !readableRange(ctl, 0x2ce0)) return {};
    StateObservation<Memory> observed{raw, {}};
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) value{};
        return observed.get(at, value) && value == expected;
    };
    auto reference = [&](uintptr_t at, uint32_t id, uintptr_t entity) {
        return id && same(at, id) && same(at + 4, id) && same(at + 8, entity);
    };
    const auto melee = player + 0x70e8;
    int finish = -1, controllerFinish = -1;
    uintptr_t roles = 0, role = 0, actor = 0, storage = 0, interaction = 0;
    if (!reference(melee + 0x378, scene.controller.entity.id, ctl) ||
        !same(ctl, base + controllerTable) || !same(ctl + 0x298, scene.controller.spawned) ||
        !same(ctl + 0xa4, uint8_t{}) || !same(ctl + 0x27e8, uint8_t{1}) ||
        !same(ctl + 0x1b08, player) || !same(ctl + 0x1b21, uint8_t{}) ||
        !same(ctl + 0x1cd5, uint8_t{}) || !same(ctl + 0x2c44, uint8_t{}) ||
        !same(ctl + 0x2ba8, uintptr_t{}) || !same(ctl + 0x2b90, uintptr_t{}) ||
        !same(ctl + 0x1b28, uint8_t{1}) || !same(ctl + 0x1cab, uint8_t{1}) ||
        !observed.get(ctl + 0x1c90, controllerFinish) ||
        (controllerFinish != 0 && controllerFinish != 3 && controllerFinish != 4) ||
        !same(ctl + 0x1d98, int(scene.participants.size())) ||
        !observed.get(ctl + 0x1d90, roles) || !readableRange(roles, 224 * scene.participants.size()) ||
        !reference(melee + 0x220, scene.player.entity.id, player) ||
        !observed.get(roles + 224 + 8, actor) || !readableRange(actor, 0x58a8) ||
        !reference(roles + 224, victim->entity.id, actor) ||
        !reference(melee + 0x240, victim->entity.id, actor) ||
        !observed.get(roles + 224 + 0xd8, role) || !readableRange(role, 184) ||
        // Default (0) resolves to detach (3) for a bound participant.
        // Removal, scheduled removal and entity hiding cannot preserve a target.
        !same(role + 0xa0, 1) || !observed.get(role + 0x90, finish) || (finish != 0 && finish != 3) ||
        !same(actor, base + aiEntityTable) || !same(actor + 0xa4, uint8_t{}) ||
        !same(actor + 0x298, victim->spawned) || !same(actor + 0xac0, victim->entity.pool) ||
        !observed.get(melee + 0x338, interaction) || !readableRange(interaction, 0x140) || !same(interaction + 0x120, 0) ||
        !same(interaction + 0xac, uint8_t{1}) || !observed.get(actor + 0x58a0, storage) ||
        !readableRange(storage, aiInteraction + 8) || !same(storage + aiInteraction, interaction)) return {};

    // Only the controller owns the lifetime of these temporary models.
    int count = 0, capacity = 0;
    uintptr_t list = 0;
    if (!observed.get(ctl + 0x2c58, count) || count < 0 || count > 32 ||
        !observed.get(ctl + 0x2c5c, capacity) || capacity < count || capacity > 256 ||
        !observed.get(ctl + 0x2c50, list) || (count && !readableRange(list, 32 * count))) return {};
    std::bitset<32> claimed;
    for (size_t i = 2; i < scene.participants.size(); ++i) {
        const auto& model = scene.participants[i].instance;
        if (!model) continue;
        uintptr_t instance = 0;
        if (!observed.get(roles + i * 224 + 8, instance) || !readableRange(instance, 0x2a0) ||
            !same(instance, base + model->entity.type) || !same(instance + 0xa4, uint8_t{}) ||
            !same(instance + 0x298, model->spawned)) return {};
        bool found = false;
        for (int j = 0; j < count; ++j) {
            if (!reference(list + j * 32, model->entity.id, instance)) continue;
            if (found || claimed[j]) return {};
            claimed.set(j);
            found = true;
        }
        if (!found) return {};
    }
    if (size_t(count) != claimed.count() || !observed.unchanged()) return {};
    return Binding{ctl, actor, storage, interaction};
}
}
}
