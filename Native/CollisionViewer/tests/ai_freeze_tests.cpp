#include "../src/ai_freeze_session.h"
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

static void expect(bool value, const char* message) {
    if (!value) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}
struct Fixture {
    LevelIdentity level{100, 200, "game/sp/test"};
    EntityReference target{300, 100, 400, 5, 6, "idAI2"};
    AiFreezeObservation observed{700, 800, 900, 1000, 0, 0, 0, 0, true, false, 1100};
    bool valid = true, accepts = true, thawDelivered = true;
    unsigned reads = 0, freezes = 0, thaws = 0;
    EntityReference thawed;
    AiFreezeSession session;
    AiFreezeOperations operations() {
        return {
            [this](const EntityReference& ref) -> std::optional<AiFreezeObservation> {
                ++reads;
                if (!valid) return {};
                if (ref.address != target.address || ref.id != target.id || ref.generation != target.generation) return AiFreezeObservation{};
                return observed;
            },
            [this](const EntityReference&) { ++freezes; return accepts; },
            [this](const EntityReference& ref, const AiFreezeObservation&) { ++thaws; thawed = ref; return thawDelivered; }
        };
    }
    void start() { session.request(true, level, target, 0, operations()); }
    void poll(uint64_t now = 100, bool available = true) { session.poll(level, now, available, operations()); }
};
int main() {
    {
        Fixture f; f.start();
        expect(f.freezes == 1 && f.session.ownsTarget() && f.session.status().find("waiting") != std::string::npos,
            "accepted engine request is pending, not claimed observed");
        f.session.request(true, f.level, {301, 100, 401, 7, 8, "idAI2"}, 50, f.operations());
        expect(f.freezes == 1, "one tracked actor cannot silently be replaced by another aimed actor");
        f.observed.frozen = true; f.poll();
        expect(f.session.status().find("Observed engine") == 0, "freeze success requires an observed freeze state");
        f.session.request(false, f.level, {}, 150, f.operations());
        expect(f.thaws == 1 && f.thawed.address == f.target.address, "thaw uses tracked identity after reticle moved away");
        f.poll(200); f.poll(6000);
        expect(f.thaws == 1 && f.session.ownsTarget(), "unobserved thaw does not claim success or retry the engine call");
        f.observed.frozen = false; f.poll(6100);
        expect(!f.session.ownsTarget() && f.session.status().find("Observed thaw") == 0, "observed thaw releases ownership");
    }
    for (unsigned kind = 0; kind < 4; ++kind) {
        Fixture f;
        switch (kind) { case 0: f.observed.icy = 1; break; case 1: f.observed.microwave = 2; break;
            case 2: f.observed.sacrifice = 3; break; default: f.observed.bfg = 1; }
        f.start(); f.session.request(false, f.level, {}, 50, f.operations());
        expect(!f.session.ownsTarget() && !f.freezes && !f.thaws, "pre-existing freeze of any type must never be owned or thawed");
    }
    {
        Fixture f; f.observed.frozen = true; f.start();
        f.session.request(false, f.level, {}, 50, f.operations());
        expect(!f.session.ownsTarget() && !f.freezes && !f.thaws, "pre-existing generic ExecuteFreezeAction must remain unowned");
    }
    for (bool script : {false, true}) {
        Fixture f;
        if (script) f.observed.scriptFrozen = true; else f.observed.forced = true;
        f.start();
        expect(!f.session.ownsTarget() && !f.freezes, "pre-existing script or blackboard freeze must remain unowned");
    }
    {
        Fixture f; f.start(); f.observed.forced = true;
        f.session.request(false, f.level, {}, 50, f.operations());
        expect(f.thaws == 1 && f.session.ownsTarget() && f.session.unverified(), "early cancel restores its flag but retains pending event ownership");
        f.observed.forced = false; f.poll(100);
        expect(f.thaws == 1 && f.session.ownsTarget(), "cleared flag alone cannot prove a queued freeze event has exited");
        f.observed.frozen = true; f.poll(150);
        expect(f.thaws == 2, "later observed pending FreezeAction receives one actual FSM thaw");
        f.observed.frozen = false; f.poll(200);
        expect(!f.session.ownsTarget(), "ownership clears after observed generic exit and restored flag");
    }
    {
        Fixture f; f.start(); f.observed.frozen = true; f.observed.forced = true; f.poll();
        f.session.request(false, f.level, {}, 150, f.operations());
        f.observed.frozen = false; f.poll(200);
        expect(f.session.ownsTarget(), "generic exit without restored owned blackboard flag is not completed thaw");
        f.observed.forced = false; f.poll(250);
        expect(!f.session.ownsTarget(), "both generic exit and logical flag restoration confirm thaw");
    }
    {
        Fixture f; f.accepts = false; f.start();
        expect(f.freezes == 1 && !f.session.ownsTarget(), "immune/rejected freeze takes no ownership");
    }
    {
        Fixture f; f.start(); f.session.request(false, f.level, {}, 100, f.operations()); f.poll(6000, false);
        expect(f.session.ownsTarget() && !f.thaws && f.session.status().find("not observed") != std::string::npos,
            "delayed freeze remains tracked without unsafe generic thaw or false success");
        f.observed.frozen = true; f.poll(6100, false);
        expect(f.thaws == 1, "delayed owned freeze is restored when observed after companion exit");
    }
    {
        Fixture f; f.start(); f.observed.frozen = true; f.poll(); f.poll(150, false); f.poll(200, false);
        expect(f.thaws == 1, "companion exit requests restoration once on the same game callback");
    }
    {
        Fixture f; f.start(); f.observed.frozen = true; f.observed.microwave = 1; f.poll(100, false);
        expect(!f.thaws && f.session.ownsTarget(), "an unrelated freeze type withholds thaw");
        f.observed.microwave = 0; f.poll(200, false);
        expect(f.thaws == 1, "restoration resumes only after unrelated freeze is absent");
    }
    {
        Fixture f; f.start(); f.observed.frozen = true; f.poll();
        f.valid = false; f.poll(200, false);
        expect(f.session.ownsTarget() && !f.thaws && f.session.unverified(), "temporary observation failure retains restoration ownership without mutation");
        f.valid = true; f.poll(250, true);
        expect(f.thaws == 1, "restoration requested during companion loss survives an unavailable observation and recovers");
    }
    for (unsigned change = 1; change < 5; ++change) {
        Fixture f; f.start(); f.observed.frozen = true; f.poll();
        switch (change) { case 0: f.valid = false; break; case 1: ++f.target.generation; break;
            case 2: f.observed.alive = false; break; case 3: ++f.observed.controller; break;
            default: ++f.observed.fsmAddress; }
        f.poll(200, false);
        expect(!f.session.ownsTarget() && !f.thaws, "invalid/reused/dead/changed controller targets must never receive thaw calls");
    }
    {
        Fixture f; f.start(); unsigned before = f.reads; ++f.level.world; f.poll(100, false);
        expect(!f.session.ownsTarget() && f.reads == before && !f.thaws, "world changes discard stale targets before any dereference");
    }
    {
        Fixture f; f.start(); f.observed.frozen = true; f.poll(); f.thawDelivered = false;
        f.session.request(false, f.level, {}, 150, f.operations()); f.poll(200); f.poll(10000);
        expect(f.thaws == 1 && f.session.ownsTarget() && f.session.status().find("could not be confirmed") != std::string::npos,
            "failed/partial engine thaw is unverified and is never automatically repeated");
    }
    {
        GlobalAiFreezeSession global;
        LevelIdentity level{100, 200, "game/sp/test"};
        std::unordered_map<uint32_t, AiFreezeObservation> actors;
        std::unordered_map<uint32_t, unsigned> freezes, thaws;
        std::unordered_map<uint32_t, uintptr_t> thawedSlots;
        unsigned reads = 0;
        auto target = [&](uint32_t id, uint32_t generation = 1) { return EntityReference{300 + id, 100, 400 + id * 32, id, generation, "idAI2"}; };
        auto add = [&](uint32_t id, int icy = 0) { actors[id] = {700 + id, 800 + id, 900, 1000 + id, icy, 0, 0, 0, true, false, 1100 + id}; };
        AiFreezeOperations operations{
            [&](const EntityReference& ref) -> std::optional<AiFreezeObservation> { ++reads; return actors.at(ref.id); },
            [&](const EntityReference& ref) { ++freezes[ref.id]; return ref.id != 4; },
            [&](const EntityReference& ref, const AiFreezeObservation&) { ++thaws[ref.id]; thawedSlots[ref.id] = ref.slot; return true; }
        };
        global.request(true, level); add(1); add(2, 2);
        expect(global.consider(target(1), 0, operations) == AiFreezeAdmission::Requested, "global mode admits living clear actors");
        expect(global.consider(target(2), 0, operations) == AiFreezeAdmission::Skipped && !freezes[2], "global mode preserves actors already frozen by the game");
        actors[1].frozen = true; global.poll(level, 100, true, operations);
        add(3);
        expect(global.consider(target(3), 150, operations) == AiFreezeAdmission::Requested, "new spawns are admitted while global mode stays on");
        expect(global.consider(target(1), 150, operations) == AiFreezeAdmission::Skipped && freezes[1] == 1, "repeated scans cannot refreeze owned actors");
        actors[3].frozen = true;
        global.request(false, level);
        auto relocated = target(1); relocated.slot += 10000;
        global.consider(relocated, 180, operations, false);
        unsigned before = reads;
        global.poll(level, 200, true, operations, 1);
        expect(reads - before == 1 && thaws[1] + thaws[3] == 1, "restoration honors the explicit actor budget");
        global.poll(level, 250, true, operations, 1);
        expect(thaws[1] == 1 && thaws[3] == 1 && !thaws[2], "global off thaws only owned actors, including new spawns");
        expect(thawedSlots[1] == relocated.slot, "verified list relocation can refresh an owned slot even while global mode is off");
        add(5);
        expect(global.consider(target(5), 260, operations) == AiFreezeAdmission::Skipped && !freezes[5], "global off stops admitting new actors immediately");
        actors[1].frozen = actors[3].frozen = false;
        global.poll(level, 300, true, operations);
        expect(!global.tracking(), "observed restoration releases the global collection");
        global.request(true, level); add(4);
        expect(global.consider(target(4), 350, operations) == AiFreezeAdmission::Rejected, "engine immunity is reported separately from successful freeze");
        expect(global.consider(target(4), 400, operations) == AiFreezeAdmission::Skipped && freezes[4] == 1, "immune identities are not repeatedly forced each scan");
        expect(global.consider(target(4, 2), 450, operations) == AiFreezeAdmission::Rejected && freezes[4] == 2, "new generations are distinct from a previous immune actor");
        actors[5].icy = 0;
        global.consider(target(5), 500, operations); actors[5].frozen = true;
        global.poll(level, 550, false, operations);
        expect(!global.active() && thaws[5] == 1, "companion exit disables global admission and requests owned restoration");
        before = reads; ++level.world; global.poll(level, 600, false, operations, 0);
        expect(!global.active() && !global.tracking() && reads == before, "global map/world change switches off and never dereferences old actors");
    }
    puts("PASS: global AI freeze, new spawns, bounded ownership/restoration and failure paths (synthetic engine callbacks)");
}
