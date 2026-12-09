#pragma once

#include "scene_model.h"

// Keep the existing component expressions and operation order. Callers share
// these value operations without importing a motion reader or renderer.
static Vec3 subtract(Vec3 a, Vec3 b) {
    return { a.x - b.x, a.y - b.y, a.z - b.z };
}

static Vec3 cross(Vec3 a, Vec3 b) {
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

static float dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static Vec3 motionAdd(Vec3 a, Vec3 b) {
    return { a.x + b.x, a.y + b.y, a.z + b.z };
}

static Vec3 motionScale(Vec3 a, float s) {
    return { a.x * s, a.y * s, a.z * s };
}
