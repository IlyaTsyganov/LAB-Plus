#pragma once

#include "../src/player_state_traversal_entry.h"
#include "../src/player_state_traversal_motion.h"
#include "../src/player_state_report.h"
#include "../dev/state_transfer.h"
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace traversal_fixture {
template<class Check>
void poseWindowChecks(Check check) {
    using player11::traversal::PoseWindow;
    constexpr int64_t placement = 1000000, anchor = placement + 90000;
    player11::PlaybackWindow resources{2, 0, placement, placement, 456};
    PoseWindow pose{{2, 0, anchor, anchor, resources.operation}, 900000, 123};
    std::vector<std::string> events;
    auto emit = [&](unsigned step, const char* reason) {
        events.push_back(std::to_string(step) + (reason ? reason : "read"));
        check(pose.frames.anchor == anchor && pose.frames.operation == 456 &&
            pose.source == 900000 && pose.revision == 123, "lost traversal observation identity");
    };
    for (int step = 0; step <= 12; ++step) {
        const auto tick = anchor + step * 4000;
        pose.observe(tick, nullptr, emit);
        pose.observe(tick, nullptr, emit);
    }
    check(events == std::vector<std::string>{"1read", "10read"} && !pose.active() &&
        resources.anchor == placement, "pose checks must follow the seek, not placement or repeated callbacks");
    events.clear();
    pose = {{2, 0, anchor, anchor, resources.operation}, 900000, 123};
    pose.observe(anchor + 4000, "superseded", emit);
    pose.observe(anchor + 8000, nullptr, emit);
    check(events == std::vector<std::string>{"1superseded", "10superseded"} && !pose.active(),
        "interrupted observations must stay missing");
    events.clear();
    pose = {{2, 0, anchor, anchor, resources.operation}, 900000, 123};
    pose.observe(anchor + 4000, nullptr, emit);
    pose.observe(anchor, nullptr, emit);
    check(events == std::vector<std::string>{"1read", "10clock"} && !pose.active(),
        "a regressing clock must retire the remaining observation only");
}

struct Memory {
    std::map<uintptr_t, uint64_t> cells;
    template<class T>
    bool get(uintptr_t address, T& out) const {
        auto it = cells.find(address);
        if (it == cells.end()) return false;
        static_assert(sizeof(T) <= sizeof(uint64_t));
        std::memcpy(&out, &it->second, sizeof(T));
        return true;
    }
    bool get(uintptr_t address, Vec3& out) const {
        return get(address, out.x) && get(address + 4, out.y) && get(address + 8, out.z);
    }
};

template<class Check>
void gripMotionChecks(Check check) {
    using namespace player11;
    using namespace player11::traversal;
    constexpr uintptr_t base = 0x140000000ull, map = 0x10000, player = 0x40000;
    constexpr uintptr_t p = player + physics, hk = 0xa0000, world = 0xe0000;
    constexpr uintptr_t rows = 0x110000, record = rows + 0xb0, vt = base + playerPhysicsTable;
    constexpr uint32_t id = 0x03000001;
    Memory mem;
    auto& cells = mem.cells;
    cells = {
        {player + 0x1d0, p}, {p, vt}, {p + 0x14, 5}, {p + 0x70, map}, {p + 0x150, 0}, {p + 0x155, 0},
        {vt + 0x40, base + setPlayerOrigin}, {vt + 0x770, base + 0xa47730}, {vt + 0x6f0, base + 0xa41960},
        {player + motion + 0x90, 6}, {p + 0x80, hk}, {hk + 0x21018, map}, {p + 0x88, id},
        {hk + 0x21020, world}, {world + 0x8b8, 0}, {world + 0x908, 0}, {world + 0x28, rows},
        {world + 0x30, 2}, {record + 0x44, 1}, {record + 0x70, id}, {record + 0x78, 4}
    };
    for (auto off : {0, 4, 8}) {
        cells[record + 0x30 + off] = cells[p + 0xb0 + off] = 0;
        cells[player + motion + 12 + off] = cells[player + motion + 24 + off] = 0;
    }
    ActorBody body;
    auto read = [&] { return readGripBody(mem, base, map, player, body); };
    check(read() && body.record == record && body.id == id, "read the current player physics generation");
    for (auto at : {vt + 0x40, vt + 0x770, vt + 0x6f0, p + 0x150, p + 0x155, hk + 0x21018,
            player + motion + 0x90, record + 0x70, world + 0x8b8, world + 0x908}) {
        ++cells[at];
        check(!read(), "reject changed attachment, dispatch, mode, owner or generation");
        --cells[at];
    }
    cells[record + 0x30] = 0x3f800000;
    check(!read(), "repositioning waits for prior body motion");
    check(gripQueueRoom({1, 1, 1936, 2048}) && !gripQueueRoom({1, 1, 1952, 2048}) &&
        !gripQueueRoom({1, 1, -16, 2048}), "room for transform and velocity, no allocation");
}
}

