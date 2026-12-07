#pragma once

#include "sync_target_model.h"
#include "sync_target_guidance.h"
#include "camera_model.h"
#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

// Presentation consumes sampled values and appends text or vertices. Candidate
// windows own their copied names; their caller supplies the millisecond clock.
static std::string syncAnimationAimText(const SyncTargetFrame& value, const std::string& name) {
    const auto* aim = syncSelectedAim(value, name);
    const auto* audit = syncSelectedAudit(value, name);
    if ((audit && audit->checked && !audit->matched) || !aim || !aim->known) {
        return "Aim rules unavailable for this variant";
    }
    const auto kind = syncBodyAimKind(aim, value.spheres);
    std::string text;
    if (kind == SyncBodyAimKind::Specific) {
        text = "Aim at " + syncBodyGroupLabel(aim->damageGroups);
    } else if (kind == SyncBodyAimKind::Missing) {
        text = "Required body part not available in this pose";
    } else if (kind == SyncBodyAimKind::Unknown) {
        text = "Required body area unavailable";
    } else if (kind == SyncBodyAimKind::AllCurrentGroups) {
        text = "No specific body part";
    } else {
        text = "No specific body part";
    }
    if (!syncAimUnrestricted(aim->quadrants)) {
        text += " | " + syncAimMaskLabel(aim->quadrants);
    } else if (kind == SyncBodyAimKind::None || kind == SyncBodyAimKind::AllCurrentGroups) {
        text += " | aim anywhere on target";
    }
    return text;
}

static std::vector<SyncAnimationDisplayHint> syncAnimationDisplayHints(const SyncTargetFrame& value) {
    std::vector<SyncAnimationDisplayHint> result;
    for (const auto& name : syncAnimationChoices(value)) {
        const auto* audit = syncSelectedAudit(value, name);
        result.push_back({name, audit && audit->matched ? audit->enemy : std::string{},
            syncAnimationAimText(value, name)});
    }
    return result;
}

static bool syncRandomChainsawFront(const SyncTargetFrame& value, const std::string& selected) {
    if (value.action != 1 || (selected != "cut_front_01" && selected != "cut_front_02")) {
        return false;
    }
    const auto* audit = syncSelectedAudit(value, selected);
    return audit && audit->matched && audit->family == "zombie_tier1";
}

static std::vector<std::string> syncPositionGuideLines(const SyncTargetFrame& value) {
    const auto selected = syncSelectedAnimation(value);
    const bool randomFront = syncRandomChainsawFront(value, selected);
    std::vector<std::string> lines{
        std::string("LAB Plus | ") + (value.action == 1 ? "Chainsaw" : "Glory Kill")};
    if (const auto* audit = syncSelectedAudit(value, selected); audit && audit->matched) {
        lines.push_back("Target: " + audit->enemy);
    }
    lines.push_back((value.selectedAnimation.empty() ? "Automatic: " : "Selected: ") +
                    (selected.empty() ? std::string("aim at an enemy")
                        : randomFront ? std::string("Front 01 / 02 (random)")
                                      : syncZoneLabel(selected)));
    const auto guide = value.referenceGuide
                           ? value.referenceGuide
                           : std::make_shared<const SyncExclusiveGuide>(syncBuildReferenceGuide(value));
    std::string status;
    if (value.retainedTarget) {
        status = "Reference  -  aim at the enemy to refresh";
    } else if (selected.empty()) {
        status = "No matching preview for this aim";
    } else if (!guide->known) {
        status = "Preview unavailable for current conditions";
    } else {
        const auto feedback = syncGuideFeedback(value, guide->selected, selected);
        status = feedback.tone == SyncSectorTone::Confirmed ? "Ready  -  selected choice confirmed"
                 : feedback.tone == SyncSectorTone::Rejected
                     ? "Selected animation does not fit current conditions"
                 : syncExclusiveContains(*guide, value.ranges.playerOrigin)
                     ? "Reference  -  selection not confirmed"
                     : "Move into the highlighted position zone";
    }
    lines.push_back("Status: " + status);
    SyncRangeVolume actual;
    std::string name;
    if (syncSelectedVolume(value, actual, name, false) && !actual.balls.empty()) {
        const auto distance = syncGuideStatus(actual, value.ranges.playerOrigin, value.action == 1);
        std::ostringstream text;
        text.imbue(std::locale::classic());
        text << std::fixed << std::setprecision(2) << "Distance: " << distance.cameraDistance << " m / "
             << distance.cameraLimit << " m";
        lines.push_back(text.str());
    }
    if (randomFront) {
        lines.push_back("Front variant is chosen randomly at activation");
    } else if (value.action == 0 && value.aimPartMesh && value.aimPartMesh->known &&
               (!value.aimPartMesh->fill.empty() || !value.aimPartMesh->quadrantFill.empty() ||
                   !value.aimPartMesh->lowerFill.empty())) {
        lines.push_back("Aim at a highlighted body area");
    }
    return lines;
}

