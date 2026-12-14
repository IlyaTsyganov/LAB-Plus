#pragma once

#include "../src/player_state_blend_observer.h"
#include "player_state_idle_checks.h"
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace blend_fixture {
struct Image : idle_fixture::Image {
    uintptr_t unstable = 0;
    mutable int reads = 0;

    template<class T>
    bool get(uintptr_t at, T& value) const {
        if (at == unstable && ++reads > 1) return false;
        return idle_fixture::Image::get(at, value);
    }
};
}

inline void blendObserverChecks() {
    using namespace player11;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    std::unordered_map<std::string, GraphType> types;
    for (const auto& f : blend_detail::fields) {
        auto& type = types[f.owner];
        type.complete = true;
        type.size = (std::max)(type.size, f.offset + f.size);
        type.fields.push_back({f.name, f.type, "", f.offset, f.size});
    }
    types["md6AnimCommand_t"].size = 0xb0;
    GraphLookup lookup = [&](const std::string& name) -> const GraphType& { return types.at(name); };
    constexpr uintptr_t player = 0x1000, hand = player + hands, item = hand + 0x2988;
    constexpr uintptr_t arms = 0x20000, held = 0x28000;
    constexpr int64_t tick = 9000000;
    blend_fixture::Image m;
    m.put(hand + 0x338, player);
    auto setup = [&](uintptr_t at, uintptr_t renderAt, uintptr_t stack, int16_t frame, uint32_t op) {
        const auto joint = at + 0x1000, parms = at + 0x2000, output = at + 0x3000;
        const auto commands = at + 0x4000, leaf = at + 0x5000;
        m.put(renderAt, at);
        m.put(at + 0x4c0, joint);
        m.put(stack + 0x10, joint);
        m.stack(stack, leaf, tick);
        m.leaf(leaf, tick - 73000, 87, 2.f);
        m.put(joint + 0x310, commands);
        m.put(joint + 0x330, parms);
        m.put(joint + (op == 2 ? 0x358 : 0x360), output);
        m.put(joint + 0x4a8, tick - 100);
        m.put(joint + 0x4b0, int64_t{-1});
        m.put(parms + 0x18, commands);
        m.put(parms + 0x7c, uint32_t{4});
        m.put(parms + 0xc0, output);
        m.put(output + 0xb54, uint8_t{1});
        m.put(output + 0xb94, uint8_t{1});
        m.put(commands, op);
        m.put(commands + 8, leaf + 0x200);
        m.put(commands + 0x32, frame);
        m.put(commands + 0x34, .25f);
        m.put(commands + 0x68, .75f);
        m.put(commands + 0xb0, uint32_t{4});
        m.put(commands + 0xb0 * 2, uint32_t{1});
        m.put(commands + 0xb0 * 3, uint32_t{99});
    };
    setup(arms, hand + 0x350, hand + 0x358, 17, 2);
    setup(held, item + 0x78, item + 0x80, 31, 3);
    auto report = [&] { return describeBlend(m, player, lookup, tick); };
    auto has = [&](const std::string& part) { return report().find(part) != std::string::npos; };
    const auto before = m.bytes;
    auto both = report();
    check(both.find("handsBlend(last=8999900 deferred=-1 changed=1 commands=4 [cmd=0 frame=17") != std::string::npos &&
        both.find("itemBlend(last=8999900 deferred=-1 changed=1 commands=4 [cmd=0 frame=31") != std::string::npos &&
        both.find("fraction=0.25 alpha=0.75 stackPath=1 age=73000] decoded=1") != std::string::npos &&
        before == m.bytes, "read two completed MD6 buffers independently of event frames and preserve all bytes");
    auto change = [&](uintptr_t at, auto value, const char* text) {
        decltype(value) prior{};
        check(m.get(at, prior), "fixture address");
        m.put(at, value);
        check(has(text), text);
        m.put(at, prior);
    };
    change(hand + 0x338, item, "blend=owner");
    change(item + 0x80 + 0x10, arms + 0x1000, "itemBlend(unavailable)");
    change(held + 0x14bc, 1, "deferred=-1 busy");
    change(arms + 0x3b54, uint8_t{}, "deferred=-1 pending");
    change(held + 0x20c0, arms + 0x3000, "output=unavailable");
    change(held + 0x207c, uint32_t{129}, "itemBlend(invalid-commands)");
    change(held + 0x2018, arms + 0x4000, "itemBlend(invalid-commands)");
    change(arms + 0x4000, uint32_t{6}, "handsBlend(invalid-op)");
    change(arms + 0x4000, uint32_t{5}, "commands=4 decoded=0");
    change(arms + 0x4032, int16_t{87}, "cmd=0 invalid-frame=range");
    change(arms + 0x4034, std::numeric_limits<float>::quiet_NaN(), "cmd=0 invalid-frame=fraction");
    change(arms + 0x4008, uintptr_t{}, "cmd=0 invalid-frame=resource");
    change(arms + 0x500c, uint8_t{1}, "frame=17 fraction=0.25 alpha=0.75 stackPath=1]");
    // One placeholder and one real decode. Preserve the active path when
    // either a blank command or a damaged sibling is also present.
    constexpr auto branch = arms + 0x6000, spare = arms + 0x6100, extra = arms + 0x40b0;
    m.put(hand + 0x358 + 0x688, branch);
    m.put(branch + 0x10, arms + 0x5000);
    m.put(branch + 0x18, spare);
    m.put(spare + 0xc, uint8_t{2});
    m.put(extra, uint32_t{2});
    m.put(extra + 0x68, .25f);
    check(has("frame=17 fraction=0.25 alpha=0.75 stackPath=2 age=73000] decoded=1 empty=1"),
        "an empty native decode is not an extra frame and does not invalidate its sibling");
    change(extra + 0x68, 0.f, "stackPath=2 age=73000] decoded=1 empty=1");
    change(spare + 0xc, uint8_t{7}, "stackPath=2 age=73000] decoded=1 empty=1");
    change(extra + 0x32, int16_t{2}, "age=73000] [cmd=1 invalid-frame=resource] decoded=1 invalid=1");
    change(extra, uint32_t{3}, "cmd=1 invalid-frame=resource");
    change(extra + 8, arms + 0x5200, "cmd=1 frame=0 fraction=0 alpha=0.25 stackPath=2");
    change(held + 0x4008, arms + 0x5200, "frame=31 fraction=0.25 alpha=0.75 stackPath=?");
    m.unstable = held + 0x4034;
    check(report() == "blend=changed", "discard a torn pair of observations");
    m.unstable = 0;
    types["md6AnimCommand_t"].size = 0xa0;
    check(report() == "blend=layout", "reject a different command stride");
    types["md6AnimCommand_t"].size = 0xb0;
    types["md6FrameInfo_t"].fields.front().offset++;
    check(report() == "blend=layout", "reject a different frame layout");
}
