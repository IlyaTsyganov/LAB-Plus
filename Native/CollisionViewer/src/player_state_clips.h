#pragma once

#include "player_state_animation.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace player11 {
inline bool clipLayoutMatches(const GraphLookup& lookup) {
    constexpr auto graph = "idAnimator_AnimWeb";
    constexpr auto list = "idList < idAnimator_AnimWeb::idModelAnimState , TAG_ANIMWEB , false >";
    constexpr auto model = "idAnimator_AnimWeb::idModelAnimState";
    constexpr auto play = "idMD6LeafPlay";
    return handPhaseLayoutMatches(lookup) &&
        hudField(lookup, graph, "baseModelIndex", "int", 0x380, 4) &&
        hudField(lookup, graph, "modelAnimStates", list, 0x3a0, 24) &&
        hudField(lookup, list, "list", "idAnimator_AnimWeb::idModelAnimState*", 0, 8) &&
        hudField(lookup, list, "num", "int", 8, 4) && lookup(model).size == 128 &&
        hudField(lookup, model, "tree", "idMD6Node*", 0, 8) &&
        hudField(lookup, model, "blending", "bool", 0x78, 1) &&
        hudField(lookup, model, "blendInterrupted", "bool", 0x79, 1) &&
        hudField(lookup, "idMD6Node", "type", "unsigned char", 0xc, 1) &&
        lookup("idMD6Branch").parent == "idMD6Node" &&
        hudField(lookup, "idMD6Branch", "left", "idMD6Node*", 0x10, 8) &&
        hudField(lookup, "idMD6Branch", "right", "idMD6Node*", 0x18, 8) &&
        lookup("idMD6Leaf").parent == "idMD6Node" && lookup(play).parent == "idMD6Leaf" &&
        hudField(lookup, "idMD6Leaf", "anim", "idMD6Anim*", 0x10, 8) &&
        hudField(lookup, "idMD6Leaf", "lastTotalWeight", "float", 0x18, 4) &&
        hudField(lookup, "idMD6Leaf", "wrapMode", "unsigned char", 0x1d, 1) &&
        hudField(lookup, "idMD6Leaf", "initCounter", "unsigned char", 0x1e, 1) &&
        hudField(lookup, play, "startTime", timeType, 0x28, 8) &&
        hudField(lookup, play, "gameRateScales", "idArray < float , 3 >", 0x30, 12) &&
        hudField(lookup, play, "startTimeFraction", "float", 0x3c, 4) &&
        hudField(lookup, play, "rateScale", "float", 0x40, 4) &&
        hudField(lookup, play, "lastEventFrame", "float", 0x48, 4) &&
        hudField(lookup, play, "lastTicksPerSec", timeType, 0x50, 8) &&
        hudField(lookup, "idMD6Anim", "animData", "idMD6AnimData*", 0x78, 8) &&
        hudField(lookup, "idMD6AnimData", "numFrames", "unsigned short", 0x10, 2) &&
        hudField(lookup, "idMD6AnimData", "frameRate", "unsigned short", 0x12, 2);
}

