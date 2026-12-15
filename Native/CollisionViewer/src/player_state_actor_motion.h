#pragma once

#include "player_state_world.h"
#include <vector>

// Only the offline retail 1.1 AI controller has been checked. The base rigid
// body's linear velocity is not the quantity returned by the AI getter.
namespace player11 {
constexpr uint32_t aiController = 0x100u;
constexpr uint32_t aiMotionFlags = 4u | aiController;
// A suspended actor still has an identity and its original HP in the map.
constexpr uint32_t aiSuspended = 4u | 0x200u;
constexpr uint32_t aiEntityTable = 0x26e3348, aiPhysicsTable = 0x26fb210;
constexpr uint32_t aiPlaceBody = 0xc21ae0;
constexpr uint32_t aiSetOrigin = 0xa4adb0, aiSetVelocity = 0xd431d0, aiRefresh = 0x1022720;

inline bool sameVector(Vec3 a, Vec3 b) {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

inline bool plausibleActorMotion(Vec3 origin, Vec3 velocity) {
    const auto bounded = [](Vec3 v, float limit) {
        return std::abs(v.x) < limit && std::abs(v.y) < limit && std::abs(v.z) < limit;
    };
    return bounded(origin, 100000.f) && bounded(velocity, 1000.f);
}

// In 1.1 the main loop itself is a scheduled job. Havok reserves the
// first queue for its main thread and gives each registered worker its own
// queue. A missing TLS worker ID must never fall back to queue zero.
inline int workerQueueIndex(int worker, int active) {
    return worker >= 0 && worker < active && active <= 32 ? worker + 1 : -1;
}

constexpr uint32_t jobSystemTable = 0x261c260;

// The task dispatcher keeps the handle until a later synchronization pass.
// Use the read-only generation comparison from the start of JobSystem::Wait.
// Calling Wait itself from this callback would change the job's wait list.
template<class Memory>
bool retiredPhysicsJob(const Memory& memory, uintptr_t base, uint64_t handle) {
    constexpr uint64_t generation = 0xfffffff000000000ull;
    const auto index = uint32_t(handle & 0x3ffff);
    if (!base || !index || ((handle >> 18) & 0x3ffff) != 2) return false;
    uintptr_t jobs = 0, table = 0, pool = 0, check = 0;
    if (!memory.get(base + 0x40448e0, jobs) || !jobs || !memory.get(jobs, table) ||
        table != base + jobSystemTable || !memory.get(jobs + 0xc05c8, pool) || !pool ||
        (pool & 7) || pool > UINTPTR_MAX - uintptr_t(index) * 128) return false;
    uint64_t packed = 0;
    const auto entry = pool + uintptr_t(index - 1) * 128;
    return memory.get(entry, packed) && ((packed ^ handle) & generation) != 0 &&
        memory.get(jobs + 0xc05c8, check) && check == pool &&
        memory.get(base + 0x40448e0, check) && check == jobs;
}

struct PhysicsQueue {
    uintptr_t queue = 0, data = 0;
    int used = 0, capacity = 0;
};

template<class Memory>
bool readPhysicsQueue(const Memory& memory, uintptr_t base, uintptr_t physics, uintptr_t map, int slot, PhysicsQueue& out) {
    if (!physics || !map || slot < 0 || slot > 32) return false;
    uintptr_t havok = 0, owner = 0, tasks = 0, task = 0, queues = 0;
    uint64_t count = 0, job = 0;
    uint8_t sync = 0, running = 0;
    int capacity = 0;
    if (!memory.get(physics + 0x80, havok) || !havok ||
        !memory.get(havok + 0x21018, owner) || owner != map ||
        !memory.get(havok + 0x21070, task) ||
        !memory.get(havok + 0x21088, running) || running > 1 ||
        !memory.get(havok + 0x21089, sync) || sync > 1 ||
        !memory.get(havok + 0x211f8, job) ||
        !memory.get(havok + 0x21090, tasks) || !tasks ||
        !memory.get(havok + 0x211e8, queues) || queues < 16 ||
        !memory.get(havok + 0x211f0, capacity) || capacity != 33 ||
        !memory.get(queues - 16, count) || count != 33) return false;
    auto stable = [&](uintptr_t at, auto expected) {
        decltype(expected) actual{};
        return memory.get(at, actual) && actual == expected;
    };
    // A completed simulation retains its task handle until contact processing.
    // Wait for the queue consumer and the simulation task to finish.
    auto idle = [&] {
        uint32_t state = 0;
        if (task ? !memory.get(task + 0x1c, state) || (state & 7) != 4 : running != 0) return false;
        if (sync || job) {
            if (!sync || !running || !task || !job || !retiredPhysicsJob(memory, base, job)) return false;
        }
        return stable(tasks + 0x10, int{}) && stable(havok + 0x21088, running) &&
            stable(havok + 0x21089, sync) && stable(havok + 0x211f8, job);
    };
    if (!idle()) return false;
    PhysicsQueue q;
    q.queue = queues + uintptr_t(slot) * 0x820;
    // The setter may append a 32-byte position and a 16-byte wakeup request.
    // Never force a queue allocation from the callback.
    if (!memory.get(q.queue + 0x800, q.data) || !q.data ||
        !memory.get(q.queue + 0x808, q.used) || !memory.get(q.queue + 0x80c, q.capacity) ||
        q.capacity < 2048 || q.capacity > (1 << 26) || (q.data == q.queue && q.capacity != 2048) ||
        q.used < 0 || (q.used & 15) || q.used > q.capacity - 64 ||
        !stable(physics + 0x80, havok) || !stable(havok + 0x21018, map) ||
        !stable(havok + 0x21070, task) || !stable(havok + 0x21090, tasks) ||
        !stable(havok + 0x211e8, queues) || !stable(q.queue + 0x800, q.data) ||
        !stable(q.queue + 0x808, q.used) || !stable(q.queue + 0x80c, q.capacity) || !idle()) return false;
    out = q;
    return true;
}

// Read-only development measurements. The same game tick can span many
// callbacks, particularly in the pause menu. A new load replaces the trace.
struct ActorTrace {
    struct Prior { uint32_t index; Vec3 origin; };
    std::vector<Prior> actors;
    unsigned slot = 0, step = 0;
    int64_t start = 0, last = 0;

    void begin(unsigned selected, int64_t tick) {
        actors.clear();
        slot = selected;
        step = 0;
        start = last = tick;
    }

    bool active() const { return slot && !actors.empty() && step < 60; }

    bool sample(int64_t tick) {
        if (!active() || tick == last) return false;
        if (tick < last) {
            begin(0, 0);
            return false;
        }
        last = tick;
        ++step;
        return step == 1 || step == 10 || step == 60;
    }
};

// Temporary bindings never enter a slot. Resolve the generation of both the
// map entity and its Havok body, which have separate lifetimes.
struct ActorBody {
    uintptr_t entity = 0, physics = 0, record = 0;
    uint32_t id = 0;
    Vec3 origin{}, velocity{}, physicalOrigin{};

    bool sameBody(const ActorBody& other) const {
        return entity == other.entity && physics == other.physics && id == other.id && record == other.record;
    }
};

// The AI's ordinary teleport handler defers placement during some actions.
// Reject those before changing either the controller or the physical body.
template<class Memory>
bool actorCanTeleport(const Memory& memory, const ActorBody& body) {
    uintptr_t owner = 0, check = 0;
    uintptr_t havok = 0, world = 0, first = 0, second = 0;
    uint8_t deferred = 1;
    // The body placement method walks two signal lists. Their low bits
    // denote a dispatch in progress. Never re-enter an active traversal.
    return body.entity && body.physics && memory.get(body.entity + 0x58a0, owner) && owner &&
        owner <= UINTPTR_MAX - 0x12cf1 && owner + 0x18 == body.physics &&
        memory.get(owner + 0x12cf1, deferred) && !deferred &&
        memory.get(body.physics + 0x80, havok) && havok &&
        memory.get(havok + 0x21020, world) && world &&
        memory.get(world + 0x8b8, first) && memory.get(world + 0x908, second) &&
        !((first | second) & 3) && memory.get(havok + 0x21020, check) && check == world &&
        memory.get(body.entity + 0x58a0, check) && check == owner;
}

inline bool reachedActorOrigin(Vec3 actual, Vec3 target) {
    return std::abs(actual.x - target.x) <= .002f && std::abs(actual.y - target.y) <= .002f &&
        std::abs(actual.z - target.z) <= .002f;
}

template<class Memory>
bool readActorBody(const Memory& memory, uintptr_t base, uintptr_t map, uintptr_t entity, ActorBody& out) {
    auto matches = [&](uintptr_t at, auto expected) {
        decltype(expected) actual{};
        return memory.get(at, actual) && actual == expected;
    };
    ActorBody result;
    result.entity = entity;
    auto& p = result.physics;
    // The unbound sentinel is checked by idEntity::IsBound. Reject pending
    // resolution, attachments, scripted masters and inactive physics bodies.
    if (!matches(entity, base + aiEntityTable) || !matches(entity + 0x528, uint64_t{0x01fffffe01fffffe}) ||
        !matches(entity + 0x530, uintptr_t{}) || !matches(entity + 0x6302, uint8_t{}) ||
        !memory.get(entity + 0x1d0, p) || !p || !matches(p, base + aiPhysicsTable) ||
        !matches(p + 0x14, 4) || !matches(p + 0x70, map) || !matches(p + 0x150, uint8_t{}) ||
        !matches(p + 0x155, uint8_t{}) || !matches(p + 0x14c, 2)) return false;
    uintptr_t havok = 0, world = 0, records = 0;
    int32_t count = 0, motion = -1;
    uint8_t flags = 0;
    if (!memory.get(p + 0x80, havok) || !havok || !memory.get(p + 0x88, result.id) ||
        !memory.get(havok + 0x21020, world) || !world || !memory.get(world + 0x28, records) || !records ||
        !memory.get(world + 0x30, count) || count < 1 || count > 0x1000000) return false;
    const auto index = result.id & 0xffffffu;
    if (index == 0xffffffu || index >= uint32_t(count)) return false;
    result.record = records + uintptr_t(index) * 0xb0;
    if (!memory.get(result.record + 0x44, flags) || !(flags & 3) ||
        !matches(result.record + 0x70, result.id) || !memory.get(result.record + 0x78, motion) || motion == -1 ||
        !memory.get(result.record + 0x30, result.physicalOrigin) ||
        !memory.get(p + 0xb0, result.origin) || !memory.get(p + 0x3d50, result.velocity) ||
        !plausibleActorMotion(result.origin, result.velocity) ||
        !plausibleActorMotion(result.physicalOrigin, {}) || !matches(p + 0x88, result.id) ||
        !matches(world + 0x28, records) || !matches(entity + 0x1d0, p)) return false;
    out = result;
    return true;
}
}
