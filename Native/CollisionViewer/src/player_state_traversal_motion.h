#pragma once

#include "player_state_actor_motion.h"
#include "player_state_traversal_entry.h"

namespace player11::traversal {
// Retail 1.1 uses a different transform setter and command size for the
// player. Its transform and optional velocity commands need 80 + 32 bytes.
constexpr uintptr_t playerPhysicsTable = 0x26ae748;
constexpr uintptr_t setPlayerOrigin = 0xa69430;

inline bool gripQueueRoom(const PhysicsQueue& q) {
    return q.queue && q.data && q.used >= 0 && !(q.used & 15) &&
        q.capacity >= 2048 && q.capacity <= (1 << 26) && q.used <= q.capacity - 112;
}

inline bool stationaryGrip(const Frame& a, const Frame& b, Vec3 target, Vec3 current) {
    const auto kind = a.releaseKind();
    const bool wall = kind == Climb && a.phases[Climb]->state == 3 && !a.climb.mover;
    return (kind == Ledge || kind == Bar || wall) && kind == b.releaseKind() &&
        pose_detail::bound(a, b) && nearPlacement(target, current);
}

// A missed sweep can leave the player falling during an unattended approach.
// Start before a delayed activation can leave the 4 cm alignment window.
constexpr int64_t contactRetryDelay = 42000;

inline bool retryContact(const Frame& f, const Resume& request, int64_t tick, Vec3 origin, Vec3 velocity,
    int64_t autoAttach = 0) {
    if (request.anchor || request.retried || request.hadContact || request.placed <= 0 ||
        tick <= request.placed || tick - request.placed < contactRetryDelay || tick - request.placed > 130000 ||
        !enterable(f)) return false;
    const bool wall = f.releaseKind() == Climb;
    // Never start a second wall search. Only the original 80 ms request
    // may still be waiting for its first trace after another mechanic.
    if (wall ? (autoAttach <= tick || autoAttach - request.placed > 80000) : f.releaseKind() != Bar)
        return false;
    const auto& start = wall ? f.contact->origin : f.approach->origin;
    return std::abs(origin.x - start.x) <= .04f && std::abs(origin.y - start.y) <= .04f &&
        origin.z <= start.z && start.z - origin.z <= .28f && velocity.z < 0 && velocity.z >= -4.f &&
        std::abs(velocity.x) <= .1f && std::abs(velocity.y) <= .1f;
}

// Resolve from the live player every time. The body generation, world and
// dispatch table have independent lifetimes. No address enters the slot.
template<class Memory>
bool readGripBody(const Memory& memory, uintptr_t base, uintptr_t map, uintptr_t player, ActorBody& out) {
    if (!player || player % 8 || player > UINTPTR_MAX - motion - 0x94 || !base || !map) return false;
    auto same = [&](uintptr_t at, auto expected) {
        decltype(expected) value{};
        return memory.get(at, value) && value == expected;
    };
    ActorBody body;
    body.entity = player;
    const auto p = body.physics = player + physics;
    const auto vt = base + playerPhysicsTable;
    if (!same(player + 0x1d0, p) || !same(p, vt) || !same(p + 0x14, 5) || !same(p + 0x70, map) ||
        !same(p + 0x150, uint8_t{}) || !same(p + 0x155, uint8_t{}) ||
        !same(vt + 0x40, base + setPlayerOrigin) || !same(vt + 0x770, base + 0xa47730) ||
        !same(vt + 0x6f0, base + 0xa41960) ||
        !same(player + motion + 0x90, 6)) return false;
    uintptr_t hk = 0, world = 0, rows = 0, first = 0, second = 0;
    int count = 0, movement = -1;
    uint8_t flags = 0;
    if (!memory.get(p + 0x80, hk) || !hk || !same(hk + 0x21018, map) ||
        !memory.get(p + 0x88, body.id) || !memory.get(hk + 0x21020, world) || !world ||
        !memory.get(world + 0x8b8, first) || !memory.get(world + 0x908, second) || ((first | second) & 3) ||
        !memory.get(world + 0x28, rows) || !rows || !memory.get(world + 0x30, count) ||
        count < 1 || count > 0x1000000) return false;
    const auto index = body.id & 0xffffffu;
    if (index == 0xffffffu || index >= uint32_t(count) || rows > UINTPTR_MAX - (index + 1) * 0xb0ull) return false;
    body.record = rows + index * 0xb0ull;
    Vec3 origin{};
    if (!memory.get(body.record + 0x44, flags) || !(flags & 3) || !same(body.record + 0x70, body.id) ||
        !memory.get(body.record + 0x78, movement) || movement < 0 ||
        !memory.get(body.record + 0x30, body.physicalOrigin) || !memory.get(p + 0xb0, body.origin) ||
        !memory.get(player + motion + 12, origin) || !sameVector(body.origin, origin) ||
        !memory.get(player + motion + 24, body.velocity) || !plausibleActorMotion(origin, body.velocity) ||
        !nearPlacement(origin, body.physicalOrigin) || !same(p + 0x88, body.id) ||
        !same(world + 0x28, rows) || !same(hk + 0x21020, world) || !same(p + 0x80, hk) ||
        !same(player + 0x1d0, p) || !same(p, vt)) return false;
    out = body;
    return true;
}
}
