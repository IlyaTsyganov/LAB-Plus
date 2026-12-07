#include "../src/volume_history.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

static void expect(bool valid, const char* message) {
    if (!valid) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

static Mesh volume(uintptr_t map, uint32_t generation = 1, uint32_t kind = 2) {
    Mesh mesh{};
    mesh.kind = kind;
    mesh.entity = { 0x10000, map, 0x20000, 7, generation, "idTrigger_Test" };
    mesh.geometry = std::make_shared<Geometry>();
    return mesh;
}

static void transitions() {
    constexpr uint64_t now = (uint64_t{ 1 } << 40) + 1000;
    auto mesh = volume(42);
    VolumeHistory history;
    std::vector<Mesh> output;
    history.begin(42);
    history.sample(mesh, EntityStatus::Enabled, now);
    history.collect(output, true, false, false, now);
    expect(output.size() == 1 && output[0].geometryAt == now && !output[0].historical && output[0].changedAt == 0,
        "initial discovery keeps the current geometry and does not invent an activation event");
    expect(history.knownWall(mesh.entity) && !history.knownShotWall(mesh.entity), "identified wall categories remain distinct");

    output.clear();
    history.begin(42);
    history.sample(mesh, EntityStatus::Disabled, now + 100);
    history.collect(output, true, false, false, now + 100);
    expect(output.empty(), "disabled volumes obey the visibility policy");
    history.collect(output, true, true, false, now + 100);
    expect(output.size() == 1 && output[0].volumeState == EntityStatus::Disabled && !output[0].historical && output[0].changedAt == now + 100,
        "a disabled current sample keeps validated geometry and records the transition time");

    output.clear();
    history.begin(42);
    auto relocated = mesh.entity;
    relocated.slot = 0x30000;
    history.present(relocated);
    history.collect(output, true, true, true, now + 150);
    expect(output.size() == 1 && output[0].volumeState == EntityStatus::Disabled && !output[0].historical &&
        output[0].entity.slot == relocated.slot,
        "a present entity keeps its sampled state and geometry when its map-table slot moves");
    output.clear();
    history.missing(relocated, EntityStatus::Unavailable, now + 200);
    history.collect(output, true, true, true, now + 200);
    expect(output.size() == 1 && output[0].volumeState == EntityStatus::Unavailable && output[0].historical &&
        output[0].geometryAt == now + 100 && output[0].entity.slot == relocated.slot,
        "an unavailable entity retains its last geometry and updated slot without becoming disabled or removed");

    output.clear();
    history.begin(42);
    mesh.entity.slot = relocated.slot;
    history.sample(mesh, EntityStatus::Enabled, now + 300);
    history.collect(output, true, false, false, now + 300);
    expect(output.size() == 1 && output[0].volumeState == EntityStatus::Enabled && !output[0].historical &&
        output[0].geometryAt == now + 300 && output[0].changedAt == now + 300,
        "a recovered current sample replaces historical geometry and records reactivation");

    output.clear();
    history.begin(42);
    history.collect(output, true, true, true, now + 400);
    expect(output.size() == 1 && output[0].volumeState == EntityStatus::Removed && output[0].historical,
        "absence from a complete scan marks the retained volume removed");
}

static void generationsAndLifetime() {
    VolumeHistory history;
    auto old = volume(42);
    auto current = volume(42, 2);
    std::weak_ptr<const Geometry> oldGeometry = old.geometry;
    std::weak_ptr<const Geometry> currentGeometry = current.geometry;
    history.begin(42);
    history.sample(old, EntityStatus::Enabled, 1000);
    old.geometry.reset();
    history.begin(42);
    history.sample(current, EntityStatus::Enabled, 1100);
    current.geometry.reset();
    std::vector<Mesh> output;
    history.collect(output, true, true, true, 1100);
    auto generation = [&](uint32_t wanted) {
        return std::find_if(output.begin(), output.end(), [wanted](const Mesh& mesh) { return mesh.entity.generation == wanted; });
    };
    expect(output.size() == 2 && generation(1) != output.end() && generation(1)->volumeState == EntityStatus::Removed &&
        generation(2) != output.end() && generation(2)->volumeState == EntityStatus::Enabled,
        "a reused address preserves the removed generation separately from the new live entity");

    output.clear();
    history.collect(output, true, true, true, 1100 + VolumeHistory::retentionMs);
    expect(output.size() == 2 && !oldGeometry.expired(), "a removed snapshot remains available at the retention boundary");
    output.clear();
    history.collect(output, true, true, true, 1101 + VolumeHistory::retentionMs);
    expect(output.size() == 1 && output[0].entity.generation == 2 && oldGeometry.expired() && !currentGeometry.expired(),
        "expiry releases old geometry without removing the current generation");

    output.clear();
    history.begin(84);
    history.collect(output, true, true, true, 20000);
    expect(output.empty() && currentGeometry.expired(), "a map change clears retained geometry and ownership");

    auto shot = volume(84, 1, 3);
    std::weak_ptr<const Geometry> shotGeometry = shot.geometry;
    history.sample(shot, EntityStatus::Enabled, 21000);
    expect(history.knownWall(shot.entity) && history.knownShotWall(shot.entity), "shot walls preserve their identified category");
    shot.geometry.reset();
    history.clear();
    expect(shotGeometry.expired(), "explicit reset releases geometry without waiting for another scan");
}

static void triggerVisibility() {
    VolumeHistory history;
    auto trigger = volume(42, 1, 0);
    history.begin(42);
    history.sample(trigger, EntityStatus::Enabled, 1000);
    std::vector<Mesh> output;
    history.collect(output, false, true, true, 1000);
    expect(output.empty(), "trigger filtering does not depend on history visibility");
    history.collect(output, true, false, false, 1000);
    expect(output.size() == 1, "enabled triggers remain available when explicitly requested");
}

int main() {
    transitions();
    generationsAndLifetime();
    triggerVisibility();
    std::puts("PASS: standalone volume history: discovery, state changes, unavailable geometry, generation reuse, retention boundary, map reset and geometry release.");
}
