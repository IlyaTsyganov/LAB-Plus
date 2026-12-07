#pragma once

#include "entity_identity.h"
#include "level_identity.h"
#include "scene_model.h"
#include "sync_geometry_model.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct SyncExclusiveGuide;
struct SyncAimPartMesh;

// A frame owns its sampled values and shares immutable prepared geometry.
// Entity addresses describe observed identity; this record owns no game handles.
struct SyncTargetFrame {
    LevelIdentity level;
    EntityReference entity;
    EntityReference blueprint;
    uint64_t captured = 0;
    std::vector<SyncHitSphere> spheres;
    std::vector<std::string> gloryKills;
    std::vector<std::string> chainsaw;
    std::vector<std::string> chainsawAnimations;
    std::string selectedAnimation;
    std::string automaticAnimation;
    std::string automaticDetail;
    bool automaticResolved = false;
    std::vector<SyncFacingRegion> regions;
    std::vector<SyncChainsawRule> chainsawRules;
    std::vector<SyncNativeChoice> nativeChoices;
    std::vector<SyncNativeChoice> aimSelectorSites;
    std::vector<std::string> gloryKillOrder;
    std::vector<SyncNativeChoice> selectorOrder;
    bool nearestChoiceKnown = false;
    bool nearestSelectionCurrent = false;
    std::vector<SyncAnimationRule> animationRules;
    std::string enemyDefinition;
    SyncAimFrame aim;
    SyncJointFocus jointFocus;
    bool retainedTarget = false;
    SyncAimFrame retainedAim;
    SyncJointFocus retainedFocus;
    bool retainedSelectionKnown = false;
    bool retainedNearestKnown = false;
    float retainedSelectionTolerance = 0;
    SyncFacingPose retainedSelectionPose;
    std::vector<SyncChainsawRule> retainedChainsawRules;
    SyncPlayerFootprint playerFootprint;
    float shotBounds[6]{};
    SyncFacingPose facing{};
    SyncRangeLimits ranges{};
    Vec3 viewPosition{};
    Vec3 viewTarget{};
    int action = 0;
    float incomingYaw = 0;
    std::string regionState = "waiting";
    std::string phase = "waiting";
    std::string group;
    float distance = 0;
    bool candidatesReady = false;
    bool hasChainsaw = false;
    bool rulesCoherent = true;
    bool pendingGloryKill = false;
    bool pendingChainsaw = false;
    bool selectionKnown = false;
    float selectionTolerance = 0;
    std::shared_ptr<const SyncExclusiveGuide> exclusiveGuide;
    std::shared_ptr<const SyncExclusiveGuide> referenceGuide;
    std::shared_ptr<const SyncSectorMesh> sectorMesh;
    std::shared_ptr<const SyncSectorMesh> originSectorMesh;
    std::shared_ptr<const SyncSectorMesh> clearanceBandMesh;
    std::shared_ptr<const SyncAimPartMesh> aimPartMesh;
    std::string aimPartAnimation;
    int aimPartAction = -1;
    EntityReference aimPartEntity;
    uint64_t aimPartSignature = 0;
    SyncSectorTone sectorTone = SyncSectorTone::Reference;
    bool sectorToneKnown = false;
};
