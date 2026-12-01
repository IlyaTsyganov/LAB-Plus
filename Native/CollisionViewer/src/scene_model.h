#pragma once

#include "entity_identity.h"
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct Vec3 { float x, y, z; };

struct Vertex {
    Vec3 position;
    float color[4];
    float texcoord[2]{ -1, -1 };
};

struct Geometry {
    uint32_t kind;
    std::vector<Vec3> lines, triangles;
    bool convexSolid = false, sharedProjectile = false;
    uint8_t sourceType = 255;
    std::vector<std::array<float, 4>> solidPlanes;
};

// Scene data retains geometry ownership, not a game-memory reader or renderer.
struct Mesh {
    uint32_t kind;
    float bounds[6];
    std::shared_ptr<const Geometry> geometry;
    EntityReference entity;
    EntityStatus volumeState = EntityStatus::Enabled;
    bool historical = false;
    uint64_t geometryAt = 0, changedAt = 0;
    float matrix[12]{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    std::string triggerPath;
    std::string triggerDefinitionPath;
    bool triggerNameKnown = false;

    Vec3 world(Vec3 point) const {
        return { matrix[0] * point.x + matrix[1] * point.y + matrix[2] * point.z + matrix[3],
                 matrix[4] * point.x + matrix[5] * point.y + matrix[6] * point.z + matrix[7],
                 matrix[8] * point.x + matrix[9] * point.y + matrix[10] * point.z + matrix[11] };
    }
};
