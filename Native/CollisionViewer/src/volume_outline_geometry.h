#pragma once

#include "scene_model.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

static void appendVolumeOutline(std::vector<Vertex>& output, Vec3 a, Vec3 b,
    const std::array<float, 4>& lineColor, bool sharedOutline, bool dashed) {
    auto append = [&](Vec3 position) {
        Vertex vertex{};
        vertex.position = position;
        std::memcpy(vertex.color, lineColor.data(), 16);
        output.push_back(vertex);
    };
    if (sharedOutline || dashed) {
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float dz = b.z - a.z;
        auto point = [&](float t) {
            return Vec3{ a.x + dx * t, a.y + dy * t, a.z + dz * t };
        };
        if (sharedOutline) {
            const float length = sqrtf(dx * dx + dy * dy + dz * dz);
            const auto count = static_cast<unsigned>(std::clamp(std::ceil(length / .3f), 1.f, 48.f));
            for (unsigned segment = 0; segment < count; ++segment) {
                append(point(float(segment) / count));
                append(point((float(segment) + .55f) / count));
            }
        } else {
            for (unsigned segment = 0; segment < 3; ++segment) {
                append(point(float(segment) * .4f));
                append(point(float(segment) * .4f + .2f));
            }
        }
    } else {
        append(a);
        append(b);
    }
}
