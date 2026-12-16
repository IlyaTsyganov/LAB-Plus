#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "state_loader.h"
#include "state_transfer.h"
#include "../src/player_state_actor_motion.h"
#include <state_dev_config.h>
#include <cstdio>
#include <fstream>
#include <stdexcept>

using namespace devStates;
using Path = std::filesystem::path;
static int clears = 0;
static bool statusSeen = false;
static void check(bool passed, const char* message) {
    if (!passed) throw std::runtime_error(message);
}
static void print(const char* fmt, ...) {
    char text[1024]{};
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    statusSeen = std::strstr(text, "Slots: empty") != nullptr;
}
static const Services services{
    [] { return true; },
    [](unsigned, float, uint64_t) { return true; },
    [] { ++clears; },
    [](const char* text) { puts(text); }
};
static Ticket readTicket(const Path& path) {
    Ticket result{};
    check(PackageFile(path).read(&result, sizeof(result)), "ticket");
    return result;
}
static void activate(const Path& root, const Ticket& request, uint64_t stamp) {
    auto path = root / L"active.bin";
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(&request), sizeof(request));
    file.close();
    check(bool(file), "write test ticket");
    std::filesystem::last_write_time(path,
        std::filesystem::file_time_type::clock::now() + std::chrono::seconds(stamp));
}
static const Module& resolve(const Ticket& ticket) {
    auto handle = GetModuleHandleW(moduleName(ticket.digest).c_str());
    check(handle != nullptr, "expected loaded image");
    auto query = reinterpret_cast<GetModule>(GetProcAddress(handle, "LabPlusPlayerStateModule"));
    check(query != nullptr, "missing module ABI");
    return *query();
}

static std::shared_ptr<const player11::WorldFrame> sampleWorld(int64_t tick, unsigned slot) {
    auto frame = std::make_shared<player11::WorldFrame>();
    frame->tick = tick;
    frame->capacity = 7054 + slot % 2;
    for (uint32_t i = 0; i < 6806; ++i) {
        uint32_t index = i + i * 248 / 6805;
        if (i == 6805) index += slot % 2;
        auto id = 100000u + i + (i % 173 == 0 ? slot : 0u);
        auto generation = i % 53 ? id : 0xffffffffu - slot;
        auto type = 0x3000000u + ((i * 13) % 107) * 96;
        frame->entities.push_back({index, id, generation, type, int32_t(i % 3) - 1, int32_t(i % 3)});
        if (i % 27 || i >= 6750) continue;
        auto kind = static_cast<player11::WorldKind>(i % 5 + 1);
        float x = float(i) + (i % 7 == 0 ? float(slot) : 0.f);
        frame->details.push_back({index, kind, {x, -x, 13.25f}, {0, 0, -.125f}, 37.5f,
            -int32_t(i), i ? (int64_t(i) << 34) + slot : -1, i ? (0x80000000u | i) : 0x104u});
    }
    // Encode the same incarnation in active and suspended worlds. Validate
    // both the flag and the scheduling mask through the normal delta codec.
    auto& actor = frame->details.front();
    auto& row = frame->entities.front();
    row.type = player11::aiEntityTable;
    row.id = row.generation = 90001;
    row.pool = 0;
    row.think = slot % 2 ? 0 : -1;
    actor.time = 0;
    actor.flags = slot % 2 ? player11::aiSuspended : player11::aiMotionFlags;
    return frame;
}

static void addActorAnimations(PlayerState& state) {
    player11::ActorAnimation actor;
    actor.index = state.world->details.at(5).index;
    actor.node = 35;
    actor.previous = 31;
    actor.start = state.tick - 25000;
    actor.updated = state.tick - 100;
    actor.pending = 1;
    actor.events = {4, state.tick - 500, state.tick - 300, 1, 0};
    actor.clips.blending = 1;
    actor.clips.leaves.push_back({2, "turn", 50000, 999960, .25f, {1, 1, 1}, -1, 1, 1, 20, 30, 0, 3});
    actor.clips.leaves.push_back({3, "run", 75000, 999960, .75f, {1, 1, 1}, -1, 1, 0, 30, 30, 1, 7});
    actor.sync = {{-1, 0, 0}, {12, 1, 1}};
    state.actorAnimations.push_back(actor);
    actor.index = state.world->details.at(10).index;
    actor.node = 51;
    actor.clips.blending = 0;
    actor.clips.leaves.resize(1);
    actor.sync.resize(1);
    state.actorAnimations.push_back(actor);
}

static auto rejectField(const Ticket& ticket, unsigned char* data, uint32_t length) {
    return [&ticket, data, length](unsigned char* at, auto value, const char* reason) {
        auto original = value;
        std::memcpy(&original, at, sizeof(original));
        std::memcpy(at, &value, sizeof(value));
        check(!resolve(ticket).copyIn(data, length), reason);
        std::memcpy(at, &original, sizeof(original));
    };
}

static void checkActionDeadlines(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    PlayerStateSession& slots, unsigned char* data, uint32_t& length) {
    check(slots.get(1) && slots.get(9) && slots.get(10) && slots.get(9)->handPhase &&
        slots.get(10)->handPhase && !slots.get(10)->actionDeadlines, "legacy slots gained action clocks");
    auto early = *slots.get(1);
    early.held = slots.get(10)->held;
    check(slots.store(1, early) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 12,
        "later timeline displaced input schema");
    const auto legacyBytes = length;
    auto last = *slots.get(10);
    const auto latest = last.tick + 3600LL * int64_t(gameTimerTicksPerSecond);
    auto& deadlines = last.actionDeadlines.emplace();
    deadlines.token = last.handPhase->held;
    deadlines.definition = 0xabcdef0100000011ull;
    deadlines.modifier = 0xfedcba9800000022ull;
    deadlines.fireAt = {-1, 0};
    deadlines.chargeAt = latest;
    deadlines.cooldownStart = last.tick - 1;
    // Ten occupied slots gain one flag each. Only the last has clock fields.
    constexpr uint32_t clockBytes = 4 + 2 * 8 + 4 * 8;
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        data[0] == 13 && length == legacyBytes + 10 + clockBytes, "late clocks lost after input");
    auto other = *slots.get(9);
    auto& plain = other.actionDeadlines.emplace();
    plain.token = other.handPhase->held;
    plain.definition = 17;
    plain.fireAt = {other.tick + 1, other.tick - 1};
    plain.chargeAt = -1;
    check(slots.store(9, other) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        data[0] == 13 && length == legacyBytes + 10 + 2 * clockBytes, "mixed action clock payload");
    const auto bytes = length;
    uint32_t rejected = 0;
    check(!Transfer::save(slots, data, bytes - 1, &rejected) &&
        Transfer::save(slots, data, bytes, &length) && length == bytes, "v13 handoff capacity");

    activate(root, two, 25);
    loader.refresh(services, 25000);
    check(loader.revision() == two.revision && !resolve(two).copyIn(data, length - 1),
        "truncated action clocks accepted");
    auto* clocks = data + length - clockBytes;
    auto reject = rejectField(two, data, length);
    reject(clocks - 1, uint8_t{2}, "invalid action clock flag accepted");
    reject(clocks, deadlines.token + 1u, "foreign action clock owner accepted");
    reject(clocks + 4, uint64_t{0}, "empty definition accepted");
    reject(clocks + 20, int64_t{-2}, "invalid fire time accepted");
    reject(clocks + 28, latest + 1, "out-of-range second fire time accepted");
    reject(clocks + 36, latest + 1, "out-of-range charge time accepted");
    reject(clocks + 44, latest + 1, "out-of-range cooldown start accepted");
    check(resolve(two).copyIn(data, length), "valid v13 import failed after rejection");
    const auto clearsBefore = clears;
    activate(root, one, 26);
    loader.refresh(services, 26000);
    const auto& kept = one.revision >= 49 ? one : two;
    check(loader.revision() == kept.revision && clears == clearsBefore &&
        resolve(kept).copyOut(data, maxTransferBytes, &length) && length == bytes && data[0] == 13,
        "module swap lost v13 slots or invalidated the gallery");
    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(1) && result.get(1)->held &&
        result.get(2) && result.get(2)->events && result.get(5) && !result.get(5)->world &&
        result.get(9) && result.get(9)->actionDeadlines && result.get(10) && result.get(10)->actionDeadlines &&
        result.get(10)->held && result.get(10)->actorAnimations.size() == 2, "mixed v13 slot coverage");
    for (unsigned index = 1; index <= 8; ++index) {
        check(result.get(index) && !result.get(index)->actionDeadlines, "invented legacy clocks");
    }
    const auto& first = *result.get(9)->actionDeadlines;
    const auto& second = *result.get(10)->actionDeadlines;
    check(first.token == plain.token && first.definition == plain.definition && !first.modifier &&
        first.fireAt == plain.fireAt && first.chargeAt == -1 && second.token == deadlines.token &&
        second.definition == deadlines.definition && second.modifier == deadlines.modifier &&
        second.fireAt == deadlines.fireAt && second.chargeAt == latest &&
        second.cooldownStart == deadlines.cooldownStart, "action clocks changed on handoff");
}

