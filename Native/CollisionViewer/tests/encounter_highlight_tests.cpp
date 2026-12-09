#include "../src/encounter_highlight_model.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

static void check(bool accepted, const char* message) {
    if (!accepted) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}
int main() {
    const std::string token(32, 'a');
    const auto text = "#LABPLUS_ENCOUNTER_HIGHLIGHT_REQUEST_V1\t12\t1000\t" + token + "\t1\tpin\tmap\t100:200\t8\t3\t9\t4\tidEncounterTrigger_Commit";
    const auto request = parseEncounterHighlightRequest(text, 12, 1000);
    check(request && request->target == 9 && request->managerGeneration == 3 && request->revision == 1, "scoped owner/revision/world/manager/target request");
    auto other = *request; ++other.targetGeneration;
    check(!sameEncounterHighlightSelection(*request, other), "a matching token and revision cannot authorize another target generation");
    other = *request; other.created = 1100;
    check(sameEncounterHighlightSelection(*request, other), "lease renewal preserves the full selected identity without reselecting it");
    EncounterHighlightLease lease;
    check(bool(lease.update(request)) && bool(lease.update(other)), "same selection renews its own lease");
    lease.update({}, 1100, false);
    other.created = 1200;
    check(bool(lease.update(other)), "temporary unreadability withdraws geometry but permits a fresh owned renewal");
    lease.update({});
    check(!lease.update(other), "late renewal cannot revive a cleared revision");
    ++other.revision;
    check(bool(lease.update(other)), "new explicit selection can reacquire its owner's lease");
    auto foreign = other; foreign.token = std::string(32,'b'); foreign.revision = 1;
    check(bool(lease.update(foreign)) && !lease.update(other), "foreign takeover retires the earlier owner's renewal");
    check(!parseEncounterHighlightRequest(text, 13, 1000) && !parseEncounterHighlightRequest(text, 12, 4001), "wrong PID and expired lease rejected");
    auto future = text; future.replace(future.find("1000"), 4, "2001");
    check(!parseEncounterHighlightRequest(future, 12, 0), "excessively future request rejected");
    check(!parseEncounterHighlightRequest(text + "\textra", 12, 1000) && !parseEncounterHighlightRequest(text + "\n", 12, 1000), "extra or control-bearing input rejected");
    auto invalid = text; invalid.replace(invalid.find("100:200"), 7, "100:0");
    check(!parseEncounterHighlightRequest(invalid, 12, 1000), "unknown world cannot acquire a render lease");
    EncounterHighlightFrame frame; frame.request = *request; frame.captured = 1000; frame.status = "ready"; frame.geometry = "bounds";
    const float box[]{-1,-2,-3,1,2,3}; std::copy(std::begin(box), std::end(box), frame.bounds);
    std::vector<Vertex> vertices;
    appendEncounterHighlightBounds(vertices, frame);
    check(vertices.size() == 24, "one selected AABB emits exactly twelve independent edges without Viewer scene data");
    for (const auto& vertex : vertices) check(vertex.color[0] == 1 && vertex.color[3] == 1 && vertex.texcoord[0] == -1, "bounds line payload remains an ordinary world vertex");
    frame.bounds[3] = frame.bounds[0]; vertices.clear(); appendEncounterHighlightBounds(vertices, frame);
    check(vertices.empty(), "zero extent never becomes a misleading outline");
    frame.bounds[3] = std::numeric_limits<float>::infinity(); appendEncounterHighlightBounds(vertices, frame);
    check(vertices.empty(), "nonfinite bounds never reach Vulkan vertices");
    frame.detail = "Bounds only\nnot an exact surface";
    const auto ack = serializeEncounterHighlight(frame);
    check(ack.find("\t1\tready\tmap\t100:200\t8\t3\t9\t4\tidEncounterTrigger_Commit\tbounds\t") != std::string::npos &&
        ack.find("Bounds only not an exact surface") != std::string::npos, "ack preserves full scoped identity and explicit approximation");
    puts("PASS: encounter highlight protocol bounds, lease and isolated selected-target geometry.");
}
