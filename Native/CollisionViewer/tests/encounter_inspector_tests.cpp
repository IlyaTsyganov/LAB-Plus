#include "../src/encounter_inspector_model.h"
#include <cstdlib>
#include <iostream>

static void check(bool passed, const char* message) {
    if (!passed) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
int main() {
    const std::string prefix = "#LABPLUS_ENCOUNTER_INSPECTOR_REQUEST_V1\t12\t1000\t";
    const std::string token(32, 'a');
    const auto request = prefix + token + "\t42\t7\n";
    const auto valid = parseEncounterInspectorRequest(request, 12, 1000);
    check(valid && valid->manager == 42 && valid->generation == 7 && valid->token == token, "exact request identity and token");
    check(parseEncounterInspectorRequest(request, 12, 5000).has_value(), "TTL inclusive boundary");
    check(!parseEncounterInspectorRequest(request, 12, 5001), "expired request rejected");
    check(!parseEncounterInspectorRequest(request, 13, 1000), "foreign process rejected");
    check(!parseEncounterInspectorRequest(prefix + std::string(32, 'A') + "\t42\t7", 12, 1000), "noncanonical token rejected");
    check(!parseEncounterInspectorRequest(request + "extra", 12, 1000), "extra rows rejected");
    check(!parseEncounterInspectorRequest(prefix + token + "\t4294967296\t7", 12, 1000), "overflow manager identity rejected");
    check(!parseEncounterInspectorRequest("#LABPLUS_ENCOUNTER_INSPECTOR_REQUEST_V1\t12\t18446744073709551616\t" + token + "\t42\t7", 12, 1000), "overflow epoch rejected");
    check(!parseEncounterInspectorRequest(prefix + token + "\t42\t7\tignored", 12, 1000), "extra columns rejected");
    check(!parseEncounterInspectorRequest("#LABPLUS_ENCOUNTER_INSPECTOR_REQUEST_V1\t12\t2001\t" + token + "\t42\t7", 12, 1000), "future request rejected");
    std::istringstream readable(request);
    check(readEncounterInspectorRequestRecord(readable, 12, 1000).has_value(), "production bounded stream reader accepts the exact request");
    struct GrowingStream : std::streambuf {
        std::streamsize requestedBytes = 0;
        std::streamsize xsgetn(char* output, std::streamsize length) override {
            requestedBytes += length;
            std::fill_n(output, size_t(length), 'x');
            return length;
        }
    } growing;
    std::istream growingInput(&growing);
    check(!readEncounterInspectorRequestRecord(growingInput, 12, 1000) && growing.requestedBytes == 513,
        "actual read stays bounded even if a concurrent publisher supplies unbounded data");

    EncounterInspectorSnapshot snapshot;
    snapshot.request = *valid;
    snapshot.captured = 1234;
    snapshot.phase = "live";
    snapshot.map = "test_map";
    snapshot.world = "1:2";
    snapshot.managerName = "manager\tname";
    snapshot.detail = "Unknown is not zero\nor completion.";
    EncounterInspectorCommand command;
    command.key = "42:7:1:100:0";
    command.kind = "maintain";
    command.type = "idEncounterEvent_MaintainAICount";
    command.target = 3;
    command.progress = 8;
    command.budget = -1;
    command.tracked = 2;
    snapshot.commands.push_back(command);
    EncounterInspectorActor actor;
    actor.id = 99;
    actor.generation = 4;
    actor.name = "same-name-is-not-identity";
    actor.health = 0;
    actor.state = "alive"; // A live boss phase can have zero component health.
    snapshot.actors.push_back(actor);
    const auto text = serializeEncounterInspector(snapshot);
    std::istringstream input(text);
    std::string line;
    check(bool(std::getline(input, line)) && std::count(line.begin(), line.end(), '\t') == 12, "13-field header");
    check(line.find("manager name") != std::string::npos && line.find("Unknown is not zero or completion.") != std::string::npos, "literal metadata cannot inject rows");
    check(bool(std::getline(input, line)) && std::count(line.begin(), line.end(), '\t') == 14, "15-field command row");
    check(line.find("\t3\t8\t-1\t2\t-1\t-1\t-1\tunknown\t") != std::string::npos, "cumulative, budget, tracked, unknown flags remain distinct");
    check(bool(std::getline(input, line)) && std::count(line.begin(), line.end(), '\t') == 10, "11-field actor row");
    check(line.find("\t0\t?\talive\t") != std::string::npos, "zero HP, unknown maximum and explicit alive state preserved");
    check(!std::getline(input, line), "exact bounded snapshot rows");
    snapshot.commands.resize(129);
    check(serializeEncounterInspector(snapshot).empty(), "command output bound enforced");
    snapshot.commands.clear();
    snapshot.actors.resize(2049);
    check(serializeEncounterInspector(snapshot).empty(), "actor output bound enforced");
    std::cout << "PASS: encounter inspector request identity/TTL, copied wire contracts, unknown values and output bounds (no game calls).\n";
}
