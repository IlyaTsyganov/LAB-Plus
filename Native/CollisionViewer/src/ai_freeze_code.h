#pragma once

#include "ai_freeze_profiles.h"
#include <array>

struct AiFreezeCodeResult {
    bool matched = false;
    uintptr_t failedRva = 0;
};

// The reader receives image-relative addresses. Both acquisition and release
// validate their own audited code; release does not depend on AI consumer code.
template<class Read> static AiFreezeCodeResult checkAiFreezeCode(
    const AiFreezeNativeProfile& profile, bool releaseOnly, Read read) {
    if (!profile.guards || !profile.guardCount) return {};
    std::array<unsigned char, 4096> bytes{};
    size_t checked = 0;
    for (size_t index = 0; index < profile.guardCount; ++index) {
        const auto& guard = profile.guards[index];
        if (releaseOnly && !guard.release) continue;
        if (!guard.rva || !guard.length || guard.length > bytes.size() || guard.rva >= profile.imageSize ||
            guard.length > profile.imageSize - guard.rva || !read(guard.rva, bytes.data(), guard.length))
            return {false, guard.rva};
        uint64_t hash = 1469598103934665603ull;
        for (size_t offset = 0; offset < guard.length; ++offset)
            hash = (hash ^ bytes[offset]) * 1099511628211ull;
        if (hash != guard.hash) return {false, guard.rva};
        ++checked;
    }
    return {checked != 0, 0};
}
