#pragma once

#include "player_state_sync_cancel.h"
#include <cstddef>
#include <utility>

namespace player11::sync_start {
constexpr uint32_t execute = 0x18d1a30;
constexpr uint32_t bindLocal = 0x18d6020;
constexpr uint32_t melee = 0x70e8;
constexpr uint32_t aiMelee = 0x4bb0 + 0x200;

// A fresh graph delivers its frame-zero bindings itself. Later calls must
// have complete recorded histories and an independently recognized type.
template<class Recognized>
bool canStart(const SyncFrame& saved, Recognized recognized, int* blockedMarker = nullptr) {
    if (blockedMarker) *blockedMarker = -1;
    if (!saved.valid() || !saved.entry || !(saved.bindings & 2) ||
        !sync_cancel::target(saved.scene) || !(saved.health[3] > 0) || saved.health[2] != saved.health[3])
        return false;
    for (size_t i = 0; i < saved.window.markers.size(); ++i) {
        const auto& marker = saved.window.markers[i];
        if (!saved.window.passed(i) || marker.frame == 0) continue;
        if (!saved.track(marker.leaf) || !recognized(marker.number)) {
            if (blockedMarker) *blockedMarker = static_cast<int>(i);
            return false;
        }
    }
    return true;
}

inline bool forwardOnly(const SyncFrame& desired, const SyncFrame& live) {
    if (!desired.window.sameTimeline(live.window)) return false;
    for (size_t i = 0; i < desired.window.markers.size(); ++i)
        if (!desired.window.passed(i) && live.window.passed(i)) return false;
    return true;
}

// Do not turn a failed seek (e.g. a forbidden marker) into a restart.
// The engine must have created a different interaction since the save.
inline bool differentInteraction(const SyncFrame& saved, const SyncScene& active) {
    const auto& scene = saved.scene;
    const auto* wanted = sync_cancel::target(scene);
    const auto* outgoing = sync_cancel::target(active);
    auto livingRole = [](const SyncMember* role, const SyncMember& controller) {
        return role && role->entity.id && (role->entity.pool == 0 || role->entity.pool == 2) &&
            role->spawned >= 0 && role->spawned <= controller.spawned;
    };
    if (!saved.entry || !saved.valid() || !scene.player.same(active.player) ||
        !active.controller.entity.id || scene.controller.entity.id == active.controller.entity.id ||
        active.controller.spawned <= scene.tick || active.controller.spawned > active.tick ||
        !livingRole(wanted, scene.controller) || !livingRole(outgoing, active.controller)) return false;
    if (wanted->entity.id != outgoing->entity.id) return true;
    return wanted->same(*outgoing) && !active.animation.empty() && scene.animation != active.animation;
}

// Steam 1.1. The executor consumes this value prefix synchronously. Its
// caller supplies no live links other than the freshly resolved declaration.
// Never pass a serialized engine object or keep the address of the request.
struct alignas(16) Request {
    unsigned char reserved[0x40]{};
    uintptr_t declaration = 0;
    uint32_t unused = 0;
    float priority = 0;
    float modifier = 0;
    std::array<float, 12> transform{};
    unsigned char tail[0xdc]{};
};
static_assert(sizeof(Request) == 0x160 && offsetof(Request, declaration) == 0x40 &&
    offsetof(Request, priority) == 0x4c && offsetof(Request, transform) == 0x54);

inline bool layout(const GraphLookup& lookup) {
    using namespace sync_detail;
    constexpr auto attack = "idSyncAttack";
    constexpr auto offer = "idSyncAttackInteraction";
    constexpr auto valid = "validSyncState_t";
    constexpr auto info = "syncAnimationInfo_t";
    constexpr auto decl = "idDeclSyncInteraction";
    constexpr auto data = "idDeclSyncInteraction::animationData_t";
    return sync_cancel::layout(lookup) && sync_detail::layout(lookup) &&
        lookup(offer).size == sizeof(Request) &&
        hudField(lookup, offer, "syncInteractionDecl", "idDeclSyncInteraction*", 0x40, 8) &&
        hudField(lookup, offer, "syncPriority", "float", 0x4c, 4) &&
        hudField(lookup, offer, "syncPos", "idVec3", 0x54, 12) &&
        hudField(lookup, offer, "syncAxis", "idMat3", 0x60, 36) &&
        hudField(lookup, attack, "working", "bool", 0, 1) &&
        hudField(lookup, attack, "interactionToExecute", "idSyncAttackInteraction*", 0x170, 8) &&
        hudField(lookup, attack, "disableSyncAttack", "bool", 0x1a0, 1) &&
        hudField(lookup, attack, "alwaysDoSync", "idDeclSyncInteraction*", 0x1a8, 8) &&
        hudField(lookup, attack, "lastRequestId", "int", 0x4b8, 4) &&
        hudField(lookup, attack, "savedValidState", valid, 0x260, 216) &&
        hudField(lookup, valid, "requestId", "int", 0, 4) &&
        hudField(lookup, valid, "syncPos", "idVec3", 4, 12) &&
        hudField(lookup, valid, "syncAxis", "idMat3", 16, 36) &&
        hudField(lookup, valid, "interaction", "idDeclSyncInteraction*", 0x68, 8) &&
        hudField(lookup, valid, "animInfo", info, 0x78, 48) &&
        hudField(lookup, valid, "priority", "float", 0xa8, 4) &&
        hudField(lookup, valid, "slowMoRequested", "bool", 0xac, 1) &&
        hudField(lookup, valid, "syncEntity", syncPtr, 0xb8, 32) &&
        hudField(lookup, info, "subwebName", "idAtomicString", 0, 8) &&
        hudField(lookup, info, "stateName", "idAtomicString", 8, 8) &&
        hudField(lookup, info, "animWeb", "idDeclAnimWeb*", 0x20, 8) &&
        hudField(lookup, info, "animNode", "idDeclAnimWebNode*", 0x28, 8) &&
        hudField(lookup, "idDeclAnimWebNode", "nodeIndex",
            "idIndex < short , idAnimWeb::invalidNodeIndex_t , - 1 >", 0x30, 2) &&
        hudField(lookup, "idSyncEntity", "animWeb", "idDeclAnimWeb*", 0x1bf8, 8) &&
        hudField(lookup, decl, "isServerInitiated", "bool", 0x14c, 1) &&
        hudField(lookup, decl, "animations", data, 0x1b8, 32) &&
        hudField(lookup, data, "anims", "idList < syncAnimationInfo_t , TAG_IDLIST , false >", 0, 24) &&
        hudField(lookup, attack, "syncInteractionData",
            "idList < const idDeclSyncInteraction * , TAG_IDLIST , false >", 0x608, 24);
}

template<class Verify>
bool codeMatches(Verify verify) {
    // Executor (including every read of Request), controller factory,
    // variant selection, event delivery and controller initialization.
    return verify(execute, 0x3a6, 0xce762f7f9e0faac0ull) &&
        verify(0x18d5dc0, 0x25d, 0x2fa0ea10d91e9aafull) &&
        verify(0x18d8570, 0x18e, 0xbeddf9dbdbd97d4cull) &&
        verify(0x18d9210, 0x71, 0x31b61f6834729fd5ull) &&
        verify(0xb0d410, 0x413, 0x51b3500c05924422ull) &&
        verify(0xb0da09, 0x218, 0xbd753882d3f0c635ull) &&
        verify(0x18d0250, 0x1c4, 0x1b41d00f15cfc9f3ull) &&
        verify(0x116dfe0, 0x2cd, 0x5f93fcfd8003a922ull) &&
        verify(0xb10cc2, 0x87, 0x389130f587b0ab85ull) &&
        verify(bindLocal, 0x478, 0x2517f61b52d39de8ull) &&
        verify(0x18d6498, 0x450, 0xd846f4f38d411115ull) &&
        verify(0x18d68e8, 0x160, 0x19ea2140b24b9765ull);
}

template<class Memory>
bool idle(const Memory& memory, uintptr_t attack) {
    uint8_t flag = 0;
    uintptr_t address = 0;
    for (auto off : {0, 0x1a0})
        if (!memory.get(attack + off, flag) || flag) return false;
    for (auto off : {0x170, 0x1a8, 0x228, 0x248, 0x2c8, 0x320, 0x338, 0x380})
        if (!memory.get(attack + off, address) || address) return false;
    return true;
}

template<class Memory, class Text>
std::string atom(const Memory& memory, uintptr_t at, Text text) {
    uintptr_t address = 0;
    if (!memory.get(at, address) || !address) return {};
    return text(address);
}

// Variant choice is repeated inside the executor. A match in a multi-choice
// declaration cannot guarantee the saved variant, even after a valid preview.
template<class Memory, class Text>
bool singleVariant(const Memory& memory, uintptr_t decl, const SyncEntry& entry, Text text) {
    int count = 0, capacity = 0, stage = 0;
    uint8_t lethal = 0, remote = 0;
    uintptr_t row = 0;
    return event_detail::readableRange(decl, 0x1d8) &&
        memory.get(decl + 0xac, lethal) && lethal == 1 &&
        memory.get(decl + 0x14c, remote) && !remote &&
        memory.get(decl + 0x120, stage) && stage == 0 &&
        memory.get(decl + 0x1c0, count) && count == 1 &&
        memory.get(decl + 0x1c4, capacity) && capacity >= 1 && capacity <= 128 &&
        memory.get(decl + 0x1b8, row) && event_detail::readableRange(row, 48) &&
        atom(memory, row, text) == entry.subweb && atom(memory, row + 8, text) == entry.state;
}

template<class Memory, class Text>
std::optional<SyncEntry> capture(const Memory& raw, uintptr_t player, const sync_cancel::Binding& b,
    const SyncScene& scene, Text text) {
    StateObservation<Memory> memory{raw, {}};
    const auto attack = player + melee;
    SyncEntry entry;
    uint8_t slow = 0;
    uintptr_t web = 0, node = 0, decl = 0, current = 0;
    int16_t index = -1;
    int request = 0, last = 0;
    if (!memory.get(attack + 0x260, request) || !memory.get(attack + 0x4b8, last) ||
        request != last || !memory.get(attack + 0x2c8, decl) || decl != b.interaction ||
        !memory.get(attack + 0x320, current) || current != b.controller ||
        !memory.get(attack + 0x2f8, web) || !web ||
        !memory.get(b.controller + 0x1bf8, current) || current != web ||
        !memory.get(attack + 0x300, node) || !event_detail::readableRange(node, 0x38) ||
        !memory.get(node + 0x30, index) || index != scene.node ||
        !memory.get(attack + 0x30c, slow) || slow || !memory.get(attack + 0x308, entry.priority)) return {};
    for (size_t i = 0; i < entry.transform.size(); ++i)
        if (!memory.get(attack + 0x264 + i * 4, entry.transform[i])) return {};
    entry.interaction = atom(memory, decl + 8, text);
    entry.subweb = atom(memory, attack + 0x2d8, text);
    entry.state = atom(memory, attack + 0x2e0, text);
    if (!entry.valid() || !singleVariant(memory, decl, entry, text) || !memory.unchanged()) return {};
    return entry;
}

template<class Memory>
bool actorAvailable(const Memory& memory, uintptr_t actor) {
    uintptr_t storage = 0, interaction = 0, owner = 0;
    return memory.get(actor + 0x58a0, storage) &&
        event_detail::readableRange(storage, sync_cancel::aiInteraction + 8) &&
        memory.get(storage + sync_cancel::aiInteraction, interaction) && !interaction &&
        memory.get(actor + aiMelee + 0x380, owner) && !owner;
}

// A read-only check can run while the old scene owns the player. It
// cannot construct a request. Submission resolves the declaration again
// under the idle player and actor guards on the new game tick.
template<class Memory, class Text>
uintptr_t declaration(const Memory& memory, uintptr_t actor, const SyncEntry& entry, Text text) {
    if (!entry.valid() || !event_detail::readableRange(actor, 0x58a8)) return 0;
    const auto list = actor + aiMelee + 0x608;
    int count = 0, capacity = 0;
    uintptr_t rows = 0, match = 0;
    if (!memory.get(list + 8, count) || count < 1 || count > 512 ||
        !memory.get(list + 12, capacity) || capacity < count || capacity > 2048 ||
        !memory.get(list, rows) || !event_detail::readableRange(rows, 8 * count)) return 0;
    for (int i = 0; i < count; ++i) {
        uintptr_t decl = 0;
        if (!memory.get(rows + 8 * i, decl) || !event_detail::readableRange(decl, 0x1d8)) return 0;
        const auto name = atom(memory, decl + 8, text);
        if (!SyncEntry::name(name)) return 0;
        if (name != entry.interaction) continue;
        if (match || !singleVariant(memory, decl, entry, text)) return 0;
        match = decl;
    }
    return match;
}

template<class Memory, class Text>
std::optional<Request> prepare(const Memory& raw, uintptr_t player, uintptr_t actor,
    const SyncEntry& entry, Text text) {
    if (!entry.valid() || !event_detail::readableRange(actor, 0x58a8) ||
        !event_detail::readableRange(player, 0x7750)) return {};
    StateObservation<Memory> memory{raw, {}};
    if (!idle(memory, player + melee) || !actorAvailable(memory, actor)) return {};
    Request request;
    request.declaration = declaration(memory, actor, entry, text);
    if (!request.declaration || !memory.unchanged()) return {};
    request.priority = entry.priority;
    request.transform = entry.transform;
    return request;
}

// Inspect the synchronous result before leaving the game callback. Only
// a newly allocated, empty owner of this exact request may be completed.
// A running graph must never receive a second participants initialization.
enum class Admission { Changed, Empty, Running };

template<class Memory>
Admission admission(const Memory& raw, uintptr_t base, uintptr_t player, uintptr_t actor,
    uintptr_t decl, const SyncScene& saved, int id, int64_t tick, uint32_t& token) {
    StateObservation<Memory> memory{raw, {}};
    const auto attack = player + melee;
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) actual{};
        return memory.get(at, actual) && actual == expected;
    };
    uintptr_t controller = 0, node = 0;
    uint8_t working = 0;
    int roles = 0;
    const auto* victim = sync_cancel::target(saved);
    if (!victim || !actor || !decl || id <= 0 || !same(attack + 0x260, id) ||
        !same(attack + 0x4b8, id) || !same(attack + 0x2c8, decl) || !same(attack + 0x338, decl) ||
        !memory.get(attack + 0x318, token) || !token || token == saved.controller.entity.id ||
        !same(attack + 0x31c, token) || !memory.get(attack + 0x320, controller) ||
        !event_detail::readableRange(controller, 0x2ce0) || !same(controller, base + sync_cancel::controllerTable) ||
        !same(controller + 0x298, tick) || !same(controller + 0xa4, uint8_t{}) ||
        !same(attack + 0x378, token) || !same(attack + 0x380, controller) ||
        !memory.get(attack + 0x300, node) || !event_detail::readableRange(node, 0x38) ||
        !same(node + 0x30, saved.node) || !memory.get(controller + 0x27e8, working) ||
        !memory.get(controller + 0x1d98, roles)) return Admission::Changed;
    if (working == 1 && roles == static_cast<int>(saved.participants.size()) &&
        same(attack + 0x220, saved.player.entity.id) && same(attack + 0x228, player) &&
        same(attack + 0x240, victim->entity.id) && same(attack + 0x248, actor) &&
        same(player + 0x7718, controller) && memory.unchanged()) return Admission::Running;
    // A prepared request already has its saved basis. Recalculation of a
    // new melee offer does not govern binding the saved scene.
    if (!working && !roles && same(decl + 0x14c, uint8_t{}) &&
        same(attack + 0x228, uintptr_t{}) && same(attack + 0x248, uintptr_t{}) &&
        same(player + 0x70c8, uintptr_t{}) && same(player + 0x7718, uintptr_t{}) &&
        same(actor + aiMelee + 0x380, controller) && memory.unchanged()) return Admission::Empty;
    return Admission::Changed;
}
}
