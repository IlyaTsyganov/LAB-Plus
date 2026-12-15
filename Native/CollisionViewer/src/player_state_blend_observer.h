#pragma once

#include "player_state_model_clocks.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace player11 {
namespace blend_detail {
struct Field {
    const char* owner;
    const char* name;
    const char* type;
    uint32_t offset, size;
};

// Retail 1.1 only. These observations refer to MD6 decode commands, not to
// a GPU presentation or the next animation event. No job is forced to finish.
inline constexpr Field fields[]{
    {"idPlayer", "hands", "idHands", hands, 37216},
    {"idHands", "owner", "idPlayer*", 0x338, 8},
    {"idHands", "renderModel", "idRenderModelSkinned*", 0x350, 8},
    {"idHands", "animStack", "idAnimStack", 0x358, 3136},
    {"idHands", "rightItem", "idHandsItem", 0x2988, 3448},
    {"idHandsItem", "renderModel", "idRenderModelSkinned*", 0x78, 8},
    {"idHandsItem", "animStack", "idAnimStack", 0x80, 3136},
    {"idRenderModelSkinned", "jointAnimator", "idJointAnimator*", 0x4c0, 8},
    {"idAnimStack", "jointAnimator", "idJointAnimator*", 0x10, 8},
    {"idAnimStack", "tree", "idMD6Node*", 0x688, 8},
    {"idMD6Node", "type", "unsigned char", 0xc, 1},
    {"idMD6Branch", "left", "idMD6Node*", 0x10, 8},
    {"idMD6Branch", "right", "idMD6Node*", 0x18, 8},
    {"idMD6Leaf", "anim", "idMD6Anim*", 0x10, 8},
    {"idMD6LeafPlay", "startTime", timeType, 0x28, 8},
    {"idMD6Anim", "animData", "idMD6AnimData*", 0x78, 8},
    {"idMD6AnimData", "numFrames", "unsigned short", 0x10, 2},
    {"idJointAnimator", "commands", "md6AnimCommand_t*", 0x310, 8},
    {"idJointAnimator", "blendParms", "idMD6Blend::blendParms_t*", 0x330, 8},
    {"idJointAnimator", "blendOutputs", "md6BlendOutputs_t*[2]", 0x358, 16},
    {"idJointAnimator", "lastBlendTime", timeType, 0x4a8, 8},
    {"idJointAnimator", "deferredBlendTime", timeType, 0x4b0, 8},
    {"idJointAnimator", "hasAsyncBlendJob_MarkedForDelete", "interlockedInt_t", 0x4bc, 4},
    {"idMD6Blend::blendParms_t", "cmds", "md6AnimCommand_t*", 0x18, 8},
    {"idMD6Blend::blendParms_t", "numCmds", "unsigned int", 0x7c, 4},
    {"idMD6Blend::blendParms_t", "blendOutputs", "md6BlendOutputs_t*", 0xc0, 8},
    {"md6BlendOutputs_t", "done", "bool", 0xb54, 1},
    {"md6BlendOutputs_t", "poseChanged", "bool", 0xb94, 1},
    {"md6AnimCommand_t", "op", "md6AnimCommand_t::enum_BF00", 0, 4},
    {"md6AnimCommand_t", "frameInfo", "md6FrameInfo_t", 8, 104},
    {"md6FrameInfo_t", "animData", "idMD6AnimData*", 0, 8},
    {"md6FrameInfo_t", "frame", "short", 0x2a, 2},
    {"md6FrameInfo_t", "frameFraction", "float", 0x2c, 4},
    {"md6FrameInfo_t", "totalAlpha", "float", 0x60, 4}
};

inline bool layout(const GraphLookup& lookup) {
    if (!lookup || lookup("md6AnimCommand_t").size != 0xb0) return false;
    for (const auto& f : fields) if (!hudField(lookup, f.owner, f.name, f.type, f.offset, f.size)) return false;
    return true;
}

struct Leaf {
    uintptr_t data;
    uint32_t path;
    int64_t start;
    uint16_t frames;
};

// Paths are relative to the complete stack, which can include layers above
// the web model. Duplicate resources have no unambiguous leaf attribution.
template<class Memory>
bool stackLeaves(const Memory& memory, uintptr_t root, std::vector<Leaf>& out) {
    std::vector<uintptr_t> visited;
    auto visit = [&](auto& recurse, uintptr_t node, uint32_t path) -> bool {
        uint8_t type = 0;
        if (!idle_detail::pointer(node) || path > 65535 || visited.size() >= 128 ||
            std::find(visited.begin(), visited.end(), node) != visited.end() || !memory.get(node + 12, type))
            return false;
        visited.push_back(node);
        if (type == 0 || type == 3 || type == 4) {
            uintptr_t a = 0, b = 0;
            return memory.get(node + 16, a) && memory.get(node + 24, b) && (a || b) &&
                (!a || recurse(recurse, a, path * 2)) && (!b || recurse(recurse, b, path * 2 + 1));
        }
        // 0x60DE69 handles Pause and Play. CopyPose (0x60DF12) has no
        // animation, and only Play provides a running start time.
        if (type == 7) return true;
        uintptr_t anim = 0;
        if ((type != 1 && type != 2) || !memory.get(node + 16, anim)) return false;
        if (!anim) return true;
        Leaf leaf{0, path, -1, 0};
        if (!idle_detail::pointer(anim) || !memory.get(anim + 0x78, leaf.data) ||
            !idle_detail::pointer(leaf.data) || !memory.get(leaf.data + 16, leaf.frames) || !leaf.frames ||
            (type == 2 && !memory.get(node + 0x28, leaf.start))) return false;
        out.push_back(leaf);
        return true;
    };
    return visit(visit, root, 1);
}

template<class Memory>
std::string jointCommands(const Memory& memory, uintptr_t stack, uintptr_t joint, int64_t tick) {
    uintptr_t parms = 0;
    int64_t last = 0, deferred = 0;
    int32_t busy = 0;
    if (!idle_detail::pointer(joint) ||
        !memory.get(joint + 0x4a8, last) || !memory.get(joint + 0x4b0, deferred) ||
        !memory.get(joint + 0x4bc, busy)) return "unavailable";
    std::ostringstream result;
    result << "last=" << last << " deferred=" << deferred;
    if (busy) return result.str() + " busy";
    uintptr_t output = 0, first = 0, second = 0;
    uint8_t done = 0, changed = 0;
    // 0x5CF13D / 0x5CF8E5 bind a live output to the job. Inspect that
    // output, never guess which of the animator's two buffers is current.
    if (!memory.get(joint + 0x330, parms) || !idle_detail::pointer(parms) ||
        !memory.get(parms + 0xc0, output) || !idle_detail::pointer(output) ||
        !memory.get(joint + 0x358, first) || !memory.get(joint + 0x360, second) ||
        (output != first && output != second) || !memory.get(output + 0xb54, done) || done > 1)
        return result.str() + " output=unavailable";
    if (!done) return result.str() + " pending";
    uintptr_t commands = 0, storage = 0, root = 0;
    uint32_t count = 0;
    if (!memory.get(output + 0xb94, changed) || changed > 1 ||
        !memory.get(parms + 0x7c, count) || count > 128 ||
        !memory.get(parms + 0x18, commands) || !memory.get(joint + 0x310, storage) ||
        (count && (!idle_detail::pointer(commands) || commands != storage))) return "invalid-commands";
    result << " changed=" << int(changed) << " commands=" << count;
    std::vector<Leaf> leaves;
    if (!memory.get(stack + 0x688, root) || !stackLeaves(memory, root, leaves)) leaves.clear();
    unsigned decoded = 0, empty = 0, invalid = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const auto cmd = commands + 0xb0 * i;
        uint32_t op = 0;
        if (!memory.get(cmd, op) || op > 5) return "invalid-op";
        if (op == 1) break;
        // Retail enum table 0x352E6A8. Only the two DECODE operations
        // supply a frame. POP_AND_BLEND and COPY_POSE have other payloads.
        if (op != 2 && op != 3) continue;
        int16_t frame = -1;
        float fraction = 0, alpha = 0;
        uintptr_t data = 0;
        auto reject = [&](const char* reason) {
            if (++invalid <= 3) result << " [cmd=" << i << " invalid-frame=" << reason << "]";
        };
        if (!memory.get(cmd + 8, data) || !memory.get(cmd + 0x32, frame) ||
            !memory.get(cmd + 0x34, fraction) || !memory.get(cmd + 0x68, alpha)) {
            reject("read");
            continue;
        }
        // 0x60DF75 emits a blank DECODE_AND_PUSH. The leaf path at
        // 0x60E57A also leaves frameInfo empty when anim is null, while
        // 0x60EADF still sets the weight. Neither one denotes frame zero.
        if (op == 2 && !data && !frame && fraction == 0 && std::isfinite(alpha)) {
            ++empty;
            continue;
        }
        if (!idle_detail::pointer(data)) { reject("resource"); continue; }
        if (frame < 0) { reject("negative"); continue; }
        if (!(fraction >= 0 && fraction <= 1)) { reject("fraction"); continue; }
        if (!std::isfinite(alpha)) { reject("alpha"); continue; }
        const Leaf* match = nullptr;
        for (const auto& leaf : leaves) {
            if (leaf.data != data) continue;
            if (match) { match = nullptr; break; }
            match = &leaf;
        }
        if (match && frame >= match->frames) { reject("range"); continue; }
        if (++decoded > HandClips::limit) continue;
        result << " [cmd=" << i << " frame=" << frame << " fraction=" << fraction << " alpha=" << alpha;
        if (match) {
            result << " stackPath=" << match->path;
            if (match->start >= 0 && match->start <= tick) result << " age=" << tick - match->start;
        } else result << " stackPath=?";
        result << "]";
    }
    result << " decoded=" << decoded;
    if (empty) result << " empty=" << empty;
    if (invalid) result << " invalid=" << invalid;
    return result.str();
}