class SyncCandidatePresentation {
    LevelIdentity level;
    EntityReference entity;
    uint64_t windowAt = 0;
    bool observed = false;
    std::vector<std::string> gk, cs, directions;

    static void merge(std::vector<std::string>& target, const std::vector<std::string>& values) {
        for (const auto& v : values) {
            if (target.size() < 128) {
                target.push_back(v);
            }
        }
        std::sort(target.begin(), target.end());
        target.erase(std::unique(target.begin(), target.end()), target.end());
    }

    public:
    bool ready = false;
    std::vector<std::string> gloryKills, chainsaw, facing;

    void clear() {
        *this = {};
    }

    void update(const SyncTargetFrame& value, uint64_t now) {
        const bool changed = level != value.level || entity.slot != value.entity.slot ||
                             entity.id != value.entity.id || entity.generation != value.entity.generation ||
                             entity.address != value.entity.address;
        if (changed) {
            clear();
            level = value.level;
            entity = value.entity;
            windowAt = now;
        }
        if (!changed && now - windowAt >= 125) {
            gloryKills = std::move(gk);
            chainsaw = std::move(cs);
            facing = std::move(directions);
            ready = observed;
            gk.clear();
            cs.clear();
            directions.clear();
            observed = false;
            windowAt = now;
        }
        if (value.candidatesReady) {
            observed = true;
            merge(gk, value.gloryKills);
            merge(cs, value.chainsaw);
        }
        std::vector<std::string> matching;
        for (const auto& r : value.regions) {
            if (syncFacingContains(syncFacingYaw(value.facing, r.incoming), r.halfYaw, value.incomingYaw)) {
                matching.push_back(r.name);
            }
        }
        merge(directions, matching);
    }
};

static void appendSyncTargetGeometry(
    const GameCamera& camera, const SyncTargetFrame& value, std::vector<Vertex>& output, bool lines) {
    const auto guide = value.referenceGuide
                           ? value.referenceGuide
                           : std::make_shared<const SyncExclusiveGuide>(syncBuildReferenceGuide(value));
    const std::string selected = syncSelectedAnimation(value);
    appendSyncAimBox(camera, value.shotBounds, value.aim, nullptr, output, lines);
    if (value.action == 0) {
        const auto aimParts =
            value.aimPartMesh && value.aimPartSignature == syncAimMeshSignature(camera, value, selected)
                ? value.aimPartMesh
                : std::make_shared<const SyncAimPartMesh>(syncBuildTargetAimMesh(camera, value));
        appendSyncAimPartMesh(*aimParts, output, lines);
    }
    const auto mesh = value.sectorMesh ? value.sectorMesh
                                       : std::make_shared<const SyncSectorMesh>(
                                             syncBuildSectorMesh(*guide, value.shotBounds));
    const auto tone =
        value.sectorToneKnown ? value.sectorTone : syncTargetSectorTone(value, *guide, *mesh, selected);
    auto originMesh = value.originSectorMesh, bandMesh = value.clearanceBandMesh;
    if (!originMesh && !bandMesh && value.playerFootprint.known && guide->known) {
        const auto origin = syncBuildReferenceGuide(value, false);
        originMesh = std::make_shared<const SyncSectorMesh>(syncBuildSectorMesh(origin, value.shotBounds));
        bandMesh =
            std::make_shared<const SyncSectorMesh>(syncBuildClearanceBand(origin, *guide, value.shotBounds));
    }
    if (originMesh && originMesh->known && bandMesh && bandMesh->known) {
        if (lines) {
            appendSyncSectorMesh(*originMesh, output, true, SyncSectorTone::Reference);
            return;
        }
        appendSyncSectorMesh(*bandMesh, output, false, SyncSectorTone::Waiting);
        appendSyncSectorFaces(
            *originMesh, output, bandMesh->fill.empty() ? tone : SyncSectorTone::Waiting, false);
        appendSyncSectorFaces(*mesh, output, tone, true);
        return;
    }
    appendSyncSectorMesh(*mesh, output, lines, tone);
}
