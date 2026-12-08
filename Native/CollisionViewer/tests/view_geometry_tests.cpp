#include "../src/volume_inspector.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <limits>

static void expect(bool valid, const char* message) {
    if (!valid) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static GameCamera forwardCamera() {
    GameCamera camera{};
    camera.matrix[0] = camera.matrix[5] = camera.matrix[10] = camera.matrix[14] = 1;
    return camera;
}

static void visibility() {
    auto camera = forwardCamera();
    const ViewFilter filter(camera);
    const float visible[]{ -.5f, -.5f, 2, .5f, .5f, 3 };
    const float outside[]{ 4, -.5f, 2, 5, .5f, 3 };
    const float behind[]{ -.5f, -.5f, -3, .5f, .5f, -2 };
    const float crossingEdge[]{ 2, -.25f, 2, 4, .25f, 3 };
    expect(filter.inView(visible), "bounds inside the camera frustum are visible");
    expect(!filter.inView(outside) && !filter.inView(behind), "side and rear bounds are rejected");
    expect(filter.inView(crossingEdge), "bounds crossing a side plane remain visible");

    const float offset[]{ 2, -2, 3, 4, 2, 5 };
    expect(filter.distanceSquared(offset) == 13, "range uses the nearest point on bounds rather than their center");
    camera.position[0] = 2.5f;
    camera.position[2] = 4;
    expect(filter.distanceSquared(offset) == 0, "a camera inside bounds has zero distance");

    camera = forwardCamera();
    expect(filter.screenDistanceSquared(visible) == 0, "bounds covering the screen center have center priority");
    const float offCenter[]{ 1, -.5f, 2, 2, .5f, 3 };
    expect(std::fabs(filter.screenDistanceSquared(offCenter) - 1.f / 9.f) < 1e-6f,
        "screen distance uses the projected bounds nearest the center");
    const float crossingCamera[]{ 1, 1, -1, 2, 2, 1 };
    expect(filter.screenDistanceSquared(crossingCamera) == 0, "bounds crossing the camera plane retain conservative center priority");
    camera.matrix[0] = std::numeric_limits<float>::infinity();
    expect(filter.screenDistanceSquared(visible) == 0, "nonfinite screen projection retains conservative priority");
}

static void ordering() {
    std::array<Mesh, 7> meshes{};
    meshes[0].kind = 2;
    meshes[1].kind = 0;
    for (size_t i = 2; i < 6; ++i) meshes[i].kind = 1;
    meshes[6].kind = 3;
    std::vector<Candidate> candidates{
        { &meshes[6], 0, 0 }, { &meshes[0], 0, 0 }, { &meshes[1], 0, 0 },
        { &meshes[2], 8, 0 }, { &meshes[3], 1, .25f },
        { &meshes[5], 2, 0 }, { &meshes[4], 2, 0 }
    };
    sortVisibleCandidates(candidates);
    const size_t expected[]{ 4, 5, 2, 3, 1, 0, 6 };
    for (size_t i = 0; i < candidates.size(); ++i)
        expect(candidates[i].mesh == &meshes[expected[i]],
            "candidate order preserves category, screen center, range and pointer tie-break priority");
}

static Mesh triangleAt(const std::shared_ptr<const Geometry>& geometry, float distance, uintptr_t entity) {
    Mesh mesh{};
    mesh.geometry = geometry;
    mesh.entity.address = entity;
    mesh.matrix[11] = distance;
    const float bounds[]{ -1, -1, distance, 1, 1, distance };
    std::copy(std::begin(bounds), std::end(bounds), mesh.bounds);
    return mesh;
}

static void picking() {
    auto camera = forwardCamera();
    auto geometry = std::make_shared<Geometry>();
    geometry->triangles = { { -1, -1, 0 }, { 1, -1, 0 }, { 0, 1, 0 } };
    auto nearMesh = triangleAt(geometry, 4, 1);
    auto farMesh = triangleAt(geometry, 8, 2);
    std::vector<Candidate> candidates{ { &farMesh, 0, 0 }, { &nearMesh, 0, 0 } };
    auto hit = pickInspectorVolume(camera, candidates, 20);
    expect(hit.mesh == &nearMesh && hit.distance == 4, "nearest exact surface wins regardless of candidate order");
    expect(!pickInspectorVolume(camera, candidates, 3).mesh, "surfaces outside the requested range are rejected");
    expect(!pickInspectorVolume(camera, candidates, 4).mesh, "selection stays strictly inside the range limit");

    for (auto state : {EntityStatus::Disabled, EntityStatus::Removed, EntityStatus::Unavailable}) {
        nearMesh.volumeState = state;
        expect(pickInspectorVolume(camera, candidates, 20).mesh == &farMesh,
            "disabled/history surfaces cannot hide an active volume when disabled volumes is off");
        expect(pickInspectorVolume(camera, candidates, 20, true).mesh == &nearMesh,
            "explicit inactive inspection can select visible retained geometry");
    }
    nearMesh.volumeState = EntityStatus::Enabled;
    nearMesh.historical = true;
    expect(pickInspectorVolume(camera, candidates, 20).mesh == &farMesh, "retained geometry is not a live crosshair target");
    nearMesh.historical = false;

    camera.position[0] = camera.position[1] = .9f;
    expect(!pickInspectorVolume(camera, candidates, 20).mesh, "a bounds hit without a triangle hit does not select empty space");
    camera = forwardCamera();
    camera.matrix[14] = -1;
    expect(!pickInspectorVolume(camera, candidates, 20).mesh, "surfaces behind the viewing ray are rejected");
    camera.position[2] = 6;
    hit = pickInspectorVolume(camera, candidates, 20);
    expect(hit.mesh == &nearMesh && hit.distance == 2, "the reverse ray selects the back face from inside a volume");

    camera = forwardCamera();
    nearMesh.entity = {};
    expect(pickInspectorVolume(camera, candidates, 20).mesh == &farMesh, "anonymous world geometry cannot hide a selectable entity");
    farMesh.geometry.reset();
    expect(!pickInspectorVolume(camera, candidates, 20).mesh, "missing geometry is unavailable to picking");
    farMesh.geometry = geometry;
    camera.matrix[0] = camera.matrix[5] = 0;
    Vec3 origin{}, direction{};
    expect(!inspectorRay(camera, origin, direction) && !pickInspectorVolume(camera, candidates, 20).mesh,
        "a degenerate camera does not produce a picking ray");
}

int main() {
    visibility();
    ordering();
    picking();
    std::puts("PASS: standalone view geometry and volume picking: frustum, bounds range, screen priority, candidate order, nearest double-sided surface and entity filtering.");
}