template<class Memory>
std::string model(const Memory& memory, uintptr_t stack, uintptr_t renderAt, int64_t tick) {
    uintptr_t render = 0, joint = 0, owner = 0;
    if (!memory.get(renderAt, render) || !idle_detail::pointer(render) ||
        !memory.get(render + 0x4c0, joint) || !idle_detail::pointer(joint) ||
        !memory.get(stack + 0x10, owner) || (owner && owner != joint)) return "unavailable";
    return jointCommands(memory, stack, joint, tick);
}
}

template<class Memory>
std::string describeBlend(const Memory& memory, uintptr_t player, const GraphLookup& lookup, int64_t tick) {
    if (!blend_detail::layout(lookup)) return "blend=layout";
    if (tick < 0 || !idle_detail::pointer(player) || player > UINTPTR_MAX - hands - 0x9200)
        return "blend=unavailable";
    const auto hand = player + hands, item = hand + 0x2988;
    StateObservation<Memory> observed{memory, {}};
    uintptr_t owner = 0;
    if (!observed.get(hand + 0x338, owner) || owner != player) return "blend=owner";
    const auto arms = blend_detail::model(observed, hand + 0x358, hand + 0x350, tick);
    const auto held = blend_detail::model(observed, item + 0x80, item + 0x78, tick);
    if (!observed.unchanged()) return "blend=changed";
    return "blendTick=" + std::to_string(tick) + " handsBlend(" + arms + ") itemBlend(" + held + ")";
}
}
