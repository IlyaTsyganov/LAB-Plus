#pragma once

#include <windows.h>
#include <vulkan/vulkan.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>

namespace statePreview {
constexpr uint32_t width = 384, height = 216;
using Pixels = std::array<uint32_t, width * height>;

inline bool supported(VkFormat format) {
    return format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB ||
        format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_R8G8B8A8_SRGB ||
        format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || format == VK_FORMAT_A2R10G10B10_UNORM_PACK32;
}

inline bool thumbnail(const unsigned char* pixels, VkFormat format, uint32_t w, uint32_t h, Pixels& result) {
    if (!pixels || !w || !h || w > 8192 || h > 8192 || !supported(format)) return false;
    const bool ten = format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || format == VK_FORMAT_A2R10G10B10_UNORM_PACK32;
    const bool redFirst = format == VK_FORMAT_R8G8B8A8_SRGB || format == VK_FORMAT_R8G8B8A8_UNORM ||
        format == VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    const auto columns = (std::min)(width, height * w / h);
    const auto rows = (std::min)(height, width * h / w);
    if (!columns || !rows) return false;
    result.fill(0xff000000);
    for (unsigned y = 0; y < rows; ++y) {
        const auto row = (y + (height - rows) / 2) * width + (width - columns) / 2;
        const auto source = (2 * y + 1) * h / (2 * rows) * w;
        for (unsigned x = 0; x < columns; ++x) {
            uint32_t pixel = 0;
            std::memcpy(&pixel, pixels + 4 * (source + (2 * x + 1) * w / (2 * columns)), 4);
            unsigned low = (pixel >> (ten ? 2 : 0)) & 255;
            unsigned green = (pixel >> (ten ? 12 : 8)) & 255;
            unsigned high = (pixel >> (ten ? 22 : 16)) & 255;
            if (redFirst) std::swap(low, high);
            result[row + x] = 0xff000000u | (high << 16) | (green << 8) | low;
        }
    }
    return true;
}

// The companion reads only pixels, health and slot metadata. Gameplay state stays private.
// Even sequence numbers publish a complete revision of the process-local gallery.
struct GallerySlot {
    uint64_t revision;
    uint32_t ready;
    float health;
    Pixels pixels;
};
struct Gallery {
    volatile LONG sequence;
    uint32_t magic;
    uint64_t session;
    GallerySlot slots[10];
};
static_assert(sizeof(GallerySlot) == 16 + width * height * 4);
static_assert(sizeof(Gallery) == 16 + sizeof(GallerySlot) * 10);

struct CaptureBatch {
    std::array<uint64_t, 10> revisions{};
    explicit operator bool() const {
        return std::any_of(revisions.begin(), revisions.end(), [](auto value) { return value != 0; });
    }
};

class Publisher {
    std::mutex lock;
    HANDLE mapping = nullptr;
    Gallery* gallery = nullptr;
    std::atomic<bool> pending{false};
    uint64_t next = 0;
    std::array<uint64_t, 10> expires{};

    bool open() {
        if (gallery) return true;
        const auto name = L"Local\\LABPlus.PlayerStates.1." + std::to_wstring(GetCurrentProcessId());
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Gallery), name.c_str());
        if (!mapping) return false;
        if (GetLastError() != ERROR_ALREADY_EXISTS) {
            gallery = static_cast<Gallery*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Gallery)));
        }
        if (!gallery) {
            CloseHandle(mapping);
            mapping = nullptr;
            return false;
        }
        gallery->session = GetTickCount64();
        gallery->magic = 0x3153504c;
        return true;
    }
public:
    ~Publisher() { reset(); }
    void reset() {
        std::lock_guard<std::mutex> hold(lock);
        pending.store(false);
        expires.fill(0);
        if (!gallery) return;
        InterlockedIncrement(&gallery->sequence);
        gallery->magic = 0;
        InterlockedIncrement(&gallery->sequence);
        UnmapViewOfFile(gallery);
        CloseHandle(mapping);
        gallery = nullptr;
        mapping = nullptr;
    }
    bool request(unsigned slot, float health, uint64_t now, bool capture = true) {
        std::lock_guard<std::mutex> hold(lock);
        if (!slot || slot > 10 || !open()) return false;
        auto& item = gallery->slots[slot - 1];
        InterlockedIncrement(&gallery->sequence);
        item.revision = ++next;
        item.health = health;
        item.ready = 0;
        InterlockedIncrement(&gallery->sequence);
        if (!capture) {
            expires[slot - 1] = 0;
            pending.store(std::any_of(expires.begin(), expires.end(), [](auto deadline) { return deadline != 0; }));
            return false;
        }
        expires[slot - 1] = now + 250;
        pending.store(true);
        return true;
    }
    bool wanted() const { return pending.load(); }
    CaptureBatch claim(uint64_t now) {
        std::lock_guard<std::mutex> hold(lock);
        CaptureBatch batch;
        if (!gallery || !pending.exchange(false)) return batch;
        // Saves before the same present share the first available frame.
        for (size_t i = 0; i < expires.size(); ++i) {
            if (expires[i] && now <= expires[i]) batch.revisions[i] = gallery->slots[i].revision;
        }
        expires.fill(0);
        return batch;
    }
    bool publish(const CaptureBatch& batch, const Pixels& pixels) {
        std::lock_guard<std::mutex> hold(lock);
        if (!gallery) return false;
        bool updated = false;
        for (size_t i = 0; i < batch.revisions.size(); ++i) {
            auto& item = gallery->slots[i];
            if (!batch.revisions[i] || item.revision != batch.revisions[i] || item.ready) continue;
            if (!updated) InterlockedIncrement(&gallery->sequence);
            item.pixels = pixels;
            item.ready = 1;
            updated = true;
        }
        if (updated) InterlockedIncrement(&gallery->sequence);
        return updated;
    }
};

inline Publisher& publisher() {
    static Publisher instance;
    return instance;
}
}
