#include "../src/sync_target_reader.h"
#include "sync_target_capture_fixture.h"
#include <unordered_map>

#if defined(VK_VERSION_1_0)
#error The target reader must compile without the Vulkan composition point.
#endif

static_assert(sizeof(SyncPreviewList) == 24);

static void settingsBorrowing() {
    std::atomic<int> action{ 0 };
    auto selections = std::make_shared<const std::array<std::string, 2>>(
        std::array<std::string, 2>{ "kill_front", "cut_back" });
    SyncTargetReader reader(action, selections, 0);
    const auto first = reader.capture(WallMemory{}, 0, GameProfile{}, {}, GameCamera{});
    requireTarget(first.phase == "unsupported" && first.action == 0 && first.selectedAnimation == "kill_front",
        "unsupported capture keeps the requested action without accessing an unknown layout");
    const auto previous = selections;
    std::atomic_store(&selections, std::make_shared<const std::array<std::string, 2>>(
        std::array<std::string, 2>{ "kill_back", "cut_front" }));
    action.store(1);
    const auto second = reader.capture(WallMemory{}, 0, GameProfile{}, {}, GameCamera{});
    requireTarget(second.phase == "unsupported" && second.action == 1 && second.selectedAnimation == "cut_front" &&
        first.selectedAnimation == "kill_front" && (*previous)[1] == "cut_back",
        "a reader borrows the live settings slots while captured values and prior immutable pairs remain owned");
}

static void boundedListsAndWeaponSchema() {
    const WallMemory memory;
    SyncPreviewList source{ 0x1234, 2, 4, 9 }, observed;
    requireTarget(syncPreviewList(memory, reinterpret_cast<uintptr_t>(&source), 2, observed) &&
        observed.data == source.data && observed.flags == source.flags,
        "a bounded list keeps its sampled fields without treating flags as a new layout");
    source.count = 3;
    requireTarget(!syncPreviewList(memory, reinterpret_cast<uintptr_t>(&source), 2, observed),
        "list counts above the feature's limit are rejected");
    source.count = -1;
    requireTarget(!syncPreviewList(memory, reinterpret_cast<uintptr_t>(&source), 2, observed),
        "negative list counts are rejected");
    source = { 0, 1, 1, 0 };
    requireTarget(!syncPreviewList(memory, reinterpret_cast<uintptr_t>(&source), 2, observed),
        "a nonempty list requires its data pointer");
    source = { 0, 0, 0, 0 };
    requireTarget(syncPreviewList(memory, reinterpret_cast<uintptr_t>(&source), 2, observed),
        "an empty observed list remains valid");

    std::unordered_map<std::string, GraphType> schemas;
    const GraphType missing;
    GraphLookup lookup = [&](const std::string& name) -> const GraphType& {
        auto found = schemas.find(name);
        return found == schemas.end() ? missing : found->second;
    };
    schemas["weapon_child"] = { 256, "idWeapon", {}, true };
    schemas["idWeapon"] = { 128, "", {}, true };
    requireTarget(comboChainWeaponClass("weapon_child", lookup),
        "the shared metadata guard accepts a complete bounded weapon ancestry");
    schemas["idWeapon"].size = 512;
    requireTarget(!comboChainWeaponClass("weapon_child", lookup),
        "a parent larger than its child is not accepted as a weapon layout");
    schemas["idWeapon"].size = 128;
    schemas["weapon_child"].complete = false;
    requireTarget(!comboChainWeaponClass("weapon_child", lookup),
        "incomplete reflection cannot satisfy a weapon-class guard");
    schemas["weapon_child"] = { 256, "cycle", {}, true };
    schemas["cycle"] = { 256, "weapon_child", {}, true };
    requireTarget(!comboChainWeaponClass("weapon_child", lookup) && !comboChainWeaponClass("unknown", lookup),
        "reflection cycles and unavailable classes remain unsupported");
}

static void captureIdentity() {
    std::atomic<int> action{ 0 };
    auto selections = std::make_shared<const std::array<std::string, 2>>();
    SyncTargetReader reader(action, selections, 0);
    TargetCaptureFixture scene;
    GameCamera camera{};
    camera.matrix[0] = camera.matrix[6] = camera.matrix[13] = 1;
    const WallMemory memory;
    auto capture = [&] {
        return reader.capture(memory, scene.base, kProfile11, scene.level, camera, 50);
    };
    const auto first = capture();
    requireTarget(first.phase == "ready" && first.entity.address == targetAddress(scene.enemies[0].actor) &&
        first.distance == 3 && first.spheres.size() == 1,
        "the standalone reader samples the nearest living hit-sphere target");
    targetPut(scene.enemies[0].targeting, 0xc4, uint32_t(2));
    requireTarget(!capture().entity, "a friendly foreground actor still blocks selecting an enemy through it");
    targetPut(scene.enemies[0].targeting, 0xc4, uint32_t(1));
    scene.enemies[0].actor[0x6488] = 1;
    requireTarget(capture().entity.address == targetAddress(scene.enemies[1].actor),
        "the cached nearest actor does not survive a current dead observation");
    scene.enemies[0].actor[0x6488] = 0;
    targetPut(scene.entries, 4, uint32_t(2));
    const auto reused = capture();
    requireTarget(reused.entity.generation == 2 && !enemyTelemetryIdentity(memory, scene.base, kProfile11, first.entity),
        "slot generation reuse invalidates the old reference and publishes the new generation");
    scene.enemies[1].actor[0x6488] = 1;
    targetPut(scene.info, 0xd0, uint32_t(99));
    requireTarget(!capture().entity, "a mismatching current owner token cannot reuse a cached target");
    targetPut(scene.info, 0xd0, uint32_t(1));
    const auto signature = scene.image[0x1927801];
    scene.image[0x1927801] ^= 1;
    requireTarget(capture().phase == "unsupported", "an unexpected instruction signature keeps capture unavailable");
    scene.image[0x1927801] = signature;
    reader.clearRetainedTarget();
    requireTarget(capture().entity.generation == 2 && first.entity.generation == 1 && first.spheres[0].center.y == 4,
        "clearing retained state permits a fresh capture without mutating an already returned frame");
}

int main() {
    settingsBorrowing();
    boundedListsAndWeaponSchema();
    captureIdentity();
    std::puts("PASS: standalone SyncTargetReader: borrowed settings, unsupported guards, bounded lists, weapon ancestry, target ordering and identity reuse.");
}
