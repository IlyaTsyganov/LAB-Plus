#pragma once

#include "entity_identity.h"
#include "scene_model.h"
#include <cstdint>
#include <string>
#include <vector>

// Published observations carry identity and known/unavailable flags. They do
// not own a memory reader or infer health/pose from missing observations.
struct EnemyPartPose {
    uintptr_t decl = 0;
    uint32_t animator = ~0u;
    uint32_t renderModel = ~0u;
    uint32_t animDecl = ~0u;
    uint32_t joints = ~0u;
    uint32_t deferred = ~0u;
    uint32_t origin = ~0u;
    uint32_t axis = ~0u;
    uint32_t scale = ~0u;
    uint16_t joint = 0;
    Vec3 translation{};
};

struct EnemyTelemetryRow {
    EntityReference entity;
    uint32_t encounterId = 0;
    uint32_t encounterGeneration = 0;
    std::string encounter;
    std::string name;
    double health = 0;
    double maximum = 0;
    bool staggerKnown = false;
    bool staggerActive = false;
    double staggerSeconds = 0;
    int32_t painReaction = -1;
    int64_t staggerDeadline = 0;
    int64_t staggerDuration = 0;
    uint32_t staggerVolatileOffset = ~0u;
    uint32_t staggerPainOffset = ~0u;
    uint32_t staggerReactionOffset = ~0u;
    uint32_t staggerFinishOffset = ~0u;
    uint32_t staggerLengthOffset = ~0u;
    bool maximumKnown = false;
    bool positionKnown = false;
    Vec3 top{};
    double staggerThreshold = -1;
    float extraHeight = 0;
    bool showEmpty = false;
    uint8_t part = 0;
    EnemyPartPose partPose;
    uint32_t physicsOffset = ~0u;
    uint32_t worldBoundsOffset = ~0u;
    uint32_t physicsMapOffset = ~0u;
    uint32_t healthOffset = ~0u;
    uint32_t deadOffset = ~0u;
    uint32_t barThinkOffset = ~0u, barFlagsOffset = ~0u;
};

struct EnemyTelemetryCapture {
    std::string state = "metadata_pending";
    std::string detail;
    uint32_t unavailable = 0;
    std::vector<EnemyTelemetryRow> enemies;
    std::vector<EnemyTelemetryRow> barEnemies;
};
