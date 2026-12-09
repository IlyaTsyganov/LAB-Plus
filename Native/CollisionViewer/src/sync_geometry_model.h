#pragma once

#include "scene_model.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Shared finisher observations and geometry values. Readers and computations
// use these same records without importing one another's operations.
struct SyncAimRequirement {
    uint32_t quadrants = 0;
    bool known = true;
    std::vector<std::string> damageGroups;
};

struct SyncRuleAudit {
    bool checked = false;
    bool matched = false;
    std::string declaration;
    std::string family;
    std::string enemy;
};

struct SyncAnimationRule {
    std::string name;
    int action = 0;
    SyncAimRequirement aim;
    SyncRuleAudit audit;
};

struct SyncChainsawRule {
    std::string name;
    SyncAimRequirement aim;
    bool quick = true;
    // Runtime selector data, never retained in the authoring cache.
    bool selectionKnown = false;
    float priority = 0;
    Vec3 selectionPosition{};
    SyncRuleAudit audit;
};

struct SyncAimFrame {
    bool known = false;
    float bounds[6]{};
    uint32_t quadrant = 0;
};

struct SyncJointFocus {
    bool known = false;
    std::string group;
};

// Material labels describe shot shapes. Focus labels come from the native
// MD6 type-0 first-match joint lookup; the two must not be interchanged.
struct SyncHitSphere {
    Vec3 center{};
    float radius = 0;
    std::string group;
    short jointIndex = -1;
    bool focusKnown = false;
    std::string focusGroup;
};

struct SyncNativeChoice {
    std::string name;
    int action = 0;
    float priority = 0;
    Vec3 position{};
    bool known = false;
    // Animation names can be shared by distinct native declarations.
    std::string declaration;
    size_t order = SIZE_MAX;
};

struct SyncFacingRegion {
    std::string name;
    Vec3 incoming{}; // Enemy-local direction opposite the authored player forward.
    Vec3 start{};
    float halfYaw = 0;
    float minXY = 0;
    float maxXY = 0;
    float minZ = 0;
    float maxZ = 0;
    bool checkLunge = false;
    bool flatLunge = false;
    SyncAimRequirement aim;
    SyncRuleAudit audit;
    bool priorityKnown = false;
    float priority = 0;
};

struct SyncFacingPose {
    float axis[9]{};
    Vec3 origin{};
};

struct SyncRangeLimits {
    bool known = false;
    bool ignoreQuickLunge = false;
    float gloryKillTarget = 0;
    float chainsawTarget = 0;
    float lunge = 0;
    float modifier = 0;
    Vec3 eyeOffset{};
    Vec3 viewTargetOffset{};
    Vec3 playerOrigin{};
    Vec3 aimOrigin{};
    float modelViewOffset = 0;
    std::string detail = "Range data unavailable";
};

struct SyncRangePlane {
    Vec3 n{};
    double d = 0;
};

struct SyncRangeBall {
    Vec3 center{};
    float radius = 0;
    bool horizontal = false;
};

struct SyncRangeVolume {
    std::string name;
    Vec3 interior{};
    std::vector<SyncRangePlane> planes;
    std::vector<SyncRangeBall> balls;
    bool current = false;
    unsigned facingPlanes = 0;
    bool wideFacing = false;
    Vec3 facingOrigin{};
    float facingCenter = 0;
    float facingHalf = 0;
};

struct SyncPlayerFootprint {
    bool known = false;
    Vec3 minimum{};
    Vec3 maximum{};
};

struct SyncSectorMesh {
    bool known = false;
    std::vector<Vec3> fill;
    std::vector<Vec3> outline;
};

enum class SyncSectorTone {
    Reference,
    Waiting,
    Rejected,
    Confirmed
};