static void checkModuleActions(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    PlayerStateSession& slots, unsigned char* data, uint32_t& length) {
    const auto legacyBytes = length;
    auto last = *slots.get(10);
    auto inputOnly = last;
    inputOnly.actionDeadlines.reset();
    check(slots.store(10, inputOnly) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        data[0] == 13, "later input displaced v13 action clocks");
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        length == legacyBytes, "v13 baseline changed");
    if (one.revision >= 49) {
        activate(root, one, 27);
        loader.refresh(services, 27000);
        check(loader.revision() == one.revision && resolve(one).copyIn(data, length), "v13 source import");
    }
    activate(root, two, 28);
    loader.refresh(services, 28000);
    check(loader.revision() == two.revision, "v14 candidate activation");
    if (one.revision >= 49) {
        check(resolve(two).copyOut(data, maxTransferBytes, &length) && length == legacyBytes && data[0] == 13,
            "v13 upgrade invented module actions");
    }

    auto& m = last.moduleAction.emplace();
    m.clocks.seekable = true;
    m.mode = 1;
    m.chargeState = 2;
    m.start = last.tick - 50000;
    m.duration = 50000;
    m.progress = .25f;
    m.threshold = .5f;
    m.values.resize(player11::ModuleAction::limit, .125f);
    m.values.back() = 16.6667f;
    for (uint32_t i = 0; i < player11::HandClips::limit; ++i) {
        auto clip = last.handPhase->clips->leaves.front();
        clip.path = 8 + i;
        clip.start += i;
        clip.weight = i == 0 ? 1.f : 0.f;
        m.clocks.hands.push_back(clip);
        clip.name = "item";
        clip.counter += 1;
        m.clocks.item.push_back(clip);
    }
    // Only the last slot has module fields. Every occupied slot adds a flag to v13.
    auto* action = data + legacyBytes + 10;
    auto* hands = action + 36 + sizeof(float) * m.values.size();
    constexpr size_t leafBytes = 58; // Fixed fields including the length prefix, excluding name bytes.
    auto* item = hands + 4 + (leafBytes + m.clocks.hands.front().name.size()) * m.clocks.hands.size();
    auto* end = item + 4 + (leafBytes + m.clocks.item.front().name.size()) * m.clocks.item.size();
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        data[0] == 14 && data + length == end + 1, "late module action lost after v13 clocks");
    check(!resolve(two).copyIn(data, length - 1), "truncated item clock accepted");
    auto reject = rejectField(two, data, length);
    reject(end, uint8_t{2}, "invalid model clock permission accepted");
    reject(action - 1, uint8_t{2}, "invalid module action flag accepted");
    reject(action + 8, int64_t{-2}, "invalid module start accepted");
    reject(action + 24, 0x7fc00000u, "non-finite module progress accepted");
    reject(action + 32, uint32_t{33}, "oversized module values accepted");
    reject(action + 36, 0x7fc00000u, "non-finite module value accepted");
    reject(hands, uint32_t{9}, "oversized hand clock list accepted");
    reject(hands + 4, uint32_t{9}, "duplicate hand clock path accepted");
    reject(item, uint32_t{0}, "empty item clock list accepted");
    reject(item + 8, uint32_t{513}, "oversized item clip name accepted");
    check(resolve(two).copyIn(data, length) && resolve(two).copyOut(data, maxTransferBytes, &length),
        "valid v14 import failed after rejection");
    PlayerStateSession mixed;
    check(Transfer::restore(mixed, data, length) && mixed.get(9) && mixed.get(9)->actionDeadlines &&
        !mixed.get(9)->moduleAction && mixed.get(10) && mixed.get(10)->moduleAction, "mixed v14 coverage");
    const auto& restored = *mixed.get(10)->moduleAction;
    check(restored.clocks.seekable && restored.mode == m.mode && restored.chargeState == m.chargeState && restored.start == m.start &&
        restored.duration == m.duration && restored.progress == m.progress && restored.threshold == m.threshold &&
        restored.values == m.values && restored.clocks.hands.size() == m.clocks.hands.size() &&
        restored.clocks.hands.back().weight == 0 && restored.clocks.item.size() == m.clocks.item.size() &&
        restored.clocks.item.back().counter == m.clocks.item.back().counter &&
        restored.clocks.item.back().name == "item", "module fields or muted clips changed");

    // Exercise the fixed host buffer with both full model trees in all ten slots and nine world samples.
    for (unsigned index = 1; index < 10; ++index) {
        auto state = *slots.get(index);
        state.handPhase = last.handPhase;
        state.actionDeadlines = last.actionDeadlines;
        state.moduleAction = m;
        state.moduleAction->start += index;
        if (index == 1) state.moduleAction->values.clear();
        check(slots.store(index, state), "full module gallery");
    }
    check(Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 14 &&
        resolve(two).copyIn(data, length), "full module gallery exceeds host handoff");
    const std::vector<unsigned char> expected(data, data + length);
    uint32_t rejected = 0;
    check(!Transfer::save(slots, data, length - 1, &rejected), "short v14 buffer accepted");
    // All slots remain individually valid when long asset names exceed the aggregate budget.
    for (unsigned index = 1; index <= 10; ++index) {
        auto state = *slots.get(index);
        auto& clocks = state.moduleAction->clocks;
        for (auto& clip : clocks.hands) clip.name.assign(512, 'a');
        for (auto& clip : clocks.item) clip.name.assign(512, 'b');
        check(slots.store(index, state), "valid long clip name rejected");
    }
    check(!Transfer::save(slots, data, maxTransferBytes, &rejected), "oversized gallery truncated");
    const auto clearsBefore = clears;
    activate(root, one, 29);
    loader.refresh(services, 29000);
    const auto& kept = one.revision >= 54 ? one : two;
    check(loader.revision() == kept.revision && clears == clearsBefore &&
        resolve(kept).copyOut(data, maxTransferBytes, &length) && length == expected.size() &&
        std::memcmp(data, expected.data(), length) == 0, "module rollback changed slots or cleared gallery");
    activate(root, two, 30);
    loader.refresh(services, 30000);
    check(loader.revision() == two.revision && clears == clearsBefore &&
        resolve(two).copyOut(data, maxTransferBytes, &length) && length == expected.size() &&
        std::memcmp(data, expected.data(), length) == 0, "v14 upgrade changed slots or cleared gallery");
}

static constexpr uint64_t quickRevision = 74;

static void checkQuickActions(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    // Start from the actual v14 export. The current module still owns these ten slots.
    PlayerStateSession slots;
    check(data[0] == 14 && Transfer::restore(slots, data, length) && slots.get(8) && slots.get(9) &&
        slots.get(9)->handPhase && slots.get(9)->abilities && slots.get(9)->abilities->crucible &&
        !slots.get(9)->abilities->crucible->active && slots.get(10) && !slots.get(10)->quickAction,
        "v14 import invented a quick action or active Crucible");
    const std::vector<unsigned char> original(data, data + length);
    auto timer = *slots.get(8);
    timer.selection = player11::WeaponSelection{9, 17};
    auto sword = *slots.get(9);
    sword.moduleAction.reset();
    sword.actionDeadlines.reset();
    sword.selection = player11::WeaponSelection{9, 17};
    sword.abilities->crucible->token = sword.handPhase->held;
    auto last = *slots.get(10);
    last.moduleAction.reset();
    last.actionDeadlines.reset();
    last.blade.reset();
    last.abilities.reset();
    last.selection = player11::WeaponSelection{17, 9};
    check(slots.store(8, timer) && slots.store(9, sword) && slots.store(10, last) &&
        Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 14,
        "inactive Crucible displaced v14 module clocks");

    // Each occupied slot gains two flags. A quick action adds two IDs, three times and a bool.
    const auto flagsOnly = length + 2 * 10;
    constexpr uint32_t quickBytes = 2 * 4 + 3 * 8 + 1;
    sword.abilities->crucible->active = true;
    check(slots.store(9, sword) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        data[0] == 15 && length == flagsOnly, "active Crucible alone did not select v15");
    sword.abilities->crucible->active = false;
    last.quickAction = player11::QuickAction{9, 17, last.tick + 10, -1, last.tick + 20, false};
    check(slots.store(9, sword) && slots.store(10, last) &&
        Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 15 &&
        length == flagsOnly + quickBytes, "late quick action alone did not select v15");
    auto* quick = data + length - quickBytes;
    auto reject = rejectField(two, data, length);
    reject(quick - 2, uint8_t{1}, "active Crucible without a snapshot accepted");
    reject(quick - 2, uint8_t{2}, "invalid Crucible flag accepted");
    reject(quick - 1, uint8_t{2}, "invalid quick action flag accepted");
    reject(quick, uint32_t{0}, "empty quick action token accepted");
    reject(quick + 8, INT64_MAX, "unbounded quick action deadline accepted");
    reject(quick + 32, uint8_t{2}, "invalid quick action request accepted");
    check(!resolve(two).copyIn(data, length - 1), "truncated quick action accepted");
    check(resolve(two).copyOut(data, maxTransferBytes, &length) && length == original.size() &&
        std::memcmp(data, original.data(), length) == 0, "failed v15 import displaced v14 session");

    timer.quickAction = player11::QuickAction{17, 9, timer.tick + 5, timer.tick - 1, -1, true};
    sword.abilities->crucible->active = true;
    check(slots.store(8, timer) && slots.store(9, sword) &&
        Transfer::save(slots, data, maxTransferBytes, &length) && length == flagsOnly + 2 * quickBytes &&
        resolve(two).copyIn(data, length), "mixed v15 handoff after malformed imports");
    const std::vector<unsigned char> expected(data, data + length);
    const auto clearsBefore = clears;
    activate(root, one, 31);
    loader.refresh(services, 31000);
    const auto& kept = one.revision >= quickRevision ? one : two;
    check(loader.revision() == kept.revision && clears == clearsBefore &&
        resolve(kept).copyOut(data, maxTransferBytes, &length) && length == expected.size() &&
        std::memcmp(data, expected.data(), length) == 0, "v15 rollback changed slots or cleared gallery");
    activate(root, two, 32);
    loader.refresh(services, 32000);
    check(loader.revision() == two.revision && clears == clearsBefore &&
        resolve(two).copyOut(data, maxTransferBytes, &length) && length == expected.size() &&
        std::memcmp(data, expected.data(), length) == 0, "v15 upgrade changed slots or cleared gallery");

    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(1) && result.get(1)->moduleAction &&
        !result.get(1)->quickAction && result.get(8) && result.get(8)->quickAction &&
        result.get(9) && !result.get(9)->quickAction && result.get(9)->abilities &&
        result.get(9)->abilities->crucible && result.get(9)->abilities->crucible->active &&
        result.get(10) && !result.get(10)->abilities && result.get(10)->quickAction, "mixed v15 coverage");
    const auto& inactive = *result.get(8)->quickAction;
    const auto& equipped = *result.get(10)->quickAction;
    check(inactive.token == 17 && inactive.primary == 9 && inactive.next == timer.tick + 5 &&
        inactive.missed == timer.tick - 1 && inactive.switchBack == -1 && inactive.wants &&
        equipped.token == 9 && equipped.primary == 17 && equipped.next == last.tick + 10 &&
        equipped.missed == -1 && equipped.switchBack == last.tick + 20 && !equipped.wants,
        "quick action owner, timers or request changed");
}

