#include "../src/encounter_execution_model.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <thread>

static void check(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--protocol-sample") {
        EncounterExecutionSnapshot sample;
        sample.request = {1234, 12, 3, 1700000000000ull, std::string(32, 'a')};
        sample.captured = 1700000000100ull;
        sample.phase = "live";
        sample.map = "synthetic_map";
        sample.world = "1:2";
        sample.script = 2;
        sample.quality = "exact";
        EncounterExecutionEvent event;
        event.script = 2;
        event.event = 7;
        event.name = "syntheticEvent";
        event.target = "manager";
        event.quality = "exact";
        event.enabled = 1;
        event.clientDisabled = 0;
        event.arguments = {{"i", "int", "int", "ffffffffffffffff", "", "exact"},
            {"f", "float", "float", "3f800000", "", "exact"}, {"b", "bool", "bool", "0000000000000001", "", "exact"},
            {"s", "char*", "string", encounterExecutionBytes("literal"), "literal", "exact"},
            {"e", "idEntity*", "entity", encounterExecutionBytes("spawn_group"), "spawn_group", "exact"}};
        sample.events.push_back(event);
        sample.dispatches.push_back({1, 1700000000090ull, 2, 7, "syntheticEvent", "returned", "exact"});
        sample.bindings.push_back({"12:3:2:16383:0", "exact", 1});
        sample.enums.push_back({"eEncounterSpawnType_t", "ENCOUNTER_SPAWN_IMP", 8, "exact"});
        std::ofstream output(argv[2], std::ios::binary | std::ios::trunc);
        output << serializeEncounterExecution(sample);
        return output ? 0 : 1;
    }
    EncounterExecutionLedger ledger;
    auto admit = [&](uintptr_t object, uintptr_t vtable, int32_t number, uint64_t occurrence) {
        ledger.registration(object, vtable, number, occurrence, ledger.beginRegistration(object));
    };
    ledger.reset("world:manager:session");
    EncounterExecutionEvent event;
    event.script = 2;
    event.event = 7;
    event.name = "maintainAICount";
    event.target = "manager";
    event.quality = "exact";
    event.enabled = 1;
    event.clientDisabled = 0;
    event.arguments.push_back({"i", "int", "int", "0000000000000003", "", "exact"});
    const auto occurrence = ledger.begin("world:manager:session", event, 1000);
    check(occurrence != 0, "observed dispatch receives occurrence");
    admit(100, 200, 0x3fff, occurrence);
    admit(101, 201, 0x3fff, occurrence);
    ledger.finish(occurrence, true);
    EncounterExecutionSnapshot snapshot;
    ledger.copy(snapshot, {{100, 200, 0x3fff, "C:0", ledger.version(100)}, {101, 201, 0x3fff, "C:1", ledger.version(101)}});
    check(snapshot.bindings.size() == 2 && snapshot.dispatches.size() == 1, "one authored dispatch can create multiple commands");
    check(snapshot.dispatches[0].observed == 1000 && snapshot.dispatches[0].status == "returned", "dispatch time retained, return is not completion");
    const auto receipt = ledger.version(100);
    ledger.retire(100);
    admit(100, 200, 0x3fff, occurrence);
    EncounterExecutionSnapshot reused;
    ledger.copy(reused, {{100, 200, 0x3fff, "C:0", receipt}});
    check(reused.bindings.empty(), "cross-thread identical pointer reuse after C read cannot join a newer registration to the old command row");
    const auto oldRegistration = ledger.beginRegistration(104);
    ledger.retire(104);
    const auto newRegistration = ledger.beginRegistration(104);
    ledger.registration(104, 204, 0x3fff, occurrence, newRegistration);
    ledger.registration(104, 204, 0x3fff, occurrence, oldRegistration);
    check(ledger.version(104) == newRegistration, "late post-original registration cannot overwrite a newer destruction/re-registration receipt");
    auto text = serializeEncounterExecution(snapshot);
    check(text.find("T\t2\t7\t0\t105\tint\tint\t0000000000000003") != std::string::npos, "wire canonical format tag is numeric ASCII and exact bits");
    ledger.retire(100);
    check(!ledger.binding(100, 200, 0x3fff, "new-key"), "destruction invalidates identical address/type/objectNumber reuse");
    admit(101, 201, 0x3fff, 0);
    check(!ledger.binding(101, 201, 0x3fff, "new-key"), "registration outside observed dispatch never inherits provenance");
    const auto restarted = ledger.begin("world:manager:session", event, 1100);
    check(restarted > occurrence, "repeated/restarted source event has a distinct occurrence");
    admit(102, 202, 0x3fff, restarted);
    event.arguments[0].hex = "0000000000000004";
    const auto changed = ledger.begin("world:manager:session", event, 1200);
    check(changed > restarted && !ledger.binding(102, 202, 0x3fff, "old"), "changed loaded descriptor withdraws old occurrence bindings");
    snapshot = {};
    ledger.copy(snapshot);
    check(snapshot.quality == "partial" && snapshot.dispatches.size() == 1, "changed descriptor cannot rewrite old execution history");
    ledger.reset("new-world:manager:session");
    check(!ledger.begin("world:manager:session", event, 1300), "late dispatch from old world cannot populate new ledger");
    snapshot = {};
    ledger.copy(snapshot);
    check(snapshot.dispatches.empty(), "world change clears earlier execution");
    EncounterInspectorRequest sameIdentity{1234, 12, 3, 1000, std::string(32, 'a')};
    check(encounterExecutionContextKey(sameIdentity, "map_a", "1:2") != encounterExecutionContextKey(sameIdentity, "map_b", "1:2"),
        "same world addresses/manager/token cannot alias different map names");
    std::thread a([&] { for (unsigned i = 0; i < 400; ++i) ledger.begin("new-world:manager:session", event, 2000 + i); });
    std::thread b([&] { for (unsigned i = 0; i < 400; ++i) ledger.begin("new-world:manager:session", event, 3000 + i); });
    a.join();
    b.join();
    snapshot = {};
    ledger.copy(snapshot);
    check(snapshot.dispatches.size() == 512 && snapshot.quality == "partial", "concurrent observation history is bounded and marked partial");
    for (size_t i = 1; i < snapshot.dispatches.size(); ++i) check(snapshot.dispatches[i].occurrence > snapshot.dispatches[i - 1].occurrence, "occurrences remain monotone across threads");
    std::puts("Encounter execution ledger checks passed.");
}
