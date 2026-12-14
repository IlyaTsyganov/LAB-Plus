#pragma once

#include "player_state_clips.h"
#include "player_state_event_capture.h"
#include "player_state_observation.h"
#include <algorithm>
#include <cstdint>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace player11 {
// The map slot and the managed reference are separate identity checks.
// No address or event dispatch crosses this boundary.
struct SyncMember {
    WorldObject entity;
    int64_t spawned = 0;

    bool same(const SyncMember& other) const {
        // The entity table is compacted during a scene. Each sample
        // resolves the managed reference again before comparing identities.
        return entity.id == other.entity.id && entity.generation == other.entity.generation &&
            entity.type == other.entity.type && entity.pool == other.entity.pool && spawned == other.spawned;
    }
};

struct SyncRole {
    int type = -1, index = -1;
    bool thirdPerson = false;
    std::optional<SyncMember> instance, target;
};

struct SyncScene {
    SyncMember controller, player;
    std::vector<SyncRole> participants;
    int64_t tick = 0, start = 0, updated = 0;
    int16_t node = -1;
    int camera = -1;
    AnimEventSample events;
    std::string animation;
    std::optional<HandClips> clips;

    bool sameCast(const SyncScene& other) const {
        if (!controller.same(other.controller) || !player.same(other.player) ||
            participants.size() != other.participants.size()) return false;
        auto same = [](const auto& a, const auto& b) {
            return a && b ? a->same(*b) : !a && !b;
        };
        for (size_t i = 0; i < participants.size(); ++i) {
            const auto& a = participants[i];
            const auto& b = other.participants[i];
            if (a.type != b.type || a.index != b.index || a.thirdPerson != b.thirdPerson ||
                !same(a.instance, b.instance) || !same(a.target, b.target)) return false;
        }
        return true;
    }
};

struct PlayerSyncSample {
    enum class State { Missing, Idle, Active };
    State state = State::Missing;
    const char* detail = "missing";
    std::optional<SyncScene> scene;

    // Unknown ownership cannot establish that an active scene was released.
    bool blocksPlacement() const { return state != State::Idle; }

    std::string describe() const {
        std::ostringstream line;
        line << "sync=" << detail;
        if (!scene) return line.str();
        auto member = [&](const SyncMember& m) {
            line << m.entity.index << ':' << m.entity.id << ':' << m.entity.generation << ':' << m.spawned;
        };
        const auto& s = *scene;
        line << " tick=" << s.tick << " controller=";
        member(s.controller);
        line << " player=";
        member(s.player);
        line << " node=" << s.node << " start=" << s.start << " updated=" << s.updated
             << " camera=" << s.camera << " cursor=" << s.events.cursor << " built=" << s.events.built
             << " local=" << int(s.events.local) << " participants=" << s.participants.size();
        for (const auto& part : s.participants) {
            line << " [" << (part.thirdPerson ? "third" : "first") << ':' << part.index << ':' << part.type << ' ';
            if (part.instance) member(*part.instance);
            else line << '-';
            line << '>';
            if (part.target) member(*part.target);
            else line << '-';
            line << ']';
        }
        line << " anim=" << (s.animation.empty() ? "?" : s.animation);
        if (!s.clips) return line.str() + " clips=missing";
        line << " clips=" << s.clips->leaves.size();
        for (const auto& clip : s.clips->leaves) {
            line << " [path=" << clip.path << " age=" << s.tick - clip.start
                 << " weight=" << clip.weight << " eventFrame=" << clip.lastEventFrame << ']';
        }
        return line.str();
    }
};

// An accepted load waits for the current controller only. Re-read all links
// from the player, never retain a scene pointer or dispatch completion events.
enum class ReleasePoll { Busy, Released, Changed };

