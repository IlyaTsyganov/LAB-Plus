#pragma once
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

static std::string syncZoneLabel(std::string name) {
    for(const char* prefix:{"kill_","cut_"})if(name.rfind(prefix,0)==0)name.erase(0,strlen(prefix));
    std::replace(name.begin(),name.end(),'_',' ');if(!name.empty()&&name[0]>='a'&&name[0]<='z')name[0]-='a'-'A';return name;
}
static std::shared_ptr<const SyncTargetFrame> syncTargetFrame;
static std::vector<std::string> syncAnimationChoices(const SyncTargetFrame& value) {
    if(value.action==1)return value.chainsawAnimations;
    std::vector<std::string> choices;for(const auto& rule:value.animationRules)if(rule.action==0)choices.push_back(rule.name);
    for(const auto& region:value.regions)if(std::find(choices.begin(),choices.end(),region.name)==choices.end())choices.push_back(region.name);return choices;
}
static bool syncFocusMatches(const SyncAimRequirement& rule,const SyncJointFocus& focus){return rule.damageGroups.empty()||(focus.known&&std::find(rule.damageGroups.begin(),rule.damageGroups.end(),focus.group)!=rule.damageGroups.end());}
static std::string syncSelectedAnimation(const SyncTargetFrame& value) {
    if(!value.selectedAnimation.empty())return value.selectedAnimation;
    if(value.automaticResolved)return value.automaticAnimation;
    // Raw-reader callers also avoid defaulting to an aerial animation on the
    // ground. The HUD's automatic resolver additionally checks actual areas.
    if(value.action==0)for(const auto& region:value.regions)if(region.minZ==0&&syncAimDefinitelyMatches(region.aim,value.aim.quadrant)&&syncFocusMatches(region.aim,value.jointFocus))return region.name;
    const auto choices=syncAnimationChoices(value);return choices.empty()?std::string{}:choices.front();
}
static bool syncSelectedVolume(const SyncTargetFrame& value,SyncRangeVolume& volume,std::string& selected,bool requireInterior=true) {
    const auto choices=syncAnimationChoices(value);selected=syncSelectedAnimation(value);
    if(selected.empty()||std::find(choices.begin(),choices.end(),selected)==choices.end())return false;
    if(value.action==1){if(!value.hasChainsaw)return false;return syncRangeBuild(nullptr,value.facing,value.ranges,true,value.incomingYaw,volume,requireInterior);}
    bool found=false;
    for(const auto& region:value.regions)if(region.name==selected){SyncRangeVolume branch;
        if(!syncRangeBuild(&region,value.facing,value.ranges,false,value.incomingYaw,branch,requireInterior))continue;
        if(!found||syncRangeContains(branch,value.ranges.playerOrigin)){volume=std::move(branch);found=true;if(syncRangeContains(volume,value.ranges.playerOrigin))break;}}
    return found;
}
static const SyncAimRequirement* syncSelectedAim(const SyncTargetFrame& value,const std::string& selected) {
    for(const auto& rule:value.animationRules)if(rule.action==value.action&&rule.name==selected)return &rule.aim;
    if(value.action==1){for(const auto& rule:value.chainsawRules)if(rule.name==selected)return &rule.aim;}
    else for(const auto& rule:value.regions)if(rule.name==selected)return &rule.aim;return nullptr;
}
static const SyncRuleAudit* syncSelectedAudit(const SyncTargetFrame& value,const std::string& selected) {
    for(const auto& rule:value.animationRules)if(rule.action==value.action&&rule.name==selected)return &rule.audit;
    if(value.action==1){for(const auto& rule:value.chainsawRules)if(rule.name==selected)return &rule.audit;}
    else for(const auto& rule:value.regions)if(rule.name==selected)return &rule.audit;return nullptr;
}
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
// Aim guidance is an availability reference. Requiring an exclusive standing
// area or a matching current aim here hides the very parts we need to show.
// Keep full native aim scopes separate: merging their groups and quadrants
// independently would invent combinations no interaction accepts.
static std::vector<SyncAimRequirement> syncRangeVisibleAimRequirements(const SyncTargetFrame& value) {
    std::vector<SyncAimRequirement> result;
    auto add=[&](const SyncAimRequirement& aim){
        if(!aim.known||!syncAimMaskKnown(aim.quadrants))return;
        if(std::none_of(result.begin(),result.end(),[&](const auto& other){return syncSameAimRule(aim,other);}))result.push_back(aim);
    };
    if(!value.selectedAnimation.empty()){
        // Manual aim guidance must also disappear beyond a known distance
        // limit. Unknown transforms may still expose the authored aim hint.
        if(value.ranges.known){bool known=false,inside=false;SyncRangeVolume volume;
            if(value.action==1&&value.hasChainsaw){known=syncRangeBuild(nullptr,value.facing,value.ranges,true,value.incomingYaw,volume,false);if(known)inside=syncRangeContains(volume,value.ranges.playerOrigin);}
            else if(value.action==0)for(const auto& region:value.regions)if(region.name==value.selectedAnimation&&
                syncRangeBuild(&region,value.facing,syncTargetReferenceLimits(value.facing,value.ranges),false,value.incomingYaw,volume,false)){
                    known=true;volume.planes.clear();volume.wideFacing=false;inside|=syncRangeContains(volume,value.ranges.playerOrigin);
                }
            if(known&&!inside)return result;
        }
        if(const auto* aim=syncSelectedAim(value,value.selectedAnimation))add(*aim);
        return result;
    }
    if(!value.rulesCoherent||!value.ranges.known)return result;
    const auto limits=syncTargetReferenceLimits(value.facing,value.ranges);
    if(value.action==0){
        if(value.regionState!="ready")return result;
        for(const auto& region:value.regions){SyncRangeVolume volume;
            if(syncRangeBuild(&region,value.facing,limits,false,value.incomingYaw,volume,false)&&syncRangeContains(volume,value.ranges.playerOrigin))add(region.aim);
        }
    }else if(value.hasChainsaw){
        SyncRangeVolume volume;
        if(syncRangeBuild(nullptr,value.facing,limits,true,value.incomingYaw,volume,false)&&syncRangeContains(volume,value.ranges.playerOrigin))
            for(const auto& rule:value.chainsawRules)if(rule.quick)add(rule.aim);
    }
    return result;
}
#include "sync_body_choice.h"
static std::vector<SyncAimRequirement> syncVisibleAimRequirements(const SyncTargetFrame& value) {
    const auto plan=syncBodyChoicePlan(value);return plan.applies?plan.coverage:syncRangeVisibleAimRequirements(value);
}
static bool syncHasNamedBodyAim(const SyncTargetFrame& value,const std::vector<SyncAimRequirement>& scopes) {
    // Only the occupied sector (or explicit manual selection) determines the
    // partition. Front-only limbs must not override side/back upper+lower.
    for(const auto& aim:scopes)if(syncBodyAimKind(&aim,value.spheres)==SyncBodyAimKind::Specific)return true;
    return false;
}
static SyncAimDetail syncTargetAimDetail(const SyncTargetFrame& value,const std::vector<SyncAimRequirement>& scopes) {
    const auto plan=syncBodyChoicePlan(value);if(plan.applies)return plan.detail;
    if(syncHasNamedBodyAim(value,scopes))return SyncAimDetail::Anatomy;
    for(const auto& aim:scopes)if(!syncAimUnrestricted(aim.quadrants))return SyncAimDetail::Halves;
    return SyncAimDetail::WholeBody;
}
static SyncAimColourRules syncTargetAimColourRules(const SyncTargetFrame& value,const std::vector<SyncAimRequirement>& scopes) {
    const auto plan=syncBodyChoicePlan(value);if(plan.applies)return plan.colours;
    SyncAimColourRules result;
    auto add=[](auto& groups,const std::string& group){if(std::find(groups.begin(),groups.end(),group)==groups.end())groups.push_back(group);};
    for(const auto& aim:scopes){const bool named=syncBodyAimKind(&aim,value.spheres)==SyncBodyAimKind::Specific;
        const bool lower=!syncAimUnrestricted(aim.quadrants)&&!(aim.quadrants&3);
        for(unsigned q=0;q<4;++q)if(syncAimMatches(aim,1u<<q)){
            if(named)for(const auto& group:aim.damageGroups)add(result.namedGroups[q],group);
            if(lower){if(aim.damageGroups.empty())result.lowerAny|=1u<<q;
                else for(const auto& group:aim.damageGroups)add(result.lowerGroups[q],group);}
        }
    }return result;
}
// Union accepted groups WITHIN each screen quadrant first. This removes
// duplicate patches without crossing groups from disjoint native aim scopes.
static std::vector<SyncAimRequirement> syncDisjointAimRequirements(const std::vector<SyncAimRequirement>& scopes) {
    std::vector<SyncAimRequirement> result;
    for(uint32_t quadrant:{1u,2u,4u,8u}){
        SyncAimRequirement part;part.quadrants=quadrant;bool accepted=false;
        for(const auto& aim:scopes)if(syncAimMatches(aim,quadrant)){
            accepted=true;if(aim.damageGroups.empty()){part.damageGroups.clear();break;}
            for(const auto& group:aim.damageGroups)if(std::find(part.damageGroups.begin(),part.damageGroups.end(),group)==part.damageGroups.end())part.damageGroups.push_back(group);
        }
        if(!accepted)continue;
        const auto key=syncAimGroupKey(part.damageGroups);
        const auto same=std::find_if(result.begin(),result.end(),[&](const auto& other){return syncAimGroupKey(other.damageGroups)==key;});
        if(same==result.end())result.push_back(std::move(part));else same->quadrants|=quadrant;
    }
    return result;
}
static SyncAimPartMesh syncBuildTargetAimMesh(const GameCamera& camera,const SyncTargetFrame& value) {
    if(value.action==1){SyncAimPartMesh empty;empty.known=true;return empty;}
    const auto plan=syncBodyChoicePlan(value);const auto scopes=plan.applies?plan.coverage:syncRangeVisibleAimRequirements(value);
    const auto detail=plan.applies?plan.detail:syncTargetAimDetail(value,scopes);
    const auto colours=plan.applies?plan.colours:syncTargetAimColourRules(value,scopes);
    SyncAimPartMesh result;result.known=true;
    // Availability/required-focus metadata stays tied to native authoring.
    for(const auto& aim:plan.applies?plan.sources:scopes)result.required|=!aim.damageGroups.empty()&&syncBodyAimKind(&aim,value.spheres)!=SyncBodyAimKind::AllCurrentGroups;
    for(const auto& aim:syncDisjointAimRequirements(scopes)){
        const auto part=syncBuildAimPartMesh(camera,value.shotBounds,value.aim,&aim,value.spheres,true,true,detail,&colours);
        if(!part.known)continue;
        result.fill.insert(result.fill.end(),part.fill.begin(),part.fill.end());result.outline.insert(result.outline.end(),part.outline.begin(),part.outline.end());
        result.quadrantFill.insert(result.quadrantFill.end(),part.quadrantFill.begin(),part.quadrantFill.end());
        result.quadrantOutline.insert(result.quadrantOutline.end(),part.quadrantOutline.begin(),part.quadrantOutline.end());
        result.lowerFill.insert(result.lowerFill.end(),part.lowerFill.begin(),part.lowerFill.end());
        result.lowerOutline.insert(result.lowerOutline.end(),part.lowerOutline.begin(),part.lowerOutline.end());
    }
    return result;
}
static uint64_t syncAimMeshSignature(const GameCamera& camera,const SyncTargetFrame& value,const std::string& selected) {
    uint64_t hash=1469598103934665603ull;auto bytes=[&](const void* at,size_t count){const auto* data=static_cast<const unsigned char*>(at);for(size_t i=0;i<count;++i){hash^=data[i];hash*=1099511628211ull;}};
    auto string=[&](const std::string& s){bytes(s.data(),s.size());const unsigned char end=0;bytes(&end,1);};
    string(selected);bytes(&value.action,sizeof(value.action));for(uintptr_t p:{value.entity.address,value.entity.map,value.entity.slot})bytes(&p,sizeof(p));
    bytes(&value.entity.id,sizeof(value.entity.id));bytes(&value.entity.generation,sizeof(value.entity.generation));bytes(camera.matrix,64);bytes(camera.position,12);
    bytes(value.shotBounds,24);bytes(&value.aim.known,sizeof(bool));bytes(value.aim.bounds,24);
    const bool manual=!value.selectedAnimation.empty();bytes(&manual,sizeof(manual));
    const auto scopes=syncVisibleAimRequirements(value);const auto detail=syncTargetAimDetail(value,scopes);bytes(&detail,sizeof(detail));
    for(const auto& aim:scopes){bytes(&aim.known,sizeof(bool));bytes(&aim.quadrants,4);string(syncAimGroupKey(aim.damageGroups));}
    const auto colours=syncTargetAimColourRules(value,scopes);bytes(&colours.lowerAny,sizeof(colours.lowerAny));
    for(unsigned q=0;q<4;++q){string(syncAimGroupKey(colours.namedGroups[q]));string(syncAimGroupKey(colours.lowerGroups[q]));}
    for(const auto& s:value.spheres){bytes(&s.center,sizeof(Vec3));bytes(&s.radius,4);bytes(&s.focusKnown,sizeof(bool));string(s.focusGroup);}return hash?hash:1;
}
static void syncRefreshAimMesh(const GameCamera& camera,SyncTargetFrame& value) {
    const auto selected=syncSelectedAnimation(value);value.aimPartMesh=std::make_shared<const SyncAimPartMesh>(syncBuildTargetAimMesh(camera,value));
    value.aimPartAnimation=selected;value.aimPartAction=value.action;value.aimPartEntity=value.entity;value.aimPartSignature=syncAimMeshSignature(camera,value,selected);
}
struct SyncNativeSelection {bool known=false;std::vector<std::string> possible;};
// Current valid native candidates only. Never extrapolate these sites into
// future player positions or turn this observation into an activation promise.
static SyncNativeSelection syncNativeSelection(const SyncTargetFrame& value) {
    SyncNativeSelection result;
    const bool nativeNearest=syncBodyNearest(value);
    if(!(nativeNearest?value.nearestSelectionCurrent:value.selectionKnown)||!value.candidatesReady||(value.action==0?value.pendingGloryKill:value.pendingChainsaw)||
       (!nativeNearest&&(!std::isfinite(value.selectionTolerance)||value.selectionTolerance<=0))||!syncRangeFinite(value.ranges.playerOrigin))return result;
    const auto& eligible=value.action==0?value.gloryKills:value.chainsaw;std::vector<const SyncNativeChoice*> candidates;
    for(const auto& name:eligible){bool found=false;for(const auto& row:value.nativeChoices)if(row.action==value.action&&row.name==name){if(!row.known)return result;candidates.push_back(&row);found=true;}if(!found)return result;}
    result.known=true;if(candidates.empty())return result;
    if(nativeNearest){const SyncNativeChoice* best=nullptr;float nearest=FLT_MAX;size_t bestOrder=SIZE_MAX;bool tieUnknown=false;
        for(const auto* c:candidates){const auto distance=syncNearestDistanceSquared(value.ranges.playerOrigin,c->position);
            const size_t order=c->order!=SIZE_MAX?c->order:syncBodyChoiceOrder(value,c->action,c->name,c->declaration);
            if(!best||c->priority>best->priority||(c->priority==best->priority&&distance<nearest)){best=c;nearest=distance;bestOrder=order;tieUnknown=false;}
            else if(c->priority==best->priority&&distance==nearest&&c->name!=best->name){if(order==SIZE_MAX||bestOrder==SIZE_MAX)tieUnknown=true;else if(order<bestOrder){best=c;bestOrder=order;}}
        }
        if(tieUnknown){result.known=false;return result;}
        if(best)result.possible.push_back(best->name);return result;
    }
    float best=-FLT_MAX;for(const auto* c:candidates)best=std::max(best,c->priority);
    double nearest=DBL_MAX;for(const auto* c:candidates)if(c->priority==best)nearest=std::min(nearest,syncSelectionDistance(value.ranges.playerOrigin,c->position));
    for(const auto* c:candidates)if(c->priority==best&&syncSelectionDistance(value.ranges.playerOrigin,c->position)<nearest+value.selectionTolerance+.0001)result.possible.push_back(c->name);
    std::sort(result.possible.begin(),result.possible.end());result.possible.erase(std::unique(result.possible.begin(),result.possible.end()),result.possible.end());return result;
}
static bool syncAimRuleReady(const SyncAimRequirement& rule,const SyncTargetFrame& value){return rule.known&&syncAimMaskKnown(rule.quadrants)&&(syncAimUnrestricted(rule.quadrants)||value.aim.known);}
static bool syncRulePossible(const SyncAimRequirement& rule,const SyncTargetFrame& value){return syncAimMatches(rule,value.aim.quadrant)&&(!value.jointFocus.known||syncFocusMatches(rule,value.jointFocus));}
// An uninstantiated alternative belongs to an existing interaction only when
// both names were audited against that exact assigned declaration. Its start
// pose is never borrowed for selecting that inactive alternative itself.
static bool syncChainsawAlternativeCovered(const SyncTargetFrame& value,const std::string& name) {
    for(const auto& authored:value.animationRules)if(authored.action==1&&authored.name==name&&authored.audit.matched)
        for(const auto& active:value.chainsawRules)if(active.audit.matched&&active.audit.declaration==authored.audit.declaration&&syncSameAimRule(active.aim,authored.aim))return true;
    return false;
}
static SyncExclusiveGuide syncBuildNearestGkGuide(const SyncTargetFrame& value,bool bodyClearance,size_t selectedBranch) {
    SyncExclusiveGuide result;const auto name=syncSelectedAnimation(value);
    if(value.regionState!="ready"||!value.rulesCoherent||!value.ranges.known){result.detail="Waiting for complete native selection rules";return result;}
    if(bodyClearance&&!value.playerFootprint.known){result.detail="Player collider bounds unavailable";return result;}
    std::vector<SyncExclusiveGuide> branches;
    for(size_t index=0;index<value.regions.size();++index){const auto& chosen=value.regions[index];
        if(chosen.name!=name||(selectedBranch!=SIZE_MAX&&index!=selectedBranch))continue;
        SyncRangeVolume selected;
        if(!chosen.priorityKnown||!syncRangeBuild(&chosen,value.facing,value.ranges,false,value.incomingYaw,selected,false))return result;
        const auto& aim=value.retainedTarget?value.retainedAim:value.aim;const auto& focus=value.retainedTarget?value.retainedFocus:value.jointFocus;
        if(!chosen.aim.known||(!syncAimUnrestricted(chosen.aim.quadrants)&&!aim.known)||(!chosen.aim.damageGroups.empty()&&!focus.known))return result;
        if(!syncAimDefinitelyMatches(chosen.aim,aim.quadrant)||!syncFocusMatches(chosen.aim,focus)){
            result.known=true;result.selected=selected;result.z=value.ranges.playerOrigin.z;result.detail="Aim at the selected animation's highlighted body area";return result;}
        const Vec3 site=motionAdd(value.facing.origin,syncRangeTransform(value.facing,chosen.start));
        const size_t order=syncBodyChoiceOrder(value,0,chosen.name,chosen.audit.declaration);
        std::vector<SyncRangeVolume> competitors;
        for(size_t otherIndex=0;otherIndex<value.regions.size();++otherIndex){const auto& other=value.regions[otherIndex];
            if(otherIndex==index||other.name==name)continue;
            if(!other.aim.known)return result;
            if(!syncAimMatches(other.aim,aim.quadrant)||!syncFocusMatches(other.aim,focus))continue;
            if(!other.priorityKnown)return result;
            if(other.priority<chosen.priority)continue;
            SyncRangeVolume volume;if(!syncRangeBuild(&other,value.facing,value.ranges,false,value.incomingYaw,volume,false))return result;
            if(other.priority==chosen.priority){
                const Vec3 otherSite=motionAdd(value.facing.origin,syncRangeTransform(value.facing,other.start));
                const Vec3 n=motionScale(subtract(site,otherSite),2);
                if(dot(n,n)<1e-16f){const auto otherOrder=syncBodyChoiceOrder(value,0,other.name,other.audit.declaration);
                    if(order!=SIZE_MAX&&otherOrder!=SIZE_MAX&&order<otherOrder)continue;
                }else{
                    const double d=double(otherSite.x)*otherSite.x+double(otherSite.y)*otherSite.y+double(otherSite.z)*otherSite.z-
                        double(site.x)*site.x-double(site.y)*site.y-double(site.z)*site.z;
                    // Exclude only where this competitor is eligible AND wins
                    // the nearest comparison, not its entire facing sector.
                    volume.planes.push_back({n,d});
                }
            }
            for(auto part:syncRangeConvexParts(volume))competitors.push_back(std::move(part));
        }
        if(selected.wideFacing)competitors.push_back(syncRangeOutsideWide(selected));
        if(bodyClearance){selected=syncFootprintVolume(std::move(selected),value.playerFootprint,false);
            for(auto& other:competitors)other=syncFootprintVolume(std::move(other),value.playerFootprint,true);}
        auto branch=syncExclusiveBuild(std::move(selected),std::move(competitors),value.ranges.playerOrigin.z);
        branch.detail="Priority / nearest-start boundary | aim and foot height checked";branches.push_back(std::move(branch));
    }
    if(branches.size()==1)return branches.front();
    return syncExclusiveUnion(std::move(branches));
}
static SyncExclusiveGuide syncBuildExclusiveGuide(const SyncTargetFrame& value,bool bodyClearance=false,bool requiredAimReference=false,size_t selectedBranch=SIZE_MAX) {
    if(syncBodyNearest(value)&&value.action==0)return syncBuildNearestGkGuide(value,bodyClearance,selectedBranch);
    SyncExclusiveGuide result;SyncRangeVolume selected;std::string name;
    if(!value.rulesCoherent){result.detail="Animation rules are changing | standing area unavailable";return result;}
    if(!syncSelectedVolume(value,selected,name,false)){result.detail=!value.ranges.known?value.ranges.detail:value.automaticResolved&&value.selectedAnimation.empty()&&!value.automaticDetail.empty()?value.automaticDetail:"No supported area for this selection on this enemy";return result;}
    if(value.action==0&&selectedBranch==SIZE_MAX){std::vector<size_t> indices;
        for(size_t i=0;i<value.regions.size();++i)if(value.regions[i].name==name)indices.push_back(i);
        if(indices.size()>1){std::vector<SyncExclusiveGuide> branches;
            for(auto i:indices)branches.push_back(syncBuildExclusiveGuide(value,bodyClearance,requiredAimReference,i));
            return syncExclusiveUnion(std::move(branches));}}
    if(value.action==0&&selectedBranch!=SIZE_MAX&&!syncRangeBuild(&value.regions[selectedBranch],value.facing,value.ranges,false,value.incomingYaw,selected,false)){
        result.detail="Same-animation native branch unsupported";return result;}
    result.selected=selected;result.z=value.ranges.playerOrigin.z;
    const auto* aim=syncSelectedAim(value,name);
    const bool planningAim=requiredAimReference&&value.action==0&&aim&&
        ((!aim->damageGroups.empty()&&syncBodyAimKind(aim,value.spheres)==SyncBodyAimKind::Specific)||
         (value.automaticResolved&&aim->damageGroups.empty()&&!syncAimUnrestricted(aim->quadrants)));
    if(!aim||!syncAimRuleReady(*aim,value)){result.detail="Aim requirements unavailable for this animation";return result;}
    if(!planningAim&&!syncAimDefinitelyMatches(*aim,value.aim.quadrant)){result.known=true;result.selected=selected;result.z=value.ranges.playerOrigin.z;
        result.detail="Aim at "+syncAimMaskLabel(aim->quadrants)+" of the target, away from centre lines; standing area hidden for this aim";return result;}
    if(!planningAim&&!aim->damageGroups.empty()&&!value.jointFocus.known){result.detail="Native joint focus unavailable for this animation";return result;}
    if(!planningAim&&!syncFocusMatches(*aim,value.jointFocus)){result.known=true;result.detail="Aim at the required joint group | current native focus does not match";return result;}
    if(bodyClearance&&!value.playerFootprint.known){result.detail="Player collider bounds unavailable | clearance area hidden";return result;}
    std::vector<SyncRangeVolume> competitors;
    const SyncChainsawRule* chosenRule=nullptr;std::vector<const SyncChainsawRule*> selectionOthers;
    if(value.action==0){if(value.regionState!="ready"){result.detail="Exclusive area unavailable: some animation rules are unknown";return result;}
        const auto chosen=selectedBranch==SIZE_MAX?std::find_if(value.regions.begin(),value.regions.end(),[&](const auto& r){return r.name==name;}):value.regions.begin()+selectedBranch;
        for(const auto& region:value.regions)if(region.name!=name){SyncRangeVolume other;
            if(!syncAimRuleReady(region.aim,value)){result.detail="Exclusive area unavailable: competing aim rule unknown";return result;}
            if(chosen!=value.regions.end()&&!syncGkCanCompete(*chosen,region))continue;
            auto effectiveAim=*aim;
            // Use the accepted current screen half while planning a specific
            // limb. Wrong-aim previews still retain the full authored scope.
            if(planningAim&&value.aim.known&&syncAimDefinitelyMatches(*aim,value.aim.quadrant))effectiveAim.quadrants=value.aim.quadrant;
            if(planningAim?!syncAimScopesOverlap(effectiveAim,region.aim):!syncRulePossible(region.aim,value))continue;
            if(planningAim&&aim->damageGroups.empty()&&value.jointFocus.known&&!syncFocusMatches(region.aim,value.jointFocus))continue;
            // Building constraints does not require a guessed interior seed.
            // A competing volume must never be ignored merely for failing it.
            if(!syncRangeBuild(&region,value.facing,value.ranges,false,value.incomingYaw,other,false)){result.detail="Exclusive area unavailable: competing rule unsupported";return result;}
            for(auto part:syncRangeConvexParts(other))competitors.push_back(std::move(part));}}
    else {bool chosenQuick=false;
        for(const auto& animation:value.chainsawAnimations){const auto found=std::find_if(value.chainsawRules.begin(),value.chainsawRules.end(),[&](const auto& rule){return rule.name==animation;});
            if(found==value.chainsawRules.end()&&animation!=name&&syncChainsawAlternativeCovered(value,animation))continue;
            if(found==value.chainsawRules.end()||!syncAimRuleReady(found->aim,value)){result.detail=animation==name?"Selected Chainsaw alternative is not currently prepared by the game":"Exclusive Chainsaw area unavailable: native aim rule unknown";return result;}
            if(animation==name){chosenQuick=found->quick;chosenRule=&*found;continue;}
            if(syncRulePossible(found->aim,value))selectionOthers.push_back(&*found);}
        if(!chosenQuick){result.detail="This Chainsaw interaction uses unsupported position checks";return result;}
        if(!selectionOthers.empty()){
            if(!(syncBodyNearest(value)||value.selectionKnown)||!chosenRule||!chosenRule->selectionKnown||std::any_of(selectionOthers.begin(),selectionOthers.end(),[](const auto* rule){return !rule->selectionKnown||!rule->quick;})){
                result.detail="Waiting for coherent native Chainsaw priorities and start poses";return result;}
            if(std::any_of(selectionOthers.begin(),selectionOthers.end(),[&](const auto* rule){return rule->priority>chosenRule->priority;})){
                result.known=true;result.selected=selected;result.z=value.ranges.playerOrigin.z;result.currentPoses=true;
                result.detail="Selected Chainsaw has lower native priority | no area for this snapshot";return result;}}
    }
    if(selected.wideFacing)competitors.push_back(syncRangeOutsideWide(selected));
    if(bodyClearance){selected=syncFootprintVolume(std::move(selected),value.playerFootprint,false);for(auto& other:competitors)other=syncFootprintVolume(std::move(other),value.playerFootprint,true);}
    result=syncExclusiveBuild(std::move(selected),std::move(competitors),value.ranges.playerOrigin.z);
    result.requiredAimReference=planningAim;
    if(value.action==1&&chosenRule&&!selectionOthers.empty()){
        std::vector<Vec3> equalPriority;for(const auto* rule:selectionOthers)if(rule->priority==chosenRule->priority){
            if(syncBodyNearest(value)&&syncNearestDistanceSquared(rule->selectionPosition,chosenRule->selectionPosition)==0){
                const auto chosenOrder=syncBodyChoiceOrder(value,1,chosenRule->name,chosenRule->audit.declaration),otherOrder=syncBodyChoiceOrder(value,1,rule->name,rule->audit.declaration);
                if(chosenOrder!=SIZE_MAX&&otherOrder!=SIZE_MAX&&chosenOrder<otherOrder)continue;
            }
            equalPriority.push_back(rule->selectionPosition);
        }
        if(equalPriority.empty()){result.currentPoses=true;result.detail="Selected Chainsaw has sole highest native priority | CURRENT snapshot";}
        else {Vec3 site=chosenRule->selectionPosition;double tolerance=syncBodyNearest(value)?0:value.selectionTolerance;
            if(bodyClearance){const Vec3 center{(value.playerFootprint.minimum.x+value.playerFootprint.maximum.x)*.5f,(value.playerFootprint.minimum.y+value.playerFootprint.maximum.y)*.5f,0};
                site=subtract(site,center);for(auto& other:equalPriority)other=subtract(other,center);tolerance+=2*syncFootprintRadius(value.playerFootprint);}
            syncExclusiveSelectPoses(result,site,equalPriority,tolerance);}}
    return result;
}
static SyncExclusiveGuide syncBuildReferenceGuide(const SyncTargetFrame& value,bool bodyClearance=true) {
    auto reference=value;reference.ranges=syncTargetReferenceLimits(value.facing,value.ranges);
    if(value.retainedTarget){reference.aim=value.retainedAim;reference.jointFocus=value.retainedFocus;}
    bool currentSelector=syncBodyNearest(value)||value.selectionKnown;
    for(const auto& name:value.chainsawAnimations)if(std::none_of(value.chainsawRules.begin(),value.chainsawRules.end(),[&](const auto& rule){return rule.name==name&&rule.selectionKnown;})&&!syncChainsawAlternativeCovered(value,name))currentSelector=false;
    const bool retainedSelector=value.retainedTarget&&value.action==1&&!currentSelector&&value.retainedSelectionKnown&&
        syncFacingOrthonormal(value.retainedSelectionPose.axis)&&syncPreviewFinite(value.retainedSelectionPose.origin);
    if(retainedSelector){reference.selectionKnown=true;reference.nearestChoiceKnown=value.retainedNearestKnown;reference.selectionTolerance=value.retainedSelectionTolerance;reference.chainsawRules=value.retainedChainsawRules;
        // Keep the sampled selector arrangement in the enemy's frame. This is
        // a reference diagram, never a refreshed native candidate observation.
        for(auto& rule:reference.chainsawRules){const auto delta=subtract(rule.selectionPosition,value.retainedSelectionPose.origin);Vec3 local{};
            local={dot(delta,{value.retainedSelectionPose.axis[0],value.retainedSelectionPose.axis[1],value.retainedSelectionPose.axis[2]}),
                   dot(delta,{value.retainedSelectionPose.axis[3],value.retainedSelectionPose.axis[4],value.retainedSelectionPose.axis[5]}),
                   dot(delta,{value.retainedSelectionPose.axis[6],value.retainedSelectionPose.axis[7],value.retainedSelectionPose.axis[8]})};
            rule.selectionPosition=motionAdd(value.facing.origin,syncRangeTransform(value.facing,local));}}
    reference.exclusiveGuide.reset();reference.referenceGuide.reset();reference.sectorMesh.reset();
    auto guide=syncBuildExclusiveGuide(reference,bodyClearance,true);
    if(retainedSelector&&guide.known)guide.detail="Reference from last aimed Chainsaw poses | aim at target to refresh";
    return guide;
}
class SyncAutomaticSelection {
    LevelIdentity level;EntityReference target;std::array<std::string,2> choices;
public:
    void clear(){*this={};}
    void update(SyncTargetFrame& value) {
        if(value.level!=level||value.entity.address!=target.address||value.entity.id!=target.id||value.entity.generation!=target.generation||value.entity.slot!=target.slot){clear();level=value.level;target=value.entity;}
        value.automaticResolved=value.selectedAnimation.empty();value.automaticAnimation.clear();value.automaticDetail.clear();
        value.exclusiveGuide.reset();value.referenceGuide.reset();value.sectorMesh.reset();value.originSectorMesh.reset();value.clearanceBandMesh.reset();value.aimPartMesh.reset();value.aimPartSignature=0;value.sectorToneKnown=false;
        if(!value.automaticResolved)return;
        auto& previous=choices[value.action];const auto available=syncAnimationChoices(value);
        if(syncBodyNearest(value)){
            const auto& aim=value.retainedTarget?value.retainedAim:value.aim;const auto& focus=value.retainedTarget?value.retainedFocus:value.jointFocus;
            if(aim.known&&aim.quadrant&&focus.known){const auto rows=syncBodyChoiceRows(value);const auto* winner=syncBodyChoiceWinner(rows,focus.group,aim.quadrant);
                if(winner&&std::find(available.begin(),available.end(),winner->name)!=available.end()){
                    previous=value.automaticAnimation=winner->name;value.automaticDetail="Nearest native start for current aim | reference";return;}}
            previous.clear();value.automaticDetail="Nearest native choice unavailable for this aim";return;
        }
        auto aimNow=[&](const std::string& name){const auto* aim=syncSelectedAim(value,name);return aim&&syncAimDefinitelyMatches(*aim,value.retainedTarget?value.retainedAim.quadrant:value.aim.quadrant)&&syncFocusMatches(*aim,value.retainedTarget?value.retainedFocus:value.jointFocus);};
        auto drawable=[&](const SyncExclusiveGuide& guide){if(!guide.known||guide.pieces.empty())return false;const auto mesh=syncBuildSectorMesh(guide,value.shotBounds);return mesh.known&&!mesh.fill.empty();};
        std::string best,unavailable;int bestRank=-1;
        const auto limits=syncTargetReferenceLimits(value.facing,value.ranges);
        // Check cheap enclosing native volumes first. A former selection may
        // remain a fallback, but it must not mask entry into a different zone.
        for(const auto& animation:available){value.automaticAnimation=animation;const bool matchingAim=aimNow(animation);
            const auto* aim=syncSelectedAim(value,animation);
            const bool conditional=value.action==0&&aim&&(aim->damageGroups.empty()||syncBodyAimKind(aim,value.spheres)==SyncBodyAimKind::Specific);
            if(!matchingAim&&!conditional)continue;
            SyncRangeVolume enclosing;bool supported=false;
            if(value.action==1)supported=syncRangeBuild(nullptr,value.facing,limits,true,value.incomingYaw,enclosing,false);
            else for(const auto& region:value.regions)if(region.name==animation){supported=syncRangeBuild(&region,value.facing,limits,false,value.incomingYaw,enclosing,false);if(supported&&syncRangeContains(enclosing,value.ranges.playerOrigin))break;}
            if(!supported||!syncRangeContains(enclosing,value.ranges.playerOrigin))continue;
            const auto guide=syncBuildReferenceGuide(value);
            if(!guide.known){if(unavailable.empty())unavailable=guide.detail;continue;}
            const bool core=syncExclusiveContains(guide,value.ranges.playerOrigin);
            const auto origin=core?SyncExclusiveGuide{}:syncBuildReferenceGuide(value,false);
            const bool entered=core||syncExclusiveContains(origin,value.ranges.playerOrigin);
            if(!entered||(!drawable(guide)&&!drawable(origin)))continue;
            const int rank=(matchingAim?4:2)+(core?1:0);
            if(rank>bestRank||(rank==bestRank&&animation==previous)){best=animation;bestRank=rank;}}
        if(best.empty()&&!previous.empty()&&std::find(available.begin(),available.end(),previous)!=available.end()&&aimNow(previous)){
            value.automaticAnimation=previous;if(drawable(syncBuildReferenceGuide(value)))best=previous;}
        if(best.empty()){double distance=DBL_MAX;
            for(const auto& animation:available){value.automaticAnimation=animation;if(!aimNow(animation))continue;const auto guide=syncBuildReferenceGuide(value);
                if(!guide.known){if(unavailable.empty())unavailable=guide.detail;continue;}if(!drawable(guide))continue;
                for(const auto& piece:guide.pieces){Vec3 point{0,0,guide.z};for(auto vertex:piece){point.x+=float(vertex.x/piece.size());point.y+=float(vertex.y/piece.size());}
                    if(!syncExclusiveNativeContains(guide,point))continue;const auto delta=subtract(point,value.ranges.playerOrigin);const double score=dot(delta,delta);
                    if(score<distance){distance=score;best=animation;}}}}
        previous=best;value.automaticAnimation=best;
        if(best.empty())value.automaticDetail=unavailable.empty()?"Automatic: no unique area for current aim, foot height and player-hitbox clearance":unavailable;
    }
};
struct SyncGuideFeedback {
    bool selectedOnlyObserved=false;
    SyncSectorTone tone=SyncSectorTone::Waiting;
    std::vector<std::string> otherGeometry;
    std::string detail;
};
static SyncGuideFeedback syncGuideFeedback(const SyncTargetFrame& value,const SyncRangeVolume& volume,const std::string& selected) {
    SyncGuideFeedback result;
    if(value.retainedTarget){result.detail="AMBER: retained target within action radius | aim at target to confirm";return result;}
    if(const auto* aim=syncSelectedAim(value,selected);aim){
        if(!syncAimDefinitelyMatches(*aim,value.aim.quadrant)||(!aim->damageGroups.empty()&&(!value.jointFocus.known||!syncFocusMatches(*aim,value.jointFocus)))){
            result.detail="AMBER: standing reference assumes aim at the highlighted aim area | current aim not confirmed";return result;}}
    const auto native=syncNativeSelection(value);const bool nativePossible=native.known&&std::find(native.possible.begin(),native.possible.end(),selected)!=native.possible.end();
    if(value.action==1&&!syncRangeContains(volume,value.ranges.playerOrigin)){result.tone=SyncSectorTone::Reference;result.detail="Outside selected geometry";return result;}
    SyncRangeVolume actual;std::string actualName;
    if(!syncSelectedVolume(value,actual,actualName,false)||actualName!=selected){result.detail="AMBER: current native geometry unavailable";return result;}
    if(!syncRangeContains(actual,value.ranges.playerOrigin)){
        if(nativePossible){result.detail="AMBER: reference geometry differs from current native eligibility | snapshot";return result;}
        result.tone=SyncSectorTone::Rejected;
        const auto status=syncGuideStatus(actual,value.ranges.playerOrigin,value.action==1);
        result.detail=status.direction?"RED: current aim / body facing does not fit this animation | sector stays fixed":"RED: current camera / position fails native limits | sector is a reference";return result;}
    if(value.action==0){const SyncFacingRegion* chosen=nullptr;
        for(const auto& r:value.regions)if(r.name==selected){SyncRangeVolume branch;
            if(syncRangeBuild(&r,value.facing,value.ranges,false,value.incomingYaw,branch,false)&&syncRangeContains(branch,value.ranges.playerOrigin)&&
               (!chosen||(r.priorityKnown&&(!chosen->priorityKnown||r.priority>chosen->priority))))chosen=&r;}
        for(const auto& region:value.regions){SyncRangeVolume other;
        if(chosen&&!syncGkCanCompete(*chosen,region))continue;
        if(region.name!=selected&&(!syncAimRuleReady(region.aim,value)||syncRulePossible(region.aim,value))&&syncRangeBuild(&region,value.facing,value.ranges,false,value.incomingYaw,other,false)&&syncRangeContains(other,value.ranges.playerOrigin))result.otherGeometry.push_back(region.name);}}
    else {const auto guide=value.exclusiveGuide?value.exclusiveGuide:std::make_shared<const SyncExclusiveGuide>(syncBuildExclusiveGuide(value));
        for(const auto& rule:value.chainsawRules)if(rule.name!=selected&&(!syncAimRuleReady(rule.aim,value)||syncRulePossible(rule.aim,value))&&
            (!guide->known||!syncExclusiveContains(*guide,value.ranges.playerOrigin)))result.otherGeometry.push_back(rule.name);}
    if(!result.otherGeometry.empty()){result.tone=SyncSectorTone::Waiting;result.detail="AMBER: competing geometry | selected animation may still occur | also fits ";
        for(size_t i=0;i<std::min(size_t(3),result.otherGeometry.size());++i){if(i)result.detail+=" / ";result.detail+=syncZoneLabel(result.otherGeometry[i]);}return result;}
    if(!value.playerFootprint.known){result.detail="AMBER: player collider bounds unavailable";return result;}
    const auto bodyGuide=syncBuildExclusiveGuide(value,true);
    if(!bodyGuide.known||!syncExclusiveContains(bodyGuide,value.ranges.playerOrigin)){
        result.detail="AMBER: full player footprint does not fit a unique native area | boundary clearance";return result;}
    if(!value.candidatesReady||(value.action==0?value.pendingGloryKill:value.pendingChainsaw)){result.detail="AMBER: inside geometry | engine checks still pending";return result;}
    if(native.known&&!nativePossible){result.tone=SyncSectorTone::Rejected;result.detail="RED: selected is outside the current native priority / distance band";return result;}
    const auto& candidates=value.action==0?value.gloryKills:value.chainsaw;
    if(std::find(candidates.begin(),candidates.end(),selected)==candidates.end()){result.tone=SyncSectorTone::Rejected;result.detail="RED: selected GK not confirmed by engine";if(value.action==1)result.detail="RED: selected Chainsaw not confirmed by engine";return result;}
    if(value.action==1){const auto guide=value.exclusiveGuide?value.exclusiveGuide:std::make_shared<const SyncExclusiveGuide>(syncBuildExclusiveGuide(value));
        if(guide->currentPoses&&syncExclusiveContains(*guide,value.ranges.playerOrigin)){
            result.detail="AMBER: sole distance choice for current poses | activation not guaranteed";return result;}}
    if(candidates.size()!=1){result.detail="AMBER: multiple engine candidates | selected animation not unique";return result;}
    if(value.action==0&&value.regionState!="ready"){result.detail="AMBER: partial geometry | other rules unavailable";return result;}
    result.selectedOnlyObserved=true;result.tone=SyncSectorTone::Confirmed;result.detail="GREEN: footprint fits + selected is sole observed candidate | snapshot";return result;
}
static SyncSectorTone syncTargetSectorTone(const SyncTargetFrame& value,const SyncExclusiveGuide& guide,const SyncSectorMesh& mesh,const std::string& selected) {
    if(!syncExclusiveContains(guide,value.ranges.playerOrigin))return value.playerFootprint.known&&syncSectorNearBoundary(mesh,value.ranges.playerOrigin,syncFootprintRadius(value.playerFootprint))?SyncSectorTone::Waiting:SyncSectorTone::Reference;
    return syncGuideFeedback(value,guide.selected,selected).tone;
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
