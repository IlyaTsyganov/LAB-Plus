#pragma once

#include "../src/sync_target_reader.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static void requireTarget(bool pass, const char *message) {
    if (!pass) {
        fprintf(stderr, "FAIL: %s\n", message);
        exit(1);
    }
}

template <class T> static void targetPut(std::vector<unsigned char> &bytes, size_t offset, const T &value) {
    memcpy(bytes.data() + offset, &value, sizeof(value));
}

static uintptr_t targetAddress(std::vector<unsigned char> &bytes) {
    return reinterpret_cast<uintptr_t>(bytes.data());
}

struct HitTargetFixture {
    std::vector<unsigned char> actor = std::vector<unsigned char>(0x6500),
                               physics = std::vector<unsigned char>(0x250),
                               wrapper = std::vector<unsigned char>(0x58),
                               root = std::vector<unsigned char>(112),
                               child = std::vector<unsigned char>(112), leaf = std::vector<unsigned char>(64),
                               materials = std::vector<unsigned char>(176),
                               group = std::vector<unsigned char>(120),
                               targeting = std::vector<unsigned char>(208);
    EntityReference ref;

    explicit HitTargetFixture(uintptr_t base = 0x10000000, uintptr_t map = 0x20000) {
        ref = {targetAddress(actor), map, 0, 1, 1, "idAI2"};
        targetPut(actor, 0xbd0, targetAddress(targeting));
        targetPut(targeting, 0xc4, uint32_t(1));
        targetPut(actor, 0x1a28, targetAddress(wrapper));
        targetPut(actor, 0x1a38, targetAddress(physics));
        targetPut(physics, 0x70, map);
        targetPut(physics, 0x238, targetAddress(wrapper));
        targetPut(physics, 0x240, int64_t(10));
        float axis[9]{1, 0, 0, 0, 1, 0, 0, 0, 1};
        memcpy(physics.data() + 0x8c, axis, sizeof(axis));
        targetPut(physics, 0xb0, Vec3{0, 4, 0});
        float bounds[6]{-1, 3, -1, 1, 5, 1};
        memcpy(physics.data() + 0xe0, bounds, 24);
        targetPut(wrapper, 0, targetAddress(root));
        targetPut(wrapper, 8, SyncPreviewList{targetAddress(materials), 2, 2, 0});
        root[0x22] = 13;
        targetPut(root, 0x50, targetAddress(child));
        targetPut(root, 0x58, uint32_t(1));
        targetPut(child, 0x50, targetAddress(leaf));
        float scale[3]{1, 1, 1};
        memcpy(child.data() + 0x40, scale, 12);
        targetPut(leaf, 0, base + 0x2f265e8);
        leaf[0x22] = 2;
        targetPut(leaf, 0x28, 1.f);
        targetPut(leaf, 0x30, targetAddress(materials) + 88);
        targetPut(materials, 88 + 8, uint32_t(0x40080));
        targetPut(materials, 88 + 0x50, targetAddress(group));
        targetPut(group, 8, reinterpret_cast<uintptr_t>("head"));
    }
};

struct TargetCaptureFixture {
    unsigned char *image = nullptr;
    uintptr_t base = 0;
    std::vector<unsigned char> system = std::vector<unsigned char>(128),
                               map = std::vector<unsigned char>(0x61cd0),
                               game = std::vector<unsigned char>(0x136288),
                               player = std::vector<unsigned char>(0x7710),
                               view = std::vector<unsigned char>(0x178),
                               info = std::vector<unsigned char>(0x200),
                               resolved = std::vector<unsigned char>(16),
                               entries = std::vector<unsigned char>(64);
    std::array<HitTargetFixture, 2> enemies;
    LevelIdentity level;