static void checkGalleryRollback(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    uint64_t firstCompatible, uint64_t stamp, const std::vector<unsigned char>& expected,
    unsigned char* data, uint32_t& length) {
    const auto clearsBefore = clears;
    auto swap = [&](const Ticket& request, const Ticket& kept, uint64_t step) {
        activate(root, request, step);
        loader.refresh(services, step * 1000);
        check(loader.revision() == kept.revision && clears == clearsBefore &&
            resolve(kept).copyOut(data, maxTransferBytes, &length) && length == expected.size() &&
            std::memcmp(data, expected.data(), length) == 0, "module swap changed slots or cleared gallery");
    };
    swap(one, one.revision >= firstCompatible ? one : two, stamp);
    swap(two, two, stamp + 1);
}

static constexpr uint64_t poseRevision = 78;

static void checkTemporaryPoses(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    PlayerStateSession slots;
    check(data[0] == 15 && Transfer::restore(slots, data, length) && slots.get(1) &&
        slots.get(1)->moduleAction && slots.get(8) && slots.get(8)->quickAction &&
        slots.get(10) && slots.get(10)->quickAction && !slots.get(10)->temporaryPose,
        "v15 import invented a pose or lost its clocks");
    const std::vector<unsigned char> original(data, data + length);
    auto last = *slots.get(10);
    // Every occupied slot adds a flag, and only the last slot appends a pose.
    const auto poseOffset = original.size() + 10;
    auto& pose = last.temporaryPose.emplace();
    pose.clocks = slots.get(1)->moduleAction->clocks;
    for (int variant = 0; variant <= 3; ++variant) {
        pose.variant = variant;
        pose.clocks.seekable = variant % 2 != 0;
        check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
            data[0] == 16 && length > poseOffset + 8, "late pose lost after quick actions");
        PlayerStateSession decoded;
        check(Transfer::restore(decoded, data, length) && decoded.get(8) && !decoded.get(8)->temporaryPose &&
            decoded.get(10) && decoded.get(10)->temporaryPose, "mixed v16 coverage");
        const auto& restored = *decoded.get(10)->temporaryPose;
        check(restored.variant == variant && restored.clocks.seekable == pose.clocks.seekable &&
            restored.clocks.hands.size() == pose.clocks.hands.size() &&
            restored.clocks.item.size() == pose.clocks.item.size() &&
            restored.clocks.hands.back().weight == 0 &&
            restored.clocks.item.front().name == pose.clocks.item.front().name,
            "temporary pose changed variant or model clocks");
    }
    auto inactive = *slots.get(8);
    inactive.temporaryPose = pose;
    check(!slots.store(8, inactive), "inactive quick item supplied a pose");
    inactive.quickAction.reset();
    check(!slots.store(8, inactive), "pose without quick action accepted");

    auto* variant = data + poseOffset;
    auto reject = rejectField(two, data, length);
    reject(variant - 1, uint8_t{2}, "invalid temporary pose presence flag accepted");
    reject(variant, int32_t{-1}, "negative variant accepted");
    reject(variant, int32_t{4}, "unknown variant accepted");
    reject(variant + 4, uint32_t{0}, "empty hand tree accepted");
    reject(variant + 8, uint32_t{0}, "invalid temporary pose path accepted");
    reject(data + length - 1, uint8_t{2}, "invalid temporary clock permission accepted");
    check(!resolve(two).copyIn(data, length - 1), "truncated temporary pose accepted");
    const std::vector<unsigned char> expected(data, data + length);
    check(resolve(two).copyIn(data, length), "valid v16 import failed after rejection");
    last.temporaryPose.reset();
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        length == original.size() && std::memcmp(data, original.data(), length) == 0,
        "removing the only pose changed the v15 format");
    checkGalleryRollback(root, loader, one, two, poseRevision, 33, expected, data, length);
}

static constexpr uint64_t attackRevision = 89;

static void checkContinuingAttack(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    using player11::HeldActions;
    PlayerStateSession slots;
    check(data[0] == 16 && Transfer::restore(slots, data, length) && slots.get(7) &&
        slots.get(7)->handPhase && slots.get(7)->actionDeadlines && slots.get(10) &&
        slots.get(10)->temporaryPose && !slots.get(7)->continuingAttack, "v16 attack baseline");
    // Put the pose before the last slot. Held input alone must still use v16.
    auto last = *slots.get(7);
    last.moduleAction.reset();
    last.selection = player11::WeaponSelection{last.handPhase->held, 0};
    last.held = HeldActions{HeldActions::attack | HeldActions::forward};
    check(slots.store(7, *slots.get(10)) && slots.store(10, last) &&
        Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 16,
        "attack input alone selected v17");
    const std::vector<unsigned char> legacy(data, data + length);
    last.continuingAttack = true;
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        data[0] == 17 && length == legacy.size() + 10 && data[length - 1] == 1,
        "late continuing attack lost after a pose");
    const std::vector<unsigned char> expected(data, data + length);
    auto reject = rejectField(two, data, length);
    reject(data + length - 1, uint8_t{2}, "invalid continuing attack flag accepted");
    check(!resolve(two).copyIn(data, length - 1), "truncated continuing attack accepted");

    auto bad = last;
    bad.held.reset();
    check(!slots.store(10, bad), "continuation without input");
    bad.held = HeldActions{HeldActions::attack2};
    check(!slots.store(10, bad), "continuation without primary attack");
    bad = last;
    bad.selection.reset();
    check(!slots.store(10, bad), "continuation without selection");
    bad.selection = player11::WeaponSelection{last.handPhase->held + 1, 0};
    check(!slots.store(10, bad), "continuation on a different primary");
    bad = last;
    bad.actionDeadlines->token += 1;
    check(!slots.store(10, bad), "continuation with foreign clocks");
    bad.actionDeadlines.reset();
    check(!slots.store(10, bad), "continuation without clocks");
    bad = last;
    bad.handPhase.reset();
    check(!slots.store(10, bad), "continuation without a hand phase");

    check(resolve(two).copyIn(data, length), "valid v17 import failed after rejection");
    last.continuingAttack = false;
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        length == legacy.size() && std::memcmp(data, legacy.data(), length) == 0,
        "clearing the only continuing attack changed v16");
    checkGalleryRollback(root, loader, one, two, attackRevision, 35, expected, data, length);
    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(7) && result.get(7)->temporaryPose &&
        !result.get(7)->continuingAttack && result.get(10) && result.get(10)->continuingAttack &&
        result.get(10)->held && result.get(10)->held->buttons == last.held->buttons &&
        !result.input.enabled(), "v17 moved an attack or restored an active input override");
}

static constexpr uint64_t graphTailRevision = 97;

static void checkGraphTail(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    PlayerStateSession slots;
    check(data[0] == 17 && Transfer::restore(slots, data, length) && slots.get(10) &&
        slots.get(10)->continuingAttack && !slots.get(10)->graphTail && slots.get(10)->handPhase &&
        slots.get(10)->handPhase->route, "v17 import lost the route or invented a graph tail");
    const std::vector<unsigned char> original(data, data + length);
    auto last = *slots.get(10);
    last.continuingAttack = false;
    check(slots.store(6, *slots.get(10)) && slots.store(10, last) &&
        Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 17,
        "early continuing attack requires v17");
    const std::vector<unsigned char> legacy(data, data + length);
    const player11::GraphTail tail{last.handPhase->start / 2, -15, 73, UINT64_C(0xe4c3675a874ab219)};
    last.graphTail = tail;
    constexpr size_t tailBytes = 8 + 4 + 4 + 8;
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        data[0] == 18 && length == legacy.size() + 10 + tailBytes,
        "early continuing attack masked a later graph tail");
    const std::vector<unsigned char> expected(data, data + length);
    auto* fields = data + length - tailBytes;
    auto reject = rejectField(two, data, length);
    reject(fields - 2, uint8_t{1}, "graph tail with a continuing attack accepted");
    reject(fields - 1, uint8_t{2}, "invalid graph tail presence flag accepted");
    reject(fields, int64_t{-1}, "negative previous start accepted");
    reject(fields, last.handPhase->start + 1, "previous node started after current node");
    reject(fields + 12, int32_t{-1}, "negative graph change id accepted");
    reject(fields + 16, uint64_t{0}, "empty model identity accepted");
    check(!resolve(two).copyIn(data, length - 1), "truncated graph tail accepted");
    check(resolve(two).copyOut(data, maxTransferBytes, &length) && length == original.size() &&
        std::memcmp(data, original.data(), length) == 0, "failed v18 import displaced v17 slots");

    auto bad = last;
    bad.handPhase->route.reset();
    check(!slots.store(10, bad), "graph tail without route");
    bad = last;
    bad.selection->primary += 1;
    check(!slots.store(10, bad), "graph tail on another primary");
    bad = last;
    bad.actionDeadlines.reset();
    check(!slots.store(10, bad), "graph tail without action clocks");
    check(Transfer::save(slots, data, maxTransferBytes, &length) && length == expected.size() &&
        std::memcmp(data, expected.data(), length) == 0 && resolve(two).copyIn(data, length),
        "valid v18 import failed after rejection");
    last.graphTail.reset();
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        length == legacy.size() && std::memcmp(data, legacy.data(), length) == 0,
        "clearing the only graph tail changed v17");
    checkGalleryRollback(root, loader, one, two, graphTailRevision, 37, expected, data, length);
    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(6) && result.get(6)->continuingAttack &&
        !result.get(6)->graphTail && result.get(7) && result.get(7)->temporaryPose &&
        result.get(10) && !result.get(10)->continuingAttack && result.get(10)->graphTail &&
        !result.input.enabled(), "mixed v18 slots or active input changed on rollback");
    const auto& restored = *result.get(10)->graphTail;
    check(restored.previousStart == tail.previousStart && restored.cost == tail.cost &&
        restored.changeId == tail.changeId && restored.models == tail.models, "graph tail fields changed");
}

