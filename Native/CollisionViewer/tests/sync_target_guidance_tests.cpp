#include "../src/sync_target_guidance.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

#if defined(_WINDOWS_) || defined(VK_VERSION_1_0)
#error Guidance must compile without the process reader, Win32 or Vulkan.
#endif

static void require(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static SyncTargetFrame positionFrame() {
    SyncTargetFrame frame;
    frame.level = { 0x10000, 0x20000, "fixture/guidance" };
    frame.entity = { 0x30000, 0x10000, 0x40000, 1, 1, "idAI2" };
    frame.regionState = "ready";
    frame.ranges.known = true;
    frame.ranges.gloryKillTarget = 10;
    frame.ranges.chainsawTarget = 10;
    frame.ranges.lunge = 10;
    frame.ranges.playerOrigin = { 3, 0, 0 };
    frame.facing.axis[0] = frame.facing.axis[4] = frame.facing.axis[8] = 1;
    frame.aim.known = true;
    frame.aim.quadrant = 1;
    frame.playerFootprint = { true, { -.3f, -.3f, 0 }, { .3f, .3f, 0 } };
    const float bounds[]{ -.5f, -.5f, 0, .5f, .5f, 2 };
    std::memcpy(frame.shotBounds, bounds, sizeof(bounds));
    SyncFacingRegion front;
    front.name = "front";
    front.incoming = { 1, 0, 0 };
    front.halfYaw = syncFacingPi / 3;
    front.maxXY = 8;
    front.maxZ = 3;
    auto back = front;
    back.name = "back";
    back.incoming = { -1, 0, 0 };
    frame.regions = { front, back };
    return frame;
}

static void nativeChoices() {
    SyncTargetFrame frame;
    frame.candidatesReady = frame.selectionKnown = true;
    frame.selectionTolerance = .2f;
    frame.gloryKills = { "first", "second" };
    frame.nativeChoices = {
        { "first", 0, 1, { 2, 0, 0 }, true, "decl/first", 4 },
        { "second", 0, 1, { 2.1f, 0, 0 }, true, "decl/second", 2 }
    };
    auto selected = syncNativeSelection(frame);
    require(selected.known && selected.possible == frame.gloryKills,
        "equal-priority candidates inside the current random band remain possible together");
    frame.nativeChoices[1].priority = 2;
    require(syncNativeSelection(frame).possible == std::vector<std::string>{ "second" },
        "higher priority wins even when its native start is farther away");
    frame.pendingGloryKill = true;
    require(!syncNativeSelection(frame).known, "pending native checks cannot claim a current choice");
    frame.pendingGloryKill = false;
    frame.nativeChoices[1].known = false;
    require(!syncNativeSelection(frame).known, "an eligible candidate with missing metadata stays unknown");
    frame.nativeChoices[1].known = true;
    frame.nativeChoices.pop_back();
    require(!syncNativeSelection(frame).known, "an eligible name cannot disappear because its selector row is missing");

    frame.nativeChoices.push_back({ "second", 0, 1, { 2, 0, 0 }, true, "decl/second", 2 });
    frame.nearestChoiceKnown = frame.nearestSelectionCurrent = true;
    require(syncNativeSelection(frame).possible == std::vector<std::string>{ "second" },
        "an exact nearest tie uses original declaration order");
    frame.nativeChoices[0].order = frame.nativeChoices[1].order = SIZE_MAX;
    require(!syncNativeSelection(frame).known, "an exact tie without declaration order remains unknown");
    frame.nativeChoices[0].order = 4;
    frame.nativeChoices[1].order = 2;
    frame.nativeChoices[1].position.x = std::nextafter(2.f, std::numeric_limits<float>::infinity());
    require(syncNativeSelection(frame).possible == std::vector<std::string>{ "first" },
        "one neighboring float in distance takes precedence over declaration order");
    frame.nearestSelectionCurrent = false;
    require(!syncNativeSelection(frame).known, "retained nearest rules do not imply a current native selection");
    frame.action = 1;
    frame.chainsaw = frame.gloryKills;
    frame.nativeChoices[0].action = frame.nativeChoices[1].action = 1;
    frame.nearestSelectionCurrent = true;
    frame.pendingChainsaw = true;
    require(!syncNativeSelection(frame).known, "Chainsaw uses its own pending native-check flag");
    frame.pendingChainsaw = false;
    require(syncNativeSelection(frame).possible == std::vector<std::string>{ "first" },
        "Chainsaw uses the same audited nearest comparison with its own eligible candidates");
    require(syncNearestDistanceSquared({ 4096, 1, 1 }, {}) == 16777216.f,
        "native squared distance retains its staged float addition instead of regrouping small axes");
}

static void borrowedRulesAndScopes() {
    auto frame = positionFrame();
    frame.animationRules = { { "front", 0, { 3, true, { "head" } }, {} } };
    require(syncSelectedAim(frame, "front") == &frame.animationRules[0].aim &&
        syncSelectedAudit(frame, "front") == &frame.animationRules[0].audit,
        "selected authored rules borrow the original frame and take precedence over region defaults");
    require(!syncSelectedAim(frame, "missing") && !syncSelectedAudit(frame, "missing"),
        "missing authored rules do not become fabricated defaults");
    const auto scopes = syncDisjointAimRequirements({ { 3, true, { "head" } }, { 12, true, { "leg" } } });
    require(scopes.size() == 2 && scopes[0].quadrants == 3 && scopes[0].damageGroups == std::vector<std::string>{ "head" } &&
        scopes[1].quadrants == 12 && scopes[1].damageGroups == std::vector<std::string>{ "leg" },
        "disjoint native scopes do not invent head/lower or leg/upper combinations");
}

static void automaticAndReferenceGuides() {
    auto frame = positionFrame();
    SyncAutomaticSelection automatic;
    automatic.update(frame);
    require(frame.automaticResolved && frame.automaticAnimation == "front",
        "automatic mode selects the occupied front area");
    frame.ranges.playerOrigin = { -3, 0, 0 };
    automatic.update(frame);
    require(frame.automaticAnimation == "back" &&
        syncExclusiveContains(syncBuildReferenceGuide(frame), frame.ranges.playerOrigin),
        "entering the back area replaces a still-drawable previous front guide");
    frame.selectedAnimation = "front";
    automatic.update(frame);
    require(!frame.automaticResolved && syncSelectedAnimation(frame) == "front",
        "manual selection remains under user control even in another area");
    frame.selectedAnimation.clear();
    frame.ranges.known = false;
    automatic.update(frame);
    require(frame.automaticResolved && frame.automaticAnimation.empty() && !syncBuildReferenceGuide(frame).known,
        "unknown range metadata never becomes an automatic fallback area");

    frame = positionFrame();
    frame.entity.generation++;
    frame.regions = { frame.regions[1] };
    frame.ranges.playerOrigin = { -3, 0, 0 };
    automatic.update(frame);
    require(frame.automaticAnimation == "back", "a reused entity generation reacquires its own choice");

    frame = positionFrame();
    frame.selectedAnimation = "front";
    const auto reference = syncBuildReferenceGuide(frame);
    require(reference.known && syncExclusiveContains(reference, frame.ranges.playerOrigin),
        "the reference guide contains the known player footprint in the front area");
    frame.retainedTarget = true;
    frame.retainedAim = frame.aim;
    frame.retainedFocus = frame.jointFocus;
    frame.aim = {};
    frame.jointFocus = {};
    frame.ranges.aimOrigin = { 42, 35, 8 };
    frame.ranges.modelViewOffset = syncFacingPi;
    const auto retained = syncBuildReferenceGuide(frame);
    require(retained.known && retained.pieces.size() == reference.pieces.size() &&
        syncExclusiveContains(retained, frame.ranges.playerOrigin),
        "looking away preserves the enemy-anchored reference area");
    frame.candidatesReady = true;
    frame.gloryKills = { "front" };
    const auto feedback = syncGuideFeedback(frame, retained.selected, "front");
    require(feedback.tone == SyncSectorTone::Waiting && !feedback.selectedOnlyObserved,
        "a retained reference never claims current green execution confirmation");
    frame.playerFootprint.known = false;
    require(!syncBuildReferenceGuide(frame).known, "unknown collider bounds do not substitute a guessed footprint");
}

static void preparedGeometryLifetime() {
    auto frame = positionFrame();
    frame.selectedAnimation = "front";
    frame.spheres = {
        { { 0, 4, .5f }, .3f, "shape", 1, true, "head" },
        { { 0, 4, -.3f }, .3f, "shape", 2, true, "chest" }
    };
    frame.animationRules = { { "front", 0, { 0, true, { "head" } }, {} } };
    const float bounds[]{ -.3f, 3.7f, -.6f, .3f, 4.3f, .8f };
    std::memcpy(frame.shotBounds, bounds, sizeof(bounds));
    std::memcpy(frame.aim.bounds, bounds, sizeof(bounds));
    GameCamera camera{};
    camera.matrix[0] = camera.matrix[6] = camera.matrix[13] = 1;
    syncRefreshAimMesh(camera, frame);
    require(frame.aimPartMesh && frame.aimPartMesh->known && frame.aimPartMesh->required &&
        frame.aimPartAnimation == "front" && frame.aimPartAction == 0 && frame.aimPartSignature != 0,
        "aim preparation publishes owned geometry and its sampled selection identity");
    const auto signature = frame.aimPartSignature;
    require(signature == syncAimMeshSignature(camera, frame, "front"), "unchanged observations keep a stable mesh signature");
    auto changed = frame;
    changed.entity.generation++;
    require(signature != syncAimMeshSignature(camera, changed, "front"), "entity reuse invalidates prepared aim geometry");
    auto viewpoint = camera;
    viewpoint.position[0] = .125f;
    require(signature != syncAimMeshSignature(viewpoint, frame, "front"), "a changed camera invalidates its screen-facing geometry");
    changed = frame;
    changed.animationRules[0].aim.damageGroups.clear();
    require(signature != syncAimMeshSignature(camera, changed, "front"), "scope changes invalidate a mesh even when its animation name is unchanged");
    changed = {};

    std::weak_ptr<const SyncAimPartMesh> oldMesh = frame.aimPartMesh;
    auto published = std::make_shared<const SyncTargetFrame>(frame);
    SyncAutomaticSelection selection;
    frame.sectorToneKnown = true;
    selection.update(frame);
    require(!frame.aimPartMesh && frame.aimPartSignature == 0 && !frame.sectorToneKnown &&
        !oldMesh.expired() && published->aimPartSignature == signature,
        "a new selection clears writable cached geometry without mutating a published snapshot");
    published.reset();
    require(oldMesh.expired(), "prepared geometry is released when its final published owner is dropped");
}

int main() {
    nativeChoices();
    borrowedRulesAndScopes();
    automaticAndReferenceGuides();
    preparedGeometryLifetime();
    std::puts("PASS: standalone finisher guidance: native ranking/ties, borrowed rules, automatic/manual choice, retained references and prepared geometry lifetime.");
}