// Resolve the base model only. Caller-specific ownership checks run before
// and after the walk. No graph address is retained in a slot.
template<class Memory, class Resolve, class Bound>
std::optional<HandClips> sampleWebClips(const Memory& memory, uintptr_t web, int64_t tick, Resolve resolve,
    Bound owner, std::vector<ClipSync>* sync = nullptr, unsigned modelIndex = 0,
    ClipUse use = ClipUse::Playback) {
    if (!web || web > UINTPTR_MAX - 0x900 || tick < 0) return {};
    auto same = [&](uintptr_t address, auto expected) {
        decltype(expected) actual{};
        return memory.get(address, actual) && actual == expected;
    };
    auto pointer = [](uintptr_t p) { return p && p <= UINTPTR_MAX - 0x100 && p % 8 == 0; };
    HandClips result{};
    uintptr_t models = 0, root = 0;
    int count = 0;
    int16_t current = -1;
    int64_t start = 0, updated = 0;
    auto bound = [&] {
        return owner() && same(web + 0x380, 0);
    };
    if (!bound() || !memory.get(web + 0x7a0, updated) || !memory.get(web + 0x4cc, current) ||
        !memory.get(web + 0x600, start) || !memory.get(web + 0x3a0, models) || !pointer(models) ||
        !memory.get(web + 0x3a8, count) || count < 1 || count > 64 || modelIndex >= unsigned(count) ||
        models > UINTPTR_MAX - 128 * (modelIndex + 1)) return {};
    const auto model = models + modelIndex * 128;
    if (!memory.get(model, root) || !pointer(root) || !memory.get(model + 0x78, result.blending) ||
        !memory.get(model + 0x79, result.interrupted)) return {};

    struct Node {
        uintptr_t address = 0, left = 0, right = 0, animation = 0, data = 0;
        uint8_t type = 0;
        float weight = 0;
        ClipSync channel;
    };
    std::vector<Node> nodes;
    constexpr size_t budget = 128;
    // Both passes use identical widths and offsets. A changed edge also
    // invalidates descendants, even when their storage has been recycled.
    auto sample = [&](Node& node, HandClip* clip, bool verify) {
        auto read = [&](uintptr_t address, auto& value) {
            return verify ? same(address, value) : memory.get(address, value);
        };
        const auto p = node.address;
        if (!read(p + 0xc, node.type)) return false;
        if (node.type == 0 || node.type == 3 || node.type == 4) {
            return read(p + 0x10, node.left) && read(p + 0x18, node.right) && (node.left || node.right);
        }
        if (node.type != 2 || !read(p + 0x10, node.animation) ||
            !read(p + 0x18, node.weight) || !std::isfinite(node.weight) || node.weight < 0) return false;
        if (node.weight <= .001f) return true;
        if (sync && (!read(p + 0x44, node.channel.data) || node.channel.data < -1 ||
            !read(p + 0x58, node.channel.group) || !read(p + 0x59, node.channel.flags))) return false;
        if (!clip || !pointer(node.animation) || !read(node.animation + 0x78, node.data) ||
            !pointer(node.data)) return false;
        return read(p + 0x1d, clip->wrap) && read(p + 0x1e, clip->counter) &&
            read(p + 0x28, clip->start) && read(p + 0x30, clip->scales[0]) &&
            read(p + 0x34, clip->scales[1]) && read(p + 0x38, clip->scales[2]) &&
            read(p + 0x3c, clip->fraction) && read(p + 0x40, clip->rate) &&
            read(p + 0x48, clip->lastEventFrame) && read(p + 0x50, clip->ticksPerSecond) &&
            read(node.data + 0x10, clip->frames) && read(node.data + 0x12, clip->fps);
    };

    struct Visit { uintptr_t address; uint32_t path; };
    std::array<Visit, 16> pending{};
    size_t size = 0;
    pending[size++] = {root, 1};
    while (size) {
        const auto visit = pending[--size];
        if (!pointer(visit.address) || nodes.size() >= budget || visit.path > 65535) return {};
        for (const auto& seen : nodes) {
            if (seen.address == visit.address) return {};
        }
        auto& node = nodes.emplace_back();
        node.address = visit.address;
        HandClip clip{};
        if (!sample(node, &clip, false)) return {};
        if (node.type != 2) {
            if (visit.path > 32767 || size + bool(node.left) + bool(node.right) > pending.size()) return {};
            if (node.right) pending[size++] = {node.right, 2 * visit.path + 1};
            if (node.left) pending[size++] = {node.left, 2 * visit.path};
        } else if (node.weight > .001f) {
            if (result.leaves.size() >= HandClips::limit) return {};
            clip.path = visit.path;
            clip.weight = node.weight;
            clip.name = resolve(node.animation);
            if (clip.name.empty()) return {};
            result.leaves.push_back(std::move(clip));
        }
    }
    if (result.leaves.empty() || !result.valid(tick, use)) return {};
    size_t index = 0;
    for (auto& node : nodes) {
        auto* clip = node.type == 2 && node.weight > .001f ? &result.leaves[index++] : nullptr;
        if (!sample(node, clip, true)) return {};
    }
    if (!bound() || !same(web + 0x3a0, models) || !same(web + 0x3a8, count) || !same(model, root) ||
        !same(model + 0x78, result.blending) || !same(model + 0x79, result.interrupted) ||
        !same(web + 0x4cc, current) || !same(web + 0x600, start) || !same(web + 0x7a0, updated)) return {};
    if (sync) {
        sync->clear();
        for (const auto& node : nodes) {
            if (node.type == 2 && node.weight > .001f) sync->push_back(node.channel);
        }
    }
    return result;
}

template<class Memory, class Resolve>
std::optional<HandClips> sampleHandClips(const Memory& memory, uintptr_t player, int64_t tick, Resolve resolve) {
    if (!player || player > UINTPTR_MAX - hands - 0x2000 || tick < 0) return {};
    const auto hand = player + hands;
    const auto web = hand + 0xfa8;
    return sampleWebClips(memory, web, tick, resolve, [&] {
        uintptr_t owner = 0, parent = 0;
        return memory.get(hand + 0x338, owner) && owner == player &&
            memory.get(web + 0x888, parent) && parent == hand;
    });
}
}
