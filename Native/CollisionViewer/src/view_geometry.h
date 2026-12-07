#pragma once

#include "camera_model.h"
#include "scene_model.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

// The filter borrows its camera for the duration of a geometry operation.
struct ViewFilter {
    float planes[5][4]; const GameCamera& camera;
    explicit ViewFilter(const GameCamera& view):camera(view) {
        for(int plane=0;plane<5;++plane) for(int k=0;k<4;++k)
            planes[plane][k]=view.matrix[12+k]+(plane==4?0.0f:((plane&1)?-1.0f:1.0f)*view.matrix[(plane/2)*4+k]);
    }
    float distanceSquared(const float* bounds) const {
        float result=0;
        for(int axis=0;axis<3;++axis) { float d=std::max(bounds[axis]-camera.position[axis],std::max(0.0f,camera.position[axis]-bounds[axis+3])); result+=d*d; }
        return result;
    }
    float screenDistanceSquared(const float* bounds) const {
        float minimumX=FLT_MAX,minimumY=FLT_MAX,maximumX=-FLT_MAX,maximumY=-FLT_MAX;
        for(uint32_t corner=0;corner<8;++corner) {
            float point[4]{};
            for(int axis=0;axis<3;++axis) point[axis]=(corner&(1u<<axis))?bounds[axis+3]:bounds[axis];
            point[3]=1.0f;
            float x=0,y=0,w=0;
            for(int axis=0;axis<4;++axis) {
                x+=camera.matrix[axis]*point[axis];
                y+=camera.matrix[4+axis]*point[axis];
                w+=camera.matrix[12+axis]*point[axis];
            }
            // A bounds box crossing the camera plane can cover the center, so
            // conservatively give it center priority.
            if(w<=.001f) return 0.0f;
            float screenX=x/w,screenY=-y/w;
            if(!std::isfinite(screenX)||!std::isfinite(screenY)) return 0.0f;
            minimumX=std::min(minimumX,screenX); maximumX=std::max(maximumX,screenX);
            minimumY=std::min(minimumY,screenY); maximumY=std::max(maximumY,screenY);
        }
        float dx=minimumX>0?minimumX:(maximumX<0?-maximumX:0.0f);
        float dy=minimumY>0?minimumY:(maximumY<0?-maximumY:0.0f);
        return dx*dx+dy*dy;
    }
    bool inView(const float* bounds) const {
        for(const auto& p:planes) {
            float maximum=p[3];
            for(int axis=0;axis<3;++axis) maximum+=p[axis]*(p[axis]>=0?bounds[axis+3]:bounds[axis]);
            if(maximum<0) return false;
        }
        return true;
    }
};

// Candidates borrow meshes from the scene snapshot retained by their caller.
struct Candidate { const Mesh* mesh; float distance; float screenDistance=0; };
static uint32_t candidatePriority(uint32_t kind) { return kind==1?0u:(kind==0?1u:2u); }
static void sortVisibleCandidates(std::vector<Candidate>& visible) {
    std::sort(visible.begin(),visible.end(),[](const Candidate& a,const Candidate& b) {
        uint32_t priorityA=candidatePriority(a.mesh->kind),priorityB=candidatePriority(b.mesh->kind);
        if(priorityA!=priorityB) return priorityA<priorityB;
        if(a.screenDistance!=b.screenDistance) return a.screenDistance<b.screenDistance;
        if(a.distance!=b.distance) return a.distance<b.distance;
        return std::less<const Mesh*>{}(a.mesh,b.mesh);
    });
}