static constexpr uint64_t loopPrefixRevision = 101;

static void checkLoopPrefix(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    PlayerStateSession slots;
    check(data[0] == 18 && Transfer::restore(slots, data, length) && slots.get(1) &&
        slots.get(1)->moduleAction && slots.get(6) && slots.get(6)->continuingAttack &&
        !slots.get(6)->loopPrefix && slots.get(10) && slots.get(10)->graphTail &&
        !slots.get(10)->loopPrefix, "v18 import changed a graph tail or invented a loop prefix");
    const std::vector<unsigned char> original(data, data + length);
    auto last = *slots.get(6);
    last.moduleAction = slots.get(1)->moduleAction;
    check(slots.store(5, *slots.get(10)) && slots.store(10, last) &&
        Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 18,
        "continuing attack with a module but no prefix displaced v18");
    const std::vector<unsigned char> legacy(data, data + length);
    constexpr size_t prefixBytes = 8 + 1;
    const player11::LoopPrefix prefix{UINT64_C(0xb72d1194e8d303f1), 32};
    last.loopPrefix = prefix;
    check(slots.store(10, last) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        data[0] == 19 && length == legacy.size() + 10 + prefixBytes,
        "early graph tail masked a later loop prefix");
    auto* fields = data + length - prefixBytes;
    auto reject = rejectField(two, data, length);
    reject(fields - 3, uint8_t{0}, "loop prefix without a continuing attack accepted");
    reject(fields - 1, uint8_t{2}, "invalid loop prefix presence flag accepted");
    reject(fields, uint64_t{0}, "empty loop signature accepted");
    reject(fields + 8, uint8_t{0}, "zero loop prefix count accepted");
    reject(fields + 8, uint8_t{33}, "oversized loop prefix accepted");
    check(!resolve(two).copyIn(data, length - 1), "truncated loop prefix accepted");
    check(resolve(two).copyOut(data, maxTransferBytes, &length) && length == original.size() &&
        std::memcmp(data, original.data(), length) == 0, "failed v19 import displaced v18 slots");

    auto bad = last;
    bad.moduleAction.reset();
    check(!slots.store(10, bad), "loop prefix without module clocks");
    bad = last;
    bad.graphTail = slots.get(5)->graphTail;
    check(!slots.store(10, bad), "loop prefix and graph tail accepted together");
    auto plain = last;
    plain.loopPrefix.reset();
    check(slots.store(10, plain) && Transfer::save(slots, data, maxTransferBytes, &length) &&
        length == legacy.size() && std::memcmp(data, legacy.data(), length) == 0,
        "removing the only prefix changed v18");

    auto first = last;
    first.loopPrefix = player11::LoopPrefix{1, 1};
    check(slots.store(4, first) && slots.store(10, last) &&
        Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 19 &&
        resolve(two).copyIn(data, length), "mixed v19 import failed after malformed inputs");
    const std::vector<unsigned char> expected(data, data + length);
    checkGalleryRollback(root, loader, one, two, loopPrefixRevision, 39, expected, data, length);
    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(4) && result.get(4)->loopPrefix &&
        result.get(4)->loopPrefix->signature == 1 && result.get(4)->loopPrefix->count == 1 &&
        result.get(5) && result.get(5)->graphTail && !result.get(5)->loopPrefix &&
        result.get(6) && result.get(6)->continuingAttack && !result.get(6)->loopPrefix &&
        result.get(7) && result.get(7)->temporaryPose && result.get(10) && result.get(10)->loopPrefix &&
        result.get(10)->loopPrefix->signature == prefix.signature &&
        result.get(10)->loopPrefix->count == prefix.count && !result.input.enabled(),
        "loop prefix identity, placement or active input changed on rollback");
}

static constexpr uint64_t syncFrameRevision = 167;

static void checkSyncFrame(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    using namespace player11;
    PlayerStateSession slots;
    check(data[0] == 19 && Transfer::restore(slots, data, length) && slots.get(1), "v19 before scene");
    const std::vector<unsigned char> original(data, data + length);
    PlayerState state;
    state.life = slots.get(1)->life;
    state.tick = 100000;
    auto& frame = state.sync.emplace();
    frame.bindings = 6;
    auto& scene = frame.scene;
    scene.player.entity.id = state.life.id;
    scene.player.entity.generation = state.life.generation;
    scene.controller.entity.id = 20;
    scene.participants.push_back({0, 0, false, scene.player, {}});
    scene.node = 4;
    scene.animation = "test/paired-motion";
    scene.updated = scene.events.built = scene.tick = state.tick;
    frame.health = {100, 0, 0};
    HandClip clip;
    clip.name = scene.animation;
    clip.frames = 90;
    clip.fps = 30;
    clip.path = 1;
    clip.ticksPerSecond = 999960;
    clip.scales[0] = clip.scales[1] = clip.scales[2] = clip.weight = clip.rate = 1;
    clip.lastEventFrame = 3;
    scene.clips.emplace().leaves.push_back(clip);
    frame.window.models = 4;
    frame.window.leaves = {{0, clip}, {3, clip}};
    frame.window.markers = {{1, 10.5f, 27, 170}};
    check(slots.store(9, state) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 20,
        "v20 can coexist with loop prefixes");
    check(!resolve(two).copyIn(data, length - 1), "truncated scene handoff");
    check(resolve(two).copyOut(data, maxTransferBytes, &length) && length == original.size() &&
        std::memcmp(data, original.data(), length) == 0, "failed scene import displaced old slots");
    check(Transfer::save(slots, data, maxTransferBytes, &length) &&
        resolve(two).copyIn(data, length), "v20 import after truncation");
    const std::vector<unsigned char> expected(data, data + length);
    checkGalleryRollback(root, loader, one, two, syncFrameRevision, 41, expected, data, length);
    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(9) && result.get(9)->sync &&
        result.get(9)->sync->scene.sameCast(scene) && result.get(9)->sync->window.sameInterval(frame.window) &&
        result.get(10) && result.get(10)->loopPrefix, "restored scene or loop changed");
}

static constexpr uint64_t syncTrackRevision = 182;

static void checkSyncTracks(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    PlayerStateSession slots;
    check(data[0] == 20 && Transfer::restore(slots, data, length) && slots.get(9) && slots.get(9)->sync &&
        slots.get(9)->sync->tracks.empty(), "v20 import invented a resolved event history");
    const std::vector<unsigned char> original(data, data + length);
    auto state = *slots.get(9);
    auto& frame = *state.sync;
    frame.window.markers = {{0, 1.f, 27, 170}, {1, 10.5f, 27, 171}};
    frame.tracks = {{0, frame.scene.controller.entity.id, {{0, 0, 33332}}},
        {1, frame.scene.player.entity.id, {}}};
    check(slots.store(9, state) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 21,
        "scene event history requires v21");
    const std::vector<unsigned char> expected(data, data + length);
    check(!resolve(two).copyIn(data, length - 1) &&
        resolve(two).copyOut(data, maxTransferBytes, &length) && length == original.size() &&
        std::memcmp(data, original.data(), length) == 0, "failed v21 import displaced v20 slots");
    check(resolve(two).copyIn(expected.data(), static_cast<uint32_t>(expected.size())), "v21 import after truncation");

    // A v20 candidate must leave the current image loaded. Both directions
    // between v21 modules must preserve the gallery byte for byte.
    checkGalleryRollback(root, loader, one, two, syncTrackRevision, 43, expected, data, length);
    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(10) && result.get(10)->loopPrefix &&
        result.get(9) && result.get(9)->sync, "lost scene or adjacent loop on v21 rollback");
    const auto& tracks = result.get(9)->sync->tracks;
    check(tracks.size() == 2 && tracks[0].leaf == 0 && tracks[0].owner == frame.scene.controller.entity.id &&
        tracks[0].rows.size() == 1 && tracks[0].rows[0].marker == 0 && tracks[0].rows[0].start == 0 &&
        tracks[0].rows[0].triggered == 33332 && tracks[1].leaf == 1 &&
        tracks[1].owner == frame.scene.player.entity.id && tracks[1].rows.empty(),
        "v21 rollback changed a fired event or an empty resolved track");
}

static constexpr uint64_t syncEntryRevision = 207;

static void checkSyncEntry(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    PlayerStateSession slots;
    check(data[0] == 21 && Transfer::restore(slots, data, length) && slots.get(9) && slots.get(9)->sync &&
        !slots.get(9)->sync->entry, "v21 import invented a scene entry");
    const std::vector<unsigned char> original(data, data + length);
    auto state = *slots.get(9);
    auto& entry = state.sync->entry.emplace();
    entry.interaction = "test/interaction";
    entry.subweb = "test/paired";
    entry.state = "start";
    entry.transform = {1, 2, 3, 1, 0, 0, 0, 1, 0, 0, 0, 1};
    entry.priority = 1.25f;
    entry.slowMotion = false;
    check(slots.store(9, state) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 22,
        "scene entry requires v22");
    const std::vector<unsigned char> expected(data, data + length);
    check(!resolve(two).copyIn(data, length - 1) &&
        resolve(two).copyOut(data, maxTransferBytes, &length) && length == original.size() &&
        std::memcmp(data, original.data(), length) == 0, "failed v22 import displaced v21 slots");
    check(resolve(two).copyIn(expected.data(), static_cast<uint32_t>(expected.size())), "v22 import after truncation");

    checkGalleryRollback(root, loader, one, two, syncEntryRevision, 45, expected, data, length);
    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(10) && result.get(10)->loopPrefix &&
        result.get(9) && result.get(9)->sync && result.get(9)->sync->tracks.size() == 2 &&
        result.get(9)->sync->entry, "lost scene entry, events or adjacent loop on v22 rollback");
    const auto& restored = *result.get(9)->sync->entry;
    check(restored.interaction == entry.interaction && restored.subweb == entry.subweb &&
        restored.state == entry.state && restored.transform == entry.transform &&
        restored.priority == entry.priority && restored.slowMotion == entry.slowMotion,
        "v22 rollback changed scene entry");
}

static constexpr uint64_t traversalRevision = 249;

