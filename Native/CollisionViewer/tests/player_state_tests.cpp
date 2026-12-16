#define NOMINMAX
#include "player_state_model_clock_checks.h"
#include "player_state_module_action_checks.h"
#include "player_state_perk_checks.h"
#include "../src/player_state_input.h"
#include "../src/player_state_clips.h"
#include "../src/player_state_actor_animation.h"
#include "../src/player_state_idle_apply.h"
#include "../src/player_state_blade.h"
#include "../src/player_state_charge_seek.h"
#include "../src/player_state_action_reader.h"
#include "player_state_idle_checks.h"
#include "player_state_blend_observer_checks.h"
#include "player_state_sync_checks.h"
#include "player_state_sync_event_checks.h"
#include "player_state_sync_seek_checks.h"
#include "player_state_sync_cue_checks.h"
#include "player_state_sync_cancel_checks.h"
#include "player_state_population_checks.h"
#include "player_state_traversal_checks.h"
#include "player_state_traversal_aligned_checks.h"
#include "player_state_traversal_pose_checks.h"
#include "player_state_sync_start_checks.h"
#include "player_state_sync_traversal_checks.h"
#include "player_state_sync_history_checks.h"
#include "player_state_sync_transfer_checks.h"
#include "player_state_graph_tail_checks.h"
#include "player_state_marker_history_checks.h"
#include "player_state_loop_checks.h"
#include "player_state_event_checks.h"
#include "../src/player_state_phase.h"
#include "../src/player_state_animation.h"
#include "../src/player_state_selection.h"
#include "../src/player_state_abilities.h"
#include "../src/player_state_actors.h"
#include "../src/player_state_hud.h"
#include "../src/player_state_preview.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <type_traits>
#include <memory>
#include <thread>

