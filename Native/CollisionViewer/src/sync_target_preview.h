#pragma once
#include "sync_target_presentation.h"
#include "sync_target_guidance.h"
#include "sync_target_reader.h"
#include "sync_geometry_model.h"
#include "level_identity.h"
#include "sync_target_model.h"

#include "sync_facing_regions.h"
#include "sync_range_geometry.h"
#include "sync_aim_geometry.h"
#include "sync_enemy_display.h"
#include "sync_aim_parts.h"
#include "sync_position_guide.h"
#include "sync_exclusive_geometry.h"
#include "sync_sector_geometry.h"
#include "sync_clearance_band.h"
#include "sync_nearest_choice.h"

static std::shared_ptr<const SyncTargetFrame> syncTargetFrame;
class SyncTargetHud {
    SyncTargetReader reader{syncTargetAction,syncAnimationSelection};SyncCandidatePresentation presentation;SyncAutomaticSelection automatic;LevelIdentity commandLevel;bool layout=false,requested=false;ULONGLONG retryAt=0;
    void waiting(const MeathookHudApi* api,const char* status) {
        clear();
        if(!requested&&api&&api->executeCommand){api->executeCommand("com_debugHUD 1");requested=true;}
        std::vector<std::string> lines{syncTargetAction.load()==1?"LAB Plus | Chainsaw":"LAB Plus | Glory Kill",status};
        debugHudStack().publish(DebugHudBlock::SyncTarget,api,lines,6,.72f,0xffffd040u);
    }
public:
    void clear(bool deactivate=false) {std::atomic_store(&syncTargetFrame,std::shared_ptr<const SyncTargetFrame>{});debugHudStack().clear(DebugHudBlock::SyncTarget);presentation.clear();reader.clearRetainedTarget();if(deactivate){automatic.clear();requested=false;commandLevel={};}}
    void frame(const MeathookHudApi* api,const GameProfile* profile,const GraphLookup& lookup) {
        if(!showSyncTarget.load()||!profile) {clear(true);return;}
        const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));const WallMemory memory;
        const auto level=readLevelIdentity(memory,base,*profile);
        if(level!=commandLevel){requested=false;commandLevel=level;}
        if(!level||!gameplayVisible(memory,base,*profile)||readConsoleFraction(memory,base,*profile)>0) {clear();return;}
        if(!syncPreviewProfile(*profile)) {waiting(api,"Finisher preview is not available for this game patch yet.");return;}
        const SyncPatchScope patchScope(*profile);
        if(!layout&&GetTickCount64()>=retryAt) {retryAt=GetTickCount64()+250;layout=syncPreviewLayouts(lookup);}
        if(!layout) {waiting(api,"Finisher preview data unavailable for this game patch.");return;}
        GameCamera camera{};if(!readGameCamera(memory,base,*profile,camera)) {waiting(api,"Waiting for the game view.");return;}
        auto value=reader.capture(memory,base,*profile,level,camera,syncTargetViewDistance.load(),&lookup);
        if(readLevelIdentity(memory,base,*profile)!=level){clear();return;}
        if(value.phase!="ready") {
            waiting(api,value.phase=="unsupported"?"Finisher preview data unavailable for this game patch.":value.phase=="no_target"?"Aim at a living enemy to preview finishers.":"Updating finisher preview.");return;
        }
        automatic.update(value);
        syncRefreshAimMesh(camera,value);
        presentation.update(value,GetTickCount64());
        if(value.action==1)value.exclusiveGuide=std::make_shared<const SyncExclusiveGuide>(syncBuildExclusiveGuide(value));
        value.referenceGuide=std::make_shared<const SyncExclusiveGuide>(syncBuildReferenceGuide(value));
        auto lines=syncPositionGuideLines(value);
        if(!requested&&api&&api->executeCommand) {api->executeCommand("com_debugHUD 1");requested=true;}
        debugHudStack().publish(DebugHudBlock::SyncTarget,api,lines,6,.72f,0xffffd040u);
        std::atomic_store(&syncTargetFrame,std::make_shared<const SyncTargetFrame>(std::move(value)));
    }
};
static std::shared_ptr<const SyncTargetFrame> syncTargetForDraw(const GameCamera& camera) {
    const auto value=std::atomic_load(&syncTargetFrame);
    if(!showSyncTarget.load()||!value||value->action!=syncTargetAction.load()||value->selectedAnimation!=(*std::atomic_load(&syncAnimationSelection))[value->action]||value->phase!="ready"||GetTickCount64()-value->captured>100) return {};
    const auto* profile=currentGameProfile();const auto base=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));const WallMemory memory;
    if(!profile||!syncPreviewProfile(*profile)||readLevelIdentity(memory,base,*profile)!=value->level||!enemyTelemetryIdentity(memory,base,*profile,value->entity)) return {};
    if(value->action==0&&!value->regions.empty()&&!enemyTelemetryIdentity(memory,base,*profile,value->blueprint))return {};
    const SyncPatchScope patchScope(*profile);
    auto fresh=std::make_shared<SyncTargetFrame>(*value);
    if((!readSyncHitSpheres(memory,base,value->entity,fresh->spheres)&&!readSyncHitSpheres(memory,base,value->entity,fresh->spheres))||
       !enemyTelemetryIdentity(memory,base,*profile,value->entity)||!readSyncFacingPose(memory,base,value->entity,fresh->facing)) return {};
    uintptr_t player=0;
    if(!memory.get(value->level.map+profile->mapPlayerOffset,player)||!readSyncPlayerIncoming(memory,player,fresh->incomingYaw))return {};
    Vec3 eye{},direction{};if(!inspectorRay(camera,eye,direction)) return {};
    float nearest=syncTargetViewDistance.load();bool hit=false;for(const auto& sphere:fresh->spheres)if(syncSphereHit(eye,direction,sphere,nearest))hit=true;
    if(fresh->ranges.known){if(!memory.get(player+syncPlayerOffset(0x7d28)+0xb0,fresh->ranges.playerOrigin))return {};fresh->ranges.eyeOffset=subtract(eye,fresh->ranges.playerOrigin);
        fresh->viewPosition=eye;fresh->viewTarget=motionAdd(fresh->facing.origin,syncRangeTransform(fresh->facing,fresh->ranges.viewTargetOffset));
        const auto point=hit?motionAdd(eye,motionScale(direction,nearest)):fresh->viewTarget;fresh->ranges.aimOrigin=subtract(point,fresh->ranges.eyeOffset);fresh->ranges.modelViewOffset=remainderf(fresh->incomingYaw-atan2f(-direction.y,-direction.x),2*syncFacingPi);}
    if(!hit){if(!syncTargetWithinActionRadius(*fresh,syncTargetViewDistance.load()))return {};
        if(!fresh->retainedTarget){fresh->retainedAim=value->aim;fresh->retainedFocus=value->jointFocus;fresh->retainedSelectionKnown=value->nearestChoiceKnown||value->selectionKnown;fresh->retainedNearestKnown=value->nearestChoiceKnown;
            fresh->retainedSelectionTolerance=value->selectionTolerance;fresh->retainedSelectionPose=value->facing;fresh->retainedChainsawRules=value->chainsawRules;}
        fresh->retainedTarget=true;
    }else fresh->retainedTarget=false;
    // A render refresh must not move old selector poses into a new situation.
    float rotationDelta=0;for(unsigned i=0;i<9;++i)rotationDelta=std::max(rotationDelta,fabsf(fresh->facing.axis[i]-value->facing.axis[i]));
    if(syncSelectionDistance(fresh->ranges.playerOrigin,value->ranges.playerOrigin)>.05||syncSelectionDistance(fresh->facing.origin,value->facing.origin)>.01||rotationDelta>.001f){fresh->selectionKnown=false;fresh->nearestSelectionCurrent=false;fresh->aimSelectorSites.clear();for(auto& rule:fresh->chainsawRules)rule.selectionKnown=false;}
    {syncShotBounds(fresh->spheres,fresh->shotBounds);fresh->aim=readSyncAimFrame(memory,base,value->entity,camera);}
    {fresh->playerFootprint=readSyncPlayerFootprint(memory,player,value->level.map);fresh->jointFocus=readSyncJointFocus(memory,base,player,value->entity);
        readSyncSphereFocusGroups(memory,base,value->entity,fresh->spheres);}
    {fresh->exclusiveGuide=fresh->action==1?std::make_shared<const SyncExclusiveGuide>(syncBuildExclusiveGuide(*fresh)):nullptr;
        fresh->referenceGuide=std::make_shared<const SyncExclusiveGuide>(syncBuildReferenceGuide(*fresh));
        fresh->sectorMesh=std::make_shared<const SyncSectorMesh>(syncBuildSectorMesh(*fresh->referenceGuide,fresh->shotBounds));
        if(fresh->playerFootprint.known){const auto origin=syncBuildReferenceGuide(*fresh,false);
            fresh->originSectorMesh=std::make_shared<const SyncSectorMesh>(syncBuildSectorMesh(origin,fresh->shotBounds));
            fresh->clearanceBandMesh=std::make_shared<const SyncSectorMesh>(syncBuildClearanceBand(origin,*fresh->referenceGuide,fresh->shotBounds));}}
    {const std::string selected=syncSelectedAnimation(*fresh);
        syncRefreshAimMesh(camera,*fresh);
        fresh->sectorTone=syncTargetSectorTone(*fresh,*fresh->referenceGuide,*fresh->sectorMesh,selected);
        fresh->sectorToneKnown=true;}
    return fresh;
}
