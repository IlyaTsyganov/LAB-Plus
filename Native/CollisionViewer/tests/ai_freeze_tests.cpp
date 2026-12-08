#include "../src/ai_freeze_session.h"
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

static void expect(bool value, const char* message) {
    if (!value) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}
static AiFreezeObservation baseline(uintptr_t seed = 0) {
    AiFreezeObservation value;
    value.volatileAddress = 700 + seed; value.controller = 800 + seed; value.controllerVtable = 900;
    value.fsmAddress = 1000 + seed; value.blackboard = 1100 + seed; value.alive = true;
    value.physicsVtable = 1200; value.physicsWorld = 1300; value.physicsBodyId = uint32_t(seed + 1);
    return value;
}
struct Fixture {
    LevelIdentity level{100, 200, "game/sp/test"};
    EntityReference target{300, 100, 400, 5, 6, "idAI2"};
    AiFreezeObservation observed = baseline();
    bool valid = true, accepts = true, thawDelivered = true, advancing = true;
    unsigned reads = 0, freezes = 0, thaws = 0;
    EntityReference thawed;
    AiFreezeSession session;
    AiFreezeOperations operations() {
        return {
            [this](const EntityReference& ref) -> std::optional<AiFreezeObservation> {
                ++reads; if (!valid) return {};
                if (ref.address != target.address || ref.id != target.id || ref.generation != target.generation) return AiFreezeObservation{};
                return observed;
            },
            [this](const EntityReference&) { ++freezes; return accepts; },
            [this](const EntityReference& ref, const AiFreezeObservation&) { ++thaws; thawed = ref; return thawDelivered; },
            [this] { return advancing; }
        };
    }
    void start() { session.request(true, level, target, 0, operations()); }
    void frozen() { observed.frozen = true; observed.animationPauseTime = 500; }
    void poll(uint64_t now = 100, bool available = true) { session.poll(level, now, available, operations()); }
};
int main() {
    {
        AiFreezeGameClockGate clock; LevelIdentity a{1, 2, "map"}, b{1, 3, "map"};
        expect(!clock.observe(a, 100) && !clock.observe(a, 100), "first/equal game ticks never authorize mutation");
        expect(clock.observe(a, 101), "advancing scaled gameplay time authorizes this callback");
        expect(!clock.observe(a, 99) && !clock.observe(a, std::nullopt) && !clock.observe(a, 103), "reversal/missing sample resets clock proof");
        expect(!clock.observe(b, 104) && clock.observe(b, 105), "world change requires fresh consecutive coherent samples");
        expect(!clock.observe({}, 106), "unloaded level cannot authorize writes");
    }
    {
        Fixture f; f.start();
        expect(f.freezes == 1 && f.session.ownsTarget() && !f.session.observedFreeze(), "native delivery is pending until effects observed");
        f.observed.frozen = true; f.poll();
        expect(!f.session.observedFreeze(), "script flag alone must not claim complete animation effect");
        f.frozen(); f.poll(); expect(f.session.observedFreeze(), "native script plus animation observed");
        f.session.request(false, f.level, {}, 150, f.operations());
        expect(f.thaws == 1 && f.thawed.address == f.target.address, "global off uses tracked actor after reticle moved");
        f.poll(200); f.poll(6000);
        expect(f.thaws == 1 && f.session.ownsTarget(), "unobserved thaw retained without unsafe retries");
        f.observed.frozen = false; f.poll(6100);
        expect(f.session.ownsTarget() && f.session.unverified(), "script OFF with paused animation is partial thaw, never complete success");
        f.observed.animationPauseTime = -1; f.poll(6200);
        expect(!f.session.ownsTarget(), "observed native script OFF releases ownership");
    }
    {
        Fixture f; f.start(); f.frozen(); f.poll();
        f.observed.animationPauseTime = -1; f.poll(200);
        expect(!f.session.observedFreeze() && f.session.unverified() && f.freezes == 1,
            "lost animation pause removes observed count and reports uncertainty without stealing a second pause");
        f.session.request(false, f.level, {}, 250, f.operations());
        expect(f.thaws == 1, "script ownership can still be restored after menu animation pause changes");
    }
    for (unsigned kind = 0; kind < 7; ++kind) {
        Fixture f;
        switch (kind) { case 0: f.observed.icy = 1; break; case 1: f.observed.microwave = 2; break;
            case 2: f.observed.sacrifice = 3; break; case 3: f.observed.bfg = 1; break;
            case 4: f.observed.genericFrozen = true; break; case 5: f.observed.forced = true; break; default: f.observed.frozen = true; }
        f.start(); f.session.request(false, f.level, {}, 50, f.operations());
        expect(!f.session.ownsTarget() && !f.freezes && !f.thaws, "pre-existing game/script/BB/authored/environment freeze remains unowned");
    }
    for (unsigned kind = 0; kind < 6; ++kind) {
        Fixture f;
        switch (kind) { case 0: f.observed.duration = 1; break; case 1: f.observed.boundFrozen = 1; break;
            case 2: f.observed.boundOverride = 1; break; case 3: f.observed.damageScale = 0; break; case 4: f.observed.damageScale = 0.5f; break; default: f.observed.freezeFx = 123; }
        f.start(); expect(!f.freezes && !f.session.ownsTarget(), "native pre-existing timer/binding/damage state is not overwritten");
    }
    {
        Fixture f; f.observed.animationPauseTime = 123; f.start();
        expect(!f.freezes && f.session.waitingForUnpaused(), "pre-existing animation pause defers without taking ownership");
        f.observed.animationPauseTime = -1; f.start();
        expect(f.freezes == 1, "unpaused actor can be admitted on later scan");
    }
    {
        Fixture f; f.advancing = false; f.start(); expect(!f.freezes && f.session.waitingForUnpaused(), "paused gameplay defers admission");
        f.advancing = true; f.start(); f.frozen(); f.poll();
        f.advancing = false; f.session.request(false, f.level, {}, 150, f.operations());
        expect(!f.thaws && f.session.restoring(), "off in paused console queues restoration without waking actor early");
        f.advancing = true; f.poll(200); expect(f.thaws == 1, "restoration follows actual gameplay clock advancement");
    }
    {
        Fixture f; f.start(); f.frozen(); f.poll();
        f.observed.animationPauseTime += 200; f.session.request(false, f.level, {}, 150, f.operations());
        expect(f.thaws == 1, "menu animation timestamp changes are not invented exclusive ownership tokens");
    }
    for (unsigned kind = 0; kind < 5; ++kind) {
        Fixture f; f.start(); f.frozen(); f.poll();
        switch (kind) { case 0: f.observed.duration = 3; break; case 1: f.observed.damageScale = 0; break;
            case 2: f.observed.freezeFx = 123; break; case 3: f.observed.boundFrozen = 1; break; default: f.observed.icy = 1; }
        f.session.request(false, f.level, {}, 150, f.operations()); expect(!f.thaws && f.session.ownsTarget(), "changed external freeze parameters withhold thaw");
    }
    {
        Fixture f; f.start(); f.session.request(false, f.level, {}, 50, f.operations());
        expect(!f.session.ownsTarget() && !f.thaws, "synchronous native flag already OFF has no future authored event to cancel");
    }
    {
        Fixture f; f.start(); f.frozen(); f.poll(); f.valid = false; f.poll(200, false);
        expect(f.session.ownsTarget() && !f.thaws && f.session.unverified(), "unavailable observation preserves ownership without mutation");
        f.valid = true; f.poll(250); expect(f.thaws == 1, "companion-loss restoration survives transient read failure");
    }
    for (unsigned kind = 0; kind < 8; ++kind) {
        Fixture f; f.start(); f.frozen(); f.poll();
        switch (kind) { case 0: ++f.target.generation; break; case 1: f.observed.alive = false; break;
            case 2: ++f.observed.controller; break; case 3: ++f.observed.fsmAddress; break;
            case 4: ++f.observed.volatileAddress; break; case 5: ++f.observed.blackboard; break;
            case 6: ++f.observed.physicsWorld; break; default: ++f.observed.physicsBodyId; }
        f.poll(200, false); expect(!f.thaws && !f.session.ownsTarget(), "retired native identity cannot receive thaw");
    }
    {
        Fixture f; f.start(); unsigned before = f.reads; ++f.level.world; f.poll(100, false);
        expect(!f.session.ownsTarget() && f.reads == before && !f.thaws, "world change discards before stale dereference");
    }
    {
        Fixture f; f.start(); f.frozen(); f.poll(); f.thawDelivered = false;
        f.session.request(false, f.level, {}, 150, f.operations());
        expect(f.thaws == 1 && f.session.ownsTarget() && !f.session.unverified(), "pre-call thaw guard failure is known not delivered");
        f.thawDelivered = true; f.poll(200);
        expect(f.thaws == 2 && f.session.ownsTarget(), "safe not-delivered thaw retries when guards recover");
        f.poll(250); expect(f.thaws == 2, "delivered native thaw is never repeated while observation pending");
        f.observed.frozen = false; f.observed.animationPauseTime = -1; f.poll(300);
        expect(!f.session.ownsTarget(), "recovered delivery requires observed script/animation thaw before releasing ownership");
    }
    {
        GlobalAiFreezeSession global; LevelIdentity level{100, 200, "map"};
        std::unordered_map<uint32_t, AiFreezeObservation> actors;
        std::unordered_map<uint32_t, unsigned> freezes, thaws;
        std::unordered_map<uint32_t, uintptr_t> thawedSlots;
        unsigned reads = 0;
        auto target = [&](uint32_t id, uint32_t generation = 1) { return EntityReference{300 + id, 100, 400 + id * 32, id, generation, "idAI2"}; };
        auto add = [&](uint32_t id) { actors[id] = baseline(id); };
        AiFreezeOperations operations{
            [&](const EntityReference& ref) -> std::optional<AiFreezeObservation> { ++reads; return actors.at(ref.id); },
            [&](const EntityReference& ref) { ++freezes[ref.id]; return ref.id != 4; },
            [&](const EntityReference& ref, const AiFreezeObservation&) { ++thaws[ref.id]; thawedSlots[ref.id] = ref.slot; return true; }, {}
        };
        global.request(true, level); add(1); add(2); actors[2].animationPauseTime = 5;
        expect(global.consider(target(2), 0, operations) == AiFreezeAdmission::Skipped && global.deferredCount() == 0,
            "paused admission is transient, never added to permanent rejected identities");
        expect(global.status().find("waiting-paused=1") != std::string::npos, "paused actors have explicit waiting diagnostics");
        actors[2].animationPauseTime = -1;
        expect(global.consider(target(2), 50, operations) == AiFreezeAdmission::Requested && global.status().find("waiting-paused=0") != std::string::npos,
            "console ON while paused admits same actor after resume");
        global.consider(target(1), 50, operations);
        actors[1].frozen = actors[2].frozen = true; actors[1].animationPauseTime = actors[2].animationPauseTime = 10;
        global.poll(level, 100, true, operations);
        add(3); expect(global.consider(target(3), 150, operations) == AiFreezeAdmission::Requested, "new spawns included while global stays ON");
        actors[3].frozen = true; actors[3].animationPauseTime = 10;
        global.request(false, level); auto relocated = target(1); relocated.slot += 10000; global.consider(relocated, 180, operations, false);
        unsigned before = reads; global.poll(level, 200, true, operations, 1);
        expect(reads - before == 1 && thaws[1] + thaws[2] + thaws[3] == 1, "restoration honors explicit actor budget");
        global.poll(level, 250, true, operations); expect(thaws[1] == 1 && thaws[2] == 1 && thaws[3] == 1, "OFF restores only owned actors");
        expect(thawedSlots[1] == relocated.slot, "verified list relocation refreshes owned slot while OFF");
        actors[1].frozen = actors[2].frozen = actors[3].frozen = false;
        actors[1].animationPauseTime = actors[2].animationPauseTime = actors[3].animationPauseTime = -1; global.poll(level, 300, true, operations);
        expect(!global.tracking(), "observed OFF releases global collection");
        global.request(true, level); add(4);
        expect(global.consider(target(4), 350, operations) == AiFreezeAdmission::Deferred, "native delivery failure is separately reported");
        global.consider(target(4), 400, operations); expect(freezes[4] == 2, "safe not-delivered actor stays retryable after transient second-read/pause change");
        global.consider(target(4, 2), 450, operations); expect(freezes[4] == 3, "new generations remain independently retryable");
        before = reads; ++level.world; global.poll(level, 500, false, operations, 0);
        expect(!global.active() && !global.tracking() && reads == before, "world reconciliation precedes scans and old pointer reads");
    }
    puts("PASS: native script freeze ownership, pause/clock deferral, new spawns, bounded restore and failures (synthetic callbacks)");
}
