#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <vector>

namespace labplus {

struct SpatialNode {
    float bounds[6]{};
    uint32_t begin{}, count{}, left = ~0u, right = ~0u;
};

// An owned snapshot: order maps each leaf's range back to the input bounds.
struct SpatialIndex {
    std::vector<SpatialNode> nodes;
    std::vector<uint32_t> order;
};

namespace spatial_detail {

template<class BoundsAt>
uint32_t buildNode(SpatialIndex& index, const BoundsAt& boundsAt, uint32_t begin, uint32_t end) {
    SpatialNode node{};
    node.begin = begin;
    node.count = end - begin;
    for (int axis = 0; axis < 3; ++axis) {
        node.bounds[axis] = std::numeric_limits<float>::max();
        node.bounds[axis + 3] = -std::numeric_limits<float>::max();
    }
    for (uint32_t i = begin; i < end; ++i) {
        const float* bounds = boundsAt(index.order[i]);
        for (int axis = 0; axis < 3; ++axis) {
            node.bounds[axis] = std::min(node.bounds[axis], bounds[axis]);
            node.bounds[axis + 3] = std::max(node.bounds[axis + 3], bounds[axis + 3]);
        }
    }

    uint32_t position = static_cast<uint32_t>(index.nodes.size());
    index.nodes.push_back(node);
    constexpr uint32_t leafCapacity = 12;
    if (node.count > leafCapacity) {
        int axis = 0;
        for (int candidate = 1; candidate < 3; ++candidate)
            if (node.bounds[candidate + 3] - node.bounds[candidate] > node.bounds[axis + 3] - node.bounds[axis])
                axis = candidate;
        uint32_t middle = begin + node.count / 2;
        std::nth_element(index.order.begin() + begin, index.order.begin() + middle, index.order.begin() + end,
            [axis, &boundsAt](uint32_t a, uint32_t b) {
                const float* x = boundsAt(a);
                const float* y = boundsAt(b);
                return x[axis] + x[axis + 3] < y[axis] + y[axis + 3];
            });
        uint32_t left = buildNode(index, boundsAt, begin, middle);
        uint32_t right = buildNode(index, boundsAt, middle, end);
        index.nodes[position].left = left;
        index.nodes[position].right = right;
    }
    return position;
}

} // namespace spatial_detail

// boundsAt reads six floats (minimum xyz, maximum xyz) for an input index.
// It is used only while building; the result retains no reference to the input.
template<class BoundsAt>
SpatialIndex buildSpatialIndex(uint32_t count, const BoundsAt& boundsAt) {
    SpatialIndex index;
    index.order.resize(count);
    std::iota(index.order.begin(), index.order.end(), 0u);
    if (count != 0) {
        index.nodes.reserve(count / 4);
        spatial_detail::buildNode(index, boundsAt, 0, count);
    }
    return index;
}

} // namespace labplus
