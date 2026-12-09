#include "../src/scene_model.h"
#include "../src/spatial_index.h"
#include <array>
#include <cstdio>
#include <cstdlib>

using Bounds = std::array<float, 6>;
using labplus::SpatialIndex;

static void expect(bool valid, const char* message) {
    if (!valid) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static SpatialIndex build(const std::vector<Bounds>& bounds) {
    return labplus::buildSpatialIndex(static_cast<uint32_t>(bounds.size()),
        [&bounds](uint32_t item) { return bounds[item].data(); });
}

static void verifyTree(const SpatialIndex& index, const std::vector<Bounds>& bounds) {
    expect(index.order.size() == bounds.size(), "order covers every input item");
    if (bounds.empty()) { expect(index.nodes.empty(), "empty input has no root"); return; }
    expect(!index.nodes.empty(), "nonempty input has a root");
    std::vector<unsigned> seen(bounds.size());
    std::vector<bool> visited(index.nodes.size());
    auto visit = [&](auto&& self, uint32_t position)->void {
        expect(position < index.nodes.size() && !visited[position], "each node is reachable exactly once");
        visited[position] = true;
        const auto& node = index.nodes[position];
        expect(node.count != 0 && node.begin + node.count <= index.order.size(), "node range stays within order");
        Bounds expected{ std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
            -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max() };
        for (uint32_t item = node.begin; item < node.begin + node.count; ++item) {
            expect(index.order[item] < bounds.size(), "order refers to an input item");
            const auto& box = bounds[index.order[item]];
            for (int axis = 0; axis < 3; ++axis) {
                expected[axis] = std::min(expected[axis], box[axis]);
                expected[axis + 3] = std::max(expected[axis + 3], box[axis + 3]);
            }
        }
        for (int coordinate = 0; coordinate < 6; ++coordinate)
            expect(node.bounds[coordinate] == expected[coordinate], "node bounds equal the union of their input ranges");
        if (node.left == ~0u) {
            expect(node.right == ~0u && node.count <= 12, "leaf capacity and child sentinels are preserved");
            for (uint32_t item = node.begin; item < node.begin + node.count; ++item) ++seen[index.order[item]];
            return;
        }
        expect(node.count > 12 && node.left < index.nodes.size() && node.right < index.nodes.size(), "only oversized nodes split");
        const auto& left = index.nodes[node.left];
        const auto& right = index.nodes[node.right];
        expect(left.begin == node.begin && left.count == node.count / 2 &&
            right.begin == left.begin + left.count && right.count == node.count - left.count,
            "children partition the complete parent range at its midpoint");
        self(self, node.left); self(self, node.right);
    };
    expect(index.nodes[0].begin == 0 && index.nodes[0].count == bounds.size(), "root covers the complete input");
    visit(visit, 0);
    expect(std::all_of(seen.begin(), seen.end(), [](unsigned count) { return count == 1; }), "leaves cover each input exactly once");
    expect(std::all_of(visited.begin(), visited.end(), [](bool value) { return value; }), "the result contains no unreachable nodes");
}

static void verifyRootPartition(const SpatialIndex& index, const std::vector<Bounds>& bounds, int axis) {
    const auto& root = index.nodes[0];
    const auto& left = index.nodes[root.left];
    const auto& right = index.nodes[root.right];
    float greatestLeft = -std::numeric_limits<float>::max();
    float smallestRight = std::numeric_limits<float>::max();
    for (uint32_t item = left.begin; item < left.begin + left.count; ++item) {
        const auto& box = bounds[index.order[item]];
        greatestLeft = std::max(greatestLeft, box[axis] + box[axis + 3]);
    }
    for (uint32_t item = right.begin; item < right.begin + right.count; ++item) {
        const auto& box = bounds[index.order[item]];
        smallestRight = std::min(smallestRight, box[axis] + box[axis + 3]);
    }
    expect(greatestLeft <= smallestRight, "root partitions by centers on the selected axis");
}

int main() {
    bool readEmpty = false;
    auto empty = labplus::buildSpatialIndex(0, [&readEmpty](uint32_t)->const float* { readEmpty = true; return nullptr; });
    verifyTree(empty, {});
    expect(!readEmpty, "empty input never reads bounds");

    std::vector<Bounds> single{ Bounds{ -5, -2, 1, 3, 8, 10 } };
    auto first = build(single); verifyTree(first, single);
    single[0] = {};
    expect(first.nodes[0].bounds[0] == -5 && first.nodes[0].bounds[5] == 10, "result owns its bounds after the input changes");

    for (uint32_t count : { 12u, 13u, 25u, 127u }) {
        std::vector<Bounds> boxes;
        for (uint32_t i = 0; i < count; ++i) {
            float x = float(count - i), y = float((i * 17) % 31), z = float(i) * 100;
            boxes.push_back({ x, y, z, x + 1, y + 2, z + 3 });
        }
        auto original = boxes;
        auto index = build(boxes); verifyTree(index, boxes);
        expect(boxes == original, "building does not reorder or mutate input bounds");
        if (count == 12) expect(index.nodes.size() == 1, "twelve items remain one leaf");
        else verifyRootPartition(index, boxes, 2);
        if (count == 13) expect(index.nodes.size() == 3, "thirteen items split into two leaves");
    }

    std::vector<Bounds> tied;
    for (uint32_t i = 0; i < 13; ++i) {
        float x = float(i), y = float(12 - i);
        tied.push_back({ x, y, 0, x + 1, y + 1, 1 });
    }
    auto tieIndex = build(tied); verifyTree(tieIndex, tied); verifyRootPartition(tieIndex, tied, 0);
    std::vector<Bounds> tallest;
    for (uint32_t i = 0; i < 13; ++i) {
        float x = float(12 - i), y = float(i) * 100, z = float((i * 5) % 7);
        tallest.push_back({ x, y, z, x + 1, y + 1, z + 1 });
    }
    auto verticalIndex = build(tallest); verifyTree(verticalIndex, tallest); verifyRootPartition(verticalIndex, tallest, 1);
    std::vector<Bounds> coincident(49, Bounds{ 2, 2, 2, 2, 2, 2 });
    auto degenerate = build(coincident); verifyTree(degenerate, coincident);
    expect(first.nodes[0].bounds[0] == -5, "subsequent builds do not change another index");
    std::puts("PASS: standalone spatial index: empty input, owned bounds, leaf thresholds, longest-axis and tie splits, exact tree coverage and degenerate bounds.");
}