static void checkTraversal(const Path& root, Loader& loader, const Ticket& one, const Ticket& two,
    unsigned char* data, uint32_t& length) {
    using namespace player11::traversal;
    PlayerStateSession slots;
    check(data[0] == 22 && Transfer::restore(slots, data, length) && slots.get(1) && slots.get(9) && slots.get(10) &&
        slots.get(9)->sync && slots.get(9)->sync->entry && !slots.get(10)->traversal, "v22 traversal migration");
    const std::vector<unsigned char> before(data, data + length);
    auto player = *slots.get(10);
    auto& frame = player.traversal.emplace();
    frame.phases[Climb] = Phase{7, 6, -1, 21};
    frame.climb.anchor = {8, 3, 12};
    frame.climb.speed = 2.25f;
    frame.phases[Ledge] = Phase{0, -1};
    frame.ledge.end = player.tick + 100;
    frame.ledge.seed = 0xabcdef12;
    auto& body = frame.body.emplace();
    body.node = 11;
    body.route.emplace().nodes = {11, 12};
    const auto firstSlot = *slots.get(1);
    check(slots.store(1, player) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 23 &&
        slots.store(1, firstSlot), "a later sync entry hid the traversal slot");
    check(slots.store(10, player) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 23,
        "an earlier sync entry hid the traversal slot");
    const std::vector<unsigned char> expected(data, data + length);
    check(!resolve(two).copyIn(data, length - 1) &&
        resolve(two).copyOut(data, maxTransferBytes, &length) && length == before.size() &&
        std::memcmp(data, before.data(), length) == 0, "truncated v23 displaced active slots");
    check(resolve(two).copyIn(expected.data(), static_cast<uint32_t>(expected.size())), "v23 import failed");
    checkGalleryRollback(root, loader, one, two, traversalRevision, 47, expected, data, length);
    PlayerStateSession result;
    check(Transfer::restore(result, data, length) && result.get(9) && result.get(9)->sync &&
        result.get(9)->sync->entry && result.get(10) && result.get(10)->traversal, "mixed v23 slots lost");
    const auto& actual = *result.get(10)->traversal;
    check(actual.mask() == frame.mask() && actual.climb.speed == frame.climb.speed &&
        actual.ledge.seed == frame.ledge.seed && actual.body && actual.body->route == body.route,
        "v23 rollback changed mechanics or body");
    if (two.revision < 261) return;
    auto entry = player;
    entry.traversal->phases[Climb].reset();
    entry.traversal->ledge.serial = entry.tick;
    auto& approach = entry.traversal->approach.emplace();
    approach.tick = entry.tick - 1;
    approach.origin = entry.origin;
    approach.velocity.y = 5.25f;
    approach.forward = true;
    check(slots.store(1, entry) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 24,
        "mixed data lost the movement approach");
    const std::vector<unsigned char> withEntry(data, data + length);
    check(!resolve(two).copyIn(data, length - 1) &&
        resolve(two).copyOut(data, maxTransferBytes, &length) && length == expected.size() &&
        std::memcmp(data, expected.data(), length) == 0, "truncated v24 displaced active slots");
    check(resolve(two).copyIn(withEntry.data(), static_cast<uint32_t>(withEntry.size())), "v24 import failed");
    checkGalleryRollback(root, loader, one, two, 261, 49, withEntry, data, length);
    PlayerStateSession restored;
    check(Transfer::restore(restored, data, length) && restored.get(1) && restored.get(1)->traversal &&
        restored.get(1)->traversal->approach && restored.get(1)->traversal->approach->velocity.y == 5.25f &&
        restored.get(1)->traversal->approach->forward, "v24 rollback lost approach");
    if (two.revision < 276) return;
    auto& aligned = player.traversal->aligned.emplace();
    aligned.spawn = 188;
    aligned.synced = 1;
    aligned.alias = UINT16_MAX;
    aligned.start = player.tick - 1;
    for (uint32_t i = 0; i < 8; ++i) {
        aligned.leaves.push_back({8 + i, "cycle", aligned.start, 999960, i ? 0.f : 1.f, {1, 1, 1},
            -1, 1.5f, 0, 6, 30, 0, 1});
    }
    check(slots.store(10, player) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 25,
        "an earlier approach hid the aligned channel");
    const std::vector<unsigned char> channel(data, data + length);
    check(!resolve(two).copyIn(data, length - 1) && resolve(two).copyOut(data, maxTransferBytes, &length) &&
        length == withEntry.size() && std::memcmp(data, withEntry.data(), length) == 0,
        "truncated v25 displaced active slots");
    check(resolve(two).copyIn(channel.data(), static_cast<uint32_t>(channel.size())), "v25 import failed");
    checkGalleryRollback(root, loader, one, two, 276, 51, channel, data, length);
    PlayerStateSession resumed;
    check(Transfer::restore(resumed, data, length) && resumed.get(1) && resumed.get(1)->traversal &&
        resumed.get(1)->traversal->approach && resumed.get(10) && resumed.get(10)->traversal &&
        resumed.get(10)->traversal->aligned && resumed.get(10)->traversal->aligned->leaves.size() == 8 &&
        resumed.get(10)->traversal->aligned->leaves.back().weight == 0, "v25 lost an inactive clock");
    if (two.revision < 278) return;
    auto& wall = *player.traversal;
    wall.phases[Ledge].reset();
    wall.phases[Climb] = Phase{6, 6, 6, -1};
    wall.climb.attached = player.tick - 1;
    auto& origin = wall.contact.emplace();
    origin.found = player.tick - 2;
    origin.angles.x = -12.5f;
    origin.forward = 1.f;
    check(slots.store(10, player) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 26,
        "an earlier approach hid the contact");
    const std::vector<unsigned char> attached(data, data + length);
    check(!resolve(two).copyIn(data, length - 1) && resolve(two).copyOut(data, maxTransferBytes, &length) &&
        length == channel.size() && std::memcmp(data, channel.data(), length) == 0,
        "truncated v26 displaced active slots");
    check(resolve(two).copyIn(attached.data(), static_cast<uint32_t>(attached.size())), "v26 import failed");
    checkGalleryRollback(root, loader, one, two, 278, 53, attached, data, length);
    PlayerStateSession contact;
    check(Transfer::restore(contact, data, length) && contact.get(10) && contact.get(10)->traversal &&
        contact.get(10)->traversal->contact && contact.get(10)->traversal->contact->angles.x == -12.5f &&
        contact.get(10)->traversal->contact->found == player.tick - 2, "v26 lost contact");
    if (two.revision < 309) return;
    wall.handTree = aligned.leaves;
    check(slots.store(10, player) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 27,
        "an earlier contact hid the complete hands tree");
    const std::vector<unsigned char> complete(data, data + length);
    check(!resolve(two).copyIn(data, length - 1) && resolve(two).copyOut(data, maxTransferBytes, &length) &&
        length == attached.size() && std::memcmp(data, attached.data(), length) == 0,
        "truncated v27 displaced active slots");
    check(resolve(two).copyIn(complete.data(), static_cast<uint32_t>(complete.size())), "v27 import failed");
    checkGalleryRollback(root, loader, one, two, 309, 55, complete, data, length);
    PlayerStateSession tree;
    check(Transfer::restore(tree, data, length) && tree.get(10) && tree.get(10)->traversal &&
        tree.get(10)->traversal->handTree.size() == 8 && !tree.get(10)->traversal->handTree.back().weight &&
        tree.get(10)->traversal->handTree.back().path == 15, "v27 lost a silent hands leaf");
    if (two.revision < 327) return;
    wall.handBlend = HandBlend{player.tick - 2, .375f, 10.f, 4};
    wall.handTree[0].weight = .625f;
    wall.handTree[4].weight = .375f;
    check(slots.store(10, player) && Transfer::save(slots, data, maxTransferBytes, &length) && data[0] == 28,
        "an earlier contact hid the active blend");
    const std::vector<unsigned char> mix(data, data + length);
    check(!resolve(two).copyIn(data, length - 1) && resolve(two).copyOut(data, maxTransferBytes, &length) &&
        length == complete.size() && std::memcmp(data, complete.data(), length) == 0,
        "truncated v28 displaced active slots");
    check(resolve(two).copyIn(mix.data(), static_cast<uint32_t>(mix.size())), "v28 import failed");
    checkGalleryRollback(root, loader, one, two, 327, 57, mix, data, length);
    PlayerStateSession blending;
    check(Transfer::restore(blending, data, length) && blending.get(10) && blending.get(10)->traversal &&
        blending.get(10)->traversal->handBlend && blending.get(10)->traversal->handBlend->alpha == .375f &&
        blending.get(10)->traversal->handBlend->rate == 10 &&
        blending.get(10)->traversal->handBlend->previousStart == player.tick - 2,
        "v28 lost the interpolation or previous clock");
    if (two.revision < 359) return;
    check(blending.get(9) && blending.get(9)->sync && !blending.get(9)->world,
        "an older scene acquired a world");
    auto paired = *blending.get(9);
    paired.world = sampleWorld(paired.tick, 9);
    addActorAnimations(paired);
    paired.events.emplace().entries.push_back({10, 123, player11::QueuedEvent::unbound, 5, 0});
    auto stale = paired;
    stale.world = sampleWorld(paired.tick - 1, 9);
    check(!stale.valid() && !blending.store(9, stale), "scene accepted a different world tick");
    stale.world.reset();
    check(!stale.valid(), "scene accepted unbound actor graphs");
    check(blending.store(9, paired) && Transfer::save(blending, data, maxTransferBytes, &length) &&
        data[0] == 29, "mixed v29 scene before a blend");
    check(blending.store(9, player) && blending.store(10, paired) &&
        Transfer::save(blending, data, maxTransferBytes, &length) && data[0] == 29,
        "mixed v29 scene after a blend");
    const std::vector<unsigned char> completeScene(data, data + length);
    check(!resolve(two).copyIn(data, length - 2) &&
        resolve(two).copyOut(data, maxTransferBytes, &length) && length == mix.size() &&
        std::memcmp(data, mix.data(), length) == 0, "truncated scene world displaced active slots");
    check(resolve(two).copyIn(completeScene.data(), static_cast<uint32_t>(completeScene.size())),
        "v29 scene import failed");
    checkGalleryRollback(root, loader, one, two, 359, 59, completeScene, data, length);
    PlayerStateSession gallery29;
    check(Transfer::restore(gallery29, data, length) && gallery29.get(9) && gallery29.get(9)->traversal &&
        gallery29.get(9)->traversal->handBlend && gallery29.get(10), "v29 displaced the traversal slot");
    const auto& scene = *gallery29.get(10);
    check(scene.sync && scene.sync->entry && scene.world && scene.tick == scene.world->tick &&
        scene.world->entities.size() == paired.world->entities.size() && scene.actorAnimations.size() == 2 &&
        scene.events && scene.events->entries.size() == 1 && scene.events->entries[0].remaining == 123,
        "v29 lost the scene world or event timeline");
}