    TargetCaptureFixture() {
        image = static_cast<unsigned char *>(
            VirtualAlloc(nullptr, kProfile11.imageSize, MEM_RESERVE, PAGE_READWRITE));
        requireTarget(image != nullptr, "reserve fixture image");
        base = reinterpret_cast<uintptr_t>(image);
        auto commit = [&](size_t at) {
            requireTarget(VirtualAlloc(image + (at & ~size_t(4095)), 4096, MEM_COMMIT, PAGE_READWRITE) !=
                              nullptr,
                          "commit fixture page");
        };
        for (size_t at :
             {size_t(0x1000), size_t(0x2000), size_t(0x3000), size_t(0x6128718),
              size_t(kProfile11.gameSystemRva), size_t(0x1927801), size_t(0x1db9d60), size_t(0x18db396)}) {
            commit(at);
        }
        const unsigned char manager[]{0x48, 0x8b, 0x0d, 0x10, 0x0f, 0x80, 0x04},
            los[]{0x0f, 0xb6, 0x81, 0xf8, 0, 0, 0, 0x83, 0xe0, 1, 0xc3};
        memcpy(image + 0x1927801, manager, sizeof(manager));
        memcpy(image + 0x1db9d60, los, sizeof(los));
        const unsigned char chainsawBypass[]{0x74, 0x52, 0x83, 0xb8, 0x9c, 0, 0, 0, 0x10, 0x74, 0x49};
        memcpy(image + 0x18db396, chainsawBypass, sizeof(chainsawBypass));
        const auto systemAddress = targetAddress(system), gameAddress = targetAddress(game);
        memcpy(image + kProfile11.gameSystemRva, &systemAddress, 8);
        memcpy(image + 0x6128718, &gameAddress, 8);
        level = {targetAddress(map), 0x20000, "test/arena"};
        targetPut(system, 0x50, level.map);
        targetPut(map, 0x1ad0, targetAddress(player));
        targetPut(player, 0, base + kProfile11.playerVtableRva);
        targetPut(map, 0x61cb0, SyncPreviewList{targetAddress(entries), 2, 2, 0});
        targetPut(game, 0x136180, SyncPreviewList{targetAddress(view), 1, 1, 0});
        targetPut(view, 0xc8, targetAddress(player));
        targetPut(view, 0x60, SyncPreviewList{targetAddress(info), 2, 2, 0});
        targetPut(view, 0x140, SyncPreviewList{targetAddress(resolved), 2, 2, 0});
        const auto getter = base + 0x2000, name = reinterpret_cast<uintptr_t>("idAI2");
        memcpy(image + 0x1010, &getter, 8);
        memcpy(image + 0x3000, &name, 8);
        const unsigned char prefix[]{0x48, 0x8d, 0x05};
        memcpy(image + 0x2000, prefix, 3);
        int32_t relative = 0x3000 - (0x2000 + 7);
        memcpy(image + 0x2003, &relative, 4);
        image[0x2007] = 0xc3;
        for (unsigned i = 0; i < 2; ++i) {
            auto &enemy = enemies[i];
            enemy.ref.map = level.map;
            targetPut(enemy.actor, 0, base + 0x1000);
            targetPut(enemy.physics, 0x70, level.map);
            targetPut(enemy.leaf, 0, base + 0x2f265e8);
            targetPut(enemy.physics, 0xb0, Vec3{0, 4 + float(i) * 4, 0});
            float bounds[6]{-1, 3 + float(i) * 4, -1, 1, 5 + float(i) * 4, 1};
            memcpy(enemy.physics.data() + 0xe0, bounds, 24);
            targetPut(resolved, i * 8, targetAddress(enemy.actor));
            info[i * 0x100 + 0xf8] = 0x41;
            targetPut(info, i * 0x100 + 0xd0, uint32_t(i + 1));
            targetPut(entries, i * 32, uint32_t(i + 1));
            targetPut(entries, i * 32 + 4, uint32_t(1));
            targetPut(entries, i * 32 + 8, targetAddress(enemy.actor));
        }
    }

    ~TargetCaptureFixture() {
        if (image) {
            VirtualFree(image, 0, MEM_RELEASE);
        }
    }
};