static void expect(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static PlayerState sample() {
    PlayerState value;
    value.life.level = {1, 2, "game/sp/test"};
    value.life.player = 3;
    value.life.record = 4;
    value.life.campaignSlot = "GAME-AUTOSAVE0";
    value.angles = {20, -179.9f, 0};
    value.velocity = {5, 6, 8};
    value.relativeVelocity = {0, 7, 8};
    value.previousVelocity = {5, 6, 8.25f};
    value.previousNonPushed = {4, 6, 8.25f};
    value.previousRelative = {4, 6, 7};
    value.playerPrevious = {5, 6, 8.24f};
    value.acceleration = {2, 0, -30};
    value.tick = 100000;
    value.lastJump = 70000;
    value.support = JumpSupport{{10, 11, 12}, 1};
    value.health = 60;
    value.maxHealth = 100;
    value.maxArmor = 50;
    value.ammo = {{"shells", 120u, 16, 0, 12}, {"fuel", 121u, 3, 0, 2}};
    value.equipment[0] = {true, 1, 30000, 170000, 200000, 0};
    return value;
}

static void rapidLoadChecks() {
    PlayerStateSession session;
    const PlayerRequest save{PlayerAction::Save, 1};
    const PlayerRequest status{PlayerAction::Status, 0};
    const PlayerRequest first{PlayerAction::Load, 1};
    const PlayerRequest second{PlayerAction::Load, 2};
    const PlayerRequest last{PlayerAction::Load, 10};
    auto dispatch = [&](PlayerRequest expected) {
        const auto actual = session.take();
        expect(actual && actual->action == expected.action && actual->slot == expected.slot,
            "dispatch the last selected slot");
    };
    expect(session.request(second) && session.request(first), "replace an undispatched load");
    expect(!session.request(save) && !session.request(status), "queued load remains exclusive to loads");
    dispatch(first);
    session.beginLoad(1, 1000);
    expect(session.tryPlacement(1000, 100), "start placing first slot");
    for (unsigned i = 0; i < 500; ++i) {
        expect(session.request(i % 2 ? first : second), "coalesce rapid load binds");
        expect(!session.take() && session.pending() == 1, "never interleave two placements");
    }
    expect(session.request(last) && !session.request(save) && !session.request(status),
        "only a load can follow a running load");
    expect(!session.request({PlayerAction::Load, 11}) && session.expired(1250),
        "bad slot cannot replace a queued load or extend a deadline");
    session.finish("done");
    dispatch(last);
    session.finish("done");
    expect(!session.take() && !session.active(), "no backlog after a burst");

    for (auto exclusive : {save, status}) {
        expect(session.request(exclusive) && !session.request(first), "never overwrite a queued save or status");
        dispatch(exclusive);
        expect(!session.request(first), "no delayed load after a save or status");
        if (exclusive.action == PlayerAction::Status) session.status();
        else session.finish("saved");
    }
    for (bool reset : {true, false}) {
        expect(session.request(first), "load after exclusive action");
        dispatch(first);
        expect(session.request(second), "queue during placement");
        if (reset) session.reset();
        else session.finish("uncertain", true);
        expect(!session.take() && !session.active(), "world changes and uncertain writes drop queued loads");
    }
    session.reset();

    // Race command delivery with the game callback. On either side of the
    // finish boundary the final request must still be observed exactly once.
    expect(session.request(first), "prepare concurrent load");
    dispatch(first);
    std::thread input([&] {
        for (unsigned i = 0; i < 10000; ++i) {
            expect(session.request(i % 2 ? first : second), "concurrent load accepted");
        }
        expect(session.request(last), "final load accepted");
    });
    session.finish("done");
    input.join();
    dispatch(last);
    session.finish("done");
    expect(!session.take() && !session.active(), "concurrent input leaves no stale commands");
}

static void dashWaitChecks() {
    PlayerStateSession session;
    auto load = [&](unsigned slot) { return session.request({PlayerAction::Load, slot}); };
    auto expectSlot = [&](unsigned slot) {
        const auto next = session.take();
        expect(next && next->slot == slot && next->action == PlayerAction::Load, "last dash selection");
    };
    expect(load(1), "load during dash");
    expectSlot(1);
    session.beginLoad(1, 1000);
    expect(session.deferForDash(1000) && !session.pending() && session.waitingForDash(),
        "deferred load is replaceable before placement");
    expect(!session.request({PlayerAction::Save, 1}) && !session.request({PlayerAction::Status, 0}),
        "exclusive requests cannot displace a deferred load");
    expect(load(2), "replace a deferred selection");
    expectSlot(2);
    session.beginLoad(2, 1020);
    expect(!session.tryPlacement(1020, 100), "never place before dash exit");
    expect(load(3) && session.deferForDash(1020), "input racing a second deferral");
    expectSlot(3);
    session.beginLoad(3, 1040);
    expect(!session.dashWaitExpired(1099) && session.dashWaitExpired(1100) &&
        !session.deferForDash(1100), "input cannot extend the dash wait");
    session.finish("expired");
    expect(!session.waitingForDash() && !session.active(), "timeout drops the load");
    expect(load(2), "second dash");
    expectSlot(2);
    session.beginLoad(2, 2000);
    expect(session.deferForDash(2000), "fresh deadline");
    expectSlot(2);
    session.beginLoad(2, 2005);
    session.dashStopped();
    expect(!session.waitingForDash() && session.tryPlacement(2005, 200) && !session.deferForDash(2006) &&
        !session.expired(2249) && session.expired(2250), "dash exit and placement share the original deadline");
    session.finish("done");
    expect(!session.take() && !session.hasRequest(), "one placement after waiting");
    expect(load(1), "another load");
    expectSlot(1);
    session.beginLoad(1, 3000);
    expect(session.deferForDash(3000), "defer before reset");
    session.reset();
    expect(!session.waitingForDash() && !session.take(), "world changes cancel deferred loads");
    expect(session.request({PlayerAction::Save, 1}) && session.take() && !session.deferForDash(4000),
        "a save must never be delayed until after a dash");
}

static void queuedEquipmentChecks() {
    using namespace player11;
    auto ready = sample();
    ready.equipment[0] = {true, 1};
    ready.equipment[2] = {true, 1};
    auto charging = ready;
    charging.origin.x += 8;
    charging.angles.y += 15;
    charging.equipment[0] = {true, 0, 80000, 170000, 250000, 0};
    charging.equipment[2] = {true, 1, 0, 125000, 0, 215000};
    PlayerStateSession session;
    expect(session.store(1, ready) && session.store(2, charging), "two distinct cooldown snapshots");
    auto current = ready;
    for (unsigned round = 0; round < 32; ++round) {
        const unsigned first = round % 2 ? 1 : 2;
        const unsigned final = 3 - first;
        expect(session.request({PlayerAction::Load, first}), "start alternating load");
        for (auto slot : {first, final}) {
            const auto request = session.take();
            expect(request && request->slot == slot, "dispatch the expected cooldown snapshot");
            session.beginLoad(slot, 1000);
            const auto& saved = *session.get(slot);
            if (slot == first) {
                expect(session.request({PlayerAction::Load, first}) &&
                    session.request({PlayerAction::Load, final}) && !session.take(),
                    "a new selection waits until the current restore finishes");
            }
            if (!saved.atPose(current)) {
                expect(session.tryPlacement(1000, current.tick), "first placement");
                current.tick += 5000;
                expect(session.tryPlacement(1016, current.tick) && session.pending() == slot,
                    "retry preserves the original slot despite queued input");
                current.origin = saved.origin;
                current.angles = saved.angles;
            }
            current.tick += 5000;
            const auto target = saved.atTick(current.tick);
            expect(target.atPose(current) && target.compatible(current), "confirmed slot identity and pose");
            const auto frag = equipmentMeter(target, 0, 1);
            const auto fire = equipmentMeter(target, 2, 1);
            expect(frag && fire && frag->uses == (slot == 1) && fire->uses == (slot == 1) &&
                frag->end == (slot == 1 ? 0 : current.tick + 150000) &&
                fire->end == (slot == 1 ? 0 : current.tick + 115000),
                "both HUD cooldowns follow the placement and rebase once");
            current = target;
            session.finish("done");
        }
        expect(!session.take() && session.get(final)->atPose(current), "no late load after the last bind");
    }
}

static void sessionChecks() {
    PlayerStateSession session;
    expect(!session.active() && !session.get(1), "fresh process has empty slots");
    for (const char* invalid : {"", "0", "01", "-1", "11", "1.0", "1;quit"}) {
        expect(!parsePlayerStateAction({"labplus_state_load", invalid}), "invalid slot refused");
    }
    expect(!parsePlayerStateAction({"labplus_state_save"}) &&
        !parsePlayerStateAction({"labplus_state_status", "1"}), "required parameters and query arity");
    auto request = parsePlayerStateAction({"labplus_state_save", "10"});
    expect(request && session.request(*request) && !session.request(*request), "single request mailbox");
    expect(session.take()->slot == 10 && !session.take(), "one dispatch");
    auto a = sample(), b = sample();
    b.health = 30;
    expect(session.store(10, a) && session.store(1, b), "independent slots");
    b.health = std::numeric_limits<float>::quiet_NaN();
    expect(!session.store(10, b) && session.get(10)->health == 60 && session.get(1)->health == 30,
        "bad overwrite preserves both snapshots");
    b = a;
    b.life.generation++;
    expect(!session.store(10, b) && !session.get(10)->compatible(b), "recycled player refused");
    b = a;
    b.life.level.world++;
    expect(!a.compatible(b), "new world refused even on the same map");
    b = a;
    b.equipment[0].owned = false;
    expect(!a.compatible(b), "cannot grant equipment through restore");
    b = a;
    b.ammo[0].token++;
    expect(!a.compatible(b), "replacement ammo item rejected even with the same declaration");
    b = a;
    b.ammo[0].extra = 4;
    expect(!a.compatible(b), "capacity upgrade invalidates stale ammo state");
    b = a;
    b.ammo[0].count = 17;
    expect(!b.valid(), "over-capacity ammo rejected");
    b = a;
    b.ammo[1].pool = "shells";
    expect(!b.valid(), "duplicated pool rejected");
    b = a;
    b.ammo[1].pool = "fist";
    expect(!b.valid(), "fist is not a restorable resource");
    session.recordApplied(10, a.tick);
    expect(!session.takeObservation(a.tick) && session.takeObservation(a.tick + 1) == 10 &&
        !session.takeObservation(a.tick + 2), "one next-step sample per restore");
    session.recordApplied(1, a.tick);
    session.beginLoad(1, 1000);
    expect(!session.placed() && session.pending() == 1, "deferred checkpoint availability retains the requested slot");
    expect(session.tryPlacement(1080, a.tick) && session.placed(), "first placement after transient contention");
    expect(!session.tryPlacement(1085, a.tick + 1) && !session.tryPlacement(1100, a.tick),
        "repeated callbacks never inject multiple commands for one physics step");
    expect(session.tryPlacement(1100, a.tick + 1) && session.tryPlacement(1120, a.tick + 2) &&
        !session.tryPlacement(1150, a.tick + 3), "at most two retries for a missed placement");
    session.beginLoad(1, 1000);
    expect(!session.tryPlacement(1250, a.tick + 4), "a delayed checkpoint poll never extends the original deadline");
    expect(!session.expired(1249) && session.expired(1250) && !session.request(*request), "bounded placement");
    session.finish("uncertain", true);
    expect(session.blocked(), "uncertain restore prevents further writes");
    session.reset();
    expect(!session.active() && !session.observing() && !session.get(1) && !session.get(10) && !session.blocked(), "shutdown drops slots");
}

static void scalarChecks() {
    auto state = sample();
    auto current = state.atTick(300000);
    current.angles.y = 180.1f;
    expect(current.atPose(state) && current.lastJump == 270000 && current.lastDouble == 0 &&
        current.equipment[0].recharge == 400000 && current.equipment[0].duration == 170000 &&
        current.equipment[0].reuse == 0 && state.equipment[0].recharge == 200000, "wrap, rebasing and immutable slots");
    expect(state.viewCommand(1.5f, 0).find("1.500000000 -179.") != std::string::npos, "eye height then yaw");
    auto target = state.atTick(current.tick);
    current.health = 45;
    current.velocity.z = -9;
    current.relativeVelocity = {-7, 0, -9};
    current.previousVelocity = {-7, 0, -8};
    current.previousNonPushed = {-6, 0, -8};
    current.previousRelative = {-5, 0, -7};
    current.playerPrevious = {-7, 0, -8};
    current.acceleration = {-10, 0, 0};
    auto buffer = std::make_unique<std::array<unsigned char, 0x3b468>>();
    buffer->fill(0xcc);
    int fail = -1;
    using namespace player11;
    int counts[2]{3, 0};
    current.ammo[0].count = counts[0];
    current.ammo[1].count = counts[1];
    auto address = [&](auto field) -> void* {
        if constexpr (std::is_same_v<decltype(field), AmmoCount>) return &counts[field.index];
        else if constexpr (std::is_same_v<decltype(field), DashField>) return buffer->data() + field.offset;
        else return buffer->data() + field;
    };
    auto write = [&](auto offset, const auto& value) {
        if (fail == 0) {
            fail = -1;
            return false;
        }
        --fail;
        std::memcpy(address(offset), &value, sizeof(value));
        return true;
    };
    auto matches = [&](auto offset, const auto& value) {
        return !std::memcmp(address(offset), &value, sizeof(value));
    };
    expect(visitRestorable(current, write), "initialize synthetic player");
    fail = 1;
    visitScalars(current, [&](auto, auto) { ++fail; return true; });
    expect(restoreScalars(current, target, matches, write) == WriteResult::RolledBack &&
        visitRestorable(current, matches) && counts[0] == 3, "second ammo failure rolls back player and first ammo count");
    expect(restoreScalars(current, target, matches, write) == WriteResult::Confirmed &&
        visitRestorable(target, matches) && counts[0] == 12 && counts[1] == 2, "restore confirms player and ammo values");
    expect(matches(motion + 36, state.relativeVelocity) && matches(motion + 60, state.acceleration) &&
        matches(previousMotion + 24, state.previousVelocity) && matches(previousMotion + 36, state.previousRelative) &&
        matches(previousMotion + 48, state.previousNonPushed) && matches(0x7ae4, state.playerPrevious),
        "switching slots replaces the preceding movement history");
    expect((*buffer)[previousMotion + 12] == 0xcc && (*buffer)[motion + 120] == 0xcc,
        "moving between slots must not transplant body origins or ground handles");
    expect((*buffer)[equipment + 80] == 0xcc && (*buffer)[motion + 12] == 0xcc && (*buffer)[health + 20] == 0xcc,
        "unowned gear, origin and health limits untouched");
    expect(restoreScalars(current, target, matches, write) == WriteResult::Refused, "stale preflight refused");
    auto reject = [](auto, const auto&) { return false; };
    expect(restoreScalars(target, current, matches, reject) == WriteResult::Uncertain, "rollback failure reported");
    expect((*buffer)[groundPlane] == 1, "ground save leaves live contact alone");
    auto first = target, second = target, ledge = target;
    first.jumps = 1;
    first.support.reset(); // legacy snapshot
    second.jumps = 2;
    second.lastDouble = second.tick - 1000;
    second.support = JumpSupport{{3, 5, -12}, 0};
    ledge.jumps = 0;
    ledge.support = JumpSupport{{42, 4, 0.1f}, 0};
    auto invalid = ledge;
    invalid.support->groundPlane = 2;
    expect(!invalid.valid(), "invalid support flag rejected");
    invalid = ledge;
    invalid.support->lastOnGround.x = std::numeric_limits<float>::infinity();
    expect(!invalid.valid(), "nonfinite ledge position rejected");
    (*buffer)[groundPlane] = 0;
    expect(restoreScalars(target, second, matches, write) == WriteResult::Refused,
        "changed ground contact cancels restore");
    (*buffer)[groundPlane] = 1;
    auto failContact = [&](auto field, const auto& value) {
        if constexpr (std::is_same_v<decltype(field), uint32_t>) {
            if (field == groundPlane && !(*buffer)[groundPlane]) return false;
        }
        return matches(field, value);
    };
    expect(restoreScalars(target, second, failContact, write) == WriteResult::RolledBack &&
        (*buffer)[groundPlane] == 1 && visitRestorable(target, matches), "rollback restores source contact");
    for (auto* saved : {&second, &first, &ledge}) {
        auto after = *saved;
        if (!after.support) after.support = target.support;
        after.support->groundPlane = 0;
        expect(restoreScalars(target, *saved, matches, write) == WriteResult::Confirmed &&
            !(*buffer)[groundPlane] && matches(physics + 0x4180, saved->jumps) &&
            matches(physics + 0x41a0, saved->lastDouble) && matches(lastOnGround, after.support->lastOnGround),
            "jump or ledge departure restores the saved contact history, including a walk-off");
        expect(restoreScalars(after, target, matches, write) == WriteResult::Confirmed &&
            !(*buffer)[groundPlane], "restoring ground snapshot in air does not fake contact");
        (*buffer)[groundPlane] = 1;
    }
    expect(!first.support && target.support->groundPlane == 1, "restore never changes stored support");
    expect((*buffer)[previousMotion + 0xa0] == 0xcc && (*buffer)[motion + 0x94] == 0xcc &&
        (*buffer)[physics + 0x418c] == 0xcc, "no contact history, movement flags or jump limit copied");
}

static void abilityChecks() {
    using namespace player11;
    auto snapshot = sample();
    snapshot.ammo = {{"crucible", 555, 1, 0, 1}};
    auto& abilities = snapshot.abilities.emplace();
    auto& dash = abilities.dash.emplace();
    dash.token = 7;
    dash.pips = 2;
    dash.maximum = 100;
    dash.current = 0;
    dash.previous = 50;
    dash.pause = 1999920;
    dash.remaining = 1499940;
    dash.fromEmpty = 1;
    dash.gainDisabled = 1;
    dash.lastUpdate = 99000;
    dash.lastRegen = 50000;
    dash.start = 80000;
    dash.next = 110000;
    dash.control = -1;
    abilities.punch = BloodPunchSnapshot{9, .5f, false, 70000};
    abilities.crucible = CrucibleSnapshot{11, 2, 3, 3, 3};
    expect(snapshot.valid() && dash.barValue() == 25, "quarter of two-charge refill");
    auto target = snapshot.atTick(6000000000LL);
    const auto& d = *target.abilities->dash;
    expect(target.valid() && d.pause == dash.pause && d.remaining == dash.remaining &&
        d.lastUpdate == target.tick - 1000 && d.lastRegen == target.tick - 50000 &&
        d.next == target.tick + 10000 && d.control == -1 && d.regenStart == 0 &&
        target.abilities->punch->lastUsed == target.tick - 30000 && dash.next == 110000,
        "dash cooldown durations remain relative and absolute clocks rebase exactly once");
    auto current = target;
    auto& now = *current.abilities->dash;
    now.current = 50;
    now.pause = 999960;
    now.remaining = 499980;
    now.fromEmpty = 0;
    now.gainDisabled = 0;
    now.next = 0;
    current.abilities->punch->charge = 1;
    current.abilities->crucible->current = 3;
    expect(now.barValue() == 75 && target.compatible(current), "one charge and half a refill");
    auto wrong = current;
    wrong.abilities->dash->gainDisabled = 2;
    expect(!wrong.valid(), "invalid dash gain flag refused");
    wrong = current;
    ++wrong.abilities->dash->token;
    expect(!target.compatible(wrong), "replaced dash item refused");
    wrong = current;
    wrong.abilities->punch.reset();
    expect(!target.compatible(wrong), "unowned Blood Punch refused");
    wrong = current;
    wrong.abilities->crucible->current = 3.5f;
    expect(!wrong.valid(), "invalid Crucible pips refused");
    wrong = current;
    wrong.abilities->dash->remaining = 1000000;
    expect(!wrong.valid(), "impossible recharge duration refused");
    wrong = current;
    wrong.abilities->punch->charge = std::numeric_limits<float>::quiet_NaN();
    expect(!wrong.valid(), "invalid punch charge refused");

    auto bytes = std::make_unique<std::array<unsigned char, 0x3b468>>();
    std::array<unsigned char, 0x200> ability{};
    int placeholder = 1;
    int placeholderAccesses = 0;
    auto ptr = [&](auto field) -> unsigned char* {
        if constexpr (std::is_same_v<decltype(field), DashField>) return ability.data() + field.offset;
        else if constexpr (std::is_same_v<decltype(field), AmmoCount>) {
            ++placeholderAccesses;
            return reinterpret_cast<unsigned char*>(&placeholder);
        } else return bytes->data() + field;
    };
    auto write = [&](auto field, auto value) {
        std::memcpy(ptr(field), &value, sizeof(value));
        return true;
    };
    auto check = [&](auto field, auto value) { return !std::memcmp(ptr(field), &value, sizeof(value)); };
    expect(visitRestorable(current, write), "install initial ability values");
    auto partial = [&](auto field, auto value) {
        if constexpr (std::is_same_v<decltype(field), uint32_t> && std::is_same_v<decltype(value), float>) {
            if (field == gkUpgrades + 0x128 && value == .5f) return false;
        }
        return write(field, value);
    };
    expect(restoreScalars(current, target, check, partial) == WriteResult::RolledBack &&
        visitRestorable(current, check), "failed punch write rolls back dash and sword");
    expect(restoreScalars(current, target, check, write) == WriteResult::Confirmed &&
        check(DashField{0x140}, d.next) && check(dashMeter + 0xe8, d.remaining) &&
        check(dashMeter + 0x7b, uint8_t{1}) &&
        check(judgement + 8, 2.f) && check(gkUpgrades + 0x128, .5f), "three ability values restored");
    auto full = current;
    full.abilities->dash->current = 100;
    full.abilities->dash->remaining = 0;
    expect(restoreScalars(target, full, check, write) == WriteResult::Confirmed &&
        check(dashMeter + 0x7b, uint8_t{}) && check(dashMeter + 8, 100.f), "ready dash clears gain lock");
    expect(restoreScalars(full, target, check, write) == WriteResult::Confirmed &&
        check(dashMeter + 0x7b, uint8_t{1}) && check(dashMeter + 8, 0.f),
        "reloading empty from full prevents immediate automatic refill");
    auto read = [&](uint32_t field, auto& value) {
        std::memcpy(&value, ptr(field), sizeof(value));
        return true;
    };
    const auto next = nextStepSummary(snapshot, target.tick + 1, read);
    expect(next && next->find("dash=0.00/1.50s") != std::string::npos &&
        next->find("gainLocked=1") != std::string::npos && next->find("BP=0.50") != std::string::npos &&
        next->find("crucible=2") != std::string::npos, "resource check reads the live ability meters");
    write(dashMeter + 8, 100.f);
    write(dashMeter + 0x7b, uint8_t{0});
    write(judgement + 8, 1.f);
    write(gkUpgrades + 0x128, 0.f);
    const auto later = nextStepSummary(snapshot, target.tick + 2, read);
    expect(later && later->find("dash=100.00/1.50s") != std::string::npos &&
        later->find("gainLocked=0") != std::string::npos && later->find("BP=0.00") != std::string::npos &&
        later->find("crucible=1") != std::string::npos && dash.current == 0 && !placeholderAccesses,
        "premature automatic refill remains visible without changing the saved values");
    expect(!nextStepSummary(snapshot, snapshot.tick, read) &&
        !nextStepSummary(snapshot, target.tick + 3, [](uint32_t, auto&) { return false; }),
        "no summary on the same tick or on read failure");
    expect(visitRestorable(target, write), "restore expected fixture after in-game meter changes");
    auto legacy = current;
    legacy.abilities.reset();
    expect(restoreScalars(target, legacy, check, write) == WriteResult::Confirmed &&
        visitAbilities(*target.abilities, check), "legacy slots never synthesize ability values");
    expect(!placeholderAccesses && placeholder == 1, "Crucible placeholder excluded from restore");
}

static void hudChecks() {
    using player11::HudCounts;
    HudCounts hud;
    hud.amount = 15;
    int a = 8, b = 8, shown = 8, draws = 0, writes = 0;
    expect(hud.add(0x1000, false, a, 16) && hud.add(0x2000, false, b, 16) &&
        hud.add(0x3000, true, shown, 16), "two warnings and one active display");
    expect(!hud.add(0x4000, true, 8, 16) && !hud.add(0x2000, false, 8, 16) &&
        !hud.add(0x5000, false, 8, 14), "ambiguous and undersized counters rejected");
    auto at = [&](uintptr_t address) -> int& {
        expect(address == 0x1110 || address == 0x2110 || address == 0x3128, "HUD field allowlist");
        return address == 0x1110 ? a : address == 0x2110 ? b : shown;
    };
    auto match = [&](uintptr_t address, int value) { return at(address) == value; };
    auto write = [&](uintptr_t address, int value) { ++writes; at(address) = value; return true; };
    auto draw = [&](uintptr_t display) {
        expect(display == 0x3000 && a == 15 && b == 15 && shown == 15, "render after complete correction");
        ++draws;
        return true;
    };
    b = 7;
    expect(!hud.sync(match, write, draw) && !writes, "stale counter cancels every HUD write");
    b = 8;
    expect(!hud.sync(match, [&](uintptr_t address, int value) {
        return address != 0x3128 && write(address, value);
    }, draw) && a == 8 && b == 8 && shown == 8 && !draws, "partial HUD failure restores warning values");
    expect(hud.sync(match, write, draw) && draws == 1, "repair accumulated difference, not only last delta");
    for (auto& field : hud.fields) field.previous = 15;
    writes = 0;
    expect(hud.sync(match, write, draw) && !writes && draws == 1, "already current requires no redraw");
    hud.amount = 0;
    expect(hud.sync(match, write, [](uintptr_t) { return true; }) && !shown && !a && !b,
        "empty snapshot updates visible count and both warnings");
}

static void vitalChecks() {
    using player11::HudVitals;
    auto target = sample();
    target.armor = 21.08f;
    HudVitals vitals;
    expect(!vitals.add({0x1000, true, 80, 5}, 100, 75, target) &&
        !vitals.add({0x1000, false, std::numeric_limits<float>::quiet_NaN(), 5}, 100, 50, target),
        "unknown health or different capacity rejected");
    expect(vitals.add({0x1000, false, 80, 5}, 100, 50, target) &&
        vitals.add({0x2000, false, 80, 5}, 100, 50, target) &&
        vitals.add({0x3000, true, 80, 5}, 100, 50, target) &&
        !vitals.add({0x4000, true, 80, 5}, 100, 50, target), "single health bar and two warnings");
    std::array<uintptr_t, 6> addresses{0x10f8, 0x1108, 0x20f8, 0x2108, 0x3100, 0x3180};
    std::array<float, 6> values{80, 5, 80, 5, 80, 5};
    const auto before = values;
    auto at = [&](uintptr_t address) -> float& {
        auto it = std::find(addresses.begin(), addresses.end(), address);
        expect(it != addresses.end(), "health HUD write allowlist");
        return values[it - addresses.begin()];
    };
    int writes = 0, draws = 0, bars = 0;
    auto check = [&](uintptr_t address, float value) { return at(address) == value; };
    auto write = [&](uintptr_t address, float value) {
        ++writes;
        at(address) = value;
        return true;
    };
    auto draw = [&](uintptr_t object, bool main) {
        ++draws;
        if (main) ++bars;
        return (object == 0x3000) == main && values[4] == 60 && values[5] == 21.08f;
    };
    values[3] = 4;
    expect(!vitals.sync(check, write, draw) && !writes, "stale armor warning blocks health writes");
    values = before;
    expect(!vitals.sync(check, [&](uintptr_t at, float value) {
        return at != 0x3180 && write(at, value);
    }, draw) && values == before && !draws, "partial health HUD failure restores previous counters");
    expect(vitals.sync(check, write, draw) && draws == 3 && bars == 1 &&
        values[0] == 60 && values[1] == 21.08f && values[2] == 60 && values[3] == 21.08f,
        "fractional armor and health before any redraw");
    HudVitals same;
    expect(same.add({0x3000, true, 60, 21.08f}, 100, 50, target) && same.sync(check, write, draw) &&
        draws == 3, "unchanged health and armor do not replay HUD effects");
}

static void meterChecks() {
    using namespace player11;
    auto saved = sample();
    saved.equipment[1] = {true, 1, 2000, 1000, 3000, 120000};
    saved.equipment[2] = {true, 1, 0, 0, 0, 800000};
    const auto target = saved.atTick(5000000000LL);
    expect(grenadeKind(7, 7, 1) == 1 && grenadeKind(7, 7, 0) == 0 &&
        grenadeKind(7, 8, 0) == -1 && grenadeKind(0, 0, 1) == -1 && grenadeKind(7, 7, 2) == -1,
        "only the selected grenade declaration can update the shared meter");
    const auto frag = equipmentMeter(target, 0, 2);
    const auto ice = equipmentMeter(target, 1, 1);
    const auto fire = equipmentMeter(target, 2, 1, 1000);
    expect(frag && frag->uses == 1 && frag->start == target.tick - 70000 && frag->end == target.tick + 100000,
        "one of two grenades charging with rebased 64-bit time");
    expect(ice && ice->uses == 1 && !ice->start && !ice->end, "ready ice clears stale recharge despite reuse lock");
    expect(fire && !fire->uses && fire->end == target.tick + 700000 && fire->start == fire->end - 999960,
        "flame reuse alone derives the meter from configured milliseconds");
    expect(!equipmentMeter(sample(), 2, 1) && !equipmentMeter(target, -1, 1) &&
        !equipmentMeter(target, 2, 0) && !equipmentMeter(target, 2, 1), "unowned and unknown timers skipped");
    saved.equipment[1] = {true, 0, 5000, 195000, 200000, 6000};
    const auto chargingIce = equipmentMeter(saved, 1, 1);
    expect(chargingIce && !chargingIce->uses && chargingIce->end == 200000, "ice cooldown restored");
    saved.equipment[0] = {true, 1, 0, 0, 0, 0};
    saved.equipment[2] = {true, 1, 0, 0, 0, 0};
    saved.flame = saved.tick + 8000;
    const auto ready = equipmentMeter(saved, 0, 1);
    const auto readyFire = equipmentMeter(saved, 2, 1);
    expect(ready && ready->uses == 1 && readyFire && readyFire->uses == 1 && !readyFire->end,
        "ready snapshot ignores a rejected flame input");
    HudMeters meters;
    CrucibleSnapshot sword{301u, 0, 1, 3, 3};
    expect(!meters.fuel(1, 3, target.ammo[0]) && !meters.sword(1, 2, sword),
        "unrelated and mismatched pools rejected");
    expect(meters.cooldown(0, {3000, 4000, 0}, *ready) && !meters.cooldown(1, {}, *ice) &&
        meters.cooldown(2, {0, 0, 1}, *fire) && meters.fuel(3, 3, target.ammo[1]) &&
        meters.sword(2, 3, sword) && !meters.sword(2, 3, sword), "each widget bound once");
    std::array<unsigned char, 0x200> bytes{};
    bytes.fill(0xcc);
    int writes = 0;
    auto check = [&](uint32_t at, auto value) {
        return at + sizeof(value) <= bytes.size() && std::memcmp(&bytes[at], &value, sizeof(value)) == 0;
    };
    auto write = [&](uint32_t at, auto value) {
        expect(at + sizeof(value) <= bytes.size(), "within HUD element");
        ++writes;
        std::memcpy(&bytes[at], &value, sizeof(value));
        return true;
    };
    write(0xf8, 0x40);
    write(0x170, int64_t(3000));
    write(0x178, int64_t(4000));
    write(0x180, 0);
    write(0x190, int64_t(0));
    write(0x198, int64_t(0));
    write(0x1a0, 1);
    write(0x150, 3);
    write(0x160, 2);
    const auto before = bytes;
    writes = 0;
    expect(!meters.sync(0x44, check, write) && !writes, "stale flags prevent any write");
    expect(!meters.sync(0x40, check, [&](uint32_t at, auto value) {
        return at != 0xf8 && write(at, value);
    }) && bytes == before, "failed redraw request restores all original fields");
    expect(meters.sync(0x40, check, write) && check(0xf8, 0x4f) && check(0x180, 1) &&
        check(0x170, int64_t(0)) && check(0x178, int64_t(0)) && check(0x190, fire->start) &&
        check(0x198, fire->end) && check(0x1a0, 0) && check(0x150, 2) && check(0x160, 0) &&
        check(0x164, 0xccccccccu) && check(0x184, 0xccccccccu) && check(0x1a4, 0xccccccccu),
        "ready frag, charging flame, fuel and empty Crucible leave maxima and unrelated flags intact");
    writes = 0;
    expect(!meters.sync(0x4f, check, write) && !writes, "stale meter values are not reused");
}

static void previewChecks() {
    using namespace statePreview;
    auto output = std::make_unique<Pixels>();
    unsigned char rgba[]{255, 0, 0, 255, 0, 0, 255, 255};
    expect(thumbnail(rgba, VK_FORMAT_R8G8B8A8_UNORM, 2, 1, *output) &&
        (*output)[0] == 0xff000000 && (*output)[width * 100] == 0xffff0000 &&
        (*output)[width * 101 - 1] == 0xff0000ff, "correct red, blue and aspect ratio");
    expect(thumbnail(rgba, VK_FORMAT_B8G8R8A8_SRGB, 2, 1, *output) &&
        (*output)[width * 100] == 0xff0000ff, "BGRA conversion");
    expect(!thumbnail(rgba, VK_FORMAT_UNDEFINED, 1, 1, *output), "unknown format refused");
    Publisher previews;
    expect(previews.request(1, 100, 10), "publish a preview request");
    auto stale = previews.claim(11);
    expect(stale && previews.request(1, 70, 13) && !previews.publish(stale, *output), "stale frame refused");
    expect(previews.publish(previews.claim(14), *output), "publish current frame");
    expect(previews.request(2, 50, 16) && !previews.claim(300), "expired frame refused");
    expect(previews.request(1, 80, 310) && previews.request(2, 42, 315), "two saves before present");
    auto batch = previews.claim(316);
    expect(batch.revisions[0] && batch.revisions[1] && !batch.revisions[2], "batch covers both slots");
    expect(previews.request(1, 81, 317) && previews.publish(batch, *output) && !previews.publish(batch, *output),
        "only unchanged slot accepts the older frame, once");
    expect(previews.publish(previews.claim(318), *output), "overwritten slot takes the next frame");
    expect(previews.request(1, 45, 320) && !previews.request(1, 50, 321, false) &&
        !previews.wanted() && !previews.claim(322), "metadata alone cancels pending capture for the slot");
    expect(previews.request(2, 60, 323) && !previews.request(1, 40, 324, false) && previews.wanted() &&
        previews.claim(325).revisions[1] != 0, "metadata alone preserves other pending slots");
    previews.reset();
    expect(!previews.wanted() && !previews.publish(stale, *output), "closed session rejects late frames");
}

struct HandSampleMemory {
    std::vector<uint8_t> data = std::vector<uint8_t>(0x3b468);
    uintptr_t changed = 0;
    mutable int hits = 0;
    template<class T>
    bool get(uintptr_t addr, T& result) const {
        auto* value = reinterpret_cast<unsigned char*>(&result);
        constexpr auto size = sizeof(result);
        if (addr > data.size() || size > data.size() - addr) return false;
        std::memcpy(value, data.data() + addr, size);
        if (addr == changed && ++hits > 1) value[0] ^= 1;
        return true;
    }
};

struct QueueSampleMemory : HandSampleMemory {
    static constexpr uintptr_t base = 0x10000000;
    static constexpr uintptr_t jobs = 0x4000;
    template<class T>
    bool get(uintptr_t address, T& result) const {
        if (address == base + 0x40448e0) address = 0x700;
        if (address == jobs + 0xc05c8) address = 0x708;
        return HandSampleMemory::get(address, result);
    }
};

static void actorQueueChecks() {
    using namespace player11;
    ActorTrace trace;
    trace.begin(1, 200);
    expect(!trace.active() && !trace.sample(210), "no tracking without moves");
    trace.actors.push_back({2, {1, 2, 3}});
    expect(!trace.sample(200), "trace advanced while paused");
    for (int step = 1; step <= 60; ++step) {
        expect(trace.sample(200 + step) == (step == 1 || step == 10 || step == 60),
            "trace sampling interval");
        expect(!trace.sample(200 + step), "duplicate callback counted");
    }
    expect(!trace.active() && !trace.sample(300), "trace did not expire");
    trace.begin(2, 400);
    expect(trace.actors.empty() && trace.slot == 2, "stale trace after new load");
    trace.actors.push_back({1, {}});
    expect(!trace.sample(300) && !trace.active(), "stale trace after clock rollback");
    expect(workerQueueIndex(0, 18) == 1 && workerQueueIndex(17, 18) == 18 &&
        workerQueueIndex(31, 32) == 32, "worker queue mapping");
    expect(workerQueueIndex(-1, 18) == -1 && workerQueueIndex(18, 18) == -1 &&
        workerQueueIndex(0, 33) == -1 && workerQueueIndex(0, 0) == -1, "invalid worker accepted");
    QueueSampleMemory mem;
    const uintptr_t physics = 0x100, map = 0x200, havok = 0x300, tasks = 0x500, task = 0x600;
    const uintptr_t queues = 0x24000, chosen = queues + 11 * 0x820;
    auto put = [&](uintptr_t at, auto value) {
        expect(at + sizeof(value) <= mem.data.size(), "queue fixture overflow");
        std::memcpy(mem.data.data() + at, &value, sizeof(value));
    };
    put(physics + 0x80, havok);
    put(havok + 0x21018, map);
    put(havok + 0x21070, task);
    put(havok + 0x21088, uint8_t{1});
    put(havok + 0x21090, tasks);
    put(havok + 0x211e8, queues);
    put(havok + 0x211f0, 33);
    put(queues - 16, uint64_t{33});
    put(task + 0x1c, 4);
    put(chosen + 0x800, chosen);
    put(chosen + 0x808, 16);
    put(chosen + 0x80c, 2048);
    PhysicsQueue q;
    const uintptr_t base = mem.base;
    auto read = [&] { return readPhysicsQueue(mem, base, physics, map, 11, q); };
    expect(read() && q.queue == chosen && q.used == 16, "completed physics task with retained handle");
    expect(!readPhysicsQueue(mem, base, physics, map, -1, q) && !readPhysicsQueue(mem, base, physics, map, 33, q),
        "unknown queue accepted");
    for (auto at : {havok+0x21018, havok+0x21089, havok+0x211f0, havok+0x211f8,
            task+0x1c, tasks+0x10, queues-16, chosen+0x808, chosen+0x80c}) {
        mem.data[at] ^= 1;
        expect(!read(), "busy or malformed queue accepted");
        mem.data[at] ^= 1;
    }
    const uintptr_t pool = 0x5000;
    constexpr uint64_t job = (uint64_t{15} << 36) | (2u << 18) | 2;
    put(0x700, mem.jobs);
    put(mem.jobs, base + jobSystemTable);
    put(0x708, pool);
    put(havok + 0x21089, uint8_t{1});
    put(havok + 0x211f8, job);
    put(pool + 128, job);
    expect(!read(), "live job accepted");
    put(pool + 128, job - (uint64_t{1} << 36));
    expect(read(), "completed job awaiting engine cleanup rejected");
    put(task + 0x1c, 1);
    expect(!read(), "unfinished simulation task accepted");
    put(task + 0x1c, 4);
    put(tasks + 0x10, 1);
    expect(!read(), "active command consumer accepted");
    put(tasks + 0x10, 0);
    put(havok + 0x211f8, job ^ (1u << 18));
    expect(!read(), "unexpected job type accepted");
    put(havok + 0x211f8, job - 2);
    expect(!read(), "null job index accepted");
    put(havok + 0x211f8, job);
    mem.changed = havok + 0x211f8;
    expect(!read(), "replaced job handle accepted");
    mem.changed = 0;
    mem.hits = 0;
    put(havok + 0x21089, uint8_t{});
    put(havok + 0x211f8, uint64_t{});
    put(chosen + 0x808, 2016);
    expect(!read(), "no space for wakeup");
    put(chosen + 0x800, uintptr_t{0x30000});
    put(chosen + 0x80c, 4096);
    expect(read(), "expanded queue rejected");
    put(havok + 0x21070, uintptr_t{});
    expect(!read(), "unconfirmed task completion");
    put(havok + 0x21088, uint8_t{});
    expect(read(), "idle queue rejected");
    mem.changed = chosen + 0x800;
    expect(!read(), "queue changed while validating");
}

static void actorBodyChecks() {
    using namespace player11;
    HandSampleMemory mem;
    const uintptr_t base = 0x10000000, map = 300, entity = 0x1000, physics = 0x8000;
    const uintptr_t havok = 0xc800, world = 0xe000, records = 0x10000, row = records + 0xb0;
    auto put = [&](uintptr_t at, auto value) {
        expect(at + sizeof(value) <= mem.data.size(), "actor fixture overflow");
        std::memcpy(mem.data.data() + at, &value, sizeof(value));
    };
    put(entity, base + aiEntityTable);
    put(entity+0x528, uint64_t{0x01fffffe01fffffe});
    put(entity+0x1d0, physics);
    put(physics, base + aiPhysicsTable);
    put(physics+0x14, 4);
    put(physics+0x70, map);
    put(physics+0x14c, 2);
    put(physics+0x80, havok);
    put(physics+0x88, 0x2000001u);
    put(havok+0x21020, world);
    put(world+0x28, records);
    put(world+0x30, 2);
    put(row+0x44, 2);
    put(row+0x70, 0x2000001u);
    put(row+0x78, 4);
    put(physics+0x3d50, Vec3{1,2,3});
    put(physics+0xf8, Vec3{9,9,9});
    put(physics+0xb0, Vec3{4,5,6});
    put(row+0x30, Vec3{4,5,7});
    ActorBody body;
    auto read = [&] { return readActorBody(mem, base, map, entity, body); };
    expect(read() && body.velocity.z == 3 && body.origin.z == 6 && body.physicalOrigin.z == 7,
        "AI controller and body samples conflated");
    expect(!actorCanTeleport(mem, body), "missing AI controller");
    put(entity+0x58a0, physics - 0x18);
    expect(actorCanTeleport(mem, body), "valid AI body rejected");
    for (auto signal : {world + 0x8b8, world + 0x908}) {
        put(signal, uintptr_t{1});
        expect(!actorCanTeleport(mem, body), "reentrant physics signal accepted");
        put(signal, uintptr_t{});
    }
    put(physics-0x18+0x12cf1, uint8_t{1});
    expect(!actorCanTeleport(mem, body), "deferred AI teleport accepted");
    put(physics-0x18+0x12cf1, uint8_t{});
    put(entity+0x58a0, physics);
    expect(!actorCanTeleport(mem, body), "wrong AI owner accepted");
    expect(!reachedActorOrigin(body.physicalOrigin, body.origin) &&
        reachedActorOrigin({4,5,6.001f}, body.origin), "premature physical confirmation");
    for (auto at : {entity+0x528, entity+0x530, entity+0x6302, physics+0x150, physics+0x155,
        physics+0x70, physics+0x88, physics, row+0x70}) {
        mem.data[at] ^= 1;
        expect(!read(), "reused or bound actor accepted");
        mem.data[at] ^= 1;
    }
    put(row+0x78, -1);
    expect(!read(), "removed Havok body accepted");
    put(row+0x78, 4);
    put(world+0x30, 1);
    expect(!read(), "out of range body accepted");
    put(world+0x30, 2);
    mem.changed = physics+0x88;
    expect(!read(), "changing Havok generation accepted");
}

static void actorChecks() {
    actorQueueChecks();
    actorBodyChecks();
    using namespace player11;
    WorldFrame before;
    before.tick = 100;
    before.capacity = 16;
    for (uint32_t i = 0; i < 8; ++i) {
        before.entities.push_back({i, i+30, i+30, 55, -1, i==5 ? 1 : 0});
        before.details.push_back({i, WorldKind::Actor, {}, {}, 200, 0, 40, 4});
    }
    auto now = before;
    now.tick = 300;
    for (auto& d : now.details) d.health -= 30;
    now.entities[2].generation++;
    now.details[3].state = 1;
    now.details[4].time++;
    now.details[6].kind = WorldKind::Pickup;
    now.details[7].health = 200;
    auto plan = planActorHealth(before, now);
    expect(plan.changes.size() == 2 && plan.unmatched == 4 && plan.unchanged == 1 &&
        plan.changes[0].identity.index == 0 && plan.changes[1].identity.index == 1, "wrong actor in HP batch");
    for (auto& d : now.details) d.flags = aiMotionFlags;
    now.details[0].origin = {4,5,6};
    now.details[7].velocity = {-1,-2,3};
    auto legacy = planActorHealth(before, now);
    expect(legacy.moves.empty() && legacy.changes.size() == 2 && legacy.motionUnavailable == 3,
        "legacy velocity used or legacy HP lost");
    for (auto& d : before.details) d.flags = aiMotionFlags;
    auto motion = planActorHealth(before, now);
    expect(motion.moves.size() == 2 && motion.moves[0].originBefore.y == 5 &&
        motion.moves[1].actor.identity.index == 7 && motion.moves[1].velocityBefore.z == 3 &&
        motion.moves[1].velocity.z == 0 && !motion.motionUnavailable, "position or velocity-only change lost");
    auto moved = now;
    moved.entities.back().index = 12;
    moved.details.back().index = 12;
    auto rebound = planActorHealth(before, moved);
    expect(rebound.rebound == 1 && rebound.moves.size() == 2 &&
        rebound.moves[1].actor.identity.index == 12, "compacted actor must use current row");
    auto replaced = moved;
    replaced.entities.back().generation++;
    expect(!planActorHealth(before, replaced).rebound, "foreign generation at new index");
    replaced = moved;
    replaced.details.back().time++;
    expect(!planActorHealth(before, replaced).rebound, "recycled actor at new index");
    moved.entities.push_back(moved.entities.back());
    moved.entities.back().index = 13;
    expect(!planActorHealth(before, moved).rebound &&
        !planActorHealth(moved, before).rebound, "ambiguous spawn ID in either world");
    now.details[0].velocity.x = std::numeric_limits<float>::infinity();
    expect(planActorHealth(before, now).moves.size() == 1, "invalid actor motion accepted");
    float data[2]{170, 170};
    int fail = 1;
    auto matches = [&](const ActorChange& item, float hp) { return data[item.identity.index] == hp; };
    auto write = [&](const ActorChange& item, float from, float to) {
        if (fail-- == 0 || !matches(item, from)) return false;
        data[item.identity.index] = to;
        return true;
    };
    expect(applyActorHealth(plan, matches, write) == WriteResult::RolledBack &&
        data[0] == 170 && data[1] == 170, "actor batch rollback");
    expect(applyActorHealth(plan, matches, write) == WriteResult::Confirmed &&
        data[0] == 200 && data[1] == 200, "actor health restore");
    expect(applyActorHealth(plan, matches, write) == WriteResult::Refused, "stale actor batch");
    data[0] = data[1] = 170;
    expect(applyActorHealth(plan, matches, [&](const ActorChange& actor, float from, float to) {
        if (actor.identity.index == 1) { data[0] = 150; return false; }
        return write(actor, from, to);
    }) == WriteResult::Uncertain && data[0] == 150, "overwrote intervening change");
    PlayerStateSession session;
    session.recordApplied(1, 299);
    session.requestAmmoRefresh();
    expect(!session.takeObservation(299) && session.ammoRefreshPending(), "early ammo check");
    expect(session.takeObservation(300) == 1 && !session.ammoRefreshPending(), "ammo check repeated");
}

static void worldChecks() {
    using namespace player11;
    auto player = sample();
    WorldFrame before;
    before.tick = player.tick;
    before.capacity = 20;
    before.entities = {{0, 7, 7, 100, 1, 0}, {2, 8, 8, 110, 0, 1},
        {4, 9, 9, 120, 0, 0}, {5, 10, 10, 130, 1, 2}};
    before.details = {{0, WorldKind::Actor, {1, 2, 3}, {0, 1, 2}, 150}, {5, WorldKind::Projectile}};
    expect(before.valid(), "valid world sample");
    auto after = before;
    after.entities[0].think = 2;
    after.entities[1].index = 3;
    after.entities[2].generation++;
    after.entities.pop_back();
    after.details.pop_back();
    after.details[0].health = 50;
    expect(after.valid(), "valid changed world");
    const auto changes = compareWorld(before, after);
    expect(changes.added == 1 && changes.missing == 2 && changes.replaced == 1 &&
        changes.activity == 1 && changes.changed == 1, "wrong branch comparison");
    player.world = std::make_shared<const WorldFrame>(before);
    PlayerStateSession session;
    expect(session.store(1, player), "save world sample");
    player.world = std::make_shared<const WorldFrame>(after);
    expect(session.store(2, player) && session.get(1)->world->details[0].health == 150 &&
        session.get(2)->world->details[0].health == 50, "world slot isolation");
    auto later = player.atTick(player.tick + 500);
    expect(later.valid() && !session.store(1, later) && session.get(1)->world->tick == before.tick,
        "stale world accepted as a fresh capture");
    after.details[0].velocity.x = std::numeric_limits<float>::infinity();
    expect(!after.valid(), "infinite movement");
    after = before;
    after.details[0].index = 1;
    expect(!after.valid(), "orphan detail accepted");
    after = before;
    after.entities[1].index = 0;
    expect(!after.valid(), "duplicate entity accepted");
    after = before;
    after.capacity = 5;
    expect(!after.valid(), "entity outside list");
    session.reset();
    expect(!session.get(1) && !session.get(2), "world survived map change");
}

static void switchChecks() {
    using namespace player11;
    WeaponRoster roster;
    expect(roster.add({10, 128, 0, true}) && roster.add({11, 256, 1, true}) &&
        roster.add({12, 384, -1, true}) && roster.add({13, 512, -1, false}), "weapon order");
    expect(!quickChanges(roster, {13, 10}) && !quickChanges(roster, {10, 20}) &&
        !quickChanges(roster, {10, 10}), "unavailable prior weapon");
    auto changes = quickChanges(roster, {11, 12});
    expect(changes && changes->size() == 3, "missing swap participant");
    int slots[4]{-2, 0, 1, -1};
    int fail = 2;
    auto matches = [&](uintptr_t address, int value) { return slots[address / 128] == value; };
    auto assign = [&](uintptr_t address, int value) {
        if (fail == 0) { fail = -1; return false; }
        --fail;
        slots[address / 128] = value;
        return true;
    };
    expect(applyQuickChanges(*changes, matches, assign) == WriteResult::RolledBack &&
        slots[1] == 0 && slots[2] == 1 && slots[3] == -1, "failed reorder changed inventory");
    expect(applyQuickChanges(*changes, matches, assign) == WriteResult::Confirmed &&
        slots[1] == -1 && slots[2] == 0 && slots[3] == 1, "incomplete quick slot restore");
    expect(applyQuickChanges(*changes, matches, assign) == WriteResult::Refused, "stale slot plan");
    constexpr uintptr_t player = 16, hand = player + hands, route = hand + 0xfa8 + 0x5ac;
    HandSampleMemory memory;
    auto put = [&](uintptr_t at, auto value) {
        std::memcpy(memory.data.data() + at, &value, sizeof(value));
    };
    HandPhase phase;
    phase.sampled = phase.updated = 100;
    phase.node = 137;
    phase.previous = 140;
    phase.pathIndex = 1;
    phase.pathSize = 4;
    phase.switching = true;
    auto held = [&](uint32_t token) {
        phase.held = token;
        for (auto at : {player + 0x3498, player + rightItem}) {
            put(at, token);
            put(at + 8, roster.resolve(token));
        }
    };
    held(11);
    put(route, int16_t{140});
    put(route + 2, int16_t{137});
    put(route + 4, int16_t{20});
    put(hand + 0x8850, uintptr_t{128});
    put(player + 0x6488, -1);
    put(player + 0x64d8, int64_t{-1});
    put(player + 0x64e0, int64_t{375085});
    auto active = [&] { return switchInProgress(memory, player, 100, roster, phase); };
    expect(active(), "lowering blocked by previous switch timer");
    put(hand + 0x8850, uintptr_t{384});
    expect(!active(), "wrong switch destination");
    held(10);
    phase.pathIndex = 2;
    phase.previous = 137;
    phase.node = 20;
    phase.switching = false;
    put(hand + 0x8850, uintptr_t{});
    expect(active(), "raise requires unrelated clip data");
    put(hand + 0x8c85, uint8_t{1});
    expect(!active(), "pending reset overwritten");
    put(hand + 0x8c85, uint8_t{});
    put(player + 0x3498, 11u);
    expect(!active(), "equipped and visible weapons disagree");
}

static void selectionChecks() {
    using namespace player11;
    auto first = sample();
    first.selection = WeaponSelection{10, 11};
    PlayerStateSession session;
    expect(session.store(1, first), "inventory selection capture");
    first.selection->previous = 10;
    expect(!session.store(1, first) && session.get(1)->selection->previous == 11, "duplicate selection");
    first.selection->primary = 0;
    expect(!first.valid(), "missing primary");
    WeaponRoster roster;
    expect(roster.add({10, 128, 0, true}) && roster.add({11, 256, 1, true}) &&
        roster.add({12, 512, -1, false}), "ordinary selection");
    expect(!roster.add({20, 600, 0, true}) && !roster.add({11, 800, -1, true}) &&
        !roster.add({18, 128, -1, true}), "ambiguous inventory");
    HandPhase phase;
    phase.held = 11;
    phase.switching = true;
    phase.sampled = phase.updated = 100;
    expect(roster.matches(phase), "destination already selected while lowering");
    phase.switching = false;
    expect(!roster.matches(phase), "unrelated item accepted");
    phase.held = 10;
    HandSampleMemory memory;
    constexpr uintptr_t player = 16;
    auto put = [&](uintptr_t at, auto value) {
        std::memcpy(memory.data.data() + player + at, &value, sizeof(value));
    };
    put(rightItem, 10u);
    put(rightItem + 8, uintptr_t{128});
    put(0x6488, -1);
    put(0x64d8, int64_t{-1});
    auto idle = [&] { return selectionReady(memory, player, 100, roster, phase); };
    expect(idle(), "idle selection rejected");
    phase.clips.emplace().leaves.push_back({4, "test/idle.md6anim", 0, 999960, 1, {1, 1, 1},
        -1, 1, 0, 121, 30, 1, 1});
    expect(savedIdle(roster.selected, phase) && !savedIdle({11, 10}, phase) && !savedIdle(roster.selected, {}),
        "idle detection");
    phase.clips->blending = 1;
    expect(!savedIdle(roster.selected, phase), "blend counted as idle");
    phase.clips->blending = 0;
    phase.clips->leaves.front().name = "test/bringdown.md6anim";
    expect(!savedIdle(roster.selected, phase), "transition counted as idle");
    phase.pathIndex = 2;
    phase.pathSize = 4;
    phase.clips->leaves.front().name = "test/bringup.md6anim";
    phase.clips->leaves.front().wrap = 0;
    expect(!idle() && selectionReady(memory, player, 100, roster, phase, true),
        "instant restore from a raising clip blocked");
    phase.clips->blending = 1;
    expect(!selectionReady(memory, player, 100, roster, phase, true), "conflicting blend accepted");
    phase.pathIndex = -1;
    phase.pathSize = 0;
    put(0x64e0, int64_t{101});
    expect(!idle(), "switch timer ignored");
    put(0x64e0, int64_t{100});
    phase.queued = true;
    expect(!idle(), "queued selection overwritten");
    phase.queued = false;
    put(0x6488, 0);
    expect(!idle(), "pending change overwritten");
    put(0x6488, -1);
    put(hands + 0x8850, uintptr_t{256});
    expect(!idle(), "next hand not empty");
    put(hands + 0x8850, uintptr_t{});
    expect(idle(), "selection did not recover");
    unsigned calls = 0, instantRequests = 0;
    auto choose = [&](uint32_t token, bool ready, std::optional<bool> result, bool confirmed, bool instant = true) {
        return choosePrimary(roster, {token, 0}, ready, [&](uintptr_t target) {
            ++calls;
            expect(target == 256, "wrong weapon");
            return result;
        }, [&](uintptr_t target) { return confirmed && target == 256; }, [&] {
            ++instantRequests;
            return instant;
        });
    };
    expect(choose(10, true, true, true) == SelectionResult::Current &&
        choose(11, false, true, true) == SelectionResult::Unavailable &&
        choose(12, true, true, true) == SelectionResult::Unavailable &&
        choose(13, true, true, true) == SelectionResult::Unavailable && calls == 0, "unexpected switch");
    expect(choose(11, true, true, true) == SelectionResult::Instant && calls == 1 && instantRequests == 1,
        "an equipped item must switch instantly regardless of saved clip");
    expect(choose(11, true, false, true) == SelectionResult::Refused &&
        choose(11, true, {}, true) == SelectionResult::Uncertain &&
        choose(11, true, true, false) == SelectionResult::Uncertain && calls == 4 && instantRequests == 1,
        "unconfirmed switch");
    expect(choose(11, true, true, true, false) == SelectionResult::Uncertain && instantRequests == 2,
        "never report normal weapon switching as a restore");
}

static void routeChecks() {
    using namespace player11;
    PlaybackWindow window{1, 0, 99, 99};
    for (int step = 1; step <= 60; ++step) {
        expect(!window.sample(98 + step, false), "same simulation time counted twice");
        expect(window.sample(99 + step, false) == (step == 1 || step == 10 || step == 60),
            "missed playback checkpoint");
    }
    expect(!window.active(), "stale playback window");
    window = {2, 0, 99, 99};
    expect(!window.sample(101, true) && !window.active(), "cancelled playback leaked");
    constexpr uintptr_t web = 0x100;
    HandSampleMemory m;
    auto put = [&](uintptr_t at, auto x) {
        std::memcpy(m.data.data() + web + at, &x, sizeof(x));
    };
    put(0x4cc, int16_t{40});
    put(0x600, int64_t{80});
    put(0x7a0, int64_t{100});
    put(0x5a8, int16_t{1});
    put(0x5ec, 3);
    put(0x5ac, int16_t{20});
    put(0x5ae, int16_t{40});
    put(0x5b0, int16_t{80});
    for (int i = 0; i < 11; ++i) put(0x6c4 + 16 * i, -1);
    put(0x6cc, int16_t{12});
    put(0x6ce, int16_t{15});
    put(0x6d4, 201);
    auto read = [&] { return sampleRoute(m, web, 40, 80, 100); };
    auto r = read();
    expect(r && r->pending() == 2 && r->events.front().state == 15 &&
        r->events.front().subWeb == 12 && r->events.front().number == 201 &&
        r->nodes == std::vector<int16_t>({20, 40, 80}), "incomplete route");
    HandPhase s;
    s.held = 9;
    s.node = 40;
    s.sampled = s.updated = 100;
    s.start = 80;
    s.pathSize = 3;
    s.pathIndex = 1;
    s.route = r;
    s.clips.emplace().leaves.push_back({2, "motion", 80, 999960, 1, {1, 1, 1}, -1, 1, 0, 20, 30, 0, 3});
    s.itemClips = s.clips;
    auto now = s;
    now.sampled = now.updated = 205;
    now.start = now.clips->leaves[0].start = now.itemClips->leaves[0].start = 180;
    expect(comparePlayback(s, now, 200) == PlaybackCheck::Aligned, "aligned clocks without named clips");
    now.itemClips->leaves[0].start++;
    expect(comparePlayback(s, now, 200) == PlaybackCheck::Clips, "item restarted while hands resumed");
    now.route->events[0].number++;
    expect(comparePlayback(s, now, 200) == PlaybackCheck::Route, "changed pending callback");
    now.held++;
    expect(comparePlayback(s, now, 200) == PlaybackCheck::Item, "wrong visible item");
    r->events.push_back(r->events.front());
    expect(!r->valid(40), "duplicate event slot");
    m.changed = web + 0x6ce;
    expect(!read(), "torn event state accepted");
    m.changed = 0;
    put(0x5ec, 33);
    expect(!read(), "oversized route");
    put(0x5ec, 3);
    put(0x5ae, int16_t{50});
    expect(!read(), "route points to a different node");
}

static void handPhaseChecks() {
    using namespace player11;
    HandSampleMemory memory;
    constexpr uintptr_t player = 16, hand = player + hands, web = hand + 0xfa8;
    auto put = [&](uintptr_t at, auto value) {
        std::memcpy(memory.data.data() + at, &value, sizeof(value));
    };
    put(hand + 0x338, player);
    put(web + 0x888, hand);
    put(player + rightItem, 321u);
    put(player + rightItem + 8, uintptr_t{128});
    put(hand + 0x8850, uintptr_t{256});
    put(web + 0x4cc, int16_t{212});
    put(web + 0x4ce, int16_t{20});
    put(web + 0x5a8, int16_t{1});
    put(web + 0x5ec, 4);
    put(web + 0x600, int64_t{1392208959});
    put(hand + 0x358 + 0x170 + 0x4b8, 3);
    put(hand + 0x2988 + 0x80 + 0x170 + 0x4b8, 7);
    auto sample = [&] { return sampleHandPhase(memory, player, 1392218533); };
    auto down = sample();
    expect(down && down->held == 321 && down->switching && !down->queued && down->node == 212 &&
        down->handsEvents.cursor == 3 && down->itemEvents.cursor == 7 &&
        down->describe().find("elapsedTicks=9574") != std::string::npos, "lowering keeps both event cursors");
    put(web + 0x5a8, int16_t{2});
    put(web + 0x4cc, int16_t{11});
    put(hand + 0x8850, uintptr_t{});
    put(player + rightItem, 654u);
    auto up = sample();
    expect(up && !up->switching && up->pathIndex == 2 && up->held == 654 && down->held == 321, "raise after model swap");
    for (auto addr : {web + 0x4cc, web + 0x600, web + 0x7a0, player + rightItem, hand + 0x8850,
        hand + 0x358 + 0x170 + 0x4b8, hand + 0x2988 + 0xcc0, web + 0x5a8}) {
        memory.changed = addr;
        memory.hits = 0;
        expect(!sample(), "torn animation read");
    }
    memory.changed = 0;
    put(web + 0x5ec, 33);
    expect(!sample(), "invalid route length");
    put(web + 0x5ec, 0);
    put(web + 0x5a8, int16_t{-1});
    expect(sample().has_value(), "idle route");
    put(web + 0x888, player);
    expect(!sample(), "wrong hands owner");
}

static void quickActionChecks() {
    PlayerStateSession session;
    auto first = sample();
    first.angles.z = -.3f;
    expect(first.valid(), "transient camera roll does not invalidate the player");
    auto tilted = first;
    tilted.angles.z = 181.f;
    expect(!tilted.valid(), "reject non-normalized camera roll");
    tilted.angles.z = std::numeric_limits<float>::quiet_NaN();
    expect(!tilted.valid(), "reject invalid camera roll");
    auto& phase = first.handPhase.emplace();
    phase.node = 42;
    phase.held = 9;
    phase.sampled = phase.updated = first.tick;
    phase.start = first.tick - 55000;
    first.selection = player11::WeaponSelection{17, 18};
    first.quickAction = player11::QuickAction{9, 17, first.tick + 5, -1, 0, false};
    expect(session.store(1, first), "record the temporary owner separately");
    const auto later = first.atTick(first.tick + 8765);
    expect(later.valid() && later.quickAction && later.quickAction->next == later.tick + 5 &&
        later.quickAction->switchBack == 0 && later.quickAction->missed == -1 &&
        first.quickAction->next == first.tick + 5, "rebase once and preserve sentinels");
    first.quickAction->next = first.tick + 3600000001LL;
    expect(!first.valid(), "reject implausible deadline");
    first.quickAction->next = 0;
    first.quickAction->missed = -2;
    expect(!first.valid(), "reject corrupt past sentinel");
    first.quickAction->missed = 0;
    phase.held = 18;
    expect(!first.valid(), "unrelated item in hand");
    phase.held = 17;
    expect(first.valid(), "ordinary primary with cooldown");
    first.quickAction->token = 17;
    expect(!first.valid(), "ambiguous temporary item");
    first.quickAction->token = 9;
    first.selection->primary = 20;
    expect(!session.store(1, first) && session.get(1)->quickAction->primary == 17,
        "do not replace a slot on mismatched primary");
}

static void phaseSlotChecks() {
    PlayerStateSession session;
    auto first = sample();
    auto& phase = first.handPhase.emplace();
    phase.node = 137;
    phase.pathIndex = 1;
    phase.pathSize = 4;
    phase.sampled = first.tick;
    phase.start = first.tick - 55000;
    phase.handsEvents.cursor = 3;
    phase.itemEvents.cursor = 2;
    expect(session.store(1, first), "record the exact phase");
    auto second = first;
    second.handPhase->node = 20;
    second.handPhase->pathIndex = 2;
    expect(session.store(2, second), "independent raising phase");
    const auto later = session.get(1)->atTick(first.tick + 50000);
    expect(later.handPhase && later.handPhase->elapsed() == 55000 && later.handPhase->node == 137 &&
        later.handPhase->handsEvents.cursor == 3 && later.handPhase->itemEvents.cursor == 2,
        "clock rebasing cannot age a diagnostic phase");
    expect(!session.store(2, later) && session.get(2)->handPhase->node == 20,
        "reject sample from a different simulation step without overwriting slot");
    ++phase.start;
    phase.itemEvents.ignoreEventTime = 2;
    expect(!session.store(1, first) && session.get(1)->handPhase->elapsed() == 55000,
        "reject invalid event flags");
    session.reset();
    expect(!session.get(1) && !session.get(2), "clear both phases on map change");
}

static void clipSampleChecks() {
    using namespace player11;
    HandClips data;
    data.blending = 1;
    data.leaves.push_back({8, "down", 100, 999960, .84f, {1, 1, 1}, -1, 1, 12, 16, 30, 0, 9});
    data.leaves.push_back({24, "up", 99000, 999960, .12f, {1, 1, 1}, -1, 1, 0, 36, 30, 0, 10});
    expect(data.valid(100000), "two distinct contributors");
    data.leaves.back().path = 16;
    expect(!data.valid(100000), "path descends through a playing clip");
    data.leaves.back().path = 8;
    expect(!data.valid(100000), "duplicate clip path");
    data.leaves.back().path = 24;
    data.leaves.back().weight = std::numeric_limits<float>::quiet_NaN();
    expect(!data.valid(100000), "invalid pose weight");
    data.leaves.back().weight = .12f;
    expect(!data.valid(98000), "clip started after sample");
    data.leaves.back().lastEventFrame = 100;
    expect(!data.valid(100000), "event frame outside clip");
}

static void freshChargeChecks(const player11::HandPhase& saved, const player11::BladeCharge& target,
    const player11::HandPhase& live, const player11::BladeCharge& current, int64_t anchor) {
    using namespace player11;
    idle_fixture::Image image;
    const uintptr_t player = 0x1000, weapon = 0x18000, decl = 0x1d000, models = 0x20000;
    const auto h = player + hands, web = h + 0xfa8, charge = weapon + 0x3140;
    image.web(web, models, 4, 138, live.sampled, live.elapsed());
    image.put(web + 0x5ac, int16_t{140});
    image.put(web + 0x5ae, int16_t{138});
    image.put(web + 0x5b0, int16_t{148});
    image.put(web + 0x6d4, 526);
    image.put(player + rightItem, live.held);
    image.put(player + rightItem + 8, weapon);
    image.put(weapon + 0xb0, player);
    image.put(weapon + 0x3310 + 984 + 8, decl);
    image.put(weapon + 0x19d0, 1);
    image.put(charge + 0x58, int64_t{-1});
    image.put(charge + 4, 2);
    image.put(charge, current.count);
    image.put(charge + 0x48, current.start);
    const auto& clip = live.clips->leaves.front();
    for (unsigned index : {0u, 3u}) {
        const uintptr_t root = 0x21000 + index * 0x1000;
        image.put(models + index * 128, root);
        image.stack(h + (index ? 0x2a08 : 0x358), root, live.sampled, index != 0);
        for (auto off : {0x400, 0x800}) {
            const bool background = index && off == 0x800;
            const auto leaf = root + off;
            image.put(root + (off == 0x400 ? 16 : 24), leaf);
            image.put(leaf, root);
            image.leaf(leaf, background ? live.start : clip.start, background ? 121 : 91, 0.f,
                off == 0x400 ? 1.f : 0.f);
            image.put(leaf + 0x1d, uint8_t(background));
            image.put(leaf + 0x1e, clip.counter);
            image.put(leaf + 0x40, background ? 1.f : clip.rate);
        }
    }
    auto resolve = [&](uintptr_t a) -> std::string {
        if (a == 0x21500) return clip.name;
        if (a == 0x24500) return current.model->leaves.front().name;
        if (a == 0x21900) return "md6/player/human/base/motion/cover/energy/gauss_rifle/wall_destroyer_charge.md6anim";
        if (a == 0x24900) return "md6/objects/weapons/energy/gauss_rifle/motion/player/human/base/core/idle.md6anim";
        return {};
    };
    auto prepare = [&] { return planWindup(image, player, saved, target, live, current, resolve, anchor); };
    const auto plan = prepare();
    expect(plan && plan->edits.size() == 6 && !plan->priorEvents &&
        plan->edits.front().after == anchor - saved.elapsed() && plan->edits.back().at == charge + 0x48 &&
        plan->edits.back().after == anchor - target.duration, "join charge and both models at load time");
    for (const auto& change : plan->edits)
        expect(change.width == 8 && (change.at < charge || change.at == charge + 0x48 ||
            change.at >= models), "do not fabricate threshold values or animation events");
    image.put(web + 0x6c4 + 16 * 2, 17);
    expect(!prepare(), "refuse an unrelated transition still queued after equip");
    image.put(web + 0x6c4 + 16 * 2, -1);
    expect(prepare().has_value(), "recover after the engine completes the transition");
    // A prior action's data can outlive that action. Exercise the same
    // freshly bound graph with an initialized, already owned list.
    constexpr uintptr_t storage = 0x30000;
    auto pending = current;
    pending.trigger = .9f;
    pending.values.assign(target.values.size(), 2.5f);
    image.put(charge + 0xb0, pending.trigger);
    image.put(charge + 0xb8, storage);
    image.put(charge + 0xc0, int(pending.values.size()));
    image.put(charge + 0xc4, int(pending.values.size()));
    for (size_t i = 0; i < pending.values.size(); ++i)
        image.put(storage + i * sizeof(float), pending.values[i]);
    ActionSample initial;
    initial.token = live.held;
    initial.eventPercent = pending.trigger;
    initial.eventValues = int(pending.values.size());
    image.put(charge + 0x48, int64_t{-1});
    auto capture = [&] { return priorActionEvent(image, weapon, initial, [] { return true; }); };
    const auto prior = capture();
    expect(prior && prior->values == pending.values, "capture prior event by value");
    image.put(charge + 0xc4, initial.eventValues - 1);
    expect(!capture(), "reject truncated event capacity");
    image.put(charge + 0xc4, initial.eventValues);
    unsigned reads = 0;
    expect(!priorActionEvent(image, weapon, initial, [&] {
        if (++reads == 3) image.put(storage, 3.f);
        return true;
    }), "reject torn event read");
    image.put(storage, pending.values.front());
    image.put(charge + 0x48, current.start);
    expect(!capture(), "do not reclassify active event as previous");
    image.put(charge + 0x70, current.duration);
    image.put(charge + 0x78, current.lastDuration);
    image.put(charge + 0x10, current.percent);
    image.put(charge + 0x80, current.last);
    auto resume = [&](const PriorActionEvent* event) {
        return planWindup(image, player, saved, target, live, pending, resolve, anchor, event);
    };
    expect(!resume(nullptr), "reject unproven event");
    auto changed = *prior;
    changed.token++;
    expect(!resume(&changed), "reject other event owner");
    changed = *prior;
    changed.values.front() += 1.f;
    expect(!resume(&changed), "reject intervening event");
    image.put(storage, 4.f);
    expect(!resume(&*prior), "recheck live list after sampling");
    image.put(storage, pending.values.front());
    const auto transfer = resume(&*prior);
    expect(transfer && transfer->eventOwner == weapon && transfer->eventList == storage &&
        transfer->edits.size() == 21, "include existing event payload with progress and clocks");
    const auto untouched = image.bytes;
    auto same = [&](const WindupEdit& edit, int64_t value) {
        return edit.at + edit.width <= image.bytes.size() &&
            !std::memcmp(image.bytes.data() + edit.at, &value, edit.width);
    };
    size_t writes = 0, fail = 0;
    auto exchange = [&](const WindupEdit& edit, int64_t before, int64_t after) {
        if (++writes == fail || !same(edit, before)) return false;
        std::memcpy(image.bytes.data() + edit.at, &after, edit.width);
        return true;
    };
    for (fail = 1; fail <= transfer->edits.size(); ++fail) {
        writes = 0;
        expect(applyWindup(*transfer, same, exchange) == (fail == 1 ? WriteResult::Refused :
            WriteResult::RolledBack) && image.bytes == untouched, "partial event write must roll back");
    }
    writes = fail = 0;
    expect(applyWindup(*transfer, same, exchange) == WriteResult::Confirmed, "apply event and time together");
    int64_t duration = 0;
    float percent = 0, threshold = 0;
    uintptr_t originalList = 0;
    expect(image.get(charge + 0x70, duration) && duration == target.duration + live.sampled - anchor &&
        image.get(charge + 0x10, percent) && percent == float(duration) / target.nominal &&
        image.get(charge + 0xb0, threshold) && threshold == target.trigger &&
        image.get(charge + 0xb8, originalList) && originalList == storage &&
        !std::memcmp(image.bytes.data() + storage, target.values.data(), target.values.size() * sizeof(float)),
        "saved parameters, time delta and native allocation");
    image.bytes = untouched;
    image.put(charge + 0xb0, 0.f);
    image.put(charge + 0xc0, 0);
    expect(prepare().has_value(), "recover clock-only path");
    image.put(web + 0x6d4, 525);
    expect(!prepare(), "reject a different pending animation event");
}

static void windupChecks() {
    using namespace player11;
    auto sample = [](int64_t tick, int64_t age, int64_t clipAge, int64_t duration, float frame) {
        HandPhase h;
        h.node = 138;
        h.previous = 140;
        h.pathSize = 3;
        h.pathIndex = 1;
        h.held = 11023;
        h.sampled = h.updated = tick;
        h.start = tick - age;
        h.handsEvents = {0, tick, tick, 0, 0};
        h.itemEvents = {0, tick, tick, 0, 1};
        h.clips.emplace().leaves.push_back({2,
            "md6/player/human/base/motion/core/energy/gauss_rifle/destroyer_charge.md6anim",
            tick - clipAge, 999960, 1, {1,1,1}, -1, 1.516667f, frame, 91, 30, 0, 10});
        BladeCharge b;
        b.token = h.held;
        b.mode = 1;
        b.state = 2;
        b.previous = 1;
        b.playing = b.fx = 1;
        b.start = tick - duration;
        b.duration = b.lastDuration = duration;
        b.nominal = 1999920;
        b.percent = b.last = float(duration) / b.nominal;
        b.model = h.clips;
        b.model->leaves.front().name =
            "md6/objects/weapons/energy/gauss_rifle/motion/player/human/base/core/destroyer_charge.md6anim";
        if (b.percent > .33334f) b.values.resize(10);
        return std::make_pair(h, b);
    };
    auto [saved, target] = sample(784645516, 539883, 539770, 544268, 24);
    auto [live, current] = sample(793822651, 1165601, 1165331, 1169600, 53);
    expect(seekableWindup(saved, target, live, current), "observed charge rewind");
    expect(!seekableWindup(live, current, saved, target), "future slot");
    auto [middle, mid] = sample(956856447, 1227924, 1227652, 1231907, 55);
    auto [later, late] = sample(955000000, 1656111, 1655896, 1660000, 75);
    mid.trigger = .334008f;
    late.trigger = .33465f;
    expect(seekableWindup(later, late, middle, mid), "restore later charge and matching item pose");
    auto [early, low] = sample(960000000, 539883, 539770, 544268, 24);
    expect(!seekableWindup(later, late, early, low), "cannot create missing event list");
    auto [created, initial] = sample(960000000, 4600, 4490, 8600, 0);
    freshChargeChecks(later, late, created, initial, 959987000);
    expect(joiningWindup(later, late, created, initial, 959987000) &&
        !seekableWindup(later, late, created, initial), "allow clock-only join on a freshly created graph");
    expect(!joiningWindup(later, late, created, initial, 959999990) &&
        !joiningWindup(later, late, created, initial, 959000000), "old, stale or unrelated graph rejected");
    initial.values.resize(10);
    expect(!joiningWindup(later, late, created, initial, 959987000), "cannot replace native threshold values");
    initial.values.clear();
    created.queued = true;
    expect(!joiningWindup(later, late, created, initial, 959987000), "queued switch wins over join");
    auto [second, repeated] = sample(961000000, 1656111, 1655896, 1660000, 75);
    repeated.trigger = late.trigger;
    expect(seekableWindup(middle, mid, second, repeated), "restore earlier slot after forward seek");
    expect(!seekableWindup(later, late, second, repeated), "no time jump for identical clocks");
    mid.trigger = 0;
    expect(!seekableWindup(later, late, middle, mid), "uninitialized fire threshold");
    mid.trigger = .334008f;
    middle.itemEvents.ignoreEventTime = 0;
    expect(!seekableWindup(later, late, middle, mid), "old event cursor would replay skipped sounds");
    middle.itemEvents.ignoreEventTime = 1;
    middle.queued = true;
    expect(!seekableWindup(later, late, middle, mid), "queued switch wins over seek");
    IdleBinding binding;
    binding.start(1, 200);
    expect(!binding.take(200, false) && binding.take(205, false) && !binding.take(205, false) &&
        binding.take(217, false) && binding.anchor == 200 && binding.attempts == 2, "model and charge offset");
    expect(!binding.take(231, true) && !binding.slot, "new command cancels model binding");
    binding.start(2, 200);
    expect(binding.take(205, false) && binding.take(210, false) && binding.take(215, false) &&
        !binding.take(220, false) && !binding.slot, "bounded model retry");
    binding.start(1, 200);
    expect(!binding.take(199, false) && !binding.slot, "clock reversal cancels binding");
    auto loop = saved;
    loop.node = 148;
    loop.previous = 138;
    loop.pathIndex = -1;
    loop.pathSize = 0;
    loop.start = loop.sampled - 2101818;
    expect(staleChargeAction(loop, saved, loop.sampled), "full hold must give way to a partial charge");
    auto exiting = live;
    exiting.node = 149;
    exiting.previous = 148;
    expect(staleChargeAction(exiting, saved, exiting.sampled), "interrupt release while the meter reads empty");
    exiting.node = 152;
    exiting.previous = 138;
    expect(staleChargeAction(exiting, saved, exiting.sampled), "interrupt the shot recovery path");
    exiting.node = 150;
    exiting.previous = 148;
    exiting.pathSize = 4;
    expect(staleChargeAction(exiting, saved, exiting.sampled), "recoil may use a longer path");
    idle_fixture::Image graph;
    constexpr uintptr_t web = 0x1000, decl = 0x4000, nodes = 0x8000;
    graph.put(web + 0x358, decl);
    graph.put(decl + 0x78, nodes);
    graph.put(decl + 0x80, 257);
    graph.put(decl + 0x84, 257);
    for (int16_t index : {138, 148, 149, 150, 151, 152, 153, 154}) {
        const uintptr_t info = 0x10000 + index * 64;
        graph.put(nodes + index * 8, info);
        graph.put(info + 0x30, index);
        graph.put(info + 0x32, int16_t{6});
        graph.put(info + 0x34, int16_t{17});
        graph.put(web + 0x4cc, index);
        expect(sameHandSubweb(graph, web, index, 138), "accept every verified phase of the same subweb");
        if (index == 138) continue;
        graph.put(info + 0x32, int16_t{7});
        expect(!sameHandSubweb(graph, web, index, 138), "reject foreign action even at a familiar index");
    }
    expect(!sameHandSubweb(graph, web, -1, 138) && !sameHandSubweb(graph, web, 154, 257),
        "invalid subweb indices");
    exiting.queued = true;
    expect(!staleChargeAction(exiting, saved, exiting.sampled) &&
        !staleChargeAction(live, saved, live.sampled), "no reset on queued switch or matching charge");
    auto full = target;
    full.state = 3;
    full.previous = 2;
    full.start = loop.sampled - 4088525;
    full.duration = full.lastDuration = full.nominal;
    full.percent = full.last = 1;
    full.trigger = current.trigger = .33465f;
    full.values.resize(10);
    for (auto* clip : {&loop.clips->leaves.front(), &full.model->leaves.front()}) {
        clip->name.replace(clip->name.find("charge."), 7, "charge_idle.");
        clip->wrap = 1;
        clip->start = loop.start;
        clip->frames = 23;
        clip->rate = 1;
        clip->lastEventFrame = 19;
    }
    expect(finishableWindup(loop, full, live, current), "ordinary windup to saved full charge");
    current.values.clear();
    expect(!finishableWindup(loop, full, live, current), "missing live event storage");
    current.values.resize(10);
    current.once = 999960;
    expect(!seekableWindup(saved, target, live, current), "one-shot charge override");
    current.once = -1;
    current.model->leaves.front().start++;
    expect(!seekableWindup(saved, target, live, current), "desynchronized item");
    WindupPlan plan;
    plan.add(8, current.duration, target.duration);
    plan.add(16, current.percent, target.percent);
    plan.add(20, 10, 0);
    int64_t values[]{plan.edits[0].before, plan.edits[1].before, plan.edits[2].before};
    auto index = [&](const WindupEdit& x) { return &x - plan.edits.data(); };
    auto matches = [&](const WindupEdit& x, int64_t v) { return values[index(x)] == v; };
    bool reject = true;
    auto change = [&](const WindupEdit& x, int64_t expected, int64_t desired) {
        if (!matches(x, expected) || (reject && x.at == 20)) return false;
        values[index(x)] = desired;
        return true;
    };
    expect(applyWindup(plan, matches, change) == WriteResult::RolledBack &&
        values[0] == current.duration && values[1] == plan.edits[1].before && values[2] == 10,
        "windup partial update");
    reject = false;
    expect(applyWindup(plan, matches, change) == WriteResult::Confirmed && values[0] == target.duration &&
        values[1] == plan.edits[1].after && !values[2], "charge scalar transaction");
}

static void bladeAndIdleChecks() {
    using namespace player11;
    auto state = sample();
    auto& h = state.handPhase.emplace();
    h.held = 9;
    h.node = 148;
    h.updated = h.sampled = state.tick;
    auto& b = state.blade.emplace();
    b.token = h.held;
    b.mode = 1;
    b.state = 3;
    b.start = 100;
    b.nominal = b.duration = 99990;
    b.percent = 1;
    b.playing = b.fx = 1;
    b.values = {800.667f, 16.6667f, 1.66667f, 1, .333333f, .333333f, .333333f, .292038f, 1, 0};
    b.model.emplace().leaves.push_back({2, "loop", 90000, 999960, 1, {1,1,1}, -1, 1, 0, 23, 30, 1, 0});
    expect(state.valid() && matchingFullCharge(b, b), "full blade charge");
    auto partial = b;
    partial.percent = .99f;
    expect(!matchingFullCharge(b, partial), "partial charge treated as full");
    b.token++;
    expect(!state.valid(), "different item charged");
    b.token--;
    b.values[0] = std::numeric_limits<float>::quiet_NaN();
    expect(!state.valid(), "invalid event value");
    b.values.resize(BladeCharge::limit + 1, 0.f);
    b.values[0] = 0;
    expect(!state.valid(), "oversized event list");
    IdlePlan plan;
    plan.check.tick = 100;
    plan.check.start = 40;
    plan.clocks = {{8, 20, 40}, {16, 20, 40}, {24, 20, 40}};
    int64_t times[4]{0,20,20,20};
    auto matches = [&](uintptr_t address, int64_t v) { return times[address/8] == v; };
    int stop = 3;
    auto exchange = [&](uintptr_t address, int64_t oldValue, int64_t newValue) {
        if (!matches(address, oldValue) || address/8 == size_t(stop)) return false;
        times[address/8] = newValue;
        return true;
    };
    expect(applyIdleClocks(plan, matches, exchange) == WriteResult::RolledBack &&
        times[1] == 20 && times[2] == 20, "failed seek split graph");
    stop = 0;
    expect(applyIdleClocks(plan, matches, exchange) == WriteResult::Confirmed &&
        times[1] == 40 && times[2] == 40 && times[3] == 40, "clock group");
    expect(applyIdleClocks(plan, matches, exchange) == WriteResult::Refused, "stale seek");
}

static void actorAnimationChecks() {
    using namespace player11;
    HandSampleMemory memory;
    constexpr uintptr_t base = 0x1000, entity = 0x2000, stack = entity + 0xc20;
    constexpr uintptr_t owner = 0x9000, web = owner + 0x9870, list = 0x4200;
    constexpr uintptr_t model = 0x4400, leaf = 0x4500, anim = 0x4600, data = 0x4700;
    WorldObject id{12, 3600, 3, aiEntityTable, 2, 0};
    auto put = [&](uintptr_t at, auto value) {
        std::memcpy(memory.data.data() + at, &value, sizeof(value));
    };
    put(entity, base + aiEntityTable);
    put(entity + 0x58a0, owner);
    put(web, base + aiWebTable);
    put(web + 0x888, entity);
    put(stack + 0x168, id.id);
    put(stack + 0x640, list);
    put(stack + 0x648, 2);
    put(list + 8, web);
    put(web + 0x4cc, int16_t{2});
    put(web + 0x600, int64_t{10000});
    put(web + 0x7a0, int64_t{99999});
    for (int i = 0; i < 11; ++i) put(web + 0x6bc + 8 + 16 * i, i == 2 ? 17 : -1);
    put(web + 0x3a0, model);
    put(web + 0x3a8, 1);
    put(model, leaf);
    put(leaf + 0xc, uint8_t{2});
    put(leaf + 0x10, anim);
    put(leaf + 0x18, 1.f);
    put(leaf + 0x28, int64_t{11000});
    put(leaf + 0x40, 1.f);
    put(leaf + 0x44, 3);
    put(leaf + 0x50, int64_t{999960});
    put(leaf + 0x58, uint8_t{1});
    put(leaf + 0x59, uint8_t{3});
    put(anim + 0x78, data);
    put(data + 0x10, uint16_t{86});
    put(data + 0x12, uint16_t{30});
    auto read = [&] {
        return sampleActorAnimation(memory, base, entity, id, 100000, [](uintptr_t) { return "idle"; });
    };
    auto phase = read();
    expect(phase && phase->node == 2 && phase->pending == 4 && phase->sync.size() == 1 &&
        phase->sync[0].data == 3 && phase->sync[0].flags == 3 && phase->clips.leaves[0].start == 11000,
        "actor phase or sync information missing");
    for (auto addr : {entity + 0x58a0, stack + 0x168, list + 8, web + 0x4ce, web + 0x6bc + 8 + 32,
            stack + 0x170 + 0x4b8, leaf + 0x44, leaf + 0x59, leaf + 0x28}) {
        memory.changed = addr;
        memory.hits = 0;
        expect(!read(), "unstable AI animation read");
    }
    memory.changed = 0;
    put(list, web);
    expect(!read(), "duplicate AI stack binding");
    put(list, uintptr_t{});
    put(owner + 0x12cf1, uint8_t{1});
    expect(!read(), "AI task in progress");
    auto snapshot = sample();
    snapshot.actorAnimations.push_back(*phase);
    expect(!snapshot.valid(), "actor phase without identity");
    auto frame = std::make_shared<WorldFrame>();
    frame->tick = snapshot.tick;
    frame->capacity = 20;
    frame->entities.push_back(id);
    frame->details.push_back({id.index, WorldKind::Actor, {}, {}, 200});
    snapshot.world = frame;
    expect(snapshot.valid() && snapshot.atTick(120000).valid(), "lost world time when rebasing");
    snapshot.actorAnimations.push_back(*phase);
    expect(!snapshot.valid(), "duplicate actor phase");
    snapshot.actorAnimations.pop_back();
    frame->details[0].kind = WorldKind::Pickup;
    expect(!snapshot.valid(), "actor phase associated with pickup");
    frame->details[0].kind = WorldKind::Actor;
    snapshot.actorAnimations[0].updated = 100001;
    expect(!snapshot.atTick(120000).valid(), "actor from future accepted after rebase");
    snapshot.actorAnimations[0] = *phase;
    snapshot.actorAnimations[0].sync.clear();
    expect(!snapshot.valid(), "unpaired animation sync metadata");
}

static void clipReaderChecks() {
    using namespace player11;
    HandSampleMemory memory;
    constexpr uintptr_t player = 16, hand = player + hands, web = hand + 0xfa8;
    constexpr uintptr_t model = 0x1000, tree = 0x2000, a = 0x2100, b = 0x2200;
    auto put = [&](uintptr_t at, auto value) {
        std::memcpy(memory.data.data() + at, &value, sizeof(value));
    };
    put(hand + 0x338, player);
    put(web + 0x888, hand);
    put(web + 0x3a0, model);
    put(web + 0x3a8, 52);
    put(model, tree);
    put(model + 0x78, uint8_t{1});
    put(tree + 0x10, a);
    put(tree + 0x18, b);
    for (auto leaf : {a, b}) {
        put(leaf + 0x0c, uint8_t{2});
        put(leaf + 0x10, leaf + 0x1000);
        put(leaf + 0x18, leaf == a ? .839224f : .120785f);
        put(leaf + 0x28, int64_t{leaf == a ? 100 : 400000});
        put(leaf + 0x30, 1.f);
        put(leaf + 0x34, 1.f);
        put(leaf + 0x38, 1.f);
        put(leaf + 0x3c, -1.f);
        put(leaf + 0x40, 1.f);
        put(leaf + 0x48, leaf == a ? 12.f : 0.f);
        put(leaf + 0x50, int64_t{999960});
        put(leaf + 0x1078, leaf + 0x2000);
        put(leaf + 0x2010, uint16_t{36});
        put(leaf + 0x2012, uint16_t{30});
    }
    auto read = [&] {
        return sampleHandClips(memory, player, 408079, [&](uintptr_t anim) {
            return anim == a + 0x1000 ? "down" : "up";
        });
    };
    const auto both = read();
    expect(both && both->leaves.size() == 2 && both->leaves[0].name == "down" &&
        both->leaves[0].lastEventFrame == 12 && both->leaves[1].path == 3 &&
        both->leaves[1].weight == .120785f, "crossfade retains both clips");
    for (auto addr : {model, tree + 0x18, a + 0x28, b + 0x48, web + 0x7a0}) {
        memory.changed = addr;
        memory.hits = 0;
        expect(!read(), "reused graph while sampling");
    }
    memory.changed = 0;
    put(tree + 0x10, tree);
    expect(!read(), "cycle in clip graph");
    put(tree + 0x10, a);
    put(a + 0x18, 0.f);
    const auto visible = read();
    expect(visible && visible->leaves.size() == 1 && visible->leaves.front().name == "up", "hidden leaf skipped");
    put(web + 0x380, 3);
    expect(!read(), "unverified base model");
}

static void heldChecks() {
    using player11::HeldActions;
    using player11::PendingHold;
    PendingHold pending{2, 1000000, 1300000, 1};
    expect(!pending.take(1000000, 1, true) && !pending.take(1100000, 1, true) &&
        !pending.take(1200000, 1, true) && !pending.take(1299999, 1, true) &&
        pending.take(1300000, 1, true) && !pending.take(1300001, 1, true),
        "continuation waits through consecutive updates and fires only once at the saved deadline");
    for (int reason = 0; reason < 5; ++reason) {
        pending = {2, 1000000, reason == 4 ? 4000000 : 1005000, 1};
        const auto now = reason == 0 ? 999999 : reason == 1 ? 1200000 : 1005000;
        expect(!pending.take(now, reason == 2 ? 0 : 1, reason != 3) && !pending.slot,
            "clock reversal, gap, changed mode, lost permission or stale deadline cancels continuation");
    }
    pending = {1, 1000, -1, 0};
    expect(!pending.take(1000, 0, true) && pending.take(1001, 0, true),
        "even a ready action needs a new simulation step after reset");
    constexpr auto mask = HeldActions::weapon | HeldActions::forward;
    expect(HeldActions{mask}.forEquippedItem(false).buttons == HeldActions::forward &&
        HeldActions{mask}.forEquippedItem(true).buttons == mask, "never resume attack or mod on a different owner");
    PlayerStateSession session;
    auto value = sample();
    expect(!session.input.enabled() && !value.held, "new session has no artificial presses");
    value.held = HeldActions{1ull << 22};
    expect(!session.store(1, value), "dash cannot be replayed");
    value.held = HeldActions{HeldActions::mod | HeldActions::forward};
    expect(session.store(1, value) && !session.input.active.buttons, "capture while OFF does not apply input");
    session.input.set(true);
    expect(session.input.enabled() && !session.input.active.buttons, "enabling waits for load");
    session.input.active = *value.held;
    session.input.set(false);
    expect(!session.input.active.buttons && session.get(1)->held->buttons == value.held->buttons,
        "disable clears live input without changing saved input");
    session.input.set(true);
    session.input.active = *value.held;
    session.beginLoad(2, 0);
    expect(!session.input.active.buttons, "a different load clears previous held actions");
    using H = HeldActions;
    player11::InputSample live{};
    live.tick = 10;
    live.buttons = 1ull << 22;
    auto& input = session.input;
    input.begin(value.held);
    auto merged = input.merge(live);
    expect(merged.buttons == (live.buttons | H::mod | H::forward) && merged.forward == 127 &&
        merged.held().buttons == value.held->buttons && live.forward == 0, "mask only adds held actions");
    live.right = 65;
    live.buttons |= H::mod;
    merged = input.merge(live);
    expect(merged.right == 65 && merged.forward == 127 && input.active.buttons == H::forward,
        "real press takes over only its action");
    live.buttons = H::back;
    live.forward = -127;
    merged = input.merge(live);
    expect(merged.forward == -127 && merged.buttons == H::back && !input.active.buttons,
        "physical release and opposite direction are final");
    input.begin(value.held);
    live.inhibited = 1;
    expect(input.merge(live).buttons == live.buttons && !input.active.buttons, "inhibited input cancels");
    live.inhibited = 0;
    input.set(false);
    input.begin(value.held);
    expect(input.merge(live).buttons == live.buttons && !input.active.buttons, "OFF stays transparent");
    input.set(true);
    input.begin(value.held);
    input.begin({});
    expect(!input.active.buttons && input.status().find("no input in slot") != std::string::npos,
        "legacy slots never reuse the previous input");
    session.reset();
    expect(!session.input.enabled() && !session.get(1), "reset leaves no latch behind");
}

int main() {
    modelClockChecks();
    moduleActionChecks();
    perkChecks();
    heldChecks();
    windupChecks();
    bladeAndIdleChecks();
    idleChecks(expect);
    actorAnimationChecks();
    clipReaderChecks();
    clipSampleChecks();
    actorChecks();
    worldChecks();
    switchChecks();
    selectionChecks();
    handPhaseChecks();
    blendObserverChecks();
    sync_fixture::checks(expect);
    syncEventChecks();
    sync_seek_fixture::checks();
    syncCueChecks();
    syncCancelChecks();
    populationChecks();
    traversalChecks();
    traversalAlignedChecks();
    traversalPoseChecks();
    syncStartChecks();
    syncTraversalChecks();
    syncHistoryChecks();
    syncTransferChecks();
    graphTailChecks(expect);
    markerHistoryChecks();
    loopChecks(expect);
    routeChecks();
    eventQueueChecks(expect);
    quickActionChecks();
    phaseSlotChecks();
    rapidLoadChecks();
    dashWaitChecks();
    queuedEquipmentChecks();
    sessionChecks();
    scalarChecks();
    abilityChecks();
    hudChecks();
    meterChecks();
    vitalChecks();
    previewChecks();
    puts("PASS: player slots, scalar restore, identity, clock, HUD counters, health, armor, equipment, dash, Blood Punch, Crucible and screenshot checks.");
}