int wmain(int argc, wchar_t** argv) {
    try {
        check(argc == 4, "test requires an isolated folder and two revision tickets");
        const Path root(argv[1]);
        auto one = readTicket(argv[2]);
        auto two = readTicket(argv[3]);
        check(one.digest != two.digest, "distinct builds required");
        Loader loader(root, stateDevPublicKey, sizeof(stateDevPublicKey));
        MeathookHudApi api{};
        api.consolePrint = print;
        auto corrupt = two;
        corrupt.signature[1] ^= 1;
        activate(root, corrupt, 1);
        loader.refresh(services, 1000);
        check(!loader.revision(), "bad signature");
        activate(root, one, 2);
        loader.refresh(services, 2000);
        check(loader.revision() == one.revision, "initial activation");
        check(loader.step(services, api, Command::Status, 0) == Result::Idle && statusSeen, "console status");
        PlayerStateSession source;
        PlayerState saved;
        saved.life.level = {1, 2, "game/sp/test/test"};
        saved.life.player = 3;
        saved.life.id = 7;
        saved.life.generation = 1;
        saved.life.record = 4;
        saved.life.campaignSlot = "GAME-AUTOSAVE0";
        saved.tick = 100000;
        saved.maxHealth = saved.maxArmor = 100;
        saved.health = 87;
        saved.armor = 60;
        saved.velocity = {3, 5, 6};
        saved.jumps = 2;
        saved.lastDouble = 91000;
        saved.ammo = {{"shells", 77, 16, 0, 9}};
        saved.equipment[0] = {true, 1, 1000, 250000, 251000, 0};
        check(source.store(1, saved), "slot 1");
        saved.jumps = 1;
        saved.lastDouble = -1;
        saved.velocity.x = -20;
        saved.ammo[0].count = 6;
        check(source.store(10, saved), "slot 10");
        auto data = std::make_unique<unsigned char[]>(maxTransferBytes);
        uint32_t length = 0;
        check(Transfer::save(source, data.get(), maxTransferBytes, &length), "save transfer");
        check(data[0] == 1, "v1 handoff retained for slots without support");
        check(!resolve(one).copyIn(data.get(), length - 1), "truncated handoff accepted");
        data[0] ^= 1;
        check(!resolve(one).copyIn(data.get(), length), "unknown schema accepted");
        data[0] ^= 1;
        check(resolve(one).copyIn(data.get(), length), "import source");
        activate(root, corrupt, 3);
        loader.refresh(services, 3000);
        check(loader.revision() == one.revision, "failed reload displaced previous module");
        const auto candidate = root / moduleName(two.digest);
        check(!std::filesystem::exists(candidate), "expected absent second module");
        std::filesystem::copy_file(root / moduleName(one.digest), candidate);
        activate(root, two, 4);
        loader.refresh(services, 4000);
        check(loader.revision() == one.revision, "incorrect DLL hash accepted");
        std::filesystem::copy_file(Path(stateDevDirectory) / moduleName(two.digest), candidate,
            std::filesystem::copy_options::overwrite_existing);
        activate(root, two, 5);
        loader.refresh(services, 5000);
        check(loader.revision() == two.revision && !clears, "update should preserve the gallery");
        check(!GetModuleHandleW(moduleName(one.digest).c_str()), "first module still resident");
        check(resolve(two).copyOut(data.get(), maxTransferBytes, &length), "export restored state");
        PlayerStateSession waiting;
        check(waiting.request({PlayerAction::Load, 1}) && waiting.take(), "load in dash");
        waiting.beginLoad(1, 1000);
        check(waiting.deferForDash(1000), "deferred load");
        uint32_t rejectedLength = 0;
        check(!Transfer::save(waiting, data.get(), maxTransferBytes, &rejectedLength),
            "module update dropped a deferred load");
        PlayerStateSession restored;
        check(Transfer::restore(restored, data.get(), length), "decode slots");
        check(restored.get(1) && restored.get(10) && !restored.get(2) &&
            restored.get(1)->velocity.x == 3 && restored.get(10)->velocity.x == -20 &&
            restored.get(1)->ammo.at(0).count == 9 && restored.get(10)->ammo.at(0).count == 6 &&
            restored.get(1)->equipment[0].recharge == 251000 && !restored.get(1)->support &&
            restored.get(1)->jumps == 2 && restored.get(1)->lastDouble == 91000 &&
            restored.get(10)->jumps == 1 && restored.get(10)->lastDouble == -1, "different slot data after replacement");
        activate(root, one, 6);
        loader.refresh(services, 6000);
        check(loader.revision() == one.revision && !clears, "rollback");
        loader.close(services, api);
        check(!loader.revision() && clears == 1, "shutdown");
        // A mixed session may have imported a v1 slot before making a new save.
        saved.support = JumpSupport{{3, 6, 9}, 0};
        check(source.store(10, saved) && Transfer::save(source, data.get(), maxTransferBytes, &length) &&
            data[0] == 2, "mixed v2 handoff");
        activate(root, two, 7);
        loader.refresh(services, 7000);
        check(loader.revision() == two.revision, "fresh candidate");
        check(!resolve(two).copyIn(data.get(), length - 1), "truncated support accepted");
        data[length - 1] = 2;
        check(!resolve(two).copyIn(data.get(), length), "invalid contact accepted");
        data[length - 1] = 0;
        check(resolve(two).copyIn(data.get(), length) && resolve(two).copyOut(data.get(), maxTransferBytes, &length),
            "candidate cannot preserve support");
        PlayerStateSession mixed;
        check(Transfer::restore(mixed, data.get(), length) && mixed.get(1) && !mixed.get(1)->support &&
            mixed.get(10) && mixed.get(10)->support && mixed.get(10)->support->lastOnGround.z == 9 &&
            mixed.get(10)->support->groundPlane == 0, "support lost or assigned to legacy slot");
        loader.close(services, api);
        saved.abilities.emplace();
        auto& dash = saved.abilities->dash.emplace();
        dash.token = 7;
        dash.maximum = 100;
        dash.pips = 2;
        dash.pause = 1999920;
        dash.remaining = 1799920;
        dash.fromEmpty = 1;
        dash.gainDisabled = 1;
        dash.next = 110000;
        saved.abilities->punch = BloodPunchSnapshot{9, .5f, false, 5000};
        saved.abilities->crucible = CrucibleSnapshot{11, 2, 3, 3, 3};
        PlayerStateSession old;
        check(old.store(10, saved) && Transfer::save(old, data.get(), maxTransferBytes, &length) &&
            data[0] == 4, "dash gain lock handoff");
        // In the last slot of a v4 session the trailing byte is the gain lock.
        // Removing it produces the v3 data emitted by development revision 8.
        data[0] = 3;
        PlayerStateSession imported;
        check(Transfer::restore(imported, data.get(), length - 1) && imported.get(10) &&
            imported.get(10)->abilities->dash->gainDisabled == 1, "v3 lost dash cooldown lock");
        data[0] = 4;
        data[length - 1] = 2;
        PlayerStateSession invalid;
        check(!Transfer::restore(invalid, data.get(), length), "nonbinary dash lock accepted");
        check(source.store(5, saved) && Transfer::save(source, data.get(), maxTransferBytes, &length) &&
            data[0] == 4, "mixed v4 handoff");
        activate(root, two, 8);
        loader.refresh(services, 8000);
        check(loader.revision() == two.revision, "fresh v4 candidate");
        check(!resolve(two).copyIn(data.get(), length - 1), "truncated ability handoff accepted");
        check(resolve(two).copyIn(data.get(), length) && resolve(two).copyOut(data.get(), maxTransferBytes, &length),
            "candidate cannot preserve abilities");
        PlayerStateSession withAbilities;
        check(Transfer::restore(withAbilities, data.get(), length) && withAbilities.get(1) &&
            !withAbilities.get(1)->abilities && withAbilities.get(10) && !withAbilities.get(10)->abilities &&
            withAbilities.get(5) && withAbilities.get(5)->abilities, "mixed slot generation lost");
        const auto& a = *withAbilities.get(5)->abilities;
        check(a.dash && a.dash->remaining == 1799920 && a.dash->fromEmpty == 1 && a.dash->gainDisabled == 1 && a.dash->next == 110000 &&
            a.punch && a.punch->charge == .5f && a.crucible && a.crucible->current == 2, "ability handoff changed");
        loader.close(services, api);
        auto& phase = saved.handPhase.emplace();
        phase.sampled = saved.tick;
        phase.node = 137;
        phase.previous = 140;
        phase.held = 9;
        phase.pathIndex = 1;
        phase.pathSize = 4;
        phase.start = saved.tick - 20000;
        phase.handsEvents.cursor = 3;
        phase.itemEvents.ignoreEventTime = 1;
        check(source.store(10, saved) && Transfer::save(source, data.get(), maxTransferBytes, &length) &&
            data[0] == 5, "phase omitted after earlier v4 slot");
        activate(root, two, 9);
        loader.refresh(services, 9000);
        check(loader.revision() == two.revision, "fresh v5 candidate");
        check(!resolve(two).copyIn(data.get(), length - 1), "truncated hand phase accepted");
        data[length - 1] = 2;
        check(!resolve(two).copyIn(data.get(), length), "nonbinary event flag accepted");
        data[length - 1] = 1;
        check(resolve(two).copyIn(data.get(), length) && resolve(two).copyOut(data.get(), maxTransferBytes, &length),
            "candidate cannot preserve phase");
        PlayerStateSession resumed;
        check(Transfer::restore(resumed, data.get(), length) && resumed.get(5) && !resumed.get(5)->handPhase &&
            resumed.get(10) && resumed.get(10)->handPhase &&
            resumed.get(10)->handPhase->describe() == phase.describe(), "phase moved or changed");
        loader.close(services, api);
        auto& clips = phase.clips.emplace();
        clips.blending = 1;
        clips.leaves.push_back({8, "down", 100, 999960, .84f, {1, 1, 1}, -1, 1, 12, 16, 30, 0, 9});
        clips.leaves.push_back({24, "up", 99000, 999960, .12f, {1, 1, 1}, -1, 1, 0, 36, 30, 0, 10});
        check(source.store(9, saved) && Transfer::save(source, data.get(), maxTransferBytes, &length) &&
            data[0] == 6, "clip format");
        activate(root, two, 10);
        loader.refresh(services, 10000);
        check(loader.revision() == two.revision && !resolve(two).copyIn(data.get(), length - 1),
            "truncated clip handoff accepted");
        check(resolve(two).copyIn(data.get(), length) && resolve(two).copyOut(data.get(), maxTransferBytes, &length),
            "candidate cannot preserve clips");
        PlayerStateSession withClips;
        check(Transfer::restore(withClips, data.get(), length) && withClips.get(9) && withClips.get(9)->handPhase &&
            withClips.get(9)->handPhase->describe() == phase.describe() && withClips.get(10) &&
            withClips.get(10)->handPhase && !withClips.get(10)->handPhase->clips, "wrong slot clip data");
        const auto& up = withClips.get(9)->handPhase->clips->leaves[1];
        check(up.name == "up" && up.path == 24 && up.counter == 10 && up.scales[1] == 1 &&
            up.start == 99000 && up.fps == 30 && up.frames == 36 && up.weight == .12f, "changed clip");
        loader.close(services, api);
        // Revision 16 exports clips without any selection field. A real update
        // must preserve that format until a selection is actually captured.
        if (one.revision == 16) {
            activate(root, one, 11);
            loader.refresh(services, 11000);
            check(loader.revision() == one.revision && resolve(one).copyIn(data.get(), length), "v6 source import");
            activate(root, two, 12);
            loader.refresh(services, 12000);
            check(loader.revision() == two.revision && resolve(two).copyOut(data.get(), maxTransferBytes, &length) &&
                data[0] == 6, "v6 upgrade changed schema");
            PlayerStateSession upgraded;
            check(Transfer::restore(upgraded, data.get(), length) && upgraded.get(9) && !upgraded.get(9)->selection &&
                upgraded.get(9)->handPhase && upgraded.get(9)->handPhase->describe() == phase.describe(),
                "legacy clip or selection changed");
            loader.close(services, api);
        }
        saved.selection = player11::WeaponSelection{9, 17};
        check(source.store(10, saved) && Transfer::save(source, data.get(), maxTransferBytes, &length) &&
            data[0] == 7, "selection lost after earlier clip slot");
        auto noPrevious = *source.get(1);
        noPrevious.selection = player11::WeaponSelection{17, 0};
        check(source.store(2, noPrevious) && Transfer::save(source, data.get(), maxTransferBytes, &length) &&
            data[0] == 7, "selection without phase lost");
        activate(root, two, 13);
        loader.refresh(services, 13000);
        check(loader.revision() == two.revision && !resolve(two).copyIn(data.get(), length - 1),
            "truncated selection accepted");
        // Slot 10 ends with the presence flag and two uint32_t item tokens.
        auto* selection = data.get() + length - 2 * sizeof(uint32_t);
        selection[-1] = 2;
        check(!resolve(two).copyIn(data.get(), length), "invalid selection flag accepted");
        selection[-1] = 1;
        std::memset(selection, 0, sizeof(uint32_t));
        check(!resolve(two).copyIn(data.get(), length), "missing primary accepted");
        std::memcpy(selection, &saved.selection->previous, sizeof(uint32_t));
        check(!resolve(two).copyIn(data.get(), length), "duplicate selection accepted");
        std::memcpy(selection, &saved.selection->primary, sizeof(uint32_t));
        check(resolve(two).copyIn(data.get(), length), "candidate cannot import selection");
        if (one.revision == 16) {
            activate(root, one, 14);
            loader.refresh(services, 14000);
            check(loader.revision() == two.revision, "rollback discarded selection");
        }
        check(resolve(two).copyOut(data.get(), maxTransferBytes, &length) && data[0] == 7,
            "candidate cannot export selection");
        PlayerStateSession selected;
        check(Transfer::restore(selected, data.get(), length) && selected.get(1) && !selected.get(1)->selection &&
            selected.get(2) && selected.get(2)->selection && !selected.get(2)->handPhase &&
            selected.get(2)->selection->primary == 17 && selected.get(2)->selection->previous == 0 &&
            selected.get(9) && !selected.get(9)->selection && selected.get(9)->handPhase &&
            selected.get(9)->handPhase->describe() == phase.describe() && selected.get(10) &&
            selected.get(10)->selection && selected.get(10)->selection->primary == 9 &&
            selected.get(10)->selection->previous == 17, "selection moved or changed");
        loader.close(services, api);
        // The last occupied slot ends with its new optional world field.
        // Locate it using the actual size of the v7 payload.
        auto worldOffset = length;
        for (unsigned i = 1; i <= 10; ++i) if (selected.get(i)) ++worldOffset;
        saved.world = sampleWorld(saved.tick, 10);
        check(selected.store(10, saved) && Transfer::save(selected, data.get(), maxTransferBytes, &length) &&
            data[0] == 8 && length > worldOffset + 25, "world lost after earlier selection");
        activate(root, two, 15);
        loader.refresh(services, 15000);
        check(loader.revision() == two.revision, "fresh v8 candidate");
        auto* header = data.get() + worldOffset;
        header[0] ^= 1;
        check(!resolve(two).copyIn(data.get(), length), "world from a different tick accepted");
        header[0] ^= 1;
        auto rejectValue = [&](unsigned char* destination, uint32_t value, const char* message) {
            uint32_t original = 0;
            std::memcpy(&original, destination, sizeof(original));
            std::memcpy(destination, &value, sizeof(value));
            check(!resolve(two).copyIn(data.get(), length), message);
            std::memcpy(destination, &original, sizeof(original));
        };
        rejectValue(header + 8, 32769, "invalid world capacity accepted");
        const uint32_t entities = 6806;
        const uint32_t details = 250;
        rejectValue(header + 12, saved.world->capacity + 1, "invalid entity count accepted");
        rejectValue(header + 16, entities + 1, "invalid detail count accepted");
        std::memset(header + 20, 0, 2);
        check(!resolve(two).copyIn(data.get(), length), "empty world run accepted");
        header[21] = 0xff;
        header[22] = 0x7f;
        check(!resolve(two).copyIn(data.get(), length), "world run beyond column accepted");
        std::memset(header + 20, 0xff, 5);
        check(!resolve(two).copyIn(data.get(), length), "overflowing world value accepted");
        // A legacy slot in the middle must neither inherit nor discard a frame.
        for (unsigned i = 1; i < 10; ++i) {
            if (i == 5) continue;
            auto state = selected.get(i) ? *selected.get(i) : noPrevious;
            state.world = sampleWorld(state.tick, i);
            check(selected.store(i, state), "mixed world slot");
        }
        check(Transfer::save(selected, data.get(), maxTransferBytes, &length) && data[0] == 8,
            "mixed worlds exceed host handoff");
        uint32_t shortLength = 0;
        auto shortBuffer = std::make_unique<unsigned char[]>(length - 1);
        check(!Transfer::save(selected, shortBuffer.get(), length - 1, &shortLength) &&
            !resolve(two).copyIn(data.get(), length - 1), "truncated world handoff accepted");
        check(resolve(two).copyIn(data.get(), length) && resolve(two).copyOut(data.get(), maxTransferBytes, &length) &&
            data[0] == 8, "candidate cannot preserve world");
        PlayerStateSession withWorld;
        check(Transfer::restore(withWorld, data.get(), length) && withWorld.get(5) &&
            withWorld.get(5)->abilities && !withWorld.get(5)->world && withWorld.get(10) &&
            withWorld.get(10)->selection && withWorld.get(10)->handPhase, "world changed legacy slot");
        for (unsigned i = 1; i <= 10; ++i) {
            if (i == 5) continue;
            const auto* state = withWorld.get(i);
            const auto& expected = *selected.get(i)->world;
            check(state && state->world && state->actorAnimations.empty() && state->world->capacity == expected.capacity &&
                state->world->tick == expected.tick && state->world->entities.size() == entities &&
                state->world->details.size() == details, "lost world records");
            auto diff = player11::compareWorld(expected, *state->world);
            check(!diff.missing && !diff.added && !diff.replaced && !diff.activity && !diff.changed,
                "changed world records");
        }
        loader.close(services, api);
        constexpr uint64_t actorRevision = 30;
        if (two.revision >= actorRevision) {
            // Only slot 10 has animations. Each preceding slot adds one empty count to v8.
            const auto countOffset = length + 9 * sizeof(uint32_t);
            addActorAnimations(saved);
            check(withWorld.store(10, saved) && Transfer::save(withWorld, data.get(), maxTransferBytes, &length) &&
                data[0] == 9 && length > countOffset + 2 * sizeof(uint32_t), "animations lost after earlier world");
            auto unpaired = saved;
            unpaired.actorAnimations.front().sync.pop_back();
            check(!withWorld.store(10, unpaired), "missing clip sync accepted");
            activate(root, two, 16);
            loader.refresh(services, 16000);
            check(loader.revision() == two.revision, "fresh v9 candidate");
            auto* count = data.get() + countOffset;
            rejectValue(count, 129, "invalid actor animation count accepted");
            rejectValue(count + sizeof(uint32_t), saved.world->details.at(1).index, "non-actor animation accepted");
            check(!resolve(two).copyIn(data.get(), length - 1), "truncated clip sync accepted");
            check(resolve(two).copyIn(data.get(), length), "candidate cannot import actor animations");
            activate(root, one, 17);
            loader.refresh(services, 17000);
            const auto& expected = one.revision >= actorRevision ? one : two;
            check(loader.revision() == expected.revision, "rollback discarded actor animations");
            check(resolve(expected).copyOut(data.get(), maxTransferBytes, &length) && data[0] == 9,
                "candidate cannot export actor animations");
            PlayerStateSession resumedActors;
            check(Transfer::restore(resumedActors, data.get(), length) && resumedActors.get(1) &&
                resumedActors.get(1)->actorAnimations.empty() && resumedActors.get(5) &&
                !resumedActors.get(5)->world && resumedActors.get(5)->actorAnimations.empty() &&
                resumedActors.get(10) && resumedActors.get(10)->actorAnimations.size() == 2,
                "actor animations moved to another slot");
            const auto& actors = resumedActors.get(10)->actorAnimations;
            const auto& actor = actors.front();
            check(actor.index == saved.actorAnimations.front().index && actor.node == 35 && actor.previous == 31 &&
                actor.start == 75000 && actor.updated == 99900 && actor.pending == 1 && actor.events.cursor == 4 &&
                actor.events.processed == 99500 && actor.events.built == 99700 && actor.events.local == 1 &&
                actor.clips.blending && actor.clips.leaves.size() == 2 && actor.clips.leaves[1].name == "run" &&
                actor.clips.leaves[1].weight == .75f && actor.sync.size() == 2 && actor.sync[0].data == -1 &&
                actor.sync[1].data == 12 && actor.sync[1].group == 1 && actor.sync[1].flags == 1 &&
                actors.back().index == saved.actorAnimations.back().index && actors.back().node == 51 &&
                actors.back().sync.size() == 1, "actor timeline or clip sync changed");
            loader.close(services, api);
            if (two.revision >= 31) {
                auto& charge = saved.blade.emplace();
                charge.token = saved.handPhase->held;
                charge.nominal = 1999920;
                charge.mode = 1;
                charge.state = 2;
                charge.start = 50000;
                charge.duration = 50000;
                charge.percent = .025f;
                charge.values = {800.667f, 16.6667f, 1.66667f, 1, .333333f, .333333f, .333333f, .292038f, 1, 0};
                if (two.revision == 31) charge.values = {.1f, .6f, .9f};
                charge.model = saved.handPhase->clips;
                check(resumedActors.store(10, saved) &&
                    Transfer::save(resumedActors, data.get(), maxTransferBytes, &length) && data[0] == 10,
                    "charge omitted after earlier slots");
                activate(root, two, 18);
                loader.refresh(services, 18000);
                check(loader.revision() == two.revision && !resolve(two).copyIn(data.get(), length - 1) &&
                    resolve(two).copyIn(data.get(), length), "charge import or truncation");
                activate(root, one, 19);
                loader.refresh(services, 19000);
                // Revision 31 rejects event parameters outside [0,1].
                const auto& kept = one.revision >= (two.revision == 31 ? 31u : 32u) ? one : two;
                check(loader.revision() == kept.revision &&
                    resolve(kept).copyOut(data.get(), maxTransferBytes, &length) && data[0] == 10,
                    "rollback discarded charge");
                PlayerStateSession resumed;
                check(Transfer::restore(resumed, data.get(), length) && resumed.get(1) && !resumed.get(1)->blade &&
                    resumed.get(10) && resumed.get(10)->actorAnimations.size() == 2 && resumed.get(10)->blade,
                    "charge moved to another slot");
                const auto& result = *resumed.get(10)->blade;
                check(result.token == charge.token && result.percent == charge.percent &&
                    result.start == charge.start && result.nominal == charge.nominal &&
                    result.values == charge.values && result.model && result.model->leaves.size() == 2,
                    "changed charge or model");
                loader.close(services, api);
                if (two.revision >= 38) {
                    auto& h = *saved.handPhase;
                    auto& r = h.route.emplace();
                    r.nodes = {h.previous, h.node, 11, 140};
                    r.index = h.pathIndex;
                    r.events.push_back({2, 6, 17, -1, -1, 525, 1});
                    h.itemClips = h.clips;
                    auto& ar = saved.actorAnimations[0].route.emplace();
                    ar.events.push_back({0, 1, 2, -1, -1, 514, 1});
                    saved.events.emplace().entries.push_back({10, 123, player11::QueuedEvent::unbound, 5, 0});
                    check(resumed.store(10, saved) &&
                        Transfer::save(resumed, data.get(), maxTransferBytes, &length) && data[0] == 11,
                        "timeline lost behind older slots");
                    auto mismatch = saved;
                    mismatch.handPhase->route->nodes[r.index] = 50;
                    check(!resumed.store(10, mismatch), "foreign route accepted");
                    mismatch = saved;
                    mismatch.actorAnimations[0].route->events[0].slot = 1;
                    check(!resumed.store(10, mismatch), "wrong pending actor event");
                    activate(root, two, 20);
                    loader.refresh(services, 20000);
                    check(loader.revision() == two.revision && !resolve(two).copyIn(data.get(), length - 1) &&
                        resolve(two).copyIn(data.get(), length), "timeline import or truncation");
                    activate(root, one, 21);
                    loader.refresh(services, 21000);
                    const auto& loaded = one.revision >= 38 ? one : two;
                    check(loader.revision() == loaded.revision &&
                        resolve(loaded).copyOut(data.get(), maxTransferBytes, &length) && data[0] == 11,
                        "timeline lost on rollback");
                    PlayerStateSession restored;
                    check(Transfer::restore(restored, data.get(), length) && restored.get(10) &&
                        restored.get(10)->events && restored.get(10)->events->entries.size() == 1 &&
                        restored.get(10)->events->entries.front().remaining == 123 && restored.get(10)->handPhase &&
                        restored.get(10)->handPhase->route && *restored.get(10)->handPhase->route == r &&
                        restored.get(10)->handPhase->itemClips && restored.get(10)->actorAnimations.size() == 2 &&
                        restored.get(10)->actorAnimations[0].route && *restored.get(10)->actorAnimations[0].route == ar &&
                        !restored.get(10)->actorAnimations[1].route && restored.get(1) && !restored.get(1)->events,
                        "mixed timeline changed");
                    loader.close(services, api);
                    if (two.revision >= 39) {
                        using player11::HeldActions;
                        check(!restored.get(1)->held && !restored.get(10)->held, "legacy input invented");
                        auto inputSlot = *restored.get(10);
                        inputSlot.held = HeldActions{HeldActions::mod | HeldActions::forward};
                        check(restored.store(2, saved) && restored.store(10, inputSlot) &&
                            Transfer::save(restored, data.get(), maxTransferBytes, &length) && data[0] == 12,
                            "input after timeline lost");
                        activate(root, two, 22);
                        loader.refresh(services, 22000);
                        check(loader.revision() == two.revision && !resolve(two).copyIn(data.get(), length - 1) &&
                            resolve(two).copyIn(data.get(), length), "input import or truncation");
                        // Keep a reference to model an adapter whose executable code
                        // remains available even after its session has been retired.
                        HMODULE retained = nullptr;
                        if (two.revision >= 40 && one.revision >= 39)
                            check(GetModuleHandleExW(0, moduleName(two.digest).c_str(), &retained) != FALSE,
                                "retain input code");
                        activate(root, one, 23);
                        loader.refresh(services, 23000);
                        const auto& compatible = one.revision >= 39 ? one : two;
                        PlayerStateSession withInput;
                        check(loader.revision() == compatible.revision &&
                            resolve(compatible).copyOut(data.get(), maxTransferBytes, &length) && data[0] == 12 &&
                            Transfer::restore(withInput, data.get(), length) && withInput.get(10)->held &&
                            withInput.get(10)->held->buttons == inputSlot.held->buttons && !withInput.get(1)->held &&
                            withInput.get(2)->events && !withInput.input.enabled(), "input rollback or stale hold");
                        if (retained) {
                            activate(root, two, 24);
                            loader.refresh(services, 24000);
                            check(loader.revision() == two.revision &&
                                resolve(two).copyOut(data.get(), maxTransferBytes, &length) && data[0] == 12,
                                "could not re-enter resident build");
                            FreeLibrary(retained);
                        }
                        loader.close(services, api);
                        if (two.revision >= 49) {
                            checkActionDeadlines(root, loader, one, two, withInput, data.get(), length);
                            loader.close(services, api);
                            if (two.revision >= 54) {
                                checkModuleActions(root, loader, one, two, withInput, data.get(), length);
                                if (two.revision >= quickRevision) {
                                    checkQuickActions(root, loader, one, two, data.get(), length);
                                }
                                if (two.revision >= poseRevision) {
                                    checkTemporaryPoses(root, loader, one, two, data.get(), length);
                                }
                                if (two.revision >= attackRevision) {
                                    checkContinuingAttack(root, loader, one, two, data.get(), length);
                                }
                                if (two.revision >= graphTailRevision) {
                                    checkGraphTail(root, loader, one, two, data.get(), length);
                                }
                                if (two.revision >= loopPrefixRevision) {
                                    checkLoopPrefix(root, loader, one, two, data.get(), length);
                                    if (two.revision >= syncFrameRevision)
                                        checkSyncFrame(root, loader, one, two, data.get(), length);
                                    if (two.revision >= syncTrackRevision)
                                        checkSyncTracks(root, loader, one, two, data.get(), length);
                                    if (two.revision >= syncEntryRevision)
                                        checkSyncEntry(root, loader, one, two, data.get(), length);
                                    if (two.revision >= traversalRevision)
                                        checkTraversal(root, loader, one, two, data.get(), length);
                                }
                                loader.close(services, api);
                            }
                        }
                    }
                }
            }
        }
        printf("PASS: real module load, signatures, hashes, mixed v1-v%u slots, animation, selection, "
            "nine worlds (%u bytes), rollback and shutdown.\n", unsigned(data[0]), length);
        return 0;
    } catch (const std::exception& e) {
        fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
