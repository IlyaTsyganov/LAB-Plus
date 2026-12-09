#include "../src/volume_outline_geometry.h"
#include <cstdio>
#include <cstdlib>

#if defined(_WINDOWS_) || defined(VK_VERSION_1_0)
#error The outline geometry must not import Windows or Vulkan.
#endif

static constexpr std::array<float, 4> color{ .25f, .5f, .75f, .4f };

static void expect(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static void expectPosition(const Vertex& vertex, Vec3 position) {
    expect(vertex.position.x == position.x && vertex.position.y == position.y && vertex.position.z == position.z,
        "outline endpoints retain their expected coordinates and emission order");
}

static void expectPayload(const std::vector<Vertex>& output, size_t first = 0) {
    for (size_t i = first; i < output.size(); ++i) {
        const auto& vertex = output[i];
        expect(vertex.color[0] == .25f && vertex.color[1] == .5f && vertex.color[2] == .75f && vertex.color[3] == .4f,
            "each emitted endpoint keeps all four line color components");
        expect(vertex.texcoord[0] == -1 && vertex.texcoord[1] == -1,
            "outline vertices retain the scene model's untextured defaults");
    }
}

static void solidAndAppend() {
    Vertex preceding{};
    preceding.position = { 90, 80, 70 };
    preceding.color[0] = .125f;
    preceding.texcoord[0] = .375f;
    std::vector<Vertex> output{ preceding };
    appendVolumeOutline(output, { 1, 2, 3 }, { -4, 5, -6 }, color, false, false);
    expect(output.size() == 3, "a solid outline appends its two endpoints to the existing output");
    expectPosition(output[0], { 90, 80, 70 });
    expect(output[0].color[0] == .125f && output[0].texcoord[0] == .375f,
        "appending an outline preserves preceding vertex payloads");
    expectPosition(output[1], { 1, 2, 3 });
    expectPosition(output[2], { -4, 5, -6 });
    expectPayload(output, 1);
}

static void historicalDashes() {
    std::vector<Vertex> output;
    appendVolumeOutline(output, { 1, 2, 3 }, { 11, 22, 33 }, color, false, true);
    const Vec3 expected[]{ { 1, 2, 3 }, { 3, 6, 9 }, { 5, 10, 15 }, { 7, 14, 21 }, { 9, 18, 27 }, { 11, 22, 33 } };
    expect(output.size() == 6, "a historical outline emits three dash pairs");
    for (size_t i = 0; i < output.size(); ++i) {
        expectPosition(output[i], expected[i]);
    }
    expectPayload(output);
}

static void sharedDashesAndPrecedence() {
    std::vector<Vertex> output;
    appendVolumeOutline(output, { 0, 0, 0 }, { .15f, 0, 0 }, color, true, false);
    expect(output.size() == 2, "a short shared edge still emits one fine dash");
    expectPosition(output[0], { 0, 0, 0 });
    expectPosition(output[1], { .0825f, 0, 0 });
    expectPayload(output);

    // Both flags may be set for a historical shared-projectile volume.
    // Shared outlines keep the fine-dash policy rather than the three-dash policy.
    output.clear();
    appendVolumeOutline(output, { 0, 0, 0 }, { .6f, 0, 0 }, color, true, true);
    const Vec3 expected[]{ { 0, 0, 0 }, { .165f, 0, 0 }, { .3f, 0, 0 }, { .465f, 0, 0 } };
    expect(output.size() == 4, "shared outlines take priority over historical dashes");
    for (size_t i = 0; i < output.size(); ++i) {
        expectPosition(output[i], expected[i]);
    }
    expectPayload(output);

    output.clear();
    appendVolumeOutline(output, { 0, 0, 0 }, { 48, 0, 0 }, color, true, false);
    expect(output.size() == 96, "a long shared outline caps subdivision at 48 dash pairs");
    expectPosition(output[0], { 0, 0, 0 });
    expectPosition(output[1], { .55f, 0, 0 });
    expectPosition(output[94], { 47, 0, 0 });
    expectPosition(output[95], { 47.55f, 0, 0 });
    expectPayload(output);
}

static void zeroLength() {
    struct Mode {
        bool shared;
        bool dashed;
        size_t expected;
    };
    for (const auto& mode : { Mode{ false, false, 2 }, { false, true, 6 }, { true, false, 2 }, { true, true, 2 } }) {
        std::vector<Vertex> output;
        appendVolumeOutline(output, { 2, -3, 4 }, { 2, -3, 4 }, color, mode.shared, mode.dashed);
        expect(output.size() == mode.expected, "zero-length outlines retain their mode's original dash count");
        for (const auto& vertex : output) {
            expectPosition(vertex, { 2, -3, 4 });
        }
        expectPayload(output);
    }
}

int main() {
    solidAndAppend();
    historicalDashes();
    sharedDashesAndPrecedence();
    zeroLength();
    std::puts("PASS: standalone volume outlines: solid/historical/shared endpoints, precedence, bounded subdivision, zero length and vertex payloads.");
}
