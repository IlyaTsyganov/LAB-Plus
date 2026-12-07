#include "../src/sync_target_model.h"
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <utility>

static_assert(sizeof(decltype(SyncTargetFrame::captured)) == 8,
    "capture timestamps retain their 64-bit range without a Windows dependency");
static_assert(std::is_same_v<decltype(SyncTargetFrame::exclusiveGuide), std::shared_ptr<const SyncExclusiveGuide>>);
static_assert(std::is_same_v<decltype(SyncTargetFrame::aimPartMesh), std::shared_ptr<const SyncAimPartMesh>>);
static_assert(std::is_same_v<decltype(SyncTargetFrame::sectorMesh), std::shared_ptr<const SyncSectorMesh>>);
static_assert(static_cast<int>(SyncSectorTone::Reference) == 0);
static_assert(static_cast<int>(SyncSectorTone::Waiting) == 1);
static_assert(static_cast<int>(SyncSectorTone::Rejected) == 2);
static_assert(static_cast<int>(SyncSectorTone::Confirmed) == 3);

static void expect(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static void levelIdentity() {
    LevelIdentity empty;
    expect(!empty, "an empty identity is unavailable");
    LevelIdentity level{ 42, 84, "Exultia" };
    expect(static_cast<bool>(level), "a map, world and nonempty name identify a level");
    expect(level == LevelIdentity{ 42, 84, "Exultia" }, "matching level values compare equal");
    expect(level != LevelIdentity{ 43, 84, "Exultia" }, "map identity participates in equality");
    expect(level != LevelIdentity{ 42, 85, "Exultia" }, "world identity participates in equality");
    expect(level != LevelIdentity{ 42, 84, "exultia" }, "level-name equality remains case sensitive");
    expect(!LevelIdentity{ 0, 84, "Exultia" } && !LevelIdentity{ 42, 0, "Exultia" } &&
        !LevelIdentity{ 42, 84, "" }, "each level-identity component is required");
}

static void unavailableDefaults() {
    // Both prepared-guide types remain incomplete throughout this translation
    // unit. The frame must still support ordinary construction and destruction.
    SyncTargetFrame frame;
    expect(!frame.level && !frame.entity && !frame.blueprint && frame.captured == 0,
        "an unsampled frame invents neither identity nor capture time");
    expect(frame.phase == "waiting" && frame.regionState == "waiting" && frame.action == 0,
        "an unsampled frame retains the waiting phase and initial action");
    expect(frame.rulesCoherent && !frame.candidatesReady && !frame.hasChainsaw &&
        !frame.pendingGloryKill && !frame.pendingChainsaw && !frame.selectionKnown &&
        !frame.nearestChoiceKnown && !frame.nearestSelectionCurrent && !frame.automaticResolved,
        "unsampled selection and pending states are not presented as known");
    expect(!frame.retainedTarget && !frame.retainedAim.known && !frame.retainedFocus.known &&
        !frame.retainedSelectionKnown && !frame.retainedNearestKnown && frame.retainedSelectionTolerance == 0,
        "no retained target is inferred before a sample");
    expect(!frame.aim.known && !frame.jointFocus.known && !frame.playerFootprint.known &&
        !frame.ranges.known && frame.ranges.detail == "Range data unavailable",
        "unavailable spatial observations keep their diagnostic state");
    expect(!frame.exclusiveGuide && !frame.referenceGuide && !frame.sectorMesh &&
        !frame.originSectorMesh && !frame.clearanceBandMesh && !frame.aimPartMesh,
        "an empty frame owns no prepared geometry");
    expect(frame.aimPartAction == -1 && frame.aimPartSignature == 0 && !frame.aimPartEntity &&
        frame.sectorTone == SyncSectorTone::Reference && !frame.sectorToneKnown,
        "absent prepared geometry does not claim a selected action or feedback tone");

    SyncAimRequirement aim;
    SyncChainsawRule chainsaw;
    SyncNativeChoice choice;
    SyncHitSphere sphere;
    expect(aim.known && aim.quadrants == 0 && aim.damageGroups.empty(),
        "an authored unrestricted aim remains distinct from an unknown observation");
    expect(chainsaw.quick && !chainsaw.selectionKnown && choice.order == SIZE_MAX && !choice.known,
        "authored quick-lunge default and unknown selector ordering are preserved");
    expect(sphere.jointIndex == -1 && !sphere.focusKnown && sphere.focusGroup.empty(),
        "a sampled shape does not invent a native first-match joint");
}

static void independentSampleValues() {
    SyncTargetFrame original;
    original.level = { 42, 84, "Exultia" };
    original.entity = { 0x10000, 42, 0x20000, 7, 3, "idAI2" };
    original.blueprint = { 0x30000, 42, 0x40000, 9, 4, "idAI2" };
    original.captured = (uint64_t{ 1 } << 48) + 123;
    original.gloryKills = { "first", "second" };
    original.shotBounds[0] = -12.5f;
    original.facing.axis[0] = 1;
    original.viewPosition = { 1, 2, 3 };
    SyncFacingRegion region;
    region.name = "front";
    region.aim.damageGroups = { "head", "torso" };
    region.audit.declaration = "native/front";
    original.regions.push_back(region);
    original.ranges.eyeOffset = { 4, 5, 6 };

    auto copy = original;
    copy.level.name = "Other";
    copy.entity.className = "changed";
    copy.gloryKills[0] = "changed";
    copy.regions[0].aim.damageGroups[0] = "changed";
    copy.regions[0].audit.declaration = "changed";
    copy.shotBounds[0] = 0;
    copy.facing.axis[0] = 0;
    expect(original.level.name == "Exultia" && original.entity.className == "idAI2" &&
        original.gloryKills[0] == "first" && original.regions[0].aim.damageGroups[0] == "head" &&
        original.regions[0].audit.declaration == "native/front" && original.shotBounds[0] == -12.5f &&
        original.facing.axis[0] == 1, "frame copies own their sampled strings, nested lists and arrays");

    SyncTargetFrame assigned;
    assigned = original;
    SyncTargetFrame moved = std::move(assigned);
    copy = std::move(moved);
    expect(copy.level == original.level && copy.entity.address == 0x10000 && copy.entity.generation == 3 &&
        copy.blueprint.address == 0x30000 && copy.blueprint.generation == 4 &&
        copy.captured == original.captured && copy.gloryKills == original.gloryKills &&
        copy.viewPosition.z == 3 && copy.ranges.eyeOffset.y == 5,
        "copy and move preserve capture range, observed identities and candidate order");
}

static void sharedGeometryLifetime() {
    std::weak_ptr<const SyncSectorMesh> retained;
    std::shared_ptr<const SyncTargetFrame> published;
    {
        auto mesh = std::make_shared<SyncSectorMesh>();
        mesh->known = true;
        mesh->fill = { { 1, 2, 3 }, { 4, 5, 6 }, { 7, 8, 9 } };
        mesh->outline = { { 10, 11, 12 } };
        retained = mesh;
        SyncTargetFrame first;
        first.sectorMesh = mesh;
        first.originSectorMesh = mesh;
        first.clearanceBandMesh = mesh;
        auto second = first;
        published = std::make_shared<const SyncTargetFrame>(std::move(second));
        expect(published->sectorMesh.get() == mesh.get() && published->originSectorMesh.get() == mesh.get() &&
            published->clearanceBandMesh.get() == mesh.get(),
            "publication shares the prepared immutable mesh rather than copying geometry");
    }
    expect(!retained.expired() && published->sectorMesh->known &&
        published->sectorMesh->fill[1].y == 5 && published->sectorMesh->outline[0].z == 12,
        "a published frame keeps geometry alive after sampling owners leave scope");
    published.reset();
    expect(retained.expired(), "dropping the last published frame releases its prepared geometry");
}

int main() {
    levelIdentity();
    unavailableDefaults();
    independentSampleValues();
    sharedGeometryLifetime();
    std::puts("PASS: standalone sync target model: incomplete prepared types, identity, defaults, sampled copies, 64-bit time and immutable shared geometry lifetime.");
}