template<class Memory>
ReleasePoll pollSyncRelease(const Memory& raw, uintptr_t player, uint32_t token, int64_t spawned,
                            int64_t& animationTick) {
    StateObservation<Memory> memory{raw, {}};
    uintptr_t controller = 0;
    for (auto off : {0x70c0, 0x7460, 0x7710}) {
        uint32_t id = 0;
        uintptr_t ref = 0;
        if (!memory.get(player + off, id) || !memory.get(player + off + 8, ref))
            return ReleasePoll::Changed;
        if (!ref) continue;
        if (id != token || (controller && ref != controller)) return ReleasePoll::Changed;
        controller = ref;
    }
    // A controller keeps simulating participants and charging costs
    // after the player has been detached. The recent reference can
    // remain populated indefinitely after the controller stops.
    const bool attached = controller != 0;
    if (!attached) {
        uint32_t id = 0;
        if (!memory.get(player + 0x7730, id) || !memory.get(player + 0x7738, controller) ||
            (controller && id != token)) return ReleasePoll::Changed;
        if (!controller) return memory.unchanged() ? ReleasePoll::Released : ReleasePoll::Changed;
    }
    int64_t birth = 0, updated = 0;
    uint8_t working = 0;
    if (!event_detail::readableRange(controller, 0x2ce0) ||
        !memory.get(controller + 0x298, birth) || birth != spawned ||
        !memory.get(controller + 0x27e8, working) || working > 1 ||
        (working && !memory.get(controller + 0x1da8 + 0x7a0, updated)) || !memory.unchanged())
        return ReleasePoll::Changed;
    if (working) animationTick = updated;
    return attached || working ? ReleasePoll::Busy : ReleasePoll::Released;
}

namespace sync_detail {
constexpr auto syncPtr = "idManagedClassPtr < idSyncEntity >";
constexpr auto playerPtr = "idManagedClassPtr < idPlayer >";
constexpr auto actorPtr = "idManagedClassPtr < idAnimatedEntity >";
constexpr auto activeList = "idList < idActiveSyncParticipant , TAG_GAME , false >";
constexpr auto roleList = "idList < idSyncParticipant , TAG_GAME , false >";
struct Field {
    const char* type;
    const char* key;
    const char* value;
    uint32_t offset, size;
};
inline constexpr Field fields[]{
    {"idPlayer", "syncMaster", syncPtr, 0x70c0, 32},
    {"idPlayer", "syncMelee", "idSyncAttack", 0x70e8, 1576},
    {"idPlayer", "savedSyncEntity", syncPtr, 0x7710, 32},
    {"idPlayer", "mostRecentSyncEntity", syncPtr, 0x7730, 32},
    {"idSyncAttack", "currentSyncEntity", syncPtr, 0x378, 32},
    {syncPtr, "ptr", "idSyncEntity*", 8, 8},
    {syncPtr, "spawnId", "idSpawnId", 0, 4},
    {playerPtr, "ptr", "idPlayer*", 8, 8},
    {playerPtr, "spawnId", "idSpawnId", 0, 4},
    {actorPtr, "ptr", "idAnimatedEntity*", 8, 8},
    {actorPtr, "spawnId", "idSpawnId", 0, 4},
    {"idEntity", "markedForDelete", "bool", 0xa4, 1},
    {"idBloatedEntity", "spawnTime", timeType, 0x298, 8},
    {"idBloatedEntity", "poolState", "entityPoolState_t", 0xac0, 4},
    {"idAnimatedEntity", "animStack", "idAnimStack", 0xc20, 3136},
    {"idSyncEntity", "syncPlayer", playerPtr, 0x1b00, 32},
    {"idSyncEntity", "participants", roleList, 0x1c18, 24},
    {"idSyncEntity", "thirdPersonParticipants", roleList, 0x1c30, 24},
    {"idSyncEntity", "activeParticipants", activeList, 0x1d90, 24},
    {"idSyncEntity", "animatorSyncEntity", "idAnimator_SyncEntity", 0x1da8, 2352},
    {"idSyncEntity", "isCurrentlyWorking", "bool", 0x27e8, 1},
    {"idSyncEntity", "currentSyncEntityAnim", "idMD6Anim*", 0x27f0, 8},
    {"idSyncEntity", "currentCameraIndex", "int", 0x2818, 4},
    {"idAnimator_SyncEntity", "syncEntity", "idSyncEntity*", 0x870, 8},
    {activeList, "list", "idActiveSyncParticipant*", 0, 8},
    {activeList, "num", "int", 8, 4},
    {activeList, "size", "int", 12, 4},
    {roleList, "list", "idSyncParticipant*", 0, 8},
    {roleList, "num", "int", 8, 4},
    {roleList, "size", "int", 12, 4},
    {"idActiveSyncParticipant", "instance", actorPtr, 0, 32},
    {"idActiveSyncParticipant", "target", actorPtr, 0x20, 32},
    {"idActiveSyncParticipant", "data", "idSyncParticipant*", 0xd8, 8},
    {"idSyncParticipant", "type", "idSyncEntity::participantType_t", 0xa0, 4},
};

inline bool layout(const GraphLookup& lookup) {
    if (!lookup || lookup("idAnimator_SyncEntity").parent != "idAnimator_AnimWeb" ||
        lookup("idSyncEntity").parent != "idAnimatedEntity" ||
        lookup("idActiveSyncParticipant").size != 224 || lookup("idSyncParticipant").size != 184) return false;
    for (const auto& f : fields) if (!hudField(lookup, f.type, f.key, f.value, f.offset, f.size)) return false;
    return true;
}

struct Ref {
    uintptr_t address = 0;
    uint32_t token = 0;
};

struct List {
    uintptr_t rows = 0;
    int count = 0;

