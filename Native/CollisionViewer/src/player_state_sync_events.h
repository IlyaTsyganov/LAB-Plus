#pragma once

#include "player_state_sync_event_window.h"
#include "player_state_model_clocks.h"
#include "player_state_sync.h"
#include <optional>
#include <utility>
#include <vector>

namespace player11 {
inline bool syncEventLayoutMatches(const GraphLookup& lookup) {
    constexpr auto states = "idList < idAnimator_AnimWeb::idModelAnimState , TAG_ANIMWEB , false >";
    constexpr auto models = "idList < idDeclAnimWeb::idModelAnimInfo , TAG_DECL_ANIMWEB , false >";
    return sync_detail::layout(lookup) && modelClockLayoutMatches(lookup) &&
        hudField(lookup, "idSyncEntity", "currentSyncEntityAnimScale", "float", 0x27f8, 4) &&
        hudField(lookup, "idSyncEntity", "lerpToTargetEndTime", timeType, 0x1b50, 8) &&
        hudField(lookup, "idSyncEntity", "timeScaleTable", "idDeclTable*", 0x2820, 8) &&
        hudField(lookup, "idSyncEntity", "cameraCutCounter", "int", 0x2cc8, 4) &&
        hudField(lookup, "idAnimator_SyncEntity", "scaledAnimRate", "float", 0x878, 4) &&
        hudField(lookup, "idAnimStack", "pauseTime", timeType, 0x690, 8) &&
        hudField(lookup, states, "size", "int", 12, 4) &&
        hudField(lookup, models, "size", "int", 12, 4);
}

namespace sync_event_detail {
inline bool verifiedFrame(const HandClip& clip, int64_t tick) {
    if (!clip.valid(tick) || clip.wrap || clip.rate != 1 || clip.fraction != -1 ||
        clip.scales[0] != 1 || clip.scales[1] != 1 || clip.scales[2] != 1) return false;
    const auto frame = idle_detail::frame(tick - clip.start, clip.frames, clip.fps, false);
    return frame >= 0 && clip.lastEventFrame == float(frame);
}
}

// Requires syncEventLayoutMatches and the caller's live scene/ownership checks.
// Observe the declarations as well as the cursors. A currently empty queue
// does not prove that the two frames had no intervening callbacks.
template<class Memory, class Resolve>
std::optional<SyncEventWindow> sampleSyncEvents(const Memory& memory, uintptr_t sync, int64_t tick,
    Resolve resolve, const char** diagnostic = nullptr, std::vector<uintptr_t>* liveNodes = nullptr) {
    auto failure = [&](const char* reason) -> std::optional<SyncEventWindow> {
        if (diagnostic) *diagnostic = reason;
        return {};
    };
    if (tick < 0 || !event_detail::readableRange(sync, 0x2ce0)) return failure("invalid.sync");
    StateObservation<Memory> observed{memory, {}};
    using Reader = model_clock_detail::Reader<StateObservation<Memory>, Resolve>;
    Reader reader{observed, resolve};
    auto& r = reader.r;
    const auto web = sync + 0x1da8;
    const auto stack = sync + 0xc20;
    int64_t pause = 0;
    if (!r.same(sync + 0x27e8, uint8_t{1}) || !r.same(web + 0x870, sync) ||
        !r.same(web + 0x380, 0) || !r.same(web + 0x7a0, tick) ||
        !observed.get(stack + 0x690, pause) || pause >= 0 || !r.same(stack + 0x699, uint8_t{}) ||
        !r.same(stack + 0x170 + 0x4c0, tick)) return failure("missing.sync-clock");

    SyncEventWindow result;
    std::vector<uintptr_t> nodes;
    uintptr_t webDecl = 0, states = 0, models = 0;
    int count = 0;
    if (!r.link(web + 0x358, webDecl) ||
        !reader.list(web + 0x3a0, states, result.models, 1024) ||
        !reader.list(webDecl + 0xf0, models, count, 1024) ||
        count < 1 || count > 64 || result.models != count) return failure("missing.sync-models");
    for (int model = 0; model < count; ++model) {
        const auto state = states + 128 * model;
        uintptr_t root = 0;
        if (!observed.get(state, root)) return failure("missing.sync-tree");
        if (!root) continue;
        if (!idle_detail::pointer(root) || !r.same(state + 0x78, uint8_t{}) ||
            !r.same(state + 0x79, uint8_t{})) return failure("unstable.sync-tree");

        // A declared model may have an allocated, empty input. Prove that
        // it cannot supply an animation key and track its initialization.
        uint8_t type = 0;
        uintptr_t anim = 0;
        if (!observed.get(root + 0xc, type) || (type == 2 && !observed.get(root + 0x10, anim)))
            return failure("missing.sync-root");
        if (type == 2 && !anim) {
            HandClip empty;
            empty.path = 1;
            if (!r.same(root + 0x18, 0.f) || !observed.get(root + 0x1e, empty.counter))
                return failure("invalid.sync-empty");
            result.silent.push_back({model, std::move(empty)});
            continue;
        }

        uintptr_t md6 = 0;
        if (!r.link(models + 16 * model + 8, md6)) return failure("missing.sync-md6");
        std::vector<HandClip> clips;
        std::vector<model_clock_detail::Leaf> leaves;
        if (!reader.walk(root, 1, clips, leaves)) return failure(reader.stage);
        if (!reader.seekable) return failure("unsupported.sync-channel");

        // Inspect this model and its parent declarations using the engine's
        // interned key. Use no item-specific exemptions. Unsupported ranges,
        // flags, critical offsets and events on muted inputs fail closed.
        std::vector<typename Reader::Marker> markers;
        if (!reader.markers(md6, leaves, clips, clips, 0, false, markers))
            return failure("unsupported.sync-marker");
        std::vector<size_t> indices;
        for (size_t j = 0; j < clips.size(); ++j) {
            auto& clip = clips[j];
            indices.push_back(result.leaves.size());
            // The engine also uses single-frame defaults as muted inputs.
            // No enabled marker was found for this key, including inherited ones.
            if (mutedSyncInput(clip, tick)) {
                result.silent.push_back({model, std::move(clip)});
                continue;
            }
            if (!sync_event_detail::verifiedFrame(clip, tick)) return failure("invalid.sync-frame");
            nodes.push_back(leaves[j].node);
            result.leaves.push_back({model, std::move(clip)});
        }
        for (const auto& marker : markers) {
            if (marker.number > 4095) return failure("invalid.sync-event");
            result.markers.push_back({indices[marker.index], marker.frame, marker.number, marker.id});
        }
    }
    if (result.leaves.empty() || result.leaves.front().model != 0) return failure("missing.sync-base");
    if (!observed.unchanged()) return failure("changed.sync-events");
    if (liveNodes) *liveNodes = std::move(nodes);
    if (diagnostic) *diagnostic = "ok";
    return result;
}
}
