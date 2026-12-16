#pragma once

#include "../src/player_state_traversal_aligned.h"
#include "player_state_idle_checks.h"
#include <cstring>
#include <stdexcept>

inline void traversalAlignedChecks() {
    using namespace player11;
    using namespace player11::traversal;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    constexpr uintptr_t player = 0x1000, entity = 0x10000, stack = entity + 0xc20;
    constexpr uintptr_t joint = 0x18000, decl = 0x19000, merge = 0x1a000;
    constexpr uintptr_t branches = 0x20000, leaves = 0x24000;
    constexpr uintptr_t entries = 0x32000, marker = 0x33000, record = 0x34000;
    constexpr int64_t source = 1000000, now = 5000000;
    using Observed = StateObservation<idle_fixture::Image>;
    idle_fixture::Image m;
    auto resolve = [=](uintptr_t anim) { return "motion/" + std::to_string((anim - leaves) / 0x500); };
    using Reader = model_clock_detail::Reader<Observed, decltype(resolve)>;
    m.put(player + 0x70a0, uint32_t{7179});
    m.put(player + 0x70a8, entity);
    m.put(entity + 0x2b28, player);
    m.put(entity + 0x30bc, 2);
    m.put(entity + 0x30c0, uint8_t{1});
    m.put(entity + 0x1a20, joint);
    m.put(joint, decl);
    m.put(stack + 0x168, uint32_t{7179});
    m.put(entity + 0x1b18 + 0x10, merge);
    m.put(entity + 0x1ee8 + 0x10, merge);
    m.put(merge + 0x30, int64_t{-1});
    m.put(merge + 0x3c, 1.f);
    m.put(merge + 0x40, 1.f);

    Frame frame;
    auto capture = [&](int64_t tick, int64_t age, float rate, int count) {
        frame = {};
        frame.phases[count == 1 ? Bar : Climb] = Phase{3, 3, 3, -1};
        m.put(entity + 0x2990, uint16_t(count == 1 ? 779 : UINT16_MAX));
        m.put(entity + 0x29c0, count == 1 ? tick - age : int64_t{});
        m.stack(stack, merge, tick);
        uintptr_t root = 0;
        for (int i = 0; i < count; ++i) {
            const auto leaf = leaves + i * 0x500;
            const auto elapsed = age + i * 70;
            const auto cursor = idle_detail::frame(int64_t(double(elapsed) * rate), 21, 30, false);
            m.leaf(leaf, tick - elapsed, 21, float(cursor), i ? 0.f : 1.f);
            m.put(leaf + 0x1d, uint8_t{});
            m.put(leaf + 0x1e, uint8_t(tick == source ? 18 : 36));
            m.put(leaf + 0x40, rate);
            if (!i) {
                root = leaf;
                continue;
            }
            const auto branch = branches + 0x100 * i;
            m.put(branch + 0x10, root);
            m.put(branch + 0x18, leaf);
            m.put(branch + 0x28, int64_t{-1});
            m.put(branch + 0x30, int64_t{-1});
            m.put(root, branch);
            m.put(leaf, branch);
            root = branch;
        }
        m.put(root, merge);
        m.put(merge + 0x18, root);
        Observed observed{m, {}};
        Reader reader{observed, resolve};
        Aligned result;
        aligned_detail::Channel channel;
        check(!aligned_detail::read(reader, player, frame, tick, channel, result) && observed.unchanged(),
            "read the complete visible channel");
        return result;
    };
    auto seek = [&](const Aligned& saved, int64_t anchor) {
        Observed observed{m, {}};
        Reader reader{observed, resolve};
        aligned_detail::Channel channel;
        Aligned live;
        AlignedPlan result;
        auto reason = aligned_detail::read(reader, player, frame, now, channel, live);
        result.status = reason ? reason : aligned_detail::evaluate(reader, channel, saved, live,
            source, now, anchor, &result);
        return result;
    };
    auto verify = [&](const Aligned& saved, int64_t anchor, const char* expected) {
        Observed observed{m, {}};
        Reader reader{observed, resolve};
        aligned_detail::Channel channel;
        Aligned live;
        const auto bytes = m.bytes;
        auto reason = aligned_detail::read(reader, player, frame, now, channel, live);
        if (!reason) reason = aligned_detail::evaluate(reader, channel, saved, live, source, now, anchor, nullptr);
        check(!std::strcmp(reason, expected) && bytes == m.bytes, "read-only aligned verification");
    };
    auto saved = capture(source, 171000, 2.f, 1);
    auto live = capture(now, 83000, 2.f, 1);
    const auto before = m.bytes;
    auto base = seek(saved, now);
    check(base.ready && base.edits.size() == 3 && base.edits[0].at == entity + 0x29c0 &&
        base.edits[1].at == leaves + 0x28 && base.edits[2].at == leaves + 0x48 &&
        base.edits[1].after == now - 171000 && before == m.bytes, "base alias and scaled leaf clocks");
    auto reject = [&](uintptr_t at, auto replacement, const char* message) {
        decltype(replacement) prior{};
        check(m.get(at, prior), "valid aligned fixture address");
        m.put(at, replacement);
        const auto result = seek(saved, now);
        check(!result.ready && result.edits.empty(), message);
        m.put(at, prior);
    };
    reject(entity + 0x2b28, entity, "different player");
    reject(entity + 0x2990, uint16_t{811}, "different alias");
    reject(merge + 0x3c, .7f, "blending channel");
    reject(stack + 0x168, uint32_t{17}, "foreign animation stack");
    reject(stack + 0x688, joint, "detached tree");
    reject(leaves + 0x44, 1, "external phase override");
    reject(leaves + 0x48, -1.f, "first unevaluated frame");
    reject(stack + 0x170 + 0x428, 1, "critical event");
    m.put(decl + 0x298, entries);
    m.put(decl + 0x2a0, 1);
    m.put(decl + 0x2a4, 1);
    m.put(entries, leaves + 0x300);
    m.put(entries + 8, marker);
    m.put(entries + 16, 1);
    m.put(entries + 20, 1);
    m.put(marker + 0x34, 6.f);
    m.put(marker + 0x38, int16_t{77});
    m.put(marker + 0x40, uint32_t{32});
    const auto pending = seek(saved, now);
    check(!pending.ready && pending.edits.empty() && pending.beforeEvent > 0,
        "an unprocessed frame cannot authorize a full seek");
    const auto& clip = live.leaves.front();
    check(aligned_detail::cursor(clip, now + pending.beforeEvent) == 5 &&
        aligned_detail::cursor(clip, now + pending.beforeEvent + 1) == 6,
        "stop one tick before a marker at double playback speed");
    m.put(marker + 0x3a, int16_t{1});
    check(!seek(saved, now).beforeEvent, "no intermediate step across a duration event");
    m.put(marker + 0x3a, int16_t{});
    m.put(marker + 0x34, 5.2f);
    check(seek(saved, now).beforeEvent == pending.beforeEvent, "fractional marker precedes the same frame");
    m.put(marker + 0x34, 2.f);
    const auto handler = stack + 0x170;
    m.put(handler, record);
    m.put(handler + 8, 1);
    m.put(handler + 12, 1);
    m.put(record + 0x10, int16_t{77});
    m.put(record + 0x12, uint8_t{36});
    m.put(record + 0x14, uint32_t{32});
    m.put(record + 0x18, leaves + 0x100);
    m.put(record + 0x20, 2.f);
    m.put(record + 0x28, leaves);
    check(seek(saved, now).ready, "verified event belongs to this activation");
    reject(record + 0x12, uint8_t{18}, "record still points to a different generation");
    verify(saved, now, "not.advanced");
    verify(saved, now - 17000, "drift.start");
    capture(now, 188000, 2.f, 1);
    verify(saved, now - 17000, "verified");
    m.put(leaves + 0x28, now - 188001);
    verify(saved, now - 17000, "drift.clock");
    m.put(leaves + 0x28, now - 188000);
    m.put(leaves + 0x48, 10.f);
    verify(saved, now - 17000, "drift.cursor");
    m.put(leaves + 0x48, 11.f);
    m.put(marker + 0x34, 11.f);
    m.put(record + 0x20, 11.f);
    verify(saved, now - 17000, "verified");
    m.put(handler + 8, 0);
    verify(saved, now - 17000, "handler");
    m.put(decl + 0x2a0, 0);

    saved = capture(source, 128000, 1.5f, 8);
    live = capture(now, 65000, 1.5f, 8);
    check(saved.synced && saved.leaves.size() == 8 && saved.leaves.front().path == 128 &&
        saved.leaves.back().path == 3 && !saved.leaves.back().weight, "eight-leaf channel includes silent inputs");
    const auto wall = seek(saved, now - 20000);
    check(wall.ready && wall.edits.size() == 16 && wall.edits.front().at == leaves + 0x28 &&
        wall.edits.front().after == now - 148000 && wall.edits[14].after == now - 148490,
        "project all eight distinct clocks and cursors without changing the inactive base alias");
    constexpr uintptr_t silent = leaves + 7 * 0x500;
    m.put(decl + 0x2a0, 1);
    m.put(entries, silent + 0x300);
    m.put(marker + 0x34, 9.f);
    check(seek(saved, now).ready, "future marker on an identical silent input");
    {
        Observed observed{m, {}};
        Reader reader{observed, resolve};
        aligned_detail::Channel channel;
        Aligned current;
        std::vector<Reader::Marker> markers;
        check(!aligned_detail::read(reader, player, frame, now, channel, current) &&
            !reader.markers(decl, channel.leaves, current.leaves, saved.leaves, 0, false, markers),
            "ordinary model clocks retain their rejection of silent events");
        auto different = saved.leaves;
        different.back().weight = .0001f;
        check(!reader.markers(decl, channel.leaves, current.leaves, different, 0, false, markers, true),
            "a fading input is not silent");
    }
    reject(branches + 0x100 + 0x40, .1f, "a silent input is about to become visible");
    reject(marker + 0x34, 4.f, "silent event crossing");
    m.put(marker + 0x34, 1.f);
    check(seek(saved, now).ready, "silent cursor advanced without a dispatched event");
    m.put(record + 0x20, 1.f);
    m.put(record + 0x18, silent + 0x100);
    m.put(record + 0x28, silent);
    m.put(handler + 8, 1);
    check(seek(saved, now).ready, "matching tracked event on a silent leaf");
    reject(record + 0x12, uint8_t{18}, "stale silent record");
    m.put(handler + 8, 0);
    m.put(decl + 0x2a0, 0);
    reject(leaves + 7 * 0x500 + 0x40, 1.f, "different silent rate");
    reject(leaves + 7 * 0x500 + 0x18, .2f, "different movement selection");
    reject(branches + 0x100 + 0x28, int64_t{25}, "nested time override");
    ++live.leaves.back().counter;
    check(!aligned_detail::sameSample(live, capture(now, 65000, 1.5f, 8)), "stale silent generation");
    capture(now, 148000, 1.5f, 8);
    verify(saved, now - 20000, "verified");
    m.put(leaves + 7 * 0x500 + 0x28, now - 148491);
    verify(saved, now - 20000, "drift.clock");
    m.put(leaves + 7 * 0x500 + 0x28, now - 148490);
    m.put(leaves + 7 * 0x500 + 0x48, 5.f);
    verify(saved, now - 20000, "drift.cursor");
    PlayerState oldState, currentState;
    GraphType unknown;
    GraphLookup lookup = [&](const std::string&) -> const GraphType& { return unknown; };
    check(!sampleAligned(m, lookup, player, frame, now, resolve) &&
        !planAligned(m, lookup, player, oldState, currentState, now, resolve).ready &&
        std::strcmp(verifyAligned(m, lookup, player, oldState, currentState, now, resolve), "verified"),
        "guard missing metadata");
}