    bool containsRole(uintptr_t p) const {
        return rows && p >= rows && (p - rows) % 184 == 0 && (p - rows) / 184 < size_t(count);
    }
};

// Called with a verified 1.1 player. The caller brackets this read with the
// existing level and game-clock checks. Do not retain or restore a partial cast.
template<class Memory, class Profile, class Resolve>
PlayerSyncSample capture(const Memory& memory, uintptr_t base, const PlayerLifetime& life,
    int64_t tick, const Profile& profile, Resolve resolve) {
    using State = PlayerSyncSample::State;
    using event_detail::readableRange;
    StateObservation<Memory> observed{memory, {}};
    auto missing = [](const char* reason) { return PlayerSyncSample{State::Missing, reason, {}}; };
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) actual{};
        return observed.get(at, actual) && actual == expected;
    };
    auto reference = [&](uintptr_t at, Ref& r) {
        return observed.get(at, r.token) && observed.get(at + 8, r.address) &&
            (!r.address || readableRange(r.address, 0x1b00));
    };
    const auto player = life.player;
    const auto map = life.level.map;
    Ref master, melee, saved, recent;
    if (!life.level || !base || tick < 0 || !readableRange(map, profile.mapEntitiesOffset + 16) ||
        !readableRange(player, 0x7798) || !same(map + profile.mapPlayerOffset, player) ||
        !reference(player + 0x70c0, master) || !reference(player + 0x7460, melee) ||
        !reference(player + 0x7710, saved) || !reference(player + 0x7730, recent))
        return missing("missing.references");
    auto idle = [&] {
        return observed.unchanged() ? PlayerSyncSample{State::Idle, "idle", {}} : missing("changed");
    };
    const bool detached = !master.address && !melee.address && !saved.address;
    if (detached && !recent.address) return idle();
    const auto root = detached ? recent : (master.address ? master : (saved.address ? saved : melee));
    const auto sync = root.address;
    if (!readableRange(sync, 0x2ce0)) return missing("missing.controller");
    uint8_t working = 0;
    if (!observed.get(sync + 0x27e8, working) || working > 1) return missing("missing.activity");
    // A cached melee reference can outlive player control.
    if (!working && !master.address && !saved.address) return idle();
    if (!working) return missing("transition");
    for (const auto& other : {master, saved, melee}) {
        if (other.address && (other.address != sync || other.token != root.token))
            return missing("ambiguous.controller");
    }
    const auto web = sync + 0x1da8;
    Ref owner;
    if (!reference(sync + 0x1b00, owner) || owner.address != player || !same(web + 0x870, sync))
        return missing("different.owner");

    // Resolve only the controllers and participants against the map. A role
    // can refer to a replacement model as well as the original target.
    const auto table = map + profile.mapEntitiesOffset;
    uintptr_t slots = 0;
    uint32_t count = 0;
    if (!observed.get(table, slots) || !observed.get(table + 8, count) || !count || count > 32768 ||
        !readableRange(slots, count * sizeof(event_detail::Slot))) return missing("missing.map");
    std::vector<event_detail::Slot> rows(count);
    if (!memory.read(slots, rows.data(), count * sizeof(rows[0]))) return missing("missing.table");
    auto member = [&](const Ref& ref, SyncMember& out) {
        const auto match = [&](const auto& row) { return row.entity == ref.address; };
        const auto it = std::find_if(rows.begin(), rows.end(), match);
        if (it == rows.end() || it->id != ref.token || std::any_of(it + 1, rows.end(), match)) return false;
        const auto index = uint32_t(it - rows.begin());
        const auto at = slots + index * sizeof(*it);
        uintptr_t vtable = 0;
        if (!same(at, it->id) || !same(at + 4, it->generation) || !same(at + 8, ref.address) ||
            !observed.get(ref.address, vtable) || vtable <= base || vtable - base >= profile.imageSize ||
            !same(ref.address + 0xa4, uint8_t{}) || !observed.get(ref.address + 0x298, out.spawned) ||
            !observed.get(ref.address + 0xac0, out.entity.pool)) return false;
        out.entity.index = index;
        out.entity.id = it->id;
        out.entity.generation = it->generation;
        out.entity.type = uint32_t(vtable - base);
        return true;
    };
    SyncScene scene;
    scene.tick = tick;
    if (!member(root, scene.controller) || !member(owner, scene.player) ||
        scene.player.entity.id != life.id || scene.player.entity.generation != life.generation ||
        scene.player.entity.type != profile.playerVtableRva) return missing("different.generation");
    auto list = [&](uintptr_t at, size_t stride, List& result) {
        int capacity = 0;
        return observed.get(at, result.rows) && observed.get(at + 8, result.count) &&
            observed.get(at + 12, capacity) && result.count >= 0 && result.count <= 32 &&
            result.count <= capacity && capacity <= 1024 &&
            (!result.count || readableRange(result.rows, stride * result.count));
    };
    List active, first, third;
    if (!list(sync + 0x1d90, 224, active) || !active.count ||
        !list(sync + 0x1c18, 184, first) || !list(sync + 0x1c30, 184, third)) return missing("missing.roles");
    auto participant = [&](uintptr_t at, std::optional<SyncMember>& value) {
        Ref ref;
        if (!reference(at, ref)) return false;
        return !ref.address || member(ref, value.emplace());
    };
    for (int i = 0; i < active.count; ++i) {
        const auto row = active.rows + 224 * i;
        auto& role = scene.participants.emplace_back();
        uintptr_t data = 0;
        if (!observed.get(row + 0xd8, data) || first.containsRole(data) == third.containsRole(data) ||
            !observed.get(data + 0xa0, role.type) || role.type < 0) return missing("missing.role");
        role.thirdPerson = third.containsRole(data);
        role.index = int((data - (role.thirdPerson ? third : first).rows) / 184);
        if (!participant(row, role.instance) || !participant(row + 0x20, role.target))
            return missing("missing.participant");
    }

    uintptr_t anim = 0;
    const auto stack = sync + 0xc20;
    auto& events = scene.events;
    if (!observed.get(sync + 0x27f0, anim) || (anim && !readableRange(anim, 0x80)) ||
        !observed.get(sync + 0x2818, scene.camera) || !observed.get(web + 0x4cc, scene.node) ||
        !observed.get(web + 0x600, scene.start) || !observed.get(web + 0x7a0, scene.updated) ||
        !observed.get(stack + 0x699, events.local) || !observed.get(stack + 0x170 + 0x4b8, events.cursor) ||
        !observed.get(stack + 0x170 + 0x4c0, events.built) ||
        !observed.get(stack + 0x170 + 0x4c8, events.ignoreEventTime) || !events.valid())
        return missing("missing.phase");
    if (anim) {
        scene.animation = resolve(anim);
        if (scene.animation.size() > 512 || scene.animation.find_first_of("\r\n\0", 0, 3) != std::string::npos)
            return missing("invalid.animation");
    }
    scene.clips = sampleWebClips(observed, web, tick, resolve, [&] { return same(web + 0x870, sync); });
    if (!observed.unchanged()) return missing("changed");
    const auto source = detached ? "active.finishing" : (melee.address ? "active.melee" : "active.shared");
    return {State::Active, source, std::move(scene)};
}
}

template<class Memory, class Profile, class Resolve>
PlayerSyncSample samplePlayerSync(const Memory& memory, uintptr_t base, const PlayerLifetime& life,
    int64_t tick, const GraphLookup& lookup, const Profile& profile, Resolve resolve) {
    if (!sync_detail::layout(lookup) || !clipLayoutMatches(lookup))
        return {PlayerSyncSample::State::Missing, "missing.layout", {}};
    return sync_detail::capture(memory, base, life, tick, profile, resolve);
}
}
