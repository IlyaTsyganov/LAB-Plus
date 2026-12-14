#pragma once

#include "../src/player_state_marker_history.h"
#include "player_state_idle_checks.h"
#include <limits>
#include <stdexcept>

namespace marker_fixture {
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

inline void markerHistoryChecks() {
    using namespace player11;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    constexpr uintptr_t player = 0x1000, hand = player + hands, web = hand + 0xfa8, item = hand + 0x2988;
    constexpr uintptr_t arms = hand + 0x358, held = item + 0x80;
    constexpr uintptr_t models = 0x20000, webDecl = 0x21000, info = 0x22000, inventory = 0x23000;
    constexpr uintptr_t object = 0x24000, decl = 0x25000, root = 0x26000;
    constexpr uintptr_t left = 0x27000, right = 0x28000, view = 0x29000, rows = 0x30000;
    constexpr int64_t tick = 4000000;
    marker_fixture::Image m;
    m.put(hand + 0x338, player);
    m.put(web + 0x888, hand);
    m.put(web + 0x358, webDecl);
    m.put(webDecl + 0xf0, info);
    m.put(webDecl + 0xf8, 2);
    m.put(info + 16 + 8, decl);
    m.put(item + 8, inventory);
    m.put(inventory + 0xa0, decl);
    m.put(item + 0x30, uint32_t{123});
    m.put(item + 0x38, object);
    m.put(object + 0xb0, player);
    m.put(object + 0x38, inventory);
    m.web(web, models, 2, 45, tick, 400000);
    m.stack(arms, root, tick);
    m.stack(held, view, tick, true);
    m.put(hand + 0xf98, tick);
    m.put(item + 0xcc0, tick);
    m.put(models, root);
    m.put(models + 128, view);
    m.put(root + 0x10, left);
    m.put(root + 0x18, right);
    m.put(left, root);
    m.put(right, root);
    m.leaf(left, tick - 400000, 49, 18.f, .75f);
    m.leaf(right, tick - 400000, 49, 18.f, .25f);
    m.leaf(view, tick - 400000, 49, 18.f);
    // Duplicate animation resources in the two branches must stay distinct.
    m.put(right + 0x10, left + 0x100);
    auto resolve = [](uintptr_t) { return "resource/motion"; };
    auto phase = sampleHandPhase(m, player, tick);
    check(phase && !phase->clips && !phase->itemClips, "marker fixture has no active-pose dependency");
    auto read = [&] { return marker_detail::observe(m, player, *phase, resolve); };
    check(observeMarkerHistory(m, player, {}, *phase, resolve).handsTrack.error == "layout",
        "the live adapter requires a verified layout");
    auto empty = read();
    check(empty.compare(empty) == "handsHistory=empty itemHistory=empty" &&
        empty.compare({}) == "tracked=missing.source", "empty and unavailable histories remain distinct");

    auto list = [&](uintptr_t stack, uintptr_t data, int count) {
        m.put(stack + 0x170, data);
        m.put(stack + 0x178, count);
        m.put(stack + 0x17c, count);
    };
    auto row = [&](uintptr_t at, uintptr_t leaf, uintptr_t animation, float frame, int16_t loop) {
        m.put(at, tick - 400000);
        m.put(at + 8, tick - 200000);
        m.put(at + 0x10, int16_t{31});
        m.put(at + 0x14, uint32_t{8});
        m.put(at + 0x18, animation);
        m.put(at + 0x20, frame);
        m.put(at + 0x24, loop);
        m.put(at + 0x28, leaf);
    };
    list(arms, rows, 4);
    list(held, rows + 192, 1);
    row(rows, left, left + 0x100, .25f, 0);
    row(rows + 48, left, left + 0x100, 8.25f, 0);
    row(rows + 96, left, left + 0x100, 8.25f, 1);
    row(rows + 144, right, left + 0x100, 8.25f, 1);
    row(rows + 192, view, view + 0x100, .25f, 0);
    const auto before = m.bytes;
    auto saved = read();
    check(before == m.bytes && saved.handsTrack.rows.size() == 4 && saved.itemTrack.rows.size() == 1 &&
        saved.handsTrack.rows[2].path == 2 && saved.handsTrack.rows[3].path == 3 &&
        saved.compare(saved) == "handsHistory=match itemHistory=match",
        "same marker number and ID retained across frames, loops, models and two live branches");
    auto change = [&](uintptr_t at, auto value, const char* expected) {
        decltype(value) prior{};
        check(m.get(at, prior), "fixture address");
        m.put(at, value);
        const auto now = read();
        check((now.describe() + " " + now.compare(saved)).find(expected) != std::string::npos, expected);
        m.put(at, prior);
    };
    change(rows + 96 + 0x24, int16_t{0}, "handsTracked=ambiguous.row");
    change(rows + 96 + 0x24, int16_t{2}, "handsHistory=diff.loop");
    change(rows + 96 + 0x24, int16_t{-1}, "handsTracked=invalid.row");
    change(rows + 144 + 0x20, 7.f, "handsHistory=diff.marker");
    change(rows + 144 + 0x20, std::numeric_limits<float>::quiet_NaN(), "handsTracked=invalid.row");
    change(rows + 144 + 0x28, view, "handsTracked=unbound.leaf");
    change(rows + 144 + 0x18, view + 0x100, "handsTracked=unbound.leaf");
    change(rows + 144 + 0x12, uint8_t{255}, "handsTracked=unbound.init");
    change(rows + 144 + 8, tick - 199999, "handsHistory=diff.clock");
    change(arms + 0x17c, 3, "handsTracked=invalid.list");
    change(arms + 0x170, uintptr_t{UINTPTR_MAX - 7}, "handsTracked=invalid.list");
    change(held + 0x170 + 0x428, 1, "itemHistory=diff.queue");
    change(info + 16 + 8, uintptr_t{}, "handsHistory=match itemHistory=missing.live");
    change(object + 0xb0, hand, "handsTracked=missing.owner");
    change(web + 0x7a0, tick + 1, "itemTracked=missing.web");
    m.put(view + 0x1e, uint8_t{2});
    m.put(rows + 192 + 0x12, uint8_t{2});
    check(read().compare(saved) == "handsHistory=match itemHistory=diff.init",
        "a successful rebind does not hide a new initialization");
    m.unstable = rows + 96 + 0x24;
    check(read().compare(saved) == "tracked=missing.live" && saved.handsTrack.rows[2].loop == 1,
        "an unstable handler invalidates the pair without changing the prior snapshot");
}
