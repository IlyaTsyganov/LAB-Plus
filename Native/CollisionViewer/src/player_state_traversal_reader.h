#pragma once

#include "player_state_traversal.h"
#include "player_state_graph.h"
#include "player_state_observation.h"
#include <type_traits>
#include <utility>

namespace player11::traversal {
struct Owner {
    const char* type;
    uint32_t offset, size, state, link;
    const char* stateType;
    const char* transitionType;
};

inline constexpr Owner owners[Count] = {
    {"idPlayerMechanicLedgeGrab", 0x2d910, 21184, 0x5278, 0, "idPlayerMechanicLedgeGrabState_t", ""},
    {"idPlayerMechanicWallGrab", 0x32c28, 680, 0x28, 0, "idPlayerMechanicWallGrabState_t", ""},
    {"idPlayerMechanicWallClimb", 0x32ed0, 5992, 0x138, 0x80, "state_t", "transitions_t"},
    {"idPlayerMechanicAntiGravityWallGrab", 0x34638, 1280, 0x28, 0x58, "state_t", "transitions_t"},
    {"idPlayerMechanicLedgeSpringBoard", 0x34b38, 200, 0x28, 0x58, "springBoardState_t", "springBoardTransition"},
    {"idPlayerMechanicGorillaBarJump", 0x34c00, 304, 0x50, 0x60, "gorillaBarState_t", "gorillaBarTransition"}
};

inline bool ownerLayout(const GraphLookup& lookup, Kind kind) {
    const auto& spec = owners[kind];
    const std::string type = spec.type;
    const auto member = "player" + type.substr(8);
    if (!hudField(lookup, "idPlayer", member.c_str(), spec.type, spec.offset, spec.size) ||
        lookup(type).parent != "idPlayerMechanic" || lookup(type).size != spec.size) return false;
    if (!spec.link) {
        return hudField(lookup, spec.type, "state", spec.stateType, spec.state, 4) &&
            (kind != Ledge || hudField(lookup, spec.type, "prevState", spec.stateType, spec.state + 4, 4));
    }
    const auto state = type + "::" + spec.stateType;
    const auto transition = type + "::" + spec.transitionType;
    const auto machine = "idInternalFsm < " + type + " , " + state + " , " + transition + " >";
    const auto key = kind == Bar ? "gorillaBarJumpFSM" : kind == Spring ? "springBoardFSM" : "fsm";
    const auto* fsm = machine.c_str();
    return hudField(lookup, spec.type, key, (machine + "*").c_str(), spec.state, 8) &&
        hudField(lookup, fsm, "flushingStates", "bool", 0, 1) &&
        hudField(lookup, fsm, "nextStateId", state.c_str(), 8, 4) &&
        hudField(lookup, fsm, "activeStateId", state.c_str(), 12, 4) &&
        hudField(lookup, fsm, "previousStateId", state.c_str(), 16, 4) &&
        hudField(lookup, fsm, "activeTransitionId", transition.c_str(), 20, 4) &&
        hudField(lookup, fsm, "ownerObject", (type + "*").c_str(), spec.link, 8);
}

constexpr uint32_t manager = 0x34e78, info = 0x2d378, graph = 0x367b8;
inline bool layout(const GraphLookup& lookup) {
    constexpr auto base = "idPlayerMechanic";
    constexpr auto mgr = "idPlayerMechanicManager";
    constexpr auto body = "idPlayer::playerBodyAnimInfo_t";
    constexpr auto barRef = "idManagedClassPtr < idTrigger_GorillaBar >";
    for (unsigned i = 0; i < Count; ++i) {
        if (!ownerLayout(lookup, Kind(i))) return false;
    }
    return hudField(lookup, "idPlayer", "playerMechanicManager", mgr, manager, 56) &&
        hudField(lookup, mgr, "owner", "idPlayer*", 0x30, 8) &&
        hudField(lookup, mgr, "sharedFlags", "int", 0x10, 4) &&
        hudField(lookup, base, "player", "idPlayer*", 0x18, 8) &&
        hudField(lookup, base, "mgr", "idPlayerMechanicManager*", 0x20, 8) &&
        hudField(lookup, base, "enabled", "bool", 0x10, 1) &&
        hudField(lookup, "idPlayer", "disableFPHandsReasons", "int", 0x5be8, 4) &&
        hudField(lookup, "idPlayer", "inhibitFlags", "idUCmdTracker::inhibitFlags_t", 0x7ad4, 4) &&
        hudField(lookup, "playerPState_t", "movementFlags", "int", 0x94, 4) &&
        hudField(lookup, "idPlayer", "bodyAnimInfo", body, info, 216) &&
        hudField(lookup, body, "ledgeGrabAnimPlaying", "bool", 0x60, 1) &&
        hudField(lookup, body, "ledgeGrabUniqueTimeStamp", timeType, 0x70, 8) &&
        hudField(lookup, body, "monkeybarAnimIsPlaying", "bool", 0x78, 1) &&
        hudField(lookup, body, "monkeybarUniqueTimeStamp", timeType, 0x98, 8) &&
        hudField(lookup, "idRandom", "seed", "unsigned int", 0, 4) &&
        hudField(lookup, barRef, "spawnId", "idSpawnId", 0, 4);
}

// Read each scalar again before leaving the same game callback. Only
// mechanic state owned by this player and this manager can participate.
template<class Memory>
bool phase(const Memory& memory, uintptr_t player, Kind kind, std::optional<Phase>& result) {
    const auto& spec = owners[kind];
    const auto owner = player + spec.offset;
    uint8_t enabled = 0, flushing = 0;
    uintptr_t back = 0, mgr = 0;
    result.reset();
    if (!memory.get(owner + 0x10, enabled) || enabled > 1) return false;
    if (!enabled) return true;
    if (!memory.get(owner + 0x18, back) || !memory.get(owner + 0x20, mgr)) return false;
    // An inline alternative can be enabled but unregistered on this map.
    // A disconnected active state or a partially bound owner is ambiguous.
    if (!back && !mgr && !spec.link) {
        int state = 0;
        return memory.get(owner + spec.state, state) && state == ranges[kind].first;
    }
    if (back != player || mgr != player + manager) return false;
    Phase p;
    if (!spec.link) {
        if (!memory.get(owner + spec.state, p.state) ||
            (kind == Ledge && !memory.get(owner + spec.state + 4, p.previous))) return false;
    } else {
        uintptr_t fsm = 0;
        if (!memory.get(owner + spec.state, fsm) || !fsm || fsm > UINTPTR_MAX - spec.link - 8 ||
            fsm % 8 || !memory.get(fsm + spec.link, back) || back != owner ||
            !memory.get(fsm, flushing) || flushing || !memory.get(fsm + 12, p.state) ||
            !memory.get(fsm + 8, p.next) || !memory.get(fsm + 16, p.previous) ||
            !memory.get(fsm + 20, p.transition)) return false;
    }
    if (p.state < ranges[kind].first || p.state >= ranges[kind].limit) return false;
    if (p.state < ranges[kind].firstActive || (kind == WallGrab && p.state == 13)) return true;
    if (!p.valid(kind)) return false;
    result = p;
    return true;
}

template<class Memory>
bool point(const Memory& memory, uintptr_t at, Vec3& v) {
    return memory.get(at, v.x) && memory.get(at + 4, v.y) && memory.get(at + 8, v.z);
}

template<class Memory>
bool details(const Memory& memory, const GraphLookup& lookup, uintptr_t player, Frame& f) {
    auto field = [&](Kind kind, const char* key, const char* type, uint32_t offset, auto& value) {
        if (!hudField(lookup, owners[kind].type, key, type, offset, sizeof(value))) return false;
        const auto address = player + owners[kind].offset + offset;
        if constexpr (std::is_same_v<std::decay_t<decltype(value)>, Vec3>) return point(memory, address, value);
        else return memory.get(address, value);
    };
    if (f.phases[Ledge]) {
        auto& a = f.ledge;
        if (!field(Ledge, "grabStartTime", timeType, 0x4ea8, a.start) ||
            !field(Ledge, "grabEndTime", timeType, 0x4eb8, a.end) ||
            !field(Ledge, "ledgeGrabUniqueId", timeType, 0x5280, a.serial) ||
            !field(Ledge, "worldOriginDestination", "idVec3", 0x4f0c, a.destination) ||
            !field(Ledge, "bodyAlignPos", "idVec3", 0x4ef4, a.align) ||
            !field(Ledge, "handsRandomGenerator", "idRandom", 0x5270, a.seed)) return false;
    }
    if (f.phases[WallGrab]) {
        auto& a = f.grab;
        if (!field(WallGrab, "bodyAlignPos", "idVec3", 0x2c, a.align) ||
            !field(WallGrab, "wallGrabNormal", "idVec3", 0xbc, a.normal) ||
            !field(WallGrab, "mountTime", timeType, 0x1b8, a.mount) ||
            !field(WallGrab, "dismountTime", timeType, 0x1d0, a.dismount)) return false;
    }
    if (f.phases[Climb]) {
        auto& a = f.climb;
        uintptr_t mover = 0;
        if (!field(Climb, "attachToWallPos", "idVec3", 0x1434, a.anchor) ||
            !field(Climb, "wallNormalVec", "idVec3", 0x1404, a.normal) ||
            !field(Climb, "moveDir", "idVec3", 0x149c, a.direction) ||
            !field(Climb, "viewPos", "idVec3", 0x136c, a.view) ||
            !field(Climb, "viewAngles", "idAngles", 0x139c, a.angles) ||
            !field(Climb, "attachedToWallTime", timeType, 0x12c0, a.attached) ||
            !field(Climb, "playAnimStartTime", timeType, 0x1308, a.animation) ||
            !field(Climb, "enterMovingTime", timeType, 0x12d0, a.moving) ||
            !field(Climb, "moveSpeed", "float", 0x14a8, a.speed) ||
            !field(Climb, "lastAnimPlayed", "idPlayerMechanicWallClimb::staticAnim_t", 0x1350, a.anim) ||
            !field(Climb, "attchdToMover", "idEntity*", 0x1628, mover)) return false;
        a.mover = mover != 0;
    }
    if (f.phases[Gravity]) {
        auto& a = f.gravity;
        if (!field(Gravity, "jumpToWallHitPos", "idVec3", 0x420, a.anchor) ||
            !field(Gravity, "wallNormalVec", "idVec3", 0x44c, a.normal) ||
            !field(Gravity, "moveDir", "idVec3", 0x47c, a.direction) ||
            !field(Gravity, "disconnectFromWallTime", timeType, 0x438, a.disconnect)) return false;
    }
    if (f.phases[Spring]) {
        auto& a = f.spring;
        if (!field(Spring, "prevVel", "idVec3", 0x90, a.velocity) ||
            !field(Spring, "lastOnGround", "idVec3", 0x9c, a.ground) ||
            !field(Spring, "nextTimeStamp", timeType, 0xb0, a.next)) return false;
    }
    if (f.phases[Bar]) {
        auto& a = f.bar;
        const auto owner = player + owners[Bar].offset;
        if (!field(Bar, "barOrigin", "idVec3", 0x64, a.origin) ||
            !field(Bar, "barOriginOffset", "idVec3", 0x94, a.offset) ||
            !field(Bar, "prevVel", "idVec3", 0x58, a.velocity) ||
            !field(Bar, "nextTimeStamp", timeType, 0xb0, a.next) ||
            !field(Bar, "uniqueTimeStamp", timeType, 0x128, a.serial) ||
            !hudField(lookup, owners[Bar].type, "barAxis", "idMat3", 0x70, 36) ||
            !hudField(lookup, owners[Bar].type, "lastUsedMonkeyBar",
                "idManagedClassPtr < idTrigger_GorillaBar >", 0xe8, 32) ||
            !memory.get(owner + 0xe8, a.trigger)) return false;
        for (size_t i = 0; i < a.axis.size(); ++i) {
            if (!point(memory, owner + 0x70 + i * 12, a.axis[i])) return false;
        }
    }
    return true;
}

template<class Memory, class Resolve>
std::optional<Body> sampleBody(const Memory& memory, uintptr_t player, int64_t tick,
    const GraphLookup& lookup, Resolve resolve) {
    if (!graphRouteLayoutMatches(lookup) || lookup("idAnimWebPlayer").parent != "idAnimator_GameAnimWeb" ||
        !hudField(lookup, "idPlayer", "bodyWebAnimator", "idAnimWebPlayer", graph, 2872) ||
        !hudField(lookup, "idAnimWebPlayer", "owner", "idAnimatedEntity*", 0x980, 8) ||
        !hudField(lookup, "idPlayer", "thirdPersonBody", "idManagedClassPtr < idAlignedEntity >", 0x70a0, 32) ||
        !hudField(lookup, "idManagedClassPtr < idAlignedEntity >", "ptr", "idAlignedEntity*", 8, 8)) return {};
    StateObservation<Memory> observed{memory, {}};
    const auto web = player + graph;
    uintptr_t owner = 0, third = 0;
    Body body;
    if (!observed.get(web + 0x980, owner) || !owner || !observed.get(player + 0x70a8, third) ||
        (owner != player && owner != third) || !observed.get(web + 0x4cc, body.node) ||
        !observed.get(web + 0x600, body.start) || !observed.get(web + 0x7a0, body.updated) ||
        !body.valid(tick)) return {};
    body.route = sampleRoute(memory, web, body.node, body.start, body.updated);
    body.clips = sampleWebClips(memory, web, tick, resolve, [&] { return observed.unchanged(); },
        nullptr, 0, ClipUse::BodyObservation);
    if (!observed.unchanged() || !body.valid(tick)) return {};
    return body;
}

struct Sample {
    std::optional<Frame> frame;
    const char* status = "inactive";
};

template<class Memory, class Resolve>
Sample sample(const Memory& raw, uintptr_t player, int64_t tick, const GraphLookup& lookup, Resolve resolve) {
    if (!player || player > UINTPTR_MAX - 0x38000 || !layout(lookup)) return {{}, "missing.layout"};
    StateObservation<Memory> memory{raw, {}};
    uintptr_t back = 0;
    Frame f;
    if (!memory.get(player + manager + 0x30, back) || back != player ||
        !memory.get(player + manager + 0x10, f.shared)) return {{}, "missing.owner"};
    for (unsigned i = 0; i < Count; ++i) {
        if (!phase(memory, player, Kind(i), f.phases[i])) return {{}, ranges[i].name};
    }
    if (!f.mask()) return {{}, memory.unchanged() ? "inactive" : "unstable"};
    if (!memory.get(player + motion + 0x94, f.movement) || !memory.get(player + 0x7ad4, f.inhibit) ||
        !memory.get(player + 0x5be8, f.hideHands) || !memory.get(player + info + 0x60, f.ledgePlaying) ||
        !memory.get(player + info + 0x78, f.barPlaying) ||
        ((f.ledgePlaying || f.phases[Ledge]) && !memory.get(player + info + 0x70, f.ledgeStamp)) ||
        (f.barPlaying && !memory.get(player + info + 0x98, f.barStamp)) ||
        !details(memory, lookup, player, f)) return {{}, "missing.fields"};
    f.body = sampleBody(raw, player, tick, lookup, resolve);
    if (!f.valid(tick) || !memory.unchanged()) return {{}, "unstable"};
    return {std::move(f), "active"};
}
}
