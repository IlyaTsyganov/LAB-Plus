#include "../src/sync_target_presentation.h"
#include <cstdio>
#include <cstdlib>
#include <type_traits>

#if defined(_WINDOWS_) || defined(VK_VERSION_1_0)
#error Presentation must not import Win32, the process reader or Vulkan.
#endif

static_assert(std::is_same_v<decltype(&SyncCandidatePresentation::update),
    void (SyncCandidatePresentation::*)(const SyncTargetFrame&, uint64_t)>);

static void require(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static void textContracts() {
    SyncTargetFrame frame;
    require(syncPositionGuideLines(frame) == std::vector<std::string>{
        "LAB Plus | Glory Kill", "Automatic: aim at an enemy", "Status: No matching preview for this aim" },
        "an unavailable target keeps the compact automatic HUD contract");
    frame.retainedTarget = true;
    require(syncPositionGuideLines(frame)[2] == "Status: Reference  -  aim at the enemy to refresh",
        "a retained reference uses its explicit status before other availability checks");

    frame = {};
    frame.action = 1;
    frame.selectedAnimation = "cut_front_01";
    frame.chainsawAnimations = { "cut_front_01" };
    frame.hasChainsaw = true;
    SyncChainsawRule rule;
    rule.name = "cut_front_01";
    rule.audit.matched = true;
    rule.audit.family = "zombie_tier1";
    rule.audit.enemy = "Zombie";
    frame.chainsawRules = { rule };
    require(syncPositionGuideLines(frame) == std::vector<std::string>{
        "LAB Plus | Chainsaw", "Target: Zombie", "Selected: Front 01 / 02 (random)",
        "Status: Preview unavailable for current conditions", "Front variant is chosen randomly at activation" },
        "audited random-front variants retain their label, enemy and activation caveat in order");

    frame = {};
    frame.spheres = {
        { { 0, 4, 1 }, .3f, "shape", 1, true, "head" },
        { { 0, 4, 0 }, .3f, "shape", 2, true, "chest" }
    };
    frame.animationRules = {
        { "kill_head", 0, { 1, true, { "head" } }, { true, true, "native/head", "zombie_tier1", "Zombie" } },
        { "kill_unknown", 0, {}, { true, false, "native/unknown", "", "" } }
    };
    const auto hints = syncAnimationDisplayHints(frame);
    require(hints.size() == 2 && hints[0].animation == "kill_head" && hints[0].enemy == "Zombie" &&
        hints[0].aim == "Aim at head | top left" && hints[1].animation == "kill_unknown" &&
        hints[1].enemy.empty() && hints[1].aim == "Aim rules unavailable for this variant",
        "display hints retain authoring order, audited names and unavailable aim metadata");
    auto blueOnly = std::make_shared<SyncAimPartMesh>();
    blueOnly->known = true;
    blueOnly->quadrantFill = { { 0, 0, 0 } };
    frame.aimPartMesh = blueOnly;
    require(syncPositionGuideLines(frame).back() == "Aim at a highlighted body area",
        "a visible blue-only aim patch keeps the body-area instruction");
}

static void invariantDistanceText() {
    SyncTargetFrame frame;
    frame.action = 1;
    frame.selectedAnimation = "cut_test";
    frame.chainsawAnimations = { "cut_test" };
    frame.hasChainsaw = true;
    frame.facing.axis[0] = frame.facing.axis[4] = frame.facing.axis[8] = 1;
    frame.ranges.known = true;
    frame.ranges.chainsawTarget = 10;
    frame.ranges.ignoreQuickLunge = true;
    frame.ranges.playerOrigin = { 3, 4, 0 };
    frame.referenceGuide = std::make_shared<const SyncExclusiveGuide>();
    class CommaDecimal : public std::numpunct<char> {
        char do_decimal_point() const override {
            return ',';
        }
    };
    const auto previous = std::locale();
    std::locale::global(std::locale(std::locale::classic(), new CommaDecimal));
    const auto lines = syncPositionGuideLines(frame);
    std::locale::global(previous);
    require(lines == std::vector<std::string>{ "LAB Plus | Chainsaw", "Selected: Test",
        "Status: Preview unavailable for current conditions", "Distance: 5.00 m / 10.00 m" },
        "distance text keeps two decimal places, dot separator, units and line order regardless of global locale");
}

static SyncTargetFrame observedFrame() {
    SyncTargetFrame frame;
    frame.level = { 1, 2, "fixture/presentation" };
    frame.entity = { 3, 1, 4, 5, 6, "idAI2" };
    frame.candidatesReady = true;
    frame.facing.axis[0] = frame.facing.axis[4] = frame.facing.axis[8] = 1;
    SyncFacingRegion front;
    front.name = "front";
    front.incoming = { 1, 0, 0 };
    front.halfYaw = syncFacingPi / 3;
    frame.regions = { front };
    return frame;
}

static void candidateWindows() {
    constexpr uint64_t start = (uint64_t{ 1 } << 40) + 1000;
    auto frame = observedFrame();
    frame.gloryKills = { "front" };
    frame.chainsaw = { "b", "a", "b" };
    SyncCandidatePresentation presentation;
    presentation.update(frame, start);
    frame.chainsaw = { "c" };
    presentation.update(frame, start + 124);
    require(!presentation.ready && presentation.chainsaw.empty(),
        "a 64-bit candidate window does not publish at 124 milliseconds");
    frame.candidatesReady = false;
    frame.chainsaw.clear();
    presentation.update(frame, start + 125);
    require(presentation.ready && presentation.chainsaw == std::vector<std::string>{ "a", "b", "c" } &&
        presentation.gloryKills == std::vector<std::string>{ "front" } &&
        presentation.facing == std::vector<std::string>{ "front" },
        "125 milliseconds publishes sorted unique names and matching facing from the completed window");
    presentation.update(frame, start + 250);
    require(!presentation.ready && presentation.chainsaw.empty() && !presentation.facing.empty(),
        "an incoherent-only window stays pending while independent facing observations remain available");
    frame.candidatesReady = true;
    frame.gloryKills.clear();
    presentation.update(frame, start + 251);
    frame.candidatesReady = false;
    presentation.update(frame, start + 375);
    require(presentation.ready && presentation.chainsaw.empty() && presentation.gloryKills.empty(),
        "a completed known-empty window removes old candidates without becoming pending");
    frame.entity.generation++;
    frame.candidatesReady = true;
    frame.chainsaw = { "next" };
    presentation.update(frame, start + 376);
    require(!presentation.ready && presentation.chainsaw.empty(),
        "entity generation reuse clears previously published names immediately");
    presentation.clear();
    require(!presentation.ready && presentation.chainsaw.empty() && presentation.facing.empty(),
        "explicit clear releases all candidate presentation state");

    frame = observedFrame();
    frame.chainsaw.assign(128, "duplicate");
    frame.chainsaw.push_back("outside_limit");
    presentation.update(frame, start);
    frame.candidatesReady = false;
    presentation.update(frame, start + 125);
    require(presentation.ready && presentation.chainsaw == std::vector<std::string>{ "duplicate" },
        "the existing 128-name admission limit is applied before sorting and deduplication");
}

static void requireVertex(const Vertex& vertex, Vec3 point, const std::array<float, 4>& color) {
    require(vertex.position.x == point.x && vertex.position.y == point.y && vertex.position.z == point.z,
        "prepared vertex positions keep their emission order");
    for (unsigned i = 0; i < 4; ++i) {
        require(vertex.color[i] == color[i], "each emitted vertex keeps its expected RGBA payload");
    }
    require(vertex.texcoord[0] == -1 && vertex.texcoord[1] == -1,
        "prepared geometry retains the scene model's untextured vertex defaults");
}

static void preparedSectorGeometry() {
    SyncTargetFrame frame;
    frame.action = 1;
    frame.referenceGuide = std::make_shared<const SyncExclusiveGuide>();
    auto mesh = std::make_shared<SyncSectorMesh>();
    mesh->known = true;
    mesh->fill = { { 1, 2, 3 }, { 4, 5, 3 }, { 6, 7, 3 } };
    mesh->outline = { { 8, 9, 10 }, { 11, 12, 13 } };
    frame.sectorMesh = mesh;
    frame.sectorToneKnown = true;
    frame.sectorTone = SyncSectorTone::Confirmed;
    Vertex preceding{};
    preceding.position = { 90, 80, 70 };
    preceding.color[0] = .125f;
    preceding.texcoord[0] = .375f;
    std::vector<Vertex> output{ preceding };
    appendSyncTargetGeometry({}, frame, output, false);
    require(output.size() == 4 && output[0].position.x == 90 && output[0].color[0] == .125f &&
        output[0].texcoord[0] == .375f, "presentation appends to existing geometry without changing preceding payloads");
    const Vec3 fill[]{ { 1, 2, 3 }, { 4, 5, 3 }, { 6, 7, 3 } };
    for (unsigned i = 0; i < 3; ++i) {
        requireVertex(output[i + 1], fill[i], { .3f, 1, .5f, .09f });
    }
    output.clear();
    appendSyncTargetGeometry({}, frame, output, true);
    require(output.size() == 2, "the line pass consumes the prepared outline instead of its fill");
    requireVertex(output[0], { 8, 9, 10 }, { .3f, 1, .5f, .9f });
    requireVertex(output[1], { 11, 12, 13 }, { .3f, 1, .5f, .9f });

    mesh = std::make_shared<SyncSectorMesh>();
    mesh->known = true;
    mesh->fill = { { 20, 0, 2 }, { 21, 0, 2 }, { 20, 1, 2 }, { 30, 0, 0 }, { 31, 0, 1 }, { 30, 1, 2 } };
    frame.sectorMesh = mesh;
    auto origin = std::make_shared<SyncSectorMesh>();
    origin->known = true;
    origin->fill = { { 40, 0, 0 }, { 41, 0, 0 }, { 40, 1, 0 }, { 50, 0, 0 }, { 51, 0, 1 }, { 50, 1, 2 } };
    origin->outline = { { 70, 0, 0 }, { 71, 0, 0 } };
    auto band = std::make_shared<SyncSectorMesh>();
    band->known = true;
    band->fill = { { 60, 0, 0 }, { 61, 0, 0 }, { 60, 1, 1 } };
    frame.originSectorMesh = origin;
    frame.clearanceBandMesh = band;
    output.clear();
    appendSyncTargetGeometry({}, frame, output, false);
    const Vec3 expected[]{ { 60, 0, 0 }, { 61, 0, 0 }, { 60, 1, 1 },
        { 50, 0, 0 }, { 51, 0, 1 }, { 50, 1, 2 }, { 20, 0, 2 }, { 21, 0, 2 }, { 20, 1, 2 } };
    require(output.size() == 9, "clearance fill emits the band, origin sides and core caps once in order");
    for (unsigned i = 0; i < 9; ++i) {
        requireVertex(output[i], expected[i], i < 6 ? std::array<float, 4>{ 1, .65f, .15f, .09f }
            : std::array<float, 4>{ .3f, 1, .5f, .09f });
    }
    output.clear();
    appendSyncTargetGeometry({}, frame, output, true);
    require(output.size() == 2, "clearance outlines use only the origin reference mesh");
    requireVertex(output[0], { 70, 0, 0 }, { .65f, .7f, .75f, .65f });
    requireVertex(output[1], { 71, 0, 0 }, { .65f, .7f, .75f, .65f });
}

static void preparedAimChannels() {
    SyncTargetFrame frame;
    frame.selectedAnimation = "fixture";
    frame.referenceGuide = std::make_shared<const SyncExclusiveGuide>();
    frame.sectorMesh = std::make_shared<const SyncSectorMesh>();
    auto mesh = std::make_shared<SyncAimPartMesh>();
    mesh->known = true;
    mesh->fill = { { 1, 0, 0 } };
    mesh->quadrantFill = { { 2, 0, 0 } };
    mesh->lowerFill = { { 3, 0, 0 } };
    mesh->outline = { { 4, 0, 0 } };
    mesh->quadrantOutline = { { 5, 0, 0 } };
    mesh->lowerOutline = { { 6, 0, 0 } };
    frame.aimPartMesh = mesh;
    frame.aimPartSignature = syncAimMeshSignature({}, frame, "fixture");
    std::vector<Vertex> output;
    appendSyncTargetGeometry({}, frame, output, false);
    require(output.size() == 3, "a matching cache signature retains all three prepared aim channels");
    requireVertex(output[0], { 1, 0, 0 }, { 1, .48f, .08f, .28f });
    requireVertex(output[1], { 2, 0, 0 }, { .15f, .45f, 1, .24f });
    requireVertex(output[2], { 3, 0, 0 }, { .65f, .22f, 1, .28f });
    output.clear();
    appendSyncTargetGeometry({}, frame, output, true);
    require(output.size() == 3, "the line pass retains each prepared aim outline channel");
    requireVertex(output[0], { 4, 0, 0 }, { 1, .62f, .12f, .95f });
    requireVertex(output[1], { 5, 0, 0 }, { .15f, .45f, 1, .9f });
    requireVertex(output[2], { 6, 0, 0 }, { .65f, .22f, 1, .9f });
}

int main() {
    textContracts();
    invariantDistanceText();
    candidateWindows();
    preparedSectorGeometry();
    preparedAimChannels();
    std::puts("PASS: standalone finisher presentation: text/locale, 64-bit candidate windows, identity resets, bounded admission and prepared fill/line payloads.");
}
