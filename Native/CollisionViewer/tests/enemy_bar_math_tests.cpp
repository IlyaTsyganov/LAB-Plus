#include "../src/enemy_bar_math.h"
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <type_traits>

#if defined(_WINDOWS_) || defined(VULKAN_H_) || defined(VULKAN_CORE_H_)
#error Enemy bar values and calculations must compile without Windows or Vulkan.
#endif

static_assert(std::is_aggregate_v<EnemyPartPose>);
static_assert(std::is_aggregate_v<EnemyTelemetryRow>);
static_assert(std::is_aggregate_v<EnemyTelemetryCapture>);

static void require(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static void observationDefaults() {
    const EnemyPartPose pose;
    require(pose.decl == 0 && pose.animator == ~0u && pose.renderModel == ~0u &&
        pose.animDecl == ~0u && pose.joints == ~0u && pose.deferred == ~0u &&
        pose.origin == ~0u && pose.axis == ~0u && pose.scale == ~0u && pose.joint == 0 &&
        pose.translation.x == 0 && pose.translation.y == 0 && pose.translation.z == 0,
        "missing part observations retain unknown offsets and no fabricated pose");

    const EnemyPartPose positional{ 100, 1, 2, 3, 4, 5, 6, 7, 8, 9, { 10, 11, 12 } };
    require(positional.decl == 100 && positional.animator == 1 && positional.renderModel == 2 &&
        positional.animDecl == 3 && positional.joints == 4 && positional.deferred == 5 &&
        positional.origin == 6 && positional.axis == 7 && positional.scale == 8 && positional.joint == 9 &&
        positional.translation.x == 10 && positional.translation.y == 11 && positional.translation.z == 12,
        "existing aggregate part initialization preserves field order");

    const EnemyTelemetryRow row;
    require(!row.entity && row.encounterId == 0 && row.encounterGeneration == 0 &&
        row.encounter.empty() && row.name.empty() && row.health == 0 && row.maximum == 0 &&
        !row.maximumKnown && !row.positionKnown && !row.staggerKnown && !row.staggerActive &&
        row.top.x == 0 && row.top.y == 0 && row.top.z == 0 &&
        row.staggerSeconds == 0 && row.painReaction == -1 && row.staggerDeadline == 0 && row.staggerDuration == 0 &&
        row.staggerThreshold == -1 && row.extraHeight == 0 && !row.showEmpty && row.part == 0,
        "default health and stagger values remain unconfirmed observations");
    require(row.staggerVolatileOffset == ~0u && row.staggerPainOffset == ~0u &&
        row.staggerReactionOffset == ~0u && row.staggerFinishOffset == ~0u && row.staggerLengthOffset == ~0u &&
        row.physicsOffset == ~0u && row.worldBoundsOffset == ~0u && row.physicsMapOffset == ~0u &&
        row.healthOffset == ~0u && row.deadOffset == ~0u,
        "unknown reflected offsets do not become usable zero offsets");
    const EnemyTelemetryRow named{ {}, 101, 202, "encounter", "enemy", 17, 31 };
    require(named.encounterId == 101 && named.encounterGeneration == 202 &&
        named.encounter == "encounter" && named.name == "enemy" && named.health == 17 && named.maximum == 31 &&
        !named.maximumKnown && named.painReaction == -1,
        "existing aggregate observation initialization preserves identity and health order");

    const EnemyTelemetryCapture capture;
    require(capture.state == "metadata_pending" && capture.detail.empty() && capture.unavailable == 0 &&
        capture.enemies.empty() && capture.barEnemies.empty(),
        "a missing capture stays metadata-pending rather than becoming a successful empty sample");
}

static EnemyTelemetryRow phase(double health, double maximum, int32_t reaction) {
    EnemyTelemetryRow row;
    row.health = health;
    row.maximum = maximum;
    row.maximumKnown = true;
    row.painReaction = reaction;
    return row;
}

static void phaseHealth() {
    auto row = phase(20000, 20000, -1);
    require(applyEnemyDarkLordPhaseHealth(row) && row.health == 20000 && row.showEmpty,
        "a reset phase remains full even before pain reaction is known");
    row = phase(20000, 20000, 16);
    require(applyEnemyDarkLordPhaseHealth(row) && row.health == 20000,
        "the full-meter reset takes precedence over phase-finisher reaction");
    row = phase(7500, 20000, 0);
    require(applyEnemyDarkLordPhaseHealth(row) && row.health == 12500 && row.maximum == 20000 && row.showEmpty,
        "the native inverted meter becomes remaining phase health");
    row = phase(3500, 15000, 17);
    require(applyEnemyDarkLordPhaseHealth(row) && row.health == 11500 && row.maximum == 15000,
        "vulnerable stagger keeps the active phase maximum and does not force zero");
    row = phase(14999, 15000, 16);
    require(applyEnemyDarkLordPhaseHealth(row) && row.health == 0 && row.showEmpty,
        "phase-finisher stagger keeps a visible depleted bar");
    row = phase(0, 15000, 0);
    require(applyEnemyDarkLordPhaseHealth(row) && row.health == 15000,
        "an inverted meter at zero still represents a full phase");
    row = phase(15001, 15000, 0);
    require(applyEnemyDarkLordPhaseHealth(row) && row.health == 0,
        "a meter above its phase maximum clamps the displayed health to zero");
}

static bool sameNumber(double left, double right) {
    return left == right || (std::isnan(left) && std::isnan(right));
}

static void unavailableHealth() {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();
    auto unconfirmed = phase(10, 100, 0);
    unconfirmed.maximumKnown = false;
    unconfirmed.showEmpty = true;
    const EnemyTelemetryRow invalid[]{
        {}, unconfirmed, phase(10, 0, 0), phase(10, -1, 0), phase(10, nan, 0), phase(10, infinity, 0),
        phase(-1, 100, 0), phase(nan, 100, 0), phase(infinity, 100, 0), phase(10, 100, -1)
    };
    for (auto row : invalid) {
        const auto before = row;
        require(!applyEnemyDarkLordPhaseHealth(row) && sameNumber(row.health, before.health) &&
            sameNumber(row.maximum, before.maximum) && row.maximumKnown == before.maximumKnown &&
            row.showEmpty == before.showEmpty,
            "unavailable health or phase metadata fails without publishing a replacement value");
    }
}

static void anchorHeight() {
    struct Example {
        std::string_view family;
        float height;
    };
    const Example examples[]{
        { "tyrant", 1.7f }, { "tyrant_anim", 1.7f }, { "archvile", 1.5f }, { "revenant", .7f },
        { "khan_maykr", .75f }, { "whiplash", .75f }, { "whiplash_base", .75f },
        { "whiplash_spectre", .75f }, { "mancubus_fire", .8f }, { "mancubus_goo", .8f },
        { "mancubus_base", .8f }, { "baron", 1.05f }, { "baron_armored", 1.05f },
        { "baron_", 1.05f }, { "", 0 }, { "unknown", 0 }, { "Tyrant", 0 }, { "baroness", 0 }
    };
    for (const auto& example : examples) {
        require(enemyBarExtraHeight(example.family) == example.height,
            "family aliases, exact matching and the baron prefix keep their established anchor heights");
    }
}

int main() {
    require(enemyBarSuspended(0, 0x89) && enemyBarSuspended(0, 9), "suspended actor with HP");
    require(!enemyBarSuspended(-1, 0x89) && !enemyBarSuspended(2, 0x80) &&
        !enemyBarSuspended(0, 0) && !enemyBarSuspended(0, 8) && !enemyBarSuspended(0, 13),
        "preserve active, idle, partially hidden and unmatched actors");
    observationDefaults();
    phaseHealth();
    unavailableHealth();
    anchorHeight();
    std::puts("PASS: standalone enemy observations and bar calculations: defaults, aggregate order, guarded phase health and family anchor heights.");
}