inline void traversalChecks() {
    using namespace player11::traversal;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    traversal_fixture::poseWindowChecks(check);
    traversal_fixture::gripMotionChecks(check);
    constexpr uintptr_t player = 0x100000, machine = 0x200000;
    traversal_fixture::Memory mem;
    auto& cells = mem.cells;
    const auto bar = player + owners[Bar].offset;
    cells[bar + 16] = 1;
    cells[bar + 24] = player;
    cells[bar + 32] = player + manager;
    cells[bar + owners[Bar].state] = machine;
    cells[machine] = 0;
    cells[machine + owners[Bar].link] = bar;
    cells[machine + 8] = 1;
    cells[machine + 12] = 1;
    cells[machine + 16] = 0;
    cells[machine + 20] = UINT32_MAX;
    std::optional<Phase> phaseValue;
    check(phase(mem, player, Bar, phaseValue) && !phaseValue, "bar query is not a swing");
    cells[machine + 12] = 3;
    player11::StateObservation<traversal_fixture::Memory> observed{mem, {}};
    check(phase(observed, player, Bar, phaseValue) && phaseValue && phaseValue->state == 3 &&
        observed.unchanged(), "read the active state of a bound machine");
    cells[machine + 8] = 4;
    check(!observed.unchanged(), "transition changed during sampling");
    cells[machine] = 1;
    check(!phase(mem, player, Bar, phaseValue), "do not sample during a flush");
    cells[machine] = 0;
    cells[machine + owners[Bar].link] = bar + 8;
    check(!phase(mem, player, Bar, phaseValue), "reject foreign machine");
    const auto wall = player + owners[WallGrab].offset;
    cells[wall + 16] = 1;
    cells[wall + 24] = cells[wall + 32] = cells[wall + owners[WallGrab].state] = 0;
    check(phase(mem, player, WallGrab, phaseValue) && !phaseValue, "unused inline alternative");
    cells[wall + owners[WallGrab].state] = 1;
    check(!phase(mem, player, WallGrab, phaseValue), "unbound active grab");

    PlayerState s;
    s.life.level = {1, 2, "game/sp/test"};
    s.life.player = 3;
    s.life.record = 4;
    s.life.campaignSlot = "practice";
    s.tick = 1000000;
    s.health = s.maxHealth = 100;
    PlayerStateSession slots;
    check(slots.store(1, s), "ordinary slot");
    auto& f = s.traversal.emplace();
    check(!s.valid(), "empty active set");
    f.phases[Bar] = Phase{3, 3, 3, -1};
    f.bar.origin = {1, 2, 3};
    f.bar.trigger = 100;
    f.bar.serial = s.tick - 100000;
    f.bar.next = s.tick + 250000;
    f.body.emplace().node = 10;
    auto& leaf = f.body->clips.emplace().leaves.emplace_back();
    leaf.path = 1;
    leaf.name = "body";
    leaf.rate = leaf.weight = 1;
    leaf.frames = leaf.fps = 30;
    check(!f.body->clips->valid(s.tick) && s.valid(), "unevaluated body clock is observation only");
    auto live = s;
    live.tick += 50000;
    auto& now = *live.traversal;
    now.bar.next += 50000;
    now.bar.serial += 50000;
    now.body->start += 50000;
    now.body->updated += 50000;
    auto diff = [&] { return player11::loss::traversalDifference(s, live, live.tick); };
    check(diff().find("time=match") != std::string::npos, "clock rebased once");
    ++now.bar.next;
    ++now.bar.trigger;
    check(diff().find("diff.trigger") != std::string::npos &&
        diff().find("diff.barNext") != std::string::npos, "separate owner and one tick drift");
    History history;
    Approach a;
    a.origin = s.origin;
    a.tick = f.bar.serial - 15000;
    a.velocity.z = -3;
    a.forward = true;
    history.observe(2, 3, 5, a);
    a.tick += 10000;
    history.observe(2, 3, 5, a);
    const auto picked = history.find(f, s.tick, s.origin, 2, 3, 5);
    check(picked && picked->tick == a.tick && !history.find(f, s.tick, s.origin, 2, 3, 6) &&
        !history.find(f, s.tick, {0, 0, 2}, 2, 3, 5), "approach lifetime or location");
    auto entry = s;
    entry.traversal->approach = picked;
    check(entry.valid() && !entry.traversal->useApproach(), "trigger owns the intersection");
    auto ledge = entry;
    ledge.traversal.emplace().phases[Ledge] = Phase{1, 1};
    ledge.traversal->ledge.serial = f.bar.serial;
    ledge.traversal->approach = picked;
    check(ledge.valid() && ledge.traversal->useApproach(), "airborne entry");
    picked->place(entry);
    check(entry.velocity.z == -3 && s.velocity.z == 0, "immutable source");
    entry.traversal->approach->tick = f.bar.serial;
    check(!entry.valid(), "entry must precede owner");
    entry.traversal->approach = picked;
    a.tick = f.bar.serial - 60000;
    history.observe(2, 3, 5, a);
    check(!history.find(f, s.tick, s.origin, 2, 3, 5), "reversed timeline");
    f.phases[Climb] = Phase{7, 6, 7, -1};
    check(!f.accepts(*picked, s.tick, s.origin), "ambiguous takeover");
    f.phases[Ledge] = Phase{1, 1};
    f.phases[Spring] = Phase{3, 2};
    f.phases[Gravity] = Phase{2, 1};
    f.phases[WallGrab] = Phase{2};
    check(s.valid() && slots.store(3, s), "multiple owners");
    f.climb.speed = std::numeric_limits<float>::quiet_NaN();
    check(!s.valid(), "invalid motion");
    f.climb.speed = 0;
    f.phases[Climb]->state = 10;
    check(!s.valid(), "enum sentinel");
    using devStates::Transfer;
    std::vector<unsigned char> bytes(65536);
    uint32_t length = 0;
    check(Transfer::save(slots, bytes.data(), uint32_t(bytes.size()), &length) && bytes[0] == 23,
        "traversal schema");
    PlayerStateSession decoded;
    check(Transfer::restore(decoded, bytes.data(), length) && decoded.get(1) && !decoded.get(1)->traversal &&
        decoded.get(3) && decoded.get(3)->traversal && decoded.get(3)->traversal->mask() == 63 &&
        decoded.get(3)->traversal->bar.trigger == 100 && decoded.get(3)->traversal->body->clips,
        "mixed movement transfer");
    PlayerStateSession empty;
    check(!Transfer::restore(empty, bytes.data(), length - 1) && !empty.active(), "truncated movement slot");
    check(slots.store(2, entry) && Transfer::save(slots, bytes.data(), uint32_t(bytes.size()), &length) &&
        bytes[0] == 24 && Transfer::restore(empty, bytes.data(), length) && empty.get(2) &&
        empty.get(2)->traversal && empty.get(2)->traversal->approach && empty.get(2)->traversal->approach->forward &&
        empty.get(2)->traversal->approach->velocity.z == -3, "v24 retains airborne approach");
    {
        auto slot = ledge;
        auto& grab = *slot.traversal;
        grab.contact.emplace();
        grab.aligned.emplace().start = grab.ledge.serial;
        slot.origin = {0, 0, -.125f};
        placeContact(grab, slot);
        check(slot.origin.z == -.125f && slot.velocity.z == 0, "avoid an extra step on the ledge");
        check(activationAxis(grab, {}, 0, 1) == player11::HeldActions::forward &&
            !activationAxis(grab, {}, 3, 5) && !activationAxis(grab, grab.phases[Ledge], 1, 2),
            "contact intent ends on controller takeover");
    }
    check(!f.releaseKind() && !enterable(*entry.traversal), "multiple owners or missing channel");
    auto& trigger = *entry.traversal;
    auto& channel = trigger.aligned.emplace();
    channel.spawn = 17;
    channel.start = trigger.bar.serial;
    channel.alias = 19;
    channel.leaves.push_back({1, "motion", channel.start, 999960, 1, {1, 1, 1}, -1, 1, 3, 25, 30, 0, 3});
    trigger.contact.emplace().wait = trigger.bar.serial + 1000000;
    check(enterable(trigger) && trigger.releaseKind() == Bar && entry.valid(), "trigger entry");
    {
        Resume waiting{4, 1000000};
        auto falling = trigger.approach->origin;
        falling.z -= .1f;
        auto allow = [&] { return retryContact(trigger, waiting, 1100000, falling, {0, 0, -2}); };
        check(!retryContact(trigger, waiting, 1041999, falling, {0, 0, -2}) &&
            retryContact(trigger, waiting, 1042000, falling, {0, 0, -2}) &&
            allow() && !retryContact(trigger, waiting, 1200000, falling, {0, 0, -2}) &&
            !retryContact(trigger, waiting, 1100000, falling, {0, 0, 1}), "retry only the missed downward sweep");
        waiting.retried = true;
        check(!allow(), "a missed bar has only one retry");
        waiting.retried = false;
        waiting.hadContact = true;
        check(!allow(), "never retry after a confirmed contact");
        auto different = trigger;
        ++different.bar.trigger;
        check(stationaryGrip(trigger, trigger, {}, {0, 0, .025f}) &&
            !stationaryGrip(trigger, different, {}, {}) &&
            !stationaryGrip(trigger, trigger, {}, {0, 0, .1f}), "correct only residual error on the same trigger");
    }
    auto toward = entry;
    placeContact(trigger, toward);
    check(toward.velocity.z == 0 && entry.velocity.z == -3, "no fall through trigger");
    history.restored(trigger, 250000, 2, 3, 5);
    auto rebased = trigger;
    rebased.bar.serial += 250000;
    check(sameActivation(trigger, trigger, {}) && !sameActivation(trigger, rebased, {}) &&
        sameActivation(trigger, rebased, history.activation), "repeat load only on the rebased grab");
    {
        auto ongoing = history;
        auto attached = rebased;
        ongoing.activation.record(10, &rebased);
        ReleaseWait request;
        for (int i = 0; i < 100; ++i) {
            request.prepare(ongoing);
            check(!ongoing.activation.kind && !ongoing.recent.front().tick, "discard stale approach at request");
            auto capture = [&](bool idle) {
                return idle ? request.takeFirst() : std::nullopt;
            };
            check(!capture(false) && !capture(false), "busy checkpoint defers capture");
            const auto prior = capture(true);
            const auto& desired = i % 2 ? rebased : trigger;
            check(prior && sameActivation(desired, attached, *prior) && !capture(true),
                "one initial attempt per request, including deferred A/B loads");
            const auto before = attached.bar.serial;
            attached.bar.serial += 5000;
            ongoing.restored(desired, attached.bar.serial - desired.bar.serial, 2, 3, 5, *prior, before);
            check(sameActivation(trigger, attached, ongoing.activation) &&
                sameActivation(rebased, attached, ongoing.activation), "retain both saves on the live grab");
        }
        auto replaced = ongoing.activation;
        replaced.record(10, nullptr);
        check(!sameActivation(rebased, attached, replaced) && sameActivation(trigger, attached, replaced),
            "overwriting a slot retires only its additional stamp");
        auto fresh = ongoing;
        fresh.restored(trigger, attached.bar.serial - trigger.bar.serial, 2, 3, 5);
        check(!sameActivation(rebased, attached, fresh.activation), "no alias from before a re-entry");
        request.prepare(ongoing);
        request = {};
        check(!request.takeFirst(), "cancelled load cannot donate an activation");
        request.prepare(ongoing);
        const auto initial = request.takeFirst();
        check(initial && !initial->kind && !request.takeFirst(), "first capture without an earlier seek");
    }
    auto unrelated = rebased;
    ++unrelated.bar.serial;
    check(!sameActivation(trigger, unrelated, history.activation), "a new grab needs placement");
    auto expired = history;
    expired.observe(2, 3, 6, a);
    check(!sameActivation(trigger, rebased, expired.activation), "activation expires on respawn");
    check(nearPlacement({}, {0, 0, .03f}) && !nearPlacement({}, {.85f, .39f, .56f}) &&
        !nearPlacement({}, {0, 0, std::numeric_limits<float>::quiet_NaN()}), "require placement before seek");
    auto carried = history.find(rebased, entry.tick + 250000, entry.origin, 2, 3, 5);
    check(carried && carried->tick == trigger.approach->tick + 250000 &&
        !history.find(rebased, entry.tick + 250000, entry.origin, 2, 3, 6), "resave after bar seek");
    auto other = trigger;
    other.bar.serial += 300000;
    other.aligned->start += 300000;
    other.bar.next += 300000;
    other.contact->wait += 300000;
    player11::WindupPlan plan;
    check(appendController(plan, trigger, other, player, entry.tick, entry.tick + 250000) &&
        plan.edits.size() == 3 && plan.edits.front().after == trigger.bar.serial + 250000, "one clock delta");
    check(clocksMatch(trigger, other, 300000), "rebased bar controller");
    ++other.contact->grab.x;
    check(!clocksMatch(trigger, other, 300000), "changed grab position");
    {
        auto slot = entry;
        slot.handPhase.emplace().held = 9;
        slot.quickAction = player11::QuickAction{10, 9, 0, 0, 0, false};
        auto equipped = slot;
        check(sameEquipment(slot, equipped), "a dormant quick slot does not own the hands");
        equipped.quickAction->wants = true;
        check(!sameEquipment(slot, equipped), "pending temporary item requires normal restoration");
        equipped.quickAction->wants = false;
        equipped.quickAction->token++;
        check(!sameEquipment(slot, equipped), "another quick slot cannot inherit the activation");
        slot.selection = player11::WeaponSelection{9, 8};
        equipped = slot;
        player11::WindupPlan edits;
        check(appendActionClocks(edits, slot, equipped, 0) && edits.edits.empty(), "slot without item clocks");
        equipped.handPhase->switching = true;
        check(!sameEquipment(slot, equipped), "switch in progress");
        equipped.handPhase->switching = false;
        equipped.handPhase->queued = true;
        check(!sameEquipment(slot, equipped), "pending switch");
        equipped = slot;
        equipped.selection->previous = 7;
        check(!sameEquipment(slot, equipped), "changed previous selection");
        equipped = slot;
        equipped.selection->primary++;
        check(!sameEquipment(slot, equipped), "changed primary selection");
        equipped.selection.reset();
        check(!sameEquipment(slot, equipped), "missing live selection");

        constexpr uintptr_t item = 0x300000;
        slot.actionDeadlines = player11::ActionDeadlines{9, 61, 71, {slot.tick + 4000, -1}, slot.tick + 9000, 0};
        const auto target = slot.atTick(slot.tick + 250000);
        equipped = target;
        check(sameEquipment(slot, equipped) && appendActionClocks(edits, target, equipped, item) &&
            edits.edits.empty(), "identical rebased clocks require no writes");
        equipped.actionDeadlines->modifier++;
        check(!sameEquipment(slot, equipped) && !appendActionClocks(edits, target, equipped, item),
            "same held token with a different modifier");
        equipped = target;
        equipped.actionDeadlines->definition++;
        check(!sameEquipment(slot, equipped), "another item definition");
        equipped.actionDeadlines.reset();
        check(!sameEquipment(slot, equipped), "missing live deadlines");
        equipped.actionDeadlines = player11::ActionDeadlines{9, 61, 71, {110, 120}, 140, 130};
        check(!appendActionClocks(edits, slot, equipped, item) &&
            !appendActionClocks(edits, target, equipped, item + 1) &&
            !appendActionClocks(edits, target, equipped, UINTPTR_MAX - 7) && edits.edits.empty(),
            "reject stale tick or invalid binding before appending");
        edits.add(bar, int64_t{1}, int64_t{2});
        check(sameEquipment(slot, equipped) && appendActionClocks(edits, target, equipped, item) &&
            edits.edits.size() == 5, "one transaction for controller and held item");
        const auto& changes = edits.edits;
        check(changes[1].at == item + player11::fireDeadlineOffset && changes[1].after == equipped.tick + 4000 &&
            changes[2].at == changes[1].at + 8 && changes[2].after == -1 &&
            changes[3].at == item + player11::cooldownStartOffset && !changes[3].after &&
            changes[4].at == item + player11::chargeDeadlineOffset && changes[4].after == equipped.tick + 9000,
            "move positive deadlines once and keep both sentinels");
        traversal_fixture::Memory before;
        for (const auto& c : changes) before.cells[c.at] = uint64_t(c.before);
        const auto initial = before.cells;
        const auto& expected = *equipped.actionDeadlines;
        check(actionClocksMatch(before, item, expected, equipped.tick), "item before-image");
        auto matches = [&](const auto& c, int64_t value) { return before.cells.at(c.at) == uint64_t(value); };
        const auto result = player11::applyWindup(edits, matches, [&](const auto& c, int64_t from, int64_t to) {
            if (c.at == changes.back().at || !matches(c, from)) return false;
            before.cells.at(c.at) = uint64_t(to);
            return true;
        });
        check(result == player11::WriteResult::RolledBack && before.cells == initial,
            "late item failure rolls back controller clocks");
        ++before.cells[changes[2].at];
        check(!actionClocksMatch(before, item, expected, equipped.tick), "recheck after world scan");
    }
    auto next = trigger;
    next.aligned->leaves.front().lastEventFrame = float(aligned_detail::cursor(next.aligned->leaves.front(), entry.tick));
    check(!advanceEntry(next, 10000, entry.tick) && next.bar.serial == trigger.bar.serial &&
        next.aligned->start == next.bar.serial, "keep physical swing until the event");
    check(pendingContact(100, 500100, 101) && !pendingContact(100, 500100, 500100) &&
        !pendingContact(0, 500100, 101) && !pendingContact(102, 500100, 101) &&
        !pendingContact(100, 3000000, 101), "only a live timeout after a known contact");
    auto lip = *ledge.traversal;
    lip.aligned = next.aligned;
    lip.ledgeStamp = lip.ledge.serial = lip.aligned->start;
    check(advanceEntry(lip, 10000, entry.tick) && lip.ledge.serial == trigger.bar.serial - 10000 &&
        lip.ledgeStamp == lip.ledge.serial && lip.aligned->start == lip.ledge.serial &&
        lip.aligned->leaves.front().start == lip.ledge.serial, "all ledge clocks advance together");
    auto ready = lip;
    ready.contact.emplace();
    ready.approach.emplace().forward = true;
    ready.ledge.destination = {1, 2, 3};
    ready.ledge.align = {4, 5, 6};
    {
        auto shifted = ready;
        shifted.ledge.destination.x += .003f;
        shifted.ledge.align.z -= .007f;
        player11::WindupPlan contactPlan;
        const auto owner = player + owners[Ledge].offset;
        check(!clocksMatch(ready, shifted, 0) && clocksMatch(ready, ready, 0) &&
            appendController(contactPlan, ready, shifted, player, entry.tick, entry.tick) &&
            contactPlan.edits.size() == 2 && contactPlan.edits[0].at == owner + 0x4f0c &&
            contactPlan.edits[1].at == owner + 0x4efc, "reconcile both ledge anchors in one transaction");
        shifted.ledge.destination.x += .03f;
        player11::WindupPlan rejected;
        check(!appendController(rejected, ready, shifted, player, entry.tick, entry.tick) &&
            rejected.edits.empty(), "never move to a different ledge");
    }
    check(matchingLedge(ready, {1, 2, 3}, {4, 5, 6}) &&
        !matchingLedge(ready, {1, 2, 3.2f}, {4, 5, 6}) &&
        !matchingLedge(ready, {1, 2, 3}, {4, 5.2f, 6}) &&
        !matchingLedge(trigger, {1, 2, 3}, {4, 5, 6}), "only the same attachment can expire a wait");
    ++other.bar.trigger;
    check(!appendController(plan, trigger, other, player, entry.tick, entry.tick + 250000), "different trigger");
    other.phases[Bar]->transition = 5;
    check(!other.releaseKind(), "pending release");
    PlayerStateSession imported;
    check(slots.store(10, entry) && Transfer::save(slots, bytes.data(), uint32_t(bytes.size()), &length) &&
        bytes[0] == 26 && Transfer::restore(imported, bytes.data(), length) && imported.get(10) &&
        imported.get(10)->traversal->contact->wait == trigger.contact->wait &&
        imported.get(10)->traversal->aligned->spawn == 17, "v26 after mixed traversal slots");
    trigger.contact->found = entry.tick;
    check(!entry.valid(), "wall contact on a trigger");
    trigger.contact->found = 0;
    trigger.contact->lateral = std::numeric_limits<float>::quiet_NaN();
    check(!entry.valid(), "invalid wall input");
    Frame wallMotion;
    wallMotion.phases[Climb] = Phase{6, 6, 6, -1};
    check(wallMotion.releaseKind() == Climb, "stable wall release");
    wallMotion.contact.emplace().found = 1;
    wallMotion.contact->forward = 1;
    wallMotion.contact->lateral = -1;
    wallMotion.aligned.emplace().synced = 1;
    check(activationAxis(wallMotion, wallMotion.phases[Climb], 0, 1) ==
        (player11::HeldActions::forward | player11::HeldActions::left) &&
        !activationAxis(wallMotion, wallMotion.phases[Climb], 128, 10) &&
        !activationAxis(wallMotion, wallMotion.phases[Climb], 1, 720001), "bounded contact direction");
    auto stationary = wallMotion;
    stationary.phases[Climb] = Phase{3, 3, 3, -1};
    stationary.climb.attached = 920000;
    {
        auto shifted = stationary;
        shifted.climb.anchor.z += .009f;
        shifted.climb.view.z += .009f;
        player11::WindupPlan grip;
        check(stationaryGrip(stationary, shifted, {}, {0, 0, -.009f}) &&
            !stationaryGrip(wallMotion, wallMotion, {}, {}) && !clocksMatch(stationary, shifted, 0) &&
            appendController(grip, stationary, shifted, player, 950000, 950000) &&
            grip.edits.size() == 2, "correct the anchor and view of a static wall grip");
        shifted.climb.mover = true;
        check(!stationaryGrip(stationary, shifted, {}, {}), "no correction on moving supports");
    }
    history.restored(stationary, 300000, 2, 3, 5);
    check(history.wall.found == 300001 && !history.find(rebased, entry.tick + 250000, entry.origin, 2, 3, 5),
        "wall contact replaces an unrelated airborne approach");
    wallMotion.climb.attached = 100000;
    wallMotion.aligned->start = 450000;
    stationary.aligned->leaves.push_back({1, "entry", 920000, 999960, 1, {1,1,1}, -1, 1, 2, 6, 30, 0, 0});
    stationary.aligned->start = 920000;
    check(mountStep(wallMotion, stationary, 600000, 1000000) == 119991,
        "advance one-shot to its last tick");
    check(!restoreAttachment(wallMotion, stationary, 600000, 1000000, 900000, .3f),
        "wait for the actual contact loop");
    auto& cycle = stationary.aligned->leaves.front();
    cycle.wrap = 1;
    cycle.start = 980000;
    stationary.aligned->start = cycle.start;
    check(restoreAttachment(wallMotion, stationary, 600000, 1000000, 900000, .3f) &&
        !restoreAttachment(wallMotion, stationary, 600000, 1000000, 930000, .3f),
        "only a fresh attachment can restore movement readiness");
    ++stationary.climb.anchor.y;
    check(!restoreAttachment(wallMotion, stationary, 600000, 1000000, 900000, .3f),
        "a different anchor cannot inherit contact time");
    {
        const Resume pending{3, 900000};
        const Vec3 falling{0, 0, -.02f}, downward{0, 0, -1};
        check(retryContact(wallMotion, pending, 945000, falling, downward, 979996) &&
            !retryContact(wallMotion, pending, 945000, falling, downward, 940000) &&
            !retryContact(wallMotion, pending, 945000, falling, downward, 981000) &&
            !retryContact(wallMotion, pending, 945000, falling, {1, 0, -1}, 979996),
            "only retry the outstanding wall search during a vertical fall");
    }
    wallMotion.contact->origin.x = 9;
    check(!enterable(wallMotion), "distant search point");
    Contact extreme;
    extreme.wait = std::numeric_limits<int64_t>::max();
    check(extreme.valid(extreme.wait) && !extreme.valid(1), "contact deadline does not overflow");
    player11::IdleBinding idle;
    idle.settle(1, 100000, 90000);
    check(!idle.take(101000, false) && idle.take(114000, false) && idle.take(370000, false) &&
        !idle.take(700000, false) && !idle.slot, "transient idle mix uses a single bounded window");
    idle.settle(1, 100000, 90000);
    check(!idle.take(121000, true) && !idle.slot, "a new command cancels deferred idle");
    wallMotion.climb.mover = true;
    check(!wallMotion.releaseKind(), "no moving platform release");
    ReleaseWait wait;
    wait.wallExit = 950000;
    wait.active = wait.attempted = true;
    wait.finishRequest();
    History renewed;
    wait.prepare(renewed);
    check(!wait.active && !wait.attempted && wait.wallExit == 950000,
        "an intervening load retains the same session's last wall release");
    check(wait.reconnect(1000000, 950000, .25f) == 750009 &&
        !wait.reconnect(1000000, 955000, .25f) && !wait.reconnect(1300000, 950000, .25f) &&
        !wait.reconnect(1000000, 950000, std::numeric_limits<float>::quiet_NaN()),
        "reconnect only a release from this session and only during the delay");
    wait = {};
    uint64_t deadline = 350;
    check(!wait.begin(1, deadline, false) && !wait.active, "no pending load");
    check(wait.begin(101, deadline, true) && wait.begin(1600, deadline, true) &&
        deadline == 1601 && !wait.begin(1601, deadline, true), "one bounded deadline");
    wait = {};
    deadline = 2250;
    check(wait.begin(2001, deadline, true), "new request");
    wait.release(2420, deadline);
    check(deadline == 2670 && !wait.active, "placement budget after release");
    wait.release(2600, deadline);
    check(deadline == 2670, "never extend after placement");
}
