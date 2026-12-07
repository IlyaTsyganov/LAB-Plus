#pragma once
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
static std::string syncAnimationAimText(const SyncTargetFrame& value,const std::string& name) {
    const auto* aim=syncSelectedAim(value,name);const auto* audit=syncSelectedAudit(value,name);
    if((audit&&audit->checked&&!audit->matched)||!aim||!aim->known)return "Aim rules unavailable for this variant";
    const auto kind=syncBodyAimKind(aim,value.spheres);std::string text;
    if(kind==SyncBodyAimKind::Specific)text="Aim at "+syncBodyGroupLabel(aim->damageGroups);
    else if(kind==SyncBodyAimKind::Missing)text="Required body part not available in this pose";
    else if(kind==SyncBodyAimKind::Unknown)text="Required body area unavailable";
    else if(kind==SyncBodyAimKind::AllCurrentGroups)text="No specific body part";
    else text="No specific body part";
    if(!syncAimUnrestricted(aim->quadrants))text+=" | "+syncAimMaskLabel(aim->quadrants);else if(kind==SyncBodyAimKind::None||kind==SyncBodyAimKind::AllCurrentGroups)text+=" | aim anywhere on target";
    return text;
}
static std::vector<SyncAnimationDisplayHint> syncAnimationDisplayHints(const SyncTargetFrame& value) {
    std::vector<SyncAnimationDisplayHint> result;for(const auto& name:syncAnimationChoices(value)){const auto* audit=syncSelectedAudit(value,name);
        result.push_back({name,audit&&audit->matched?audit->enemy:std::string{},syncAnimationAimText(value,name)});}return result;
}
static bool syncRandomChainsawFront(const SyncTargetFrame& value,const std::string& selected) {
    if(value.action!=1||(selected!="cut_front_01"&&selected!="cut_front_02"))return false;
    const auto* audit=syncSelectedAudit(value,selected);return audit&&audit->matched&&audit->family=="zombie_tier1";
}
static std::vector<std::string> syncPositionGuideLines(const SyncTargetFrame& value) {
    const auto selected=syncSelectedAnimation(value);const bool randomFront=syncRandomChainsawFront(value,selected);
    std::vector<std::string> lines{std::string("LAB Plus | ")+(value.action==1?"Chainsaw":"Glory Kill")};
    if(const auto* audit=syncSelectedAudit(value,selected);audit&&audit->matched)lines.push_back("Target: "+audit->enemy);
    lines.push_back((value.selectedAnimation.empty()?"Automatic: ":"Selected: ")+(selected.empty()?std::string("aim at an enemy"):randomFront?std::string("Front 01 / 02 (random)"):syncZoneLabel(selected)));
    const auto guide=value.referenceGuide?value.referenceGuide:std::make_shared<const SyncExclusiveGuide>(syncBuildReferenceGuide(value));
    std::string status;
    if(value.retainedTarget)status="Reference  -  aim at the enemy to refresh";
    else if(selected.empty())status="No matching preview for this aim";
    else if(!guide->known)status="Preview unavailable for current conditions";
    else {const auto feedback=syncGuideFeedback(value,guide->selected,selected);
        status=feedback.tone==SyncSectorTone::Confirmed?"Ready  -  selected choice confirmed":feedback.tone==SyncSectorTone::Rejected?"Selected animation does not fit current conditions":
            syncExclusiveContains(*guide,value.ranges.playerOrigin)?"Reference  -  selection not confirmed":"Move into the highlighted position zone";
    }
    lines.push_back("Status: "+status);
    SyncRangeVolume actual;std::string name;
    if(syncSelectedVolume(value,actual,name,false)&&!actual.balls.empty()){
        const auto distance=syncGuideStatus(actual,value.ranges.playerOrigin,value.action==1);std::ostringstream text;text.imbue(std::locale::classic());
        text<<std::fixed<<std::setprecision(2)<<"Distance: "<<distance.cameraDistance<<" m / "<<distance.cameraLimit<<" m";lines.push_back(text.str());
    }
    if(randomFront)lines.push_back("Front variant is chosen randomly at activation");
    else if(value.action==0&&value.aimPartMesh&&value.aimPartMesh->known&&(!value.aimPartMesh->fill.empty()||!value.aimPartMesh->quadrantFill.empty()||!value.aimPartMesh->lowerFill.empty()))
        lines.push_back("Aim at a highlighted body area");
    return lines;
}

class SyncCandidatePresentation {
    LevelIdentity level;EntityReference entity;ULONGLONG windowAt=0;
    bool observed=false;std::vector<std::string> gk,cs,directions;
    static void merge(std::vector<std::string>& target,const std::vector<std::string>& values){for(const auto& v:values)if(target.size()<128)target.push_back(v);std::sort(target.begin(),target.end());target.erase(std::unique(target.begin(),target.end()),target.end());}
public:
    bool ready=false;std::vector<std::string> gloryKills,chainsaw,facing;
    void clear(){*this={};}
    void update(const SyncTargetFrame& value,ULONGLONG now) {
        const bool changed=level!=value.level||entity.slot!=value.entity.slot||entity.id!=value.entity.id||entity.generation!=value.entity.generation||entity.address!=value.entity.address;
        if(changed){clear();level=value.level;entity=value.entity;windowAt=now;}
        if(!changed&&now-windowAt>=125){gloryKills=std::move(gk);chainsaw=std::move(cs);facing=std::move(directions);ready=observed;gk.clear();cs.clear();directions.clear();observed=false;windowAt=now;}
        if(value.candidatesReady){observed=true;merge(gk,value.gloryKills);merge(cs,value.chainsaw);}
        std::vector<std::string> matching;
        for(const auto& r:value.regions)if(syncFacingContains(syncFacingYaw(value.facing,r.incoming),r.halfYaw,value.incomingYaw))matching.push_back(r.name);
        merge(directions,matching);
    }
};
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
static void appendSyncTargetGeometry(const GameCamera& camera,const SyncTargetFrame& value,std::vector<Vertex>& output,bool lines) {
    const auto guide=value.referenceGuide?value.referenceGuide:std::make_shared<const SyncExclusiveGuide>(syncBuildReferenceGuide(value));
    const std::string selected=syncSelectedAnimation(value);
    appendSyncAimBox(camera,value.shotBounds,value.aim,nullptr,output,lines);
    if(value.action==0){const auto aimParts=value.aimPartMesh&&value.aimPartSignature==syncAimMeshSignature(camera,value,selected)?value.aimPartMesh:std::make_shared<const SyncAimPartMesh>(syncBuildTargetAimMesh(camera,value));
        appendSyncAimPartMesh(*aimParts,output,lines);}
    const auto mesh=value.sectorMesh?value.sectorMesh:std::make_shared<const SyncSectorMesh>(syncBuildSectorMesh(*guide,value.shotBounds));
    const auto tone=value.sectorToneKnown?value.sectorTone:syncTargetSectorTone(value,*guide,*mesh,selected);
    auto originMesh=value.originSectorMesh,bandMesh=value.clearanceBandMesh;
    if(!originMesh&&!bandMesh&&value.playerFootprint.known&&guide->known){const auto origin=syncBuildReferenceGuide(value,false);
        originMesh=std::make_shared<const SyncSectorMesh>(syncBuildSectorMesh(origin,value.shotBounds));
        bandMesh=std::make_shared<const SyncSectorMesh>(syncBuildClearanceBand(origin,*guide,value.shotBounds));}
    if(originMesh&&originMesh->known&&bandMesh&&bandMesh->known){
        if(lines){appendSyncSectorMesh(*originMesh,output,true,SyncSectorTone::Reference);return;}
        appendSyncSectorMesh(*bandMesh,output,false,SyncSectorTone::Waiting);
        appendSyncSectorFaces(*originMesh,output,bandMesh->fill.empty()?tone:SyncSectorTone::Waiting,false);
        appendSyncSectorFaces(*mesh,output,tone,true);return;}
    appendSyncSectorMesh(*mesh,output,lines,tone);
}
